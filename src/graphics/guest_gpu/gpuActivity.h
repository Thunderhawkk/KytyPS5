#pragma once

#include "common/dirtyPageProvenance.h"
#include "common/hostStats.h"
#include "common/sparseCopyStats.h"
#include "common/textureRefreshProvenance.h"
#include "graphics/guest_gpu/submissionBatching.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <string>
#include <thread>

namespace Libs::Graphics::GpuActivity {

enum Operation : uint16_t {
	Idle,
	Command,
	Submission,
	Flush,
	Flip,
	Suspend,
	BlockedQueues,
	Draw,
	Dispatch,
	Binding,
	BufferUpload,
	TextureUpload,
	ShaderCompile,
	PipelineCreate,
	QueueSubmit,
	QueueLock,
	TimelineWait,
	FenceWait,
	WaitSent,
	SparseWait,
	RecordingWait,
	QueueIdle,
	DeviceIdle,
	SemaphorePoll,
	Acquire,
	Present,
	BindSparse,
	ComputeSetup,
	ComputeProgram,
	ComputeClear,
	ComputePipeline,
	ComputePrepare,
	ComputeBuffers,
	ComputeIndirectTargets,
	ComputeBda,
	ComputeImages,
	ComputeRebind,
	ComputeCommit,
	ComputeRecord,
	ComputeFinish,
	StagingRingWait,
	StreamRingWait,
	DownloadRingWait,
	TextureRingWait,
	HeapVersionWait,
	HeapVersionUpdate,
	Packet = 256
};
inline const bool            enabled = std::getenv("KYTY_GPU_ACTIVITY_CSV") != nullptr;
inline std::atomic<uint64_t> active {};
inline std::atomic<uint32_t> queued {};
inline std::atomic<uint64_t> last_flip {}, guest_queue_ns {}, guest_queue_count {},
    record_queue_ns {}, record_queue_count {}, gpu_ns {}, gpu_count {};
inline std::atomic<uint32_t> record_queued {};
inline std::atomic<uint64_t> vk_submitted {}, vk_completed {}, sparse_entries {}, sparse_groups {};
inline std::atomic<uint64_t> rebind_calls {}, rebind_upload_hits {}, rebind_upload_bytes {},
    rebind_invalidate_fast {}, rebind_pages_avoided {};
inline std::atomic<uint64_t> ring_watches {}, ring_wait_calls {}, ring_coalesced {},
    ring_refused {};
inline std::atomic<uint64_t> overflow_attempts {}, overflow_hits {}, overflow_bytes {},
    overflow_fallbacks {}, overflow_alloc_failures {};
inline std::atomic<uint64_t> mapping_uploads {}, mapping_skipped_bytes {}, mapping_fill_bytes {},
    mapping_upload_fallbacks {};
inline std::array<std::atomic<uint64_t>, 5> fault_windows {};
inline std::atomic<uint64_t>                fault_window_rejections {};
inline std::atomic<uint64_t>                texture_acquisitions {}, texture_acquisition_hits {};
inline std::atomic<uint64_t>                geometry_staging_capacity {}, texture_staging_budget {};
inline std::atomic<uint64_t>                texture_staging_attempts {}, texture_staging_hits {},
    texture_staging_bytes {}, texture_staging_waits {}, texture_staging_fallbacks {},
    texture_alias_clean {};
inline std::array<std::atomic<uint64_t>, Common::TextureRefresh::Count> texture_refresh_counts {},
    texture_refresh_bytes {};
inline std::atomic<uint64_t> heap_version_count {}, heap_version_waits {}, heap_version_switches {},
    heap_version_updates {}, heap_version_reuses {}, heap_version_descriptor_writes {},
    heap_version_info_writes {}, heap_version_cleared_views {};
inline std::array<std::atomic<uint64_t>, static_cast<size_t>(SubmissionBatching::Boundary::Count)>
                             submission_batch_boundaries {};
inline std::atomic<uint64_t> submission_batch_forced_flushes {};
inline std::atomic<uint64_t> texture_spill_hits {}, texture_spill_bytes {}, geometry_clean_hits {};
inline std::atomic<uint64_t> mip_upload_saved_bytes {};
inline std::atomic<uint64_t> texture_early_retire_hits {};
inline std::atomic<uint64_t> sparse_group_hits {}, sparse_group_skipped {},
    large_upload_saved_bytes {};
inline std::atomic<uint64_t> bulk_shader_read_hits {}, bulk_shader_read_bytes {},
    bulk_shader_read_fallbacks {};
inline std::atomic<uint64_t>                  srt_peek_repeats {}, srt_peek_bytes {};
inline std::atomic<uint64_t>                  mip_tail_memo_hits {}, mip_tail_memo_misses {};
inline std::array<std::atomic<uint64_t>, 512> totals {}, counts {}, peaks {};
inline std::array<std::atomic<uint64_t>, 128> threads {};
inline std::atomic<unsigned>                  next_slot {1};
inline thread_local bool                      guest_gpu_thread = false;
inline uint64_t                               OutstandingGpuWork() {
	const auto submitted = vk_submitted.load(std::memory_order_relaxed);
	const auto completed = vk_completed.load(std::memory_order_relaxed);
	return submitted > completed ? submitted - completed : 0;
}
inline unsigned ThreadSlot() {
	thread_local const unsigned slot =
	    guest_gpu_thread ? 0 : next_slot.fetch_add(1, std::memory_order_relaxed);
	return slot;
}
inline uint64_t NowNs() {
	return std::chrono::duration_cast<std::chrono::nanoseconds>(
	           std::chrono::steady_clock::now().time_since_epoch())
	    .count();
}
inline void Record(uint16_t op, uint64_t ns) {
	totals[op].fetch_add(ns, std::memory_order_relaxed);
	counts[op].fetch_add(1, std::memory_order_relaxed);
	auto peak = peaks[op].load(std::memory_order_relaxed);
	while (peak < ns && !peaks[op].compare_exchange_weak(peak, ns, std::memory_order_relaxed)) {
	}
}
inline const char* Name(uint16_t op) {
	static constexpr const char* names[] = {"idle",
	                                        "host_command",
	                                        "submission",
	                                        "flush",
	                                        "flip",
	                                        "suspend",
	                                        "blocked_queues",
	                                        "draw",
	                                        "dispatch",
	                                        "binding",
	                                        "buffer_upload",
	                                        "texture_upload",
	                                        "shader_compile",
	                                        "pipeline_create",
	                                        "queue_submit",
	                                        "queue_lock",
	                                        "timeline_wait",
	                                        "fence_wait",
	                                        "wait_sent",
	                                        "sparse_wait",
	                                        "recording_wait",
	                                        "queue_idle",
	                                        "device_idle",
	                                        "semaphore_poll",
	                                        "acquire",
	                                        "present",
	                                        "bind_sparse",
	                                        "compute_setup",
	                                        "compute_program",
	                                        "compute_clear",
	                                        "compute_pipeline",
	                                        "compute_prepare",
	                                        "compute_buffers",
	                                        "compute_indirect_targets",
	                                        "compute_bda",
	                                        "compute_images",
	                                        "compute_rebind",
	                                        "compute_commit",
	                                        "compute_record",
	                                        "compute_finish",
	                                        "staging_ring_wait",
	                                        "stream_ring_wait",
	                                        "download_ring_wait",
	                                        "texture_ring_wait",
	                                        "heap_version_wait",
	                                        "heap_version_update"};
	return op >= Packet ? "pm4" : op < std::size(names) ? names[op] : "unknown";
}

inline uint64_t NowMs() {
	return std::chrono::duration_cast<std::chrono::milliseconds>(
	           std::chrono::steady_clock::now().time_since_epoch())
	    .count();
}

// Each slot has a single thread writer; publish start time and operation together.
struct SlowBinding {
	uint64_t ns {}, address {}, upload_ns {}, wait_ns {};
	uint32_t slot {};
};
struct DispatchCosts {
	uint64_t upload_ns {}, wait_ns {}, lookup_ns {}, specialize_ns {}, translate_ns {},
	    compile_ns {};
	uint64_t program_repeat_ns {}, program_ahead_ns {}, program_plan_ns {}, program_module_ns {},
	    program_decode_ns {}, program_params_ns {}, program_extract_ns {}, program_record_ns {};
	SlowBinding image {}, buffer {};
	uint64_t    heap_ns {}, descriptor_ns {}, shared_ns {}, descriptor_visits {}, heap_visits {};
	uint64_t    image_unique {}, image_repeats {}, image_null {}, image_resolves {},
	    image_primary_changes {};
	uint64_t heap_descriptor_visits {}, heap_descriptor_ns {}, find_view_ns {}, resolve_image_ns {};
	uint64_t texture_acquisitions {}, texture_acquisition_hits {}, texture_dirty_acquisitions {},
	    texture_refresh_ns {};
	uint64_t texture_staging_attempts {}, texture_staging_hits {}, texture_staging_bytes {},
	    texture_staging_waits {}, texture_staging_fallbacks {}, texture_ring_ns {};
	uint64_t texture_source_ns {}, texture_record_ns {}, texture_alias_clean {};
	std::array<uint64_t, Common::TextureRefresh::Count> texture_refresh_counts {},
	    texture_refresh_bytes {};
	uint64_t slot6_dirty {}, slot6_zero {}, slot6_copied {}, slot6_calls {}, slot6_size {},
	    slot6_address {};
	Common::DirtyPageProvenance::Counts slot6_provenance {};
	Common::SparseCopyStats             slot6_mapping {};
	uint64_t                            slot6_write_calls {}, slot6_sparse_calls {};
	uint64_t slot6_mapping_skipped {}, slot6_mapping_filled {}, slot6_mapping_fallbacks {};
	uint64_t staging_ring_ns {}, stream_ring_ns {}, download_ring_ns {}, ring_watches {},
	    ring_wait_calls {}, ring_coalesced {};
	uint64_t overflow_attempts {}, overflow_hits {}, overflow_bytes {}, overflow_fallbacks {};
	bool     target_shader {}, in_slot6 {};
};
inline thread_local DispatchCosts* dispatch_costs = nullptr;

class DispatchTimer {
public:
	explicit DispatchTimer(uint64_t DispatchCosts::* field)
	    : costs(dispatch_costs), field(field), start(costs ? NowNs() : 0) {}
	~DispatchTimer() {
		if (costs) costs->*field += NowNs() - start;
	}

private:
	DispatchCosts* costs;
	uint64_t DispatchCosts::* field;
	uint64_t                  start;
};

class BindingTimer {
public:
	BindingTimer(bool image, uint32_t slot, uint64_t address)
	    : costs(dispatch_costs), image(image), slot(slot), address(address) {
		if (!costs) return;
		previous_slot6  = costs->in_slot6;
		costs->in_slot6 = !image && slot == 6;
		if (costs->in_slot6) ++costs->slot6_calls;
		start  = NowNs();
		upload = costs->upload_ns;
		wait   = costs->wait_ns;
	}
	~BindingTimer() {
		if (!costs) return;
		costs->in_slot6    = previous_slot6;
		auto&      peak    = image ? costs->image : costs->buffer;
		const auto elapsed = NowNs() - start;
		if (elapsed > peak.ns)
			peak = {elapsed, address, costs->upload_ns - upload, costs->wait_ns - wait, slot};
	}

private:
	DispatchCosts* costs;
	bool           image, previous_slot6 {};
	uint32_t       slot;
	uint64_t       address, start {}, upload {}, wait {};
};

class Scope {
public:
	explicit Scope(uint16_t operation) {
		if (enabled && operation < totals.size()) {
			start            = NowNs();
			slot             = ThreadSlot();
			op               = operation;
			const auto state = ((start / 1000000) << 16) | operation;
			if (slot < threads.size())
				previous = threads[slot].exchange(state, std::memory_order_relaxed);
			if (guest_gpu_thread) active.store(state, std::memory_order_relaxed);
		}
	}
	~Scope() { Finish(); }
	void Finish() {
		if (enabled && start) {
			const auto duration = NowNs() - start;
			Record(op, duration);
			if (dispatch_costs) {
				if (op == BufferUpload || op == TextureUpload)
					dispatch_costs->upload_ns += duration;
				if (op == TimelineWait || op == FenceWait || op == WaitSent ||
				    op == RecordingWait || op == QueueIdle || op == DeviceIdle || op == SparseWait)
					dispatch_costs->wait_ns += duration;
			}
			if (slot < threads.size()) threads[slot].store(previous, std::memory_order_relaxed);
			if (guest_gpu_thread) active.store(previous, std::memory_order_relaxed);
			start = 0;
		}
	}
	Scope(const Scope&)            = delete;
	Scope& operator=(const Scope&) = delete;

private:
	uint64_t previous {}, start {};
	unsigned slot {};
	uint16_t op {};
};

// Independent of renderer locks, overlay state, and frame presentation.
inline void Watchdog(std::stop_token stop) {
	const char* path = std::getenv("KYTY_GPU_ACTIVITY_CSV");
	if (!path || !*path) return;
	std::ofstream log(std::string(path) + ".stalls.csv");
	std::ofstream ops(std::string(path) + ".operations.csv");
	std::ofstream summary(std::string(path) + ".summary.csv");
	if (!log || !ops || !summary) return;
	summary
	    << "elapsed_ms,flip_gap_ms,guest_queue,record_queue,guest_queue_total_ns,guest_queue_count,"
	       "record_queue_total_ns,record_queue_count,guest_thread_cpu_ns,other_process_cpu_ns,"
	       "process_cpu_ns,gpu_timestamp_total_ns,gpu_timestamp_count,vk_submitted,vk_observed_"
	       "completed,vk_observed_inflight,sparse_bind_entries,sparse_bind_groups,rebind_calls,"
	       "rebind_upload_hits,rebind_upload_bytes,rebind_invalidate_fast,rebind_pages_avoided,"
	       "steady_ms,ring_watches,ring_wait_calls,ring_coalesced,ring_refused,overflow_attempts,"
	       "overflow_hits,overflow_bytes,overflow_fallbacks,overflow_alloc_failures,mapping_"
	       "uploads,mapping_skipped_bytes,mapping_fill_bytes,mapping_upload_fallbacks,fault_window_"
	       "4k,fault_window_16k,fault_window_64k,fault_window_256k,fault_window_512k,fault_window_"
	       "rejections,texture_acquisitions,texture_acquisition_hits";
	summary << ",geometry_staging_capacity,texture_staging_budget,texture_staging_attempts,texture_"
	           "staging_hits,texture_staging_bytes,texture_staging_waits,texture_staging_fallbacks,"
	           "texture_alias_clean";
	for (const auto* name: Common::TextureRefresh::Names)
		summary << ",texture_refresh_" << name << "_count,texture_refresh_" << name << "_bytes";
	summary << ",heap_version_count,heap_version_waits,heap_version_switches,heap_version_updates,"
	           "heap_version_reuses,heap_version_descriptor_writes,heap_version_info_writes,heap_"
	           "version_cleared_views";
	summary << ",submission_batch_deferred,submission_batch_disabled,submission_batch_incomplete,"
	           "submission_batch_packet,submission_batch_priority,submission_batch_sparse,"
	           "submission_batch_preflush,submission_batch_occlusion,submission_batch_queue,"
	           "submission_batch_limit,submission_batch_forced_flushes";
	summary << ",texture_spill_hits,texture_spill_bytes,geometry_clean_hits,mip_upload_saved_bytes,"
	           "texture_early_retire_hits,sparse_group_hits,sparse_group_"
	           "skipped,large_upload_saved_bytes,bulk_shader_read_hits,bulk_shader_read_bytes,bulk_"
	           "shader_read_fallbacks,srt_peek_repeats,srt_peek_bytes,mip_tail_memo_hits,mip_tail_"
	           "memo_misses";
	summary << '\n';
	log << "elapsed_ms,event,threshold_ms,flip_gap_ms,guest_queue,record_queue,slot,operation,"
	       "opcode,operation_age_ms,guest_queue_total_ns,guest_queue_count,record_queue_total_ns,"
	       "record_queue_count,gpu_timestamp_total_ns,gpu_timestamp_count,vk_submitted,vk_observed_"
	       "completed,vk_observed_inflight,sparse_bind_entries,sparse_bind_groups,rebind_calls,"
	       "rebind_upload_hits,rebind_upload_bytes,rebind_invalidate_fast,rebind_pages_avoided,"
	       "steady_ms,ring_watches,ring_wait_calls,ring_coalesced,ring_refused,overflow_attempts,"
	       "overflow_hits,overflow_bytes,overflow_fallbacks,overflow_alloc_failures,mapping_"
	       "uploads,mapping_skipped_bytes,mapping_fill_bytes,mapping_upload_fallbacks,fault_window_"
	       "4k,fault_window_16k,fault_window_64k,fault_window_256k,fault_window_512k,fault_window_"
	       "rejections,texture_acquisitions,texture_acquisition_hits";
	log << ",geometry_staging_capacity,texture_staging_budget,texture_staging_attempts,texture_"
	       "staging_hits,texture_staging_bytes,texture_staging_waits,texture_staging_fallbacks,"
	       "texture_alias_clean";
	for (const auto* name: Common::TextureRefresh::Names)
		log << ",texture_refresh_" << name << "_count,texture_refresh_" << name << "_bytes";
	log << ",heap_version_count,heap_version_waits,heap_version_switches,heap_version_updates,heap_"
	       "version_reuses,heap_version_descriptor_writes,heap_version_info_writes,heap_version_"
	       "cleared_views";
	log << ",submission_batch_deferred,submission_batch_disabled,submission_batch_incomplete,"
	       "submission_batch_packet,submission_batch_priority,submission_batch_sparse,submission_"
	       "batch_preflush,submission_batch_occlusion,submission_batch_queue,submission_batch_"
	       "limit,submission_batch_forced_flushes";
	log << ",texture_spill_hits,texture_spill_bytes,geometry_clean_hits,mip_upload_saved_bytes,"
	       "texture_early_retire_hits,sparse_group_hits,sparse_group_"
	       "skipped,large_upload_saved_bytes,bulk_shader_read_hits,bulk_shader_read_bytes,bulk_"
	       "shader_read_fallbacks,srt_peek_repeats,srt_peek_bytes,mip_tail_memo_hits,mip_tail_memo_"
	       "misses";
	log << '\n';
	ops << "elapsed_ms,operation,opcode,count,total_ns,max_ns\n";
	const auto                        started       = NowMs();
	uint64_t                          observed_flip = 0, last_ops = started;
	unsigned                          stage = 0;
	constexpr std::array<uint64_t, 4> thresholds {1000, 5000, 10000, 30000};
	std::array<uint64_t, 512>         last_counts {};
	auto capture = [&](uint64_t now, const char* event, uint64_t threshold, uint64_t gap) {
		for (unsigned i = 0; i < threads.size(); ++i) {
			const auto state = threads[i].load(std::memory_order_relaxed);
			if (!state && i != 0) continue;
			const uint16_t op = state & 0xffff;
			log << now - started << ',' << event << ',' << threshold << ',' << gap << ','
			    << queued.load() << ',' << record_queued.load() << ',' << i << ','
			    << (state ? Name(op) : "between_operations") << ',';
			if (op >= Packet) log << op - Packet;
			log << ',';
			if (state) log << (now >= (state >> 16) ? now - (state >> 16) : 0);
			log << ',' << guest_queue_ns.load() << ',' << guest_queue_count.load() << ','
			    << record_queue_ns.load() << ',' << record_queue_count.load() << ','
			    << gpu_ns.load() << ',' << gpu_count.load() << ',' << vk_submitted.load() << ','
			    << vk_completed.load() << ',' << OutstandingGpuWork() << ','
			    << sparse_entries.load() << ',' << sparse_groups.load() << ','
			    << rebind_calls.load() << ',' << rebind_upload_hits.load() << ','
			    << rebind_upload_bytes.load() << ',' << rebind_invalidate_fast.load() << ','
			    << rebind_pages_avoided.load() << ',' << now << ',' << ring_watches.load() << ','
			    << ring_wait_calls.load() << ',' << ring_coalesced.load() << ','
			    << ring_refused.load() << ',' << overflow_attempts.load() << ','
			    << overflow_hits.load() << ',' << overflow_bytes.load() << ','
			    << overflow_fallbacks.load() << ',' << overflow_alloc_failures.load() << ','
			    << mapping_uploads.load() << ',' << mapping_skipped_bytes.load() << ','
			    << mapping_fill_bytes.load() << ',' << mapping_upload_fallbacks.load() << ','
			    << fault_windows[0].load() << ',' << fault_windows[1].load() << ','
			    << fault_windows[2].load() << ',' << fault_windows[3].load() << ','
			    << fault_windows[4].load() << ',' << fault_window_rejections.load() << ','
			    << texture_acquisitions.load() << ',' << texture_acquisition_hits.load() << ','
			    << geometry_staging_capacity.load() << ',' << texture_staging_budget.load() << ','
			    << texture_staging_attempts.load() << ',' << texture_staging_hits.load() << ','
			    << texture_staging_bytes.load() << ',' << texture_staging_waits.load() << ','
			    << texture_staging_fallbacks.load() << ',' << texture_alias_clean.load();
			for (size_t i = 0; i < Common::TextureRefresh::Count; ++i)
				log << ',' << texture_refresh_counts[i].load() << ','
				    << texture_refresh_bytes[i].load();
			log << ',' << heap_version_count.load() << ',' << heap_version_waits.load() << ','
			    << heap_version_switches.load() << ',' << heap_version_updates.load() << ','
			    << heap_version_reuses.load() << ',' << heap_version_descriptor_writes.load() << ','
			    << heap_version_info_writes.load() << ',' << heap_version_cleared_views.load();
			for (const auto& value: submission_batch_boundaries)
				log << ',' << value.load();
			log << ',' << submission_batch_forced_flushes.load();
			log << ',' << texture_spill_hits.load() << ',' << texture_spill_bytes.load() << ','
			    << geometry_clean_hits.load() << ',' << mip_upload_saved_bytes.load() << ','
			    << texture_early_retire_hits.load() << ',' << sparse_group_hits.load() << ','
			    << sparse_group_skipped.load() << ',' << large_upload_saved_bytes.load() << ','
			    << bulk_shader_read_hits.load() << ',' << bulk_shader_read_bytes.load() << ','
			    << bulk_shader_read_fallbacks.load() << ',' << srt_peek_repeats.load() << ','
			    << srt_peek_bytes.load() << ',' << mip_tail_memo_hits.load() << ','
			    << mip_tail_memo_misses.load();
			log << '\n';
		}
		log.flush();
	};
	while (!stop.stop_requested()) {
		const auto now  = NowMs();
		const auto flip = last_flip.load(std::memory_order_relaxed);
		if (flip != observed_flip) {
			if (stage) capture(now, "recovered", thresholds[stage - 1], flip - observed_flip);
			observed_flip = flip;
			stage         = 0;
		}
		if (flip && now >= flip) {
			while (stage < thresholds.size() && now - flip >= thresholds[stage]) {
				capture(now, "stall", thresholds[stage], now - flip);
				++stage;
			}
		}
		if (now - last_ops >= 1000) {
			const auto cpu = Common::SampleFreezeCpuTimes();
			summary << now - started << ',';
			if (flip && now >= flip) summary << now - flip;
			summary << ',' << queued.load() << ',' << record_queued.load() << ','
			        << guest_queue_ns.load() << ',' << guest_queue_count.load() << ','
			        << record_queue_ns.load() << ',' << record_queue_count.load() << ',';
			if (cpu.guest_ns) summary << *cpu.guest_ns;
			summary << ',';
			if (cpu.guest_ns && cpu.process_ns && *cpu.process_ns >= *cpu.guest_ns)
				summary << *cpu.process_ns - *cpu.guest_ns;
			summary << ',';
			if (cpu.process_ns) summary << *cpu.process_ns;
			summary << ',' << gpu_ns.load() << ',' << gpu_count.load() << ',' << vk_submitted.load()
			        << ',' << vk_completed.load() << ',' << OutstandingGpuWork() << ','
			        << sparse_entries.load() << ',' << sparse_groups.load() << ','
			        << rebind_calls.load() << ',' << rebind_upload_hits.load() << ','
			        << rebind_upload_bytes.load() << ',' << rebind_invalidate_fast.load() << ','
			        << rebind_pages_avoided.load() << ',' << now << ',' << ring_watches.load()
			        << ',' << ring_wait_calls.load() << ',' << ring_coalesced.load() << ','
			        << ring_refused.load() << ',' << overflow_attempts.load() << ','
			        << overflow_hits.load() << ',' << overflow_bytes.load() << ','
			        << overflow_fallbacks.load() << ',' << overflow_alloc_failures.load() << ','
			        << mapping_uploads.load() << ',' << mapping_skipped_bytes.load() << ','
			        << mapping_fill_bytes.load() << ',' << mapping_upload_fallbacks.load() << ','
			        << fault_windows[0].load() << ',' << fault_windows[1].load() << ','
			        << fault_windows[2].load() << ',' << fault_windows[3].load() << ','
			        << fault_windows[4].load() << ',' << fault_window_rejections.load() << ','
			        << texture_acquisitions.load() << ',' << texture_acquisition_hits.load() << ','
			        << geometry_staging_capacity.load() << ',' << texture_staging_budget.load()
			        << ',' << texture_staging_attempts.load() << ',' << texture_staging_hits.load()
			        << ',' << texture_staging_bytes.load() << ',' << texture_staging_waits.load()
			        << ',' << texture_staging_fallbacks.load() << ',' << texture_alias_clean.load();
			for (size_t i = 0; i < Common::TextureRefresh::Count; ++i)
				summary << ',' << texture_refresh_counts[i].load() << ','
				        << texture_refresh_bytes[i].load();
			summary << ',' << heap_version_count.load() << ',' << heap_version_waits.load() << ','
			        << heap_version_switches.load() << ',' << heap_version_updates.load() << ','
			        << heap_version_reuses.load() << ',' << heap_version_descriptor_writes.load()
			        << ',' << heap_version_info_writes.load() << ','
			        << heap_version_cleared_views.load();
			for (const auto& value: submission_batch_boundaries)
				summary << ',' << value.load();
			summary << ',' << submission_batch_forced_flushes.load();
			summary << ',' << texture_spill_hits.load() << ',' << texture_spill_bytes.load() << ','
			        << geometry_clean_hits.load() << ',' << mip_upload_saved_bytes.load() << ','
			        << texture_early_retire_hits.load() << ',' << sparse_group_hits.load() << ','
			        << sparse_group_skipped.load() << ',' << large_upload_saved_bytes.load() << ','
			        << bulk_shader_read_hits.load() << ',' << bulk_shader_read_bytes.load() << ','
			        << bulk_shader_read_fallbacks.load() << ',' << srt_peek_repeats.load() << ','
			        << srt_peek_bytes.load() << ',' << mip_tail_memo_hits.load() << ','
			        << mip_tail_memo_misses.load();
			summary << '\n';
			summary.flush();
			for (uint16_t op = 0; op < totals.size(); ++op) {
				const auto count = counts[op].load(std::memory_order_relaxed);
				if (count == last_counts[op]) continue;
				last_counts[op] = count;
				ops << now - started << ',' << Name(op) << ',';
				if (op >= Packet) ops << op - Packet;
				ops << ',' << count << ',' << totals[op].load() << ',' << peaks[op].load() << '\n';
			}
			ops.flush();
			last_ops = now;
		}
		std::this_thread::sleep_for(std::chrono::milliseconds(100));
	}
}

} // namespace Libs::Graphics::GpuActivity
