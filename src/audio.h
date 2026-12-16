#pragma once

#include "playback_policy.h"
#include <atomic>
#include <cstdint>
#include <mutex>
#include <thread>
#include <vector>

struct OpusDecoder;

namespace vl {

class AudioPlayer {
public:
	~AudioPlayer();
	bool start();
	void stop();
	void pushOpus(const uint8_t *data, size_t size, uint32_t timestamp = 0, bool timed = false);
	uint32_t concealedFrames() const { return mConcealed; }
	uint32_t underruns() const { return mUnderruns; }
	uint32_t bufferedFrames() const { return mBuffered; }
	uint32_t targetFrames() const { return mTarget; }
	uint32_t trimmedFrames() const { return mTrimmed; }

private:
	void run();
	void appendPcm(const int16_t *pcm, int frames);

	OpusDecoder *mOpus = nullptr;
	int mPort = -1;
	std::thread mThread;
	std::atomic<bool> mRunning{false};
	std::mutex mMutex;
	std::vector<int16_t> mRing;
	size_t mRead = 0;
	size_t mWrite = 0;
	size_t mFill = 0;
	bool mPrimed = false;
	bool mHaveTimestamp = false;
	uint32_t mNextTimestamp = 0;
	AudioBufferPolicy mPolicy;
	std::atomic<uint32_t> mBuffered{0}, mTarget{AudioBufferPolicy::initial}, mTrimmed{0};
	std::atomic<uint32_t> mConcealed{0};
	std::atomic<uint32_t> mUnderruns{0};
};

}
