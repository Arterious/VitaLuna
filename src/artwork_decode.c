#include "artwork_decode.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <setjmp.h>
#include <jpeglib.h>
#include <png.h>
#include <zlib.h>
#define VL_STR2(x) #x
#define VL_STR(x) VL_STR2(x)
const char *vl_image_library_versions(void){
 static char text[128];
#ifdef LIBJPEG_TURBO_VERSION
 const char *jpeg=VL_STR(LIBJPEG_TURBO_VERSION);
#else
 const char *jpeg="unknown";
#endif
 /* Library-reported versions; a header mismatch means a stale SDK copy was picked up. */
 int mismatch=strcmp(zlibVersion(),ZLIB_VERSION)!=0||png_access_version_number()!=PNG_LIBPNG_VER;
 snprintf(text,sizeof text,"zlib %s, libpng %s, libjpeg-turbo %s%s",zlibVersion(),png_get_libpng_ver(NULL),jpeg,mismatch?" (header/library mismatch)":"");
 return text;
}
struct decoder { struct jpeg_decompress_struct jpeg; struct jpeg_error_mgr error; jmp_buf jump; unsigned char *pixels; unsigned char *row; };
static void jpeg_fail(j_common_ptr c){struct decoder *d=(struct decoder*)c->client_data;longjmp(d->jump,1);}
static void jpeg_quiet(j_common_ptr c){(void)c;}
static int dimensions(unsigned w,unsigned h){return w&&h&&w<=1024&&h<=1024;}
unsigned char *vl_decode_artwork(const unsigned char *data,size_t size,unsigned *width,unsigned *height){
 *width=*height=0;if(!data||size<8||size>2*1024*1024)return NULL;
 if(!png_sig_cmp(data,0,8)){
  png_image image;memset(&image,0,sizeof(image));image.version=PNG_IMAGE_VERSION;
  if(!png_image_begin_read_from_memory(&image,data,size)){png_image_free(&image);return NULL;}
  if(!dimensions(image.width,image.height)){png_image_free(&image);return NULL;}
  image.format=PNG_FORMAT_RGBA;unsigned char *pixels=malloc(PNG_IMAGE_SIZE(image));
  if(!pixels||!png_image_finish_read(&image,NULL,pixels,0,NULL)){free(pixels);png_image_free(&image);return NULL;}
  *width=image.width;*height=image.height;png_image_free(&image);return pixels;
 }
 if(data[0]!=0xff||data[1]!=0xd8)return NULL;
 struct decoder *d=calloc(1,sizeof(*d));if(!d)return NULL;
 d->jpeg.err=jpeg_std_error(&d->error);d->error.error_exit=jpeg_fail;d->error.output_message=jpeg_quiet;d->jpeg.client_data=d;
 if(setjmp(d->jump)){jpeg_destroy_decompress(&d->jpeg);free(d->row);free(d->pixels);free(d);return NULL;}
 jpeg_create_decompress(&d->jpeg);jpeg_mem_src(&d->jpeg,data,size);jpeg_read_header(&d->jpeg,TRUE);
 if(!dimensions(d->jpeg.image_width,d->jpeg.image_height))jpeg_fail((j_common_ptr)&d->jpeg);
 d->jpeg.out_color_space=JCS_RGB;jpeg_start_decompress(&d->jpeg);
 unsigned w=d->jpeg.output_width,h=d->jpeg.output_height;
 if(!dimensions(w,h)||d->jpeg.output_components!=3)jpeg_fail((j_common_ptr)&d->jpeg);
 d->pixels=malloc((size_t)w*h*4);d->row=malloc(w*3);if(!d->pixels||!d->row)jpeg_fail((j_common_ptr)&d->jpeg);
 while(d->jpeg.output_scanline<h){unsigned y=d->jpeg.output_scanline;JSAMPROW row=d->row;if(jpeg_read_scanlines(&d->jpeg,&row,1)!=1)jpeg_fail((j_common_ptr)&d->jpeg);for(unsigned x=0;x<w;x++){unsigned char *p=d->pixels+((size_t)y*w+x)*4;memcpy(p,row+x*3,3);p[3]=255;}}
 jpeg_finish_decompress(&d->jpeg);if(d->error.num_warnings)jpeg_fail((j_common_ptr)&d->jpeg);
 jpeg_destroy_decompress(&d->jpeg);unsigned char *pixels=d->pixels;free(d->row);free(d);*width=w;*height=h;return pixels;
}
