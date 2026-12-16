#include "atlas_policy.h"
#include <cassert>
#include <fstream>
#include <vector>
#include <iterator>
#include <iostream>
using namespace vl;
int main(int argc,char **argv){
 assert(argc==2);std::ifstream in(argv[1],std::ios::binary);std::vector<unsigned char> data((std::istreambuf_iterator<char>(in)),{});assert(data.size()==size_t(atlasW)*atlasH*atlasPages);
 std::vector<unsigned char> occupied(data.size());
 for(const auto &f:atlasFaces){
  assert(atlasLookup(f,'?')&&atlasLookup(f,0x2026));for(unsigned c=0xe000;c<=0xe003;c++)assert(atlasLookup(f,c));
  for(int i=0;i<f.count;i++){
   auto &g=atlasGlyphs[f.start+i];if(i)assert(atlasGlyphs[f.start+i-1].cp<g.cp);assert(g.page<atlasPages);
   if(!g.w||!g.h)continue;
   assert(g.x>=2&&g.y>=2&&g.x+g.w+2<=atlasW&&g.y+g.h+2<=atlasH);bool ink=false;
   for(int y=g.y-2;y<g.y+g.h+2;y++)for(int x=g.x-2;x<g.x+g.w+2;x++){
    size_t k=(size_t(g.page)*atlasH+y)*atlasW+x;assert(!occupied[k]);occupied[k]=1;
    if(x<g.x||x>=g.x+g.w||y<g.y||y>=g.y+g.h)assert(data[k]==0);else ink|=data[k]!=0;
   }assert(ink);
  }
  for(int i=1;i<f.kernCount;i++)assert(atlasKerns[f.kernStart+i-1].pair<atlasKerns[f.kernStart+i].pair);
 }
 const auto &f=atlasFace(16,false);assert(f.px==16);for(unsigned cp:{0xe9,0x105,0x141,0x2122,0xae,0x2026})assert(atlasLookup(f,cp));
 assert(atlasKerning(f,'A','V')<0);assert(atlasWidth(f,"AV")<=atlasWidth(f,"A")+atlasWidth(f,"V"));
 std::string title="Assassin’s Creed® – Żółć & Café: a very long title";
 for(int limit=0;limit<420;limit++){auto clipped=atlasFit(f,title,limit);assert(atlasWidth(f,clipped)<=limit);const char *p=clipped.c_str();while(*p)assert(nextTextChar(p)!='?');}
 assert(atlasWidth(f,"漢")==atlasWidth(f,"?"));
 // The library tab row leaves a separate search slot; footer labels fit their columns.
 const auto &nav=atlasFace(17,false);int tabs=28;for(auto s:{"All games","Recently played","Library","Home","Favourites"})tabs+=atlasWidth(nav,s)+28;assert(tabs+12+atlasWidth(f,"Square: search")<=932);
 assert(atlasWidth(f,"Favourite")+atlasWidth(f,"\xee\x80\x82")+7<192);
 assert(atlasWidth(f,"START: Settings")<=212);
 assert(atlasWidth(atlasFace(26,true),"VitaLuna")<162);
 std::cout<<"PASS: Adventor atlas ink, padding, glyph coverage, kerning, UTF-8 truncation and layout bounds ("<<atlasPages<<" pages)\n";
}
