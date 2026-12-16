#pragma once

#include <nlohmann/json.hpp>
#include <string>
#include "account_security.h"

namespace vl {

// Wipe owned JSON string values before freeing the tree. Keys, parser temporaries,
// library copies and unused string capacity are not covered by this guarantee.
inline void wipeJson(nlohmann::json &j) noexcept {
    if (j.is_string()) wipe(j.get_ref<std::string &>());
    else if (j.is_object() || j.is_array()) for (auto &v : j) wipeJson(v);
}
struct WipeJsonOnExit { nlohmann::json &j; ~WipeJsonOnExit() { wipeJson(j); } };


inline std::string sval(const nlohmann::json &j, const char *key, const std::string &def = "") {
	if (!j.is_object())
		return def;
	auto it = j.find(key);
	return it != j.end() && it->is_string() ? it->get<std::string>() : def;
}

inline int64_t ival(const nlohmann::json &j, const char *key, int64_t def = 0) {
	if (!j.is_object())
		return def;
	auto it = j.find(key);
	return it != j.end() && it->is_number() ? it->get<int64_t>() : def;
}

}
