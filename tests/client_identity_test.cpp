#include "client_identity.h"
#include <cassert>
#include <cstdio>
#include <string>

using namespace vl::client;

int main() {
	// Built-in values stay exactly what shipped before v0.62
	std::string note = configureIdentity("", "");
	assert(identity().browserVersion == "141.0.0.0");
	assert(identity().reactVersion == "1.0.37245.0");
	assert(!identity().overridden);
	assert(identity().browserUserAgent() ==
	       "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/141.0.0.0 "
	       "Safari/537.36");
	assert(note.find("built in") != std::string::npos);

	// Version validation: dotted numbers only, nothing that could change a header or JSON value
	assert(validVersion("142.0.0.0") && validVersion("1.0.38000.0") && validVersion("4.60"));
	const char *bad[] = {"", "142", "142.", ".142", "142..0", "1.2.3.4.5", "142.0.0.0\r\nX-Evil: 1", "142 .0",
	                     "142.0.0.0\"", "abc.1", "1234567.0", "1.2.3.4567890", "142.0.0.0;"};
	for (const char *b : bad)
		assert(!validVersion(b));

	note = configureIdentity("142.0.0.0", "1.0.38000.0");
	assert(identity().browserVersion == "142.0.0.0" && identity().reactVersion == "1.0.38000.0");
	assert(identity().overridden && note.find("config.ini") != std::string::npos);
	assert(identity().browserUserAgent().find("Chrome/142.0.0.0 ") != std::string::npos);

	// Invalid overrides are ignored individually and reported
	note = configureIdentity("142.0.0.0\r\nX: y", "1.0.38000.0");
	assert(identity().browserVersion == "141.0.0.0" && identity().reactVersion == "1.0.38000.0");
	assert(note.find("invalid client_browser_version") != std::string::npos);
	configureIdentity("", "");

	// Rejection classifier
	assert(looksLikeVersionRejection(426, ""));
	assert(looksLikeVersionRejection(400, "{\"message\":\"Unsupported client\"}"));
	assert(looksLikeVersionRejection(403, "{\"code\":\"UnsupportedClientVersion\"}"));
	assert(looksLikeVersionRejection(412, "Please update the app"));
	assert(looksLikeVersionRejection(400, "{\"error\":{\"code\":\"MinimumVersion\"}}"));
	// Ordinary failures must not be mistaken for version problems
	assert(!looksLikeVersionRejection(400, "{\"message\":\"Invalid request\"}"));
	assert(!looksLikeVersionRejection(403, "{\"message\":\"Forbidden\"}"));
	assert(!looksLikeVersionRejection(401, "client version"));
	assert(!looksLikeVersionRejection(500, "Please update"));
	assert(!looksLikeVersionRejection(200, "unsupported client"));
	assert(!looksLikeVersionRejection(400, "{\"version\":\"2\"}"));
	// Only the first 4 KiB is inspected
	assert(!looksLikeVersionRejection(400, std::string(5000, ' ') + "unsupported client"));
	std::puts("PASS: client identity defaults, override validation and version rejection classifier");
	return 0;
}
