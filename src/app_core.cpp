// Startup, worker jobs, error routing and the render loop.
#include "app.h"

namespace vl {
namespace app {

void App::initSystem() {
	sceIoMkdir(kDataDir, 0777);
	logInit(std::string(kDataDir) + "/log.txt");
	LOG("VitaLuna v0.63 starting (render-thread teardown, soak logging)");
	LOG("Image libraries: %s", vl_image_library_versions());

	scePowerSetArmClockFrequency(444);
	scePowerSetBusClockFrequency(222);
	scePowerSetGpuClockFrequency(222);
	scePowerSetGpuXbarClockFrequency(166);
	logClocks();

	sceSysmoduleLoadModule(SCE_SYSMODULE_NET);
	static char netMem[2 * 1024 * 1024];
	SceNetInitParam param;
	param.memory = netMem;
	param.size = sizeof(netMem);
	param.flags = 0;
	int ret = sceNetInit(&param);
	LOG("sceNetInit: 0x%08X", ret);
	ret = sceNetCtlInit();
	LOG("sceNetCtlInit: 0x%08X", ret);

	mCfg = loadConfig(std::string(kDataDir) + "/config.ini");
	LOG("%s", client::configureIdentity(mCfg.clientBrowserVersion, mCfg.clientReactVersion).c_str());
	logSetVerbose(mCfg.debugLog);
 if(mCfg.rememberLogin){mRecent=readRecent(recentPath());mFavourites=readRecent(favouritesPath(),96);}else{clearRecent();clearFavourites();}
	LOG("Region %s, stream %dx%d@%d", mCfg.region.c_str(), mCfg.streamWidth, mCfg.streamHeight, mCfg.streamFps);
	httpGlobalInit("app0:data/cacert.pem");

	vita2d_init_advanced(8 * 1024 * 1024);
	vita2d_set_clear_color(kBg);
	vita2d_set_vblank_wait(1);
	beginSplash();
	mUi.initFont();

	mPad = std::make_unique<GamepadInput>(mCfg);
	mPad->init();
	sceSysmoduleLoadModule(SCE_SYSMODULE_IME);
	mAuth = std::make_unique<Auth>(mCfg);
	(void)mAuth->prepareStorage(); // local cleanup before any network authentication
	mApi = std::make_unique<LunaApi>(mCfg, *mAuth);
}


// Shows the banner as soon as the GPU is up, before the slower start-up work.
void App::beginSplash() {
	mSplash = vita2d_load_PNG_file("app0:data/splash.png");
	if (!mSplash) {
		LOG("Splash image unavailable");
		return;
	}
	mSplashActive = true;
	mSplashStartUs = nowUs();
	vita2d_start_drawing();
	vita2d_clear_screen();
	drawSplash(Screen::Busy);
	vita2d_end_drawing();
	vita2d_swap_buffers();
}

// Render thread, before drawing. Ends the splash once the minimum time has
// passed and start-up is no longer busy, then frees the texture.
void App::updateSplash() {
	if (!mSplashActive)
		return;
	if (nowUs() - mSplashStartUs < kSplashMinUs || mScreen == Screen::Busy)
		return;
	mSplashActive = false;
	if (mScreen == Screen::Consent)
		mConsentShownUs = nowUs(); // the reading delay starts when the notice is visible
	vita2d_wait_rendering_done();
	vita2d_free_texture(mSplash);
	mSplash = nullptr;
	LOG("Splash shown for %llu ms", (unsigned long long)((nowUs() - mSplashStartUs) / 1000));
}

void App::drawSplash(Screen underneath) {
	if (!mSplash)
		return;
	const float sx = 960.0f / vita2d_texture_get_width(mSplash);
	const float sy = 544.0f / vita2d_texture_get_height(mSplash);
	vita2d_draw_texture_scale(mSplash, 0, 0, sx, sy);
	// Past the minimum time, start-up is still working: say what it is doing.
	if (underneath == Screen::Busy && nowUs() - mSplashStartUs >= kSplashMinUs) {
		std::string text;
		{
			std::lock_guard<std::mutex> lock(mMsgMutex);
			text = mBusyText;
		}
		mUi.centered(512, RGBA8(255, 255, 255, 230), 0.89f, text);
	}
}

void App::startJob(std::function<void()> fn) {
	if (mJob.joinable())
		mJob.join();
	mCancel = false;
	mJobRunning = true;
	try {
	mJob = std::thread([this, fn]() {
		try {
			fn();
		} catch (const std::exception &e) {
			LOG("Unhandled worker exception");
			if (mStream || mVideo || mAudio) { try { stopStreaming("Worker exception"); } catch (...) {} }
			fail("Unexpected worker error");
		} catch (...) {
			if (mStream || mVideo || mAudio) { try { stopStreaming("Worker exception"); } catch (...) {} }
			fail("Unexpected error");
		}
		mJobRunning = false;
	});
	} catch (const std::exception &e) {
		mJobRunning = false;
		fail(std::string("Could not start worker: ") + e.what());
	}
}


void App::setBusy(const std::string &msg) {
	std::lock_guard<std::mutex> lock(mMsgMutex);
	mBusyText = msg;
	mScreen = Screen::Busy;
}


void App::fail(const std::string &msg) {
	LOG("Application error displayed (details omitted)");
	// A version rejection explains most other failures that follow it, so say so plainly.
	const bool versionRejected = mApi && mApi->clientRejected();
	std::lock_guard<std::mutex> lock(mMsgMutex);
	mErrorText = versionRejected ? std::string(client::kLunaRejectedMessage) : msg;
	mScreen = Screen::Error;
}


void App::run() {
	VideoDecoder::setRenderThread();
	initSystem();
	mConsent = hasConsent();
	if (mConsent) {
		beginAuth();
	} else {
		mConsent = false;
		mConsentShownUs = nowUs();
		mScreen = Screen::Consent;
	}
	profiling::ThreadProbe renderProbe(profiling::Role::Render,"render");
 DisplayPhase phase;
	while (true) {
		sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DISABLE_AUTO_SUSPEND);
		drainRetiredVideo();
		if (mPendingRelaunch && !mJobRunning) {
			mPendingRelaunch = false;
			launch(mPlayingGame, true);
		}
		updateSplash();
		// Input waits for the minimum splash time so nothing is confirmed behind it.
		if (!mSplashActive || nowUs() - mSplashStartUs >= kSplashMinUs)
			handleInput();
        tickArtwork();

  // Delay acquisition only when the previous refresh cadence is stable.
  // No wait in menus/dialogs, 30 FPS or decoder recovery.
  const bool paced=pacedMode(mCfg.presentationMode)&&mScreen==Screen::Streaming&&mCfg.streamFps>=60&&mVideo&&!mVideo->recovering()&&!mMenuOpen&&!mImeOpen&&!mSearchOpen;
  if(paced){const auto t=nowUs();const unsigned delay=phase.delay(sceDisplayGetVcount(),t,true);if(delay){sceKernelDelayThread(delay);VL_LAT_RECORD(PhaseDelay,VL_LAT_ELAPSED(t,nowUs()));}}
		const auto vlRenderStart=nowUs();
		vita2d_start_drawing();
  const auto vlSceneReady=nowUs();
		vita2d_clear_screen();
		const Screen drawn = mScreen.load();
		if (mSplashActive) drawSplash(drawn);
		else switch (drawn) {
		case Screen::Consent: drawConsent(); break;
		case Screen::Busy: drawBusy(); break;
		case Screen::Login: drawLogin(); break;
		case Screen::Library: drawLibrary(); break;
		case Screen::Settings: drawSettings(); break;
		case Screen::Streaming: drawStreaming(); break;
		case Screen::Error: drawError(); break;
		}
		vita2d_end_drawing();
		if(mImeOpen||mSearchOpen) vita2d_common_dialog_update();
  const auto submitDone=nowUs();
  const bool early=earlySubmit(mCfg.presentationMode,drawn==Screen::Streaming&&bool(mVideo),mImeOpen||mSearchOpen);
  uint64_t swapUs=0,gpuUs=0;
  // The source texture remains pinned until GPU completion, even with early display submission.
  if(early){const auto t=nowUs();vita2d_swap_buffers();swapUs=nowUs()-t;}
  const auto gpuStart=nowUs();
  if(drawn==Screen::Streaming && mVideo){
   // Finish sampling the video texture before releasing it, then queue the
   // independent display framebuffer. The decoder can reuse the texture
   // while the display queue waits for vblank.
   VL_LAT_RECORD(BeginScene,VL_LAT_ELAPSED(vlRenderStart,vlSceneReady));
   VL_LAT_RECORD(RenderSubmit,VL_LAT_ELAPSED(vlRenderStart,submitDone));
   vita2d_wait_rendering_done();
   const auto vlGpuDone=nowUs();gpuUs=VL_LAT_ELAPSED(gpuStart,vlGpuDone);VL_LAT_RECORD(GpuWait,gpuUs);
   mVideo->releaseFrame();VL_LAT_RECORD(SurfaceRelease,VL_LAT_ELAPSED(vlGpuDone,nowUs()));
  }
  if(!early){const auto t=nowUs();vita2d_swap_buffers();swapUs=nowUs()-t;}
  static uint64_t vlLastStreamFrame=0;
  if(drawn!=Screen::Streaming){vlLastStreamFrame=0;renderProbe.reset();phase.reset();}
  if(drawn==Screen::Streaming){
   static uint64_t last=0,sumGpu=0,sumSwap=0,peakSwap=0;static unsigned count=0;
   const auto end=nowUs();
   phase.observe(sceDisplayGetVcount(),end);
   renderProbe.sample(end);
   VL_LAT_RECORD(Swap,swapUs);
   if(vlLastStreamFrame)VL_LAT_RECORD(FrameInterval,VL_LAT_ELAPSED(vlLastStreamFrame,end));
   vlLastStreamFrame=end;
   sumGpu+=gpuUs;sumSwap+=swapUs;peakSwap=std::max(peakSwap,swapUs);++count;
   if(!last)last=end;
   if(end-last>=5000000 && count){LOG("Presentation: samples=%u GPU-wait-avg-us=%llu swap-avg-us=%llu swap-max-us=%llu",count,(unsigned long long)(sumGpu/count),(unsigned long long)(sumSwap/count),(unsigned long long)peakSwap);LOG("Display cadence: observations=%u missed=%u repeated=%u stable=%u cooldown=%u",phase.observations,phase.missed,phase.repeated,phase.stable,phase.cooldown);last=end;sumGpu=sumSwap=peakSwap=0;count=0;::vl::latency::report();}
  }
	}
}

}
}
