#pragma once
#include "strict_h264.h"
#include "latency_vita.h"
#include "log.h"
#include <rtc/rtc.hpp>
#include <psp2/kernel/processmgr.h>
#include <mutex>
#include <functional>
namespace vl {
class StrictRtpHandler : public rtc::RtpDepacketizer {
public:
 explicit StrictRtpHandler(std::function<void()> loss):rtc::RtpDepacketizer(90000),onLoss(std::move(loss)) {}
 void incoming(rtc::message_vector& messages,const rtc::message_callback&) override {
  VL_LAT_SCOPE(RtpHandler);
  rtc::message_vector result;
  bool lost=false;
  {
   const auto vlRtpLock=VL_LAT_NOW();
   std::lock_guard<std::mutex> lock(mutex);
   VL_LAT_RECORD(RtpLock,VL_LAT_ELAPSED(vlRtpLock,VL_LAT_NOW()));
   auto now=sceKernelGetProcessTimeWide();
   for(auto& m:messages) {
    if(m->type==rtc::Message::Control) {result.push_back(std::move(m));continue;}
    for(auto& e:assembler.receive(reinterpret_cast<const uint8_t*>(m->data()),m->size(),now)) {
     if(e.loss) { result.clear(); lost=true; continue; }
     VL_LAT_RECORD(RtpAssembly,e.assemblyUs);
     auto first=reinterpret_cast<const rtc::byte*>(e.data.data());
     result.push_back(rtc::make_message(first,first+e.data.size(),createFrameInfo(e.timestamp,96)));
    }
   }
   if(now-lastLog>=2000000) {lastLog=now; LOG("RTP gaps=%u malformed=%u late=%u rescued=%u grace=%u us dup-pending=%u dup-consumed=%u",assembler.gaps,assembler.malformed,assembler.late,assembler.rescued,assembler.graceUs,assembler.duplicatePending,assembler.duplicateConsumed);}
  }
  if(lost && onLoss) onLoss();
  messages.swap(result);
 }
private:
 std::mutex mutex; StrictH264 assembler; std::function<void()> onLoss; uint64_t lastLog=0;
};
}
