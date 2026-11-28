#pragma once
#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace Libs::Graphics::SubmissionBatching {
inline bool Enabled() {
	static const bool enabled = [] {
		const auto* value = std::getenv("KYTY_SUBMISSION_BATCHING");
		return !value || std::strcmp(value, "0") != 0;
	}();
	return enabled;
}
inline constexpr uint32_t MaxSlices = 4;
inline constexpr uint64_t MaxAgeNs  = 500000; // soft boundary-to-boundary budget
enum class Boundary : uint8_t {
	Deferred,
	Disabled,
	Incomplete,
	Packet,
	Priority,
	Sparse,
	Preflush,
	Occlusion,
	Queue,
	Limit,
	Count
};
struct Conditions {
	bool enabled, complete, safe_packets, priority, sparse, preflush, occlusion, next_same_queue;
};
class State {
public:
	// A native submit inside a list (ring pressure, explicit wait, work cap)
	// already flushed every prior deferred boundary. Never flush that tick twice.
	void Observe(uint64_t current_tick) noexcept {
		if (m_tick && current_tick != m_tick) Reset();
	}
	[[nodiscard]] bool HasDeferred() const noexcept { return m_tick != 0; }
	[[nodiscard]] bool Expired(uint64_t now) const noexcept {
		return HasDeferred() && now - m_start >= MaxAgeNs;
	}
	[[nodiscard]] bool Pending(uint64_t current_tick) const noexcept {
		return m_tick && m_tick == current_tick;
	}
	[[nodiscard]] bool CanContinue(uint64_t tick, uint32_t queue, uint64_t now, bool commands,
	                               bool heap_changes, bool resumed) const noexcept {
		return Pending(tick) && m_queue == queue && commands && !heap_changes && !resumed &&
		       now - m_start < MaxAgeNs;
	}
	[[nodiscard]] Boundary Decide(uint64_t tick, uint64_t now, const Conditions& c) const noexcept {
		if (!c.enabled) return Boundary::Disabled;
		if (!c.complete) return Boundary::Incomplete;
		if (!c.safe_packets) return Boundary::Packet;
		if (c.priority) return Boundary::Priority;
		if (c.sparse) return Boundary::Sparse;
		if (c.preflush) return Boundary::Preflush;
		if (c.occlusion) return Boundary::Occlusion;
		if (!c.next_same_queue) return Boundary::Queue;
		if (Pending(tick) && (m_slices + 1 >= MaxSlices || now - m_start >= MaxAgeNs))
			return Boundary::Limit;
		return Boundary::Deferred;
	}
	void Defer(uint64_t tick, uint32_t queue, uint64_t now) noexcept {
		Observe(tick);
		if (!m_tick) {
			m_tick  = tick;
			m_queue = queue;
			m_start = now;
		}
		++m_slices;
	}
	[[nodiscard]] uint32_t Slices() const noexcept { return m_slices; }
	void                   Reset() noexcept {
		m_tick   = 0;
		m_queue  = 0;
		m_slices = 0;
		m_start  = 0;
	}

private:
	uint64_t m_tick = 0, m_start = 0;
	uint32_t m_queue = 0, m_slices = 0;
};
} // namespace Libs::Graphics::SubmissionBatching
