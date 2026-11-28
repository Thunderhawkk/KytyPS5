#include "graphics/host_gpu/renderer/computeDispatchFastPath.h"
#include "graphics/host_gpu/renderer/pipeline/bufferRebindReuse.h"
#include <array>
#include <cstdio>
#include <cstdlib>

using Libs::Graphics::ComputeDispatchFastPath::ClassificationCache;

static void Check(bool ok, const char* message) {
    if (!ok) { std::fprintf(stderr, "%s\n", message); std::abort(); }
}

int main() {
    ClassificationCache<4> cache;
    Check(!cache.Find(0).has_value(), "zero hash is not an initialized cache entry");
    cache.Store(0, false);
    Check(cache.Find(0) == false, "false classifier result was lost");
    cache.Store(1, true);
    Check(cache.Find(1) == true, "true classifier result was lost");
    cache.Store(5, false);
    Check(!cache.Find(1).has_value(), "collision returned a different shader result");
    Check(cache.Find(5) == false, "collision replacement failed");
    cache.Store(0x100000001ull, true);
    Check(cache.Find(0x100000001ull) == true, "high hash bits not preserved");
    Check(!cache.Find(0).has_value(), "full hash comparison failed");
    for (uint64_t hash = 0; hash < 100000; ++hash) {
        cache.Store(hash, (hash & 1) != 0);
        Check(cache.Find(hash) == ((hash & 1) != 0), "cache result mismatch");
    }
    Libs::Graphics::BufferRebindReuse::UploadMemo<uint64_t> upload;
    int stream_a = 0, stream_b = 0;
    std::array<uint32_t, 4> words{1, 2, 3, 4};
    Check(!upload.Find(1, &stream_a, words), "uninitialized upload hit");
    upload.Store(1, &stream_a, words, 256);
    Check(upload.Find(1, &stream_a, words) == 256, "identical payload missed");
    Check(!upload.Find(2, &stream_a, words), "expired tick was reused");
    Check(!upload.Find(1, &stream_b, words), "other stream owner was reused");
    words[3] = 5;
    Check(!upload.Find(1, &stream_a, words), "changed payload reused stale data");
    words[3] = 4;
    Check(!upload.Find(1, &stream_a, std::span(words).first(3)), "different length reused");
    upload.Clear(); // GPU-filled or oversized upload invalidates the memo.
    Check(!upload.Find(1, &stream_a, words), "invalidated upload reused");
    std::vector<uint32_t> large(4097);
    upload.Store(1, &stream_a, large, 512);
    Check(!upload.Find(1, &stream_a, large), "oversized payload was retained");
    std::puts("ComputeDispatchFastPathTests: PASS");
}
