#pragma once
#include "common/hostStats.h"

#include <chrono>

namespace Common {
// Sample at most once per second on the recording thread, with hysteresis.
// Missing OS counters preserve the previous behavior on other platforms.
inline bool StreamingMemoryPressure() {
	using Clock = std::chrono::steady_clock;
	static thread_local Clock::time_point next {};
	static thread_local bool              pressure = false;
	const auto                            now      = Clock::now();
	if (now >= next) {
		next                 = now + std::chrono::seconds(1);
		const auto available = SampleMemoryDiagnosticsHost().system_available_bytes;
		if (available) {
			constexpr uint64_t GiB = 1ull << 30;
			if (*available < 3 * GiB)
				pressure = true;
			else if (*available >= 4 * GiB)
				pressure = false;
		}
	}
	return pressure;
}
} // namespace Common
