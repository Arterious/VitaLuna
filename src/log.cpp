#include "log.h"

#include <cstdarg>
#include <cstdio>
#include <mutex>
#include <regex>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <thread>
#include <exception>

#include <psp2/kernel/processmgr.h>

namespace vl {

// No filesystem calls on media/network producer threads. Bounded fixed-size
// records; if disk stalls, count omissions instead of blocking playback.
namespace {
class AsyncLog {
 struct Record { uint64_t us=0; char text[1024]{}; };
 static constexpr size_t capacity=256;
 std::array<Record,capacity> records{};
 std::mutex mutex;
 std::condition_variable cv;
 std::thread worker;
 FILE *file=nullptr;
 size_t head=0,count=0;
 unsigned omitted=0;
 bool running=false;
 void run(){
  unsigned unflushed=0;
  auto lastFlush=std::chrono::steady_clock::now();
  for(;;){
   Record item;bool have=false;unsigned lost=0;bool done=false;
   {
    std::unique_lock<std::mutex> lock(mutex);
    cv.wait_for(lock,std::chrono::milliseconds(250),[this]{return count||!running;});
    if(count){item=records[head];head=(head+1)%capacity;--count;have=true;}
    lost=omitted;omitted=0;done=!running&&!count&&!have;
   }
   if(have){fprintf(file,"[%7.3f] %s\n",item.us/1000000.0,item.text);++unflushed;}
   if(lost){fprintf(file,"[logger] %u records omitted (bounded queue full)\n",lost);++unflushed;}
   auto now=std::chrono::steady_clock::now();
   if(unflushed&&(done||unflushed>=64||now-lastFlush>=std::chrono::milliseconds(250))){fflush(file);unflushed=0;lastFlush=now;}
   if(done)break;
  }
 }
public:
 ~AsyncLog(){close();}
 void open(const std::string &path){
  close();file=fopen(path.c_str(),"w");if(!file)return;
  {std::lock_guard<std::mutex> lock(mutex);running=true;}
  try{worker=std::thread([this]{run();});}catch(const std::exception &){std::lock_guard<std::mutex> lock(mutex);running=false;fclose(file);file=nullptr;}
 }
 void close(){
  {std::lock_guard<std::mutex> lock(mutex);running=false;}
  cv.notify_one();if(worker.joinable())worker.join();
  if(file){fclose(file);file=nullptr;}
  {std::lock_guard<std::mutex> lock(mutex);head=count=omitted=0;}
 }
 void push(const Record &item){
  bool wake=false;
  {std::lock_guard<std::mutex> lock(mutex);if(!running)return;if(count==capacity){++omitted;return;}wake=count==0;records[(head+count)%capacity]=item;++count;}
  if(wake)cv.notify_one();
 }
 void format(const char *fmt,va_list args){Record item;item.us=sceKernelGetProcessTimeWide();vsnprintf(item.text,sizeof(item.text),fmt,args);push(item);}
};
AsyncLog &logger(){static AsyncLog instance;return instance;}
std::atomic<bool> gVerbose{false};
}
void logSetVerbose(bool verbose){gVerbose=verbose;}
bool logVerbose(){return gVerbose.load();}
void logInit(const std::string &path){logger().open(path);}
void logShutdown(){logger().close();}
void logf(const char *fmt,...){va_list ap;va_start(ap,fmt);logger().format(fmt,ap);va_end(ap);}

std::string redact(const std::string &text) {
	static const std::regex keyed(
	    "(\"[A-Za-z_]*(?:[Tt]oken|[Pp]wd|[Pp]assword|[Uu]frag|[Ff]ingerprint|[Ii]p|[Aa]ddress|[Ss]erial|[Cc]ustomer[A-Za-z]*|"
	    "[Ss]ession[Ii]d|[Cc]onnection[Ii]d|[Jj]ob[Ii]d|[Pp]rofile[Ii]d|tdi|[Cc]ode)\"\\s*:\\s*\")[^\"]*(\")");
	static const std::regex sdpLine("(a=(?:ice-ufrag|ice-pwd|fingerprint|candidate):)[^\\\\\\r\\n\"]*");
	static const std::regex ipv4("\\b(?:\\d{1,3}\\.){3}\\d{1,3}\\b");
	static const std::regex jwt("eyJ[A-Za-z0-9_-]+\\.[A-Za-z0-9_-]+\\.[A-Za-z0-9_-]*");
	static const std::regex amzToken("Atn[arz]\\|[^\"\\s]+");
	std::string out = std::regex_replace(text, keyed, "$1<hidden>$2");
	out = std::regex_replace(out, sdpLine, "$1<hidden>");
	out = std::regex_replace(out, jwt, "<hidden>");
	out = std::regex_replace(out, amzToken, "<hidden>");
	out = std::regex_replace(out, ipv4, "x.x.x.x");
	return out;
}

void logBlock(const char *tag, const std::string &text, size_t maxLen) {
	(void)maxLen;
	// Do not attempt to redact arbitrary JSON, SDP or binary payloads: allow metadata only.
	logf("%s (%u bytes; payload omitted)", tag, (unsigned)text.size());
}

}
