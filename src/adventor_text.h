#pragma once
#include "atlas_policy.h"
#include <vita2d.h>
#include <array>
#include <cstdio>
#include <memory>
namespace vl {
// Immutable RGBA textures: white RGB, antialiased alpha, no live atlas writes.
class AdventorText {
 std::array<vita2d_texture*,atlasPages> pages{};
public:
 bool init(){
  std::unique_ptr<FILE,decltype(&fclose)> in(fopen("app0:data/ui-atlas.bin","rb"),fclose);if(!in)return false;
  std::array<unsigned char,atlasW> row{};
  for(auto &texture:pages){
   texture=vita2d_create_empty_texture(atlasW,atlasH);if(!texture){close();return false;}
   auto *dst=static_cast<unsigned char*>(vita2d_texture_get_datap(texture));unsigned stride=vita2d_texture_get_stride(texture);
   if(!dst||stride<atlasW*4){close();return false;}
   for(int y=0;y<atlasH;y++){
    if(fread(row.data(),1,row.size(),in.get())!=row.size()){close();return false;}
    auto *p=dst+y*stride;for(int x=0;x<atlasW;x++){p[4*x]=p[4*x+1]=p[4*x+2]=255;p[4*x+3]=row[x];}
   }
   vita2d_texture_set_filters(texture,SCE_GXM_TEXTURE_FILTER_POINT,SCE_GXM_TEXTURE_FILTER_POINT);
  }
  if(fgetc(in.get())!=EOF||ferror(in.get())){close();return false;}return true;
 }
 void close(){for(auto &p:pages){if(p)vita2d_free_texture(p);p=nullptr;}}
 int draw(bool paint,int x,int y,unsigned color,int px,bool bold,const char *s){
  const auto &f=atlasFace(px,bold);
  return atlasLayout(f,s,[&](const AtlasGlyph &g,int dx,int line){if(paint&&g.w&&g.h)vita2d_draw_texture_tint_part(pages[g.page],x+dx,y+line*(f.px+6)-g.top,g.x,g.y,g.w,g.h,color);});
 }
};
}
