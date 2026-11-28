#ifndef EMULATOR_SRC_GRAPHICS_HOST_GPU_RENDERER_PIPELINE_PIPELINEAHEAD_H_
#define EMULATOR_SRC_GRAPHICS_HOST_GPU_RENDERER_PIPELINE_PIPELINEAHEAD_H_

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <utility>
#include <vector>

namespace Libs::Graphics {

// Graphics and compute ahead (pipelineCache.cpp): the parts that need no GPU, apart for their
// tests.

// Gameplay compilation is opportunistic, not a batch build. Reserve CPU
// capacity for the guest, driver and renderer. Explicit overrides remain available.
constexpr uint32_t AheadWorkerCount(uint32_t hardware_threads) {
	return std::clamp(hardware_threads / 8u, 1u, 4u);
}
constexpr uint32_t StartupWorkerCount(uint32_t hardware_threads) {
	return std::clamp(hardware_threads / 16u, 1u, 2u);
}
inline uint32_t GameplayWorkerOverride(const char* name, uint32_t fallback) {
	const auto* value = std::getenv(name);
	if (!value || !*value) return fallback;
	char*      end   = nullptr;
	const auto count = std::strtoul(value, &end, 10);
	return end != value && !*end && count >= 1 && count <= 64 ? static_cast<uint32_t>(count)
	                                                          : fallback;
}

// One translation of a shader program among the scanner and the workers. The first item to need it
// on a worker translates it; the items that need it meanwhile wait here, and are queued again once
// it is done, instead of translating it a second time or holding a worker. The scanner never
// translates: it hands the item over. Every call is under the owner's lock; the translation itself
// is not.
template <typename Item>
class AheadTranslation {
public:
	enum class Step : uint8_t {
		Ready,       // translated: go on
		Translate,   // this caller translates it, then calls Finish
		Waiting,     // being translated: the item waits here
		Unsupported, // the translation failed or cannot be done ahead
	};

	[[nodiscard]] Step Take(Item item) {
		if (m_unsupported) return Step::Unsupported;
		if (m_ready) return Step::Ready;
		if (m_translating) {
			m_waiting.push_back(std::move(item));
			return Step::Waiting;
		}
		m_translating = true;
		return Step::Translate;
	}
	// Without an item (the scanner's thread): Waiting means "not translated yet", and nothing is
	// kept.
	[[nodiscard]] Step Peek() const {
		if (m_unsupported) return Step::Unsupported;
		return m_ready ? Step::Ready : Step::Waiting;
	}
	// The translation is done, or failed: the items that waited, to be queued again.
	[[nodiscard]] std::vector<Item> Finish(bool supported) {
		m_translating = false;
		m_unsupported = m_unsupported || !supported;
		m_ready       = !m_unsupported;
		return std::exchange(m_waiting, {});
	}
	// A program that cannot be built ahead, found outside a translation.
	void SetUnsupported() { m_unsupported = true; }

	[[nodiscard]] bool Ready() const { return m_ready; }
	[[nodiscard]] bool Unsupported() const { return m_unsupported; }

private:
	bool              m_ready       = false;
	bool              m_translating = false;
	bool              m_unsupported = false;
	std::vector<Item> m_waiting;
};

} // namespace Libs::Graphics

#endif // EMULATOR_SRC_GRAPHICS_HOST_GPU_RENDERER_PIPELINE_PIPELINEAHEAD_H_
