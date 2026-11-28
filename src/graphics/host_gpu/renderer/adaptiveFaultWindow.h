#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace Libs::Graphics::AdaptiveFaultWindow {

inline constexpr uint64_t                Page   = 4096;
inline constexpr uint64_t                Region = 4ull << 20;
inline constexpr std::array<uint64_t, 5> Windows {Page, 16ull << 10, 64ull << 10, 256ull << 10,
                                                  512ull << 10};

inline bool Enabled() {
	static const bool enabled = [] {
		const char* value = std::getenv("KYTY_ADAPTIVE_FAULT_WINDOWS");
		return !value || std::strcmp(value, "0") != 0;
	}();
	return enabled;
}
struct Selection {
	uint64_t begin, size;
	unsigned tier = 0, rejected = 0;
};
// Bounded, thread-local predictor; no allocation or shared lock in fault
// handling. History is a hint only. Actual window is checked by the caller
// and recorded after selection. Recognize faults at the edge of the last
// opened range, not just consecutive 4 KiB addresses (larger windows hide
// intermediate faults). Interleaved regions retain independent histories.
class Predictor {
	struct Entry {
		uint64_t tag   = UINT64_MAX;
		uint64_t begin = 0, end = 0, seen = 0;
		unsigned streak    = 0;
		int      direction = 0;
	};
	std::array<Entry, 16> m_history {};
	uint64_t              m_serial = 0;
	static size_t         Index(uint64_t tag) noexcept {
		return static_cast<size_t>((tag ^ (tag >> 4) ^ (tag >> 8)) & 15);
	}

public:
	template <class Safe>
	Selection Select(uint64_t address, Safe&& safe) noexcept {
		const auto page  = address & ~(Page - 1);
		const auto tag   = page / Region;
		auto&      entry = m_history[Index(tag)];
		++m_serial;
		int direction = 0;
		if (entry.tag == tag && m_serial - entry.seen <= 64) {
			if (page == entry.end)
				direction = 1;
			else if (page < entry.begin && entry.begin - page == Page)
				direction = -1;
		}
		unsigned streak = 0;
		if (direction) {
			streak = entry.direction == direction ? entry.streak + 1 : 1;
			if (streak > 8) streak = 8;
		}
		const unsigned wanted = streak / 2;
		Selection      result {address, 1};
		// The byte fallback preserves the original page tracker behavior,
		// including exact fault handling on GPU-owned pages. Expansion is
		// permitted only by the same full-range mapping and ownership checks.
		for (unsigned tier = wanted; tier > 0; --tier) {
			const auto size  = Windows[tier];
			const auto begin = address & ~(size - 1);
			if (safe(begin, size)) {
				result.begin = begin;
				result.size  = size;
				result.tier  = tier;
				break;
			}
			++result.rejected;
		}
		// A rejected promotion must not train the predictor on a window
		// that was not actually opened. Never expand a rejected range.
		if (result.tier < wanted) streak = result.tier * 2;
		const auto opened_begin = result.tier ? result.begin : page;
		const auto opened_size  = result.tier ? result.size : Page;
		entry = {tag, opened_begin, opened_begin + opened_size, m_serial, streak, direction};
		return result;
	}
};

// Legacy mode retains exactly the former 512/256/64 KiB candidates.
template <class Safe>
Selection Legacy(uint64_t address, Safe&& safe) noexcept {
	Selection result {address, 1};
	for (unsigned tier: {4u, 3u, 2u}) {
		const auto size  = Windows[tier];
		const auto begin = address & ~(size - 1);
		if (safe(begin, size)) {
			result.begin = begin;
			result.size  = size;
			result.tier  = tier;
			break;
		}
		++result.rejected;
	}
	return result;
}
} // namespace Libs::Graphics::AdaptiveFaultWindow
