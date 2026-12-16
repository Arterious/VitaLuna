#pragma once
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
/* Returns malloc-owned RGBA pixels, or NULL. Input <= 2 MiB, dimensions <= 1024. */
/* Linked zlib, libpng and libjpeg-turbo versions, for the startup log. */
const char *vl_image_library_versions(void);
unsigned char *vl_decode_artwork(const unsigned char *data,size_t size,unsigned *width,unsigned *height);
#ifdef __cplusplus
}
#endif
