#include "auth.h"
#include "secure_store.h"
#include "account_security.h"
#include "http.h"
#include "log.h"
#include <psp2/apputil.h>
#include <openssl/rand.h>
#include <mbedtls/gcm.h>
#include <mbedtls/sha256.h>
#include <array>
#include <cassert>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <iostream>
namespace fs=std::filesystem;
static std::array<unsigned char,128> safe{};
static bool safeAvailable=true, rngAvailable=true, saveAvailable=true, revokeWorks=true;
static int registerCalls=0;
int sceAppUtilInit(SceAppUtilInitParam *,SceAppUtilBootParam *){return safeAvailable?0:-1;}
int sceAppUtilShutdown(){return 0;}
int sceAppUtilLoadSafeMemory(void*p,uint32_t n,SceOff o){if(!safeAvailable||o<0||size_t(o)>safe.size()||n>safe.size()-size_t(o))return -1;memcpy(p,safe.data()+o,n);return 0;}
int sceAppUtilSaveSafeMemory(void*p,uint32_t n,SceOff o){if(!safeAvailable||!saveAvailable||o<0||size_t(o)>safe.size()||n>safe.size()-size_t(o))return -1;memcpy(safe.data()+o,p,n);return 0;}
int sceKernelGetRandomNumber(void*p,size_t n){return rngAvailable&&RAND_bytes(static_cast<unsigned char*>(p),int(n))==1?0:-1;}
uint64_t sceKernelGetProcessTimeWide(){return 1000;}
namespace vl {
void logf(const char*,...){}
HttpResponse httpRequest(const std::string&,const std::string&url,const Headers&,const std::string&,long){
 if(url.find("/auth/register")!=std::string::npos){++registerCalls;return {200,R"({"response":{"success":{"tokens":{"bearer":{"refresh_token":"MOCK-REFRESH-SECRET"},"website_cookies":[{"Name":"mock","Value":"MOCK-COOKIE-SECRET","Domain":".amazon.co.uk"}]}}}})",{}};}
 if(url.find("/ap/exchangetoken/cookies")!=std::string::npos)return {200,R"({"response":{"tokens":{"cookies":{".amazon.co.uk":[{"Name":"mock","Value":"MOCK-COOKIE-SECRET","Domain":".amazon.co.uk"}]}}}})",{}};
 if(url.find("/auth/token")!=std::string::npos)return {200,R"({"access_token":"MOCK-ACCESS-SECRET"})",{}};
 if(url.find("/auth/deregister")!=std::string::npos)return {revokeWorks?200:403,"{}",{}};
 if(url.find("/token")!=std::string::npos)return {200,R"({"valid":true,"token":"MOCK-LUNA-SECRET"})",{}};
 return {500,"{}",{}};
}
}
static void write(const fs::path&p,const std::string&s){std::ofstream f(p,std::ios::binary);f<<s;assert(f.good());}
static std::string read(const fs::path&p){std::ifstream f(p,std::ios::binary);return {std::istreambuf_iterator<char>(f),{}};}
int main(int argc,char**argv){assert(argc==2);fs::current_path(argv[1]);fs::create_directories(vl::kDataDir);auto dir=fs::path(vl::kDataDir);auto path=dir/"account-v2.bin";auto file=path.string();std::string data;
 // Real authenticated encryption via host OpenSSL shim; platform storage mocked.
 assert(vl::secureWrite(file,"MOCK-SECRET"));assert(read(path).find("MOCK-SECRET")==std::string::npos);assert(vl::secureRead(file,data)&&data=="MOCK-SECRET");
 auto original=read(path);assert(original.substr(0,4)=="VLS3");unsigned format=0;assert(vl::secureRead(file,data,&format)&&format==3);
 // Construct a VLS2 fixture independently using the old derivation label and header.
 std::string legacyRecord(48+11,'\0');legacyRecord.replace(0,4,"VLS2");auto *raw=reinterpret_cast<unsigned char*>(legacyRecord.data());
 assert(RAND_bytes(raw+4,28)==1);unsigned char legacyKey[32];mbedtls_sha256_context hash;mbedtls_sha256_init(&hash);assert(!mbedtls_sha256_starts(&hash,0));
 const char *label="VitaLuna account key v2";assert(!mbedtls_sha256_update(&hash,reinterpret_cast<const unsigned char*>(label),strlen(label)));assert(!mbedtls_sha256_update(&hash,safe.data()+4,32));assert(!mbedtls_sha256_update(&hash,raw+4,16));assert(!mbedtls_sha256_finish(&hash,legacyKey));mbedtls_sha256_free(&hash);
 mbedtls_gcm_context g;mbedtls_gcm_init(&g);assert(!mbedtls_gcm_setkey(&g,MBEDTLS_CIPHER_ID_AES,legacyKey,256));assert(!mbedtls_gcm_crypt_and_tag(&g,MBEDTLS_GCM_ENCRYPT,11,raw+20,12,raw,32,reinterpret_cast<const unsigned char*>("MOCK-SECRET"),raw+48,16,raw+32));mbedtls_gcm_free(&g);
 write(path,legacyRecord);assert(vl::secureRead(file,data,&format)&&format==2&&data=="MOCK-SECRET");legacyRecord[3]='9';write(path,legacyRecord);assert(!vl::secureRead(file,data,&format)&&format==0&&data.empty());write(path,original);
 auto damaged=original;damaged.back()^=1;write(path,damaged);assert(!vl::secureRead(file,data)&&data.empty());write(path,original);auto key=safe;safe[7]^=1;assert(!vl::secureRead(file,data));safe=key;
 rngAvailable=false;assert(!vl::secureWrite(file,"changed"));assert(read(path)==original);rngAvailable=true;
 safeAvailable=false;assert(!vl::secureWrite(file,"changed"));assert(!vl::secureRead(file,data));safeAvailable=true;
 assert(vl::secureEraseKey());assert(!vl::secureRead(file,data));fs::remove(path);saveAvailable=false;assert(!vl::secureWrite(file,"changed"));assert(!fs::exists(path));saveAvailable=true;
 // Separate identity slot; erase of credential key must not change it.
 std::string identity, again;const std::string legacy="0123456789abcdef0123456789abcdef01234567";
 assert(vl::secureDeviceSerial(identity,legacy)&&identity==legacy);
 assert(vl::secureEraseKey());assert(vl::secureDeviceSerial(again,{})&&again==identity);
 assert(vl::secureEraseDeviceSerial());assert(vl::secureDeviceSerial(again,{})&&again!=identity);
 assert(vl::secureEraseDeviceSerial());
 // Upgrade/default: remove every legacy file and do not persist session credentials.
 for(const char*n:{"account.bin","account.json","device.key","account.bin.bak","cookies.txt","account-v2.bin"})write(dir/n,"OLD-SECRET");
 write(dir/"device_serial.txt",legacy);vl::Config cfg;assert(!cfg.rememberLogin);vl::CodePair pair{"pub","priv"};std::string err;
 {vl::Auth a(cfg);assert(a.prepareStorage());assert(a.deviceSerial()==legacy);assert(!fs::exists(dir/"device_serial.txt"));assert(!a.loadStored());assert(a.poll(pair,err)==vl::PollResult::Approved);assert(a.loadStored());assert(a.hasTokens());assert(!fs::exists(path));assert(!fs::exists(dir/"account.json"));assert(!fs::exists(dir/"device.key"));assert(a.signOut());assert(!a.hasTokens());}
 // Opt-in stores refresh token only, never Luna access token or cookies.
 cfg.rememberLogin=true;{vl::Auth a(cfg);assert(a.prepareStorage());assert(a.poll(pair,err)==vl::PollResult::Approved);assert(vl::secureRead(file,data));assert(data.find("MOCK-REFRESH-SECRET")!=std::string::npos);assert(data.find("MOCK-COOKIE-SECRET")==std::string::npos);assert(data.find("MOCK-LUNA-SECRET")==std::string::npos);}
 {vl::Auth a(cfg);assert(a.loadStored());assert(a.ensureFresh());revokeWorks=false;assert(!a.signOut());assert(!a.hasTokens());assert(!fs::exists(path));revokeWorks=true;}
 // Interactive opt-in saves only the refresh token; opt-out purges it without signing out.
 cfg.rememberLogin=false;{vl::Auth a(cfg);assert(a.prepareStorage());assert(a.poll(pair,err)==vl::PollResult::Approved);assert(!fs::exists(path));assert(a.setRememberLogin(true));assert(vl::secureRead(file,data));assert(data.find("MOCK-REFRESH-SECRET")!=std::string::npos);assert(data.find("MOCK-COOKIE-SECRET")==std::string::npos);assert(a.setRememberLogin(false));assert(!fs::exists(path));assert(a.hasTokens());safeAvailable=false;assert(!a.setRememberLogin(true));assert(!fs::exists(path));safeAvailable=true;assert(a.signOut());}
 cfg.rememberLogin=true;
 // Safe Memory failure never writes a plaintext file or key.
 safeAvailable=false;{vl::Auth a(cfg);assert(a.prepareStorage());assert(a.poll(pair,err)==vl::PollResult::Approved);assert(!fs::exists(path));assert(!fs::exists(dir/"device.key"));assert(!fs::exists(dir/"device_serial.txt"));assert(!a.signOut());}safeAvailable=true;
 // Unremovable legacy directory blocks sign-in.
 fs::create_directories(dir/"account.json");write(dir/"account.json"/"child","x");int before=registerCalls;{vl::Auth a(cfg);assert(!a.prepareStorage());assert(!a.loadStored());assert(a.poll(pair,err)==vl::PollResult::Failed);assert(registerCalls==before);}fs::remove_all(dir/"account.json");
 std::cout<<"PASS: encrypted storage (OpenSSL host shim), tampering, wrong key, RNG/Safe Memory failure, default session-only, legacy purge, opt-in minimal token, failed revocation\n";
}
