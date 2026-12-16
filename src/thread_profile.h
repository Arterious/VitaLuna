#pragma once
#include "latency_vita.h"
#include <atomic>
#include <cstdio>
#include <string>
#if defined(VL_VITA_TARGET)
#include <psp2/kernel/threadmgr.h>
#include <psp2/kernel/cpu.h>
#endif

namespace vl::profiling {
enum class Role { Decoder, Audio, Input, Render };
inline constexpr unsigned kCore0=0x10000,kCore1=0x20000,kCore2=0x40000,kUserCores=0x70000;
inline unsigned requestedMask(unsigned profile,Role role) noexcept {
    if(role==Role::Render || profile<1 || profile>2)return 0;
    if(profile==1)return role==Role::Decoder?kCore1:kCore2;
    return role==Role::Decoder?kCore2:kCore1;
}
// Zero is the SDK default (inherit), not an empty CPU set. Never request core 3.
inline unsigned safeMask(unsigned profile,Role role,int available) noexcept {
    if(available<0)return 0;
    const unsigned allowed=available==0?kUserCores:unsigned(available)&kUserCores;
    return requestedMask(profile,role)&allowed;
}
enum class AffinityStatus { Unchanged, QueryFailed, Unavailable, SetFailed, Unverified, Applied };
struct AffinityResult { AffinityStatus status=AffinityStatus::Unchanged; unsigned requested=0; int before=0,rc=0,after=0; };
// Separate policy from kernel calls so failure paths can be exercised on the host.
template<class Get,class Set>
inline AffinityResult applyAffinity(unsigned p,Role role,Get get,Set set){
    AffinityResult r; r.requested=requestedMask(p,role);
    if(!r.requested)return r;
    r.before=get();
    if(r.before<0){r.status=AffinityStatus::QueryFailed;return r;}
    if(!safeMask(p,role,r.before)){r.status=AffinityStatus::Unavailable;return r;}
    r.rc=set(int(r.requested));
    if(r.rc!=0){r.status=AffinityStatus::SetFailed;return r;}
    r.after=get();
    r.status=r.after==int(r.requested)?AffinityStatus::Applied:AffinityStatus::Unverified;
    return r;
}
inline const char* statusName(AffinityStatus s) noexcept {
    switch(s){case AffinityStatus::Unchanged:return "unchanged";case AffinityStatus::QueryFailed:return "query-failed";case AffinityStatus::Unavailable:return "mask-unavailable";case AffinityStatus::SetFailed:return "set-failed";case AffinityStatus::Unverified:return "unverified";case AffinityStatus::Applied:return "verified";}
    return "unknown";
}
inline unsigned parseProfile(const char* s) noexcept {
    if(!s || (*s!='1' && *s!='2'))return 0;
    const unsigned p=unsigned(*s++-'0');
    for(;*s;++s)if(*s!=' '&&*s!='\t'&&*s!='\r'&&*s!='\n')return 0;
    return p;
}
inline std::atomic<unsigned> profile{0};
inline unsigned readProfile(const char* path){
    unsigned p=0;
    if(FILE* f=std::fopen(path,"rb")){
        char buf[16]{};const auto n=std::fread(buf,1,sizeof(buf)-1,f);
        if(n<sizeof(buf)-1 && !std::ferror(f)){bool valid=true;for(size_t i=0;i<n;++i)if(buf[i]=='\0')valid=false;if(valid)p=parseProfile(buf);}
        std::fclose(f);
    }
    return p;
}
inline const char* profileName(unsigned p) noexcept {return p==1?"Decoder core 1":p==2?"Decoder core 2":"Automatic";}
inline bool saveProfile(const char* path,unsigned p){
    if(p>2)return false;
    const std::string tmp=std::string(path)+".tmp";
    FILE* f=std::fopen(tmp.c_str(),"wb");if(!f)return false;
    bool ok=std::fprintf(f,"%u\n",p)==2;
    if(std::fclose(f)!=0)ok=false;
    if(ok&&std::rename(tmp.c_str(),path)==0)return true;
    std::remove(tmp.c_str());return false;
}
inline void loadProfile(const char* path){
    const unsigned p=readProfile(path);
    profile.store(p,std::memory_order_relaxed);
    LOG("Thread profile=%u (0=unchanged, 1=decode core1, 2=decode core2)",p);
}
class ThreadProbe {
public:
    ThreadProbe(Role role,const char* label):role_(role),label_(label) {}
    void reset() noexcept { initialized_=false;next_=0; }
    void sample(uint64_t now){
#if defined(VL_VITA_TARGET)
        if(now<next_)return;
        next_=now+250000;
        SceKernelThreadInfo info{};info.size=sizeof(info);
        if(sceKernelGetThreadInfo(SCE_KERNEL_THREAD_ID_SELF,&info)<0){
            if(!failed_)LOG("Thread probe %s unavailable",label_);
            failed_=true;next_=now+5000000;return;
        }
        if(!initialized_){
            initialized_=true;start_=now;previous_=info;cores_.fill(0);
            const auto p=profile.load(std::memory_order_relaxed);
            if(requestedMask(p,role_)){
                const auto tid=sceKernelGetThreadId();
                const auto result=applyAffinity(p,role_,[tid]{return sceKernelGetThreadCpuAffinityMask(tid);},[tid](int mask){return sceKernelChangeThreadCpuAffinityMask(tid,mask);});
                LOG("Thread affinity %s profile=%u status=%s requested=0x%x previous=0x%x rc=0x%x effective=0x%x info-mask=0x%x",label_,p,statusName(result.status),result.requested,unsigned(result.before),unsigned(result.rc),unsigned(result.after),unsigned(info.currentCpuAffinityMask));
                // Refresh the baseline after the request; exclude the pre-change core sample.
                SceKernelThreadInfo refreshed{};refreshed.size=sizeof(refreshed);
                if(sceKernelGetThreadInfo(tid,&refreshed)==0){info=refreshed;previous_=refreshed;}
                else return;
            }
        }
        if(info.currentCpuId>=0 && info.currentCpuId<4)++cores_[size_t(info.currentCpuId)];
        if(now-start_>=5000000){
            const uint64_t ticks=info.runClocks>=previous_.runClocks?info.runClocks-previous_.runClocks:0;
            LOG("Thread %s window-us=%llu run-clock-delta=%llu preempt=%u intr-preempt=%u releases=%u migrations=%u priority=%d mask=0x%x core-samples=%u/%u/%u/%u",label_,(unsigned long long)(now-start_),(unsigned long long)ticks,info.threadPreemptCount-previous_.threadPreemptCount,info.intrPreemptCount-previous_.intrPreemptCount,info.threadReleaseCount-previous_.threadReleaseCount,unsigned(info.changeCpuCount)-unsigned(previous_.changeCpuCount),info.currentPriority,unsigned(info.currentCpuAffinityMask),cores_[0],cores_[1],cores_[2],cores_[3]);
            previous_=info;start_=now;cores_.fill(0);
        }
#else
        (void)now;
#endif
    }
private:
    Role role_;const char* label_;
    bool initialized_=false,failed_=false;
    uint64_t next_=0;
#if defined(VL_VITA_TARGET)
    uint64_t start_=0;
    SceKernelThreadInfo previous_{};
    std::array<unsigned,4> cores_{};
#endif
};
}
