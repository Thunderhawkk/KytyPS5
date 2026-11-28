#pragma once

#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>

namespace Libs::Graphics::AheadMemory {

inline bool Enabled() {
	static const bool enabled = [] {
		const auto* value = std::getenv("KYTY_AHEAD_MEMORY_OPTIMIZE");
		return !value || std::strcmp(value, "0") != 0;
	}();
	return enabled;
}
constexpr bool Fits(uint64_t used, uint64_t incoming, uint64_t limit) {
	return used <= limit && incoming <= limit - used;
}

// Retained speculative plans are charged independently of published results.
// Callers own each individual charge; replacements are atomic across workers.
class RetainedBudget {
public:
	explicit RetainedBudget(uint64_t limit): m_limit(limit) {}
	bool Replace(uint64_t old, uint64_t incoming) {
		auto used = m_used.load(std::memory_order_relaxed);
		for (;;) {
			if (old > used || !Fits(used - old, incoming, m_limit)) return false;
			if (m_used.compare_exchange_weak(used, used - old + incoming,
			                                 std::memory_order_relaxed))
				return true;
		}
	}
	uint64_t Used() const { return m_used.load(std::memory_order_relaxed); }

private:
	const uint64_t        m_limit;
	std::atomic<uint64_t> m_used {0};
};

// Only accepts exclusively owned, CPU-only objects. Counts in-flight frees
// against the limit, so swapping the queue into the worker cannot hide backlog.
// If full, the caller keeps ownership and may destroy outside its cache lock.
template <class T>
class Reclaimer {
public:
	struct Stats {
		uint64_t bytes = 0, count = 0, peak = 0;
		uint64_t freed_bytes = 0, freed_count = 0;
		uint64_t inline_bytes = 0, inline_count = 0;
	};
	using Observer = void (*)(const Stats&);
	Reclaimer(uint64_t byte_limit, uint64_t count_limit, Observer observer = nullptr)
	    : m_byte_limit(byte_limit), m_count_limit(count_limit), m_observer(observer) {}
	Reclaimer(const Reclaimer&)            = delete;
	Reclaimer& operator=(const Reclaimer&) = delete;
	~Reclaimer() { Stop(); }

	void Start() {
		std::lock_guard lock(m_mutex);
		if (m_worker.joinable() || m_stop) return;
		m_worker = std::thread([this] { Run(); });
		Notify();
	}
	bool TryEnqueue(std::unique_ptr<T>& item, uint64_t bytes) {
		if (!item) return true;
		{
			std::lock_guard lock(m_mutex);
			if (m_stop || !m_worker.joinable() || !Fits(m_stats.bytes, bytes, m_byte_limit) ||
			    m_stats.count >= m_count_limit) {
				m_stats.inline_bytes += bytes;
				++m_stats.inline_count;
				Notify();
				return false;
			}
			m_items.push_back({std::move(item), bytes});
			m_stats.bytes += bytes;
			++m_stats.count;
			if (m_stats.peak < m_stats.bytes) m_stats.peak = m_stats.bytes;
			Notify();
		}
		m_changed.notify_one();
		return true;
	}
	Stats Snapshot() const {
		std::lock_guard lock(m_mutex);
		return m_stats;
	}
	// Called by owner after all producers have stopped. Drain before destroying
	// the queue. No GPU, driver, guest-memory or pipeline-cache lock is needed.
	void Stop() {
		{
			std::lock_guard lock(m_mutex);
			m_stop = true;
		}
		m_changed.notify_one();
		if (m_worker.joinable()) m_worker.join();
	}

private:
	struct Entry {
		std::unique_ptr<T> item;
		uint64_t           bytes;
	};
	void Notify() {
		if (m_observer) m_observer(m_stats);
	}
	void Run() {
		for (;;) {
			std::deque<Entry> batch;
			{
				std::unique_lock lock(m_mutex);
				m_changed.wait(lock, [this] { return m_stop || !m_items.empty(); });
				if (m_items.empty()) return;
				batch.swap(m_items);
			}
			uint64_t   freed = 0;
			const auto count = batch.size();
			for (auto& entry: batch) {
				entry.item.reset();
				freed += entry.bytes;
			}
			{
				std::lock_guard lock(m_mutex);
				m_stats.bytes -= freed;
				m_stats.count -= count;
				m_stats.freed_bytes += freed;
				m_stats.freed_count += count;
				Notify();
			}
		}
	}
	const uint64_t          m_byte_limit, m_count_limit;
	Observer                m_observer;
	mutable std::mutex      m_mutex;
	std::condition_variable m_changed;
	std::deque<Entry>       m_items;
	Stats                   m_stats;
	bool                    m_stop = false;
	std::thread             m_worker;
};

} // namespace Libs::Graphics::AheadMemory
