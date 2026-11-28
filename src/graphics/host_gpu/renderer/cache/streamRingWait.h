#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace Libs::Graphics::StreamRingWait {

inline bool Enabled() {
	static const bool enabled = [] {
		const auto* value = std::getenv("KYTY_STAGING_WAIT_COALESCE");
		return !value || std::strcmp(value, "0") != 0;
	}();
	return enabled;
}

struct Stats {
	uint64_t covered    = 0; // watches retired by successful reservations
	uint64_t wait_calls = 0; // scheduler calls, not Vulkan blocking waits
	uint64_t refused    = 0; // non-blocking reservations rejected
};

// Watches cover increasing byte prefixes of one ring generation. Completion
// of the highest required timeline tick guarantees every covered tick is done.
// Only select the prefix required by this reservation, including the first
// watch that covers its end. Never wait for an unrelated later reservation.
// Download rings keep their original per-watch callback synchronization.
template <class Watches, class IsFree, class Wait, class WaitPriority>
bool Reserve(const Watches& watches, size_t limit, uint64_t requested, bool allow_wait,
             bool download, bool coalesce, size_t& cursor, uint64_t& bound, IsFree&& is_free,
             Wait&& wait, WaitPriority&& wait_priority, Stats& stats) {
	auto next = cursor;
	auto end  = bound;
	if (coalesce && !download) {
		uint64_t target = 0;
		while (requested > end && next < limit) {
			const auto& watch = watches[next++];
			target            = std::max(target, watch.tick);
			end               = watch.upper_bound;
		}
		if (next != cursor) {
			if (!allow_wait && !is_free(target)) {
				++stats.refused;
				return false;
			}
			// Scheduler::Wait also handles submission of the current tick.
			// Do not bypass it using a direct Vulkan semaphore wait.
			wait(target);
			++stats.wait_calls;
		}
	} else {
		while (requested > end && next < limit) {
			const auto& watch = watches[next++];
			// Preserve the original per-watch GPU and CPU callback order.
			if (!is_free(watch.tick) && !allow_wait) {
				++stats.refused;
				return false;
			}
			wait(watch.tick);
			++stats.wait_calls;
			if (download) wait_priority(watch.tick);
			end = watch.upper_bound;
		}
	}
	stats.covered += next - cursor;
	cursor = next;
	bound  = end;
	return true;
}

} // namespace Libs::Graphics::StreamRingWait
