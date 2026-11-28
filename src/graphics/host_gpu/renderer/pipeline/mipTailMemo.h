#pragma once
#include <array>
#include <cstdint>
namespace Libs::Graphics {
// Pure geometry only. No image IDs, backing addresses or residency state.
class MipTailMemo {
public:
	using Key = std::array<uint32_t, 5>; // format, tile, width, height, levels
	template <class Calculate>
	uint32_t Get(const Key& key, Calculate&& calculate, bool& hit) {
		uint64_t hash = 0xcbf29ce484222325ull;
		for (auto word: key)
			hash = (hash ^ word) * 0x100000001b3ull;
		auto& slot = m_slots[(hash ^ (hash >> 32u)) % m_slots.size()];
		hit        = slot.valid && slot.key == key;
		if (!hit) slot = {key, calculate(), true};
		return slot.value;
	}

private:
	struct Slot {
		Key      key {};
		uint32_t value = 0;
		bool     valid = false;
	};
	std::array<Slot, 256> m_slots {};
};
} // namespace Libs::Graphics
