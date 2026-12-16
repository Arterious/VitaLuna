#pragma once
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <string>
#include <vector>
#include <nlohmann/json.hpp>
namespace vl {
struct Game { std::string id, title, section, artwork, description; };
enum class CatalogueFilter { All, Recent, Library, Home, Favourites };
inline const char *filterName(CatalogueFilter f) { switch(f){case CatalogueFilter::Favourites:return "Favourites";case CatalogueFilter::Recent:return "Recently played";case CatalogueFilter::Library:return "Library";case CatalogueFilter::Home:return "Home";default:return "All games";} }
inline std::string foldAscii(std::string s){for(char &c:s)if(c>='A'&&c<='Z')c=char(c+32);return s;}
// Public image CDN only, no query, credentials, redirects, ports or escaped path segments.
inline bool artworkUrlAllowed(const std::string &url){
 if(url.size()>1024)return false;
 for(const char *prefix:{"https://m.media-amazon.com/images/I/","https://images-na.ssl-images-amazon.com/images/I/","https://images-eu.ssl-images-amazon.com/images/I/"}){
  std::string p=prefix;if(url.compare(0,p.size(),p))continue;auto name=url.substr(p.size());
  if(name.empty()||name.find("..")!=std::string::npos)return false;
  for(unsigned char c:name)if(!((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='-'||c=='_'||c=='.'||c=='+'||c==','||c=='~'))return false;
  auto ext=foldAscii(name);return (ext.size()>4&&(ext.compare(ext.size()-4,4,".jpg")==0||ext.compare(ext.size()-4,4,".png")==0))||(ext.size()>5&&ext.compare(ext.size()-5,5,".jpeg")==0);
 }return false;
}
inline std::string gameArtwork(const nlohmann::json &data){
 auto find=[](const nlohmann::json &j, std::initializer_list<const char*> keys){for(auto k:keys){if(!j.is_object())break;auto i=j.find(k);if(i!=j.end()&&i->is_string()){auto u=i->get<std::string>();if(artworkUrlAllowed(u))return u;}}return std::string{};};
 auto portrait={"imagePortrait","tileImagePortrait","focusedImagePortrait","productBackgroundPortrait"};
 auto landscape={"imageLandscape","tileImageLandscape","focusedImageLandscape","backgroundImageLandscape","imageUrlLandscape","focusedImage","imageUrl","image","backgroundImage"};
 auto u=find(data,portrait);if(!u.empty())return u;
 if(data.is_object()&&data.contains("hoverDetails")){u=find(data["hoverDetails"],portrait);if(!u.empty())return u;}
 return find(data,landscape);
}
inline bool validRecentId(const std::string &s){if(s.empty()||s.size()>256)return false;for(unsigned char c:s)if(!((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='.'||c=='_'||c=='-'))return false;return true;}
inline void addRecent(std::vector<std::string> &recent,const std::string &id){if(!validRecentId(id))return;recent.erase(std::remove(recent.begin(),recent.end(),id),recent.end());recent.insert(recent.begin(),id);if(recent.size()>24)recent.resize(24);}
inline bool toggleFavourite(std::vector<std::string>& ids,const std::string& id){if(!validRecentId(id))return false;auto it=std::find(ids.begin(),ids.end(),id);if(it!=ids.end()){ids.erase(it);return true;}if(ids.size()>=96)return false;ids.push_back(id);return true;}
inline std::vector<size_t> catalogueView(const std::vector<Game>& games,const std::vector<std::string>& recent,CatalogueFilter filter,const std::string &query,const std::vector<std::string>& favourites={}){
 std::vector<size_t> out;auto q=foldAscii(query);auto match=[&](size_t i){return foldAscii(games[i].title).find(q)!=std::string::npos;};
 if(filter==CatalogueFilter::Recent||filter==CatalogueFilter::Favourites){for(const auto &id:(filter==CatalogueFilter::Recent?recent:favourites)){for(size_t i=0;i<games.size();++i)if(games[i].id==id&&match(i)){out.push_back(i);break;}}}
 else for(size_t i=0;i<games.size();++i)if(match(i)&&(filter==CatalogueFilter::All||games[i].section==filterName(filter)))out.push_back(i);
 return out;
}
inline std::vector<std::string> readRecent(const std::string &path,size_t limit=24){std::vector<std::string> out;FILE *f=fopen(path.c_str(),"rb");if(!f)return out;char line[258];while(out.size()<limit&&fgets(line,sizeof(line),f)){std::string id=line;if(id.empty()||id.back()!='\n')break;id.pop_back();if(validRecentId(id)&&std::find(out.begin(),out.end(),id)==out.end())out.push_back(id);}fclose(f);return out;}
inline bool saveRecent(const std::string &path,const std::vector<std::string>& recent,size_t limit=24){auto temp=path+".tmp";FILE *f=fopen(temp.c_str(),"wb");if(!f)return false;bool ok=true;size_t n=0;for(auto &id:recent){if(n++>=limit)break;if(validRecentId(id)&&fprintf(f,"%s\n",id.c_str())<0)ok=false;}if(fclose(f))ok=false;if(ok&&rename(temp.c_str(),path.c_str())==0)return true;remove(temp.c_str());return false;}
}
