// Busy, settings and error screens, and top-level input dispatch.
#include "app.h"

namespace vl {
namespace app {

void App::drawBusy() {
	mUi.header(nullptr);
	std::string msg;
	{
		std::lock_guard<std::mutex> lock(mMsgMutex);
		msg = mBusyText;
	}
	int dots = int(nowUs() / 400000) % 4;
	mUi.centered(260, kText, 1.2f, msg + std::string(dots, '.'));
	if (mJobRunning)
		mUi.footer("Circle: cancel");
}


void App::drawSettings() {
 mUi.header("Settings");
 const std::string rows[] = {std::string("Frame rate: ") + std::to_string(mCfg.streamFps) + " FPS", std::string("Remember Amazon login: ") + (mCfg.rememberLogin ? "ON" : "OFF"), std::string("Controller: ") + (mCfg.advertiseDualShock ? "DualShock 4 (experimental)" : "Standard"), std::string("Adaptive bitrate: ") + (mCfg.adaptiveBitrate ? "ON (experimental)" : "OFF"), std::string("Auto-relaunch: ") + (mCfg.autoRelaunch ? "ON (new session)" : "OFF"), std::string("Keyboard bubble: ") + (mCfg.keyboardBubble==1?"Right edge":mCfg.keyboardBubble==2?"Left edge":"OFF"), std::string("Library theme: ")+(mCfg.oledTheme?"OLED black":"Dark"), std::string("Bitrate request: ")+std::to_string(mCfg.startBitrate/1000)+" / "+std::to_string(mCfg.maxBitrate/1000)+" kbps", std::string("Button mapping: ")+(mCfg.shooterMapping?"Shooter (L/R = LT/RT)":"Standard (L/R = LB/RB)"), std::string("CPU affinity: ")+profiling::profileName(mSettingsAffinity), std::string("Presentation: ")+presentationName(mCfg.presentationMode), "Back to games"};
 for(int i=0;i<12;++i){int y=64+i*26; if(i==mSettingsIndex) vita2d_draw_rectangle(32,y,896,26,kPanel); mUi.line(48,y+21,i==mSettingsIndex?kAccent:kText,1.0f,rows[i],864);}
 mUi.wrapped(48,386,864,kDim,0.85f,"60 FPS, DualShock and adaptive bitrate are experimental. Auto-relaunch starts a new session: unsaved progress may be lost. Saved login is encrypted; privileged homebrew can read live credentials. Use a separate Amazon account.");
 mUi.wrapped(48,458,864,kText,0.85f,mSettingsStatus,484);
 if(mRememberHold) {float p=std::min(1.0f,float(nowUs()-mRememberHold)/2000000.0f); vita2d_draw_rectangle(48,493,864,8,kPanel);vita2d_draw_rectangle(48,493,864*p,8,kAccent);}
 mUi.footer(mCfg.swapConfirm ? "Circle: change (hold 2s to enable saved login)   Cross: back" : "Cross: change (hold 2s to enable saved login)   Circle: back");
}

void App::settingsInput(uint32_t pressed, uint32_t buttons) {
 if(mJobRunning) return;
 uint32_t confirm=mCfg.swapConfirm?SCE_CTRL_CIRCLE:SCE_CTRL_CROSS, back=mCfg.swapConfirm?SCE_CTRL_CROSS:SCE_CTRL_CIRCLE;
 if(pressed&back){mRememberHold=0;mScreen=Screen::Library;return;}
 if(pressed&SCE_CTRL_UP){mSettingsIndex=std::max(0,mSettingsIndex-1);mRememberHold=0;}
 if(pressed&SCE_CTRL_DOWN){mSettingsIndex=std::min(11,mSettingsIndex+1);mRememberHold=0;}
 std::string path=std::string(kDataDir)+"/config.ini";
 if(mSettingsIndex==0 && (pressed&confirm)) {
  Config old=mCfg; mCfg.streamFps=mCfg.streamFps==30?60:30;
  if(!saveConfig(mCfg,path)){mCfg=old;mSettingsStatus="Could not save settings.";}else mSettingsStatus="Applies on the next game launch.";
 } else if(mSettingsIndex==1) {
  if(mCfg.rememberLogin && (pressed&confirm)) {
   bool purged=mAuth->setRememberLogin(false);mCfg.rememberLogin=false;clearRecent();clearFavourites();bool saved=saveConfig(mCfg,path);
   mSettingsStatus=purged&&saved?"Saved credentials removed. This session stays signed in.":"Cleanup or settings write failed. Review storage and revoke device if needed.";
  } else if(!mCfg.rememberLogin && (buttons&confirm)) {
   if(pressed&confirm)mRememberHold=nowUs();
   if(mRememberHold && nowUs()-mRememberHold>=2000000ULL){
    mRememberHold=0;
    if(mAuth->setRememberLogin(true)){mCfg.rememberLogin=true;if(saveConfig(mCfg,path)){saveRecent(recentPath(),mRecent);saveRecent(favouritesPath(),mFavourites,96);mSettingsStatus="Encrypted login saved. It will be restored on restart.";}else{mCfg.rememberLogin=false;mAuth->setRememberLogin(false);mSettingsStatus="Settings write failed; saved login disabled.";}}
    else mSettingsStatus="Protected storage unavailable. Login remains session-only.";
   }
  } else mRememberHold=0;
 } else if(mSettingsIndex==2 && (pressed&confirm)){
  Config old=mCfg; mCfg.advertiseDualShock=!mCfg.advertiseDualShock;
  if(!saveConfig(mCfg,path)){mCfg=old;mSettingsStatus="Could not save settings.";}else mSettingsStatus="Applies on next launch. Restart if previously rejected.";
 } else if((mSettingsIndex==3 || mSettingsIndex==4) && (pressed&confirm)) {
  Config old=mCfg; if(mSettingsIndex==3)mCfg.adaptiveBitrate=!mCfg.adaptiveBitrate;else mCfg.autoRelaunch=!mCfg.autoRelaunch;
  if(!saveConfig(mCfg,path)){mCfg=old;mSettingsStatus="Could not save settings.";}else mSettingsStatus=mSettingsIndex==4&&mCfg.autoRelaunch?"A new session may lose unsaved progress.":"Applies on next launch.";
 } else if(mSettingsIndex==5 && (pressed&confirm)){
  Config old=mCfg; mCfg.keyboardBubble=(mCfg.keyboardBubble+1)%3;
  if(!saveConfig(mCfg,path)){mCfg=old;mSettingsStatus="Could not save settings.";}else mSettingsStatus="Tap the keyboard icon while playing. Applies on next launch.";
 } else if(mSettingsIndex==6 && (pressed&confirm)){Config old=mCfg;mCfg.oledTheme=!mCfg.oledTheme;if(!saveConfig(mCfg,path)){mCfg=old;mSettingsStatus="Could not save settings.";}else mSettingsStatus="Library theme updated.";} else if(mSettingsIndex==7 && (pressed&confirm)){
  Config old=mCfg; mCfg.maxBitrate=nextQualityBitrate(mCfg.maxBitrate);mCfg.minBitrate=std::min(mCfg.minBitrate,mCfg.maxBitrate);mCfg.startBitrate=mCfg.maxBitrate;
  if(!saveConfig(mCfg,path)){mCfg=old;mSettingsStatus="Could not save settings.";}else mSettingsStatus="Applies on next launch. Server may cap bitrate.";
 } else if(mSettingsIndex==8 && (pressed&confirm)){
  Config old=mCfg; mCfg.shooterMapping=!mCfg.shooterMapping;
  if(!saveConfig(mCfg,path)){mCfg=old;mSettingsStatus="Could not save settings.";}
  else mSettingsStatus=mCfg.shooterMapping?"Shooter: physical L/R are triggers. Rear upper left/right are bumpers.":"Standard: physical L/R are bumpers. Rear upper left/right are triggers.";
 } else if(mSettingsIndex==9 && (pressed&confirm)){
  const unsigned next=(mSettingsAffinity+1)%3;
  if(profiling::saveProfile((std::string(kDataDir)+"/affinity-profile.txt").c_str(),next)){mSettingsAffinity=next;mSettingsStatus="CPU affinity applies on next game launch.";}else mSettingsStatus="Could not save CPU affinity.";
 } else if(mSettingsIndex==10 && (pressed&confirm)){
  Config old=mCfg;mCfg.presentationMode=(mCfg.presentationMode+1)%6;
  if(!saveConfig(mCfg,path)){mCfg=old;mSettingsStatus="Could not save settings.";}else mSettingsStatus="Presentation applies on next launch.";
 } else if(mSettingsIndex==11 && (pressed&confirm)){mRememberHold=0;mScreen=Screen::Library;}
 if(!(buttons&confirm))mRememberHold=0;
}

void App::drawError() {
	mUi.header(nullptr);
	std::string msg;
	{
		std::lock_guard<std::mutex> lock(mMsgMutex);
		msg = mErrorText;
	}
	mUi.text(60, 160, kError, 1.3f, "Something went wrong");
	mUi.wrapped(60, 210, 840, kText, 1.0f, mUi.fitted(1.0f,msg,3000),414);
	mUi.text(60, 440, kDim, 0.9f, "Details are in ux0:data/VitaLuna/log.txt");
	mUi.footer(mCfg.swapConfirm ? "Circle: back" : "Cross: back");
}


void App::handleInput() {
 if(mSearchOpen){pollSearch();return;}
	if (mScreen == Screen::Streaming) {
		if (mJobRunning) return;
		streamingInput();
		return;
	}
	SceCtrlData pad{};
	sceCtrlPeekBufferPositive(0, &pad, 1);
	uint32_t pressed = pad.buttons & ~mPrevButtons;
	mPrevButtons = pad.buttons;
	uint32_t confirm = mCfg.swapConfirm ? SCE_CTRL_CIRCLE : SCE_CTRL_CROSS;
	uint32_t back = mCfg.swapConfirm ? SCE_CTRL_CROSS : SCE_CTRL_CIRCLE;

	static uint64_t repeatAt = 0;
	uint64_t now = nowUs();
	uint32_t dirs = pad.buttons & (SCE_CTRL_UP | SCE_CTRL_DOWN | SCE_CTRL_LEFT | SCE_CTRL_RIGHT);
	if (dirs && !(pressed & dirs) && now >= repeatAt) {
		pressed |= dirs;
		repeatAt = now + 90000;
	} else if (pressed & dirs) {
		repeatAt = now + 400000;
	}

	if(mScreen!=Screen::Library){mSelectHeldUs=0;mSelectLong=(pad.buttons&SCE_CTRL_SELECT)!=0;}
	switch (mScreen.load()) {
	case Screen::Consent:
		consentInput(pad.buttons, pressed);
		break;
	case Screen::Busy:
	case Screen::Login:
		if ((pressed & SCE_CTRL_CIRCLE) && mJobRunning) {
			mCancel = true;
			setBusy("Cancelling");
		}
		if (!mJobRunning && mScreen == Screen::Busy) {
			if (mCancel) {
				mCancel = false;
				if (mGames.empty())
					fail("Cancelled.");
				else
					mScreen = Screen::Library;
			}
		}
		break;
	case Screen::Settings:
		settingsInput(pressed,pad.buttons);
		break;
	case Screen::Library: {
        if(mJobRunning)break;
        if(pressed&SCE_CTRL_START){mSettingsIndex=0;mSettingsAffinity=profiling::readProfile((std::string(kDataDir)+"/affinity-profile.txt").c_str());mSettingsStatus.clear();mRememberHold=0;mScreen=Screen::Settings;break;}
        if(pressed&SCE_CTRL_SQUARE){openSearch();break;}
        if(pressed&back){mSearch.clear();rebuildLibrary();break;}
        if(pressed&(SCE_CTRL_LTRIGGER|SCE_CTRL_RTRIGGER)){int step=(pressed&SCE_CTRL_RTRIGGER)?1:4;mFilter=CatalogueFilter((int(mFilter)+step)%5);rebuildLibrary();break;}
        SceTouchData touch{};bool touching=sceTouchPeek(SCE_TOUCH_PORT_FRONT,&touch,1)>0&&touch.reportNum>0;
        if(touching&&!mLibraryTouchDown&&touch.reportNum==1){int x=touch.report[0].x*960/1920,y=touch.report[0].y*544/1088;int hit=gridHit(x,y,gridPage(mSelected),int(mView.size()));if(hit>=0)mSelected=hit;}
        mLibraryTouchDown=touching;
        if(!mView.empty()){
         if(pressed&SCE_CTRL_DOWN)mSelected=gridMove(mSelected,int(mView.size()),0,1);
         if(pressed&SCE_CTRL_UP)mSelected=gridMove(mSelected,int(mView.size()),0,-1);
         if(pressed&SCE_CTRL_RIGHT)mSelected=gridMove(mSelected,int(mView.size()),1,0);
         if(pressed&SCE_CTRL_LEFT)mSelected=gridMove(mSelected,int(mView.size()),-1,0);
         if(pressed&confirm){Game selected=mGames[mView[mSelected]];launch(selected);break;}
         if(pressed&SCE_CTRL_TRIANGLE){auto id=mGames[mView[mSelected]].id;bool changed=toggleFavourite(mFavourites,id);bool saved=!mCfg.rememberLogin||saveRecent(favouritesPath(),mFavourites,96);mLibraryNotice=!changed?"Favourite limit reached or invalid ID":!saved?"Favourite changed for this session; save failed":std::find(mFavourites.begin(),mFavourites.end(),id)==mFavourites.end()?"Removed from favourites":"Added to favourites";mNoticeUntil=now+2500000;rebuildLibrary();break;}
        }
        if(!(pad.buttons&SCE_CTRL_SELECT)){
         bool refresh=mSelectHeldUs&&!mSelectLong;mSelectHeldUs=0;mSelectLong=false;
         if(refresh){stopArtwork();setBusy("Refreshing games");startJob([this](){loadGames();});break;}
        }else if(!mSelectHeldUs&&!mSelectLong)mSelectHeldUs=now;
        if(mSelectHeldUs&&!mSelectLong&&now-mSelectHeldUs>1500000&&!mJobRunning){
         mSelectLong=true;mSelectHeldUs=0;
			stopArtwork();mGames.clear();mView.clear();mRecent.clear();clearRecent();mFavourites.clear();clearFavourites();mSearch.clear();mFilter=CatalogueFilter::All;
			startJob([this]() {
				setBusy("Signing out");
				bool revoked = mAuth->signOut();
				mApi = std::make_unique<LunaApi>(mCfg, *mAuth);
				if (!revoked) { fail("Sign-out incomplete. Remove VitaLuna from your Amazon registered devices using the official website. Check local storage."); return; }
                if (mCfg.rememberLogin) {
                    mConsent = false; mConsentShownUs = nowUs(); mScreen = Screen::Consent;
                } else authFlow();
			});
		}
		break;
    }
	case Screen::Error:
		if ((pressed & (confirm | back)) && !mJobRunning) {
			if (!mGames.empty())
				mScreen = Screen::Library;
			else
				beginAuth();
		}
		break;
	default:
		break;
	}
}


}
}
