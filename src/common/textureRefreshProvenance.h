#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

namespace Common::TextureRefresh {
enum class Reason : uint8_t {
	Initial,
	Recreated,
	CpuWrite,
	CpuAlias,
	GpuWrite,
	MipGrowth,
	Overlap,
	Unknown,
	Count
};
inline constexpr size_t                         Count = static_cast<size_t>(Reason::Count);
inline constexpr std::array<const char*, Count> Names {"initial",   "recreated", "cpu_write",
                                                       "cpu_alias", "gpu_write", "mip_growth",
                                                       "overlap",   "unknown"};
struct Origin {
	Reason cpu = Reason::Initial, buffer = Reason::Unknown;
	void   MarkCpu(Reason reason, bool already_dirty) noexcept {
		// Initial/recreated remains the primary reason until first refresh.
		if (!already_dirty || (cpu != Reason::Initial && cpu != Reason::Recreated)) cpu = reason;
	}
	void Grow(bool already_dirty) noexcept {
		if (!already_dirty) cpu = Reason::MipGrowth;
	}
	Reason Classify(bool cpu_dirty, bool buffer_dirty) const noexcept {
		if (cpu_dirty && (cpu == Reason::Initial || cpu == Reason::Recreated)) return cpu;
		if (buffer_dirty) return buffer;
		return cpu_dirty ? cpu : Reason::Unknown;
	}
};
// Bounded diagnostic history only. Matching a retired range/shape suggests
// recreation, not proof of the same asset. Never influences image lookup.
struct Key {
	uint64_t address = 0, size = 0;
	uint32_t format = 0, type = 0, width = 0, height = 0, depth = 0, levels = 0, layers = 0,
	         tile = 0, samples = 0;
	bool     operator==(const Key&) const = default;
};
template <size_t N = 4096>
class Retired {
	static_assert(N && !(N & (N - 1)));
	std::array<Key, N> entries {};
	static size_t      Index(uint64_t address) {
		return static_cast<size_t>(((address >> 8) ^ (address >> 20) ^ (address >> 32)) & (N - 1));
	}

public:
	void Remember(Key key) {
		if (key.address && key.size) entries[Index(key.address)] = key;
	}
	bool Take(Key key) {
		if (!key.address || !key.size) return false;
		auto& e = entries[Index(key.address)];
		if (e != key) return false;
		e = {};
		return true;
	}
};
} // namespace Common::TextureRefresh
