#include "graphics/host_gpu/renderer/pipeline/aheadMemoryReclaimer.h"
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <latch>
#include <limits>
#include <vector>
namespace A = Libs::Graphics::AheadMemory;
static void Check(bool condition, const char* message) {
    if (!condition) { std::fprintf(stderr, "%s\n", message); std::abort(); }
}
struct Object {
    std::atomic<unsigned>* destroyed;
    std::latch* entered = nullptr;
    std::latch* release = nullptr;
    ~Object() {
        if (entered) entered->count_down();
        if (release) release->wait();
        destroyed->fetch_add(1);
    }
};
static std::unique_ptr<Object> Make(std::atomic<unsigned>& destroyed,
                                    std::latch* entered = nullptr, std::latch* release = nullptr) {
    auto object = std::make_unique<Object>();
    object->destroyed = &destroyed;
    object->entered = entered;
    object->release = release;
    return object;
}
int main() {
    Check(A::Fits(0, 64, 64), "exact limit");
    Check(!A::Fits(64, 1, 64), "over limit");
    Check(!A::Fits(65, 0, 64), "invalid existing count");
    Check(!A::Fits(10, std::numeric_limits<uint64_t>::max(), 64), "overflow");
    {
        A::RetainedBudget budget(128);
        Check(budget.Replace(0,64),"initial plan charge");
        Check(budget.Replace(0,32),"second plan charge");
        Check(!budget.Replace(64,100),"over-budget replacement");
        Check(budget.Used()==96,"rejected replacement changed budget");
        Check(budget.Replace(64,16),"shrink plan");
        Check(budget.Replace(32,0) && budget.Replace(16,0) && budget.Used()==0,"release");
        std::vector<std::thread> workers;
        for(unsigned i=0;i<8;++i)workers.emplace_back([&]{
            for(unsigned n=0;n<10000;++n){
                if(budget.Replace(0,32)){
                    Check(budget.Used()<=128,"concurrent budget overflow");
                    Check(budget.Replace(32,0),"concurrent release");
                }
            }
        });
        for(auto& t:workers)t.join();
        Check(budget.Used()==0,"budget leaked");
    }
    std::atomic<unsigned> destroyed{0};
    A::Reclaimer<Object> queue(64, 2);
    auto before = Make(destroyed);
    Check(!queue.TryEnqueue(before, 1) && before, "unstarted queue took ownership");
    before.reset();
    queue.Start();
    std::latch entered(1), release(1);
    auto first = Make(destroyed, &entered, &release);
    Check(queue.TryEnqueue(first, 32) && !first, "ownership not transferred");
    entered.wait();
    auto second = Make(destroyed);
    Check(queue.TryEnqueue(second, 32) && !second, "second item rejected");
    auto full = Make(destroyed);
    Check(!queue.TryEnqueue(full, 1) && full, "in-flight bytes ignored");
    full.reset();
    auto count = Make(destroyed);
    Check(!queue.TryEnqueue(count, 0) && count, "in-flight count ignored");
    count.reset();
    Check(queue.Snapshot().bytes == 64 && queue.Snapshot().count == 2, "incorrect outstanding stats");
    release.count_down();
    for (int i = 0; i < 200 && queue.Snapshot().count; ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    auto stats = queue.Snapshot();
    Check(stats.count == 0 && stats.bytes == 0 && stats.freed_count == 2 && stats.freed_bytes == 64,
          "queue failed to drain while producer idle");
    Check(stats.peak == 64, "peak accounting");
    std::vector<std::thread> producers;
    for (int i = 0; i < 4; ++i) producers.emplace_back([&] {
        for (int j = 0; j < 200; ++j) {
            auto object = Make(destroyed);
            queue.TryEnqueue(object, 1);
        }
    });
    for (auto& producer : producers) producer.join();
    queue.Stop();
    stats = queue.Snapshot();
    Check(stats.bytes == 0 && stats.count == 0 && stats.peak <= 64, "shutdown or bound failed");
    Check(destroyed == 805, "lost or double-destroyed object");
    Check(stats.freed_count + stats.inline_count == 805, "ownership accounting");
    auto stopped = Make(destroyed);
    Check(!queue.TryEnqueue(stopped, 1) && stopped, "stopped queue accepted item");
    stopped.reset();
    std::puts("AheadMemoryReclaimerTests: PASS");
}
