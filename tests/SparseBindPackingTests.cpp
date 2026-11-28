#include "graphics/host_gpu/renderer/sparseBindPacking.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace {
using Libs::Graphics::SparseBindPacking::Append;

struct Bind {
    uint64_t offset, size, memory, memory_offset;
    uint32_t flags;
    bool operator==(const Bind&) const = default;
};
struct Info {
    uint64_t resource;
    uint32_t bindCount;
    const Bind* pBinds;
};

void Check(bool ok, const char* message) {
    if (!ok) {
        std::fprintf(stderr, "SparseBindPackingTests: %s\n", message);
        std::abort();
    }
}

void Verify(const std::vector<std::pair<uint64_t, Bind>>& original, size_t expected_groups) {
    std::vector<Bind> entries;
    std::vector<Info> groups;
    entries.reserve(original.size());
    for (const auto& [resource, bind] : original)
        Append(groups, entries, resource, &Info::resource, bind);
    Check(groups.size() == expected_groups, "incorrect grouping");
    size_t cursor = 0;
    for (const auto& group : groups) {
        for (uint32_t i = 0; i < group.bindCount; ++i) {
            Check(cursor < original.size(), "too many entries");
            Check(group.resource == original[cursor].first, "resource order changed");
            Check(group.pBinds[i] == original[cursor].second, "bind fields changed");
            ++cursor;
        }
    }
    Check(cursor == original.size(), "missing entries");
}
}

int main() {
    Verify({}, 0);
    Verify({{1, {0, 64, 9, 0, 0}}}, 1);
    // Preserve mixed-resource order, memory offsets, metadata and null unbinds.
    Verify({{1, {0, 64, 9, 0, 0}}, {1, {64, 64, 9, 0, 1}},
            {2, {0, 64, 8, 128, 0}}, {1, {0, 64, 0, 0, 0}},
            {1, {0, 64, 7, 256, 0}}}, 3);
    // A sparse page table aliases thousands of virtual pages to the same physical page.
    // They must remain distinct entries even when represented by one resource group.
    std::vector<std::pair<uint64_t, Bind>> zero_pages;
    for (uint64_t page = 0; page < 43776; ++page)
        zero_pages.push_back({3, {page * 65536, 65536, 12, 0, 0}});
    Verify(zero_pages, 1);
    std::puts("SparseBindPackingTests: PASS");
}
