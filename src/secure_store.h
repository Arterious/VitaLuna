#pragma once
#include <string>
namespace vl {
// VLS3 writes, VLS2 compatibility reads: authenticated encryption under a random key in Vita AppUtil Safe Memory.
// No disk key fallback; this is not protection against privileged homebrew.
bool secureWrite(const std::string &path, const std::string &plain);
bool secureRead(const std::string &path, std::string &plain, unsigned *format = nullptr);
bool secureEraseKey();
// Store a random device identity separately from the encryption key. No disk fallback.
// Existing valid identity can be migrated to avoid an unnecessary new registration.
bool secureDeviceSerial(std::string &serial, const std::string &legacy);
bool secureEraseDeviceSerial();
}
