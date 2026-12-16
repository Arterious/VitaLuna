// Launching, running and ending a Luna stream, including in-game input and keyboard.
#include "app.h"

namespace vl {
namespace app {

void App::launch(const Game &game, bool relaunch) {
 stopArtwork();
 mPlayingGame = game; mPlayingTitle = game.title; mRelaunchTried = relaunch;
 if(!relaunch) mShooterMapping=mCfg.shooterMapping;
 LOG("Controller mapping: %s",mShooterMapping.load()?"Shooter":"Standard");
 setBusy(relaunch ? "Waiting for Wi-Fi to relaunch game" : "Preparing " + game.title);
 startJob([this, game, relaunch]() {
  if(relaunch) {
   const auto deadline=nowUs()+kRelaunchWaitUs;
   bool online=false;
   while(!mCancel && nowUs()<deadline) {
    SceNetCtlInfo info{}; int state=0;
    if(sceNetCtlInetGetState(&state)>=0 && state==SCE_NETCTL_STATE_CONNECTED && sceNetCtlInetGetInfo(SCE_NETCTL_INFO_GET_IP_ADDRESS,&info)>=0) { online=true; break; }
    sceKernelDelayThread(250000);
   }
   if(mCancel) return;
   if(!online) { fail("Wi-Fi did not return. Launch the game manually."); return; }
   LOG("Attempting one new session after transport loss");
  }
		setBusy("Preparing " + game.title);
		LaunchInfo info;
		std::string err;
		if (!mApi->resolveLaunch(game.id, info, err)) {
			fail(err);
			return;
		}

		setBusy("Setting up the connection");
		mStream = std::make_shared<Stream>(mCfg);
		std::string offer;
		WipeOnExit wipeOffer{offer};
		WipeOnExit wipePlayToken{info.playToken};
		if (!mStream->createOffer(offer, err)) {
			if (mStream) mStream->close();
			mStream.reset();
			fail(err);
			return;
		}

		mSession = GameSession{};
		setBusy("Finding the closest Luna server");
		mApi->measureRegions(&mCancel);
		if (mCancel) { stopStreaming("Launch cancelled"); return; }

		setBusy("Asking Luna for a server");
		mSession = GameSession{};
		if (!mApi->createSession(info, offer, mSession, err)) {
			stopStreaming(err);
			fail(err);
			return;
		}

		const uint64_t queuedAt = nowUs();
		bool ready=false;
		while (!mCancel && !queueExpired(queuedAt, nowUs())) {
			setBusy(queueMessage(mSession.positionInLine, queuedAt, nowUs()));
			JobState st = mApi->pollSession(mSession, err);
			if (mCancel) break;
			if (st == JobState::Ready) { ready=true; break; }
			if (st == JobState::Failed) {
				stopStreaming(err);
				fail(err);
				return;
			}
			const auto waitUntil = nowUs() + uint64_t(queueRetryMs(mSession.retryAfterMs))*1000;
			while (!mCancel && !queueExpired(queuedAt, nowUs()) && nowUs()<waitUntil) {
				setBusy(queueMessage(mSession.positionInLine, queuedAt, nowUs()));
				sceKernelDelayThread(100000);
			}
		}
		if (mCancel || queueExpired(queuedAt, nowUs()) || !ready) {
			LOG("Session wait ended: cancelled=%d elapsed-sec=%llu",int(mCancel.load()),(unsigned long long)((nowUs()-queuedAt)/1000000));
			stopStreaming("Launch cancelled or timed out");
			if (!mCancel) fail("Luna server queue timed out after 30 minutes. Try again later.");
			return;
		}
		LOG("Session allocated after %llu seconds",(unsigned long long)((nowUs()-queuedAt)/1000000));
		// No media workers are needed until we have an answer. Register callbacks before applying it.
		setBusy("Preparing local video and audio");
		if (!startStreaming()) {
			stopStreaming("Local media initialisation failed");
			if (!mCancel) fail("Local media initialisation failed (see log)");
			return;
		}
		if (mCancel) { stopStreaming("Launch cancelled"); return; }

		setBusy("Connecting to " + (mSession.region.empty() ? std::string("Luna") : mSession.region));
		if (!mStream->applyAnswer(mSession.sdpAnswer, err)) {
			stopStreaming(err);
			fail(err);
			return;
		}

		wipe(mSession.sdpAnswer);
		uint64_t connectDeadline = nowUs() + 30ULL * 1000000ULL;
		while (!mCancel && nowUs() < connectDeadline) {
			if (mStream->ended())
				break;
			if (mVideo->decodedFrames() > 0) {
				recordRecent(game.id);
                rebuildLibrary();
                mStreamReady = true;
				mScreen = Screen::Streaming;
				return;
			}
			if (mStream->connected())
				setBusy("Connected, waiting for video");
			sceKernelDelayThread(100000);
		}
		std::string reason = mStream->ended() ? mStream->endReason() : "No video arrived from Luna";
		LOG("Start failed: state %s, video frames %u, decoded %u", mStream->stateName(),
		    mStream->stats().videoFrames.load(), mVideo->decodedFrames());
		stopStreaming(reason);
		if (!mCancel) fail(reason);
	});
}


bool App::startStreaming() {
	if (mCfg.streamWidth <= 0 || mCfg.streamHeight <= 0 || mCfg.streamWidth > 1280 || mCfg.streamHeight > 720) {
		LOG("Unsupported stream dimensions: %dx%d (maximum 1280x720 in this build)", mCfg.streamWidth, mCfg.streamHeight);
		return false;
	}
	profiling::loadProfile((std::string(kDataDir)+"/affinity-profile.txt").c_str());
	mVideo = std::make_unique<VideoDecoder>();
	mAudio = std::make_unique<AudioPlayer>();
	std::weak_ptr<Stream> weak = mStream;
	mVideo->onNeedKeyframe([weak]() { if (auto s = weak.lock()) s->requestKeyframe(); });
	bool videoReady = mVideo->start(mCfg.streamFps,mCfg.presentationMode);
	bool audioReady = mAudio->start();
	LOG("Local media: video=%s audio=%s", videoReady ? "ready" : "failed", audioReady ? "ready" : "failed");
	if (!videoReady || !audioReady) return false;
	VideoDecoder *v = mVideo.get();
	AudioPlayer *a = mAudio.get();
	mStream->onVideoFrame([v](const uint8_t *d, size_t n) { v->push(d, n); });
	mStream->onAudioFrame([a](const uint8_t *d, size_t n, uint32_t ts) { a->pushOpus(d, n, ts, true); });
	mMenuOpen = false;
	mKeyboardFailed=false;
	mComboStart = 0; mMenuGestureLatched = false; mOverlayTouchDown = false;
	mInputSuppressed=true; mInputRaw=0; mInputPressed=0; mInputMenuTouch=false; mKeyboardTouchRequest=false;
	mKeyboardBubbleActiveUs=nowUs();
	mStreamStartUs = nowUs();
	mFpsStartUs = nowUs(); mLastPlaybackLogUs = mFpsStartUs;
	mFpsFrames = 0;
	mLastDecoded = 0; mLastPresented = 0; mPresentedFps=0; mFps=0;
	mSoak.reset();
	return true;
}


void App::stopStreaming(const std::string &reason, bool userExit) {
	(void)reason;
	LOG("Stopping stream");
	stopInputWorker();
	closeKeyboard();
	mStreamReady = false;
	if (mStream) {
		mStream->onVideoFrame(nullptr);
		mStream->onAudioFrame(nullptr);
		mStream->close();
	}
	if (mAudio)
		mAudio->stop();
	if (mVideo)
		mVideo->stop();
	if (mSoak.reports() > 0)
		LOG("%s", mSoak.summary().c_str());
	mSoak.reset();
	mApi->cancelSession(mSession, userExit);
	mStream.reset();
	mAudio.reset();
	retireVideo(std::move(mVideo));
	::vl::latency::report();
	wipe(mSession.sdpAnswer); wipe(mSession.sessionId); wipe(mSession.jobId);
	mSession = GameSession{};
}


// Render thread, every 5 minutes while streaming. See docs/SOAK-TEST.md.
void App::sampleSoak() {
	soak::Sample s;
	s.atUs = nowUs();
	struct mallinfo mi = mallinfo();
	s.heapUsed = uint64_t(mi.uordblks);
	SceKernelFreeMemorySizeInfo mem{};
	mem.size = sizeof(mem);
	if (sceKernelGetFreeMemorySize(&mem) >= 0) {
		s.freeUser = uint64_t(mem.size_user);
		s.freeCdram = uint64_t(mem.size_cdram);
		s.freePhycont = uint64_t(mem.size_phycont);
	}
	s.decoded = mVideo->decodedFrames();
	s.presented = mVideo->presentedFrames();
	s.dropped = mVideo->droppedFrames();
	s.underruns = mAudio->underruns();
	s.rttMs = mStream->stats().rttMs.load();
	LOG("%s", mSoak.add(s).c_str());
}

void App::retireVideo(std::unique_ptr<VideoDecoder> video) {
	if (!video)
		return;
	video->stop();
	if (VideoDecoder::onRenderThread()) {
		video->releaseTextures();
		return;
	}
	std::lock_guard<std::mutex> lock(mRetireMutex);
	mRetiredVideo.push_back(std::move(video));
}

// Render thread, between frames: the GXM context is idle here.

void App::drainRetiredVideo() {
	std::vector<std::unique_ptr<VideoDecoder>> retired;
	{
		std::lock_guard<std::mutex> lock(mRetireMutex);
		retired.swap(mRetiredVideo);
	}
	for (auto &v : retired)
		v->releaseTextures();
}


void App::endStreamingAsync(const std::string &reason, bool userExit, bool normal, bool relaunch) {
	// The IME dialog and input worker belong to the render thread; close them here first.
	closeKeyboard();
	stopInputWorker();
	mStreamReady = false;
	setBusy(userExit ? "Ending session" : "Closing the stream");
	startJob([this, reason, userExit, normal, relaunch]() {
		stopStreaming(reason, userExit);
		if (normal || userExit) {
			if (normal)
				LOG("Session ended normally; returning to library");
			mScreen = Screen::Library;
		} else if (relaunch) {
			// launch() starts a job of its own, so hand it back to the render thread.
			mPendingRelaunch = true;
		} else {
			fail(reason);
		}
	});
}


void App::startInputWorker() {
 if(mInputRunning||mInputWorker.joinable()||!mStream) return;
 mInputRunning=true;
 auto stream=mStream;
 try { mInputWorker=std::thread([this,stream]{
  try {
  PadState last; PadDelivery delivery; KeyboardBubbleGesture keyboardGesture; uint32_t previous=0; bool ready=false, heldAfterMenu=false, wasSuppressed=true;
  uint64_t lastStats=nowUs(),vlPreviousPoll=0;
  profiling::ThreadProbe probe(profiling::Role::Input,"input");
  while(mInputRunning){
   const auto vlPollStart=nowUs();probe.sample(vlPollStart);
   if(vlPreviousPoll)VL_LAT_RECORD(InputLoopInterval,VL_LAT_ELAPSED(vlPreviousPoll,vlPollStart));
   vlPreviousPoll=vlPollStart;
   uint32_t raw=0; PadState state=mPad->read(raw,mShooterMapping.load());
   mInputRaw=raw; mInputPressed.fetch_or(raw&~previous); previous=raw;
   SceTouchData touch{};const int touchRead=sceTouchPeek(SCE_TOUCH_PORT_FRONT,&touch,1);bool menuTouch=false;
   for(unsigned i=0;i<touch.reportNum;++i){int x=touch.report[i].x,y=touch.report[i].y;if(x>=800&&x<=1120&&y<100)menuTouch=true;}
   mInputMenuTouch=menuTouch;
   bool singleHit=touch.reportNum==1&&keyboardBubbleHit(mCfg.keyboardBubble,touch.report[0].x,touch.report[0].y);
   if(touchRead>0&&keyboardGesture.update(touch.reportNum>0,singleHit,!mInputSuppressed&&!menuTouch&&stream->connected()&&stream->inputReady()))mKeyboardTouchRequest=true;
   bool suppressed=mInputSuppressed||menuTouch||keyboardGesture.consumesTouch()||mKeyboardTouchRequest||((raw&SCE_CTRL_START)&&(raw&SCE_CTRL_SELECT));
   if(wasSuppressed&&!suppressed)heldAfterMenu=true;
   wasSuppressed=suppressed;
   if(heldAfterMenu && !state.buttons && !state.leftTrigger && !state.rightTrigger)heldAfterMenu=false;
   if(suppressed||heldAfterMenu)state=PadState{};
   uint64_t now=nowUs();
   if(stream->connected()&&stream->inputReady()) {
    if(!ready){delivery.reset();ready=true;}
    if(delivery.due(now,state!=last)) {
     bool digital=state.buttons!=last.buttons||state.leftTrigger!=last.leftTrigger||state.rightTrigger!=last.rightTrigger;
     if(stream->sendInput(mPad->encode(state,epochMs()))){VL_LAT_RECORD(InputToAccept,VL_LAT_ELAPSED(vlPollStart,nowUs()));last=state;delivery.accepted(now,digital);}
    }
   } else {ready=false;}
   if(now-lastStats>=10000000ULL){lastStats=now;LOG("Input packets accepted=%u congestion skips=%u",stream->stats().inputAccepted.load(),stream->stats().inputCongested.load());}
   const auto vlSleep=nowUs();const auto delay=inputPollSleepUs(vlPollStart,vlSleep);sceKernelDelayThread(delay);
   const auto vlSlept=VL_LAT_ELAPSED(vlSleep,nowUs());VL_LAT_RECORD(InputSleepOvershoot,vlSlept>delay?vlSlept-delay:0);
  }
  if(stream->connected()&&stream->inputReady())stream->sendInput(mPad->encode(PadState{},epochMs()));
  } catch(...) { LOG("Input worker failed"); mInputRunning=false; }
 }); } catch(...) {mInputRunning=false; LOG("Input worker start failed");}
}

void App::stopInputWorker() {
 mInputRunning=false;
 if(mInputWorker.joinable())mInputWorker.join();
}


void App::streamingInput() {
	startInputWorker();
 if(!mInputRunning){stopStreaming("Input worker failed");fail("Could not start controller polling.");return;}
 uint32_t raw = mInputRaw.load();
 uint32_t pressed = mInputPressed.exchange(0);
	mPrevButtons = raw;
	uint64_t now = nowUs();

	bool combo = (raw & SCE_CTRL_START) && (raw & SCE_CTRL_SELECT);
	bool menuTouch=mInputMenuTouch.load();
 // Suppress controller traffic before consuming a queued tap, even if the finger is already lifted.
 if(mKeyboardTouchRequest.load()){
  mInputSuppressed=true;
  mKeyboardTouchRequest=false;
  if(!mMenuOpen&&!mImeOpen&&mTypedKeys.empty()&&!combo&&mStream&&mStream->connected()&&mStream->inputReady()){
   openKeyboard();
   if(mKeyboardFailed){mMenuOpen=true;mMenuIndex=1;}
   pressed=0;
  }
 }
	if(!mImeOpen && mTypedKeys.empty()) {
	 if(menuTouch&&!mOverlayTouchDown&&!mMenuOpen){mMenuOpen=true;mMenuIndex=0;}
	 if(combo){if(!mComboStart)mComboStart=now;if(!mMenuGestureLatched&&now-mComboStart>=350000){mMenuOpen=!mMenuOpen;mMenuIndex=0;mMenuGestureLatched=true;}}
	 else {mComboStart=0;mMenuGestureLatched=false;}
	}
	mOverlayTouchDown=menuTouch;
	pollKeyboard();
	

	if (mMenuOpen) {
		uint32_t confirm = mCfg.swapConfirm ? SCE_CTRL_CIRCLE : SCE_CTRL_CROSS;
		uint32_t back = mCfg.swapConfirm ? SCE_CTRL_CROSS : SCE_CTRL_CIRCLE;
		if (pressed & SCE_CTRL_UP)
			mMenuIndex = std::max(0,mMenuIndex-1);
		if (pressed & SCE_CTRL_DOWN)
			mMenuIndex = std::min(3,mMenuIndex+1);
		if (pressed & back)
			mMenuOpen = false;
		if (pressed & confirm) {
			if (mMenuIndex == 0) {
				mMenuOpen = false;
			} else if(mMenuIndex==1){
				openKeyboard();
			} else if(mMenuIndex==2){
                mInputSuppressed=true;
                mShooterMapping=!mShooterMapping.load();
                LOG("Controller mapping: %s (session override)",mShooterMapping.load()?"Shooter":"Standard");
			} else {
				mMenuOpen = false;
				endStreamingAsync("Quit from menu", true, false, false);
				return;
			}
		}
	}

	mInputSuppressed=mMenuOpen||mImeOpen||!mTypedKeys.empty()||combo||menuTouch;
	if (mStream) {
		mStream->tick();
		if (mVideo) mStream->updateBitrate(mVideo->droppedFrames(), mVideo->decodeErrors(),mVideo->decodedFrames(),mVideo->recovering(),mVideo->recoveryEpoch());
	}

	if (mStream && mVideo && mAudio && mSoak.due(nowUs()))
		sampleSoak();

	if (mStream && mStream->ended()) {
		std::string reason = mStream->endReason();
		bool normal=mStream->endedNormally();
  bool retry=canRelaunch(mCfg.autoRelaunch,mRelaunchTried,mStream->endKind());
  endStreamingAsync(reason,false,normal,retry&&!mPlayingGame.id.empty());
	}
}


void App::drawStreaming() {
	int w = 0, h = 0;
	vita2d_texture *tex = mVideo ? mVideo->frame(w, h) : nullptr;
	if (tex && w > 0 && h > 0) {
		float scale = std::min(960.0f / w, 544.0f / h);
		float dw = w * scale, dh = h * scale;
		vita2d_draw_texture_part_scale(tex, (960 - dw) / 2, (544 - dh) / 2, 0, 0, w, h, scale, scale);
	}

	mFpsFrames++;
	uint64_t now = nowUs();
	if (now - mFpsStartUs >= 1000000) {
		uint32_t decoded = mVideo ? mVideo->decodedFrames() : 0;
		mFps = (decoded - mLastDecoded) * 1000000.0f / float(now - mFpsStartUs);
		const uint32_t presented = mVideo ? mVideo->presentedFrames() : 0;
		mPresentedFps = (presented-mLastPresented)*1000000.0f/float(now-mFpsStartUs);
		mLastPresented = presented;
		mLastDecoded = decoded;
		mFpsStartUs = now;
	}

	if (mVideo && mAudio && now-mLastPlaybackLogUs >= 5000000) {
		mLastPlaybackLogUs=now;
		logClocks();
		LOG("Playback decoded=%.1f shown=%.1f queue-us=%u decode-us=%u stale=%u audio-buffer=%u audio-target=%u audio-trim=%u audio-underruns=%u", mFps,mPresentedFps,mVideo->queueDelayUs(),mVideo->decodeTimeUs(),mVideo->staleFrames(),mAudio->bufferedFrames(),mAudio->targetFrames(),mAudio->trimmedFrames(),mAudio->underruns());
	}
	if (mStream && mVideo && mAudio && (mCfg.showStats || mMenuOpen)) {
		auto &st = mStream->stats();
		vita2d_draw_rectangle(0, 0, 960, 48, RGBA8(0, 0, 0, 150));
		mUi.text(10, 21, kText, 0.8f, "%dx%d | %.0f decode / %.0f display FPS | RTT %lld ms | Drop %u | Err %u | Audio %u | %d kbps", w, h, mFps, mPresentedFps,
		         (long long)st.rttMs.load(), mVideo->droppedFrames(), mVideo->decodeErrors(), mAudio->underruns(), st.requestedBitrate.load()/1000);
		mUi.text(10, 42, kText, 0.8f, "Video queue %.1f ms  decode %.1f ms  stale %u  Audio buffer %.0f/%.0f ms  trim %u", mVideo->queueDelayUs()/1000.0f,mVideo->decodeTimeUs()/1000.0f,mVideo->staleFrames(),mAudio->bufferedFrames()/48.0f,mAudio->targetFrames()/48.0f,mAudio->trimmedFrames());
	}

	if(mVideo && mVideo->recovering() && mVideo->decodedFrames()>0 && !mMenuOpen){vita2d_draw_rectangle(300,50,360,38,RGBA8(0,0,0,190));mUi.centered(76,kText,1.0f,"Recovering video...");}
	if(mStream && mStream->recovering()){vita2d_draw_rectangle(200,50,560,38,RGBA8(0,0,0,190));mUi.centered(76,kText,1.0f,"Connection interrupted - attempting recovery");}
	drawKeyboardBubble(now);
	if (mMenuOpen) {
		vita2d_draw_rectangle(220, 125, 520, 302, RGBA8(20, 16, 40, 235));
		vita2d_draw_rectangle(220, 125, 520, 4, kAccent);
		mUi.centered(167, kText, 1.1f, mKeyboardFailed ? "Keyboard unavailable - try again" : "VitaLuna menu");
		const char *items[] = {"Resume", "Keyboard", mShooterMapping.load()?"Mapping: Shooter":"Mapping: Standard", "Quit game"};
		for (int i = 0; i < 4; i++) {
			int y = 185 + i * 48;
			if (i == mMenuIndex)
				vita2d_draw_rectangle(240, y, 480, 42, kPanel);
			mUi.text(260, y + 28, i == mMenuIndex ? kAccent : kDim, 1.0f, "%s", items[i]);
		}
		mUi.centered(409,kDim,0.8f,mShooterMapping.load()?"L/R: triggers | Rear upper: bumpers | This session":"L/R: bumpers | Rear upper: triggers | This session");
	} else if (now - mStreamStartUs < 6000000) {
		vita2d_draw_rectangle(240, 500, 480, 34, RGBA8(0, 0, 0, 150));
		mUi.centered(523, kDim, 0.85f, "Tap top centre or hold Start + Select for menu");
	}
}


void App::drawKeyboardBubble(uint64_t now) {
 if(!mCfg.keyboardBubble||mMenuOpen||mImeOpen||!mTypedKeys.empty()||!mStream||!mStream->connected()||!mStream->inputReady())return;
 const int x=keyboardBubbleX(mCfg.keyboardBubble), y=kKeyboardBubbleY;
 const uint64_t age=now-mKeyboardBubbleActiveUs;
 const unsigned fade=static_cast<unsigned>(std::min<uint64_t>(1000000,age>5000000?age-5000000:0));
 const unsigned ink=RGBA8(255,255,255,240u-85u*fade/1000000u);
 vita2d_draw_fill_circle(x,y,23,RGBA8(0,0,0,175u-80u*fade/1000000u));
 // Keyboard outline and keys, at native resolution.
 vita2d_draw_rectangle(x-15,y-9,30,2,ink);vita2d_draw_rectangle(x-15,y+8,30,2,ink);
 vita2d_draw_rectangle(x-15,y-7,2,15,ink);vita2d_draw_rectangle(x+13,y-7,2,15,ink);
 for(int row=0;row<2;++row)for(int col=0;col<5;++col)vita2d_draw_rectangle(x-10+col*4,y-5+row*4,2,2,ink);
 vita2d_draw_rectangle(x-7,y+4,14,2,ink);
}

void App::openKeyboard() {
 if(mImeOpen||!mTypedKeys.empty())return;
 mKeyboardFailed=false;
 mKeyboardBubbleActiveUs=nowUs();
 memset(mImeText,0,sizeof(mImeText)); memset(mImeInitial,0,sizeof(mImeInitial));
 static SceWChar16 title[] = {'G','a','m','e',' ','k','e','y','b','o','a','r','d',0};
 SceImeDialogParam p; sceImeDialogParamInit(&p);p.title=title;p.maxTextLength=128;p.initialText=mImeInitial;p.inputTextBuffer=mImeText;p.dialogMode=SCE_IME_DIALOG_DIALOG_MODE_WITH_CANCEL;
 if(sceImeDialogInit(&p)>=0){mImeOpen=true;mMenuOpen=false;LOG("Local game keyboard opened");}
 else {mKeyboardFailed=true;LOG("Native game keyboard could not initialise");}
}

void App::closeKeyboard() {
 if(mImeOpen){sceImeDialogAbort();sceImeDialogTerm();mImeOpen=false;}
 for(auto &key:mTypedKeys)wipe(key);
 mTypedKeys.clear();mTypedIndex=0;mKeyPhase=0;mNextKeyUs=0;
 mbedtls_platform_zeroize(mImeText,sizeof(mImeText));mbedtls_platform_zeroize(mImeInitial,sizeof(mImeInitial));
}

void App::pollKeyboard() {
 if(mImeOpen && sceImeDialogGetStatus()==SCE_COMMON_DIALOG_STATUS_FINISHED){
  SceImeDialogResult result{};bool accepted=sceImeDialogGetResult(&result)>=0&&result.button==SCE_IME_DIALOG_BUTTON_ENTER;
  if(accepted)mTypedKeys=keyboardKeys(reinterpret_cast<const uint16_t*>(mImeText),128);
  sceImeDialogTerm();mImeOpen=false;mKeyboardBubbleActiveUs=nowUs();mbedtls_platform_zeroize(mImeText,sizeof(mImeText));mbedtls_platform_zeroize(mImeInitial,sizeof(mImeInitial));
  mTypedIndex=0;mKeyPhase=0;mNextKeyUs=nowUs()+150000;mPrevButtons=0;
 }
 if(mTypedKeys.empty()||!mStream||!mStream->inputReady()||!mStream->connected()||nowUs()<mNextKeyUs)return;
 auto &key=mTypedKeys[mTypedIndex];
 auto packet=encodeKeyEvent(key,mKeyPhase==0,epochMs());const bool accepted=mStream->sendInput(packet);
 mbedtls_platform_zeroize(packet.data(),packet.size());
 if(!accepted){mNextKeyUs=nowUs()+16000;return;}
 if(++mKeyPhase==3){mKeyPhase=0;wipe(key);if(++mTypedIndex==mTypedKeys.size()){mTypedKeys.clear();mTypedIndex=0;}}
 mNextKeyUs=nowUs()+45000;
}

}
}
