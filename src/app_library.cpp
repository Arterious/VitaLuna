// Game library, search, recent and favourite lists, and cover art.
#include "app.h"

namespace vl {
namespace app {

void App::clearRecent(){std::remove(recentPath().c_str());std::remove((recentPath()+".tmp").c_str());}

void App::recordRecent(const std::string &id){addRecent(mRecent,id);if(mCfg.rememberLogin&&!saveRecent(recentPath(),mRecent))LOG("Could not save local recent history");}

void App::rebuildLibrary(){
 std::string selected;if(mSelected>=0&&size_t(mSelected)<mView.size()&&mView[mSelected]<mGames.size())selected=mGames[mView[mSelected]].id;
 mView=catalogueView(mGames,mRecent,mFilter,mSearch,mFavourites);mSelected=0;
 for(size_t i=0;i<mView.size();++i)if(mGames[mView[i]].id==selected){mSelected=int(i);break;}
}

void App::openSearch(){
 if(mSearchOpen||mImeOpen)return;
 memset(mImeText,0,sizeof(mImeText));memset(mImeInitial,0,sizeof(mImeInitial));
 static SceWChar16 title[]={'S','e','a','r','c','h',' ','g','a','m','e','s',0};
 SceImeDialogParam p;sceImeDialogParamInit(&p);p.title=title;p.maxTextLength=64;p.initialText=mImeInitial;p.inputTextBuffer=mImeText;p.dialogMode=SCE_IME_DIALOG_DIALOG_MODE_WITH_CANCEL;
 if(sceImeDialogInit(&p)>=0)mSearchOpen=true;
}

void App::pollSearch(){
 if(!mSearchOpen||sceImeDialogGetStatus()!=SCE_COMMON_DIALOG_STATUS_FINISHED)return;
 SceImeDialogResult r{};if(sceImeDialogGetResult(&r)>=0&&r.button==SCE_IME_DIALOG_BUTTON_ENTER){mSearch.clear();for(auto &key:keyboardKeys(reinterpret_cast<const uint16_t*>(mImeText),64))mSearch+=key;rebuildLibrary();}
 sceImeDialogTerm();mSearchOpen=false;mbedtls_platform_zeroize(mImeText,sizeof(mImeText));mbedtls_platform_zeroize(mImeInitial,sizeof(mImeInitial));
 // Suppress the dialog's confirm button until it is released.
 SceCtrlData pad{};sceCtrlPeekBufferPositive(0,&pad,1);mPrevButtons=pad.buttons;
}

void App::stopArtwork(){
 mArtCancel=true;if(mArtJob.joinable())mArtJob.join();mArtDone=false;
 std::free(mArtPixels);mArtPixels=nullptr;
 if(!mCovers.empty()){vita2d_wait_rendering_done();for(auto &cover:mCovers)if(cover.texture)vita2d_free_texture(cover.texture);mCovers.clear();}
 mArtUrl.clear();mLibraryTouchDown=true;
}

void App::tickArtwork(){
 if(mScreen!=Screen::Library||mJobRunning){if(mArtJob.joinable()||!mCovers.empty())stopArtwork();return;}
 if(mArtJob.joinable()&&mArtDone){
  mArtJob.join();mArtDone=false;vita2d_texture *texture=nullptr;
  if(mArtPixels&&!mArtCancel){texture=vita2d_create_empty_texture(mArtW,mArtH);if(texture){auto *dst=static_cast<unsigned char*>(vita2d_texture_get_datap(texture));unsigned stride=vita2d_texture_get_stride(texture);if(dst&&stride>=mArtW*4){for(unsigned y=0;y<mArtH;++y)memcpy(dst+y*stride,mArtPixels+y*mArtW*4,mArtW*4);}else{vita2d_free_texture(texture);texture=nullptr;}}}
  std::free(mArtPixels);mArtPixels=nullptr;
  if(!mArtCancel){if(mCovers.size()>=16){auto it=std::min_element(mCovers.begin(),mCovers.end(),[](const Cover&a,const Cover&b){return a.used<b.used;});if(it->texture){vita2d_wait_rendering_done();vita2d_free_texture(it->texture);}mCovers.erase(it);}mCovers.push_back({mArtUrl,texture,++mCoverClock});}
  mArtUrl.clear();
 }
 if(mView.empty())return;
 std::vector<std::string> visible;auto add=[&](int i){if(i>=0&&size_t(i)<mView.size()){const auto &url=mGames[mView[i]].artwork;if(!url.empty()&&std::find(visible.begin(),visible.end(),url)==visible.end())visible.push_back(url);}};
 add(mSelected);for(int i=gridPage(mSelected);i<gridPage(mSelected)+gridPageSize;++i)add(i);
 std::string next;for(auto &url:visible){auto it=std::find_if(mCovers.begin(),mCovers.end(),[&](const Cover&c){return c.url==url;});if(it!=mCovers.end())it->used=++mCoverClock;else if(next.empty())next=url;}
 if(mArtJob.joinable()){if(std::find(visible.begin(),visible.end(),mArtUrl)==visible.end())mArtCancel=true;return;}
 if(next.empty())return;mArtUrl=next;mArtCancel=false;mArtDone=false;
 try{mArtJob=std::thread([this,url=mArtUrl]{try{auto r=httpArtwork(url,mArtCancel);if(r.ok()&&!mArtCancel){mArtPixels=vl_decode_artwork(reinterpret_cast<const unsigned char*>(r.body.data()),r.body.size(),&mArtW,&mArtH);mArtPixels=gridThumbnail(mArtPixels,mArtW,mArtH);}}catch(...){LOG("Artwork unavailable");}mArtDone=true;});}catch(...){mArtUrl.clear();LOG("Artwork worker unavailable");}
}

void App::drawLibrary(){
 const unsigned panel=mCfg.oledTheme?RGBA8(20,20,23,255):kPanel;
 if(mCfg.oledTheme)vita2d_draw_rectangle(0,0,960,544,RGBA8(0,0,0,255));
 vita2d_draw_rectangle(0,0,960,55,panel);
 mUi.text(28,37,kAccent,1.45f,"VitaLuna");
 uint64_t now=nowUs();if(!mStatusAt||now-mStatusAt>=2000000){mStatusAt=now;int battery=scePowerGetBatteryLifePercent(),state=0;SceNetCtlInfo info{};mDeviceStatus="Wi-Fi: --";if(sceNetCtlInetGetState(&state)>=0){if(state!=SCE_NETCTL_STATE_CONNECTED)mDeviceStatus="Offline";else if(sceNetCtlInetGetInfo(SCE_NETCTL_INFO_GET_RSSI_PERCENTAGE,&info)>=0&&info.rssi_percentage<=100)mDeviceStatus="Wi-Fi "+std::to_string(info.rssi_percentage)+"%";else mDeviceStatus="Connected";}if(battery>=0&&battery<=100)mDeviceStatus+="  |  Battery "+std::to_string(battery)+"%"+(scePowerIsBatteryCharging()?" +":"");}
 mUi.right(932,36,kText,.89f,mDeviceStatus,400);
 const CatalogueFilter tabs[]={CatalogueFilter::All,CatalogueFilter::Recent,CatalogueFilter::Library,CatalogueFilter::Home,CatalogueFilter::Favourites};
 int tx=28;for(auto tab:tabs){std::string label=filterName(tab);int w=mUi.width(.94f,label)+24;if(tab==mFilter){vita2d_draw_rectangle(tx,64,w,32,panel);vita2d_draw_rectangle(tx,94,w,2,kAccent);}mUi.text(tx+12,85,tab==mFilter?kAccent:kText,.94f,"%s",label.c_str());tx+=w+4;}
 mUi.right(932,85,kDim,.89f,mSearch.empty()?"Square: search":"Search: "+mSearch,std::max(0,932-tx-12));
 int page=gridPage(mSelected);
 for(int k=0;k<gridPageSize&&size_t(page+k)<mView.size();++k){int idx=page+k,x=gridLeft+(k%gridColumns)*gridStepX,y=gridTop+(k/gridColumns)*gridStepY;const Game &g=mGames[mView[idx]];bool selected=idx==mSelected;
  if(selected)vita2d_draw_rectangle(x-2,y-2,gridCardW+4,gridCardH+4,kAccent);
  vita2d_draw_rectangle(x,y,gridCardW,gridCardH,panel);
  auto it=std::find_if(mCovers.begin(),mCovers.end(),[&](const Cover&c){return c.url==g.artwork;});
  if(it!=mCovers.end()&&it->texture){float w=vita2d_texture_get_width(it->texture),h=vita2d_texture_get_height(it->texture);float z=std::min(212.f/w,108.f/h);int dw=int(w*z+.5f),dh=int(h*z+.5f);vita2d_draw_texture_part_scale(it->texture,x+(gridCardW-dw)/2,y+4+(108-dh)/2,0,0,w,h,float(dw)/w,float(dh)/h);}
  else {std::string label=g.artwork.empty()||it!=mCovers.end()?"No cover":"Loading cover...";mUi.text(x+(gridCardW-mUi.width(.89f,label))/2,y+64,kDim,.89f,"%s",label.c_str());}
  bool favourite=std::find(mFavourites.begin(),mFavourites.end(),g.id)!=mFavourites.end();if(favourite){vita2d_draw_rectangle(x+gridCardW-26,y+4,22,22,panel);mUi.text(x+gridCardW-22,y+21,kAccent,.89f,"+");}
  mUi.line(x+8,y+133,selected?kText:kDim,.89f,g.title,gridCardW-16);
 }
 if(mView.empty())mUi.centered(260,kDim,1.05f,mSearch.empty()&&mFilter==CatalogueFilter::Favourites?"No favourites. Press Triangle on a game to add one.":"No games match this filter or search.");
 else {const auto &g=mGames[mView[mSelected]];mUi.line(28,435,kText,1.22f,g.title,790);mUi.right(932,435,kDim,.89f,std::to_string(mSelected+1)+" / "+std::to_string(mView.size()),100);mUi.line(28,459,kDim,.89f,g.description.empty()?g.section+" | "+std::to_string(mCfg.streamFps)+" FPS requested":g.description,904);}
 if(now<mNoticeUntil)mUi.line(28,489,kAccent,.89f,mLibraryNotice,904);else {mUi.hint(28,489,"\xee\x80\x82","Favourite");mUi.text(220,489,kDim,.89f,"SELECT: refresh / hold to sign out");mUi.right(932,489,kDim,.89f,"L / R: filter",150);}
 vita2d_draw_rectangle(0,504,960,40,panel);
 mUi.hint(28,530,mCfg.swapConfirm?"\xee\x80\x81":"\xee\x80\x80","Play");mUi.hint(205,530,mCfg.swapConfirm?"\xee\x80\x80":"\xee\x80\x81","Clear search");mUi.hint(445,530,"\xee\x80\x83","Search");mUi.text(720,530,kText,.89f,"START: Settings");
}


}
}
