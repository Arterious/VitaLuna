#include "http.h"
#include "log.h"
#include <cassert>
#include <fstream>
#include <iterator>
#include <string>
#include <cstdio>
#include <cstdint>
int sceKernelGetRandomNumber(void*,size_t){return -1;}
uint64_t sceKernelGetProcessTimeWide(){return 1000;}
int main(int argc,char **argv){
 assert(argc==3);vl::logInit(argv[1]);vl::logSetVerbose(true);
 vl::logBlock("Authentication response",R"({"unknown_secret":"PRIVATE_TOKEN_SENTINEL"})");
 vl::logBlock("SDP","ice-pwd:PRIVATE_SDP_SENTINEL");
 assert(vl::isTrustedAmazonUrl("https://api.amazon.co.uk/auth/token"));
 assert(vl::isTrustedAmazonUrl("https://proxy-prod.eu-west-1.tempo.digital.a2z.com/getPage"));
 for(const char *url:{"http://api.amazon.co.uk/auth/token","https://api.amazon.co.uk.evil.example/token","https://api.amazon.co.uk@evil.example/token","https://api.amazon.co.uk:8443/token","https://other.tempo.digital.a2z.com/getPage","https://evil.example/token","https://api.amazon.co.uk/auth/../auth/token","https://api.amazon.co.uk/auth/%74oken","https://api.amazon.co.uk/auth/token?x=y","https://api.amazon.co.uk/auth/token#x","https://foo:bar@api.amazon.co.uk/auth/token","https://api.amazon.co.uk/retail","https://www.amazon.co.uk/ap/signin"})assert(!vl::isTrustedAmazonUrl(url));
 auto r=vl::httpRequest("GET","https://evil.example/token",{});assert(!r.ok()&&r.status==0);
 r=vl::httpRequest("GET","https://api.amazon.co.uk/token",{{"Cookie","ok\r\nX-Injected: 1"}});assert(!r.ok()&&r.status==0);
 r=vl::httpRequest("GET","https://luna.amazon.co.uk/token",{{"Cookie","ok"}});assert(!r.ok()&&r.status==0&&r.error=="Trusted CA bundle unavailable");
 assert(!vl::httpGlobalInit("/no-such-ca-bundle"));
 assert(vl::httpGlobalInit(argv[2])&&vl::httpReady());
 std::string corrupt=std::string(argv[1])+".pem";{std::ifstream src(argv[2],std::ios::binary);std::ofstream dst(corrupt,std::ios::binary);dst<<src.rdbuf()<<"\n";}
 assert(!vl::httpGlobalInit(corrupt)&&!vl::httpReady());std::remove(corrupt.c_str());
 assert(vl::httpGlobalInit(argv[2]));
 for(const auto &h: {vl::Headers{{"Cookie","bad"}},vl::Headers{{"Authorization","Bearer x"}},vl::Headers{{"X-Amz-Access-Token","x"}},vl::Headers{{"Host","other.example"}},vl::Headers{{"X-Test","a\rb"}},vl::Headers{{"X Bad","x"}}}) {
   r=vl::httpRequest("POST","https://api.amazon.co.uk/auth/token",h,"x");assert(!r.ok()&&r.status==0&&r.error=="Blocked request outside the allowed endpoint policy");
 }
 assert(vl::httpPolicyAllows("POST","https://api.amazon.co.uk/auth/token",{{"Content-Type","application/json"},{"Accept-Language","en_US"},{"x-amzn-identity-auth-domain","api.amazon.co.uk"}},true));
 assert(vl::httpPolicyAllows("POST","https://proxy-prod.tempo.digital.a2z.com/getPage",{{"x-amz-access-token","x"},{"x-amz-profile-token","y"},{"x-amzn-requestid","id"}},true));
 assert(vl::httpPolicyAllows("GET","https://luna.amazon.co.uk/token",{{"Cookie","x"}},false));
 assert(!vl::httpPolicyAllows("POST","https://api.amazon.co.uk/auth/token",{{"X-Unknown-Token","x"}},true));
 assert(!vl::httpPolicyAllows("POST","https://api.amazon.co.uk/auth/token",{{"Accept","x"},{"ACCEPT","y"}},true));
 assert(!vl::httpPolicyAllows("POST","https://api.amazon.co.uk/auth/token",{{"x-amz-device-serial-number","x"}},true));
 std::string nul="https://api.amazon.co.uk/auth/token";nul.push_back('\0');nul+="evil";assert(!vl::isTrustedAmazonUrl(nul));
 assert(vl::httpProbeMs("https://user:pass@region.amazonaws.com/probe","https://luna.amazon.co.uk")==-1);
 std::atomic<bool> cancel{true};assert(vl::httpProbeMs("https://region.amazonaws.com/probe","https://luna.amazon.co.uk",&cancel)==-1);cancel=false;auto art=vl::httpArtwork("https://m.media-amazon.com.evil.test/images/I/a.jpg",cancel);assert(!art.ok()&&art.status==0);assert(!vl::isTrustedAmazonUrl("https://m.media-amazon.com/images/I/a.jpg"));cancel=true;art=vl::httpArtwork("https://m.media-amazon.com/images/I/a.jpg",cancel);assert(!art.ok()&&art.status==0);
 vl::HttpResponse partial{200,"partial body","transfer failed"};assert(!partial.ok());
 vl::logShutdown();
 std::ifstream f(argv[1]);std::string logs{std::istreambuf_iterator<char>(f),{}};assert(logs.find("PRIVATE_TOKEN_SENTINEL")==std::string::npos&&logs.find("PRIVATE_SDP_SENTINEL")==std::string::npos);assert(logs.find("payload omitted")!=std::string::npos);
 puts("PASS: host allowlist, header injection, fail-closed TLS setup, incomplete HTTP response, metadata-only logs");
}
