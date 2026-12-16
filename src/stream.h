#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "config.h"
#include "network_policy.h"
#include "callback_gate.h"

namespace rtc {
class PeerConnection;
class Track;
class DataChannel;
}

namespace vl {

struct StreamStats {
	std::atomic<uint32_t> videoFrames{0};
	std::atomic<uint32_t> videoBytes{0};
	std::atomic<uint32_t> audioFrames{0};
	std::atomic<uint32_t> keyframeRequests{0};
	std::atomic<int64_t> rttMs{-1};
	std::atomic<uint64_t> rttUpdatedUs{0};
	std::atomic<uint32_t> rtpLosses{0}, inputAccepted{0}, inputCongested{0};
	std::atomic<int> requestedBitrate{0};
};

class Stream : public std::enable_shared_from_this<Stream> {
public:
	using FrameCallback = std::function<void(const uint8_t *data, size_t size)>;
	using AudioCallback = std::function<void(const uint8_t *data, size_t size, uint32_t timestamp)>;

	explicit Stream(const Config &cfg);
	~Stream();

	bool createOffer(std::string &sdp, std::string &error);
	bool applyAnswer(const std::string &sdp, std::string &error);
	void close();

	void onVideoFrame(FrameCallback cb);
	void onAudioFrame(AudioCallback cb);
	void updateBitrate(uint32_t dropped, uint32_t errors, uint32_t decoded,bool recovering,uint32_t recoveryEpoch);

	bool sendInput(const std::vector<uint8_t> &msg);
	void requestKeyframe();
	void tick();

	bool connected() const { return mConnected; }
	bool inputReady() const { return mInputOpen; }
	bool ended() const { return mEnded; }
	bool endedNormally() const { return mEndKind == EndKind::Normal; }
	EndKind endKind() const { return mEndKind.load(); }
	bool recovering() const { return mDisconnectedUs.load()!=0 && !mEnded; }
	std::string endReason() const;
	const char *stateName() const { return mStateName.load(); }
	StreamStats &stats() { return mStats; }

private:
	void setupChannels();
	void sendHandshake();
	void handleServerMessage(const uint8_t *data, size_t len);
	void handleInputMessage(const uint8_t *data, size_t len);
	void sendControl(const std::vector<uint8_t> &msg);
	void end(const std::string &reason, EndKind kind = EndKind::Unknown);

	const Config &mCfg;
	std::shared_ptr<rtc::PeerConnection> mPc;
	std::shared_ptr<rtc::Track> mVideo;
	std::shared_ptr<rtc::Track> mAudio;
	std::shared_ptr<rtc::DataChannel> mInput;
	std::shared_ptr<rtc::DataChannel> mControl;
	std::shared_ptr<CallbackGate> mCallbackGate = std::make_shared<CallbackGate>();
	std::mutex mSendMutex;
	std::mutex mVideoCallbackMutex, mAudioCallbackMutex;
	mutable std::mutex mEndMutex;

	FrameCallback mVideoCb;
	AudioCallback mAudioCb;
	std::atomic<uint64_t> mDisconnectedUs{0};
	uint64_t mLastRateUs = 0;
	uint32_t mLastRateDrops = 0, mLastRateErrors = 0, mLastRateDecoded = 0, mLastRateReceived = 0, mLastRateLosses = 0,mLastRecoveryEpoch=0;
	int mRate = 0;
	RatePolicy mRatePolicy;
	std::atomic<uint64_t> mLastPingEpoch{0};

	std::atomic<bool> mConnected{false};
	std::atomic<bool> mInputOpen{false};
	std::atomic<bool> mControlOpen{false};
	std::atomic<bool> mEnded{false};
	std::atomic<EndKind> mEndKind{EndKind::Unknown};
	std::atomic<bool> mClosing{false};
	std::string mEndReason;
	std::atomic<const char *> mStateName{"new"};

	std::atomic<uint64_t> mLastPingUs{0};
	std::atomic<uint64_t> mLastIdleResetUs{0};
	std::atomic<uint64_t> mLastKeyframeUs{0};
	uint32_t mPingsSent = 0;
	uint32_t mReplayBaseline=0,mReplayReported=0;
	uint64_t mReplayLogUs=0;

	StreamStats mStats;
};

}
