#pragma once
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <fstream>

namespace Libs::Graphics {
class DrawPhaseProfile {
public:
	enum Phase : unsigned { ShaderTargets, Bindings, Buffers, PipelineTargets, CommitEmit, Count };
	DrawPhaseProfile(): previous(current) {
		current      = nullptr;
		auto& output = Output();
		if (!output.is_open()) return;
		// Pseudorandom sampling avoids consistently hitting the same pass
		// in a repeated draw sequence.
		auto& seed = Seed();
		seed ^= seed << 13;
		seed ^= seed >> 17;
		seed ^= seed << 5;
		if ((seed & 63u) != 0) return;
		current = this;
		start = last = Now();
	}
	DrawPhaseProfile(const DrawPhaseProfile&)            = delete;
	DrawPhaseProfile& operator=(const DrawPhaseProfile&) = delete;
	~DrawPhaseProfile() {
		const bool sampled = current == this;
		current            = previous;
		if (!sampled || !complete) return;
		auto& output = Output();
		output << start / 1000000 << ',' << vs << ',' << ps << ',' << width << ',' << height << ','
		       << elements << ',' << instances << ',' << indirect << ',' << mesh;
		for (auto ns: phases)
			output << ',' << ns;
		output << ',' << Now() - start << '\n';
		if (start - last_flush >= 1000000000ull) {
			output.flush();
			last_flush = start;
		}
	}
	static void Mark(Phase phase) {
		if (!current) return;
		const auto now = Now();
		current->phases[phase] += now - current->last;
		current->last = now;
	}
	static void Describe(uint64_t vertex, uint64_t pixel, uint32_t w, uint32_t h, uint32_t count,
	                     uint32_t instance_count, uint32_t indirect_count, bool is_mesh) {
		if (!current) return;
		current->vs        = vertex;
		current->ps        = pixel;
		current->width     = w;
		current->height    = h;
		current->elements  = count;
		current->instances = instance_count;
		current->indirect  = indirect_count;
		current->mesh      = is_mesh;
	}
	static void Complete() {
		if (!current) return;
		Mark(CommitEmit);
		current->complete = true;
	}

private:
	static uint64_t Now() {
		return std::chrono::duration_cast<std::chrono::nanoseconds>(
		           std::chrono::steady_clock::now().time_since_epoch())
		    .count();
	}
	static uint32_t& Seed() {
		static thread_local uint32_t seed = 0x42637319;
		return seed;
	}
	static std::ofstream& Output() {
		// Only the graphics owner records samples. The thread-local
		// stream and current pointer also protect independent contexts.
		static thread_local std::ofstream file = [] {
			const auto* path = std::getenv("KYTY_DRAW_PHASES_CSV");
			if (!path || !*path) return std::ofstream {};
			std::ofstream out(path);
			if (out)
				out << "steady_ms,vs_hash,ps_hash,width,height,elements,instances,indirect_records,"
				       "mesh,shader_targets_ns,bindings_ns,buffers_ns,pipeline_targets_ns,commit_"
				       "emit_ns,total_ns\n";
			return out;
		}();
		return file;
	}
	DrawPhaseProfile*           previous = nullptr;
	uint64_t                    start = 0, last = 0, vs = 0, ps = 0;
	uint32_t                    width = 0, height = 0, elements = 0, instances = 0, indirect = 0;
	bool                        mesh = false, complete = false;
	std::array<uint64_t, Count> phases {};
	inline static thread_local DrawPhaseProfile* current    = nullptr;
	inline static thread_local uint64_t          last_flush = 0;
};
} // namespace Libs::Graphics
