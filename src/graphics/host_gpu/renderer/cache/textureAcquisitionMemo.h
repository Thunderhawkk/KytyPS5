#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <optional>

namespace Libs::Graphics::TextureAcquisition {
inline bool Enabled() {
	static const bool enabled = [] {
		const char* value = std::getenv("KYTY_INCREMENTAL_TEXTURES");
		return !value || std::strcmp(value, "0") != 0;
	}();
	return enabled;
}
// A clean acquisition has no pending upload, no page tracking to extend,
// and no special backing/alias/metadata operation. The caller checks these
// conditions under the same lock as the canonical acquisition.
struct State {
	bool               registered, valid_backing, fully_tracked, clean, ordinary;
	bool               storage, gpu_modified;
	[[nodiscard]] bool Reusable() const noexcept {
		return registered && valid_backing && fully_tracked && clean && ordinary &&
		       (!storage || gpu_modified);
	}
};
template <class ViewInfo, class Backing, class View, size_t N = 4096>
class Memo {
	static_assert(N && !(N & (N - 1)));
	struct Entry {
		uint64_t serial = 0, stamp = 0;
		Backing  backing {};
		ViewInfo info {};
		bool     storage = false;
		View     view {};
	};
	std::array<Entry, N> m_entries {};
	static size_t        Index(uint64_t serial) noexcept {
		return static_cast<size_t>((serial ^ (serial >> 12)) & (N - 1));
	}

public:
	// Non-owning handle. Unique image lifetime serial prevents slot/handle
	// recycling from reviving an entry. Exact descriptor equality matters:
	// mip, layer, format, aspect, swizzle, LOD and usage are all distinct.
	[[nodiscard]] View Find(uint64_t serial, uint64_t stamp, Backing backing, const ViewInfo& info,
	                        const State& state) const noexcept {
		if (!serial || !state.Reusable()) return {};
		const auto& e = m_entries[Index(serial)];
		if (e.serial != serial || e.stamp != stamp || e.backing != backing ||
		    e.storage != state.storage || !(e.info == info))
			return {};
		return e.view;
	}
	void Remember(uint64_t serial, uint64_t stamp, Backing backing, const ViewInfo& info,
	              const State& state, View view) noexcept {
		if (serial && view && state.Reusable())
			m_entries[Index(serial)] = {serial, stamp, backing, info, state.storage, view};
	}
};
} // namespace Libs::Graphics::TextureAcquisition
