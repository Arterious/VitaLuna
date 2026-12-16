#include "latency_vita.h"
#include "thread_profile.h"
#include "audio.h"
#include "log.h"

#include <algorithm>
#include <cstring>
#include <exception>
#include <opus/opus.h>
#include <psp2/audioout.h>

namespace vl {

static const int kRate = 48000;
static const int kGrain = 512;
static const size_t kRingFrames = kRate / 2;

AudioPlayer::~AudioPlayer() { stop(); }

bool AudioPlayer::start() {
	int err = 0;
	mOpus = opus_decoder_create(kRate, 2, &err);
	if (!mOpus) {
		LOG("opus_decoder_create failed: %d", err);
		return false;
	}
	mPort = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_BGM, kGrain, kRate, SCE_AUDIO_OUT_MODE_STEREO);
	if (mPort < 0) {
		LOG("sceAudioOutOpenPort: 0x%08X", mPort);
		opus_decoder_destroy(mOpus);
		mOpus = nullptr;
		return false;
	}
	int vol[2] = {SCE_AUDIO_VOLUME_0DB, SCE_AUDIO_VOLUME_0DB};
	sceAudioOutSetVolume(mPort, (SceAudioOutChannelFlag)(SCE_AUDIO_VOLUME_FLAG_L_CH | SCE_AUDIO_VOLUME_FLAG_R_CH), vol);
	mRing.assign(kRingFrames * 2, 0);
	mRead = mWrite = mFill = 0;
	mPrimed = false;
	mUnderruns = 0;
	mConcealed = 0; mHaveTimestamp = false; mNextTimestamp = 0; mPolicy.reset(); mBuffered=0; mTarget=mPolicy.target(); mTrimmed=0;
	mRunning = true;
	try {
		mThread = std::thread([this] { run(); });
	} catch (const std::exception &) {
		LOG("Audio worker creation failed (details omitted)");
		stop();
		return false;
	}
	LOG("Audio ready: %d frames, %d Hz", kGrain, kRate);
	return true;
}

void AudioPlayer::stop() {
	mRunning = false;
	if (mThread.joinable())
		mThread.join();
	std::lock_guard<std::mutex> lock(mMutex);
	if (mPort >= 0) {
		sceAudioOutReleasePort(mPort);
		mPort = -1;
	}
	if (mOpus) {
		opus_decoder_destroy(mOpus);
		mOpus = nullptr;
	}
}

void AudioPlayer::appendPcm(const int16_t *pcm, int frames) {
	if (frames <= 0 || frames > 5760) return;
	const size_t drop = mPolicy.overflowDrop(mFill,size_t(frames));
	if (drop) { mRead = (mRead+drop)%kRingFrames; mFill-=drop; mTrimmed+=drop; mPolicy.disruption(); }
	const size_t first = std::min(size_t(frames),kRingFrames-mWrite);
	std::memcpy(mRing.data()+mWrite*2,pcm,first*2*sizeof(int16_t));
	if (first<size_t(frames)) std::memcpy(mRing.data(),pcm+first*2,(size_t(frames)-first)*2*sizeof(int16_t));
	mWrite=(mWrite+size_t(frames))%kRingFrames;
	mFill+=frames; mBuffered=mFill;
}

void AudioPlayer::pushOpus(const uint8_t *data, size_t size, uint32_t timestamp, bool timed) {
	const auto vlAudioLock=VL_LAT_NOW();
	std::lock_guard<std::mutex> lock(mMutex);
	VL_LAT_RECORD(AudioLock,VL_LAT_ELAPSED(vlAudioLock,VL_LAT_NOW()));
	if (!mRunning || !mOpus || !data || size == 0 || size > 65536) return;
	int16_t pcm[5760 * 2];
	if (timed && mHaveTimestamp) {
		int32_t gap = int32_t(timestamp - mNextTimestamp);
		// Late or duplicate packet: do not decode twice or move the audio clock backwards.
		if (gap < 0 && gap > -48000) return;
		if (gap > 0 && gap <= 5760 && gap % 120 == 0) {
			while (gap > 0) {
				int chunk = std::min(gap, 960);
				int frames = opus_decode(mOpus, nullptr, 0, pcm, chunk, 0);
				if (frames != chunk) break;
				appendPcm(pcm, frames); mConcealed += frames; gap -= frames;
			}
		} else if (gap != 0) {
			// Discontinuity: discard stale queued PCM and re-prime, never generate seconds of filler.
			mRead = mWrite = mFill = 0; mPrimed = false; mPolicy.disruption(); mBuffered=0;
		}
	}
	const auto vlOpusStart=VL_LAT_NOW();
	int frames = opus_decode(mOpus, data, int(size), pcm, 5760, 0);
	VL_LAT_RECORD(OpusDecode,VL_LAT_ELAPSED(vlOpusStart,VL_LAT_NOW()));
	if (frames <= 0) return;
	appendPcm(pcm, frames);
	mHaveTimestamp = timed; mNextTimestamp = timestamp + uint32_t(frames);
}

void AudioPlayer::run() {
	profiling::ThreadProbe probe(profiling::Role::Audio,"audio-output");
	std::vector<int16_t> out(kGrain * 2);
	while (mRunning) {
		probe.sample(VL_LAT_NOW());
		{
			const auto vlOutputLock=VL_LAT_NOW();
			std::lock_guard<std::mutex> lock(mMutex);
			VL_LAT_RECORD(AudioOutputLock,VL_LAT_ELAPSED(vlOutputLock,VL_LAT_NOW()));
			if (!mPrimed && mFill >= mPolicy.target())
				mPrimed = true;
			if (mPrimed && mFill >= size_t(kGrain)) {
				// Blend one extra sample frame when correcting accumulated buffer excess.
				if (mPolicy.driftDrop(mFill) && mFill > size_t(kGrain)) {
					const size_t next=(mRead+1)%kRingFrames;
					for (int c=0;c<2;++c) mRing[next*2+c]=int16_t((int(mRing[mRead*2+c])+int(mRing[next*2+c]))/2);
					mRead=next; --mFill; ++mTrimmed;
				}
				const size_t first=std::min(size_t(kGrain),kRingFrames-mRead);
				std::memcpy(out.data(),mRing.data()+mRead*2,first*2*sizeof(int16_t));
				if (first<size_t(kGrain)) std::memcpy(out.data()+first*2,mRing.data(),(size_t(kGrain)-first)*2*sizeof(int16_t));
				mRead=(mRead+kGrain)%kRingFrames;
				mFill-=kGrain; mPolicy.played();
			} else {
				if (mPrimed) {
					mUnderruns++;
					mPolicy.underrun();
					mPrimed = false;
				}
				std::fill(out.begin(), out.end(), 0);
			}
			mBuffered=mFill; mTarget=mPolicy.target();
			VL_LAT_RECORD(AudioBuffered,uint64_t(mFill)*1000000u/48000u);
		}
		const auto vlAudioOut=VL_LAT_NOW();
		int ret = sceAudioOutOutput(mPort, out.data());
		VL_LAT_RECORD(AudioOutput,VL_LAT_ELAPSED(vlAudioOut,VL_LAT_NOW()));
		if (ret < 0) {
			LOG("Audio output failed: 0x%08X", ret);
			mRunning = false;
		}
	}
}

}
