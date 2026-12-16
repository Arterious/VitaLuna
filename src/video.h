#pragma once

#include <atomic>
#include "playback_policy.h"
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

struct vita2d_texture;

namespace vl {

class VideoDecoder {
public:
	VideoDecoder();
	~VideoDecoder();

	bool start(int fps = 30,int presentationMode = 0);
	void stop();
	// Render thread only. Frees the video textures after the GPU has finished with them.
	void releaseTextures();
	bool hasTextures() const;
	// Call once from the render thread at startup.
	static void setRenderThread();
	static bool onRenderThread();
	void push(const uint8_t *data, size_t size);
	void onNeedKeyframe(std::function<void()> cb) { mNeedKeyframe = std::move(cb); }

	vita2d_texture *frame(int &width, int &height);
	void releaseFrame();
	bool recovering() const { return mRecovering; }
	uint32_t recoveryEpoch() const { return mRecoveryEpoch; }
	uint32_t decodedFrames() const { return mDecoded; }
	uint32_t droppedFrames() const { return mDropped; }
	uint32_t decodeErrors() const { return mErrors; }
	uint32_t presentedFrames() const { return mPresented; }
	uint32_t staleFrames() const { return mStale; }
	uint32_t queueDelayUs() const { return mQueueDelayUs; }
	uint32_t decodeTimeUs() const { return mDecodeTimeUs; }

private:
	bool initDecoder();
	bool resetDecoder();
	void termDecoder();
	void run();
	bool decode(std::vector<uint8_t> &au);
	void beginRecovery(bool hard,const char *reason);
	void extendWarmup(uint64_t now);
	bool queueWarm(uint64_t now) const;

	std::thread mThread;
	std::mutex mMutex;
	std::condition_variable mCv;
 int mWakeFlag=-1; // guarded by mMutex; one decoder waiter
 void notifyDecoder();
	struct PendingFrame { std::vector<uint8_t> data; uint64_t arrival; };
	std::deque<PendingFrame> mQueue;
	size_t mQueueBytes=0;
	int mFps = 30;
 int mPresentationMode=0;
	RecoveryTrial mTrial;
	uint32_t mLastColourInfo = 0xffffffffu;
	std::atomic<bool> mRunning{false};
	std::atomic<bool> mWaitIdr{true};
	enum Discontinuity : unsigned { RtpLoss=1, QueueAge=2, QueueCount=4, QueueBytes=8, InvalidAu=16 };
	std::atomic<unsigned> mResync{0};
	std::atomic<uint32_t> mRtpDiscontinuities{0},mQueueOverflows{0},mQueuePressureEvents{0},mQueuePeak{0};
	bool mResetPending = false;
	std::atomic<bool> mRecovering{true};
	std::atomic<uint32_t> mRecoveryEpoch{0};
	std::atomic<uint64_t> mWarmUntil{0};
	uint64_t mLastResetUs=0,mTrialStartUs=0,mLastAuUs=0;
	unsigned mRecoveryRequests=0;
	std::vector<uint8_t> mSps, mPps;
	std::atomic<uint32_t> mReceived{0};
	uint32_t mResets = 0, mNoOutput = 0;
	uint64_t mLastOutputUs = 0;
	std::function<void()> mNeedKeyframe;

	void *mDecoder = nullptr;
	int mMemBlock = -1;
	uint32_t mFrameMemSize = 0;
	bool mLibInit = false;

	vita2d_texture *mTextures[3] = {nullptr, nullptr, nullptr};
	std::mutex mSurfaceMutex;
	int mRenderSurface = -1;
	int mRefWarned = 0;
	uint32_t mSurfaceSequence[3] = {}, mLastPresented = 0;
	uint64_t mSurfaceReadyUs[3] = {};
	uint32_t mPresentationSkipped=0,mPresentationRepeated=0,mPresentationBuffered=0;
	uint64_t mPresentationAgeSum=0;
	std::atomic<uint32_t> mPresented{0}, mStale{0}, mQueueDelayUs{0}, mDecodeTimeUs{0};
	int mSurfaceWidth[3] = {}, mSurfaceHeight[3] = {};
	std::atomic<int> mFront{-1};
	std::atomic<int> mWidth{0};
	std::atomic<int> mHeight{0};
	int mCodedWidth = 0;
	int mCodedHeight = 0;

	std::atomic<uint32_t> mDecoded{0};
	std::atomic<uint32_t> mDropped{0};
	std::atomic<uint32_t> mErrors{0};
};

}
