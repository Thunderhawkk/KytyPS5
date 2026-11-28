#pragma once
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace Libs::Graphics::ImageHeapVersions {
inline constexpr unsigned MaxVersions = 8;
inline constexpr unsigned NoVersion   = MaxVersions;
// Every version receives each changed key once, using the final shadow value.
// The key is binding*65536+slot. A byte mask avoids per-change hash allocations.
class State {
public:
	void Initialize(unsigned count, size_t keys) {
		m_count = count;
		m_masks.assign(keys, 0);
	}
	unsigned Count() const { return m_count; }
	void     Change(uint32_t key) {
		auto& mask = m_masks.at(key);
		for (unsigned i = 0; i < m_count; ++i) {
			const auto bit = uint8_t(1u << i);
			if (!(mask & bit)) {
				m_dirty[i].push_back(key);
				mask |= bit;
			}
		}
	}
	const std::vector<uint32_t>& Dirty(unsigned i) const { return m_dirty[i]; }
	void                         Applied(unsigned i) {
		const auto bit = uint8_t(1u << i);
		for (auto key: m_dirty[i])
			m_masks[key] &= uint8_t(~bit);
		m_dirty[i].clear();
	}
	unsigned Current() const { return m_current; }
	uint64_t LastUse(unsigned i) const { return m_ticks[i]; }
	// Only a completed version may be modified. Prefer the one with least
	// delta work; unchanged current versions may be bound while in flight.
	unsigned Writable(uint64_t completed) const {
		unsigned best = NoVersion;
		for (unsigned i = 0; i < m_count; ++i) {
			if (m_ticks[i] > completed) continue;
			if (best == NoVersion || m_dirty[i].size() < m_dirty[best].size()) best = i;
		}
		return best;
	}
	unsigned Select(uint64_t completed) const {
		if (m_current != NoVersion && m_dirty[m_current].empty()) return m_current;
		return Writable(completed);
	}
	uint64_t Oldest() const {
		return *std::min_element(m_ticks.begin(), m_ticks.begin() + m_count);
	}
	void Bound(unsigned i, uint64_t tick) {
		m_current  = i;
		m_ticks[i] = std::max(m_ticks[i], tick);
	}

private:
	unsigned                                       m_count = 0, m_current = NoVersion;
	std::array<uint64_t, MaxVersions>              m_ticks {};
	std::array<std::vector<uint32_t>, MaxVersions> m_dirty {};
	std::vector<uint8_t>                           m_masks;
};
} // namespace Libs::Graphics::ImageHeapVersions
