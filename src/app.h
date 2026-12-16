#pragma once
// Application shell shared by the app_*.cpp files: UI helpers, screen state and the App class.
#include "client_identity.h"
#include "soak_monitor.h"
#include <malloc.h>
#include <psp2/kernel/sysmem.h>
#include "latency_vita.h"
#include "thread_profile.h"
#include "queue_policy.h"
#include "presentation_policy.h"
#include <algorithm>
#include <atomic>
#include <cstdarg>
#include <cstring>
#include <cstdlib>
#include "artwork_decode.h"
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include <psp2/ime_dialog.h>
#include <psp2/touch.h>
#include "interaction.h"
#include "keyboard_bubble.h"
#include "library_grid.h"
#include "adventor_text.h"
#include "sharp_text.h"
#include "image_quality.h"

#include <psp2/ctrl.h>
#include <psp2/display.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/net/net.h>
#include <psp2/net/netctl.h>
#include <psp2/power.h>
#include <psp2/rtc.h>
#include <psp2/sysmodule.h>
#include <vita2d.h>

#include "audio.h"
#include "account_security.h"
#include "auth.h"
#include "config.h"
#include "http.h"
#include "input.h"
#include "log.h"
#include "luna_api.h"
#include "qrcodegen.h"
#include "stream.h"
#include "video.h"

namespace vl {
namespace app {


const unsigned kBg = RGBA8(14, 12, 28, 255);
const unsigned kPanel = RGBA8(32, 26, 58, 255);
const unsigned kAccent = RGBA8(148, 92, 255, 255);
const unsigned kText = RGBA8(240, 240, 248, 255);
const unsigned kDim = RGBA8(181, 179, 203, 255);
const unsigned kError = RGBA8(255, 120, 120, 255);

enum class Screen { Consent, Busy, Login, Library, Settings, Streaming, Error };

const char *const kConsentVersion = "VitaLuna account risk acknowledged v5";

struct Ui {
	vita2d_pgf *font = nullptr;
	AdventorText adventor;
	bool atlasReady=false;
	SharpText sharp;
	bool sharpReady=false;
	void initFont(){atlasReady=adventor.init();if(!atlasReady){sharpReady=sharp.init();if(!sharpReady){sharp.close();font=vita2d_load_default_pgf();}}LOG("UI font: %s",atlasReady?"Adventor offline RGBA atlas":sharpReady?"PVF fallback":"PGF fallback");}
 static bool bold(float scale){return scale>=1.1f;}
 static int pixels(float scale){return textPixels(scale);}
 void draw(int x,int y,unsigned color,float scale,const char *s){if(atlasReady)adventor.draw(true,x,y,color,pixels(scale),bold(scale),s);else if(sharpReady)sharp.draw(true,x,y,color,scale,s);else if(font)vita2d_pgf_draw_text(font,x,y,color,scale,s);}
 std::string fitted(float scale,const std::string &s,int maxW){return atlasReady?atlasFit(atlasFace(pixels(scale),bold(scale)),s,maxW):fitUiText(s,maxW,[&](const std::string &v){return width(scale,v);},"...");}
 void line(int x,int y,unsigned color,float scale,const std::string &s,int maxW){auto v=fitted(scale,s,maxW);draw(x,y,color,scale,v.c_str());}
 void right(int x,int y,unsigned color,float scale,const std::string &s,int maxW){auto v=fitted(scale,s,maxW);draw(x-width(scale,v),y,color,scale,v.c_str());}
 void hint(int x,int y,const char *icon,const char *label){const std::string sym=atlasReady?icon:(strcmp(icon,"\xee\x80\x80")==0?"Cross":strcmp(icon,"\xee\x80\x81")==0?"Circle":strcmp(icon,"\xee\x80\x82")==0?"Triangle":"Square");draw(x,y,kAccent,.89f,sym.c_str());draw(x+width(.89f,sym)+7,y,kText,.89f,label);}

	void text(int x, int y, unsigned color, float scale, const char *fmt, ...) {
		char buf[512];
		va_list ap;
		va_start(ap, fmt);
		vsnprintf(buf, sizeof(buf), fmt, ap);
		va_end(ap);
		draw(x,y,color,scale,buf);
	}
	int width(float scale, const std::string &s) { return atlasReady?adventor.draw(false,0,0,0,pixels(scale),bold(scale),s.c_str()):sharpReady?sharp.draw(false,0,0,0,scale,s.c_str()):font?vita2d_pgf_text_width(font,scale,s.c_str()):0; }
	void centered(int y, unsigned color, float scale, const std::string &s) {
		auto v=fitted(scale,s,904);draw((960-width(scale,v))/2,y,color,scale,v.c_str());
	}
	int wrapped(int x, int y, int maxW, unsigned color, float scale, const std::string &s, int lastBaseline=500) {
		std::string line, word;
		int lineH = atlasReady?atlasFace(pixels(scale),bold(scale)).px+6:int(26 * scale);
		auto flush = [&]() {
			if(y<=lastBaseline)this->line(x,y,color,scale,line,maxW);
			y += lineH;
			line.clear();
		};
		for (size_t i = 0; i <= s.size(); i++) {
			char c = i < s.size() ? s[i] : ' ';
			if (c == ' ' || c == '\n') {
				std::string candidate = line.empty() ? word : line + " " + word;
				if (width(scale, candidate) > maxW && !line.empty()) {
					flush();
					line = word;
				} else {
					line = candidate;
				}
				word.clear();
				if (c == '\n')
					flush();
			} else {
				word += c;
			}
		}
		if (!line.empty())
			flush();
		return y;
	}
	void header(const char *subtitle) {
		vita2d_draw_rectangle(0, 0, 960, 64, kPanel);
		text(28, 42, kAccent, 1.45f, "VitaLuna");
		if (subtitle)
			line(190, 42, kDim, 1.0f, subtitle, 730);
	}
	void footer(const char *hint) {
		vita2d_draw_rectangle(0, 504, 960, 40, kPanel);
		line(28, 530, kText, 0.89f, hint, 904);
	}
};

class App {
public:
	void run();

private:
	void initSystem();
	void startJob(std::function<void()> fn);
	bool jobRunning() const { return mJobRunning; }
	void setBusy(const std::string &msg);
	void fail(const std::string &msg);

	void beginAuth();
	void authFlow();
	void loginLoop();
	void loadGames();
	void launch(const Game &game, bool relaunch = false);
	void startInputWorker();
	void stopInputWorker();
	bool startStreaming();
	void stopStreaming(const std::string &reason, bool userExit = false);
	// Ends a session on a worker so the render thread never blocks on the network.
	void endStreamingAsync(const std::string &reason, bool userExit, bool normal, bool relaunch);
	void retireVideo(std::unique_ptr<VideoDecoder> video);
	void drainRetiredVideo();

	bool hasConsent();
	void saveConsent();
	void drawConsent();
	void consentInput(uint32_t buttons, uint32_t pressed);
	void drawBusy();
	void drawLogin();
	void drawLibrary();
 void rebuildLibrary();
 void openSearch();
 void pollSearch();
 void tickArtwork();
 void stopArtwork();
 void clearRecent();
 void recordRecent(const std::string &id);
 std::string favouritesPath() const {return std::string(kDataDir)+"/favourites-"+mCfg.region+".txt";}
 void clearFavourites(){std::remove(favouritesPath().c_str());std::remove((favouritesPath()+".tmp").c_str());}
 std::string recentPath() const { return std::string(kDataDir)+"/recent-"+mCfg.region+".txt"; }
	void drawSettings();
	void settingsInput(uint32_t pressed, uint32_t buttons);
	void openKeyboard();
	void closeKeyboard();
	void pollKeyboard();
	void drawStreaming();
	void drawKeyboardBubble(uint64_t now);
	void drawError();
	void handleInput();
	void streamingInput();

	Config mCfg;
	Ui mUi;
	std::unique_ptr<Auth> mAuth;
	std::unique_ptr<LunaApi> mApi;

	std::atomic<Screen> mScreen{Screen::Busy};
	bool mConsent = false;
	uint64_t mConsentShownUs = 0;
	uint64_t mConsentHoldUs = 0;
	std::mutex mMsgMutex;
	std::string mBusyText = "Starting";
	std::string mErrorText;

	std::thread mJob;
	std::atomic<bool> mJobRunning{false};
	std::atomic<bool> mCancel{false};

	CodePair mCode;
	uint8_t mQr[qrcodegen_BUFFER_LEN_MAX];
	int mQrSize = 0;

	std::vector<Game> mGames;
 std::vector<size_t> mView;
 std::vector<std::string> mRecent,mFavourites;
 CatalogueFilter mFilter=CatalogueFilter::All;
 std::string mSearch;
 bool mSearchOpen=false;
 std::thread mArtJob;
 std::atomic<bool> mArtCancel{false},mArtDone{false};
 std::string mArtUrl;
 struct Cover {std::string url;vita2d_texture *texture=nullptr;uint64_t used=0;};
 std::vector<Cover> mCovers;
 uint64_t mCoverClock=0,mStatusAt=0;
 std::string mDeviceStatus,mLibraryNotice;
 uint64_t mNoticeUntil=0;
 bool mLibraryTouchDown=true,mSelectLong=false;
 unsigned char *mArtPixels=nullptr;
 unsigned mArtW=0,mArtH=0;

	int mSelected = 0;


	std::shared_ptr<Stream> mStream;
	std::unique_ptr<VideoDecoder> mVideo;
	// Decoders stopped on a worker; the render thread frees their textures.
	std::mutex mRetireMutex;
	std::vector<std::unique_ptr<VideoDecoder>> mRetiredVideo;
	std::atomic<bool> mPendingRelaunch{false};
	soak::Monitor mSoak;
	// Launch splash: shown for at least kSplashMinUs, and longer while start-up is still busy.
	static constexpr uint64_t kSplashMinUs = 5000000;
	vita2d_texture *mSplash = nullptr;
	uint64_t mSplashStartUs = 0;
	bool mSplashActive = false;
	void beginSplash();
	void updateSplash();
	void drawSplash(Screen underneath);
	void sampleSoak();
	std::unique_ptr<AudioPlayer> mAudio;
	std::unique_ptr<GamepadInput> mPad;
	GameSession mSession;
	std::string mPlayingTitle;
	Game mPlayingGame;
	bool mRelaunchTried = false;
	std::thread mInputWorker;
	std::atomic<bool> mInputRunning{false}, mInputSuppressed{true}, mInputMenuTouch{false}, mKeyboardTouchRequest{false};
	std::atomic<uint32_t> mInputRaw{0}, mInputPressed{0};
	std::atomic<bool> mStreamReady{false};
	std::atomic<bool> mShooterMapping{false}; // Session override; mCfg stays immutable during streaming.
	bool mMenuOpen = false;
	int mMenuIndex = 0;
	bool mMenuGestureLatched = false, mOverlayTouchDown = false;
	int mSettingsIndex = 0;
 unsigned mSettingsAffinity = 0;
	uint64_t mRememberHold = 0;
	std::string mSettingsStatus;
	bool mImeOpen = false;
	bool mKeyboardFailed = false;
	uint64_t mKeyboardBubbleActiveUs = 0;
	SceWChar16 mImeText[129]{}, mImeInitial[129]{};
	std::vector<std::string> mTypedKeys;
	size_t mTypedIndex = 0;
	int mKeyPhase = 0;
	uint64_t mNextKeyUs = 0;
	uint64_t mComboStart = 0;
	
	uint32_t mPrevButtons = 0;
	uint64_t mStreamStartUs = 0;
	uint64_t mSelectHeldUs = 0;
	uint32_t mFpsFrames = 0;
	uint64_t mFpsStartUs = 0, mLastPlaybackLogUs = 0;
	float mFps = 0;
	uint32_t mLastDecoded = 0, mLastPresented = 0;
	float mPresentedFps = 0;
};

inline uint64_t nowUs() { return sceKernelGetProcessTimeWide(); }
inline void logClocks() {
 LOG("Clocks MHz arm=%d bus=%d gpu=%d xbar=%d",scePowerGetArmClockFrequency(),scePowerGetBusClockFrequency(),scePowerGetGpuClockFrequency(),scePowerGetGpuXbarClockFrequency());
}

inline uint64_t epochMs() {
	SceRtcTick tick;
	sceRtcGetCurrentTickUtc(&tick);
	return (tick.tick - 62135596800000000ULL) / 1000ULL;
}

}
}
