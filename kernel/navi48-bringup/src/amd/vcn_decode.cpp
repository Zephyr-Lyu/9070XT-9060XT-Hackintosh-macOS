// VCN46-BEGIN
// SPDX-License-Identifier: MIT
// AVC wire filling derived from AMD Mesa code (Copyright 2017 Advanced Micro Devices, Inc.).
// Narrow fixture decoder. Wire filling mirrors Mesa f5cb8ee0 ac_vcn_dec.c;
// the ring envelope mirrors Linux v6.19 amdgpu_vcn.c and vcn_ring.cpp.
#include "vcn_decode.h"
#include "vcn_ring.h"
namespace n48vcn46 {
uint32_t crc32(const uint8_t*p,size_t n) {
 uint32_t c=~0u;
 for(size_t i=0;i<n;++i){c^=p[i];for(unsigned j=0;j<8;++j)c=(c>>1)^(0xedb88320u&(0u-(c&1u)));}
 return ~c;
}
namespace {
struct Bits {
 const uint8_t*p;uint32_t bytes,pos=0;bool ok=true;
 uint32_t u(unsigned n=1){
  if(n>32||pos>bytes*8||n>bytes*8-pos){ok=false;return 0;}
  uint32_t v=0;while(n--){v=(v<<1)|((p[pos/8]>>(7-pos%8))&1);++pos;}return v;
 }
 uint32_t ue(){unsigned z=0;while(ok&&!u()){if(++z>24){ok=false;return 0;}}return ok?((1u<<z)-1+u(z)):0;}
 int32_t se(){const uint32_t v=ue();return v&1?int32_t((v+1)/2):-int32_t(v/2);}
};
bool start(const uint8_t*p,size_t n,size_t i){return i+4<=n&&!p[i]&&!p[i+1]&&!p[i+2]&&p[i+3]==1;}
bool rbsp(const uint8_t*p,uint32_t n,uint8_t*out,uint32_t&size){
 size=0;unsigned zeros=0;
 for(unsigned i=0;i<n;++i){const auto c=p[i];
  if(zeros==2&&c==3){if(i+1>=n||p[i+1]>3)return false;zeros=0;continue;}
  if(zeros==2&&c<=2)return false;
  out[size++]=c;zeros=c==0?zeros+1:0;
 }return true;
}
bool sps(Bits&b,Sps&s){
 s.profile=b.u(8);s.constraints=b.u(8);s.level=b.u(8);s.id=b.ue();
 if(s.profile!=66||s.constraints!=224||s.level!=13||s.id)return false;
 s.logFrame=b.ue();s.pocType=b.ue();if(s.logFrame!=1||s.pocType!=0)return false;
 s.logPoc=b.ue();s.maxRefs=b.ue();s.gaps=b.u();s.widthMbs=b.ue();s.heightMap=b.ue();
 s.frameOnly=b.u();if(!s.frameOnly)return false;
 s.direct8=b.u();s.crop=b.u();if(s.crop)return false;s.vui=b.u();
 // VUI does not affect the message. The final fixture identity check covers
 // its unparsed syntax, SEI and coded slice data as well as RBSP trailing bits.
 return b.ok&&s.logPoc==3&&s.maxRefs==2&&!s.gaps&&s.widthMbs==19&&s.heightMap==14&&s.direct8==1&&s.vui==1;
}
bool pps(Bits&b,Pps&p){
 p.id=b.ue();p.sps=b.ue();p.entropy=b.u();p.bottomPoc=b.u();p.groups=b.ue();
 if(p.id||p.sps||p.entropy||p.bottomPoc!=1||p.groups)return false;
 p.l0=b.ue();p.l1=b.ue();p.weighted=b.u();p.bipred=b.u(2);p.qp=b.se();p.qs=b.se();p.chroma=b.se();
 p.deblock=b.u();p.constrained=b.u();p.redundant=b.u();
 return b.ok&&!p.l0&&!p.l1&&!p.weighted&&!p.bipred&&p.qp==2&&!p.qs&&!p.chroma&&!p.deblock&&!p.constrained&&!p.redundant;
}
bool slice(Bits&b,uint8_t nal,Slice&s,unsigned frame,unsigned half){
 s.refIdc=(nal>>5)&3;s.idr=(nal&31)==5;s.firstMb=b.ue();s.type=b.ue();s.pps=b.ue();s.frameNum=b.u(5);
 if(s.idr)s.idrId=b.ue();s.poc=b.u(7);s.deltaBottom=b.se();
 if(s.type==0){s.overrideRefs=b.u();if(s.overrideRefs)return false;s.reorder=b.u();if(s.reorder)return false;}
 else if(s.type!=2)return false;
 if(!s.refIdc)return false;
 if(s.idr){s.noOutput=b.u();s.longTerm=b.u();}else{s.adaptive=b.u();if(s.adaptive)return false;}
 s.qpDelta=b.se();s.headerBits=b.pos;
 const int32_t qp[]={-5,-3,-7};
 return b.ok&&s.firstMb==half*150&&s.type==(frame?0u:2u)&&!s.pps&&s.frameNum==frame&&s.idr==!frame&&
   !s.idrId&&s.poc==2*frame&&!s.deltaBottom&&!s.noOutput&&!s.longTerm&&s.qpDelta==qp[frame];
}
}
ParseError parse(const uint8_t*p,size_t n,Parsed&out){
 out={};if(!p||n!=sizeof Fixture)return ParseError::Bounds;
 const unsigned types[]={7,8,6,6,5,5,6,1,1,6,1,1};
 unsigned slices=0;size_t at=0;
 uint8_t raw[640];
 while(at<n){
  if(out.nals>=12||!start(p,n,at))return ParseError::Nal;
  const size_t first=at+4;size_t end=first;
  while(end<n&&!start(p,n,end))++end;
  if(first>=end||end-first>sizeof raw||(p[first]&0x80))return ParseError::Nal;
  const unsigned type=p[first]&31;
  if(type!=types[out.nals])return ParseError::Sequence;
  uint32_t bytes=0;if(!rbsp(p+first+1,uint32_t(end-first-1),raw,bytes))return ParseError::Rbsp;
  Bits b{raw,bytes};
  if(type==7){if(!sps(b,out.sps))return ParseError::Sps;}
  else if(type==8){if(!pps(b,out.pps))return ParseError::Pps;}
  else if(type==6)++out.sei;
  else {
   unsigned f=slices/2,h=slices%2;if(f>=3||!slice(b,p[first],out.picture[f].slice[h],f,h))return ParseError::Slice;
   if(!h)out.picture[f].offset=uint32_t(at);
   else out.picture[f].bytes=uint32_t(end)-out.picture[f].offset;
   ++slices;
  }
  ++out.nals;at=end;
 }
 if(out.nals!=12||slices!=6||out.sei!=4)return ParseError::Sequence;
 // This is deliberately NOT a general-purpose parser or a userspace input path.
 for(size_t i=0;i<n;++i)if(p[i]!=Fixture[i])return ParseError::Fixture;
 return ParseError::Ok;
}
void sessionMessage(bool destroy,uint32_t out[14]){
 n48vcn::decoderMessage(destroy,Handle,out);
 if(!destroy){out[12]=Width;out[13]=Height;}
}
unsigned message(const Parsed&p,unsigned f,uint32_t out[MessageBytes/4]){
 for(unsigned i=0;i<MessageBytes/4;++i)out[i]=0;
 if(f>=3)return 0;
 // ac_vcn_dec.c:1834-1897: tier 0, decode + AVC index, no DRM/dynamic DPB.
 auto*h=reinterpret_cast<rvcn_dec_message_header_t*>(out);
 auto*index=reinterpret_cast<rvcn_dec_message_index_t*>(out+10);
 auto*d=reinterpret_cast<rvcn_dec_message_decode_t*>(out+14);
 auto*a=reinterpret_cast<rvcn_dec_message_avc_t*>(reinterpret_cast<uint8_t*>(d)+sizeof(*d));
 h->header_size=sizeof(*h);h->total_size=56+sizeof(*d)+sizeof(*a);h->num_buffers=2;h->msg_type=1;h->stream_handle=Handle;
 h->index[0]={2,56,sizeof(*d),0};*index={6,56+sizeof(*d),sizeof(*a),0};
 // ac_vcn_dec.c:1923-1967, 2027-2029, 2210-2213. VCN5 tier0 DPB is 256B_D.
 d->stream_type=7;d->width_in_samples=Width;d->height_in_samples=Height;
 d->bsd_size=align(p.picture[f].bytes,128);d->dpb_size=DpbBytes;d->dt_size=OutputBytes;
 d->hw_ctxt_size=HwContext;d->sw_ctxt_size=SwContext;d->decode_buffer_flags=0xa0f;
 d->db_pitch=DpbPitch;d->db_pitch_uv=DpbUvPitch;d->db_aligned_height=DpbHeight;d->db_swizzle_mode=1;d->db_array_mode=3;
 d->dt_pitch=Pitch;d->dt_uv_pitch=UvPitch;d->dt_array_mode=3;d->dt_chroma_top_offset=ChromaOffset;d->mif_wrc_en=1;
 // ac_vcn_dec.c:1111-1207; radv_video.c:1323-1358. All unassigned fields zero.
 a->profile=0;a->level=p.sps.level;a->sps_info_flags=p.sps.direct8|(p.sps.frameOnly<<2)|(1u<<7);
 a->pps_info_flags=p.pps.bottomPoc<<7;a->chroma_format=1;a->log2_max_frame_num_minus4=uint8_t(p.sps.logFrame);
 a->pic_order_cnt_type=uint8_t(p.sps.pocType);a->log2_max_pic_order_cnt_lsb_minus4=uint8_t(p.sps.logPoc);a->num_ref_frames=uint8_t(p.sps.maxRefs);
 a->pic_init_qp_minus26=int8_t(p.pps.qp);a->pic_init_qs_minus26=int8_t(p.pps.qs);a->chroma_qp_index_offset=int8_t(p.pps.chroma);
 a->second_chroma_qp_index_offset=int8_t(p.pps.chroma);a->frame_num=p.picture[f].slice[0].frameNum;
 a->curr_field_order_cnt_list[0]=a->curr_field_order_cnt_list[1]=int32_t(p.picture[f].slice[0].poc);
 a->decoded_pic_idx=f;a->curr_pic_ref_frame_num=f;
 for(unsigned j=0;j<16;++j)a->ref_frame_list[j]=0xff;
 // P2 still has both short-term pictures in the DPB, even though its active
 // list0 count is one. Default descending PicNum makes P1 its predictor.
 for(unsigned j=0;j<f;++j){unsigned prev=f-1-j;
  a->frame_num_list[j]=p.picture[prev].slice[0].frameNum;a->ref_frame_list[j]=uint8_t(prev);
  a->field_order_cnt_list[j][0]=a->field_order_cnt_list[j][1]=int32_t(p.picture[prev].slice[0].poc);
  a->used_for_reference_flags|=3u<<(2*j);
 }
 // Baseline has flat-16 inferred scaling lists. Mesa puts these in ITS,
 // leaving the legacy copies in the AVC message zero (c:1203-1207).
 auto*its=reinterpret_cast<uint8_t*>(out)+ItsOffset;
 for(unsigned i=0;i<sizeof(rvcn_dec_avc_its_t);++i)its[i]=16;
 return h->total_size;
}
unsigned ib(const Resources&r,bool decode,uint32_t out[64],uint32_t probs,uint32_t its){
 for(unsigned i=0;i<64;++i)out[i]=0;
 // Linux checksum prefix + Mesa ac_vcn.c:11-33 engine info + decode package.
 out[0]=16;out[1]=0x30000002;out[3]=39;
 out[4]=16;out[5]=0x30000001;out[6]=3;out[7]=156;out[8]=140;out[9]=1;
 auto*b=reinterpret_cast<rvcn_decode_buffer_t*>(out+10);
 b->valid_buf_flag=decode?0x100a0f:0x100001;
 auto addr=[](uint64_t v,unsigned&hi,unsigned&lo){hi=uint32_t(v>>32);lo=uint32_t(v);};
 addr(r.message,b->msg_buffer_address_hi,b->msg_buffer_address_lo);
 addr(r.context,b->session_contex_buffer_address_hi,b->session_contex_buffer_address_lo);
 if(decode){
  addr(r.dpb,b->dpb_buffer_address_hi,b->dpb_buffer_address_lo);
  addr(r.output,b->target_buffer_address_hi,b->target_buffer_address_lo);
  addr(r.bitstream,b->bitstream_buffer_address_hi,b->bitstream_buffer_address_lo);
  addr(r.context+SwContext,b->context_buffer_address_hi,b->context_buffer_address_lo);
  addr(r.message+ItsOffset,b->it_sclr_table_buffer_address_hi,b->it_sclr_table_buffer_address_lo);
  // REVIEW 939-BEGIN: VP9 (Mesa vcn_build_decode_cmd, tier 2): message, target, bitstream, context, probability table and
  // session context; the reference areas are named inside the message.
  if(probs){
   b->valid_buf_flag=0x10180d;b->dpb_buffer_address_hi=b->dpb_buffer_address_lo=0;
   b->it_sclr_table_buffer_address_hi=b->it_sclr_table_buffer_address_lo=0;
   addr(r.message+probs,b->prob_tbl_buffer_address_hi,b->prob_tbl_buffer_address_lo);
  }
  // REVIEW 939-END
  // REVIEW 941: HEVC (Mesa tier 2): message, target, bitstream, context, scaling lists and session context.
  if(its){
   b->valid_buf_flag=0x100a0d;b->dpb_buffer_address_hi=b->dpb_buffer_address_lo=0;
   addr(r.message+its,b->it_sclr_table_buffer_address_hi,b->it_sclr_table_buffer_address_lo);
  }
 }
 for(unsigned i=4;i<43;++i)out[2]+=out[i];return 43;
}
bool run(const Resources&r,const IO&io,uint8_t*tight,uint32_t*scratch,Parsed&p,Evidence&e,uint32_t&wptr){
 e.error=Error::Prerequisite;
 if(!tight||!scratch||!io.current||!io.write||!io.read||!io.flush||!io.kick||!io.status||!io.delay||!io.now||wptr!=64)return false;
 const uint64_t base[]={r.message,r.bitstream,r.context,r.dpb,r.output,r.control,r.ring};
 for(auto a:base)if(!a||(a&4095))return false;
 e.parseError=parse(Fixture,sizeof Fixture,p);if(e.parseError!=ParseError::Ok){e.error=Error::Parse;return false;}
 const uint64_t begun=io.now(io.ctx);
 auto fail=[&](Error x){e.error=x;e.totalUs=uint32_t(io.now(io.ctx)-begun);return false;};
 auto write=[&](uint64_t mc,const void*src,uint32_t n){return io.current(io.ctx)&&io.write(io.ctx,mc,src,n);};
 // Five jobs: CREATE, IDR, P, P, DESTROY. No retry and no DESTROY after an
 // uncertain fence: the caller performs only its existing bounded DPG stop.
 for(unsigned job=0;job<5;++job){
  e.phase=job+1;const bool dec=job>0&&job<4;const unsigned f=dec?job-1:0;
  const uint64_t startUs=io.now(io.ctx);uint32_t fence=0,waited=0;
  if(dec){
   if(!message(p,f,scratch))return fail(Error::Parse);
   if(!write(r.message,scratch,MessageBytes))return fail(Error::Write);
   for(unsigned i=0;i<BitstreamBytes/4;++i)scratch[i]=0;
   auto*bs=reinterpret_cast<uint8_t*>(scratch);const auto&pic=p.picture[f];
   for(unsigned i=0;i<pic.bytes;++i)bs[i]=Fixture[pic.offset+i];
   if(!write(r.bitstream,bs,BitstreamBytes))return fail(Error::Write);
   // Poison output afresh so stale pictures/padding cannot accidentally pass.
   for(unsigned i=0;i<1024;++i)scratch[i]=0xa5a5a5a5;
   for(unsigned at=0;at<OutputBytes;at+=4096)if(!write(r.output+at,scratch,4096))return fail(Error::Write);
  }else{
   sessionMessage(job==4,scratch);if(!write(r.message,scratch,56))return fail(Error::Write);
  }
  const unsigned len=ib(r,dec,scratch);
  if(!write(r.control+IbOffset,scratch,64*4)||!write(r.control+FenceOffset,&fence,4)||!io.flush(io.ctx))return fail(Error::Write);
  if(!io.read(io.ctx,r.control+FenceOffset,&fence,4))return fail(Error::Read);
  if(fence)return fail(Error::FenceValue);
  n48vcn::ibPacket(scratch,0,r.control+IbOffset,len,r.control+FenceOffset,job+1);
  if(!write(r.ring+uint64_t(wptr)*4,scratch,64*4)||!io.flush(io.ctx))return fail(Error::Write);
  wptr+=64;
  if(dec)e.frame[f].submitted=1;
  if(!io.current(io.ctx)||!io.kick(io.ctx,wptr))return fail(Error::Publish);
  for(;;){
   if(!io.current(io.ctx)||!io.flush(io.ctx)||!io.read(io.ctx,r.control+FenceOffset,&fence,4))return fail(Error::Read);
   if(dec){e.frame[f].fence=fence;e.frame[f].waitUs=waited;}
   else if(job==0){e.createFence=fence;e.createUs=waited;}else{e.destroyFence=fence;e.destroyUs=waited;}
   if(fence==job+1)break;
   if(fence)return fail(Error::FenceValue);
   if(waited>=1000000)return fail(Error::FenceTimeout);
   io.delay(io.ctx,100);waited+=100;
  }
  if(dec){
   auto&v=e.frame[f];
   // Mesa VCN>=4 has no legacy feedback allocation (ac_vcn_dec.c:917).
   // Record raw UVD_STATUS/POWER/VCPU/RPTR, never label these a codec success.
   if(!io.status(io.ctx,v.status))return fail(Error::Status);
   for(unsigned y=0;y<Height;++y)if(!io.read(io.ctx,r.output+uint64_t(y)*Pitch,tight+y*Width,Width))return fail(Error::Read);
   for(unsigned y=0;y<Height/2;++y)if(!io.read(io.ctx,r.output+ChromaOffset+uint64_t(y)*Pitch,tight+Width*Height+y*Width,Width))return fail(Error::Read);
   v.crc=crc32(tight,TightBytes);for(unsigned i=0;i<16;++i)v.firstY[i]=tight[i];
   v.complete=1;v.elapsedUs=uint32_t(io.now(io.ctx)-startUs);++e.completed;
   if(v.crc!=ReferenceCrc[f])return fail(Error::Crc);
   ++e.matched;
  }
 }
 e.totalUs=uint32_t(io.now(io.ctx)-begun);e.error=Error::Ok;return true;
}
}
// VCN46-END
