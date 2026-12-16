#pragma once

#include <string>
#include <atomic>
#include <utility>
#include <vector>
#include "account_security.h"

namespace vl {

struct Headers : std::vector<std::pair<std::string, std::string>> {
    using Base = std::vector<std::pair<std::string, std::string>>;
    using Base::Base;
    Headers() = default;
    Headers(const Headers &) = default;
    Headers(Headers &&) noexcept = default;
    Headers &operator=(const Headers &h) { if (this != &h) { eraseSecrets(); Base::operator=(h); } return *this; }
    Headers &operator=(Headers &&h) noexcept { if (this != &h) { eraseSecrets(); Base::operator=(std::move(h)); } return *this; }
    ~Headers() { eraseSecrets(); }
    void eraseSecrets() noexcept { for (auto &h : *this) wipe(h.second); }
};

struct HttpResponse {
	long status = 0;
	std::string body;
	std::string error;
    HttpResponse() = default;
    HttpResponse(long s, std::string b, std::string e) : status(s), body(std::move(b)), error(std::move(e)) { wipe(b); }
    HttpResponse(const HttpResponse &) = delete;
    HttpResponse &operator=(const HttpResponse &) = delete;
    HttpResponse(HttpResponse &&r) noexcept : status(r.status), body(std::move(r.body)), error(std::move(r.error)) {}
    HttpResponse &operator=(HttpResponse &&r) noexcept { if (this != &r) { wipe(body); status=r.status; body=std::move(r.body); error=std::move(r.error); } return *this; }
    ~HttpResponse() { wipe(body); }
	bool ok() const { return error.empty() && status >= 200 && status < 300; }
};

bool httpGlobalInit(const std::string &caBundlePath);
bool httpReady();
HttpResponse httpRequest(const std::string &method, const std::string &url, const Headers &headers,
                         const std::string &body = "", long timeoutSec = 20);

inline HttpResponse httpPost(const std::string &url, const Headers &headers, const std::string &body) {
	return httpRequest("POST", url, headers, body);
}

inline HttpResponse httpGet(const std::string &url, const Headers &headers = {}) {
	return httpRequest("GET", url, headers);
}

// Authenticated requests must match the compiled host-and-path policy.
// Redirects are not followed.
bool httpPolicyAllows(const std::string &method, const std::string &url, const Headers &headers, bool hasBody);
bool isTrustedAmazonUrl(const std::string &url, std::string *hostOut = nullptr);

// Timed, credential-free GET used to measure latency to Luna's server regions.
// Returns milliseconds, or -1. Only HTTPS hosts under amazonaws.com, a2z.com or amazon.com.
int httpProbeMs(const std::string &url, const std::string &origin, const std::atomic<bool> *cancel = nullptr);

HttpResponse httpArtwork(const std::string &url, const std::atomic<bool> &cancel);

std::string makeUuid();

}
