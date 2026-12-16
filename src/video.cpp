#include "latency_vita.h"
#include "thread_profile.h"
#include "presentation_policy.h"
#include "video.h"
#include "playback_policy.h"
#include <algorithm>
#include "log.h"

#include <cstring>
#include <chrono>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/kernel/error.h>
#include <exception>
#include <psp2/kernel/sysmem.h>
#include <psp2/sysmodule.h>
#include <psp2/videodec.h>
#include <vita2d.h>

namespace vl {

static const int kMaxWidth = 1280;
static const int kMaxHeight = 720;
static const int kRefFrames = 4;

namespace {

class BitReader {
public:
	BitReader(const uint8_t *d, size_t n) {
		mData.reserve(n);
		int zeros = 0;
		for (size_t i = 0; i < n; i++) {
			if (zeros >= 2 && d[i] == 3) {
				zeros = 0;
				continue;
			}
			zeros = d[i] == 0 ? zeros + 1 : 0;
			mData.push_back(d[i]);
		}
	}
	uint32_t bit() {
		if (mPos >= mData.size() * 8) {
			mInvalid = true;
			return 0;
		}
		uint32_t b = (mData[mPos / 8] >> (7 - mPos % 8)) & 1;
		mPos++;
		return b;
	}
	uint32_t bits(int n) {
		uint32_t v = 0;
		while (n--)
			v = (v << 1) | bit();
		return v;
	}
	uint32_t ue() {
		int zeros = 0;
		while (zeros < 31 && !bit() && !mInvalid)
			zeros++;
		if (zeros >= 31 || mInvalid) { mInvalid = true; return 0; }
		return ((1u << zeros) - 1) + bits(zeros);
	}
	int32_t se() {
		uint32_t v = ue();
		return (v & 1) ? int32_t((v + 1) / 2) : -int32_t(v / 2);
	}
	bool valid() const { return !mInvalid; }
	size_t pos() const { return mPos; }
	size_t size() const { return mData.size() * 8; }
	uint32_t bitAt(size_t p) const { return (mData[p / 8] >> (7 - p % 8)) & 1; }

private:
	std::vector<uint8_t> mData;
	size_t mPos = 0;
	bool mInvalid = false;
};

struct SpsInfo {
	int codedW = 0, codedH = 0, w = 0, h = 0;
	uint32_t numRefFrames = 0;
	size_t vuiFlagPos = 0;
};

bool parseSps(BitReader &br, SpsInfo &info) {
	uint32_t profile = br.bits(8);
	br.bits(16);
	br.ue();
	uint32_t chroma = 1;
	if (profile == 100 || profile == 110 || profile == 122 || profile == 244 || profile == 44 || profile == 83 ||
	    profile == 86 || profile == 118 || profile == 128 || profile == 138 || profile == 139 || profile == 134) {
		chroma = br.ue();
		if (chroma == 3)
			br.bit();
		br.ue();
		br.ue();
		br.bit();
		if (br.bit()) {
			for (int i = 0; i < (chroma != 3 ? 8 : 12); i++) {
				if (br.bit()) {
					int size = i < 6 ? 16 : 64, last = 8, next = 8;
					for (int j = 0; j < size; j++) {
						if (next != 0)
							next = (last + br.se() + 256) % 256;
						last = next == 0 ? last : next;
					}
				}
			}
		}
	}
	br.ue();
	uint32_t pocType = br.ue();
	if (pocType == 0) {
		br.ue();
	} else if (pocType == 1) {
		br.bit();
		br.se();
		br.se();
		uint32_t n = br.ue();
		for (uint32_t i = 0; i < n && i < 256; i++)
			br.se();
	}
	info.numRefFrames = br.ue();
	br.bit();
	uint32_t mbW = br.ue() + 1;
	uint32_t mapH = br.ue() + 1;
	uint32_t frameMbsOnly = br.bit();
	if (!frameMbsOnly)
		br.bit();
	br.bit();
	uint32_t cl = 0, cr = 0, ct = 0, cb = 0;
	if (br.bit()) {
		cl = br.ue();
		cr = br.ue();
		ct = br.ue();
		cb = br.ue();
	}
	if (!br.valid() || chroma > 3 || mbW > 120 || mapH > 68 || cl > 1920 || cr > 1920 || ct > 1088 || cb > 1088)
		return false;
	info.vuiFlagPos = br.pos();
	info.codedW = int(mbW * 16);
	info.codedH = int(mapH * 16 * (2 - frameMbsOnly));
	uint32_t cropX = chroma == 0 ? 1 : 2;
	uint32_t cropY = (chroma == 1 ? 2 : 1) * (2 - frameMbsOnly);
	info.w = info.codedW - int((cl + cr) * cropX);
	info.h = info.codedH - int((ct + cb) * cropY);
	return info.codedW > 0 && info.codedH > 0 && info.w > 0 && info.h > 0 && br.pos() < br.size();
}

bool parseSps(const uint8_t *nal, size_t len, int &codedW, int &codedH, int &w, int &h, int *refs = nullptr) {
	if (len < 4) return false;
	BitReader br(nal + 1, len - 1);
	SpsInfo info;
	if (!parseSps(br, info))
		return false;
	codedW = info.codedW;
	codedH = info.codedH;
	w = info.w;
	h = info.h;
	if (refs)
		*refs = int(info.numRefFrames);
	return true;
}

template <typename F> void forEachNal(const uint8_t *d, size_t n, F fn) {
	size_t i = 0;
	auto findStart = [&](size_t from) -> size_t {
		for (size_t k = from; k + 3 <= n; k++)
			if (d[k] == 0 && d[k + 1] == 0 && (d[k + 2] == 1 || (k + 4 <= n && d[k + 2] == 0 && d[k + 3] == 1)))
				return k;
		return n;
	};
	i = findStart(0);
	while (i < n) {
		size_t sc = (d[i + 2] == 1) ? 3 : 4;
		size_t start = i + sc;
		size_t next = findStart(start);
		if (start < next)
			fn(d + start, next - start);
		i = next;
	}
}

}

VideoDecoder::VideoDecoder() {}

VideoDecoder::~VideoDecoder() {
	stop();
	if (hasTextures()) {
		if (onRenderThread())
			releaseTextures();
		else
			LOG("Video decoder destroyed off the render thread with textures still allocated");
	}
}

bool VideoDecoder::initDecoder() {
	// The decoder library is imported via SceVideodec_stub. Do not call the
	// unsupported public AVCDEC module ID (0x805A1000 on the test console).
	int ret;

	SceVideodecQueryInitInfoHwAvcdec init;
	memset(&init, 0, sizeof(init));
	init.size = sizeof(init);
	init.horizontal = kMaxWidth;
	init.vertical = kMaxHeight;
	init.numOfRefFrames = kRefFrames;
	init.numOfStreams = 1;
	LOG("Initialising AVC decoder: %dx%d, refs %d", kMaxWidth, kMaxHeight, kRefFrames);
	ret = sceVideodecInitLibrary(SCE_VIDEODEC_TYPE_HW_AVCDEC, &init);
	if (ret < 0) {
		LOG("sceVideodecInitLibrary: 0x%08X", ret);
		return false;
	}
	mLibInit = true;

	SceAvcdecQueryDecoderInfo query;
	memset(&query, 0, sizeof(query));
	query.horizontal = kMaxWidth;
	query.vertical = kMaxHeight;
	query.numOfRefFrames = kRefFrames;
	SceAvcdecDecoderInfo info;
	memset(&info, 0, sizeof(info));
	ret = sceAvcdecQueryDecoderMemSize(SCE_VIDEODEC_TYPE_HW_AVCDEC, &query, &info);
	if (ret < 0) {
		LOG("sceAvcdecQueryDecoderMemSize: 0x%08X", ret);
		return false;
	}

	auto *ctrl = new SceAvcdecCtrl;
	memset(ctrl, 0, sizeof(*ctrl));
	size_t size = (info.frameMemSize + 0xFFFFF) & ~0xFFFFF;
	mMemBlock = sceKernelAllocMemBlock("avcdec", SCE_KERNEL_MEMBLOCK_TYPE_USER_MAIN_PHYCONT_NC_RW, size, nullptr);
	if (mMemBlock < 0) {
		LOG("Decoder memory: 0x%08X (size 0x%zx)", mMemBlock, size);
		delete ctrl;
		return false;
	}
	ret = sceKernelGetMemBlockBase(mMemBlock, &ctrl->frameBuf.pBuf);
	if (ret < 0 || !ctrl->frameBuf.pBuf) {
		LOG("Decoder memory base: 0x%08X", ret);
		delete ctrl;
		return false;
	}
	ctrl->frameBuf.size = size;
	mFrameMemSize = size;
	ret = sceAvcdecCreateDecoder(SCE_VIDEODEC_TYPE_HW_AVCDEC, ctrl, &query);
	if (ret < 0) {
		LOG("sceAvcdecCreateDecoder: 0x%08X", ret);
		delete ctrl;
		return false;
	}
	mDecoder = ctrl;

	for (auto &t : mTextures) {
		t = vita2d_create_empty_texture_format(kMaxWidth, kMaxHeight, SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR);
		if (!t) {
			LOG("Video texture allocation failed");
			return false;
		}
	}
	LOG("H.264 decoder ready (frame memory %u bytes)", unsigned(size));
	return true;
}

bool VideoDecoder::resetDecoder() {
	auto *ctrl = static_cast<SceAvcdecCtrl *>(mDecoder);
	SceAvcdecBuf frameBuf{};
	if (ctrl) {
		frameBuf = ctrl->frameBuf;
		int ret = sceAvcdecDeleteDecoder(ctrl);
		if (ret < 0) { LOG("Decoder delete for recovery: 0x%08X", ret); return false; }
		mDecoder = nullptr;
	} else {
		if (!mLibInit || mMemBlock < 0 || !mFrameMemSize) return false;
		if (sceKernelGetMemBlockBase(mMemBlock, &frameBuf.pBuf) < 0 || !frameBuf.pBuf) return false;
		frameBuf.size = mFrameMemSize;
		ctrl = new SceAvcdecCtrl;
	}
	memset(ctrl, 0, sizeof(*ctrl));
	ctrl->frameBuf = frameBuf;
	SceAvcdecQueryDecoderInfo query{};
	query.horizontal = kMaxWidth; query.vertical = kMaxHeight; query.numOfRefFrames = kRefFrames;
	int ret = sceAvcdecCreateDecoder(SCE_VIDEODEC_TYPE_HW_AVCDEC, ctrl, &query);
	if (ret < 0) { LOG("Decoder recreate failed: 0x%08X", ret); delete ctrl; mDecoder = nullptr; return false; }
	mDecoder = ctrl;
	LOG("Decoder recreated for IDR recovery (%u)", ++mResets);
	return true;
}

void VideoDecoder::termDecoder() {
	if (mDecoder) {
		auto *ctrl = static_cast<SceAvcdecCtrl *>(mDecoder);
		sceAvcdecDeleteDecoder(ctrl);
		delete ctrl;
		mDecoder = nullptr;
	}
	if (mMemBlock >= 0) {
		sceKernelFreeMemBlock(mMemBlock);
		mMemBlock = -1;
	}
	if (mLibInit) {
		sceVideodecTermLibrary(SCE_VIDEODEC_TYPE_HW_AVCDEC);
		mLibInit = false;
	}
	mFront = -1;
	// Textures are not freed here: stop() can run on a worker thread, and the
	// GXM context may only be waited on by the render thread. The owner calls
	// releaseTextures() on the render thread (App::retireVideo).
}

static std::atomic<bool> gRenderThreadSet{false};
static SceUID gRenderThread = -1;

void VideoDecoder::setRenderThread() {
	gRenderThread = sceKernelGetThreadId();
	gRenderThreadSet = true;
}

bool VideoDecoder::onRenderThread() { return gRenderThreadSet && sceKernelGetThreadId() == gRenderThread; }

bool VideoDecoder::hasTextures() const {
	for (auto *t : mTextures)
		if (t)
			return true;
	return false;
}

void VideoDecoder::releaseTextures() {
	if (!hasTextures())
		return;
	if (!onRenderThread()) {
		LOG("Video textures not released: called off the render thread");
		return;
	}
	{
		std::lock_guard<std::mutex> lock(mSurfaceMutex);
		mFront = -1;
		mRenderSurface = -1;
	}
	vita2d_wait_rendering_done();
	for (auto &t : mTextures) {
		if (t)
			vita2d_free_texture(t);
		t = nullptr;
	}
}

bool VideoDecoder::start(int fps,int presentationMode) {
 mPresentationMode=presentationMode;
 LOG("Presentation mode=%d (%s)",mPresentationMode,presentationName(mPresentationMode));
	mLastColourInfo=0xffffffffu;
	LOG("RGB output: decoder defaults (CPU range override retired)");
	mFps = fps >= 60 ? 60 : 30;
	if (!initDecoder()) {
		termDecoder();
		return false;
	}
 if(mPresentationMode==5){mWakeFlag=sceKernelCreateEventFlag("VLDecoderWake",0,0,nullptr);LOG("Decoder wake: %s (uid=%d)",mWakeFlag>=0?"native event flag":"legacy fallback",mWakeFlag);}
 else LOG("Decoder wake: legacy condition variable");
	mWaitIdr = true;
	mRunning = true;
	try {
		mThread = std::thread([this] { run(); });
	} catch (const std::exception &) {
		LOG("Video worker creation failed (details omitted)");
		stop();
		return false;
	}
	return true;
}

void VideoDecoder::stop() {
 bool running;
 {std::lock_guard<std::mutex> lock(mMutex);running=mRunning.exchange(false);if(running)notifyDecoder();}
 if(running&&mThread.joinable())mThread.join();
 {std::lock_guard<std::mutex> lock(mMutex);if(mWakeFlag>=0){sceKernelDeleteEventFlag(mWakeFlag);mWakeFlag=-1;}mQueue.clear();mQueueBytes=0;}
	termDecoder();
}

void VideoDecoder::extendWarmup(uint64_t now) {
 const uint64_t until=now+kVideoWarmupUs;
 auto previous=mWarmUntil.load();
 while(previous<until&&!mWarmUntil.compare_exchange_weak(previous,until)) {}
}
bool VideoDecoder::queueWarm(uint64_t now) const { return mRecovering.load() || videoWarmup(now,mWarmUntil.load()); }
// Called with mMutex held. A set bit persists across unlock/wait, preventing
// a lost wakeup if the producer publishes before the consumer begins waiting.
void VideoDecoder::notifyDecoder(){
 if(mWakeFlag>=0){sceKernelSetEventFlag(mWakeFlag,1);return;}
 mCv.notify_one();
}
void VideoDecoder::push(const uint8_t *data, size_t size) {
 VL_LAT_SCOPE(VideoPush);
 const auto vlQueueLock=VL_LAT_NOW();
 std::lock_guard<std::mutex> lock(mMutex);
 VL_LAT_RECORD(VideoQueueLock,VL_LAT_ELAPSED(vlQueueLock,VL_LAT_NOW()));
 if (!mRunning) return;
 const uint64_t now=sceKernelGetProcessTimeWide();
 const uint64_t age=mQueue.empty()?0:now-mQueue.front().arrival;
 // Widen before deciding to discard; even one 160ms stall can be harmless.
 if(videoQueuePressure(mQueue.size(),age,mFps)) {
  if(!queueWarm(now)) ++mQueuePressureEvents;
  extendWarmup(now);
 }
 const bool warm=queueWarm(now);
 unsigned reason=0;
 if(!data || !size) reason=RtpLoss;
 else if(size>2*1024*1024) reason=InvalidAu;
 if(!mQueue.empty()&&videoQueueExpired(now,mQueue.front().arrival,mFps,warm))reason|=QueueAge;
 if(mQueue.size()>=videoQueueLimit(warm))reason|=QueueCount;
 if(size>kVideoQueueBytes-mQueueBytes)reason|=QueueBytes;
 if(reason){
  if(reason&RtpLoss)++mRtpDiscontinuities;
  if(reason&(QueueAge|QueueCount|QueueBytes))++mQueueOverflows;
  if(reason&QueueAge)mStale+=mQueue.size();
  mDropped+=mQueue.size();mQueue.clear();mQueueBytes=0;
  extendWarmup(now);mResync.fetch_or(reason);notifyDecoder();
  if(reason&(RtpLoss|InvalidAu))return;
 }
 ++mReceived;
 mQueue.push_back({std::vector<uint8_t>(data,data+size),now});mQueueBytes+=size;
 if(mQueue.size()>mQueuePeak.load())mQueuePeak=uint32_t(mQueue.size());
 notifyDecoder();
}

vita2d_texture *VideoDecoder::frame(int &width, int &height) {
	const auto vlSurfaceLock=VL_LAT_NOW();
	std::lock_guard<std::mutex> lock(mSurfaceMutex);
	VL_LAT_RECORD(SurfaceAcquireLock,VL_LAT_ELAPSED(vlSurfaceLock,VL_LAT_NOW()));
	int latest=mFront;
	const auto now=sceKernelGetProcessTimeWide();
 int f=presentationSurface(latest,mRenderSurface,mLastPresented,mSurfaceSequence,mSurfaceReadyUs,now,mFps,mRecovering.load(),mPresentationMode);
	if(f>=0&&f!=latest)++mPresentationBuffered;
	if (f < 0) return nullptr;
	if(mSurfaceSequence[f]>mLastPresented && now>=mSurfaceReadyUs[f])VL_LAT_RECORD(SurfaceReadyToAcquire,now-mSurfaceReadyUs[f]);
 mRenderSurface = f;
	width = mSurfaceWidth[f];
	height = mSurfaceHeight[f];
	return mTextures[f];
}

void VideoDecoder::releaseFrame() {
	std::lock_guard<std::mutex> lock(mSurfaceMutex);
	if (mRenderSurface >= 0) {
		const auto sequence = mSurfaceSequence[mRenderSurface];
		if (sequence > mLastPresented) {
			mPresentationSkipped+=sequence-mLastPresented-1;
			const auto now=sceKernelGetProcessTimeWide();
			if(now>=mSurfaceReadyUs[mRenderSurface]){mPresentationAgeSum+=now-mSurfaceReadyUs[mRenderSurface];VL_LAT_RECORD(SurfaceAge,now-mSurfaceReadyUs[mRenderSurface]);}
			mLastPresented = sequence; ++mPresented;
		} else ++mPresentationRepeated;
	}
	mRenderSurface = -1;
}

void VideoDecoder::beginRecovery(bool hard,const char *reason) {
 const auto now=sceKernelGetProcessTimeWide();
 const bool already=mRecovering.exchange(true);
 if(!already){++mRecoveryEpoch;mRecoveryRequests=0;}
 if(!already || !mWaitIdr || (hard&&!mResetPending)) LOG("Video recovery: %s",reason);
 extendWarmup(now);mTrial.interrupt();mWaitIdr=true;mResetPending|=hard;
 mTrialStartUs=0;
}

void VideoDecoder::run() {
	profiling::ThreadProbe probe(profiling::Role::Decoder,"decoder");
	uint64_t lastRequest = 0, lastLog = 0;
	while (mRunning) {
		probe.sample(VL_LAT_NOW());
		std::vector<uint8_t> au;
		uint64_t arrival = 0;
		unsigned resync;
		{
			std::unique_lock<std::mutex> lock(mMutex);
   if(mWakeFlag>=0){
    if(mRunning&&!mResync&&mQueue.empty()){
     const int flag=mWakeFlag;lock.unlock();SceUInt timeout=200000;unsigned bits=0;
     const int rc=sceKernelWaitEventFlag(flag,1,SCE_EVENT_WAITOR|SCE_EVENT_WAITCLEAR_PAT,&bits,&timeout);
     const auto wakeAt=VL_LAT_NOW();lock.lock();VL_LAT_RECORD(DecoderWake,VL_LAT_ELAPSED(wakeAt,VL_LAT_NOW()));
     if(rc<0&&uint32_t(rc)!=uint32_t(SCE_KERNEL_ERROR_WAIT_TIMEOUT)){LOG("Decoder native wait failed 0x%08x; using legacy",unsigned(rc));sceKernelDeleteEventFlag(mWakeFlag);mWakeFlag=-1;}
    }
   }else mCv.wait_for(lock, std::chrono::milliseconds(200), [this] { return !mRunning || mResync || !mQueue.empty(); });
			if (!mRunning) break;
			resync = mResync.exchange(0);
			if (!mQueue.empty()) {
				const auto now = sceKernelGetProcessTimeWide();
				if(videoQueuePressure(mQueue.size(),now-mQueue.front().arrival,mFps)) {
     if(!queueWarm(now))++mQueuePressureEvents;
     extendWarmup(now);
    }
    if (videoQueueExpired(now, mQueue.front().arrival, mFps,queueWarm(now))) {
     ++mQueueOverflows;mStale+=mQueue.size();mDropped+=mQueue.size();mQueue.clear();mQueueBytes=0;resync|=QueueAge;
				} else { arrival = mQueue.front().arrival; VL_LAT_RECORD(VideoQueue,VL_LAT_ELAPSED(arrival,now)); au = std::move(mQueue.front().data); mQueueBytes-=au.size(); mQueue.pop_front(); }
			}
		}
		uint64_t now = sceKernelGetProcessTimeWide();
		if(resync){
   if(resync&RtpLoss)beginRecovery(false,"RTP discontinuity");
   if(resync&QueueAge)beginRecovery(false,"queue absolute age limit");
   if(resync&QueueCount)beginRecovery(false,"queue absolute frame limit");
   if(resync&QueueBytes)beginRecovery(false,"queue byte limit");
   if(resync&InvalidAu)beginRecovery(false,"invalid access unit");
  }
		// A quiet/idle stream is not a failed decoder. Start a fresh observation window
		// after an input pause, otherwise measure against the last actual output.
		if(!au.empty()) {if(!mLastAuUs || now-mLastAuUs>500000) mTrialStartUs=now; mLastAuUs=now;}
		if (!mWaitIdr && videoWatchdog(now,mLastOutputUs,mTrialStartUs,!au.empty()))
			beginRecovery(true,"no decoded output despite incoming video");
		if (!au.empty()) {
			mQueueDelayUs = uint32_t(std::min<uint64_t>(now >= arrival ? now-arrival : 0, UINT32_MAX));
			const auto start = sceKernelGetProcessTimeWide();
			decode(au);
			VL_LAT_RECORD(VideoDecode,VL_LAT_ELAPSED(start,VL_LAT_NOW()));
			mDecodeTimeUs = uint32_t(std::min<uint64_t>(sceKernelGetProcessTimeWide()-start, UINT32_MAX));
		}
		if (mWaitIdr && (mReceived || mResetPending) && now-lastRequest >= keyframeRetryUs(mRecoveryRequests)) {
			lastRequest = now; ++mRecoveryRequests;
			if (mNeedKeyframe) mNeedKeyframe();
		}
		if (now-lastLog >= 2000000 && mReceived) {
			lastLog=now;
			LOG("Video received=%u decoded=%u dropped=%u errors=%u no-output=%u resets=%u wait-IDR=%u shown=%u stale=%u queue-us=%u decode-us=%u", mReceived.load(), mDecoded.load(), mDropped.load(), mErrors.load(), mNoOutput, mResets, unsigned(mWaitIdr.load()), mPresented.load(), mStale.load(), mQueueDelayUs.load(), mDecodeTimeUs.load());
   LOG("Video queue diagnostics: RTP discontinuities=%u hard-overflows=%u soft-widen=%u peak=%u",mRtpDiscontinuities.load(),mQueueOverflows.load(),mQueuePressureEvents.load(),mQueuePeak.load());
            {std::lock_guard<std::mutex> lock(mSurfaceMutex);LOG("Presentation queue: skipped=%u repeated=%u buffered=%u age-avg-us=%llu",mPresentationSkipped,mPresentationRepeated,mPresentationBuffered,(unsigned long long)(mPresented.load()?mPresentationAgeSum/mPresented.load():0));}
		}
	}
}

bool VideoDecoder::decode(std::vector<uint8_t> &au) {
	bool hasIdr = false, hasSlice = false, hasSps = false, hasPps = false;
	static const uint8_t kStart[4] = {0, 0, 0, 1};
	forEachNal(au.data(), au.size(), [&](const uint8_t *nal, size_t len) {
		int type = nal[0] & 0x1f;
		if (type >= 1 && type <= 5) hasSlice = true;
		if (type == 5) hasIdr = true;
		if (type == 7) {
			int cw, ch, w, h, refs = 0;
			if (parseSps(nal, len, cw, ch, w, h, &refs)) {
				if (cw != mCodedWidth || ch != mCodedHeight || w != mWidth || h != mHeight)
					LOG("Stream resolution %dx%d (coded %dx%d, %d refs), original SPS", w, h, cw, ch, refs);
				// The decoder is created for kRefFrames; a stream needing more will produce decode errors.
				if (refs > kRefFrames && refs != mRefWarned) {
					LOG("Warning: stream uses %d reference frames, decoder is configured for %d", refs, kRefFrames);
					mRefWarned = refs;
				}
				mCodedWidth = cw; mCodedHeight = ch; mWidth = w; mHeight = h;
				mSps.assign(kStart,kStart+4); mSps.insert(mSps.end(),nal,nal+len); hasSps=true;
			}
		} else if (type == 8 && len > 1) {
			mPps.assign(kStart,kStart+4); mPps.insert(mPps.end(),nal,nal+len); hasPps=true;
		}
	});
	if (!hasSlice) return false;
	if (mWaitIdr) {
		if (!hasIdr || mSps.empty() || mPps.empty() || !mCodedWidth || !mCodedHeight) { ++mDropped; return false; }
		const auto now=sceKernelGetProcessTimeWide();
  // Queue pressure is not a hardware fault. Recreate only on a decode error
  // or sustained incoming slices without output; never on an interrupted good trial.
		if (mResetPending) {
			if(!mayResetVideo(now,mLastResetUs)){++mDropped;return false;}
			mLastResetUs=now;
			extendWarmup(now);
			if (!resetDecoder()) { ++mDropped; return false; }
			extendWarmup(sceKernelGetProcessTimeWide());
			mResetPending = false;
		}
		// Put parameter sets before the IDR, including the case where SPS and PPS arrived separately.
		if (!hasSps || !hasPps) {
			std::vector<uint8_t> prefixed;
			prefixed.reserve(mSps.size()+mPps.size()+au.size());
			prefixed.insert(prefixed.end(),mSps.begin(),mSps.end());
			prefixed.insert(prefixed.end(),mPps.begin(),mPps.end());
			prefixed.insert(prefixed.end(),au.begin(),au.end()); au.swap(prefixed);
		}
		mTrialStartUs = sceKernelGetProcessTimeWide(); // real output timestamp is never fabricated
		extendWarmup(mTrialStartUs);
		mWaitIdr = false;
	}
	if (!mDecoder || mCodedWidth <= 0 || mCodedHeight <= 0 || mCodedWidth > kMaxWidth || mCodedHeight > kMaxHeight) {
		++mDropped; beginRecovery(true,"decoder unavailable or invalid dimensions"); return false;
	}

	int back = 0;
	{
		std::lock_guard<std::mutex> lock(mSurfaceMutex);
		back=writableSurface(mFront,mRenderSurface,mSurfaceSequence);
		// Renderer must not select the predecessor while hardware writes into it.
		mSurfaceSequence[back]=0;mSurfaceReadyUs[back]=0;
	}
	// Only this worker publishes surfaces; renderer can only acquire the published one.
	vita2d_texture *tex = mTextures[back];

	au.resize(au.size() + 64, 0);
	SceAvcdecAu sceAu;
	memset(&sceAu, 0, sizeof(sceAu));
	sceAu.es.pBuf = au.data();
	sceAu.es.size = au.size() - 64;
	sceAu.dts.lower = 0xFFFFFFFF;
	sceAu.dts.upper = 0xFFFFFFFF;
	sceAu.pts.lower = 0xFFFFFFFF;
	sceAu.pts.upper = 0xFFFFFFFF;

	SceAvcdecPicture picture;
	memset(&picture, 0, sizeof(picture));
	SceAvcdecPicture *pictures[1] = {&picture};
	SceAvcdecArrayPicture array;
	memset(&array, 0, sizeof(array));
	array.numOfElm = 1;
	array.pPicture = pictures;

	picture.size = sizeof(picture);
	picture.frame.pixelType = SCE_AVCDEC_PIXELFORMAT_RGBA8888;
	picture.frame.framePitch = vita2d_texture_get_stride(tex) / 4;
	picture.frame.frameWidth = mCodedWidth;
	picture.frame.frameHeight = mCodedHeight;
	picture.frame.pPicture[0] = vita2d_texture_get_datap(tex);

	const auto vlAvcStart=VL_LAT_NOW();
	int ret = sceAvcdecDecode(static_cast<SceAvcdecCtrl *>(mDecoder), &sceAu, &array);
	VL_LAT_RECORD(AvcCall,VL_LAT_ELAPSED(vlAvcStart,VL_LAT_NOW()));
	if (ret < 0) {
		uint32_t n = ++mErrors;
		if (n <= 20 || n % 100 == 0)
			LOG("sceAvcdecDecode 0x%08X (size %u, errors %u)", ret, au.size() - 64, n);
		beginRecovery(true,"hardware decoder error");
		return false;
	}
	if (array.numOfOutput > 0) {
        // Encoded colour metadata does not establish the decoder RGB output range.
        const uint32_t colour=uint32_t(picture.info.colourPrimaries)|(uint32_t(picture.info.transferCharacteristics)<<8)|(uint32_t(picture.info.matrixCoefficients)<<16)|(uint32_t(picture.info.videoFullRangeFlag)<<24);
        if(colour!=mLastColourInfo){mLastColourInfo=colour;LOG("Decoder colour metadata: primaries=%u transfer=%u matrix=%u full-range=%u (RGB output not inferred)",unsigned(picture.info.colourPrimaries),unsigned(picture.info.transferCharacteristics),unsigned(picture.info.matrixCoefficients),unsigned(picture.info.videoFullRangeFlag));}
        // Do not touch the decoded pixel buffer on CPU. The previous pass took
        // ~122ms per frame on hardware; a GPU implementation requires validation.
		{
			std::lock_guard<std::mutex> lock(mSurfaceMutex);
			mSurfaceWidth[back] = mWidth; mSurfaceHeight[back] = mHeight;
			mSurfaceSequence[back] = mDecoded.load()+1;
			mSurfaceReadyUs[back]=sceKernelGetProcessTimeWide();
			mFront = back;
		}
		mLastOutputUs = sceKernelGetProcessTimeWide();
  if(mRecovering){
   if(mResync.load())mTrial.interrupt();
   else if(mTrial.output(mLastOutputUs,mQueueDelayUs.load(),mFps)){
    mRecovering=false;extendWarmup(mLastOutputUs);
    LOG("Video recovery completed after sustained output; resets=%u requests=%u",mResets,mRecoveryRequests);mRecoveryRequests=0;
   }
  }
  mTrialStartUs=0;
		uint32_t n = ++mDecoded;
		if (n == 1)
			LOG("First video frame decoded");
	} else ++mNoOutput;
	return true;
}

}
