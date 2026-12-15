// REVIEW 955-BEGIN: hardware ENCODE (vcn_service_abi.h). Included by vcn_service_pure.h inside namespace n48vcn48, after
// Layout / Session. Firmware packets as Mesa radv_video_enc.c for VCN 5 (interface 1.10; firmware here reports 1.13).
constexpr uint32_t EncSession=128u*1024u,EncIbWords=2048u,EncFeedback=0x900u,EncFeedbackWords=14u;
static_assert(EncIbBytes==16384u,"encoder IB arena bytes");
// One reconstructed picture: luma, chroma, then the firmware's per-picture metadata (Mesa dpb_image_sizes / radv_enc_ctx2).
struct EncRecon {uint32_t pitch,luma,chroma,meta,slot;};
inline uint32_t encCodedW(const n48v_create&c){return align(c.width,encHevc(c)?64u:16u);}
inline uint32_t encCodedH(const n48v_create&c){return align(c.height,16u);}
inline EncRecon encRecon(const n48v_create&c){
 EncRecon r{};const uint32_t aw=align(encCodedW(c),64),ah=align(encCodedH(c),64),h=ah<256u?256u:ah;
 r.pitch=align(aw,256);r.luma=align(r.pitch*h,256);r.chroma=align(r.luma/2u,256);
 if(enc10(c)){r.luma*=2u;r.chroma*=2u;}
 const uint32_t colloc=enc264(c)?(align(aw/16u,64)/2u)*(ah/16u):0u;
 r.meta=align(1024u+colloc,256);r.slot=r.luma+r.chroma+r.meta;return r;
}
inline bool encCreateValid(const n48v_create&c){
 if(c.version!=1||(c.reserved&~N48V_CREATE_KNOWN_FLAGS)||c.max_dpb!=1||c.width<128||c.width>4096||c.height<128||c.height>2304||((c.width|c.height)&1))return false;
 if(encHevc(c))return (c.profile==1||c.profile==2)&&!c.level;
 if(c.profile!=66&&c.profile!=77&&c.profile!=100)return false;
 switch(c.level){case 10:case 11:case 12:case 13:case 20:case 21:case 22:case 30:case 31:case 32:case 40:case 41:case 42:case 50:case 51:case 52:case 60:case 61:case 62:return true;default:return false;}
}
inline Layout encLayout(const n48v_create&c){
 Layout l{};l.enc=1;l.codedW=encCodedW(c);l.codedH=encCodedH(c);
 // The INPUT picture in the caller's view: linear NV12 (P010: two bytes per sample), chroma right after the coded luma rows.
 l.pitch=align(l.codedW,256)*(enc10(c)?2u:1u);l.chroma=l.pitch*l.codedH;l.output=align(l.chroma/2u*3u,4096);
 const auto r=encRecon(c);l.dpbPitch=r.pitch;l.dpbUV=r.pitch/2u;l.dpbH=r.luma/r.pitch;l.dpb=align(r.slot*2u,4096);
 l.hw=0;l.context=EncSession;return l;
}
inline bool encSigned(int32_t v,int32_t lo,int32_t hi){return v>=lo&&v<=hi;}
inline bool encodeValid(const Session&s,const n48v_encode&e){
 const auto&c=s.config;
 if(!s.live||s.uncertain||!enc(c)||e.version!=1||e.handle!=s.handle||!e.fence||e.fence<=s.lastFence||e.flags>3u||e.rc_mode>2u)return false;
 for(auto v:e.reserved)if(v)return false;
 // The first picture (and the one after a failed picture) starts a sequence and the rate control.
 if(!s.encPictures&&e.flags!=(N48V_ENC_KEY|N48V_ENC_RATE))return false;
 if(e.rc_mode!=s.encRc&&!(e.flags&N48V_ENC_RATE))return false;
 if(e.qp_i>51u||e.qp_p>51u||e.min_qp>e.max_qp||e.max_qp>51u||e.preset>2u)return false;
 if(e.flags&N48V_ENC_RATE){
  if(!e.fps_num||!e.fps_den||e.fps_num>(1u<<24)||e.fps_den>(1u<<16)||e.fps_num<e.fps_den||e.fps_num>480ull*e.fps_den||e.vbv_fill>64u)return false;
  if(e.rc_mode){if(e.bitrate<10000u||e.bitrate>1000000000u||e.peak_bitrate<e.bitrate||e.peak_bitrate>2000000000u||e.vbv_bits<10000u||e.vbv_bits>2000000000u)return false;}
  else if(e.bitrate||e.peak_bitrate||e.vbv_bits||e.vbv_fill)return false;
 }
 if(enc264(c)){
  if(e.misc[0]>1u||e.misc[1]>1u||e.misc[2]>2u||e.misc[3]>1u||e.misc[4]>1u||e.misc[5]>1u)return false;
  if((c.profile==66&&e.misc[1])||(c.profile!=100&&e.misc[3])||(!e.misc[1]&&e.misc[2]))return false;
  for(unsigned i=6;i<12;++i)if(e.misc[i])return false;
  if(!encSigned(e.deblock[0],0,2)||!encSigned(e.deblock[1],-6,6)||!encSigned(e.deblock[2],-6,6)||!encSigned(e.deblock[3],-12,12)||!encSigned(e.deblock[4],-12,12)||
     e.deblock[5]||e.deblock[6]||e.deblock[7])return false;
 }else{
  if(e.misc[0]>3u)return false;
  for(unsigned i=1;i<9;++i)if(e.misc[i]>1u)return false;
  for(unsigned i=9;i<12;++i)if(e.misc[i])return false;
  if(!encSigned(e.deblock[0],0,1)||!encSigned(e.deblock[1],0,1)||!encSigned(e.deblock[2],-6,6)||!encSigned(e.deblock[3],-6,6)||!encSigned(e.deblock[4],-12,12)||
     !encSigned(e.deblock[5],-12,12)||!encSigned(e.deblock[6],0,1)||e.deblock[7])return false;
 }
 // Slice header template: copy segments are whole dwords of the template, in order; one terminating END; nothing after it.
 unsigned words=0;bool end=false;
 for(unsigned i=0;i<16;++i){const uint32_t k=e.inst[i][0],n=e.inst[i][1];
  if(end){if(k||n)return false;continue;}
  if(!k){if(n)return false;end=true;continue;}
  if(k==1u){if(!n||n>512u)return false;words+=(n+31u)/32u;if(words>16u)return false;continue;}
  if(n)return false;
  if(enc264(c)?(k!=0x00020000u&&k!=0x00020001u):(k<0x00010000u||k>0x00010007u))return false;
 }
 if(!end||!words)return false;
 for(unsigned i=words;i<16;++i)if(e.header[i])return false;
 return true;
}
inline void encodeCompleted(Session&s,const n48v_encode&e,uint32_t bytes){
 ++s.encPictures;if(!s.encPictures)s.encPictures=1;s.encRecon^=1u;s.encRc=e.rc_mode;s.encBytes=bytes;s.lastFence=e.fence;
}
// A picture the firmware answered without a usable frame: the session lives, its next picture must start a new sequence.
inline void encodeFailed(Session&s,const n48v_encode&e){s.encPictures=0;s.encBytes=0;s.lastFence=e.fence;}
struct EncWords {
 uint32_t*out;unsigned cap,n;uint32_t task;bool bad;
 void put(uint32_t v){if(n<cap)out[n++]=v;else bad=true;}
 void addr(uint64_t a){put(uint32_t(a>>32));put(uint32_t(a));}
 unsigned begin(uint32_t command){const unsigned at=n;put(0);put(command);return at;}
 void end(unsigned at){const uint32_t b=(n-at)*4u;if(at<cap)out[at]=b;task+=b;}
 void op(uint32_t command){end(begin(command));}
};
// GPU addresses of one session: firmware session buffer, input picture, reconstructed pictures, bitstream, feedback words.
struct EncAddr {uint64_t session,input,recon,bitstream,feedback;};
// Unified-queue prefix (checksum package + engine info, engine 2 = encode) as the decoder's IB has it, then Mesa's
// session info and task info. `sizeAt` is where the task's total package size goes.
inline void encHead(EncWords&w,uint64_t session,uint32_t task,bool feedback,unsigned&sizeAt){
 w.put(16);w.put(0x30000002u);w.put(0);w.put(0);w.put(16);w.put(0x30000001u);w.put(2);w.put(0);
 unsigned at=w.begin(1);w.put((1u<<16)|10u);w.addr(session);w.put(0);w.end(at);
 // REVIEW 956 (card, 17 Nov: the first session start got no fence): the task's size counts the task info and what follows,
 // NOT the session info (Mesa resets total_task_size after radv_enc_session_info; Linux's own encoder test IB: 0x1c =
 // task info 0x14 + operation 0x8). 955 counted the session info too: the firmware read 24 bytes past the IB's end.
 w.task=0;
 at=w.begin(2);sizeAt=w.n;w.put(0);w.put(task);w.put(feedback?1u:0u);w.end(at);
}
inline unsigned encTail(EncWords&w,unsigned sizeAt){
 if(w.bad||w.n<8u||sizeAt>=w.n)return 0;
 w.out[sizeAt]=w.task;const uint32_t n=w.n-4u;w.out[3]=n;w.out[7]=n*4u;
 uint32_t sum=0;for(unsigned i=4;i<w.n;++i)sum+=w.out[i];w.out[2]=sum;return w.n;
}
inline void encSessionInit(EncWords&w,const n48v_create&c){
 const uint32_t cw=encCodedW(c),ch=encCodedH(c);
 const unsigned at=w.begin(3);w.put(encHevc(c)?0u:1u);w.put(cw);w.put(ch);w.put(cw-c.width);w.put(ch-c.height);
 for(unsigned i=0;i<5;++i)w.put(0);w.end(at);
}
inline void encPerPicture(EncWords&w,const n48v_encode&e){
 const unsigned at=w.begin(8);w.put(e.qp_i);w.put(e.qp_p);w.put(e.qp_p);
 for(unsigned i=0;i<3;++i){w.put(e.min_qp);w.put(e.max_qp);}
 w.put(0);w.put(0);w.put(0);w.put(e.rc_mode==1u?1u:0u);w.put(0);w.put(1);w.put(0xffffffffu);w.end(at);
}
// Session start: initialize, session geometry, quality parameters (all off), latency 0.
inline unsigned encCreateIb(const n48v_create&c,const EncAddr&a,uint32_t task,uint32_t*out,unsigned cap){
 EncWords w{out,cap,0,0,false};unsigned size=0;encHead(w,a.session,task,false,size);
 w.op(0x01000001u);encSessionInit(w,c);
 unsigned at=w.begin(9);for(unsigned i=0;i<5;++i)w.put(0);w.end(at);
 at=w.begin(0x18);w.put(0);w.end(at);
 return encTail(w,size);
}
inline unsigned encDestroyIb(const EncAddr&a,uint32_t task,uint32_t*out,unsigned cap){
 EncWords w{out,cap,0,0,false};unsigned size=0;encHead(w,a.session,task,false,size);w.op(0x01000002u);return encTail(w,size);
}
// Rate control (re)start: method, one temporal layer, the layer's rates, per-picture limits, then the three operations.
inline unsigned encRateIb(const n48v_encode&e,const EncAddr&a,uint32_t task,uint32_t*out,unsigned cap){
 EncWords w{out,cap,0,0,false};unsigned size=0;encHead(w,a.session,task,false,size);
 // Constant QP: the rate fields are unused by the firmware; Mesa's defaults.
 const uint32_t target=e.rc_mode?e.bitrate:16000u,peak=e.rc_mode?e.peak_bitrate:32000u,vbv=e.rc_mode?e.vbv_bits:20000000u;
 unsigned at=w.begin(6);w.put(e.rc_mode==1u?3u:e.rc_mode==2u?2u:0u);w.put(e.rc_mode?e.vbv_fill:64u);w.end(at);
 at=w.begin(4);w.put(1);w.put(1);w.end(at);
 at=w.begin(5);w.put(0);w.end(at);
 at=w.begin(7);w.put(target);w.put(peak);w.put(e.fps_num);w.put(e.fps_den);w.put(vbv);
 w.put(uint32_t(uint64_t(target)*e.fps_den/e.fps_num));w.put(uint32_t(uint64_t(peak)*e.fps_den/e.fps_num));
 w.put(uint32_t(((uint64_t(peak)*e.fps_den%e.fps_num)<<32)/e.fps_num));w.end(at);
 at=w.begin(5);w.put(0);w.end(at);
 encPerPicture(w,e);
 w.op(0x01000004u);w.op(0x01000005u);w.op(0x01000006u+e.preset);
 return encTail(w,size);
}
// One picture. `slot` = the reconstructed picture it writes (0 / 1); a P picture reads the other one.
inline unsigned encEncodeIb(const n48v_create&c,const n48v_encode&e,const EncAddr&a,uint32_t slot,uint32_t task,uint32_t*out,unsigned cap){
 const bool key=e.flags&N48V_ENC_KEY,avc=enc264(c),ten=enc10(c);const uint32_t ref=slot^1u;
 const auto l=encLayout(c);const auto r=encRecon(c);const uint32_t pitch=ten?l.pitch/2u:l.pitch;
 EncWords w{out,cap,0,0,false};unsigned size=0;encHead(w,a.session,task,true,size);
 encSessionInit(w,c);
 unsigned at;
 if(!e.rc_mode){at=w.begin(5);w.put(0);w.end(at);encPerPicture(w,e);}
 if(avc){
  at=w.begin(0x00200001u);w.put(0);w.put((l.codedW/16u)*(l.codedH/16u));w.end(at);
  at=w.begin(0x00200002u);for(unsigned i=0;i<6;++i)w.put(e.misc[i]);w.put(c.profile);w.put(c.level);w.put(0);w.put(0);w.end(at);
  at=w.begin(0x00200004u);for(unsigned i=0;i<5;++i)w.put(uint32_t(e.deblock[i]));w.end(at);
 }else{
  const uint32_t ctbs=((l.codedW+63u)/64u)*((l.codedH+63u)/64u);
  at=w.begin(0x00100001u);w.put(0);w.put(ctbs);w.put(ctbs);w.end(at);
  at=w.begin(0x00100002u);for(unsigned i=0;i<8;++i)w.put(e.misc[i]);w.put(0);w.put(e.misc[8]);w.end(at);
  at=w.begin(0x00100003u);for(unsigned i=0;i<7;++i)w.put(uint32_t(e.deblock[i]));w.end(at);
 }
 at=w.begin(0xb);for(unsigned i=0;i<16;++i)w.put(e.header[i]);for(unsigned i=0;i<16;++i){w.put(e.inst[i][0]);w.put(e.inst[i][1]);}w.end(at);
 at=w.begin(5);w.put(0);w.end(at);
 at=w.begin(0xf);w.put(key?2u:1u);w.put(N48V_ENC_MAX_OUTPUT);w.addr(a.input);w.addr(a.input+l.chroma);w.put(pitch);w.put(pitch/2u);w.put(0);w.put(slot);w.end(at);
 if(avc){
  at=w.begin(0x00200003u);w.put(0);w.put(e.poc);w.put(1);w.put(0);w.put(0);
  w.put(key?0xffffffffu:ref);w.put(0xffffffffu);for(unsigned i=2;i<32;++i)w.put(0);w.put(key?0u:1u);
  w.put(0xffffffffu);for(unsigned i=1;i<32;++i)w.put(0);w.put(0);
  w.put(0);w.put(0);w.put(1);w.put(0);w.end(at);
 }else{
  at=w.begin(0x00100004u);w.put(key?0xffffffffu:ref);for(unsigned i=1;i<15;++i)w.put(0);w.put(key?0u:1u);w.put(0);w.end(at);
 }
 at=w.begin(0x11);w.addr(0);w.put(2);
 for(unsigned i=0;i<34;++i){
  if(i>=2u){for(unsigned j=0;j<15;++j)w.put(0);continue;}
  const uint64_t luma=a.recon+uint64_t(i)*r.slot,chroma=luma+r.luma,meta=chroma+r.chroma;
  w.addr(luma);w.put(r.pitch);w.addr(chroma);w.put(r.pitch/2u);w.put(0);w.put(0);w.put(0);w.put(1);
  w.addr(meta);w.put(1024);w.put(1024u+22528u);w.put(0);
 }
 for(unsigned i=0;i<34u*15u+6u;++i)w.put(0);
 w.end(at);
 at=w.begin(0x12);w.put(0);w.addr(a.bitstream);w.put(N48V_ENC_MAX_OUTPUT);w.put(0);w.end(at);
 at=w.begin(0x15);w.put(0);w.addr(a.feedback);w.put(16);w.put(EncFeedbackWords*4u);w.end(at);
 at=w.begin(0x10);w.put(0);w.put(0);w.put(0);w.end(at);
 at=w.begin(0x14);w.put(0);w.put(0);w.put(0);w.put(0);w.end(at);
 at=w.begin(0xc);w.put(0);w.put(0);w.put(0);w.put(0);w.put(0);w.put(ten?1u:0u);w.put(ten?1u:0u);w.end(at);
 at=w.begin(0xd);w.put(0);w.put(1);w.put(0);w.put(0);w.put(ten?1u:0u);w.end(at);
 w.op(0x01000003u);
 return encTail(w,size);
}
// REVIEW 955-END
