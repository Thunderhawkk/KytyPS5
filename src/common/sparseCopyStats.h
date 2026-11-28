#pragma once
#include <cstdint>
namespace Common {
// Bytes supplied to a real CopySparseMemory transfer. Guest-view backing is
// distinct from reads through the shared backing store; it is not private RAM.
struct SparseCopyStats {
	uint64_t backing_bytes       = 0;
	uint64_t private_bytes       = 0;
	uint64_t mapped_view_bytes   = 0;
	uint64_t unmapped_zero_bytes = 0;
};
} // namespace Common
