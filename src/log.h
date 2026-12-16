#pragma once

#include <string>

namespace vl {

void logInit(const std::string &path);
void logShutdown(); // drains and joins; call only after producers are stopped
void logSetVerbose(bool verbose);
bool logVerbose();
std::string redact(const std::string &text);
void logf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void logBlock(const char *tag, const std::string &text, size_t maxLen = 2048);

}

#define LOG(...) ::vl::logf(__VA_ARGS__)
