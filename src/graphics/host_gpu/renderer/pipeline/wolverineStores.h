#ifndef EMULATOR_SRC_GRAPHICS_HOST_GPU_RENDERER_PIPELINE_WOLVERINESTORES_H_
#define EMULATOR_SRC_GRAPHICS_HOST_GPU_RENDERER_PIPELINE_WOLVERINESTORES_H_

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <type_traits>
#include <vector>

// Marvel's Wolverine's particle programs each have one image store, through a key read from a table
// the whole heap could be named by, so its candidates are every storage image in the heap: about
// 13,000 a stage, resolved and bound at every effect draw. What the key can be is in guest memory,
// though. From the disassembly of VS 311b7ad8a3a9382c (file fc94abf5b9e0e8e4) and PS
// b13fb3b0503c4b1b (file 2464e975d88b7f15):
//
//   list record, dword +8 >> 18  = material
//   registry (table +1600)       material * 96 + 28 = place
//   manager (table +1376)        place * 16 + 0x94  = slot
//   heap                         slot * 32          = the T# stored to
//
// The record's index comes from the draw (VS) or a flat input (PS). A hardware load past a buffer's
// size returns 0, so reading all of the list, and material 0, covers every index.
//
// Place 103's smoke trail (CHK_GP_CAN_DOCKS_TRAIL_TO_LUMBERYARD) draws two mesh-shader effect
// programs whose pixel stage stores the same way, about 26,000 candidates a draw (72-p103-mdi2).
// From the disassembly of PS e1b1faed6346aa06 (file 202513298d6c9f12) and PS d04a90915cd3cfed (file
// 8c261f12d99360cb): the same list (s[0:3]), heap (s[4:7]), registry and manager, with the table in
// s[20:23]; the first reads its slot at place * 16 + 0x84.
namespace Libs::Graphics::WolverineStores {

inline constexpr uint64_t VertexProgram = 0x311b7ad8a3a9382cull;
inline constexpr uint64_t PixelProgram  = 0xb13fb3b0503c4b1bull;
inline constexpr uint64_t TrailPixelA   = 0xe1b1faed6346aa06ull;
inline constexpr uint64_t TrailPixelB   = 0xd04a90915cd3cfedull;
inline constexpr uint32_t MaxRecords    = 16;

// A pixel store program's chain: the user register of its table and the manager field of its slot.
struct PixelChain {
	uint64_t program;
	uint32_t table;
	uint32_t slot;
};
inline constexpr PixelChain PixelChains[] {
    {PixelProgram, 28u, 0x94u}, {TrailPixelA, 20u, 0x84u}, {TrailPixelB, 20u, 0x94u}};

[[nodiscard]] constexpr const PixelChain* FindPixelChain(uint64_t hash) {
	for (const auto& chain: PixelChains) {
		if (chain.program == hash) return &chain;
	}
	return nullptr;
}

[[nodiscard]] constexpr bool IsStoreProgram(uint64_t hash) {
	return hash == VertexProgram || FindPixelChain(hash) != nullptr;
}

// The images a draw's store can reach, by address.
struct Reach {
	std::array<uint64_t, MaxRecords + 1u> addresses {};
	uint32_t                              count = 0;

	[[nodiscard]] bool Holds(uint64_t address) const {
		return std::find(addresses.begin(), addresses.begin() + count, address) !=
		       addresses.begin() + count;
	}
	void Add(uint64_t address) {
		if (address != 0u && !Holds(address)) addresses[count++] = address;
	}
};

[[nodiscard]] constexpr uint64_t BufferBase(const uint32_t* v) {
	return uint64_t {v[0]} | (uint64_t {v[1] & 0xffffu} << 32u);
}
[[nodiscard]] constexpr uint32_t BufferStride(const uint32_t* v) {
	return (v[1] >> 16u) & 0x3fffu;
}
[[nodiscard]] constexpr uint64_t ImageAddress(uint32_t dword0, uint32_t dword1) {
	return (uint64_t {dword0} | (uint64_t {dword1 & 0xffu} << 32u)) << 8u;
}

// False when it can't be known: a read failed (`read(address, data, bytes)` returns false), a link
// in the chain is null, the list is longer than MaxRecords or has no stride, or no image is
// reached. The caller then binds every candidate. `read` must hand back the bytes as the GPU left
// them, not what guest memory holds of bytes the GPU may have written.
template <typename Read>
[[nodiscard]] bool FindReach(uint64_t program, std::span<const uint32_t> user_data,
                             uint32_t user_data_base, Read&& read, Reach& reach) {
	const bool  vertex = program == VertexProgram;
	const auto* chain  = vertex ? nullptr : FindPixelChain(program);
	reach.count        = 0;
	if (!vertex && chain == nullptr) return false;
	if (user_data.size() + user_data_base < (vertex ? 39u : chain->table + 4u) ||
	    user_data_base > (vertex ? 8u : 0u))
		return false;
	const auto     reg        = [&](uint32_t r) { return user_data.data() + (r - user_data_base); };
	const uint32_t slot_field = vertex ? 0x94u : chain->slot;
	uint32_t       global[4] {};
	if (vertex) {
		if (!read(uint64_t {*reg(36)} | (uint64_t {*reg(37) & 0xffffu} << 32u), global,
		          sizeof(global)))
			return false;
	} else {
		std::copy_n(reg(chain->table), 4, global);
	}
	uint32_t registry[4] {}, manager[4] {};
	if (BufferBase(global) == 0u) return false;
	if (!read(BufferBase(global) + 1600u, registry, sizeof(registry)) ||
	    !read(BufferBase(global) + 1376u, manager, sizeof(manager)))
		return false;
	const uint32_t* list = reg(vertex ? 8u : 0u);
	const uint32_t* heap = reg(vertex ? 12u : 4u);
	// A null link isn't the layout the disassembly shows: not known, so every candidate is bound.
	if (BufferBase(registry) == 0u || BufferBase(manager) == 0u || BufferBase(list) == 0u ||
	    BufferBase(heap) == 0u)
		return false;
	const auto add = [&](uint32_t material) {
		uint32_t place = 0, slot = 0, image[2] {};
		if (material < registry[2] &&
		    !read(BufferBase(registry) + material * 96ull + 28u, &place, sizeof(place)))
			return false;
		if (place * 16ull + slot_field + 4u <=
		        uint64_t {manager[2]} * std::max(BufferStride(manager), 1u) &&
		    !read(BufferBase(manager) + place * 16ull + slot_field, &slot, sizeof(slot))) {
			return false;
		}
		if (!read(BufferBase(heap) + slot * 32ull, image, sizeof(image))) return false;
		reach.Add(ImageAddress(image[0], image[1]));
		return true;
	};
	const auto stride = BufferStride(list);
	if (stride < 12u || list[2] > MaxRecords) return false;
	for (uint32_t record = 0; record < list[2]; ++record) {
		uint32_t material = 0;
		if (!read(BufferBase(list) + uint64_t {record} * stride + 8u, &material,
		          sizeof(material)) ||
		    !add(material >> 18u))
			return false;
	}
	// Reaching no image at all would null every candidate: take it as not known instead.
	return add(0u) && reach.count != 0u;
}

// `narrowed` becomes `values` with every candidate over another image a null descriptor. `kept`
// lists the ranks that aren't null, so that the next call only touches those and the candidates
// that are in reach then.
template <class Value>
void ReachRanks(std::span<const Value> values, const Reach& reach, uint32_t begin, uint32_t end,
                std::vector<uint32_t>& ranks) {
	ranks.clear();
	auto       sorted = reach.addresses;
	const auto finish = sorted.begin() + reach.count;
	if (reach.count > 4) std::sort(sorted.begin(), finish);
	for (uint32_t rank = begin; rank < end; ++rank) {
		const auto& value   = values[rank];
		const auto  address = ImageAddress(value.dwords[0], value.dwords[1]);
		if (reach.count > 4 ? std::binary_search(sorted.begin(), finish, address)
		                    : reach.Holds(address))
			ranks.push_back(rank);
	}
}
template <class Value>
void ApplyReachRanks(std::span<const Value>                      values,
                     const std::array<std::vector<uint32_t>, 2>& parts,
                     std::vector<Value>& narrowed, std::vector<uint32_t>& kept) {
	Value null {};
	if (!values.empty()) null.dword_count = values[0].dword_count;
	if (narrowed.size() != values.size())
		narrowed.assign(values.size(), null);
	else
		for (auto rank: kept)
			narrowed[rank] = null;
	kept.clear();
	for (const auto& part: parts)
		for (auto rank: part) {
			narrowed[rank] = values[rank];
			kept.push_back(rank);
		}
}

template <class Value>
class RankMemo {
public:
	// Bounded by the caller's fixed entry array and this entry limit.
	static constexpr size_t MaxCandidates = 32768;
	bool Lookup(std::span<const Value> values, const Reach& reach, std::vector<uint32_t>& ranks) {
		if (values.size() > MaxCandidates) return false;
		auto key = reach.addresses;
		std::sort(key.begin(), key.begin() + reach.count);
		bool same = valid && source.size() == values.size();
		if (same) {
			if constexpr (std::has_unique_object_representations_v<Value>)
				same = values.empty() ||
				       std::memcmp(source.data(), values.data(), values.size_bytes()) == 0;
			else
				same = std::equal(source.begin(), source.end(), values.begin());
		}
		if (same && count == reach.count && key == addresses) {
			ranks = kept;
			return true;
		}
		if (!same) {
			source.assign(values.begin(), values.end());
			index.clear();
			ReachRanks(values, reach, 0, static_cast<uint32_t>(values.size()), kept);
		} else {
			if (index.empty()) {
				index.reserve(values.size());
				for (uint32_t i = 0; i < values.size(); ++i)
					index.emplace_back(ImageAddress(values[i].dwords[0], values[i].dwords[1]), i);
				std::sort(index.begin(), index.end());
			}
			kept.clear();
			for (uint32_t i = 0; i < reach.count; ++i) {
				const auto first =
				    std::lower_bound(index.begin(), index.end(), std::pair {key[i], uint32_t {0}});
				for (auto it = first; it != index.end() && it->first == key[i]; ++it)
					kept.push_back(it->second);
			}
			std::sort(kept.begin(), kept.end());
		}
		addresses = key;
		count     = reach.count;
		valid     = true;
		ranks     = kept;
		return true;
	}

private:
	bool                                       valid = false;
	uint32_t                                   count = 0;
	std::array<uint64_t, MaxRecords + 1>       addresses {};
	std::vector<Value>                         source;
	std::vector<std::pair<uint64_t, uint32_t>> index;
	std::vector<uint32_t>                      kept;
};
template <class Value>
void ApplyRanks(std::span<const Value> values, std::span<const uint32_t> ranks,
                std::vector<Value>& narrowed, std::vector<uint32_t>& kept) {
	Value null {};
	if (!values.empty()) null.dword_count = values[0].dword_count;
	if (narrowed.size() != values.size())
		narrowed.assign(values.size(), null);
	else
		for (auto rank: kept)
			narrowed[rank] = null;
	kept.assign(ranks.begin(), ranks.end());
	for (auto rank: kept)
		narrowed[rank] = values[rank];
}

template <typename Value>
void Narrow(std::span<const Value> values, const Reach& reach, std::vector<Value>& narrowed,
            std::vector<uint32_t>& kept) {
	Value null {};
	if (!values.empty()) null.dword_count = values[0].dword_count;
	if (narrowed.size() != values.size()) {
		narrowed.assign(values.size(), null);
	} else {
		for (const auto rank: kept)
			narrowed[rank] = null;
	}
	kept.clear();
	auto       sorted = reach.addresses;
	const auto end    = sorted.begin() + reach.count;
	if (reach.count > 4) std::sort(sorted.begin(), end);
	const auto holds = [&](uint64_t address) {
		return reach.count > 4 ? std::binary_search(sorted.begin(), end, address)
		                       : reach.Holds(address);
	};
	for (uint32_t rank = 0; rank < values.size(); ++rank) {
		const auto& value = values[rank];
		if (!holds(ImageAddress(value.dwords[0], value.dwords[1]))) continue;
		narrowed[rank] = value;
		kept.push_back(rank);
	}
}

} // namespace Libs::Graphics::WolverineStores

#endif // EMULATOR_SRC_GRAPHICS_HOST_GPU_RENDERER_PIPELINE_WOLVERINESTORES_H_
