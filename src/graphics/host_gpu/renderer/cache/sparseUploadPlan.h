#pragma once
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <span>
#include <utility>
#include <vector>

namespace Libs::Graphics::SparseUploadPlan {
inline bool Enabled() {
	static const bool enabled = [] {
		const char* value = std::getenv("KYTY_MAPPING_AWARE_UPLOAD");
		return !value || std::strcmp(value, "0") != 0;
	}();
	return enabled;
}
enum class Kind { Copy, Fill, Skip };
struct Run {
	uint64_t begin, end;
	Kind     kind;
};
struct Plan {
	std::vector<Run> runs;
	uint64_t         copied = 0, filled = 0, skipped = 0;
	void             Append(uint64_t begin, uint64_t end, Kind kind) {
		if (begin == end) return;
		auto& count = kind == Kind::Copy ? copied : kind == Kind::Fill ? filled : skipped;
		count += end - begin;
		if (!runs.empty() && runs.back().end == begin && runs.back().kind == kind)
			runs.back().end = end;
		else
			runs.push_back({begin, end, kind});
	}
};
// Mapped intervals include private mappings. Gaps are known zero by the
// same address-space rules as CopySparseMemory. A dirty interval may cover
// part of a sparse page: only its dirty bytes may be cleared, not the whole
// sparse page (other bytes could be GPU-owned).
template <class IsBacked>
void Partition(Plan& plan, uint64_t begin, uint64_t end, uint64_t buffer_base, uint64_t page_size,
               std::span<const std::pair<uint64_t, uint64_t>> mapped, IsBacked&& is_backed) {
	auto gap = [&](uint64_t a, uint64_t b) {
		while (a < b) {
			const auto offset = a - buffer_base;
			const auto next   = a + std::min(b - a, page_size - offset % page_size);
			plan.Append(a, next, is_backed(offset) ? Kind::Fill : Kind::Skip);
			a = next;
		}
	};
	auto it = std::lower_bound(mapped.begin(), mapped.end(), begin,
	                           [](const auto& range, uint64_t pos) { return range.second <= pos; });
	uint64_t cursor = begin;
	for (; it != mapped.end() && it->first < end; ++it) {
		const auto first = std::max(cursor, it->first);
		const auto last  = std::min(end, it->second);
		if (first >= last) continue;
		gap(cursor, first);
		plan.Append(first, last, Kind::Copy);
		cursor = last;
	}
	gap(cursor, end);
}
} // namespace Libs::Graphics::SparseUploadPlan
