#pragma once
#include <algorithm>
#include <cstdint>
#include <optional>
#include <span>

namespace Libs::Graphics::MipUploadSpan {
struct MipSpan {
	uint64_t offset, size;
};
template <class Mip>
std::optional<MipSpan> NewMipSpan(std::span<const Mip> mips, uint32_t count, uint32_t tail,
                                  uint64_t full) {
	if (!count || count >= mips.size() || count > tail || !full) return {};
	uint64_t first = full, last = 0;
	for (uint32_t i = 0; i < count; ++i) {
		const auto& m = mips[i];
		if (!m.size || m.offset > full || m.size > full - m.offset) return {};
		first = std::min(first, m.offset);
		last  = std::max(last, m.offset + m.size);
	}
	if (first >= last || (first | last) % 4 || last - first >= full) return {};
	return MipSpan {first, last - first};
}
} // namespace Libs::Graphics::MipUploadSpan
