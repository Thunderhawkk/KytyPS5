// Use exactly the same XXH3 implementation as Kyty, without Python packages.
#define XXH_INLINE_ALL
#include "xxhash.h"
#include <cstddef>
#include <cstdint>
#ifdef _WIN32
#define OFFLINE_EXPORT __declspec(dllexport)
#else
#define OFFLINE_EXPORT __attribute__((visibility("default")))
#endif
extern "C" OFFLINE_EXPORT uint64_t offline_xxh3(const void* data, size_t bytes){
    return XXH3_64bits(data,bytes);
}
