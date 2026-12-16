#include "soak_monitor.h"
#include <cassert>
#include <cstdio>
#include <string>

using namespace vl::soak;

static Sample at(double minutes, uint64_t heapKiB, uint32_t frames) {
	Sample s;
	s.atUs = uint64_t(minutes * 60e6);
	s.heapUsed = heapKiB * 1024;
	s.freeUser = 50000 * 1024;
	s.decoded = s.presented = frames;
	return s;
}

int main() {
	// First sample is due immediately, then every 5 minutes
	Monitor m;
	assert(m.due(0));
	std::string first = m.add(at(0, 20000, 0));
	assert(first.find("Soak t=0.0min") != std::string::npos);
	assert(!m.due(uint64_t(4.9 * 60e6)) && m.due(uint64_t(5 * 60e6)));

	// Stable memory for an hour at 60 FPS: no leak, sensible rates
	for (int i = 1; i <= 12; ++i) {
		std::string l = m.add(at(i * 5, 21000 + (i % 2) * 64, uint32_t(i * 5 * 60 * 60)));
		assert(l.find("decode-fps=60.0") != std::string::npos);
		assert(l.find("POSSIBLE-LEAK") == std::string::npos);
	}
	assert(!m.possibleLeak());
	assert(m.summary().find("60.0 min") != std::string::npos);
	assert(m.summary().find("decoded 216000") != std::string::npos);

	// Warm-up growth is ignored; steady growth after warm-up is flagged
	Monitor g;
	g.add(at(0, 20000, 0));
	g.add(at(5, 30000, 0)); // warm-up allocation, becomes the baseline
	assert(!g.possibleLeak());
	for (int i = 2; i <= 12; ++i)
		g.add(at(i * 5, 30000 + uint64_t(i - 1) * 512, 0)); // about 6 MiB per hour
	assert(g.possibleLeak());
	assert(g.summary().find("POSSIBLE LEAK") != std::string::npos);

	// Small drift below the threshold is not flagged
	Monitor d;
	d.add(at(0, 20000, 0));
	d.add(at(5, 20000, 0));
	for (int i = 2; i <= 12; ++i)
		d.add(at(i * 5, 20000 + uint64_t(i - 1) * 100, 0)); // about 1.2 MiB per hour
	assert(!d.possibleLeak());

	// Reset clears state
	d.reset();
	assert(d.due(123) && d.reports() == 0 && d.summary() == "Soak summary: no samples");
	std::puts("PASS: soak monitor cadence, frame rates, warm-up baseline, leak threshold and reset");
	return 0;
}
