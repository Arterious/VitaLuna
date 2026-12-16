#include "secure_store.h"
#include "config.h"
#include "log.h"
#include "account_security.h"

#include <cstdio>
#include <cerrno>
#include <cstring>
#include <mbedtls/gcm.h>
#include <mbedtls/platform_util.h>
#include <mbedtls/sha256.h>
#include <psp2/apputil.h>
#include <psp2/kernel/rng.h>
#include <vector>

namespace vl {

static const char kMagic[4] = {'V', 'L', 'S', '3'};
static const char kLegacyMagic[4] = {'V', 'L', 'S', '2'};
static const size_t kSaltLen = 16, kIvLen = 12, kTagLen = 16;
static const size_t kHeaderLen = sizeof(kMagic) + kSaltLen + kIvLen + kTagLen;

// Safe Memory is an application-local storage facility, not a hardware enclave.
// A privileged process may still be able to read it. Never fall back to a file.
static constexpr unsigned char kKeyMagic[] = {'V','L','K','2'};
static constexpr size_t kKeyRecordLen = sizeof(kKeyMagic) + 32;
static constexpr SceOff kKeyOffset = 0;
struct SafeMemorySession {
	SceAppUtilInitParam init{};
	SceAppUtilBootParam boot{};
	bool ready = sceAppUtilInit(&init, &boot) >= 0;
	~SafeMemorySession() { if (ready) sceAppUtilShutdown(); }
};

bool secureEraseKey() {
	SafeMemorySession sm;
	unsigned char record[kKeyRecordLen]{};
	if (!sm.ready || sceAppUtilSaveSafeMemory(record, sizeof(record), kKeyOffset) < 0) return false;
	unsigned char verify[kKeyRecordLen]{};
	bool ok = sceAppUtilLoadSafeMemory(verify, sizeof(verify), kKeyOffset) >= 0 &&
	          memcmp(record, verify, sizeof(record)) == 0;
	mbedtls_platform_zeroize(verify, sizeof(verify));
	return ok;
}

static constexpr SceOff kSerialOffset = 64;
static constexpr unsigned char kSerialMagic[] = {'V','L','D','1'};
static constexpr size_t kSerialRecordLen = sizeof(kSerialMagic) + 40;
static bool validSerial(const std::string &s) {
    if (s.size() != 40) return false;
    for (unsigned char c : s) if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) return false;
    return true;
}
static bool generateSerial(std::string &serial) {
    unsigned char bytes[20]{};
    if (sceKernelGetRandomNumber(bytes, sizeof(bytes)) < 0) {
        mbedtls_platform_zeroize(bytes, sizeof(bytes)); return false;
    }
    static const char hex[] = "0123456789abcdef";
    serial.resize(40);
    for (size_t i = 0; i < sizeof(bytes); ++i) {
        serial[2*i] = hex[bytes[i] >> 4]; serial[2*i+1] = hex[bytes[i] & 15];
    }
    mbedtls_platform_zeroize(bytes, sizeof(bytes)); return true;
}
bool secureDeviceSerial(std::string &serial, const std::string &legacy) {
    wipe(serial);
    SafeMemorySession sm;
    unsigned char record[kSerialRecordLen]{};
    bool available = sm.ready && sceAppUtilLoadSafeMemory(record, sizeof(record), kSerialOffset) >= 0;
    if (available && memcmp(record, kSerialMagic, sizeof(kSerialMagic)) == 0) {
        serial.assign(reinterpret_cast<const char *>(record + sizeof(kSerialMagic)), 40);
        if (validSerial(serial)) { mbedtls_platform_zeroize(record, sizeof(record)); return true; }
        wipe(serial);
    }
    if (validSerial(legacy)) serial = legacy;
    else if (!generateSerial(serial)) { mbedtls_platform_zeroize(record, sizeof(record)); return false; }
    if (available) {
        memcpy(record, kSerialMagic, sizeof(kSerialMagic));
        memcpy(record + sizeof(kSerialMagic), serial.data(), 40);
        unsigned char verify[kSerialRecordLen]{};
        bool saved = sceAppUtilSaveSafeMemory(record, sizeof(record), kSerialOffset) >= 0 &&
                     sceAppUtilLoadSafeMemory(verify, sizeof(verify), kSerialOffset) >= 0 &&
                     memcmp(record, verify, sizeof(record)) == 0;
        mbedtls_platform_zeroize(verify, sizeof(verify));
        if (!saved) LOG("Device identity persistence unavailable; using in-memory identity");
    } else LOG("Device identity persistence unavailable; using in-memory identity");
    mbedtls_platform_zeroize(record, sizeof(record));
    return true;
}
bool secureEraseDeviceSerial() {
    SafeMemorySession sm;
    unsigned char zero[kSerialRecordLen]{}, verify[kSerialRecordLen]{};
    bool ok = sm.ready && sceAppUtilSaveSafeMemory(zero, sizeof(zero), kSerialOffset) >= 0 &&
              sceAppUtilLoadSafeMemory(verify, sizeof(verify), kSerialOffset) >= 0 &&
              memcmp(zero, verify, sizeof(zero)) == 0;
    mbedtls_platform_zeroize(verify, sizeof(verify)); return ok;
}

static bool deriveKey(const unsigned char *salt, unsigned char key[32], bool create, unsigned version) {
	SafeMemorySession sm;
	unsigned char record[kKeyRecordLen]{};
	bool ok = sm.ready && sceAppUtilLoadSafeMemory(record, sizeof(record), kKeyOffset) >= 0;
	if (ok && memcmp(record, kKeyMagic, sizeof(kKeyMagic)) != 0) {
		ok = create && sceKernelGetRandomNumber(record + sizeof(kKeyMagic), 32) >= 0;
		if (ok) {
			memcpy(record, kKeyMagic, sizeof(kKeyMagic));
			ok = sceAppUtilSaveSafeMemory(record, sizeof(record), kKeyOffset) >= 0;
			// Verify that Safe Memory actually retained the key before using it.
			unsigned char verify[kKeyRecordLen]{};
			ok = ok && sceAppUtilLoadSafeMemory(verify, sizeof(verify), kKeyOffset) >= 0 &&
			     memcmp(record, verify, sizeof(record)) == 0;
			mbedtls_platform_zeroize(verify, sizeof(verify));
		}
	}
	if (ok) {
		const char *label = version == 2 ? "VitaLuna account key v2" : "VitaLuna account key v3";
		mbedtls_sha256_context ctx;
		mbedtls_sha256_init(&ctx);
		int rc = mbedtls_sha256_starts(&ctx, 0);
		if (!rc) rc = mbedtls_sha256_update(&ctx, reinterpret_cast<const unsigned char *>(label), strlen(label));
		if (!rc) rc = mbedtls_sha256_update(&ctx, record + sizeof(kKeyMagic), 32);
		if (!rc) rc = mbedtls_sha256_update(&ctx, salt, kSaltLen);
		if (!rc) rc = mbedtls_sha256_finish(&ctx, key);
		mbedtls_sha256_free(&ctx);
		ok = rc == 0;
	}
	mbedtls_platform_zeroize(record, sizeof(record));
	if (!ok) mbedtls_platform_zeroize(key, 32);
	return ok;
}

bool secureWrite(const std::string &path, const std::string &plain) {
	if (plain.empty() || plain.size() > 65536 - kHeaderLen) return false;
	std::vector<unsigned char> out(kHeaderLen + plain.size());
	unsigned char *salt = out.data() + sizeof(kMagic);
	unsigned char *iv = salt + kSaltLen;
	unsigned char *tag = iv + kIvLen;
	unsigned char *body = tag + kTagLen;
	memcpy(out.data(), kMagic, sizeof(kMagic));
	if (sceKernelGetRandomNumber(salt, kSaltLen) < 0 || sceKernelGetRandomNumber(iv, kIvLen) < 0) {
		LOG("Account encryption RNG failed; not writing credentials");
		return false;
	}

	unsigned char key[32];
	if (!deriveKey(salt, key, true, 3))
		return false;
	mbedtls_gcm_context gcm;
	mbedtls_gcm_init(&gcm);
	int ret = mbedtls_gcm_setkey(&gcm, MBEDTLS_CIPHER_ID_AES, key, 256);
	if (ret == 0)
		ret = mbedtls_gcm_crypt_and_tag(&gcm, MBEDTLS_GCM_ENCRYPT, plain.size(), iv, kIvLen, out.data(),
		                                sizeof(kMagic) + kSaltLen + kIvLen, reinterpret_cast<const unsigned char *>(plain.data()), body,
		                                kTagLen, tag);
	mbedtls_gcm_free(&gcm);
	mbedtls_platform_zeroize(key, sizeof(key));
	if (ret != 0) {
		LOG("Encrypting account file failed (-0x%04X)", -ret);
		return false;
	}

	std::string tmp = path + ".tmp";
	FILE *f = fopen(tmp.c_str(), "wb");
	if (!f)
		return false;
	bool ok = fwrite(out.data(), 1, out.size(), f) == out.size();
	ok = fclose(f) == 0 && ok;
	if (!ok) {
		remove(tmp.c_str());
		return false;
	}
	// Never delete a valid account to make room for the new file.
	const std::string backup = path + ".bak";
	if (rename(tmp.c_str(), path.c_str()) == 0) { remove(backup.c_str()); return true; }
	// Some Vita filesystems may refuse replacement. Preserve the old encrypted file
	// before trying again; a missing primary can be recovered from the backup.
	FILE *existing = fopen(path.c_str(), "rb");
	if (existing) {
		fclose(existing);
		FILE *prior = fopen(backup.c_str(), "rb");
		if (prior) fclose(prior);
		if (!prior && rename(path.c_str(), backup.c_str()) == 0) {
			if (rename(tmp.c_str(), path.c_str()) == 0) { remove(backup.c_str()); return true; }
			(void)rename(backup.c_str(), path.c_str());
		}
	}
	remove(tmp.c_str());
	LOG("Account replacement failed; previous file preserved");
	return false;
}

bool secureRead(const std::string &path, std::string &plain, unsigned *format) {
	if (format) *format = 0;
	wipe(plain);
	FILE *f = fopen(path.c_str(), "rb");
	if (!f && errno == ENOENT) f = fopen((path + ".bak").c_str(), "rb");
	if (!f) return false;
	std::vector<unsigned char> in;
	unsigned char buf[1024];
	size_t n;
	while ((n = fread(buf, 1, sizeof(buf), f)) > 0) {
		if (n > 65536 - in.size()) { fclose(f); return false; }
		in.insert(in.end(), buf, buf + n);
	}
	bool ok = !ferror(f); fclose(f);
	if (!ok) return false;
	if (in.size() <= kHeaderLen) return false;
	unsigned version = memcmp(in.data(), kMagic, sizeof(kMagic)) == 0 ? 3 :
	                   memcmp(in.data(), kLegacyMagic, sizeof(kLegacyMagic)) == 0 ? 2 : 0;
	if (!version) return false;

	const unsigned char *salt = in.data() + sizeof(kMagic);
	const unsigned char *iv = salt + kSaltLen;
	const unsigned char *tag = iv + kIvLen;
	const unsigned char *body = tag + kTagLen;
	size_t bodyLen = in.size() - kHeaderLen;

	unsigned char key[32];
	if (!deriveKey(salt, key, false, version))
		return false;
	std::vector<unsigned char> out(bodyLen);
	mbedtls_gcm_context gcm;
	mbedtls_gcm_init(&gcm);
	int ret = mbedtls_gcm_setkey(&gcm, MBEDTLS_CIPHER_ID_AES, key, 256);
	if (ret == 0)
		ret = mbedtls_gcm_auth_decrypt(&gcm, bodyLen, iv, kIvLen, in.data(), sizeof(kMagic) + kSaltLen + kIvLen, tag, kTagLen, body,
		                               out.data());
	mbedtls_gcm_free(&gcm);
	mbedtls_platform_zeroize(key, sizeof(key));
	if (ret != 0) {
		mbedtls_platform_zeroize(out.data(), out.size());
		LOG("Account file could not be decrypted on this console");
		return false;
	}
	plain.assign(reinterpret_cast<const char *>(out.data()), out.size());
	if (format) *format = version;
	mbedtls_platform_zeroize(out.data(), out.size());
	return true;
}

}
