// VCN46-BEGIN
#pragma once
#include <stdint.h>
#include <stddef.h>
#include "vcn_decode_wire.h"
namespace n48vcn46 {
extern const uint8_t Fixture[2039];
extern const uint32_t ReferenceCrc[3];
constexpr uint32_t align(uint32_t n,uint32_t a){return (n+a-1)&~(a-1);}
// Mesa ac_vcn_dec.c:779-789, 867, 2251-2270, 2309-2315. Three slots:
// two short-term references from SPS plus the picture being reconstructed.
constexpr uint32_t Width=320,Height=240,Slots=3,SwContext=128*1024;
constexpr uint32_t HwContext=Slots*align((align(Width,16)/16)*align(align(Height,16)/16,2)*192,256);
constexpr uint32_t ContextBytes=SwContext+HwContext;
constexpr uint32_t DpbPitch=align(Width,64),DpbUvPitch=align(Width/2,64),DpbHeight=align(Height,64);
constexpr uint32_t DpbPicture=align(DpbPitch*DpbHeight*3/2,1024),DpbBytes=Slots*DpbPicture;
// Linear NV12: 256-byte row alignment; UV pitch in two-byte texels, as
// ac_vcn_dec.c:1955-1964 (surf_pitch, NOT bytes). Both planes page aligned.
constexpr uint32_t Pitch=align(Width,256),UvPitch=Pitch/2,SurfaceHeight=align(Height,64);
constexpr uint32_t ChromaOffset=Pitch*SurfaceHeight,OutputBytes=ChromaOffset*3/2,TightBytes=Width*Height*3/2;
constexpr uint32_t ItsOffset=align(256+sizeof(rvcn_dec_message_decode_t)+sizeof(rvcn_dec_message_dynamic_dpb_t2_t)+
 sizeof(rvcn_dec_message_drm_t)+sizeof(rvcn_dec_message_drm_keyblob_t)+sizeof(rvcn_dec_message_avc_t),256);
constexpr uint32_t MessageBytes=4096,BitstreamBytes=4096,ControlBytes=4096;
constexpr uint32_t Handle=0x46,IbOffset=0,FenceOffset=0x800;
static_assert(ItsOffset+sizeof(rvcn_dec_avc_its_t)<=MessageBytes,"embedded message fits");
static_assert(sizeof(rvcn_decode_buffer_t)==132&&sizeof(rvcn_dec_message_decode_t)==188,"Mesa wire layout");
struct Sps {
 uint32_t profile,constraints,level,id,logFrame,pocType,logPoc,maxRefs,gaps,widthMbs,heightMap,frameOnly,direct8,crop,vui;
};
struct Pps {
 uint32_t id,sps,entropy,bottomPoc,groups,l0,l1,weighted,bipred;
 int32_t qp,qs,chroma;
 uint32_t deblock,constrained,redundant;
};
struct Slice {
 uint32_t firstMb,type,pps,frameNum,idrId,poc,refIdc,idr,overrideRefs,reorder,adaptive,noOutput,longTerm;
 int32_t deltaBottom,qpDelta;
 uint32_t headerBits;
};
struct Picture {uint32_t offset,bytes;Slice slice[2];};
struct Parsed {Sps sps;Pps pps;Picture picture[3];uint32_t nals,sei;};
enum class ParseError:uint32_t {Ok,Bounds,Nal,Rbsp,Sps,Pps,Slice,Sequence,Fixture};
ParseError parse(const uint8_t*,size_t,Parsed&);
uint32_t crc32(const uint8_t*,size_t);
struct Resources {uint64_t message,bitstream,context,dpb,output,control,ring;};
// A single successful fence permits CPU readback and reuse of message/IB/output.
enum class Error:uint32_t {Ok,Prerequisite,Parse,Write,Read,Publish,FenceTimeout,FenceValue,Status,Crc};
struct FrameEvidence {
 uint32_t submitted,complete,fence,waitUs,elapsedUs,crc,status[4];
 uint8_t firstY[16];
};
struct Evidence {
 Error error;ParseError parseError;
 uint32_t phase,retainedMask,attempted,completed,matched,createFence,destroyFence,createUs,destroyUs,totalUs;
 uint64_t addresses[6];
 FrameEvidence frame[3];
};
struct IO {
 void*ctx;
 bool(*current)(void*);
 bool(*write)(void*,uint64_t,const void*,uint32_t);
 bool(*read)(void*,uint64_t,void*,uint32_t);
 bool(*flush)(void*);
 bool(*kick)(void*,uint32_t);
 bool(*status)(void*,uint32_t*);
 void(*delay)(void*,unsigned);
 uint64_t(*now)(void*);
};
void sessionMessage(bool destroy,uint32_t out[14]);
unsigned message(const Parsed&,unsigned frame,uint32_t out[MessageBytes/4]);
unsigned ib(const Resources&,bool decode,uint32_t out[64],uint32_t probs=0,uint32_t its=0);   // REVIEW 941: its = HEVC scaling-list offset in the message (references named in the message, no DPB address)   // REVIEW 939: probs = VP9 probability buffer offset in the message (then no DPB / scaling-list address)
// Scratch is pinned CPU storage, never a 115 KiB kernel-stack frame.
bool run(const Resources&,const IO&,uint8_t*tight,uint32_t*scratch,Parsed&,Evidence&,uint32_t&wptr);
template<class Alloc,class Area> bool allocate(Alloc&a,Area*out) {
 const uint32_t bytes[]={MessageBytes,BitstreamBytes,ContextBytes,DpbBytes,OutputBytes,ControlBytes};
 for(unsigned i=0;i<6;++i)if(!a.alloc(bytes[i],4096,&out[i]))return false;
 return true;
}
}
// VCN46-END
