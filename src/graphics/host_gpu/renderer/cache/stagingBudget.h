#pragma once
#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace Libs::Graphics::StagingBudget {
inline constexpr uint64_t MiB = 1ull << 20;
struct Split {
	uint64_t geometry, texture;
};
constexpr Split Divide(uint64_t total, bool split, bool overflow) {
	const uint64_t extra = overflow ? 64 * MiB : 0;
	const uint64_t carve = split ? (total / MiB / 4) * MiB : 0;
	return {total - carve, carve + extra};
}
inline bool Enabled() {
	static const bool enabled = [] {
		const auto* value = std::getenv("KYTY_SEPARATE_TEXTURE_STAGING");
		return !value || std::strcmp(value, "0") != 0;
	}();
	return enabled;
}
} // namespace Libs::Graphics::StagingBudget
