#pragma once

#include <vector>

namespace Libs::Graphics::SparseBindPacking {

// The caller reserves space for all entries before appending, so pBinds stays valid.
// Only adjacent entries for the same resource are grouped. No bind is dropped,
// reordered, or merged: in particular, aliased zero pages retain their offsets.
template <typename Info, typename Bind, typename Handle>
void Append(std::vector<Info>& groups, std::vector<Bind>& entries, Handle resource,
            Handle Info::* handle, const Bind& bind) {
	entries.push_back(bind);
	if (!groups.empty() && groups.back().*handle == resource) {
		++groups.back().bindCount;
	} else {
		groups.push_back(Info {resource, 1, &entries.back()});
	}
}

} // namespace Libs::Graphics::SparseBindPacking
