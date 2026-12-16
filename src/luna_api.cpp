#include "luna_api.h"
#include "client_identity.h"
#include "controller_profile.h"
#include "region_probe_policy.h"
#include "json_util.h"
#include "log.h"

#include <algorithm>
#include <functional>
#include <nlohmann/json.hpp>
#include <psp2/rtc.h>
#include <psp2/kernel/processmgr.h>
#include <set>

using json = nlohmann::json;

namespace vl {

static const char *kNorthAmericaProxy = "https://proxy-prod.tempo.digital.a2z.com";
static const char *kEuropeProxy = "https://proxy-prod.eu-west-1.tempo.digital.a2z.com";

static uint64_t epochMs() {
	SceRtcTick tick;
	sceRtcGetCurrentTickUtc(&tick);
	return (tick.tick - 62135596800000000ULL) / 1000ULL;
}

static std::string trimSlash(std::string s) {
	while (!s.empty() && s.back() == '/')
		s.pop_back();
	return s;
}

static std::string productIdIn(const std::string &s) {
	static const char *prefixes[] = {"amzn1.adg.product.", "amzn1.luna.product."};
	for (const char *p : prefixes) {
		size_t pos = s.find(p);
		if (pos == std::string::npos)
			continue;
		size_t end = pos;
		while (end < s.size() && (isalnum((unsigned char)s[end]) || s[end] == '.' || s[end] == '-' || s[end] == '_'))
			end++;
		return s.substr(pos, end - pos);
	}
	return "";
}

static void walk(const json &j, const std::function<void(const json &)> &fn) {
	fn(j);
	if (j.is_object() || j.is_array())
		for (const auto &v : j)
			walk(v, fn);
}

static json embedded(const json &node, const char *key) {
	if (!node.is_object())
		return json();
	auto it = node.find(key);
	if (it == node.end())
		return json();
	if (it->is_object())
		return *it;
	if (it->is_string()) {
		json p = json::parse(it->get<std::string>(), nullptr, false);
		if (!p.is_discarded())
			return p;
	}
	return json();
}

static json clientContext() {
	const client::Identity &id = client::identity();
	json browser = {{"browserClientRole", "browser"}, {"browserType", client::kBrowserName},
	                {"browserVersion", id.browserVersion}, {"deviceModel", client::kOsName},
	                {"deviceType", client::kOsName}, {"osName", client::kOsName},
	                {"osVersion", client::kOsVersion}};
	return {{"browserMetadata", browser}, {"refMarker", nullptr}, {"referrer", nullptr}};
}

LunaApi::LunaApi(const Config &cfg, Auth &auth) : mCfg(cfg), mAuth(auth) {
	mBase = cfg.defaultApiBase();
	if (!cfg.apiBase.empty()) {
		std::string base = trimSlash(cfg.apiBase);
		if (base == kNorthAmericaProxy || base == kEuropeProxy)
			mBase = base;
		else
			LOG("Unrecognised api_base ignored");
	}
	mOrigin = cfg.lunaOrigin();
	mMarketplace = cfg.regionInfo().marketplaceId;
	mSessionId = makeUuid();
}

LunaApi::~LunaApi() { wipe(mProfileToken); wipe(mTdi); wipe(mSessionId); }

Headers LunaApi::headers() const {
	const Region &r = mCfg.regionInfo();
	Headers h = {
	    {"Content-Type", "text/plain;charset=UTF-8"},
	    {"Accept", "*/*"},
	    {"Origin", mOrigin},
	    {"Referer", mOrigin + "/"},
	    {"User-Agent", client::identity().browserUserAgent()},
	    {"x-amz-client-version", "-"},
	    {"x-amz-country-of-residence", r.country},
	    {"x-amz-device-serial-number", mAuth.deviceSerial()},
	    {"x-amz-device-type", "browser"},
	    {"x-amz-locale", r.locale},
	    {"x-amz-marketplace-id", mMarketplace},
	    {"x-amz-platform", "web"},
	    {"x-amz-react-version", client::identity().reactVersion},
	    {"x-amz-session-id", mSessionId},
	    {"x-amz-tdi", mTdi},
	    {"x-amz-timezone", r.timezone},
	    {"x-amzn-requestid", makeUuid()},
	};
	if (!mAuth.accessToken().empty())
		h.push_back({"x-amz-access-token", mAuth.accessToken()});
	if (!mProfileToken.empty())
		h.push_back({"x-amz-profile-token", mProfileToken});
	return h;
}

std::string LunaApi::call(const std::string &operation, const std::string &body, long *status) {
	if (!mAuth.ensureFresh()) { if (status) *status = 401; return {}; }
	HttpResponse r = httpPost(mBase + "/" + operation, headers(), body);
	if ((r.status == 401 || r.status == 403) && mAuth.forceRefresh()) {
		LOG("Retrying %s with a renewed session", operation.c_str());
		r = httpPost(mBase + "/" + operation, headers(), body);
	}
	if (status)
		*status = r.status;
	if (!r.ok()) {
		logBlock(("Luna " + operation + " failed, HTTP " + std::to_string(r.status)).c_str(), r.body, 800);
		if (client::looksLikeVersionRejection(r.status, r.body) && !mClientRejected.exchange(true)) {
			const client::Identity &id = client::identity();
			LOG("Luna appears to reject the client identity on %s: Chrome %s, Luna web %s (values from %s). "
			    "Compare with the current Luna web client and set client_browser_version / "
			    "client_react_version in config.ini.",
			    operation.c_str(), id.browserVersion.c_str(), id.reactVersion.c_str(), client::kVerified);
		}
	}
	if (r.ok())
		mClientRejected = false;
	return r.ok() ? std::move(r.body) : std::string{};
}

std::string LunaApi::getPage(const std::string &pageType, const std::string &pageId, bool release, long *status) {
	json ctx = {{"pageId", pageId}, {"pageType", pageType}};
	if (release)
		ctx["productStage"] = "Release";
	json req = {{"timeout", 10000},
	            {"featureScheme", client::kFeatureScheme},
	            {"clientContext", clientContext()},
	            {"inputContext", controllerInputContext(mCfg.advertiseDualShock && !mDualShockRejected)},
	            {"dynamicFeatures", json::array()},
	            {"pageContext", ctx}};
	long result = 0;
	const bool experimental = mCfg.advertiseDualShock && !mDualShockRejected;
	if (experimental) LOG("Requesting experimental DualShock 4 controller metadata");
	std::string page = call("getPage", req.dump(), &result);
	if (experimental && controllerProfileRejected(result)) {
		mDualShockRejected = true;
		LOG("DualShock metadata rejected (HTTP %ld); using standard metadata for this run", result);
		req["inputContext"] = controllerInputContext(false);
		page = call("getPage", req.dump(), &result);
	}
	if (status) *status = result;
	return page;
}

bool LunaApi::init(std::string &error) {
	if (mSessionId.empty()) mSessionId = makeUuid();
	if (mSessionId.empty() || mAuth.deviceSerial().empty()) { error = "Session identity unavailable; restart VitaLuna"; return false; }
	if (!mAuth.ensureFresh()) {
		error = mAuth.hasTokens() ? "Luna did not accept your Amazon session. Try again in a moment."
		                          : "Your Amazon sign-in has expired. Hold Select to sign in again.";
		return false;
	}
	const std::string req = "{\"stageOverride\":\"Prod\"}";
	long status = 0;
	std::string body = call("getAppConfig", req, &status);
	WipeOnExit wipeBody{body};
	if (body.empty() && status != 0) {
		std::string primary = mBase;
		mBase = primary == kNorthAmericaProxy ? kEuropeProxy : kNorthAmericaProxy;
		LOG("getAppConfig refused, trying the other Luna endpoint");
		wipe(body);
		body = call("getAppConfig", req, &status);
		if (body.empty())
			mBase = primary;
	}
	json j = json::parse(body, nullptr, false);
	WipeJsonOnExit wipeTree{j};
	if (body.empty() || j.is_discarded() || !j.is_object()) {
		error = "Could not load Luna's configuration (HTTP " + std::to_string(status) + ")";
		return false;
	}

	const json endpoints = j.contains("endpoints") ? j["endpoints"] : json();
	std::string proxy = trimSlash(sval(endpoints, "clientProxy"));
	std::string host;
	if (mCfg.useAppConfigProxy && !proxy.empty()) {
		if (proxy == kNorthAmericaProxy || proxy == kEuropeProxy) {
			mBase = proxy;
			LOG("Using Luna endpoint %s", proxy.c_str());
		} else {
			LOG("Ignored unrecognised endpoint from app config");
		}
	}
	std::string origin = trimSlash(sval(endpoints, "horizonte"));
	if (!origin.empty() && isTrustedAmazonUrl(origin + "/token", &host) && host.rfind("luna.amazon.", 0) == 0)
		mOrigin = origin;

	mRegions.clear();
	mRegionsMeasuredUs = 0;
	if (endpoints.contains("supportedRegions") && endpoints["supportedRegions"].is_array()) {
		for (const auto &item : endpoints["supportedRegions"]) {
			LunaRegion r;
			r.region = sval(item, "region");
			r.endpoint = sval(item, "endpoint");
			r.endpointUrl = sval(item, "endpointUrl");
			if (!r.region.empty() && !r.endpointUrl.empty())
				mRegions.push_back(r);
		}
	}
	std::string marketplace = sval(j, "marketplaceId");
	if (!marketplace.empty())
		mMarketplace = marketplace;
	wipe(mTdi);
	mTdi = sval(j, "tdi");
	const json profile = j.contains("profilePageContext") ? j["profilePageContext"] : json();
	mProfilePageId = sval(profile, "pageId");
	mProfilePageType = sval(profile, "pageType", "player_selection");

	mFeatures.clear();
	if (j.contains("features") && j["features"].is_object()) {
		for (auto it = j["features"].begin(); it != j["features"].end(); ++it) {
			const json &f = it.value();
			if (f.is_object() && f.contains("forwardToProtocol") && f["forwardToProtocol"].is_boolean() &&
			    f["forwardToProtocol"].get<bool>() && f.contains("value") && f["value"].is_string())
				mFeatures.emplace_back(it.key(), f["value"].get<std::string>());
		}
	}
	LOG("App config: %u regions, %u protocol features, tdi %s", (unsigned)mRegions.size(),
	    (unsigned)mFeatures.size(), mTdi.empty() ? "missing" : "present");

	selectProfile();
	return true;
}

void LunaApi::selectProfile() {
	std::string profileId;
	if (!mProfilePageId.empty()) {
		std::string body = getPage(mProfilePageType, mProfilePageId, false);
		json page = json::parse(body, nullptr, false);
		if (!page.is_discarded()) {
			walk(page, [&](const json &node) {
				if (!profileId.empty() || !node.is_object())
					return;
				for (const char *k : {"profileId", "playerProfileId"}) {
					std::string v = sval(node, k);
					if (!v.empty()) {
						profileId = v;
						return;
					}
				}
				for (const char *k : {"presentationData", "payload"}) {
					json inner = embedded(node, k);
					for (const char *f : {"profileId", "playerProfileId"}) {
						std::string v = sval(inner, f);
						if (!v.empty() && profileId.empty())
							profileId = v;
					}
				}
			});
		}
	}
	if (profileId.empty()) {
		LOG("No Luna profile found, continuing without one");
		return;
	}
	json req = {{"profileId", profileId}};
	json r = json::parse(call("player/playerLogin", req.dump()), nullptr, false);
	wipe(mProfileToken);
	WipeJsonOnExit wipeProfile{r};
	mProfileToken = r.is_discarded() ? "" : sval(r, "token");
	LOG("Luna profile %s", mProfileToken.empty() ? "login returned no token" : "selected");
}

void LunaApi::collectGames(const std::string &pageJson, const std::string &section, std::vector<Game> &out) {
	json root = json::parse(pageJson, nullptr, false);
	if (root.is_discarded())
		return;
	std::set<std::string> seen;
	for (const auto &g : out)
		seen.insert(g.id);
	walk(root, [&](const json &node) {
		if (!node.is_object())
			return;
		json pdata = embedded(node, "presentationData");
		if (!pdata.is_object())
			return;
		std::string title;
		for (const char *k : {"title", "gameTitle", "productTitle", "name"}) {
			title = sval(pdata, k);
			if (!title.empty())
				break;
		}
		if (title.empty())
			return;
		std::string id = sval(pdata, "gameId");
		if (id.empty())
			id = sval(pdata, "productId");
		if (id.empty() && node.contains("actions"))
			id = productIdIn(node["actions"].dump());
		if (id.empty())
			id = productIdIn(sval(node, "id"));
		if (id.empty()) return;
        auto art = gameArtwork(pdata);
        std::string desc;for(const char *key:{"shortDescription","description","gameDescription"}){desc=sval(pdata,key);if(!desc.empty())break;}
        if(desc.size()>512)desc.clear();for(char &c:desc)if(static_cast<unsigned char>(c)<32)c=' ';
        if (seen.count(id)) { if (!art.empty()) for (auto &g : out) if (g.id == id && g.artwork.empty()) {g.artwork = art; break;} return; }
		seen.insert(id);
		out.push_back({id, title, section, art, desc});
	});
}

std::vector<Game> LunaApi::fetchGames(std::string &error) {
	std::vector<Game> games;
	const std::pair<const char *, const char *> pages[] = {
	    {"landing_library", "Library"},
	    {"landing_home", "Home"},
	};
	for (const auto &p : pages) {
		long status = 0;
		std::string body = getPage(p.first, "default", false, &status);
		if (body.empty()) {
			if (status == 401 || status == 403)
				error = "Amazon rejected the sign-in (HTTP " + std::to_string(status) + ")";
			continue;
		}
		size_t before = games.size();
		collectGames(body, p.second, games);
		LOG("Page %s: %u games", p.first, (unsigned)(games.size() - before));
		if (games.size() == before)
			logBlock("Page with no games", body, 3000);
	}
	if (games.empty() && error.empty())
		error = "No games found. Check the log in ux0:data/VitaLuna";
	return games;
}

bool LunaApi::resolveLaunch(const std::string &gameId, LaunchInfo &out, std::string &error) {
	out = LaunchInfo{};
	out.gameId = gameId;
	std::string body = getPage("game_detail", gameId, true);
	if (body.empty()) {
		error = "Could not load the game page";
		return false;
	}
	json root = json::parse(body, nullptr, false);
	if (root.is_discarded()) {
		error = "Unreadable game page";
		return false;
	}

	std::string buttonText;
	std::vector<std::string> targets;
	walk(root, [&](const json &node) {
		if (!node.is_object())
			return;
		if (sval(node, "type") == "PRODUCT_DETAIL_PRIMARY_BUTTON" && buttonText.empty())
			buttonText = sval(embedded(node, "presentationData"), "primaryText");
		if (!out.playToken.empty())
			return;
		std::string target = sval(node, "target");
		if (!target.empty())
			targets.push_back(target);
		json payload = embedded(node, "payload");
		std::string token = sval(payload, "playToken");
		if (token.empty())
			return;
		out.playToken = token;
		std::string id = sval(payload, "gameId");
		if (!id.empty())
			out.gameId = id;
		out.productStage = sval(payload, "productStage", "Release");
		LOG("Launch action found");
	});

	if (out.playToken.empty()) {
		LOG("No launch action found");
		logBlock("game_detail", body, 20000);
		if (!buttonText.empty() && buttonText != "Play")
			error = "Luna shows \"" + buttonText + "\" for this game on VitaLuna";
		else
			error = "This game cannot be started from your account";
		return false;
	}
	return true;
}

void LunaApi::measureRegions(const std::atomic<bool> *cancel) {
	if (!mCfg.measureRegions || mRegions.empty())
		return;
	const uint64_t now = sceKernelGetProcessTimeWide();
	if (regionCacheFresh(now,mRegionsMeasuredUs)) {
		LOG("Using cached regional latencies");
		return;
	}
	const auto latencies=probeRegions(mRegions.size(),cancel,[&](size_t i){
		return httpProbeMs(mRegions[i].endpointUrl + "?timestamp=" + std::to_string(epochMs()), mOrigin,cancel);
	});
	if(cancel && cancel->load())return; // no partial cache publication
	unsigned successes=0;
	for(size_t i=0;i<mRegions.size();++i){mRegions[i].latencyMs=latencies[i];if(latencies[i]>=0)++successes;LOG("Regional probe: %d ms",latencies[i]);}
	LOG("Regional probe batch: %u/%u successful, %u workers max, %llu ms",successes,unsigned(mRegions.size()),unsigned(kRegionProbeWorkers),(unsigned long long)((sceKernelGetProcessTimeWide()-now)/1000));
	std::stable_sort(mRegions.begin(), mRegions.end(), [](const LunaRegion &a, const LunaRegion &b) {
		if ((a.latencyMs < 0) != (b.latencyMs < 0))
			return a.latencyMs >= 0;
		return a.latencyMs < b.latencyMs;
	});
	if (!mRegions.empty() && mRegions.front().latencyMs >= 0)
		mRegionsMeasuredUs = sceKernelGetProcessTimeWide();
}

bool LunaApi::createSession(const LaunchInfo &launch, const std::string &sdpOffer, GameSession &out,
                            std::string &error) {
	json features = json::array();
	for (const auto &f : mFeatures)
		features.push_back({{"name", f.first}, {"value", f.second}});
	json ctx = clientContext();
	json signaling = {{"type", "offer"},
	                  {"sdp", sdpOffer},
	                  {"extras",
	                   {{"features", features},
	                    {"clientContext", ctx["browserMetadata"]},
	                    {"requestedChannels", json::array({"display", "input", "audio", "control"})}}}};
	json latencies = json::array();
	for (const auto &r : mRegions)
		if (r.latencyMs >= 0)
			latencies.push_back({{"endpoint", r.endpoint},
			                     {"endpointUrl", r.endpointUrl},
			                     {"region", r.region},
			                     {"latencyMs", r.latencyMs}});
	json preferences = json::array();
	if (!mRegions.empty() && mRegions.front().latencyMs >= 0)
		preferences.push_back({{"region", mRegions.front().region}});

	json req = {{"timeout", 10000},
	            {"gameId", launch.gameId},
	            {"playToken", launch.playToken},
	            {"productStage", launch.productStage},
	            {"signalingRequest", signaling.dump()},
	            {"regionLatencies", latencies},
	            {"regionPreferences", preferences},
	            {"transferRequest", false},
	            {"revokeProfileActivityRequest", false},
	            {"clientFeatures", {{"dataUsage", "STANDARD"}, {"routing", json::array({"TURN"})}}},
	            {"clientContext", ctx}};
	LOG("Creating session: %u features, %u region latencies, profile %s", (unsigned)features.size(),
	    (unsigned)latencies.size(), mProfileToken.empty() ? "none" : "present");
	long status = 0;
	WipeJsonOnExit wipeReq{req};
	WipeJsonOnExit wipeSignaling{signaling};
	std::string payload = req.dump();
	WipeOnExit wipePayload{payload};
	std::string body = call("createGameSessionJob", payload, &status);
	WipeOnExit wipeBody{body};
	json j = json::parse(body, nullptr, false);
	WipeJsonOnExit wipeTree{j};
	if (body.empty() || j.is_discarded()) {
		error = "Amazon refused to start the game (HTTP " + std::to_string(status) + ")";
		return false;
	}
	logBlock("createGameSessionJob", body, 1500);
	out = GameSession{};
	out.jobId = sval(j, "gameSessionJobId");
	if (out.jobId.empty()) {
		error = "Amazon did not create a session";
		return false;
	}
	return true;
}

JobState LunaApi::pollSession(GameSession &s, std::string &error) {
	json req = {{"gameSessionJobId", s.jobId}};
	WipeJsonOnExit wipeReq{req};
	std::string payload = req.dump();
	WipeOnExit wipePayload{payload};
	long httpStatus = 0;
	std::string body = call("getGameSessionJob", payload, &httpStatus);
	if (httpStatus == 401 || httpStatus == 403 || httpStatus == 404 || httpStatus == 410) {
		error = "Luna session request is no longer available (HTTP " + std::to_string(httpStatus) + "). Launch again.";
		return JobState::Failed;
	}
	WipeOnExit wipeBody{body};
	json j = json::parse(body, nullptr, false);
	WipeJsonOnExit wipeTree{j};
	if (body.empty() || j.is_discarded())
		return JobState::Waiting;
	std::string status = sval(j, "status");
	s.retryAfterMs = int(ival(j, "retryAfterMs"));
	s.positionInLine = j.contains("positionInLine") && j["positionInLine"].is_number()
	                       ? j["positionInLine"].get<int>()
	                       : -1;
	const json gs = j.contains("gameSession") ? j["gameSession"] : json();
	if (gs.is_object()) {
		s.sessionId = sval(gs, "sessionId");
		s.region = sval(gs, "region");
		json answer = embedded(gs, "signalingResponse");
		s.sdpAnswer = sval(answer, "sdp");
	}
	if (status == "COMPLETED_SUCCEEDED" && !s.sdpAnswer.empty()) {
		logBlock("Session ready", body, 6000);
		return JobState::Ready;
	}
	if (status.find("FAIL") != std::string::npos || status.find("CANCEL") != std::string::npos ||
	    status == "COMPLETED_SUCCEEDED") {
		logBlock("Session failed", body, 2000);
		std::string reason = sval(j, "failureReason");
		if (reason.empty())
			reason = sval(j, "errorCode");
		if (reason.empty())
			reason = sval(j, "message");
		if (body.find("ENTITLEMENT") != std::string::npos || body.find("SUBSCRIPTION") != std::string::npos)
			error = "Your Luna plan does not include this game";
		else if (body.find("CONCURRENT") != std::string::npos)
			error = "Luna is already streaming on another device";
		else if (body.find("CAPACITY") != std::string::npos)
			error = "Luna servers are busy, try again shortly";
		else
			error = "Amazon could not start the game" + (reason.empty() ? std::string() : " (" + reason + ")");
		return JobState::Failed;
	}
	LOG("Session job pending (queue position %d)", s.positionInLine);
	return JobState::Waiting;
}

// Matches the Luna web client: {timeout, sessionIds, terminationReason}, where the
// reason is OVERLAY_EXIT when the player quits and UNKNOWN for any other ending.
void LunaApi::cancelSession(const GameSession &s, bool userExit) {
	if (!s.sessionId.empty()) {
		json req = {{"timeout", 10000},
		            {"sessionIds", json::array({s.sessionId})},
		            {"terminationReason", userExit ? "OVERLAY_EXIT" : "UNKNOWN"}};
		WipeJsonOnExit wipeReq{req};
		long status = 0;
		call("terminateGameSession", req.dump(), &status);
		LOG("Session termination (%s) HTTP %ld", userExit ? "player exit" : "other", status);
		return; // Job is already complete; do not cancel it as well.
	}
	if (!s.jobId.empty()) {
		json req = {{"gameSessionJobId", s.jobId}};
		WipeJsonOnExit wipeReq{req};
		std::string payload=req.dump(); WipeOnExit wipePayload{payload};
		long status=0; std::string body=call("cancelGameSessionJob",payload,&status); WipeOnExit wipeBody{body};
		LOG("Session job cancellation HTTP %ld (no automatic retry)",status);
	}
}

}
