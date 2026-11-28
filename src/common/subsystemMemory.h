#pragma once

#include "common/memoryDiagnostics.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <utility>

namespace Common::SubsystemMemory {

// Byte estimates are owned container payload/capacity, not process-private
// commit. Logical/mapped Vulkan resource sizes are separate, never summed into
// CPU estimates. A zero timestamp means the producer has not sampled yet.
enum Metric : unsigned {
	ShaderPlans,
	ShaderScratch,
	ShaderSnapshots,
	ShaderReplayLogs,
	ShaderPermutations,
	ShaderConstants,
	ShaderSpecializations,
	AheadReadyModules,
	AheadReadyPlans,
	AheadResults,
	AheadSpent,
	AheadPrograms,
	AheadJobs,
	AheadTemplates,
	GraphicsPipelines,
	ComputePipelines,
	ReadyPipelines,
	DriverCacheInput,
	DriverCacheSerialized,
	StageIndex,
	BufferSlots,
	BufferPageTable,
	BufferSparseMetadata,
	BufferMapped,
	BufferLogical,
	BufferConstants,
	TextureSlots,
	TextureMetadata,
	TexturePageTable,
	TexturePageEntries,
	TemporaryUploads,
	TemporaryDownloads,
	DeferredBuffers,
	DeferredImages,
	DeferredCallbacks,
	DriverCacheMappedInput,
	AheadReclaimed,
	AheadInlineReclaim,
	AheadDroppedResults,
	AheadDroppedReadyPlans,
	AheadDroppedReadyModules,
	StagingOverflowCapacity,
	StagingOverflowUsed,
	Count
};
inline constexpr std::array<const char*, Count> Names {"shader_plans",
                                                       "shader_scratch",
                                                       "shader_snapshots",
                                                       "shader_replay_logs",
                                                       "shader_permutations",
                                                       "shader_constants",
                                                       "shader_specializations",
                                                       "ahead_ready_modules",
                                                       "ahead_ready_plans",
                                                       "ahead_results",
                                                       "ahead_spent",
                                                       "ahead_programs",
                                                       "ahead_jobs",
                                                       "ahead_templates",
                                                       "graphics_pipelines",
                                                       "compute_pipelines",
                                                       "ready_pipelines",
                                                       "driver_cache_input",
                                                       "driver_cache_serialized",
                                                       "stage_index",
                                                       "buffer_slots",
                                                       "buffer_page_table",
                                                       "buffer_sparse_metadata",
                                                       "buffer_mapped",
                                                       "buffer_logical",
                                                       "buffer_constants",
                                                       "texture_slots",
                                                       "texture_metadata",
                                                       "texture_page_table",
                                                       "texture_page_entries",
                                                       "temporary_uploads",
                                                       "temporary_downloads",
                                                       "deferred_buffers",
                                                       "deferred_images",
                                                       "deferred_callbacks",
                                                       "driver_cache_mapped_input",
                                                       "ahead_reclaimed",
                                                       "ahead_inline_reclaim",
                                                       "ahead_dropped_results",
                                                       "ahead_dropped_ready_plans",
                                                       "ahead_dropped_ready_modules",
                                                       "staging_overflow_capacity",
                                                       "staging_overflow_used"};
inline constexpr const char*                    Kind(Metric m) {
	switch (m) {
		case DriverCacheSerialized: return "serialized_bytes";
		case AheadReclaimed:
		case AheadInlineReclaim:
		case AheadDroppedResults:
		case AheadDroppedReadyPlans:
		case AheadDroppedReadyModules: return "cumulative_host_capacity_estimate";
		case DriverCacheMappedInput: return "mapped_file_bytes";
		case BufferMapped:
		case StagingOverflowCapacity:
		case StagingOverflowUsed: return "mapped_vulkan_bytes";
		case BufferLogical:
		case TemporaryUploads:
		case TemporaryDownloads:
		case DeferredBuffers:
		case DeferredImages: return "logical_resource_bytes";
		default: return "host_capacity_estimate";
	}
}
struct Gauge {
	std::atomic<uint64_t> bytes {}, objects {}, peak_bytes {}, updated {};
};
inline std::array<Gauge, Count> gauges {};
inline bool                     Enabled() {
	static const bool enabled = [] {
		const char* p = std::getenv("KYTY_MEMORY_DIAGNOSTICS_CSV");
		return p && *p;
	}();
	return enabled;
}
inline void Peak(Gauge& g, uint64_t bytes) {
	auto peak = g.peak_bytes.load(std::memory_order_relaxed);
	while (peak < bytes &&
	       !g.peak_bytes.compare_exchange_weak(peak, bytes, std::memory_order_relaxed)) {
	}
}
inline void Set(Metric m, uint64_t bytes, uint64_t objects = 0) {
	if (!Enabled()) return;
	auto& g = gauges[m];
	g.bytes.store(bytes, std::memory_order_relaxed);
	g.objects.store(objects, std::memory_order_relaxed);
	Peak(g, bytes);
	g.updated.store(MemoryDiagnostics::SteadyMs(), std::memory_order_release);
}
inline void Add(Metric m, uint64_t bytes, uint64_t objects = 1) {
	if (!Enabled()) return;
	auto&      g     = gauges[m];
	const auto total = g.bytes.fetch_add(bytes, std::memory_order_relaxed) + bytes;
	g.objects.fetch_add(objects, std::memory_order_relaxed);
	Peak(g, total);
	g.updated.store(MemoryDiagnostics::SteadyMs(), std::memory_order_release);
}
inline void Sub(Metric m, uint64_t bytes, uint64_t objects = 1) {
	if (!Enabled()) return;
	auto& g = gauges[m];
	g.bytes.fetch_sub(bytes, std::memory_order_relaxed);
	g.objects.fetch_sub(objects, std::memory_order_relaxed);
	g.updated.store(MemoryDiagnostics::SteadyMs(), std::memory_order_release);
}
template <class C>
uint64_t Capacity(const C& c) {
	return uint64_t(c.capacity()) * sizeof(typename C::value_type);
}
template <class C>
uint64_t HashPayload(const C& c) {
	return uint64_t(c.size()) * sizeof(typename C::value_type) +
	       uint64_t(c.bucket_count()) * sizeof(void*);
}
// Tracks lifetime across deferred destruction; never owns the allocation.
class Live {
public:
	Live()                       = default;
	Live(const Live&)            = delete;
	Live& operator=(const Live&) = delete;
	~Live() { Clear(); }
	void Start(Metric m, uint64_t bytes) {
		if (!Enabled()) return;
		Clear();
		m_metric = m;
		m_bytes  = bytes;
		m_active = true;
		Add(m, bytes);
	}
	void Clear() {
		if (m_active) {
			Sub(m_metric, m_bytes);
			m_active = false;
		}
	}

private:
	Metric   m_metric = Count;
	uint64_t m_bytes  = 0;
	bool     m_active = false;
};
inline std::jthread StartSampler() {
	return MemoryDiagnostics::Start(
	    ".subsystems.csv",
	    "steady_ms,unix_ms,metric,accounting_kind,bytes,objects,peak_bytes,producer_steady_ms",
	    [](std::ofstream& out) {
		    const auto now = MemoryDiagnostics::SteadyMs(), unix = MemoryDiagnostics::UnixMs();
		    for (unsigned i = 0; i < Count; ++i) {
			    const auto& g       = gauges[i];
			    const auto  updated = g.updated.load(std::memory_order_acquire);
			    out << now << ',' << unix << ',' << Names[i] << ',' << Kind(static_cast<Metric>(i))
			        << ',';
			    if (updated)
				    out << g.bytes.load(std::memory_order_relaxed) << ','
				        << g.objects.load(std::memory_order_relaxed) << ','
				        << g.peak_bytes.load(std::memory_order_relaxed) << ',' << updated;
			    else
				    out << ",,,";
			    out << '\n';
		    }
	    });
}

} // namespace Common::SubsystemMemory
