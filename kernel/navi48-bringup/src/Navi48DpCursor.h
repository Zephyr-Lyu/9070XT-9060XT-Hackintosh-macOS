#pragma once
#include <stdint.h>
#include "Navi48FbWriters.h"
#define N48_DP_CURSOR_FUNCTION "Navi48MainCursorV1"
#define N48_DP_CURSOR_META_FUNCTION "Navi48MainCursorMetaV1"
#define N48_DP_CURSOR_PROBE_FUNCTION "Navi48MainCursorProbeV1"
// Kernel-to-kernel cursor ingress and immutable old-image identity. No user
// selector, GPU mapping, or writable pointer escapes. Caller must hold provider's protocol lock around Store operations.
namespace n48cursor {
constexpr uint32_t Side=128,Pixels=Side*Side,Version=3;
enum Source : uint32_t { SourceNone=0, LegacyHardware=1, SoftwareIngress=2 };
enum Ownership : uint32_t { Software=0, Handoff=1, PrivateHardware=2, Fault=3 };
struct Probe { uint32_t version=Version,size=sizeof(Probe),ready=0,source=SourceNone,ownership=Software,reserved=0;uint64_t sequence=0,imageSequence=0; };
static_assert(sizeof(Probe)==40,"cursor probe ABI");
struct Frame {
 uint64_t sequence=0,imageSequence=0;
 uint32_t width=0,height=0,visible=0,valid=0;
 int32_t x=0,y=0; // hotspot-adjusted top-left, signed (do not clamp to edge)
 uint32_t pixels[Pixels]{}; // converted premultiplied ARGB, pitch128
};
struct FrameMeta {
 uint64_t sequence=0,imageSequence=0;
 uint32_t width=0,height=0,visible=0,valid=0;
 int32_t x=0,y=0;
};
struct Request {uint32_t version=Version,size=sizeof(Request);n48fbw::Message owner{};n48fbw::Range storage{};};
struct Snapshot {uint32_t version=Version,size=sizeof(Snapshot);uint64_t oldMc=0;uint32_t hardwareReady=0,hardwareMode=0,oldWidth=0,oldHeight=0,storageDisjoint=0,reserved=0,source=SourceNone,ownership=Software;Frame frame{};};
struct MetaSnapshot {uint32_t version=Version,size=sizeof(MetaSnapshot);uint64_t oldMc=0;uint32_t hardwareReady=0,hardwareMode=0,oldWidth=0,oldHeight=0,storageDisjoint=0,reserved=0,source=SourceNone,ownership=Software;FrameMeta frame{};};
static_assert(sizeof(Request)==120&&sizeof(Frame)==65576&&sizeof(Snapshot)==65624,"cursor handoff ABI");
static_assert(sizeof(FrameMeta)==40&&sizeof(MetaSnapshot)==88,"cursor metadata ABI");
inline void fill_meta(FrameMeta&dst,const Frame&src){
 dst.sequence=src.sequence;dst.imageSequence=src.imageSequence;
 dst.width=src.width;dst.height=src.height;dst.visible=src.visible;dst.valid=src.valid;
 dst.x=src.x;dst.y=src.y;
}
inline void apply_meta(Snapshot&dst,const MetaSnapshot&src){
 dst.version=src.version;dst.size=sizeof(dst);dst.oldMc=src.oldMc;
 dst.hardwareReady=src.hardwareReady;dst.hardwareMode=src.hardwareMode;
 dst.oldWidth=src.oldWidth;dst.oldHeight=src.oldHeight;
 dst.storageDisjoint=src.storageDisjoint;dst.reserved=src.reserved;
 dst.source=src.source;dst.ownership=src.ownership;
 dst.frame.sequence=src.frame.sequence;dst.frame.imageSequence=src.frame.imageSequence;
 dst.frame.width=src.frame.width;dst.frame.height=src.frame.height;
 dst.frame.visible=src.frame.visible;dst.frame.valid=src.frame.valid;
 dst.frame.x=src.frame.x;dst.frame.y=src.frame.y;
}
struct Store {
 Frame frame{};bool failed=false;
 bool advance(){if(failed||frame.sequence==UINT64_MAX){failed=true;return false;}++frame.sequence;return true;}
 bool image(const uint32_t*p,uint32_t w,uint32_t h){
  if(!p||!w||!h||w>Side||h>Side||!advance())return false;
  for(uint32_t y=0;y<Side;++y)for(uint32_t x=0;x<Side;++x)frame.pixels[y*Side+x]=(x<w&&y<h)?p[y*w+x]:0;
  frame.width=w;frame.height=h;frame.valid=1;frame.imageSequence=frame.sequence;return true;
 }
 bool position(int32_t x,int32_t y,bool visible){
  if(!advance())return false;frame.x=x;frame.y=y;frame.visible=visible;return true;
 }
};
// Split a unity-scaled3840x2160 image at x1920. Crop offsets are source pixels;
// no signed overflow at INT_MIN/INT_MAX, no duplicate seam or unsigned wrap.
struct Clip {uint32_t pipe=0,x=0,y=0,sourceX=0,sourceY=0,width=0,height=0;bool visible=false;};
inline bool split(const Frame&f,Clip out[2]){
 if(!out)return false;out[0]={};out[1]={};out[1].pipe=3;
 if(!f.valid||!f.sequence||!f.imageSequence||f.imageSequence>f.sequence||!f.width||!f.height||f.width>Side||f.height>Side||f.visible>1)return false;
 if(!f.visible)return true;
 for(unsigned n=0;n<2;++n){const int64_t left=n?1920:0,right=left+1920;
  const int64_t x=f.x,y=f.y,xend=x+f.width,yend=y+f.height;
  const int64_t a=x>left?x:left,b=xend<right?xend:right,c=y>0?y:0,d=yend<2160?yend:2160;
  if(a>=b||c>=d)continue;
  out[n].x=(uint32_t)(a-left);out[n].y=(uint32_t)c;out[n].sourceX=(uint32_t)(a-x);out[n].sourceY=(uint32_t)(c-y);
  out[n].width=(uint32_t)(b-a);out[n].height=(uint32_t)(d-c);out[n].visible=true;
 }return true;
}
} // namespace n48cursor
