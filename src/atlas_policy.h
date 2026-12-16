#pragma once
#include "ui_atlas_data.h"
#include "text_policy.h"
#include <string>
#include <cstdlib>
namespace vl {
inline const AtlasFace &atlasFace(int px,bool bold){
 const AtlasFace *best=nullptr;int diff=1000;
 for(const auto &f:atlasFaces)if(bool(f.bold)==bold && std::abs(f.px-px)<diff){best=&f;diff=std::abs(f.px-px);}
 return *best;
}
inline const AtlasGlyph *atlasLookup(const AtlasFace &f,unsigned cp){
 auto begin=atlasGlyphs+f.start,end=begin+f.count;
 auto it=std::lower_bound(begin,end,cp,[](const AtlasGlyph &g,unsigned c){return g.cp<c;});
 return it!=end&&it->cp==cp?it:nullptr;
}
inline int atlasKerning(const AtlasFace &f,unsigned l,unsigned r){
 if(!l||!r)return 0;
 auto key=(l<<16)|r;auto begin=atlasKerns+f.kernStart,end=begin+f.kernCount;
 auto it=std::lower_bound(begin,end,key,[](const AtlasKern &k,uint32_t p){return k.pair<p;});
 return it!=end&&it->pair==key?int(it->units)*f.px*64/1000:0;
}
template<class Paint> int atlasLayout(const AtlasFace &f,const char *s,Paint paint){
 int64_t pen=0;int width=0,line=0,ink=0;unsigned prev=0;
 while(*s){unsigned c=nextTextChar(s);if(c=='\n'){width=std::max({width,snap64(pen),ink});pen=0;prev=0;ink=0;++line;continue;}
  auto *g=atlasLookup(f,c);if(!g)g=atlasLookup(f,'?');if(!g)continue;
  pen+=atlasKerning(f,prev,g->cp);int x=snap64(pen)+g->left;paint(*g,x,line);if(g->w)ink=std::max(ink,x+g->w);pen+=g->advance;prev=g->cp;
 }
 return std::max({width,snap64(pen),ink});
}
inline int atlasWidth(const AtlasFace &f,const std::string &s){return atlasLayout(f,s.c_str(),[](const AtlasGlyph&,int,int){});}
// UTF-8 prefix fitting for the system font fallback.
template<class Measure> std::string fitUiText(const std::string &value,int limit,Measure measure,const std::string &ellipsis="\xe2\x80\xa6"){
 if(limit<=0)return {};
 if(measure(value)<=limit)return value;
 if(measure(ellipsis)>limit)return {};
 size_t best=0;const char *p=value.c_str();while(*p){nextTextChar(p);size_t n=size_t(p-value.c_str());if(measure(value.substr(0,n)+ellipsis)>limit)break;best=n;}
 return value.substr(0,best)+ellipsis;
}
inline std::string atlasFit(const AtlasFace &f,const std::string &s,int limit){
 if(limit<=0)return {};
 if(atlasWidth(f,s)<=limit)return s;
 const auto *e=atlasLookup(f,0x2026);if(!e||atlasWidth(f,"\xe2\x80\xa6")>limit)return {};
 int64_t pen=0;int ink=0;unsigned prev=0;size_t best=0;
 const char *p=s.c_str();while(*p){unsigned c=nextTextChar(p);if(c=='\n')break;auto *g=atlasLookup(f,c);if(!g)g=atlasLookup(f,'?');if(!g)continue;
  pen+=atlasKerning(f,prev,g->cp);ink=std::max(ink,snap64(pen)+g->left+g->w);pen+=g->advance;prev=g->cp;
  const auto ep=pen+atlasKerning(f,prev,e->cp);int end=std::max({ink,snap64(ep)+e->left+e->w,snap64(ep+e->advance)});
  if(end>limit)break;
  best=size_t(p-s.c_str());
 }
 return s.substr(0,best)+"\xe2\x80\xa6";
}
}
