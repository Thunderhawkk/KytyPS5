#pragma once

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <limits>
#include <optional>

namespace Libs::Graphics::StagingOverflow {
inline constexpr uint64_t Budget = 64ull << 20;

inline bool Enabled() {
	static const bool enabled = [] {
		const auto* value = std::getenv("KYTY_STAGING_OVERFLOW");
		return !value || std::strcmp(value, "0") != 0;
	}();
	return enabled;
}

// One bounded mapped allocation. Monotonic logical positions make wrap and
// overlap checks independent of Vulkan. Single recording-thread owner.
// A reservation is pinned until Commit supplies its actual last-use tick.
class Ring {
public:
	explicit Ring(uint64_t capacity = Budget): m_capacity(capacity) {}
	void Reclaim(uint64_t completed) {
		while (!m_live.empty() && m_live.front().tick <= completed)
			m_live.pop_front();
		if (m_live.empty() && !m_open) m_head = 0;
	}
	std::optional<uint64_t> Reserve(uint64_t size, uint64_t alignment, uint64_t completed) {
		Reclaim(completed);
		if (m_open || !size || size > m_capacity || !alignment || m_capacity % alignment ||
		    size % alignment)
			return std::nullopt;
		if (m_head > std::numeric_limits<uint64_t>::max() - 2 * m_capacity) return std::nullopt;
		auto       begin     = m_head;
		const auto remainder = begin % alignment;
		if (remainder) begin += alignment - remainder;
		const auto offset = begin % m_capacity;
		if (size > m_capacity - offset) begin += m_capacity - offset;
		const auto end = begin + size;
		if (!m_live.empty() && end - m_live.front().begin > m_capacity) return std::nullopt;
		m_open = Range {begin, end, 0};
		return begin % m_capacity;
	}
	std::optional<uint64_t> EarliestFit(uint64_t size, uint64_t alignment,
	                                    uint64_t completed) const {
		if (m_open || !size || size > m_capacity || !alignment || m_capacity % alignment ||
		    size % alignment || m_head > std::numeric_limits<uint64_t>::max() - 2 * m_capacity)
			return {};
		auto begin = m_head;
		if (auto remainder = begin % alignment) begin += alignment - remainder;
		if (size > m_capacity - begin % m_capacity) begin += m_capacity - begin % m_capacity;
		const auto end = begin + size;
		// Determine the exact last tick that must retire for this request.
		// The all-retired case resets the logical head to zero.
		uint64_t required = completed;
		for (const auto& live: m_live) {
			if (live.tick <= completed) continue;
			if (end - live.begin <= m_capacity) break;
			required = live.tick;
		}
		return required;
	}
	bool Commit(uint64_t tick) {
		if (!m_open || !tick || (!m_live.empty() && tick < m_live.back().tick)) return false;
		m_open->tick = tick;
		m_head       = m_open->end;
		// Adjacent logical spans at the same tick retire together, including
		// any wrap/alignment padding between them.
		if (!m_live.empty() && m_live.back().tick == tick)
			m_live.back().end = m_head;
		else
			m_live.push_back(*m_open);
		m_open.reset();
		return true;
	}
	void     Cancel() { m_open.reset(); } // only before any consuming command is recorded
	bool     Open() const { return m_open.has_value(); }
	uint64_t Capacity() const { return m_capacity; }
	std::optional<uint64_t> OldestTick() const {
		return m_live.empty() ? std::nullopt : std::optional<uint64_t> {m_live.front().tick};
	}
	uint64_t Used() const {
		if (m_open) return m_open->end - (m_live.empty() ? m_open->begin : m_live.front().begin);
		return m_live.empty() ? 0 : m_head - m_live.front().begin;
	}
	uint64_t Groups() const { return m_live.size() + (m_open ? 1 : 0); }

private:
	struct Range {
		uint64_t begin, end, tick;
	};
	const uint64_t       m_capacity;
	uint64_t             m_head = 0;
	std::deque<Range>    m_live;
	std::optional<Range> m_open;
};
} // namespace Libs::Graphics::StagingOverflow
