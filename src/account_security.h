#pragma once
#include <cerrno>
#include <cstdio>
#include <string>
#include <initializer_list>
#include <mbedtls/platform_util.h>
namespace vl {
inline void wipe(std::string &s) {
    if (!s.empty()) mbedtls_platform_zeroize(&s[0], s.size());
    s.clear();
}
struct WipeOnExit { std::string &s; ~WipeOnExit() { wipe(s); } };
inline bool removeSecret(const std::string &path) {
    return std::remove(path.c_str()) == 0 || errno == ENOENT;
}
inline bool purgeAccountFiles(const std::string &dir, bool includeCurrent) {
    bool ok = true;
    for (const char *name : {"account.bin", "account.json", "device.key", "cookies.txt", "cookies.json", "account-v2.bin"}) {
        if (!includeCurrent && std::string(name) == "account-v2.bin") continue;
        for (const char *suffix : {"", ".tmp", ".bak"})
            if (!removeSecret(dir + "/" + name + suffix)) ok = false;
    }
    return ok;
}
}
