// Consent, Amazon sign-in and loading the game catalogue.
#include "app.h"

namespace vl {
namespace app {

void App::beginAuth() {
	startJob([this]() { authFlow(); });
}


bool App::hasConsent() {
	FILE *f = fopen((std::string(kDataDir) + "/consent.txt").c_str(), "r");
	if (!f)
		return false;
	char line[128] = {0};
	bool ok = fgets(line, sizeof(line), f) && std::string(line) == std::string(kConsentVersion) + "\n";
	fclose(f);
	return ok;
}


void App::saveConsent() {
	FILE *f = fopen((std::string(kDataDir) + "/consent.txt").c_str(), "w");
	if (f) {
		fprintf(f, "%s\n", kConsentVersion);
		fclose(f);
	}
	mConsent = true;
	LOG("Account risk acknowledged");
}


void App::authFlow() {
	if (!mConsent) {
		LOG("Sign-in blocked until the account risk notice is accepted");
		return;
	}
	{
		if (!httpReady()) { fail("Trusted CA bundle failed verification. Reinstall an authentic VitaLuna build."); return; }
		if (!mAuth->prepareStorage()) { fail("Old account data could not be removed. Sign-in blocked. Check storage in VitaShell."); return; }
		setBusy("Checking network");
		SceNetCtlInfo info;
		int tries = 0;
		while (sceNetCtlInetGetInfo(SCE_NETCTL_INFO_GET_IP_ADDRESS, &info) < 0) {
			if (++tries > 20) {
				fail("Wi-Fi is not connected. Connect to a network and try again.");
				return;
			}
			sceKernelDelayThread(500000);
		}
		LOG("Network ready");

		setBusy("Signing in to Amazon");
		if (mAuth->loadStored()) {
			if (mAuth->ensureFresh()) {
				loadGames();
				return;
			}
			if (mAuth->hasTokens()) {
				fail("Could not reach Luna to renew your session. Check the connection and press Cross to retry.");
				return;
			}
		}
		loginLoop();
	}
}


void App::loginLoop() {
	const int kMaxCodes = 3;
	const int kMaxTransient = 8;
	for (int codes = 0; codes < kMaxCodes && !mCancel; codes++) {
		setBusy("Getting a sign-in code");
		std::string err;
		WipeOnExit wipePrivateCode{mCode.privateCode};
		if (!mAuth->requestCode(mCode, err)) {
			fail("Could not get a sign-in code. " + err);
			return;
		}
		std::string url = std::string("https://") + mCfg.regionInfo().codeUrl;
		uint8_t temp[qrcodegen_BUFFER_LEN_MAX];
		mQrSize = qrcodegen_encodeText(url.c_str(), temp, mQr, qrcodegen_Ecc_MEDIUM, 1, 10, qrcodegen_Mask_AUTO, true)
		              ? qrcodegen_getSize(mQr)
		              : 0;
		mScreen = Screen::Login;

		int interval = std::max(mCode.pollInterval, 2);
		int transient = 0;
		uint64_t expiry = nowUs() + uint64_t(mCode.expiresIn) * 1000000ULL;
		bool expired = false;
		while (!mCancel && !expired) {
			for (int i = 0; i < interval * 10 && !mCancel; i++)
				sceKernelDelayThread(100000);
			if (mCancel)
				return;
			if (nowUs() >= expiry) {
				expired = true;
				break;
			}
			switch (mAuth->poll(mCode, err)) {
			case PollResult::Approved:
				// Private pairing code is no longer needed. Public code may still be on screen.
				wipe(mCode.privateCode);
                mRecent.clear();clearRecent();mFavourites.clear();clearFavourites();mSearch.clear();mFilter=CatalogueFilter::All;
				loadGames();
				return;
			case PollResult::Pending:
				transient = 0;
				break;
			case PollResult::SlowDown:
				interval = std::min(interval * 2, 30);
				LOG("Amazon asked to slow down, polling every %d s", interval);
				break;
			case PollResult::Transient:
				if (++transient >= kMaxTransient) {
					fail("Lost contact with Amazon while waiting for approval. " + err);
					return;
				}
				interval = std::min(interval + 2, 30);
				break;
			case PollResult::Expired:
				expired = true;
				break;
			case PollResult::Denied:
				fail("Amazon refused this sign-in. " + err +
				     "\nIf you didn't mean to decline it, press Cross to get a new code.");
				return;
			case PollResult::Failed:
				fail("Sign-in failed. " + err);
				return;
			}
		}
		LOG("Sign-in code expired");
	}
	if (!mCancel)
		fail("The sign-in code expired before it was approved. Press Cross to get a new one.");
}


void App::loadGames() {
	setBusy("Loading your Luna games");
	std::string err;
	if (!mApi->init(err)) {
		fail(err);
		return;
	}
	auto games = mApi->fetchGames(err);
	if (games.empty()) {
		fail(err);
		return;
	}
	mView.clear();mSelected=0;
	mGames = std::move(games);
	rebuildLibrary();
	mScreen = Screen::Library;
}


void App::drawConsent() {
	mUi.header("Before you sign in");
	const char *const lines[] = {
	    "VitaLuna is an unofficial app. It is not made, supported or approved by Amazon.",
        "It uses an unofficial device profile. Amazon controls token permissions; retail account access is not ruled out.",
        "Use a separate Amazon account for Luna with no saved payment methods or sensitive retail data.",
        "Sign-in stays in RAM by default. Privileged homebrew may read live tokens or Safe Memory even if saved login is encrypted.",
        "Hold Select in the game list to sign out and purge local credentials. Check Amazon's device list for revocation.",
        "You use VitaLuna at your own risk. It is provided as is, with no warranty.",
	};
	int y = 104;
	for (const char *l : lines) {
		y = mUi.wrapped(48, y, 864, kText, .89f, l) + 10;
	}

	uint64_t now = nowUs();
	uint32_t confirmLabel = mCfg.swapConfirm ? 1 : 0;
	if (now - mConsentShownUs < 4000000) {
		mUi.centered(470, kDim, 0.95f, "Please read the notice above");
	} else {
		float p = mConsentHoldUs ? std::min(1.0f, float(now - mConsentHoldUs) / 2000000.0f) : 0.0f;
		vita2d_draw_rectangle(280, 452, 400, 10, kPanel);
		vita2d_draw_rectangle(280, 452, 400 * p, 10, kAccent);
		mUi.centered(490, kText, 0.95f,
		             confirmLabel ? "Hold Circle to accept and continue" : "Hold Cross to accept and continue");
	}
	mUi.footer(confirmLabel ? "Hold Circle: accept   Cross: exit" : "Hold Cross: accept   Circle: exit");
}


void App::consentInput(uint32_t buttons, uint32_t pressed) {
	uint32_t confirm = mCfg.swapConfirm ? SCE_CTRL_CIRCLE : SCE_CTRL_CROSS;
	uint32_t back = mCfg.swapConfirm ? SCE_CTRL_CROSS : SCE_CTRL_CIRCLE;
	uint64_t now = nowUs();
	if (pressed & back) {
		LOG("Account risk notice declined, exiting");
		sceKernelExitProcess(0);
	}
	if (now - mConsentShownUs < 4000000 || !(buttons & confirm)) {
		mConsentHoldUs = 0;
		return;
	}
	if (!mConsentHoldUs) {
		if (pressed & confirm)
			mConsentHoldUs = now;
		return;
	}
	if (now - mConsentHoldUs >= 2000000) {
		mConsentHoldUs = 0;
		saveConsent();
		beginAuth();
	}
}


void App::drawLogin() {
	mUi.header("Sign in");
	const Region &r = mCfg.regionInfo();
	mUi.text(60, 140, kDim, 1.0f, "On your phone or computer, go to");
	mUi.line(60,190,kText,1.45f,r.codeUrl,570);
	mUi.text(60, 260, kDim, 1.0f, "and enter this code:");
	mUi.line(60,340,kAccent,2.6f,mCode.publicCode,570);
	mUi.text(60, 420, kDim, 0.9f, "This screen updates by itself once you approve.");

	if (mQrSize > 0) {
		int scale = 240 / (mQrSize + 8);
		int size = scale * (mQrSize + 8);
		int ox = 900 - size, oy = 110;
		vita2d_draw_rectangle(ox, oy, size, size, RGBA8(255, 255, 255, 255));
		for (int y = 0; y < mQrSize; y++)
			for (int x = 0; x < mQrSize; x++)
				if (qrcodegen_getModule(mQr, x, y))
					vita2d_draw_rectangle(ox + (x + 4) * scale, oy + (y + 4) * scale, scale, scale, RGBA8(0, 0, 0, 255));
	}
	mUi.footer("Circle: cancel");
}


}
}
