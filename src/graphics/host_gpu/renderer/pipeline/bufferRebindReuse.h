#pragma once

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <span>
#include <vector>

namespace Libs::Graphics::BufferRebindReuse {

inline bool Enabled() {
	static const bool enabled = [] {
		const char* value = std::getenv("KYTY_BUFFER_REBIND_OPTIMIZE");
		return value == nullptr || std::strcmp(value, "0") != 0;
	}();
	return enabled;
}

// Host-owned, read-only payloads only. A stream ring's current tick cannot
// be overwritten while that tick is recording. Never retain a GPU-filled
// upload, or reuse across a tick/stream owner change. Compare every DWORD.
template <typename Value>
class UploadMemo {
public:
	static constexpr size_t MaxWords = 4096;
	explicit UploadMemo(size_t limit = MaxWords): m_limit(limit) {}
	size_t Limit() const {
		static const bool large = [] {
			const auto* v = std::getenv("KYTY_LARGE_FLAT_UPLOAD_MEMO");
			return !v || v[0] != '0';
		}();
		return large ? m_limit : MaxWords;
	}

	std::optional<Value> Find(uint64_t tick, const void* owner,
	                          std::span<const uint32_t> words) const {
		if (!m_value || tick != m_tick || owner != m_owner || words.empty() ||
		    words.size() != m_words.size())
			return std::nullopt;
		if (std::memcmp(words.data(), m_words.data(), words.size_bytes()) != 0) return std::nullopt;
		return m_value;
	}

	void Store(uint64_t tick, const void* owner, std::span<const uint32_t> words, Value value) {
		if (words.empty() || words.size() > Limit()) {
			Clear();
			return;
		}
		m_words.assign(words.begin(), words.end());
		m_tick  = tick;
		m_owner = owner;
		m_value = value;
	}

	void Clear() { m_value.reset(); }

private:
	size_t                m_limit = MaxWords;
	uint64_t              m_tick  = 0;
	const void*           m_owner = nullptr;
	std::vector<uint32_t> m_words;
	std::optional<Value>  m_value;
};

} // namespace Libs::Graphics::BufferRebindReuse
