#include "http.h"
#include "client_identity.h"
#include "catalogue.h"
#include "log.h"
#include "account_security.h"

#include <cctype>
#include <cstdio>
#include <cstring>
#include <set>
#include <mbedtls/sha256.h>
#include "ca_bundle_hash.h"
#include <curl/curl.h>
#include <psp2/kernel/rng.h>

namespace vl {

static std::string gCaBundle;
static bool gTlsReady = false;

bool httpReady() { return gTlsReady; }
bool httpGlobalInit(const std::string &caBundlePath) {
    gTlsReady = false;
    gCaBundle.clear();
    FILE *f = fopen(caBundlePath.c_str(), "rb");
    if (!f) { LOG("Trusted CA bundle unavailable"); return false; }
    char buf[4096]; size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) != 0) {
        if (gCaBundle.size() + n > 1024 * 1024) { fclose(f); gCaBundle.clear(); return false; }
        gCaBundle.append(buf, n);
    }
    bool ok = !ferror(f); fclose(f);
    unsigned char hash[32]{};
    mbedtls_sha256_context ctx;
    mbedtls_sha256_init(&ctx);
    int rc = mbedtls_sha256_starts(&ctx, 0);
    if (!rc) rc = mbedtls_sha256_update(&ctx, reinterpret_cast<const unsigned char *>(gCaBundle.data()), gCaBundle.size());
    if (!rc) rc = mbedtls_sha256_finish(&ctx, hash);
    mbedtls_sha256_free(&ctx);
    if (!ok || rc || gCaBundle.size() != kCaBundleSize || memcmp(hash, kCaBundleSha256, sizeof(hash)) != 0) {
        LOG("Trusted CA bundle integrity check failed"); gCaBundle.clear(); return false;
    }
    if (curl_global_init(CURL_GLOBAL_ALL) != CURLE_OK) { gCaBundle.clear(); return false; }
    gTlsReady = true;
    LOG("Verified packaged CA bundle; curl %s", curl_version()); return true;
}

static const size_t kMaxBody = 16 * 1024 * 1024;
static size_t writeBody(char *ptr, size_t size, size_t nmemb, void *user) {
    auto *out = static_cast<std::string *>(user);
    if (size && nmemb > (kMaxBody - out->size()) / size) return 0;
    try { out->append(ptr, size * nmemb); } catch (...) { return 0; }
    return size * nmemb;
}
static bool endsWith(const std::string &s, const std::string &suffix) {
    return s.size() >= suffix.size() && s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0;
}
struct ParsedUrl { std::string host, path; bool query = false; };
static bool parseHttps(const std::string &url, ParsedUrl &out) {
    if (url.empty() || url.size() > 4096 || url.compare(0, 8, "https://") != 0) return false;
    for (unsigned char c : url) if (c <= 32 || c >= 127 || c == '\\' || c == '#') return false;
    CURLU *u = curl_url(); if (!u) return false;
    char *scheme = nullptr, *host = nullptr, *port = nullptr, *path = nullptr, *query = nullptr;
    bool ok = curl_url_set(u, CURLUPART_URL, url.c_str(), CURLU_DISALLOW_USER | CURLU_PATH_AS_IS) == CURLUE_OK &&
              curl_url_get(u, CURLUPART_SCHEME, &scheme, 0) == CURLUE_OK &&
              curl_url_get(u, CURLUPART_HOST, &host, 0) == CURLUE_OK &&
              curl_url_get(u, CURLUPART_PATH, &path, 0) == CURLUE_OK;
    if (ok) {
        auto p = curl_url_get(u, CURLUPART_PORT, &port, CURLU_NO_DEFAULT_PORT);
        ok = std::string(scheme) == "https" && p == CURLUE_NO_PORT;
        out.host = host; out.path = path;
        for (auto &c : out.host) c = char(tolower((unsigned char)c));
        out.query = curl_url_get(u, CURLUPART_QUERY, &query, 0) == CURLUE_OK || url.find('?') != std::string::npos;
    }
    curl_free(scheme); curl_free(host); curl_free(port); curl_free(path); curl_free(query); curl_url_cleanup(u);
    return ok;
}
enum class Endpoint { Invalid, Identity, Exchange, Luna, Tempo };
static Endpoint endpoint(const ParsedUrl &u) {
    if (u.query) return Endpoint::Invalid;
    static const char *const domains[] = {"com", "co.uk", "ca", "de", "fr", "it", "es"};
    for (const char *d : domains) {
        if (u.host == std::string("api.amazon.") + d) {
            if (u.path == "/auth/create/codepair" || u.path == "/auth/register" || u.path == "/auth/token" || u.path == "/auth/deregister") return Endpoint::Identity;
        }
        if (u.host == std::string("www.amazon.") + d && u.path == "/ap/exchangetoken/cookies") return Endpoint::Exchange;
        if (u.host == std::string("luna.amazon.") + d && u.path == "/token") return Endpoint::Luna;
    }
    if (u.host == "proxy-prod.tempo.digital.a2z.com" || u.host == "proxy-prod.eu-west-1.tempo.digital.a2z.com") {
        for (const char *p : {"/getAppConfig", "/getPage", "/player/playerLogin", "/createGameSessionJob", "/getGameSessionJob", "/terminateGameSession", "/cancelGameSessionJob"})
            if (u.path == p) return Endpoint::Tempo;
    }
    return Endpoint::Invalid;
}
bool isTrustedAmazonUrl(const std::string &url, std::string *hostOut) {
    ParsedUrl u;
    if (!parseHttps(url, u) || endpoint(u) == Endpoint::Invalid) return false;
    if (hostOut) *hostOut = u.host;
    return true;
}
static bool validHeaders(const Headers &headers, const ParsedUrl &u) {
    Endpoint e = endpoint(u);
    std::set<std::string> seen;
    size_t total = 0;
    for (const auto &h : headers) {
        if (h.first.empty() || h.first.size() > 128 || h.second.size() > 65536 || total > 131072 - h.first.size() - h.second.size()) return false;
        total += h.first.size() + h.second.size();
        std::string name = h.first;
        for (auto &c : name) {
            unsigned char uc = c;
            if (!(isalnum(uc) || strchr("!#$%&'*+-.^_`|~", uc)) || uc == 0) return false;
            c = char(tolower(uc));
        }
        for (unsigned char c : h.second) if (c < 32 || c == 127) return false;
        if (!seen.insert(name).second) return false;
        if (name == "accept" || name == "content-type" || name == "user-agent") continue;
        if (e == Endpoint::Identity || e == Endpoint::Exchange) {
            if (name == "accept-language" || name == "x-amzn-identity-auth-domain") continue;
            if (name == "authorization" && e == Endpoint::Identity && u.path == "/auth/deregister") continue;
        } else if (e == Endpoint::Luna) {
            if (name == "cookie" || name == "referer") continue;
        } else if (e == Endpoint::Tempo) {
            static const std::set<std::string> allowed = {
                "origin", "referer", "x-amz-client-version", "x-amz-country-of-residence",
                "x-amz-device-serial-number", "x-amz-device-type", "x-amz-locale", "x-amz-marketplace-id",
                "x-amz-platform", "x-amz-react-version", "x-amz-session-id", "x-amz-tdi", "x-amz-timezone",
                "x-amzn-requestid", "x-amz-access-token", "x-amz-profile-token"};
            if (allowed.count(name) && (name != "x-amzn-requestid" || !h.second.empty())) continue;
        }
        return false;
    }
    return true;
}
static bool setTlsOptions(CURL *curl) {
    if (!gTlsReady) return false;
    // Pass the exact verified bytes to curl, not a path that can be swapped after hashing.
    curl_blob ca{const_cast<char *>(gCaBundle.data()), gCaBundle.size(), CURL_BLOB_NOCOPY};
    return curl_easy_setopt(curl, CURLOPT_CAINFO_BLOB, &ca) == CURLE_OK &&
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L) == CURLE_OK &&
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L) == CURLE_OK &&
        curl_easy_setopt(curl, CURLOPT_SSLVERSION, (long)CURL_SSLVERSION_TLSv1_2) == CURLE_OK &&
        curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "https") == CURLE_OK &&
        curl_easy_setopt(curl, CURLOPT_PROXY, "") == CURLE_OK &&
        curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 0L) == CURLE_OK;
}
static void freeHeaders(curl_slist *list) {
    for (auto *p = list; p; p = p->next) if (p->data) mbedtls_platform_zeroize(p->data, strlen(p->data));
    curl_slist_free_all(list);
}

bool httpPolicyAllows(const std::string &method, const std::string &url, const Headers &headers, bool hasBody) {
    ParsedUrl parsed;
    if (!parseHttps(url, parsed) || endpoint(parsed) == Endpoint::Invalid || !validHeaders(headers, parsed)) return false;
    return endpoint(parsed) == Endpoint::Luna ? method == "GET" && !hasBody : method == "POST";
}

HttpResponse httpRequest(const std::string &method, const std::string &url, const Headers &headers,
                         const std::string &body, long timeoutSec) {
	HttpResponse resp;
    ParsedUrl parsed;
    if (!httpPolicyAllows(method, url, headers, !body.empty()) || !parseHttps(url, parsed)) {
        resp.error = "Blocked request outside the allowed endpoint policy";
        LOG("Blocked request outside endpoint policy"); return resp;
    }
    if (!gTlsReady) { resp.error = "Trusted CA bundle unavailable"; return resp; }
    const std::string &host = parsed.host;

	CURL *curl = curl_easy_init();
	if (!curl) {
		resp.error = "curl init failed";
		return resp;
	}

	struct curl_slist *list = nullptr;
    for (const auto &h : headers) {
        std::string line = h.first + ": " + h.second;
        WipeOnExit wipeLine{line};
        auto *next = curl_slist_append(list, line.c_str());
        if (!next) { freeHeaders(list); curl_easy_cleanup(curl); resp.error = "Header allocation failed"; return resp; }
        list = next;
    }

	std::string currentUrl = url;
	std::string currentMethod = method;
	bool sendBody = method == "POST" || (method != "GET" && !body.empty());

	do {
		wipe(resp.body);
		resp.status = 0;
		resp.error.clear();
		char errbuf[CURL_ERROR_SIZE] = {0};

		curl_easy_reset(curl);
		curl_easy_setopt(curl, CURLOPT_URL, currentUrl.c_str());
		curl_easy_setopt(curl, CURLOPT_HTTPHEADER, list);
		curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, writeBody);
		curl_easy_setopt(curl, CURLOPT_WRITEDATA, &resp.body);
		curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, errbuf);
		curl_easy_setopt(curl, CURLOPT_TIMEOUT, timeoutSec);
		curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 10L);
		curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 0L);
		curl_easy_setopt(curl, CURLOPT_PROXY, "");
		curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "https");
		curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS_STR, "https");
		curl_easy_setopt(curl, CURLOPT_SSLVERSION, (long)CURL_SSLVERSION_TLSv1_2);
		curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
		curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
		curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
		curl_easy_setopt(curl, CURLOPT_ACCEPT_ENCODING, "");
		const std::string userAgent = client::identity().browserUserAgent();
		curl_easy_setopt(curl, CURLOPT_USERAGENT, userAgent.c_str());
        if (!setTlsOptions(curl)) { resp.error = "Required TLS security options unavailable"; break; }

		if (sendBody) {
			curl_easy_setopt(curl, CURLOPT_POSTFIELDS, body.c_str());
			curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, (long)body.size());
			if (currentMethod != "POST")
				curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, currentMethod.c_str());
		} else {
			curl_easy_setopt(curl, CURLOPT_HTTPGET, 1L);
			if (currentMethod != "GET")
				curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, currentMethod.c_str());
		}

		CURLcode rc = curl_easy_perform(curl);
		if (rc != CURLE_OK)
			resp.error = curl_easy_strerror(rc);
		curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &resp.status);
		LOG("HTTP %s %s -> %ld (curl %d, %u bytes)", currentMethod.c_str(), host.c_str(), resp.status,
		    (int)rc, (unsigned)resp.body.size());

		bool redirect = resp.status == 301 || resp.status == 302 || resp.status == 303 || resp.status == 307 ||
		                resp.status == 308;
		if (!redirect || rc != CURLE_OK)
			break;

        LOG("Refused redirect from authenticated endpoint");
        resp.error = "Authenticated redirect blocked"; wipe(resp.body); resp.status = 0;
        break;
    } while (false);
    curl_easy_cleanup(curl);
    freeHeaders(list);

	return resp;
}

static int probeProgress(void *user,curl_off_t,curl_off_t,curl_off_t,curl_off_t){return static_cast<const std::atomic<bool>*>(user)->load()?1:0;}
// Latency probes do not need to retain response bodies. Limit transfer size anyway.
static size_t probeWrite(char*,size_t size,size_t count,void* user){
 auto& total=*static_cast<size_t*>(user);constexpr size_t cap=64*1024;
 if(size && count>(cap-total)/size)return 0;
 size_t bytes=size*count;total+=bytes;return bytes;
}
int httpProbeMs(const std::string &url, const std::string &origin, const std::atomic<bool>* cancel) {
    if(cancel&&cancel->load())return -1;
    ParsedUrl u, o;
    if (!gTlsReady || !parseHttps(url, u) || !parseHttps(origin, o) || o.path != "/" || o.query ||
        !(endsWith(u.host, ".amazonaws.com") || endsWith(u.host, ".a2z.com") || endsWith(u.host, ".amazon.com"))) return -1;
    ParsedUrl originToken{o.host, "/token", false};
    if (endpoint(originToken) != Endpoint::Luna) return -1;

	CURL *curl = curl_easy_init();
	if (!curl)
		return -1;
	size_t sink=0;
	struct curl_slist *list = curl_slist_append(nullptr, ("Origin: " + origin).c_str());
    if (!list || !setTlsOptions(curl)) { freeHeaders(list); curl_easy_cleanup(curl); return -1; }
	curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
	curl_easy_setopt(curl, CURLOPT_HTTPHEADER, list);
	curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, probeWrite);
	curl_easy_setopt(curl, CURLOPT_WRITEDATA, &sink);
	curl_easy_setopt(curl, CURLOPT_TIMEOUT, 4L);
	curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 3L);
	curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 0L);
		curl_easy_setopt(curl, CURLOPT_PROXY, "");
	curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "https");
	curl_easy_setopt(curl, CURLOPT_SSLVERSION, (long)CURL_SSLVERSION_TLSv1_2);
	curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);

	if(cancel){curl_easy_setopt(curl,CURLOPT_NOPROGRESS,0L);curl_easy_setopt(curl,CURLOPT_XFERINFOFUNCTION,probeProgress);curl_easy_setopt(curl,CURLOPT_XFERINFODATA,cancel);}
	CURLcode rc = curl_easy_perform(curl);
	long status = 0;
	double total = 0;
	curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
	curl_easy_getinfo(curl, CURLINFO_TOTAL_TIME, &total);
	curl_easy_cleanup(curl);
	freeHeaders(list);
	if (rc != CURLE_OK || status != 200 || (cancel&&cancel->load()))
		return -1;
	return int(total * 1000.0);
}

static size_t artworkWrite(char *ptr,size_t size,size_t count,void *user){
 auto &out=*static_cast<std::string*>(user);constexpr size_t cap=2*1024*1024;
 if(size && count>(cap-out.size())/size)return 0;
 try {out.append(ptr,size*count);}catch(...){return 0;}return size*count;
}
static int artworkProgress(void *user,curl_off_t,curl_off_t,curl_off_t,curl_off_t){return static_cast<const std::atomic<bool>*>(user)->load()?1:0;}
HttpResponse httpArtwork(const std::string &url,const std::atomic<bool> &cancel){
 HttpResponse r;ParsedUrl parsed;
 if(cancel||!artworkUrlAllowed(url)||!parseHttps(url,parsed)||parsed.query||!gTlsReady){r.error="Artwork request blocked";return r;}
 CURL *c=curl_easy_init();if(!c){r.error="Artwork connection unavailable";return r;}
 if(!setTlsOptions(c)){curl_easy_cleanup(c);r.error="Artwork TLS unavailable";return r;}
 // Fresh handle, no cookies, authentication headers, proxy or redirects.
 curl_easy_setopt(c,CURLOPT_URL,url.c_str());curl_easy_setopt(c,CURLOPT_HTTPGET,1L);
 curl_easy_setopt(c,CURLOPT_NOSIGNAL,1L);curl_easy_setopt(c,CURLOPT_TIMEOUT,6L);curl_easy_setopt(c,CURLOPT_CONNECTTIMEOUT,3L);
 curl_easy_setopt(c,CURLOPT_WRITEFUNCTION,artworkWrite);curl_easy_setopt(c,CURLOPT_WRITEDATA,&r.body);
 curl_easy_setopt(c,CURLOPT_MAXFILESIZE_LARGE,(curl_off_t)(2*1024*1024));
 curl_easy_setopt(c,CURLOPT_NOPROGRESS,0L);curl_easy_setopt(c,CURLOPT_XFERINFOFUNCTION,artworkProgress);curl_easy_setopt(c,CURLOPT_XFERINFODATA,&cancel);
 auto rc=curl_easy_perform(c);curl_easy_getinfo(c,CURLINFO_RESPONSE_CODE,&r.status);curl_easy_cleanup(c);
 if(rc!=CURLE_OK||r.status!=200||cancel){r.error="Artwork unavailable";wipe(r.body);}return r;
}

std::string makeUuid() {
	unsigned char b[16];
	if (sceKernelGetRandomNumber(b, sizeof(b)) < 0) { LOG("Request UUID RNG failed"); return {}; }
	b[6] = (b[6] & 0x0f) | 0x40;
	b[8] = (b[8] & 0x3f) | 0x80;
	char out[37];
	snprintf(out, sizeof(out), "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x", b[0], b[1],
	         b[2], b[3], b[4], b[5], b[6], b[7], b[8], b[9], b[10], b[11], b[12], b[13], b[14], b[15]);
	return out;
}

}
