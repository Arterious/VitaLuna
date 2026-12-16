#pragma once
// Every value VitaLuna sends to identify itself to Amazon and Luna, in one place.
//
// These mirror real clients and drift as Amazon ships updates. When Luna or the
// sign-in service starts rejecting requests, check these first.
//
// Captured December 2026 (v0.30 to v0.32) from the Luna web client bundles and
// the open Luna clients used as references. Update the date when re-checked.

#include <cctype>
#include <cstring>
#include <string>

namespace vl {
namespace client {

inline constexpr const char *kVerified = "2026-12";

// Luna web client (Chrome on Windows). Overridable in config.ini.
inline constexpr const char *kDefaultBrowserVersion = "141.0.0.0";
inline constexpr const char *kDefaultReactVersion = "1.0.37245.0";
inline constexpr const char *kBrowserName = "Chrome";
inline constexpr const char *kOsName = "Windows";
inline constexpr const char *kOsVersion = "10";
inline constexpr const char *kFeatureScheme = "WEB_V1";

// Amazon device registration profile (Audible for iOS). Deliberately not
// overridable: a different profile can change what the issued tokens allow.
// Changing any of these is a code change that needs a security review.
inline constexpr const char *kRegDeviceType = "A2CZJZGLK2JJVM";
inline constexpr const char *kRegAppName = "Audible";
inline constexpr const char *kRegAppVersion = "4.60";
inline constexpr const char *kRegSoftwareVersion = "46000856";
inline constexpr const char *kRegOsVersion = "26.2";
inline constexpr const char *kRegDeviceModel = "iPhone";
inline constexpr const char *kTokenExchangeAppVersion = "3.56.2";
inline constexpr const char *kMobileUserAgent =
    "Mozilla/5.0 (iPhone; CPU iPhone OS 15_0 like Mac OS X) AppleWebKit/605.1.15 (KHTML, like Gecko) Mobile/15E148";

// Dotted numeric version: 2 to 4 parts, 1 to 6 digits each. Rejects anything
// that could alter a header or JSON value.
inline bool validVersion(const std::string &v) {
	if (v.empty() || v.size() > 27)
		return false;
	int parts = 1, digits = 0;
	for (char c : v) {
		if (c == '.') {
			if (digits == 0)
				return false;
			parts++;
			digits = 0;
		} else if (c >= '0' && c <= '9') {
			if (++digits > 6)
				return false;
		} else {
			return false;
		}
	}
	return digits > 0 && parts >= 2 && parts <= 4;
}

struct Identity {
	std::string browserVersion = kDefaultBrowserVersion;
	std::string reactVersion = kDefaultReactVersion;
	bool overridden = false;

	std::string browserUserAgent() const {
		return "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/" +
		       browserVersion + " Safari/537.36";
	}
};

inline Identity &mutableIdentity() {
	static Identity id;
	return id;
}

// Read-only view used by request builders.
inline const Identity &identity() { return mutableIdentity(); }

// Applies config.ini overrides once at startup, before any worker thread starts.
// Invalid values are ignored. Returns a short description for the log.
inline std::string configureIdentity(const std::string &browserVersion, const std::string &reactVersion) {
	Identity &id = mutableIdentity();
	id = Identity{};
	std::string note;
	if (!browserVersion.empty()) {
		if (validVersion(browserVersion)) {
			id.browserVersion = browserVersion;
			id.overridden = true;
		} else {
			note += " (invalid client_browser_version ignored)";
		}
	}
	if (!reactVersion.empty()) {
		if (validVersion(reactVersion)) {
			id.reactVersion = reactVersion;
			id.overridden = true;
		} else {
			note += " (invalid client_react_version ignored)";
		}
	}
	return std::string("Client identity: Chrome ") + id.browserVersion + ", Luna web " + id.reactVersion +
	       (id.overridden ? " from config.ini" : " built in") + ", values from " + kVerified + note;
}

// True when a failed response looks like the service refusing this client's
// version rather than the account or the request. Amazon does not document
// the format, so this matches common wording and HTTP 426 only.
inline bool looksLikeVersionRejection(long status, const std::string &body) {
	if (status == 426)
		return true;
	if (status != 400 && status != 403 && status != 412)
		return false;
	std::string text = body.substr(0, 4096);
	for (char &c : text)
		c = char(std::tolower(static_cast<unsigned char>(c)));
	static const char *const kHints[] = {"unsupported client", "unsupportedclient", "client version",
	                                     "clientversion",      "react version",     "upgrade required",
	                                     "update required",    "please update",     "minimum version",
	                                     "minimumversion",     "app version is",    "outdated"};
	for (const char *hint : kHints)
		if (text.find(hint) != std::string::npos)
			return true;
	return false;
}

inline constexpr const char *kLunaRejectedMessage =
    "Luna rejected this version of VitaLuna's client identity. Install a newer VitaLuna, or set "
    "client_browser_version and client_react_version in config.ini (see the log).";
inline constexpr const char *kSignInRejectedMessage =
    "Amazon's sign-in service rejected VitaLuna's app version. A newer VitaLuna is needed.";

}
}
