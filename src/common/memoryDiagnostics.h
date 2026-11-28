#pragma once

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#include <thread>

namespace Common::MemoryDiagnostics {

inline uint64_t SteadyMs() {
	return std::chrono::duration_cast<std::chrono::milliseconds>(
	           std::chrono::steady_clock::now().time_since_epoch())
	    .count();
}

inline uint64_t UnixMs() {
	return std::chrono::duration_cast<std::chrono::milliseconds>(
	           std::chrono::system_clock::now().time_since_epoch())
	    .count();
}

inline uint64_t UnusedBlockBytes(uint64_t block, uint64_t allocation) {
	return block >= allocation ? block - allocation : 0;
}

// Each sampler has its own lifetime and thread. A slow VMA query cannot stop
// the guest/host sampler or the independent freeze watchdog.
template <typename Sample>
std::jthread Start(const char* suffix, const char* header, Sample sample) {
	const char* prefix = std::getenv("KYTY_MEMORY_DIAGNOSTICS_CSV");
	if (!prefix || !*prefix) return {};
	const std::string path = std::string(prefix) + suffix;
	return std::jthread([path, header, sample](std::stop_token stop) {
		std::ofstream out(path, std::ios::trunc);
		if (!out) {
			std::fprintf(stderr, "memory diagnostics: cannot open %s\n", path.c_str());
			return;
		}
		out << header << '\n';
		out.flush();
		while (!stop.stop_requested()) {
			sample(out);
			out.flush();
			if (!out) {
				std::fprintf(stderr, "memory diagnostics: write failed %s\n", path.c_str());
				return;
			}
			for (unsigned i = 0; i < 10 && !stop.stop_requested(); ++i)
				std::this_thread::sleep_for(std::chrono::milliseconds(100));
		}
	});
}

} // namespace Common::MemoryDiagnostics
