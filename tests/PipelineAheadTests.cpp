#include "graphics/host_gpu/renderer/pipeline/pipelineAhead.h"

#include <array>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <mutex>
#include <thread>
#include <vector>

namespace {

using Libs::Graphics::AheadTranslation;
using Libs::Graphics::AheadWorkerCount;

void Check(bool value, const char *message) {
  if (!value) {
    std::fprintf(stderr, "PipelineAheadTests: failed: %s\n", message);
    std::abort();
  }
}

void TestWorkerCount() {
  using Libs::Graphics::StartupWorkerCount;
  Check(AheadWorkerCount(0)==1 && AheadWorkerCount(8)==1,"small machine budget");
  Check(AheadWorkerCount(16)==2 && StartupWorkerCount(16)==1,"5800X gameplay budget");
  Check(AheadWorkerCount(32)==4 && StartupWorkerCount(32)==2,"large machine budget");
  for(uint32_t threads=1;threads<=256;threads++){
    Check(AheadWorkerCount(threads)>=1 && AheadWorkerCount(threads)<=4,"ahead cap");
    Check(StartupWorkerCount(threads)>=1 && StartupWorkerCount(threads)<=2,"startup cap");
    if(threads>=8)Check(AheadWorkerCount(threads)+StartupWorkerCount(threads)<=threads/2,"guest reservation");
  }
}

void TestTranslationSteps() {
  using Step = AheadTranslation<int>::Step;
  AheadTranslation<int> program;
  Check(program.Peek() == Step::Waiting, "an untranslated program is not ready for the scanner");
  Check(program.Take(1) == Step::Translate, "the first item does not translate");
  Check(program.Peek() == Step::Waiting, "a program being translated is ready for the scanner");
  Check(program.Take(2) == Step::Waiting && program.Take(3) == Step::Waiting, "items do not wait on the translation");
  const auto waiting = program.Finish(true);
  Check(waiting.size() == 2 && waiting[0] == 2 && waiting[1] == 3, "the waiting items are not returned in order");
  Check(program.Ready() && program.Take(4) == Step::Ready && program.Peek() == Step::Ready, "a translated program is not ready");
  Check(program.Finish(true).empty(), "items are returned twice");

  AheadTranslation<int> failed;
  Check(failed.Take(1) == Step::Translate && failed.Take(2) == Step::Waiting, "the failing program is not translated once");
  const auto released = failed.Finish(false);
  Check(released.size() == 1 && released[0] == 2, "the items waiting on a failed translation are kept");
  Check(failed.Unsupported() && failed.Take(3) == Step::Unsupported && failed.Peek() == Step::Unsupported,
        "a failed translation is not unsupported");

  // An exit found while it was translated (a materialization the registers break) wins over the translation.
  AheadTranslation<int> broken;
  Check(broken.Take(1) == Step::Translate, "the broken program is not translated");
  broken.SetUnsupported();
  (void)broken.Finish(true);
  Check(broken.Take(2) == Step::Unsupported && !broken.Ready(), "unsupported is lost by a later Finish");
}

// The workers' protocol of PipelineCache::Ahead::TakeProgram: one queue under one lock, items that wait put back at
// the front once the translation is done. Every item is prepared once, and every program translated once.
void TestTranslationWorkers() {
  constexpr uint32_t Programs = 5;
  constexpr uint32_t Items    = 400;
  constexpr uint32_t Workers  = 8;
  struct Item {
    uint32_t program = 0;
    uint32_t id      = 0;
  };
  std::mutex                                     mutex;
  std::condition_variable                        changed;
  std::deque<Item>                               jobs;
  std::array<AheadTranslation<Item>, Programs>   programs;
  std::array<uint32_t, Programs>                 translations {};
  std::vector<uint32_t>                          prepared(Items, 0);
  uint32_t                                       left = Items;
  for (uint32_t id = 0; id < Items; id++) jobs.push_back({id % Programs, id});

  const auto work = [&] {
    for (;;) {
      Item item;
      {
        std::unique_lock lock(mutex);
        changed.wait(lock, [&] { return left == 0 || !jobs.empty(); });
        if (left == 0) return;
        item = jobs.front();
        jobs.pop_front();
      }
      auto &program = programs[item.program];
      using Step    = AheadTranslation<Item>::Step;
      Step step;
      {
        std::lock_guard lock(mutex);
        step = program.Take(item);
      }
      if (step == Step::Waiting) continue;
      if (step == Step::Translate) {
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
        std::lock_guard lock(mutex);
        translations[item.program]++;
        auto waiting = program.Finish(true);
        jobs.insert(jobs.begin(), waiting.begin(), waiting.end());
      }
      {
        std::lock_guard lock(mutex);
        prepared[item.id]++;
        left--;
      }
      changed.notify_all();
    }
  };
  std::vector<std::thread> threads;
  for (uint32_t i = 0; i < Workers; i++) threads.emplace_back(work);
  for (auto &thread : threads) thread.join();

  for (uint32_t i = 0; i < Programs; i++) Check(translations[i] == 1, "a program was translated more than once");
  for (uint32_t id = 0; id < Items; id++) Check(prepared[id] == 1, "an item was lost or prepared twice");
  Check(jobs.empty(), "items are left in the queue");
}

} // namespace

int main() {
  TestWorkerCount();
  TestTranslationSteps();
  TestTranslationWorkers();
  std::printf("PipelineAheadTests: ok\n");
  return 0;
}
