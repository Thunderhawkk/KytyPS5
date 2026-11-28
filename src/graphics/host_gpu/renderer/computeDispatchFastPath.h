#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <optional>

namespace Libs::Graphics::ComputeDispatchFastPath {

inline bool Enabled() {
	static const bool enabled = [] {
		const auto* value = std::getenv("KYTY_COMPUTE_OPTIMIZE");
		return value == nullptr || std::strcmp(value, "0") != 0;
	}();
	return enabled;
}

// Only caches immutable decisions made by the canonical hash-keyed classifier.
// Never caches live shader resources, guest memory or a pipeline handle.
template <std::size_t N = 256>
class ClassificationCache {
	static_assert(N > 0 && (N & (N - 1)) == 0);
	struct Entry {
		uint64_t hash  = 0;
		bool     value = false;
		bool     valid = false;
	};
	std::array<Entry, N> entries {};
	static std::size_t   Index(uint64_t hash) { return (hash ^ (hash >> 32)) & (N - 1); }

public:
	std::optional<bool> Find(uint64_t hash) const {
		const auto& entry = entries[Index(hash)];
		if (entry.valid && entry.hash == hash) return entry.value;
		return std::nullopt;
	}
	void Store(uint64_t hash, bool value) { entries[Index(hash)] = {hash, value, true}; }
};

} // namespace Libs::Graphics::ComputeDispatchFastPath
