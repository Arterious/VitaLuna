#pragma once
enum { SCE_AUDIO_OUT_PORT_TYPE_BGM, SCE_AUDIO_OUT_MODE_STEREO, SCE_AUDIO_VOLUME_0DB=32768, SCE_AUDIO_VOLUME_FLAG_L_CH=1, SCE_AUDIO_VOLUME_FLAG_R_CH=2 };
using SceAudioOutChannelFlag = int;
int sceAudioOutOpenPort(int type, int len, int freq, int mode);
int sceAudioOutSetVolume(int port, SceAudioOutChannelFlag ch, int *vol);
int sceAudioOutReleasePort(int port);
int sceAudioOutOutput(int port, const void *data);
