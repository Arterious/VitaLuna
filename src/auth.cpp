#include "auth.h"
#include "client_identity.h"
#include "http.h"
#include "json_util.h"
#include "log.h"
#include "secure_store.h"
#include "account_security.h"
#include <algorithm>

#include <cctype>
#include <cstdio>
#include <nlohmann/json.hpp>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/rng.h>

using json = nlohmann::json;

namespace vl {

// Registration profile and user agents live in client_identity.h.
using client::kMobileUserAgent;
static const char *const kDeviceType = client::kRegDeviceType;
static const char *const kAppName = client::kRegAppName;
static const char *const kAppVersion = client::kTokenExchangeAppVersion;
static const uint64_t kLunaTokenLifetimeUs = 50ULL * 60ULL * 1000000ULL;

static std::string accountPath() { return std::string(kDataDir) + "/account-v2.bin"; }
static std::string serialPath() { return std::string(kDataDir) + "/device_serial.txt"; }

static std::string readFile(const std::string &path) {
	FILE *f = fopen(path.c_str(), "rb");
	if (!f)
		return "";
	std::string s;
	char buf[1024];
	size_t n;
	while ((n = fread(buf, 1, sizeof(buf), f)) > 0) {
		if (s.size() + n > 1024) { fclose(f); return {}; }
		s.append(buf, n);
	}
	fclose(f);
	return s;
}

static std::string hostOf(const std::string &url) {
	size_t s = url.find("://");
	s = s == std::string::npos ? 0 : s + 3;
	size_t e = url.find_first_of("/:?#", s);
	return url.substr(s, e == std::string::npos ? std::string::npos : e - s);
}

static std::string urlEncode(const std::string &in) {
	static const char *hex = "0123456789ABCDEF";
	std::string out;
	for (unsigned char c : in) {
		if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
			out += char(c);
		} else {
			out += '%';
			out += hex[c >> 4];
			out += hex[c & 15];
		}
	}
	return out;
}

static std::string lowerCopy(std::string s) {
	for (auto &c : s)
		c = char(tolower((unsigned char)c));
	return s;
}

static const json &at(const json &j, std::initializer_list<const char *> path) {
	static const json kNull;
	const json *cur = &j;
	for (const char *k : path) {
		if (!cur->is_object())
			return kNull;
		auto it = cur->find(k);
		if (it == cur->end())
			return kNull;
		cur = &*it;
	}
	return *cur;
}

static std::vector<Cookie> parseCookies(const json &arr, const std::string &fallbackDomain) {
	std::vector<Cookie> out;
	if (!arr.is_array())
		return out;
	for (const auto &item : arr) {
		Cookie c;
		c.name = sval(item, "Name");
		c.value = sval(item, "Value");
		c.domain = sval(item, "Domain", fallbackDomain);
		c.path = sval(item, "Path", "/");
		if (c.value.size() >= 2 && c.value.front() == '"' && c.value.back() == '"' &&
		    c.value.find('|') != std::string::npos)
			c.value = c.value.substr(1, c.value.size() - 2);
		if (!c.name.empty() && c.name.find_first_of("=; \r\n\t") == std::string::npos &&
		    c.value.find_first_of(";\r\n") == std::string::npos &&
		    c.name.find('\0') == std::string::npos && c.value.find('\0') == std::string::npos)
			out.push_back(std::move(c));
	}
	return out;
}

static bool domainMatches(const std::string &domain, const std::string &host) {
	std::string d = lowerCopy(domain), h = lowerCopy(host);
	if (!d.empty() && d[0] == '.')
		d = d.substr(1);
	return h == d || (h.size() > d.size() && h.compare(h.size() - d.size(), d.size(), d) == 0 &&
	                  h[h.size() - d.size() - 1] == '.');
}

Auth::Auth(const Config &cfg) : mCfg(cfg) {}

static Headers identityHeaders(const Config &cfg, bool json) {
	return {{"Content-Type", json ? "application/json" : "application/x-www-form-urlencoded"},
	        {"Accept", "application/json"},
	        {"Accept-Language", "en_US"},
	        {"User-Agent", kMobileUserAgent},
	        {"x-amzn-identity-auth-domain", "api.amazon." + std::string(cfg.regionInfo().domain)}};
}

std::string Auth::cookieHeader(const std::string &host) const {
	std::string out;
	for (const auto &c : mCookies) {
		if (!domainMatches(c.domain, host))
			continue;
		if (!out.empty())
			out += "; ";
		out += c.name + "=" + c.value;
	}
	return out;
}

Auth::~Auth() { clearMemory(); wipe(mDeviceSerial); }

void Auth::clearMemory() {
	wipe(mRefreshToken);
	wipe(mLunaToken);
	for (auto &c : mCookies) wipe(c.value);
	mCookies.clear();
	mLunaTokenAtUs = 0;
}

bool Auth::prepareStorage() {
	if (mStorageReady) return true;
	// Do not import legacy secrets: their key may have been stored beside them.
	// Deletion is not secure erasure of flash or any backups; revoke old registrations separately.
	if (!purgeAccountFiles(kDataDir, !mCfg.rememberLogin)) {
		LOG("Credential cleanup failed; sign-in blocked");
		return false;
	}
	if (!mCfg.rememberLogin && !secureEraseKey())
        LOG("Stored key erase could not be verified; no credentials will be saved");
    if (mDeviceSerial.empty()) {
        std::string legacy = readFile(serialPath());
        WipeOnExit wipeLegacy{legacy};
        while (!legacy.empty() && isspace((unsigned char)legacy.back())) legacy.pop_back();
        if (!secureDeviceSerial(mDeviceSerial, legacy)) { LOG("Device identity RNG failed"); return false; }
    }
    for (const char *suffix : {"", ".tmp", ".bak"}) {
        if (!removeSecret(serialPath() + suffix)) { LOG("Device identity cleanup failed"); return false; }
    }
	mPersistenceReady = mCfg.rememberLogin;
	mStorageReady = true;
	return true;
}

bool Auth::clear() {
	clearMemory();
	bool removed = purgeAccountFiles(kDataDir, true);
	bool erased = secureEraseKey();
	// A failed Safe Memory erase cannot leave usable on-disk data if purge succeeds.
	if (!erased) LOG("Safe Memory key removal unavailable");
	if (!removed) { mStorageReady = false; LOG("Credential cleanup failed"); }
	return removed && erased;
}

bool Auth::save() {
	if (!mStorageReady || !mPersistenceReady || mRefreshToken.empty()) return false;
	// Only the refresh token and region are needed to restore a session.
	json j = {{"version", 3}, {"region", mCfg.region}, {"refresh_token", mRefreshToken}};
	WipeJsonOnExit wipeTree{j};
	std::string plain = j.dump();
	WipeOnExit wipePlain{plain};
	if (!secureWrite(accountPath(), plain)) {
		LOG("Protected credential save failed; no filesystem key fallback");
		// Avoid silently retaining a stale saved credential on storage failure.
		mPersistenceReady = false;
		if (!secureEraseKey()) LOG("Saved credential key erase could not be verified");
		if (!purgeAccountFiles(kDataDir, true)) { mStorageReady = false; LOG("Could not remove saved credential; review storage"); }
		return false;
	}
	return true;
}

bool Auth::setRememberLogin(bool enabled) {
	if (enabled) {
		if (!mStorageReady || !hasTokens()) return false;
		mPersistenceReady = true;
		return save();
	}
	mPersistenceReady = false;
	bool removed = purgeAccountFiles(kDataDir, true);
	bool erased = secureEraseKey();
	if (!removed) mStorageReady = false;
	return removed && erased;
}

bool Auth::loadStored() {
	if (!prepareStorage()) return false;
	if (hasTokens()) return true; // retry in this process without a second device registration
	if (!mPersistenceReady) return false;
	std::string data;
	WipeOnExit wipeData{data};
	unsigned format = 0;
	if (!secureRead(accountPath(), data, &format)) {
		// Includes old/corrupt ciphertext and unavailable key storage.
		if (!purgeAccountFiles(kDataDir, true)) mStorageReady = false;
        if (!secureEraseKey()) LOG("Unreadable credential key erase could not be verified");
        return false;
	}
	json j = json::parse(data, nullptr, false);
	WipeJsonOnExit wipeTree{j};
	if (j.is_discarded() || !j.is_object() || ival(j, "version") != 3 || sval(j, "region") != mCfg.region) {
		clear();
		return false;
	}
	mRefreshToken = sval(j, "refresh_token");
	// Only migrate authenticated, schema-validated legacy records. A failed
	// migration retains the previous encrypted record; no plaintext fallback.
	if (format == 2 && !mRefreshToken.empty()) {
		if (secureWrite(accountPath(), data)) LOG("Saved credential format migrated to VLS3");
		else LOG("Credential format migration deferred");
	}
	LOG("Protected refresh token loaded; obtaining new session cookies");
	return !mRefreshToken.empty();
}

bool Auth::fetchLunaToken(long *status) {
	std::string url = mCfg.lunaOrigin() + "/token";
	std::string cookie = cookieHeader(hostOf(url));
	if (status)
		*status = 0;
	if (cookie.empty())
		return false;
	Headers h = {{"Cookie", cookie},
	             {"Accept", "application/json"},
	             {"Content-Type", "application/json"},
	             {"Referer", mCfg.lunaOrigin() + "/"},
	             {"User-Agent", client::identity().browserUserAgent()}};
	WipeOnExit wipeCookie{cookie};
	HttpResponse r = httpGet(url, h);
	WipeOnExit wipeResponse{r.body};
	if (status)
		*status = r.status;
	if (!r.ok())
		return false;
	json j = json::parse(r.body, nullptr, false);
	WipeJsonOnExit wipeTree{j};
	if (j.is_discarded())
		return false;
	std::string token = sval(j, "token");
	WipeOnExit wipeToken{token};
	bool valid = j.contains("valid") && j["valid"].is_boolean() && j["valid"].get<bool>();
	if (!valid || token.empty()) {
		LOG("Luna says the session is not valid");
		if (status)
			*status = 401;
		return false;
	}
	wipe(mLunaToken);
	mLunaToken = std::move(token);
	mLunaTokenAtUs = sceKernelGetProcessTimeWide();
	return true;
}

bool Auth::refreshCookies() {
	if (mRefreshToken.empty())
		return false;
	std::string body = std::string("app_name=") + kAppName + "&app_version=" + kAppVersion +
	                   "&source_token=" + urlEncode(mRefreshToken) +
	                   "&requested_token_type=auth_cookies&source_token_type=refresh_token&domain=" +
	                   urlEncode(mCfg.cookieDomain());
	WipeOnExit wipeBody{body};
	HttpResponse r = httpPost(mCfg.wwwHost() + "/ap/exchangetoken/cookies", identityHeaders(mCfg, false), body);
	WipeOnExit wipeResponse{r.body};
	if (r.status == 400 || r.status == 401) {
		LOG("Amazon no longer accepts this device, sign-in needed");
		clear();
		return false;
	}
	if (!r.ok())
		return false;
	json j = json::parse(r.body, nullptr, false);
	WipeJsonOnExit wipeTree{j};
	if (j.is_discarded())
		return false;
	auto cookies = parseCookies(at(j, {"response", "tokens", "cookies", mCfg.cookieDomain().c_str()}),
	                            mCfg.cookieDomain());
	if (cookies.empty()) {
		LOG("Cookie refresh returned no cookies");
		return false;
	}
	for (auto &c : mCookies) wipe(c.value);
	mCookies = std::move(cookies);
	LOG("Session cookies renewed (%u)", (unsigned)mCookies.size());
	return true;
}

bool Auth::ensureFresh() {
	if (mRefreshToken.empty())
		return false;
	uint64_t now = sceKernelGetProcessTimeWide();
	if (!mLunaToken.empty() && now - mLunaTokenAtUs < kLunaTokenLifetimeUs)
		return true;
	return forceRefresh();
}

bool Auth::forceRefresh() {
	wipe(mLunaToken);
	mLunaTokenAtUs = 0;
	long status = 0;
	if (fetchLunaToken(&status))
		return true;
	if (status != 0 && status != 401 && status != 403 && !mCookies.empty())
		return false;
	if (!refreshCookies())
		return false;
	return fetchLunaToken(&status);
}

bool Auth::signOut() {
	bool revoked = mRefreshToken.empty();
	if (!mRefreshToken.empty()) {
		std::string body = std::string("app_name=") + kAppName + "&app_version=" + kAppVersion +
		                   "&source_token=" + urlEncode(mRefreshToken) +
		                   "&requested_token_type=access_token&source_token_type=refresh_token";
		Headers h = identityHeaders(mCfg, false);
		WipeOnExit wipeBody{body};
		HttpResponse t = httpPost(mCfg.identityHost() + "/auth/token", h, body);
		WipeOnExit wipeResponse{t.body};
		json j = json::parse(t.body, nullptr, false);
		WipeJsonOnExit wipeTree{j};
		std::string access = j.is_discarded() ? "" : sval(j, "access_token");
		WipeOnExit wipeAccess{access};
		if (!access.empty()) {
			Headers d = identityHeaders(mCfg, true);
			d.push_back({"Authorization", "Bearer " + access});
			HttpResponse r = httpPost(mCfg.identityHost() + "/auth/deregister", d,
			                          "{\"deregister_all_existing_accounts\":false}");
			revoked = r.ok();
			LOG("Deregistered from Amazon: %s", revoked ? "yes" : "no");
			wipe(access);
		} else {
			LOG("Could not get a token to deregister (HTTP %ld)", t.status);
		}
	}
	bool removed = clear();
    // A full local account purge also retires the registered device identifier.
    bool identityErased = secureEraseDeviceSerial();
    wipe(mDeviceSerial);
    mStorageReady = false;
    return revoked && removed && identityErased;
}

bool Auth::requestCode(CodePair &out, std::string &error) {
	if (!prepareStorage()) { error = "Cannot remove old credentials. Sign-in blocked"; return false; }
	if (mDeviceSerial.empty()) { error = "Device serial unavailable; restart VitaLuna"; return false; }
	json req = {{"code_data", {{"device_serial", mDeviceSerial}, {"device_type", kDeviceType}, {"domain", "Device"}}},
	            {"code_properties", {{"code_duration", "600"}, {"code_length", "5"}}}};
	HttpResponse r = httpPost(mCfg.identityHost() + "/auth/create/codepair", identityHeaders(mCfg, true), req.dump());
	WipeOnExit wipeResponse{r.body};
	if (!r.ok()) {
		LOG("Code pair request failed (HTTP %ld)", r.status);
		error = r.error.empty() ? "Amazon returned HTTP " + std::to_string(r.status) : r.error;
		return false;
	}
	json j = json::parse(r.body, nullptr, false);
	WipeJsonOnExit wipeTree{j};
	if (j.is_discarded()) {
		error = "Unreadable reply from Amazon";
		return false;
	}
	auto num = [&](const char *key, int def) {
		if (!j.contains(key))
			return def;
		if (j[key].is_number())
			return j[key].get<int>();
		if (j[key].is_string())
			return atoi(j[key].get<std::string>().c_str());
		return def;
	};
	wipe(out.publicCode); wipe(out.privateCode);
	out.publicCode = sval(j, "public_code");
	out.privateCode = sval(j, "private_code");
	out.expiresIn = std::clamp(num("expires_in", 600), 1, 600);
	out.pollInterval = std::clamp(num("polling_interval_in_seconds", 5), 2, 30);
	if (out.publicCode.empty() || out.privateCode.empty()) {
		LOG("Code pair reply had no code");
		error = "Amazon did not return a code";
		return false;
	}
	LOG("Got a sign-in code (expires in %d s, poll every %d s)", out.expiresIn, out.pollInterval);
	return true;
}

static PollResult classifyRejection(long status, const json &j, const std::string &body, std::string &error) {
	const json &err = at(j, {"response", "error"}).is_null() ? at(j, {"error"}) : at(j, {"response", "error"});
	std::string code = err.is_string() ? err.get<std::string>() : sval(err, "code");
	std::string message = sval(err, "message");
	std::string text = lowerCopy(code + " " + message);
	LOG("Register poll: HTTP %ld", status);

	bool expired = text.find("expir") != std::string::npos;
	bool slow = text.find("slow") != std::string::npos || text.find("throttl") != std::string::npos;

	if (status == 401 && lowerCopy(code) == "unauthorized")
		return PollResult::Pending;
	if (expired)
		return PollResult::Expired;
	if (slow)
		return PollResult::SlowDown;
	if (client::looksLikeVersionRejection(status, body)) {
		LOG("Sign-in service rejected the registration profile (HTTP %ld, app %s %s)", status, kAppName,
		    client::kRegAppVersion);
		error = client::kSignInRejectedMessage;
		return PollResult::Denied;
	}
	if (status == 400 || status == 401 || status == 403) {
		error = "Amazon rejected the sign-in";
		return PollResult::Denied;
	}
	error = "Amazon returned HTTP " + std::to_string(status);
	return PollResult::Failed;
}

PollResult Auth::poll(const CodePair &pair, std::string &error) {
	if (!prepareStorage()) { error = "Credential cleanup failed; sign-in blocked"; return PollResult::Failed; }
	json reg = {{"domain", "Device"},
	            {"app_version", client::kRegAppVersion},
	            {"device_serial", mDeviceSerial},
	            {"device_type", kDeviceType},
	            {"device_name", "%FIRST_NAME%%FIRST_NAME_POSSESSIVE_STRING%%DUPE_STRATEGY_1ST%VitaLuna"},
	            {"os_version", client::kRegOsVersion},
	            {"software_version", client::kRegSoftwareVersion},
	            {"device_model", client::kRegDeviceModel},
	            {"app_name", kAppName}};
	json req = {{"requested_token_type", json::array({"bearer", "website_cookies"})},
	            {"cookies", {{"website_cookies", json::array()}, {"domain", mCfg.cookieDomain()}}},
	            {"registration_data", reg},
	            {"auth_data",
	             {{"code_pair", {{"public_code", pair.publicCode}, {"private_code", pair.privateCode}}},
	              {"use_global_authentication", "true"}}},
	            {"requested_extensions", json::array({"device_info"})}};
	WipeJsonOnExit wipeReq{req};
	std::string registrationBody = req.dump();
	WipeOnExit wipeRegistration{registrationBody};
	HttpResponse r = httpPost(mCfg.identityHost() + "/auth/register", identityHeaders(mCfg, true), registrationBody);
	WipeOnExit wipeResponse{r.body};

	if (r.status == 0 || r.status >= 500) {
		error = r.error.empty() ? "Amazon returned HTTP " + std::to_string(r.status) : r.error;
		return PollResult::Transient;
	}
	if (r.status == 429)
		return PollResult::SlowDown;

	json j = json::parse(r.body, nullptr, false);
	WipeJsonOnExit wipeTree{j};
	if (j.is_discarded())
		j = json::object();

	const json &success = at(j, {"response", "success"});
	if (r.ok() && success.is_object()) {
		std::string refresh = sval(at(success, {"tokens", "bearer"}), "refresh_token");
		WipeOnExit wipeRefresh{refresh};
		if (refresh.empty()) {
			LOG("Register reply had no refresh token");
			error = "Amazon approved the code but sent no sign-in";
			return PollResult::Failed;
		}
		wipe(mRefreshToken);
		mRefreshToken = std::move(refresh);
		for (auto &c : mCookies) wipe(c.value);
		mCookies = parseCookies(at(success, {"tokens", "website_cookies"}), mCfg.cookieDomain());
		LOG("Device registered with %u cookies", (unsigned)mCookies.size());
		if (mCookies.empty() && !refreshCookies()) {
			error = "Amazon approved the code but sent no session cookies";
			return PollResult::Failed;
		}
		if (!fetchLunaToken()) {
			error = "Signed in to Amazon, but Luna did not accept the session";
			return PollResult::Failed;
		}
		save();
        if (!mStorageReady) { clearMemory(); error = "Credential cleanup failed; sign-in blocked"; return PollResult::Failed; }
		return PollResult::Approved;
	}
	return classifyRejection(r.status, j, r.body, error);
}

}
