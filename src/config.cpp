#include "config.h"
#include "keyboard_bubble.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace vl {

const char *const kDataDir = "ux0:data/VitaLuna";

static const Region kRegions[] = {
    {"GB", "co.uk", "A1F83G8C2ARO7P", "en_GB", "GB", "en-GB,en;q=0.9", "amazon.co.uk/code", "Europe/London"},
    {"US", "com", "ATVPDKIKX0DER", "en_US", "US", "en-US,en;q=0.9", "amazon.com/code", "America/New_York"},
    {"CA", "ca", "A2EUQ1WTGCTBG2", "en_CA", "CA", "en-CA,en;q=0.9", "amazon.ca/code", "America/Toronto"},
    {"DE", "de", "A1PA6795UKMFR9", "de_DE", "DE", "de-DE,de;q=0.9,en;q=0.8", "amazon.de/code", "Europe/Berlin"},
    {"FR", "fr", "A13V1IB3VIYZZH", "fr_FR", "FR", "fr-FR,fr;q=0.9,en;q=0.8", "amazon.fr/code", "Europe/Paris"},
    {"IT", "it", "APJ6JRA9NG5V4", "it_IT", "IT", "it-IT,it;q=0.9,en;q=0.8", "amazon.it/code", "Europe/Rome"},
    {"ES", "es", "A1RKKUPIHCS9HS", "es_ES", "ES", "es-ES,es;q=0.9,en;q=0.8", "amazon.es/code", "Europe/Madrid"},
};

const Region &Config::regionInfo() const {
	for (const auto &r : kRegions)
		if (region == r.code)
			return r;
	return kRegions[0];
}

std::string Config::defaultApiBase() const {
	std::string r = regionInfo().code;
	return (r == "US" || r == "CA") ? "https://proxy-prod.tempo.digital.a2z.com"
	                                : "https://proxy-prod.eu-west-1.tempo.digital.a2z.com";
}

std::string Config::lunaOrigin() const { return std::string("https://luna.amazon.") + regionInfo().domain; }
std::string Config::identityHost() const { return std::string("https://api.amazon.") + regionInfo().domain; }
std::string Config::wwwHost() const { return std::string("https://www.amazon.") + regionInfo().domain; }
std::string Config::cookieDomain() const { return std::string(".amazon.") + regionInfo().domain; }

static std::string trim(const std::string &s) {
	size_t a = s.find_first_not_of(" \t\r\n");
	if (a == std::string::npos)
		return "";
	size_t b = s.find_last_not_of(" \t\r\n");
	return s.substr(a, b - a + 1);
}

static bool parseBool(const std::string &v) {
	return v == "1" || v == "true" || v == "yes" || v == "on";
}

Config loadConfig(const std::string &path) {
	Config cfg;
	FILE *f = fopen(path.c_str(), "r");
	if (!f) {
		saveConfig(cfg, path);
		return cfg;
	}
	char line[512];
	while (fgets(line, sizeof(line), f)) {
		std::string l = trim(line);
		if (l.empty() || l[0] == '#' || l[0] == ';')
			continue;
		size_t eq = l.find('=');
		if (eq == std::string::npos)
			continue;
		std::string k = trim(l.substr(0, eq));
		std::string v = trim(l.substr(eq + 1));
		int n = atoi(v.c_str());
		if (k == "region") cfg.region = v;
		else if (k == "stream_width") cfg.streamWidth = n;
		else if (k == "stream_height") cfg.streamHeight = n;
		else if (k == "stream_fps") cfg.streamFps = n;
		else if (k == "h264_profile") cfg.h264Profile = n;
		else if (k == "h264_level") cfg.h264Level = n;
		else if (k == "min_bitrate") cfg.minBitrate = n;
		else if (k == "start_bitrate") cfg.startBitrate = n;
		else if (k == "max_bitrate") cfg.maxBitrate = n;
		else if (k == "adaptive_bitrate") cfg.adaptiveBitrate = parseBool(v);
		else if (k == "expand_video_range") { /* retired: ignore legacy setting */ }
		else if (k == "auto_relaunch") cfg.autoRelaunch = parseBool(v);
  else if (k == "presentation_mode") cfg.presentationMode = v=="1"?1:v=="2"?2:v=="3"?3:v=="4"?4:v=="5"?5:0;
		else if (k == "api_base") cfg.apiBase = v;
		else if (k == "client_browser_version") cfg.clientBrowserVersion = v;
		else if (k == "client_react_version") cfg.clientReactVersion = v;
		else if (k == "use_app_config_proxy") cfg.useAppConfigProxy = parseBool(v);
		else if (k == "measure_regions") cfg.measureRegions = parseBool(v);
		else if (k == "advertise_dualshock") cfg.advertiseDualShock = parseBool(v);
		else if (k == "rear_touch_triggers") cfg.rearTouchTriggers = parseBool(v);
		else if (k == "shooter_mapping") cfg.shooterMapping = parseBool(v);
		else if (k == "front_touch_select") cfg.frontTouchSelect = parseBool(v);
		else if (k == "keyboard_bubble") cfg.keyboardBubble = n;
		else if (k == "swap_confirm") cfg.swapConfirm = parseBool(v);
		else if (k == "oled_theme") cfg.oledTheme = parseBool(v);
		else if (k == "show_stats") cfg.showStats = parseBool(v);
		else if (k == "debug_log") cfg.debugLog = parseBool(v);
		else if (k == "remember_login") cfg.rememberLogin = parseBool(v);
		else if (k == "stun_server") cfg.stunServer = v;
	}
	fclose(f);
	const Config defaults;
	cfg.region = cfg.regionInfo().code;
	if (!validKeyboardBubble(cfg.keyboardBubble)) cfg.keyboardBubble = defaults.keyboardBubble;
	if (cfg.streamWidth < 16 || cfg.streamWidth > 1280) cfg.streamWidth = defaults.streamWidth;
	if (cfg.streamHeight < 16 || cfg.streamHeight > 720) cfg.streamHeight = defaults.streamHeight;
	if (cfg.streamFps != 30 && cfg.streamFps != 60) cfg.streamFps = defaults.streamFps;
	if (cfg.h264Profile != 66 && cfg.h264Profile != 77 && cfg.h264Profile != 100) cfg.h264Profile = defaults.h264Profile;
	if (cfg.h264Level < 30 || cfg.h264Level > 52) cfg.h264Level = defaults.h264Level;
	cfg.minBitrate = std::clamp(cfg.minBitrate, 500000, 10000000);
	cfg.maxBitrate = std::clamp(cfg.maxBitrate, cfg.minBitrate, 10000000);
	cfg.startBitrate = std::clamp(cfg.startBitrate, cfg.minBitrate, cfg.maxBitrate);
	return cfg;
}

bool saveConfig(const Config &c, const std::string &path) {
	FILE *f = fopen(path.c_str(), "w");
	if (!f)
		return false;
	int written = fprintf(f,
	        "# VitaLuna settings. Delete this file to restore defaults.\n"
	        "\n"
	        "# Amazon store region: GB, US, CA, DE, FR, IT, ES\n"
	        "region=%s\n"
	        "\n"
	        "# Resolution and frame rate asked of the server. The Vita screen is 960x544.\n"
	        "stream_width=%d\n"
	        "stream_height=%d\n"
	        "stream_fps=%d\n"
	        "# H.264 profile (66 baseline, 77 main, 100 high) and level (31 = 3.1, 52 = 5.2)\n"
	        "h264_profile=%d\n"
	        "h264_level=%d\n"
	        "# Bitrate limits in bits per second\n"
	        "min_bitrate=%d\n"
	        "start_bitrate=%d\n"
	        "max_bitrate=%d\n"
	        "# Experimental RTCP bitrate feedback (0 = fixed, 1 = adaptive)\n"
	        "adaptive_bitrate=%d\n"
	        "# CPU RGB range expansion retired in v0.49\n"
	        "expand_video_range=0\n"
	        "# Optional one-time relaunch after transport loss (unsaved progress may be lost)\n"
	        "auto_relaunch=%d\n"
 "presentation_mode=%d\n"
	        "\n"
	        "# Controls\n"
	        "# Experimental DualShock 4 metadata (0 = standard)\n"
	        "advertise_dualshock=%d\n"
	        "# Shooter mapping: physical L/R as L2/R2, rear upper zones as L1/R1\n"
	        "shooter_mapping=%d\n"
	        "# Rear touch upper zones act as triggers (Standard) or bumpers (Shooter)\n"
	        "rear_touch_triggers=%d\n"
	        "# Front touchscreen top corners act as Select (left) and Home (right)\n"
	        "front_touch_select=%d\n"
	        "# Floating game keyboard: 0 off, 1 right, 2 left\n"
	        "keyboard_bubble=%d\n"
	        "# Use Circle to confirm in menus\n"
	        "swap_confirm=%d\n"
	        "show_stats=%d\n"
	        "oled_theme=%d\n"
	        "\n"
	        "# Extra diagnostics (never raw server replies or SDP)\n"
	        "debug_log=%d\n"
	        "# Optional encrypted refresh-token persistence (0 = memory only)\n"
	        "remember_login=%d\n"
	        "# Optional STUN server, e.g. stun:stun.l.google.com:19302. Empty means none.\n"
	        "stun_server=%s\n"
	        "\n"
	        "# Advanced. api_base accepts only the two recognised production Luna proxy origins.\n"
	        "api_base=%s\n"
	        "use_app_config_proxy=%d\n"
	        "# Ping Luna's server regions before starting a game to pick the closest\n"
	        "measure_regions=%d\n"
	        "\n"
	        "# Only if Luna starts rejecting VitaLuna: the Chrome version and Luna web client version\n"
	        "# to present, e.g. 142.0.0.0 and 1.0.38000.0. Dotted numbers only. Empty uses the built-in values.\n"
	        "client_browser_version=%s\n"
	        "client_react_version=%s\n",
	        c.region.c_str(), c.streamWidth, c.streamHeight, c.streamFps, c.h264Profile, c.h264Level,
	        c.minBitrate, c.startBitrate, c.maxBitrate, c.adaptiveBitrate, c.autoRelaunch, c.presentationMode, c.advertiseDualShock, c.shooterMapping, c.rearTouchTriggers, c.frontTouchSelect, c.keyboardBubble,
	        c.swapConfirm, c.showStats, c.oledTheme, c.debugLog, c.rememberLogin, c.stunServer.c_str(), c.apiBase.c_str(), c.useAppConfigProxy, c.measureRegions,
	        c.clientBrowserVersion.c_str(), c.clientReactVersion.c_str());
	bool ok = written >= 0 && !ferror(f);
	return fclose(f) == 0 && ok;
}

}
