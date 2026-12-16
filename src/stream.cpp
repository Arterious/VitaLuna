#include "latency_vita.h"
#include "stream.h"
#include "client_identity.h"
#include "interaction.h"
#include <cstdio>
#include "log.h"
#include "proto.h"
#include "strict_rtc.h"

#include <algorithm>
#include <chrono>
#include "network_policy.h"
#include <utility>
#include <condition_variable>
#include <rtc/rtc.hpp>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/rng.h>
#include <psp2/rtc.h>

namespace vl {

static uint64_t nowUs() { return sceKernelGetProcessTimeWide(); }

static uint64_t epochMs() {
	SceRtcTick tick;
	sceRtcGetCurrentTickUtc(&tick);
	return (tick.tick - 62135596800000000ULL) / 1000ULL;
}

// Counts transport-wide warnings; these are not necessarily video packets.
static std::atomic<uint32_t> replayWarnings{0};
static void rtcLog(rtc::LogLevel level, std::string message) {
	(void)level;
	// Transport error/state strings can include network addresses or credentials.
	if (message.find("SRTP replay packets received") != std::string::npos) ++replayWarnings;
	else if (message.find("DTLS handshake finished") != std::string::npos) LOG("rtc: DTLS handshake finished");
	else if (message.find("SCTP connected") != std::string::npos) LOG("rtc: SCTP connected");
	else if (level <= rtc::LogLevel::Warning) LOG("rtc: transport diagnostic (details omitted)");
}

Stream::Stream(const Config &cfg) : mCfg(cfg) {
	mStats.requestedBitrate = cfg.startBitrate;
	mReplayBaseline=replayWarnings.load();
	static bool loggerReady = false;
	if (!loggerReady) {
		rtc::InitLogger(logVerbose() ? rtc::LogLevel::Info : rtc::LogLevel::Warning, rtcLog);
		loggerReady = true;
	}
}

Stream::~Stream() { close(); }

namespace {
template<class F> auto guarded(std::weak_ptr<Stream> weak, std::shared_ptr<CallbackGate> gate, F fn) {
	return [weak, gate, fn](auto &&...args) {
		CallbackGate::Lease lease(*gate);
		if (!lease) return;
		if (auto self = weak.lock())
			fn(*self, std::forward<decltype(args)>(args)...);
	};
}
struct GatherWait {
	std::mutex mutex;
	std::condition_variable cv;
	bool done = false;
};
}

void Stream::onVideoFrame(FrameCallback cb) {
	std::lock_guard<std::mutex> lock(mVideoCallbackMutex);
	mVideoCb = std::move(cb);
}
void Stream::onAudioFrame(AudioCallback cb) {
	std::lock_guard<std::mutex> lock(mAudioCallbackMutex);
	mAudioCb = std::move(cb);
}
std::string Stream::endReason() const {
	std::lock_guard<std::mutex> lock(mEndMutex);
	return mEndReason;
}

bool Stream::createOffer(std::string &sdp, std::string &error) {
	rtc::Configuration config;
	if (!mCfg.stunServer.empty())
		config.iceServers.emplace_back(mCfg.stunServer);
	config.disableAutoNegotiation = true;
	config.maxMessageSize = 256 * 1024;

	try {
		mPc = std::make_shared<rtc::PeerConnection>(config);
	} catch (const std::exception &e) {
		error = std::string("WebRTC setup failed: ") + e.what();
		LOG("WebRTC operation failed (details omitted)");
		return false;
	}

	auto gather = std::make_shared<GatherWait>();
	auto weak = weak_from_this();

	mPc->onStateChange(guarded(weak, mCallbackGate, [](Stream &self, rtc::PeerConnection::State s) {
		if (self.mClosing || self.mEnded) return;
		switch (s) {
		case rtc::PeerConnection::State::New: self.mStateName = "new"; break;
		case rtc::PeerConnection::State::Connecting: self.mStateName = "connecting"; break;
		case rtc::PeerConnection::State::Connected: self.mStateName = "connected"; break;
		case rtc::PeerConnection::State::Disconnected: self.mStateName = "disconnected"; break;
		case rtc::PeerConnection::State::Failed: self.mStateName = "failed"; break;
		case rtc::PeerConnection::State::Closed: self.mStateName = "closed"; break;
		}
		LOG("Peer connection %s", self.mStateName.load());
		if (s == rtc::PeerConnection::State::Connected) {
			bool recovered = self.mDisconnectedUs.exchange(0) != 0;
			self.mConnected = true;
			if (recovered) { LOG("Transport recovered; requesting fresh IDR"); self.requestKeyframe(); }
		} else if (s == rtc::PeerConnection::State::Failed)
			self.end("Connection to Luna failed", EndKind::Transport);
		else if (s == rtc::PeerConnection::State::Disconnected) {
			self.mConnected = false;
			uint64_t expected = 0; self.mDisconnectedUs.compare_exchange_strong(expected, nowUs());
		} else if (s == rtc::PeerConnection::State::Closed)
			self.end("Connection closed", self.mDisconnectedUs ? EndKind::Transport : EndKind::Unknown);
	}));
	mPc->onGatheringStateChange([gather](rtc::PeerConnection::GatheringState s) {
		if (s == rtc::PeerConnection::GatheringState::Complete) {
			std::lock_guard<std::mutex> lock(gather->mutex);
			gather->done = true;
			gather->cv.notify_all();
		}
	});

	rtc::Description::Video video("0", rtc::Description::Direction::RecvOnly);
	const int level = requiredH264Level(mCfg.streamWidth,mCfg.streamHeight,mCfg.streamFps,mCfg.h264Level);
	char profile[16];
	// Keep the known-good constrained baseline negotiation. Raise only the level when required.
	snprintf(profile,sizeof(profile),"42e0%02x",level);
	video.addH264Codec(96, std::string("level-asymmetry-allowed=1;packetization-mode=1;profile-level-id=")+profile);
	mVideo = mPc->addTrack(video);

	uint32_t audioSsrc = 0;
	if (sceKernelGetRandomNumber(&audioSsrc, sizeof(audioSsrc)) < 0) {
		error = "Kernel RNG failed";
		return false;
	}
	audioSsrc = (audioSsrc & 0x7fffffff) | 1;
	rtc::Description::Audio audio("1", rtc::Description::Direction::SendRecv);
	audio.addOpusCodec(111, "minptime=10;stereo=1;sprop-stereo=1;useinbandfec=1");
	audio.addSSRC(audioSsrc, "vitaluna", "vitaluna", "vitaluna-audio");
	mAudio = mPc->addTrack(audio);

	auto depacketizer = std::make_shared<StrictRtpHandler>(guarded(weak, mCallbackGate, [](Stream &self) {
		std::lock_guard<std::mutex> lock(self.mVideoCallbackMutex);
		if (self.mVideoCb && !self.mClosing) { ++self.mStats.rtpLosses; self.mVideoCb(nullptr, 0); }
	}));
	mVideo->setMediaHandler(depacketizer);
	mVideo->chainMediaHandler(std::make_shared<rtc::RtcpReceivingSession>());
	mVideo->onFrame(guarded(weak, mCallbackGate, [](Stream &self, rtc::binary frame, rtc::FrameInfo) {
		VL_LAT_SCOPE(VideoCallback);
		if (self.mClosing) return;
		self.mStats.videoFrames++;
		self.mStats.videoBytes += frame.size();
		const auto vlLockStart=VL_LAT_NOW();
		std::lock_guard<std::mutex> lock(self.mVideoCallbackMutex);
		VL_LAT_RECORD(VideoCallbackLock,VL_LAT_ELAPSED(vlLockStart,VL_LAT_NOW()));
		if (self.mVideoCb && !self.mClosing)
			self.mVideoCb(reinterpret_cast<const uint8_t *>(frame.data()), frame.size());
	}));
	mVideo->onOpen(guarded(weak, mCallbackGate, [](Stream &self) {
		if (self.mClosing) return;
		LOG("Video track open");
		self.requestKeyframe();
	}));

	mAudio->setMediaHandler(std::make_shared<rtc::OpusRtpDepacketizer>());
	mAudio->chainMediaHandler(std::make_shared<rtc::RtcpReceivingSession>());
	mAudio->onFrame(guarded(weak, mCallbackGate, [](Stream &self, rtc::binary frame, rtc::FrameInfo info) {
		VL_LAT_SCOPE(AudioCallback);
		if (self.mClosing) return;
		self.mStats.audioFrames++;
		std::lock_guard<std::mutex> lock(self.mAudioCallbackMutex);
		if (self.mAudioCb && !self.mClosing)
			self.mAudioCb(reinterpret_cast<const uint8_t *>(frame.data()), frame.size(), info.timestamp);
	}));

	setupChannels();

	try {
		mPc->setLocalDescription(rtc::Description::Type::Offer);
	} catch (const std::exception &e) {
		error = std::string("Could not create offer: ") + e.what();
		LOG("WebRTC operation failed (details omitted)");
		return false;
	}

	{
		std::unique_lock<std::mutex> lock(gather->mutex);
		gather->cv.wait_for(lock, std::chrono::seconds(6), [&] { return gather->done; });
	}
	mPc->onGatheringStateChange(nullptr);

	auto desc = mPc->localDescription();
	if (!desc) {
		error = "No local description";
		return false;
	}
	sdp = std::string(*desc);
	logBlock("Local offer", sdp, 6000);
	return true;
}

void Stream::setupChannels() {
	auto weak = weak_from_this();
	rtc::DataChannelInit inputInit;
	inputInit.reliability.unordered = true;
	inputInit.reliability.maxRetransmits = 0;
	mInput = mPc->createDataChannel("inputChannel", inputInit);
	mInput->onOpen(guarded(weak, mCallbackGate, [](Stream &self) {
		if (self.mClosing) return;
		LOG("inputChannel open");
		self.mInputOpen = true;
		ProtoWriter ready;
		ProtoWriter msg;
		msg.message(36, ready);
		self.sendInput(msg.data());
	}));
	mInput->onClosed(guarded(weak, mCallbackGate, [](Stream &self) {
		if (self.mClosing) return;
		self.mInputOpen = false;
		self.end("The game session ended", self.mDisconnectedUs ? EndKind::Transport : EndKind::Unknown);
	}));
	mInput->onMessage(guarded(weak, mCallbackGate, [](Stream &self, rtc::message_variant m) {
		if (self.mClosing) return;
		if (auto b = std::get_if<rtc::binary>(&m))
			self.handleInputMessage(reinterpret_cast<const uint8_t *>(b->data()), b->size());
	}));

	rtc::DataChannelInit controlInit;
	mControl = mPc->createDataChannel("clientMessageChannel", controlInit);
	mControl->onOpen(guarded(weak, mCallbackGate, [](Stream &self) {
		if (self.mClosing) return;
		LOG("clientMessageChannel open");
		self.mControlOpen = true;
		self.sendHandshake();
	}));
	mControl->onClosed(guarded(weak, mCallbackGate, [](Stream &self) {
		if (self.mClosing) return;
		self.mControlOpen = false;
		self.end("The game session ended", self.mDisconnectedUs ? EndKind::Transport : EndKind::Unknown);
	}));
	mControl->onMessage(guarded(weak, mCallbackGate, [](Stream &self, rtc::message_variant m) {
		if (self.mClosing) return;
		if (auto b = std::get_if<rtc::binary>(&m))
			self.handleServerMessage(reinterpret_cast<const uint8_t *>(b->data()), b->size());
		else if (auto s = std::get_if<std::string>(&m))
			LOG("Control text omitted (%u bytes)", (unsigned)s->size());
	}));
}

bool Stream::applyAnswer(const std::string &sdp, std::string &error) {
	try {
		mPc->setRemoteDescription(rtc::Description(sdp, rtc::Description::Type::Answer));
	} catch (const std::exception &e) {
		error = std::string("Luna's answer was not accepted: ") + e.what();
		LOG("WebRTC operation failed (details omitted)");
		return false;
	}
	return true;
}

void Stream::sendControl(const std::vector<uint8_t> &msg) {
	std::lock_guard<std::mutex> lock(mSendMutex);
	if (mClosing || !mControl || !mControlOpen)
		return;
	try {
		mControl->send(reinterpret_cast<const std::byte *>(msg.data()), msg.size());
	} catch (const std::exception &e) {
		LOG("Control send failed");
	}
}

bool Stream::sendInput(const std::vector<uint8_t> &msg) {
 VL_LAT_SCOPE(InputSend);
 const auto vlInputLock=VL_LAT_NOW();
 std::lock_guard<std::mutex> lock(mSendMutex);
 VL_LAT_RECORD(InputSendLock,VL_LAT_ELAPSED(vlInputLock,VL_LAT_NOW()));
 if (mClosing || mEnded || !mInput || !mInputOpen || msg.empty()) return false;
 try {
  if (mInput->bufferedAmount() >= kMaxInputBuffered) { ++mStats.inputCongested; return false; }
  // libdatachannel false means accepted into its send queue, not rejected.
  mInput->send(reinterpret_cast<const std::byte *>(msg.data()), msg.size());
  ++mStats.inputAccepted;
  return true;
 } catch (...) { return false; }
}

void Stream::sendHandshake() {
	{
		ProtoWriter feat;
		feat.string(1, "server-reconfigure");
		feat.string(1, "client-display-config-flag");
		ProtoWriter msg;
		msg.message(30, feat);
		sendControl(msg.data());
	}
	{
		ProtoWriter res;
		res.varint(1, mCfg.streamWidth);
		res.varint(2, mCfg.streamHeight);
		ProtoWriter safe;
		ProtoWriter display;
		display.message(1, res);
		display.varint(2, mCfg.streamFps);
		display.message(3, safe);
		ProtoWriter codec;
		codec.varint(1, 0);
		codec.varint(2, mCfg.h264Profile);
		codec.varint(3, requiredH264Level(mCfg.streamWidth,mCfg.streamHeight,mCfg.streamFps,mCfg.h264Level));
		codec.varint(5, 4);
		ProtoWriter dsc;
		dsc.varint(1, 1);
		dsc.message(3, display);
		dsc.message(4, codec);
		dsc.varint(6, mCfg.minBitrate);
		dsc.varint(7, mCfg.maxBitrate);
		dsc.varint(8, mCfg.startBitrate);
		dsc.varint(9, 1);
		ProtoWriter msg;
		msg.message(40, dsc);
		sendControl(msg.data());
	}
	{
		ProtoWriter meta;
		meta.string(1, client::kBrowserName);
		meta.string(2, client::identity().browserVersion);
		meta.string(3, client::kOsName);
		meta.string(4, client::kOsName);
		meta.string(5, client::kOsName);
		meta.string(6, client::kOsVersion);
		ProtoWriter ctx;
		ctx.message(1, meta);
		ProtoWriter msg;
		msg.message(42, ctx);
		sendControl(msg.data());
	}
	LOG("Handshake sent: %dx%d@%d, profile %d level %d, %d-%d kbps", mCfg.streamWidth, mCfg.streamHeight,
	    mCfg.streamFps, mCfg.h264Profile, requiredH264Level(mCfg.streamWidth,mCfg.streamHeight,mCfg.streamFps,mCfg.h264Level), mCfg.minBitrate / 1000, mCfg.maxBitrate / 1000);
	mLastPingUs = 0;
	mLastIdleResetUs = nowUs();
	requestKeyframe();
}

void Stream::handleServerMessage(const uint8_t *data, size_t len) {
	if (len < 16) {
		LOG("Short server message (%u bytes)", len);
		return;
	}
	uint32_t plen = uint32_t(data[8]) | (uint32_t(data[9]) << 8) | (uint32_t(data[10]) << 16) | (uint32_t(data[11]) << 24);
	if (plen > len - 16)
		plen = len - 16;
	ProtoReader r(data + 16, plen);
	ProtoField f;
	while (r.next(f)) {
		switch (f.number) {
		case 2:
			break;
		case 10: {
			if (f.wireType != 2) break;
			uint64_t reason = 0;
			ProtoReader cr(f.data, f.len);
			ProtoField cf;
			while (cr.next(cf))
				if (cf.number == 3 && cf.wireType == 0)
					reason = cf.value;
			LOG("Server closed the connection (reason %llu)", (unsigned long long)reason);
			ProtoWriter ack;
			ProtoWriter msg;
			msg.message(13, ack);
			sendControl(msg.data());
			const bool normal = normalServerEnd(reason);
			end(normal ? "The game session ended" : "Luna closed the session (reason " + std::to_string(reason) + ")", normal ? EndKind::Normal : EndKind::Server);
			break;
		}
		case 11: {
			LOG("Idle warning from server");
			ProtoWriter empty;
			ProtoWriter msg;
			msg.message(12, empty);
			sendControl(msg.data());
			break;
		}
		case 20: {
			ProtoReader pr(f.data, f.len);
			ProtoField pf;
			uint64_t sent = 0;
			while (pr.next(pf))
				if (pf.number == 1)
					sent = pf.value;
			const uint64_t now = epochMs();
			if (sent && sent == mLastPingEpoch.load() && now >= sent && now-sent <= 2000) {
				mStats.rttMs = int64_t(now-sent); mStats.rttUpdatedUs = nowUs();
			}
			break;
		}
		default:
			LOG("Server message field %u (%u bytes)", f.number, f.len);
			break;
		}
	}
}

void Stream::handleInputMessage(const uint8_t *data, size_t len) {
	const uint8_t *p = data;
	size_t n = len;
	if (len >= 16) {
		uint32_t plen = uint32_t(data[8]) | (uint32_t(data[9]) << 8) | (uint32_t(data[10]) << 16) | (uint32_t(data[11]) << 24);
		if (plen == len - 16) {
			p = data + 16;
			n = plen;
		}
	}
	ProtoReader r(p, n);
	ProtoField f;
	while (r.next(f)) {
		if (f.number == 60)
			continue;
		// Input feedback is not needed for video recovery; avoid synchronous log spam.
		(void)f;
	}
}

void Stream::requestKeyframe() {
	uint64_t now = nowUs();
	if (mClosing) return;
	uint64_t last = mLastKeyframeUs.load();
	if (now - last < 300000 || !mLastKeyframeUs.compare_exchange_strong(last, now))
		return;
	mStats.keyframeRequests++;
	if (mVideo && mVideo->isOpen()) {
		try {
			mVideo->requestKeyframe();
		} catch (...) {
		}
	}
}

void Stream::updateBitrate(uint32_t dropped, uint32_t errors, uint32_t decoded,bool recovering,uint32_t recoveryEpoch) {
 if (!mCfg.adaptiveBitrate || !mConnected || !mVideo || !mVideo->isOpen() || mClosing) return;
 const uint64_t now = nowUs();
 const uint32_t received=mStats.videoFrames.load(), losses=mStats.rtpLosses.load();
 auto snapshot=[&]{mLastRateUs=now;mLastRateDrops=dropped;mLastRateErrors=errors;mLastRateDecoded=decoded;mLastRateReceived=received;mLastRateLosses=losses;mLastRecoveryEpoch=recoveryEpoch;};
 if (!mLastRateUs || now-mLastRateUs>10000000ULL) { if (!mRate) mRate=mCfg.startBitrate; mStats.requestedBitrate=mRate; mRatePolicy.reset(); snapshot(); return; }
 if (now-mLastRateUs<3000000ULL) return;
 const uint64_t rt=mStats.rttUpdatedUs.load();
 RateSample sample{dropped-mLastRateDrops,errors-mLastRateErrors,losses-mLastRateLosses,received-mLastRateReceived,decoded-mLastRateDecoded,mStats.rttMs.load(),rt && now>=rt && now-rt<3000000ULL,recovering||recoveryEpoch!=mLastRecoveryEpoch};
 snapshot();
 int next=mRatePolicy.update(mRate,mCfg.minBitrate,mCfg.maxBitrate,sample);
 if(next!=mRate) { try { if(mVideo->requestBitrate(unsigned(next))) {mRate=next;mStats.requestedBitrate=next;LOG("Adaptive bitrate requested: %d kbps (loss %u, drop %u, decode %u/%u, RTT %lld)",next/1000,sample.losses,sample.drops,sample.decoded,sample.received,(long long)sample.rtt);} } catch(...) {LOG("Adaptive bitrate feedback failed");} }
}

void Stream::tick() {
 const auto sample=nowUs();
 if(sample-mReplayLogUs>=5000000){
  mReplayLogUs=sample;auto total=replayWarnings.load()-mReplayBaseline;
  if(total!=mReplayReported){LOG("SRTP replay warnings: interval=%u total=%u (transport-wide, protection unchanged)",total-mReplayReported,total);mReplayReported=total;}
 }
	uint64_t disconnected = mDisconnectedUs.load();
	if (disconnected && nowUs() - disconnected > kRecoveryWindowUs) {
		end("Connection did not recover; please launch the game again", EndKind::Transport); return;
	}
	if (!mControlOpen || !mConnected)
		return;
	uint64_t now = nowUs();
	uint64_t interval = 1000000;
	if (now - mLastPingUs >= interval) {
		mLastPingUs = now;
		mPingsSent++;
		ProtoWriter ping;
		const uint64_t stamp=epochMs(); mLastPingEpoch=stamp;
		ping.varint(1, stamp);
		ProtoWriter msg;
		msg.message(20, ping);
		sendControl(msg.data());
	}
	if (now - mLastIdleResetUs >= 30000000) {
		mLastIdleResetUs = now;
		ProtoWriter empty;
		ProtoWriter msg;
		msg.message(12, empty);
		sendControl(msg.data());
	}
}

void Stream::end(const std::string &reason, EndKind kind) {
	if (mClosing)
		return;
	std::lock_guard<std::mutex> lock(mEndMutex);
	if (!mEnded) {
		mEndReason = reason;
		mEndKind = kind;
		mConnected = false;
		mEnded = true;
		LOG("Stream ending");
	}
}

void Stream::close() {
	if (mClosing.exchange(true))
		return;
	// Drain in-flight callbacks on the application thread before closing RTC.
	mCallbackGate->stopAndWait();
	// Wait for media callbacks before the caller destroys decoder/audio objects.
	onVideoFrame(nullptr);
	onAudioFrame(nullptr);
	if (mPc) {
		mPc->onStateChange(nullptr);
		try {
			mPc->close();
		} catch (...) {
		}
	}
	// Keep transport handles alive until the last in-flight guarded callback
	// releases its Stream reference. Never destroy them concurrently with sends.
	mConnected = false;
	mInputOpen = false;
	mControlOpen = false;
}

}
