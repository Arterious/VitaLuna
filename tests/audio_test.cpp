#include "audio.h"
#include "log.h"
#include <opus/opus.h>
#include <psp2/audioout.h>
#include <algorithm>
#include <atomic>
#include <cassert>
#include <chrono>
#include <thread>
static std::atomic<int> opens{0}, closes{0}, live{0}, outputs{0};
static bool failOpen=false;
static std::atomic<int> plc{0};
namespace vl { void logf(const char *, ...) {} }
OpusDecoder *opus_decoder_create(int rate, int channels, int *err) { assert(rate==48000 && channels==2); *err=0; ++live; return new OpusDecoder{}; }
void opus_decoder_destroy(OpusDecoder *d) { --live; delete d; }
int opus_decode(OpusDecoder *d, const uint8_t *data, int, int16_t *pcm, int frames, int) { assert(d && frames>=120); if (!data) { ++plc; std::fill(pcm,pcm+frames*2,123); return frames; } std::fill(pcm,pcm+960,123); return 480; }
int sceAudioOutOpenPort(int, int len, int rate, int) { assert(len==512 && len%64==0 && rate==48000); if(failOpen)return -1; ++opens; return 42; }
int sceAudioOutSetVolume(int p, int, int *) { assert(p==42); return 0; }
int sceAudioOutReleasePort(int p) { assert(p==42); ++closes; return 0; }
int sceAudioOutOutput(int p,const void *data) { assert(p==42 && data); ++outputs; std::this_thread::sleep_for(std::chrono::milliseconds(1)); return 0; }
int main() {
    vl::AudioPlayer a;
    failOpen=true; assert(!a.start()); assert(live==0); a.stop(); failOpen=false;
    for(int i=0;i<10;++i) {
        assert(a.start());
        std::atomic<bool> run{true};
        std::thread producer([&] { uint8_t packet=1; while(run) {a.pushOpus(&packet,1); std::this_thread::yield();} });
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
        a.stop(); run=false; producer.join(); a.stop();
        assert(live==0 && opens==closes);
    }
    assert(outputs>0 && opens==10 && closes==10);
    assert(a.start()); uint8_t b=1; a.pushOpus(&b,1,0xfffffe20u,true); a.pushOpus(&b,1,480,true);
    assert(a.concealedFrames()==480 && plc==1); a.pushOpus(&b,1,480,true); assert(a.concealedFrames()==480);
    a.pushOpus(&b,1,960,true); a.pushOpus(&b,1,100000,true); assert(a.concealedFrames()==480); a.stop();
}
