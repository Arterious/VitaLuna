#pragma once

#include <atomic>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "auth.h"
#include "catalogue.h"
#include "config.h"
#include "http.h"

namespace vl {

struct LaunchInfo {
	std::string gameId;
	std::string playToken;
	std::string productStage = "Release";
};

struct GameSession {
	std::string jobId;
	std::string sessionId;
	std::string sdpAnswer;
	std::string region;
	int retryAfterMs = 0;
	int positionInLine = -1;
};

struct LunaRegion {
	std::string region;
	std::string endpoint;
	std::string endpointUrl;
	int latencyMs = -1;
};

enum class JobState { Waiting, Ready, Failed };

class LunaApi {
public:
	LunaApi(const Config &cfg, Auth &auth);
	~LunaApi();

	bool init(std::string &error);
	// Set once any Luna call fails in a way that looks like a client version rejection.
	bool clientRejected() const { return mClientRejected; }
	std::vector<Game> fetchGames(std::string &error);
	bool resolveLaunch(const std::string &gameId, LaunchInfo &out, std::string &error);
	void measureRegions(const std::atomic<bool> *cancel = nullptr);
	bool createSession(const LaunchInfo &launch, const std::string &sdpOffer, GameSession &out,
	                   std::string &error);
	JobState pollSession(GameSession &session, std::string &error);
	void cancelSession(const GameSession &session, bool userExit = false);

private:
	std::atomic<bool> mClientRejected{false};
	Headers headers() const;
	std::string call(const std::string &operation, const std::string &body, long *status = nullptr);
	std::string getPage(const std::string &pageType, const std::string &pageId, bool release, long *status = nullptr);
	void selectProfile();
	void collectGames(const std::string &pageJson, const std::string &section, std::vector<Game> &out);

	const Config &mCfg;
	Auth &mAuth;
	std::string mBase;
	std::string mOrigin;
	std::string mMarketplace;
	std::string mTdi;
	std::string mSessionId;
	std::string mProfilePageId;
	std::string mProfilePageType = "player_selection";
	std::string mProfileToken;
	std::vector<std::pair<std::string, std::string>> mFeatures;
	std::vector<LunaRegion> mRegions;
	uint64_t mRegionsMeasuredUs = 0;
	bool mDualShockRejected = false;
};

}
