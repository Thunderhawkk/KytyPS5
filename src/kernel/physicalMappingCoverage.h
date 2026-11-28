#pragma once
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <iterator>
#include <limits>
#include <map>

namespace Libs::LibKernel::Memory {
class PhysicalMappingCoverage {
	// Each boundary describes the count until the following boundary.
	// The implicit leading and explicit trailing runs have count zero.
	std::map<uint64_t, uint64_t> m_counts;
	auto                         Split(uint64_t at) {
		auto next = m_counts.lower_bound(at);
		if (next != m_counts.end() && next->first == at) return next;
		const auto count = next == m_counts.begin() ? 0 : std::prev(next)->second;
		return m_counts.emplace_hint(next, at, count);
	}
	void Change(uint64_t start, uint64_t size, bool add) {
		if (!size || size > UINT64_MAX - start) std::abort();
		const auto end   = start + size;
		const auto last  = Split(end);
		auto       first = Split(start);
		for (auto it = first; it != last; ++it) {
			if (add) {
				if (it->second == UINT64_MAX) std::abort();
				++it->second;
			} else {
				if (!it->second) std::abort();
				--it->second;
			}
		}
		// Interior boundaries retain their distinctions under +/-1.
		// Only the two modified interval boundaries can become redundant.
		const auto redundant = [&](auto it) {
			return it->second == (it == m_counts.begin() ? 0 : std::prev(it)->second);
		};
		if (redundant(first)) m_counts.erase(first);
		if (redundant(last)) m_counts.erase(last);
	}

public:
	void Add(uint64_t start, uint64_t size) { Change(start, size, true); }
	void Remove(uint64_t start, uint64_t size) { Change(start, size, false); }
	template <class F>
	void ForEachUnmapped(uint64_t start, uint64_t size, F&& fn) const {
		if (!size || size > UINT64_MAX - start) std::abort();
		const auto end   = start + size;
		auto       next  = m_counts.upper_bound(start);
		auto       count = next == m_counts.begin() ? 0 : std::prev(next)->second;
		auto       at    = start;
		while (at < end) {
			const auto until = next == m_counts.end() ? end : std::min(end, next->first);
			if (!count) fn(at, until - at);
			at = until;
			if (at == end) break;
			count = next->second;
			++next;
		}
	}
	size_t BoundaryCount() const { return m_counts.size(); }
};
} // namespace Libs::LibKernel::Memory
