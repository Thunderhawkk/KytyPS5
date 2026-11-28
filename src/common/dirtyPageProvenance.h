#pragma once
#include "common/bitArray.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace Common::DirtyPageProvenance {
enum class Reason : uint8_t {
	Initial,
	Fault,
	Expanded,
	Map,
	Unmap,
	Eviction,
	Explicit,
	Unknown,
	Count
};
inline constexpr size_t ReasonCount = static_cast<size_t>(Reason::Count);
using Counts                        = std::array<uint64_t, ReasonCount>;
inline constexpr std::array<const char*, ReasonCount> Names {
    "initial", "fault", "expanded", "map", "unmap", "eviction", "explicit", "unknown"};
struct Event {
	Reason   reason        = Reason::Explicit;
	uint64_t fault_address = 0;
};
inline bool Enabled() {
	static const bool enabled = [] {
		const char* p = std::getenv("KYTY_DIRTY_PROVENANCE");
		return p && *p && std::strcmp(p, "0") != 0;
	}();
	return enabled;
}
// Three bit planes, 384 bytes per 1024-page region. All access is under
// that region's existing lock. Default zero encodes initial dirtiness.
// Latest explicit marking event, not proof of an actual CPU byte write.
template <size_t N>
class Pages {
public:
	void Mark(size_t start, size_t end, Reason reason) noexcept {
		const auto value = static_cast<unsigned>(reason);
		for (unsigned bit = 0; bit < 3; ++bit) {
			if (value & (1u << bit))
				m_planes[bit].SetRange(start, end);
			else
				m_planes[bit].UnsetRange(start, end);
		}
	}
	void MarkEvent(size_t start, size_t end, uint64_t base, uint64_t page_size,
	               Event event) noexcept {
		if (event.reason != Reason::Fault) {
			Mark(start, end, event.reason);
			return;
		}
		Mark(start, end, Reason::Expanded);
		if (event.fault_address >= base) {
			const uint64_t page = (event.fault_address - base) / page_size;
			if (page >= start && page < end) Mark(size_t(page), size_t(page + 1), Reason::Fault);
		}
	}
	void Count(const Common::BitArray<N>& dirty, uint64_t page_size, Counts& out) const noexcept {
		for (unsigned reason = 0; reason < ReasonCount; ++reason) {
			auto mask = dirty;
			for (unsigned bit = 0; bit < 3; ++bit)
				mask &= (reason & (1u << bit)) ? m_planes[bit] : ~m_planes[bit];
			for (const auto [first, last]: mask)
				out[reason] += (last - first) * page_size;
		}
	}

private:
	std::array<Common::BitArray<N>, 3> m_planes;
};
} // namespace Common::DirtyPageProvenance
