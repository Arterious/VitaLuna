#include "catalogue.h"
#include "artwork_decode.h"
#include <cassert>
#include <cstdlib>
#include <cstring>
#include <cstdio>
#include <png.h>
#include <jpeglib.h>
using namespace vl;
int main(int argc,char **argv){
 assert(argc==2);std::string url="https://m.media-amazon.com/images/I/71Test._SX300_.jpg";
 assert(artworkUrlAllowed(url));for(auto s:{"https://m.media-amazon.com.evil.test/images/I/a.jpg","https://m.media-amazon.com/images/I/../a.jpg","https://m.media-amazon.com/images/I/a.jpg?token=abc","https://m.media-amazon.com@evil.test/images/I/a.jpg","http://m.media-amazon.com/images/I/a.jpg","https://m.media-amazon.com/images/I/a%2f.jpg","https://m.media-amazon.com/images/I/a.mp4"})assert(!artworkUrlAllowed(s));
 nlohmann::json j={{"imagePortrait","https://evil.test/a.jpg"},{"tileImageLandscape",url}};assert(gameArtwork(j)==url);
 std::vector<Game> games={{"a","Jade Empire","Library",url},{"b","Dragon Age","Home",""},{"c","Jade 2","Home",""}};std::vector<std::string> recent;
 addRecent(recent,"b");addRecent(recent,"a");addRecent(recent,"b");addRecent(recent,"invalid\nline");assert((recent==std::vector<std::string>{"b","a"}));
 assert((catalogueView(games,recent,CatalogueFilter::All,"jAdE")==std::vector<size_t>{0,2}));assert((catalogueView(games,recent,CatalogueFilter::Recent,"")==std::vector<size_t>{1,0}));assert((catalogueView(games,recent,CatalogueFilter::Home,"jade")==std::vector<size_t>{2}));assert(catalogueView(games,recent,CatalogueFilter::Recent,"absent").empty());
 assert(saveRecent(argv[1],recent));assert(readRecent(argv[1])==recent);for(int i=0;i<30;++i)addRecent(recent,std::to_string(i));assert(recent.size()==24&&recent.front()=="29");
 unsigned w=0,h=0;unsigned char rgb[3]={255,0,0};unsigned char rgba[4]={1,2,3,255};png_image p{};p.version=PNG_IMAGE_VERSION;p.width=p.height=1;p.format=PNG_FORMAT_RGBA;png_alloc_size_t len=0;assert(png_image_write_to_memory(&p,nullptr,&len,0,rgba,0,nullptr));std::vector<unsigned char> image(len);assert(png_image_write_to_memory(&p,image.data(),&len,0,rgba,0,nullptr));auto *pixels=vl_decode_artwork(image.data(),len,&w,&h);assert(pixels&&w==1&&h==1&&!memcmp(pixels,rgba,4));free(pixels);assert(!vl_decode_artwork(image.data(),8,&w,&h));
 jpeg_compress_struct c{};jpeg_error_mgr err{};c.err=jpeg_std_error(&err);jpeg_create_compress(&c);unsigned char *jpg=nullptr;unsigned long n=0;jpeg_mem_dest(&c,&jpg,&n);c.image_width=c.image_height=1;c.input_components=3;c.in_color_space=JCS_RGB;jpeg_set_defaults(&c);jpeg_start_compress(&c,TRUE);JSAMPROW row=rgb;jpeg_write_scanlines(&c,&row,1);jpeg_finish_compress(&c);jpeg_destroy_compress(&c);pixels=vl_decode_artwork(jpg,n,&w,&h);assert(pixels&&w==1&&h==1&&pixels[0]>200&&pixels[3]==255);free(pixels);assert(!vl_decode_artwork(jpg,n/2,&w,&h));free(jpg);
 puts("PASS: catalogue filters, recent ordering/persistence, CDN policy, PNG/JPEG decode and truncated image rejection");
}
