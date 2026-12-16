#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "config.h"

namespace vl {

struct CodePair {
	std::string publicCode;
	std::string privateCode;
	int expiresIn = 600;
	int pollInterval = 5;
};

struct Cookie {
	std::string name;
	std::string value;
	std::string domain;
	std::string path = "/";
};

enum class PollResult { Pending, Approved, Denied, Expired, SlowDown, Transient, Failed };

// Signs in the way Luna's own website does: the Vita registers with Amazon as a device that
// receives website cookies, and the cookies are swapped for a Luna token at luna.amazon.*/token.
class Auth {
public:
	explicit Auth(const Config &cfg);

	~Auth();
	bool prepareStorage();
	bool loadStored();
	bool ensureFresh();
	bool forceRefresh();
	bool hasTokens() const { return !mRefreshToken.empty(); }
	bool signOut();
	bool setRememberLogin(bool enabled);

	bool requestCode(CodePair &out, std::string &error);
	PollResult poll(const CodePair &pair, std::string &error);

	const std::string &accessToken() const { return mLunaToken; }
	const std::string &deviceSerial() const { return mDeviceSerial; }

private:
	bool fetchLunaToken(long *status = nullptr);
	bool refreshCookies();
	std::string cookieHeader(const std::string &host) const;
	bool save();
	bool clear();
	void clearMemory();
	bool mStorageReady = false;
	bool mPersistenceReady = false;

	const Config &mCfg;
	std::string mDeviceSerial;
	std::string mRefreshToken;
	std::vector<Cookie> mCookies;
	std::string mLunaToken;
	uint64_t mLunaTokenAtUs = 0;
};

}
