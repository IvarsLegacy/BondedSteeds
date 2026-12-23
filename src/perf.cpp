#include "perf.h"

#include <cstring>
#include <mutex>

namespace BS::Perf
{
	namespace
	{
		using Clock = std::chrono::steady_clock;

		struct Slot
		{
			const char*   key{ nullptr };
			double        max{ 0.0 }, sum{ 0.0 };
			std::uint32_t n{ 0 }, slow{ 0 };
		};

		constexpr std::size_t kSlots = 48;      // far more than the instrumented sections
		constexpr double      kSlowMs = 4.0;    // single line above this
		constexpr double      kSummaryMs = 1.0; // listed in the summary from this maximum on
		constexpr int         kLinesPerSecond = 12;

		std::mutex        g_lock;
		Slot              g_slots[kSlots];
		std::size_t       g_used = 0;
		Clock::time_point g_windowStart = Clock::now();
		Clock::time_point g_logWindow = Clock::now();
		int               g_logged = 0;

		std::string BuildSummary(const Slot* s, std::size_t n)
		{
			// merge sections with the same name (same literal in several translation units), then slowest first
			Slot merged[kSlots];
			std::size_t m = 0;
			for (std::size_t i = 0; i < n; ++i) {
				std::size_t j = 0;
				while (j < m && std::strcmp(merged[j].key, s[i].key) != 0) ++j;
				if (j == m) merged[m++] = s[i];
				else {
					merged[j].max = (std::max)(merged[j].max, s[i].max);
					merged[j].sum += s[i].sum;
					merged[j].n += s[i].n;
					merged[j].slow += s[i].slow;
				}
			}
			std::sort(merged, merged + m, [](const Slot& a, const Slot& b) { return a.max > b.max; });
			std::string out;
			for (std::size_t i = 0; i < m; ++i) {
				const auto& st = merged[i];
				if (st.max < kSummaryMs) continue;
				out += std::format("{}{} max {:.1f} avg {:.2f} n {} slow {}", out.empty() ? "" : "; ", st.key, st.max, st.n ? st.sum / st.n : 0.0, st.n, st.slow);
			}
			if (out.empty()) out = "all sections below 1 ms";
			return out;
		}
	}

	void Note(const char* section, double ms)
	{
		if (!section) return;
		const auto now = Clock::now();
		bool logNow = false;
		std::vector<Slot> window;  // filled once a minute only
		{
			std::scoped_lock l(g_lock);
			Slot* s = nullptr;
			for (std::size_t i = 0; i < g_used; ++i)
				if (g_slots[i].key == section) { s = &g_slots[i]; break; }
			if (!s && g_used < kSlots) {
				s = &g_slots[g_used++];
				s->key = section;
			}
			if (s) {
				if (ms > s->max) s->max = ms;
				s->sum += ms;
				++s->n;
				if (ms > kSlowMs) ++s->slow;
			}
			if (ms > kSlowMs) {
				if (now - g_logWindow > std::chrono::seconds(1)) {
					g_logWindow = now;
					g_logged = 0;
				}
				logNow = g_logged++ < kLinesPerSecond;  // the summary still counts every slow run
			}
			if (now - g_windowStart >= std::chrono::seconds(60)) {
				g_windowStart = now;
				window.assign(g_slots, g_slots + g_used);
				for (std::size_t i = 0; i < g_used; ++i) g_slots[i] = Slot{};
				g_used = 0;
			}
		}
		if (logNow) logger::info("perf: {} {:.1f} ms", section, ms);
		if (!window.empty()) logger::info("perf summary 60 s: {}", BuildSummary(window.data(), window.size()));
	}
}
