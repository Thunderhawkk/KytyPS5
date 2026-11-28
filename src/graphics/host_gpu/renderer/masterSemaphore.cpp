#include "graphics/host_gpu/renderer/masterSemaphore.h"

#include "common/assert.h"
#include "common/debugCounters.h"
#include "common/logging/log.h"
#include "graphics/guest_gpu/gpuActivity.h"
#include "graphics/host_gpu/graphicContext.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cinttypes>
#include <cstdio>

namespace Libs::Graphics {

MasterSemaphore::MasterSemaphore(GraphicContext& graphics, bool track_submissions)
    : m_graphics(graphics), m_track_submissions(track_submissions) {
	vk::SemaphoreTypeCreateInfo type_info {};
	type_info.semaphoreType = vk::SemaphoreType::eTimeline;
	type_info.initialValue  = 0;

	vk::SemaphoreCreateInfo create_info {};
	create_info.pNext = &type_info;

	const auto result = m_graphics.device.createSemaphore(&create_info, nullptr, &m_semaphore);
	EXIT_NOT_IMPLEMENTED(result != vk::Result::eSuccess || m_semaphore == nullptr);
}

MasterSemaphore::~MasterSemaphore() {
	if (m_semaphore != nullptr) {
		m_graphics.device.destroySemaphore(m_semaphore, nullptr);
	}
}

void MasterSemaphore::MarkSubmitted() {
	if (GpuActivity::enabled && m_track_submissions)
		GpuActivity::vk_submitted.fetch_add(1, std::memory_order_relaxed);
}

void MasterSemaphore::Refresh() {
	uint64_t           counter = 0;
	GpuActivity::Scope diagnostic(GpuActivity::SemaphorePoll);
	const auto         result = m_graphics.device.getSemaphoreCounterValue(m_semaphore, &counter);
	diagnostic.Finish();
	if (result != vk::Result::eSuccess) {
		std::fprintf(stderr, "vkGetSemaphoreCounterValue failed: %s (%d), known=%" PRIu64 "\n",
		             vk::to_string(result).c_str(), static_cast<int>(result), KnownGpuTick());
		std::fflush(stderr);
	}
	EXIT_NOT_IMPLEMENTED(result != vk::Result::eSuccess);

	auto known = m_gpu_tick.load(std::memory_order_acquire);
	while (known < counter) {
		if (m_gpu_tick.compare_exchange_weak(known, counter, std::memory_order_release,
		                                     std::memory_order_relaxed)) {
			if (GpuActivity::enabled && m_track_submissions)
				GpuActivity::vk_completed.fetch_add(counter - known, std::memory_order_relaxed);
			break;
		}
	}
}

void MasterSemaphore::Wait(uint64_t tick) {
	if (IsFree(tick)) {
		return;
	}
	Refresh();
	if (IsFree(tick)) {
		return;
	}

	vk::SemaphoreWaitInfo wait_info {};
	wait_info.semaphoreCount = 1;
	wait_info.pSemaphores    = &m_semaphore;
	wait_info.pValues        = &tick;

	Common::DebugCounters::ScopedTimer timer(Common::DebugCounters::Counter::GpuWaits,
	                                         Common::DebugCounters::Counter::GpuWaitNs);
	GpuActivity::Scope                 diagnostic(GpuActivity::TimelineWait);
	const auto result = m_graphics.device.waitSemaphores(&wait_info, UINT64_MAX);
	diagnostic.Finish();
	if (result != vk::Result::eSuccess) {
		std::fprintf(stderr,
		             "vkWaitSemaphores failed: %s (%d), target=%" PRIu64 ", known=%" PRIu64
		             ", next=%" PRIu64 "\n",
		             vk::to_string(result).c_str(), static_cast<int>(result), tick, KnownGpuTick(),
		             CurrentTick());
		std::fflush(stderr);
		m_graphics.LogMemoryBudget();
	}
	EXIT_NOT_IMPLEMENTED(result != vk::Result::eSuccess);
	Refresh();
}

} // namespace Libs::Graphics
