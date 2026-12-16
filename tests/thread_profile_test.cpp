#include "thread_profile.h"
#include <cassert>
using namespace vl::profiling;
int main(int argc,char** argv){
 if(argc>1){const char* path=argv[1];std::remove(path);assert(readProfile(path)==0);for(unsigned p:{1u,2u,0u}){assert(saveProfile(path,p));assert(readProfile(path)==p);}assert(!saveProfile(path,3));assert(readProfile(path)==0);std::remove(path);assert(readProfile(path)==0);}
 static_assert(kUserCores==0x70000);
 assert(parseProfile("1\r\n")==1&&parseProfile("2")==2);
 assert(!parseProfile("3")&&!parseProfile("1x")&&!parseProfile(" 1")&&!parseProfile(nullptr));
 for(auto role:{Role::Decoder,Role::Audio,Role::Input,Role::Render}){assert(safeMask(0,role,kUserCores)==0);assert(safeMask(1,role,0x80000)==0);}
 assert(safeMask(1,Role::Decoder,kUserCores)==kCore1);
 assert(safeMask(2,Role::Decoder,kUserCores)==kCore2);
 assert(safeMask(1,Role::Input,kCore1)==0);
 assert(safeMask(2,Role::Audio,kUserCores)==kCore1);
 assert(!safeMask(2,Role::Render,kUserCores));
 assert(safeMask(1,Role::Decoder,0)==kCore1);
 assert(safeMask(2,Role::Input,0)==kCore1);
 assert(safeMask(1,Role::Audio,0)==kCore2);
 assert(safeMask(1,Role::Decoder,-1)==0);
 int calls=0,mask=0;
 auto get=[&]{return mask;}; auto set=[&](int m){++calls;mask=m;return 0;};
 assert(applyAffinity(0,Role::Decoder,get,set).status==AffinityStatus::Unchanged && calls==0);
 assert(applyAffinity(1,Role::Decoder,get,set).status==AffinityStatus::Applied && calls==1 && mask==int(kCore1));
 assert(applyAffinity(2,Role::Decoder,get,set).status==AffinityStatus::Unavailable && calls==1);
 mask=-1;assert(applyAffinity(1,Role::Decoder,get,set).status==AffinityStatus::QueryFailed && calls==1);
 mask=0;assert(applyAffinity(1,Role::Decoder,get,[](int){return -1;}).status==AffinityStatus::SetFailed);
 assert(applyAffinity(1,Role::Decoder,get,[](int){return 0;}).status==AffinityStatus::Unverified);
}
