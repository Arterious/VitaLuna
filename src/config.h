#pragma once

#include <string>

namespace vl {

extern const char *const kDataDir;

struct Region {
	const char *code;
	const char *domain;
	const char *marketplaceId;
	const char *locale;
	const char *country;
	const char *acceptLanguage;
	const char *codeUrl;
	const char *timezone;
};

struct Config {
	std::string region = "GB";

	int streamWidth = 960;
	int streamHeight = 544;
	int streamFps = 30;
	int h264Profile = 66;
	int h264Level = 31;
	int minBitrate = 1000000;
	int startBitrate = 2000000;
	int maxBitrate = 4000000;
	bool adaptiveBitrate = false;
	bool autoRelaunch = false;
 int presentationMode = 0;

	std::string apiBase;
	// Client identity overrides (dotted numbers only); empty uses the built-in values.
	std::string clientBrowserVersion;
	std::string clientReactVersion;
	bool useAppConfigProxy = true;
	bool measureRegions = true;

	bool advertiseDualShock = false;
	bool rearTouchTriggers = true;
	bool shooterMapping = false;
	bool frontTouchSelect = true;
	int keyboardBubble = 1; // 0 off, 1 right, 2 left
	bool swapConfirm = false;
	bool showStats = false;
	bool oledTheme = false;
	bool debugLog = false;
	bool rememberLogin = false;
	std::string stunServer;

	const Region &regionInfo() const;
	std::string defaultApiBase() const;
	std::string lunaOrigin() const;
	std::string identityHost() const;
	std::string wwwHost() const;
	std::string cookieDomain() const;
};

Config loadConfig(const std::string &path);
bool saveConfig(const Config &cfg, const std::string &path);

}
