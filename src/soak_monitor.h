#pragma once
// Long-session health tracking. Pure logic so it can be tested on the host;
// the app feeds it samples every few minutes while streaming and logs the
// result (see docs/SOAK-TEST.md).

#include <cstdint>
#include <cstdio>
#include <string>

namespace vl {
namespace soak {

struct Sample {
	uint64_t atUs = 0;          // process time
	uint64_t heapUsed = 0;      // newlib heap in use (bytes)
	uint64_t freeUser = 0;      // kernel free memory, user RW
	uint64_t freeCdram = 0;     // kernel free memory, CDRAM
	uint64_t freePhycont = 0;   // kernel free memory, physically contiguous
	uint32_t decoded = 0;       // cumulative decoded video frames
	uint32_t presented = 0;     // cumulative presented frames
	uint32_t dropped = 0;       // cumulative dropped frames
	uint32_t underruns = 0;     // cumulative audio underruns
	int64_t rttMs = -1;
};

// Growth above this rate after warm-up is reported as a possible leak.
inline constexpr double kLeakBytesPerHour = 4.0 * 1024 * 1024;
// Memory use settles after the first minutes of a session (caches, queues).
inline constexpr uint64_t kWarmupUs = 5ULL * 60 * 1000000;
inline constexpr uint64_t kIntervalUs = 5ULL * 60 * 1000000;

class Monitor {
public:
	void reset() { *this = Monitor{}; }

	// Returns true when a report is due at this time.
	bool due(uint64_t nowUs) const { return !mHaveStart || nowUs - mLast.atUs >= kIntervalUs; }

	// Records a sample and returns a one-line report for the log.
	std::string add(const Sample &s) {
		if (!mHaveStart) {
			mStart = s;
			mLast = s;
			mHaveStart = true;
			return line(s, nullptr);
		}
		if (!mHaveBaseline && s.atUs - mStart.atUs >= kWarmupUs) {
			mBaseline = s;
			mHaveBaseline = true;
		}
		const Sample prev = mLast;
		mLast = s;
		++mReports;
		return line(s, &prev);
	}

	// Heap growth since the warm-up baseline, in bytes per hour. 0 until known.
	double heapGrowthPerHour() const {
		if (!mHaveBaseline || mLast.atUs <= mBaseline.atUs + 60ULL * 1000000)
			return 0;
		const double hours = double(mLast.atUs - mBaseline.atUs) / 3600e6;
		return (double(mLast.heapUsed) - double(mBaseline.heapUsed)) / hours;
	}

	bool possibleLeak() const { return heapGrowthPerHour() > kLeakBytesPerHour; }

	std::string summary() const {
		if (!mHaveStart)
			return "Soak summary: no samples";
		char buf[320];
		const double minutes = double(mLast.atUs - mStart.atUs) / 60e6;
		std::snprintf(buf, sizeof buf,
		              "Soak summary: %.1f min, heap %+lld KiB since start, %+.0f KiB/h after warm-up%s, "
		              "decoded %u, presented %u, dropped %u, audio underruns %u",
		              minutes, (long long)((int64_t(mLast.heapUsed) - int64_t(mStart.heapUsed)) / 1024),
		              heapGrowthPerHour() / 1024, possibleLeak() ? " (POSSIBLE LEAK)" : "",
		              mLast.decoded - mStart.decoded, mLast.presented - mStart.presented,
		              mLast.dropped - mStart.dropped, mLast.underruns - mStart.underruns);
		return buf;
	}

	unsigned reports() const { return mReports; }

private:
	std::string line(const Sample &s, const Sample *prev) const {
		char buf[360];
		const double minutes = double(s.atUs - mStart.atUs) / 60e6;
		double fps = 0, presentFps = 0;
		uint32_t dropped = 0, underruns = 0;
		if (prev && s.atUs > prev->atUs) {
			const double secs = double(s.atUs - prev->atUs) / 1e6;
			fps = (s.decoded - prev->decoded) / secs;
			presentFps = (s.presented - prev->presented) / secs;
			dropped = s.dropped - prev->dropped;
			underruns = s.underruns - prev->underruns;
		}
		std::snprintf(buf, sizeof buf,
		              "Soak t=%.1fmin heap=%lluKiB free user=%lluKiB cdram=%lluKiB phycont=%lluKiB "
		              "decode-fps=%.1f present-fps=%.1f dropped=%u underruns=%u rtt=%lldms%s",
		              minutes, (unsigned long long)(s.heapUsed / 1024), (unsigned long long)(s.freeUser / 1024),
		              (unsigned long long)(s.freeCdram / 1024), (unsigned long long)(s.freePhycont / 1024), fps,
		              presentFps, dropped, underruns, (long long)s.rttMs, possibleLeak() ? " POSSIBLE-LEAK" : "");
		return buf;
	}

	Sample mStart, mBaseline, mLast;
	bool mHaveStart = false, mHaveBaseline = false;
	unsigned mReports = 0;
};

}
}
