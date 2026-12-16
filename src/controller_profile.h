#pragma once
#include <nlohmann/json.hpp>
namespace vl {
// Candidate enum, not confirmed by Amazon. Metadata only.
inline nlohmann::json controllerInputContext(bool dualShock) {
    auto types = nlohmann::json::array();
    if (dualShock) types.push_back("DUALSHOCK_4");
    return {{"gamepadTypes", types}};
}
inline bool controllerProfileRejected(long status) { return status == 400 || status == 422; }
}
