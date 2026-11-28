#include "common/memoryDiagnostics.h"
#include "common/subsystemMemory.h"
#include "common/smallVector.h"
#include <atomic>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

namespace D = Common::MemoryDiagnostics;

static void Check(bool result, const char* message) {
    if (!result) { std::fprintf(stderr, "%s\n", message); std::abort(); }
}

int main() {
    const auto* prefix = std::getenv("KYTY_MEMORY_DIAGNOSTICS_CSV");
    Check(prefix && *prefix, "test requires a unique CSV prefix");
    const std::string path = std::string(prefix) + ".test.csv";
    Check(D::UnusedBlockBytes(4096, 1024) == 3072, "unused block calculation");
    Check(D::UnusedBlockBytes(0, 1) == 0, "inconsistent counter underflow");
    Check(D::UnusedBlockBytes(2048, 2048) == 0, "full block calculation");
    std::atomic<unsigned> samples{0};
    auto sampler = D::Start(".test.csv", "steady_ms,unix_ms,value", [&](std::ofstream& out) {
        out << D::SteadyMs() << ',' << D::UnixMs() << ',' << ++samples << '\n';
    });
    for (unsigned i = 0; samples.load() < 2 && i < 50; ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    sampler = {};
    const auto stopped = samples.load();
    Check(stopped >= 2, "sampler failed to collect periodic samples");
    std::ifstream in(path);
    std::string line;
    Check(bool(std::getline(in, line)) && line == "steady_ms,unix_ms,value", "header missing");
    unsigned rows = 0;
    while (std::getline(in, line)) ++rows;
    Check(rows == stopped, "sampler lost a completed row");
    in.close();
    std::filesystem::remove(path);
    Check(samples.load() == stopped, "sampler continued after join");
    namespace M = Common::SubsystemMemory;
    {
        M::Live a, b;
        a.Start(M::TemporaryUploads, 256);
        b.Start(M::TemporaryUploads, 512);
        Check(M::gauges[M::TemporaryUploads].bytes == 768, "live upload sum");
        Check(M::gauges[M::TemporaryUploads].objects == 2, "live object count");
        a.Clear();
        Check(M::gauges[M::TemporaryUploads].bytes == 512, "lifetime release");
    }
    Check(M::gauges[M::TemporaryUploads].bytes == 0, "live allocations remained after destruction");
    Check(M::gauges[M::TemporaryUploads].peak_bytes == 768, "peak lost after release");
    M::Set(M::ShaderPlans, 4096, 10);
    Check(M::gauges[M::ShaderPlans].updated != 0, "producer timestamp missing");
    Common::SmallVector<uint32_t, 3> inline_entries;
    for (unsigned i = 0; i < 3; ++i) inline_entries.push_back(i);
    Check(inline_entries.HeapStorageBytes() == 0, "inline storage charged as heap");
    inline_entries.push_back(3);
    Check(inline_entries.HeapStorageBytes() >= 4*sizeof(uint32_t), "heap growth not accounted");
    auto subsystems = M::StartSampler();
    std::this_thread::sleep_for(std::chrono::milliseconds(250));
    subsystems = {};
    const std::string subpath = std::string(prefix) + ".subsystems.csv";
    std::ifstream sub(subpath);
    Check(bool(std::getline(sub, line)) && line.find("producer_steady_ms") != std::string::npos, "subsystem CSV header");
    bool found = false;
    while (std::getline(sub, line))
        if (line.find(",temporary_uploads,logical_resource_bytes,0,0,768,") != std::string::npos) found = true;
    Check(found, "released allocation peak missing from CSV");
    sub.close(); std::filesystem::remove(subpath);
    std::puts("MemoryDiagnosticsTests: PASS");
}
