#pragma once
#include "text_policy.h"
#include <psp2/pvf.h>
#include <vita2d.h>
#include <array>
#include <map>
#include <cstdlib>
#include <cstring>
namespace vl {
// Native PVF glyphs, not rescaled PGF bitmaps. Only the UI thread accesses this cache.
class SharpText {
 struct Glyph { int x=0,y=0,w=0,h=0,left=0,top=0,advance=0; };
 ScePvfLibId lib=nullptr;
 ScePvfFontId face=nullptr;
 vita2d_texture *atlas=nullptr;
 GlyphShelf shelf;
 std::map<unsigned,Glyph> glyphs;
 int activeSize=0;
 static void *alloc(void *,unsigned n){return malloc(n);}
 static void *reallocFont(void *,void *p,unsigned n){return realloc(p,n);}
 static void freeFont(void *,void *p){free(p);}
 bool setSize(int px){
  if(activeSize==px)return true;
  const float points=px*72.f/128.f;
  if(scePvfSetCharSize(face,points,points)<0)return false;
  activeSize=px;return true;
 }
 const Glyph *glyph(int px,unsigned c){
  const unsigned key=(unsigned(px)<<16)|c;
  auto it=glyphs.find(key);if(it!=glyphs.end())return &it->second;
  if(!setSize(px))return nullptr;
  ScePvfCharInfo info{};ScePvfIrect rect{};
  if(scePvfGetCharInfo(face,c,&info)<0){
   if(c==' ') {Glyph blank{};blank.advance=px*32;return &glyphs.emplace(key,blank).first->second;}
   return c=='?'?nullptr:glyph(px,'?');
  }
  if(c!=' '&&scePvfGetCharImageRect(face,c,&rect)<0)return c=='?'?nullptr:glyph(px,'?');
  Glyph g{};g.advance=info.glyphMetrics.horizontalAdvance64;
  g.left=snap64(info.glyphMetrics.horizontalBearingX64);g.top=snap64(info.glyphMetrics.horizontalBearingY64);
  g.w=rect.width;g.h=rect.height;
  if(c==' '&&g.advance<=0)g.advance=px*32;
  if(g.w&&g.h){
   // Render into a separate cleared scratch buffer; a glyph cannot contaminate a neighbour.
   constexpr int side=128,pad=4;
   if(g.w>side-2*pad||g.h>side-2*pad)return c=='?'?nullptr:glyph(px,'?');
   std::array<unsigned char,side*side> scratch{};
   ScePvfUserImageBufferRec img{};img.pixelFormat=SCE_PVF_USERIMAGE_DIRECT8;
   img.xPos64=pad*64-info.glyphMetrics.horizontalBearingX64;
   img.yPos64=pad*64+info.glyphMetrics.horizontalBearingY64;
   img.rect.width=side;img.rect.height=side;img.bytesPerLine=side;img.buffer=scratch.data();
   if(scePvfGetCharGlyphImage(face,c,&img)<0)return c=='?'?nullptr:glyph(px,'?');
   if(!shelf.place(g.w,g.h,g.x,g.y))return c=='?'?nullptr:glyph(px,'?');
   auto *dst=static_cast<unsigned char*>(vita2d_texture_get_datap(atlas));
   const unsigned stride=vita2d_texture_get_stride(atlas);
   for(int y=0;y<g.h;++y)memcpy(dst+(g.y+y)*stride+g.x,scratch.data()+(pad+y)*side+pad,g.w);
  }
  if(glyphs.size()>=4096)return nullptr;
  return &glyphs.emplace(key,g).first->second;
 }
public:
 bool init(){
  ScePvfInitRec params{};params.maxNumFonts=1;params.allocFunc=alloc;params.reallocFunc=reallocFont;params.freeFunc=freeFont;
  ScePvfError err=0;lib=scePvfNewLib(&params,&err);if(!lib||err)return false;
  if(scePvfSetEM(lib,72.f/(10.125f*128.f))<0||scePvfSetResolution(lib,128.f,128.f)<0)return false;
  ScePvfFontStyleInfo style{};style.languageCode=SCE_PVF_LANGUAGE_LATIN;style.familyCode=SCE_PVF_FAMILY_SANSERIF;style.style=SCE_PVF_STYLE_REGULAR;
  auto index=scePvfFindOptimumFont(lib,&style,&err);if(err||index<0)return false;
  face=scePvfOpen(lib,index,0,&err);if(!face||err)return false;
  atlas=vita2d_create_empty_texture_format(1024,1024,SCE_GXM_TEXTURE_FORMAT_U8_R111);if(!atlas)return false;
  memset(vita2d_texture_get_datap(atlas),0,vita2d_texture_get_stride(atlas)*1024);
  vita2d_texture_set_filters(atlas,SCE_GXM_TEXTURE_FILTER_POINT,SCE_GXM_TEXTURE_FILTER_POINT);
  // Cache replacement glyphs first so exhausted atlas space has a readable fallback.
  for(int px=14;px<=48;++px)if(!glyph(px,'?'))return false;
  return true;
 }
 void close(){if(atlas){vita2d_free_texture(atlas);atlas=nullptr;}if(face){scePvfClose(face);face=nullptr;}if(lib){scePvfDoneLib(lib);lib=nullptr;}glyphs.clear();activeSize=0;shelf={};}
 int draw(bool paint,int x,int y,unsigned color,float scale,const char *s){
  int px=textPixels(scale), maxWidth=0;int64_t pen=0;
  while(*s){unsigned c=nextTextChar(s);if(c=='\n'){maxWidth=std::max(maxWidth,snap64(pen));pen=0;y+=px+4;continue;}
   auto *g=glyph(px,c);if(!g){pen+=px*32;continue;}
   if(paint&&g->w&&g->h)vita2d_draw_texture_tint_part(atlas,x+snap64(pen)+g->left,y-g->top,g->x,g->y,g->w,g->h,color);
   pen+=g->advance;
  }
  return std::max(maxWidth,snap64(pen));
 }
};
}
