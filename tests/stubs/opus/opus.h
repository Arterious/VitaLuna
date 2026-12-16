#pragma once
#include <stdint.h>
struct OpusDecoder { int x; };
OpusDecoder *opus_decoder_create(int rate, int channels, int *err);
void opus_decoder_destroy(OpusDecoder *decoder);
int opus_decode(OpusDecoder *decoder, const uint8_t *data, int len, int16_t *pcm, int frame_size, int fec);
