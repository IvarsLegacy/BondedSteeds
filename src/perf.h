#pragma once

// Bonded Steeds - lightweight timing of the periodic work (11.12.2026 performance pass, after DeliciousCore perf.h).
// A section that takes longer than 4 ms is logged at once ("perf: <section> 7.3 ms"), rate limited; once a minute one
// summary line lists the sections with a maximum >= 1 ms ("perf summary 60 s: ...", or "all sections below 1 ms").
// Cheaper than the DeliciousCore version: sections are keyed by the const char* pointer of a string literal (no
// std::string per Note, a small fixed table); sections with the same name are merged only when the summary is written.
namespace BS::Perf
{
	void Note(const char* section, double ms);  // section: a string literal (the pointer is the key)

	struct Scope
	{
		const char*                           name;
		std::chrono::steady_clock::time_point t0{ std::chrono::steady_clock::now() };
		explicit Scope(const char* n) : name(n) {}
		~Scope() { Note(name, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count()); }
		Scope(const Scope&) = delete;
		Scope& operator=(const Scope&) = delete;
	};
}
