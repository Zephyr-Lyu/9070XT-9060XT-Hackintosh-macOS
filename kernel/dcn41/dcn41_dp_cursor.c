#include "dcn41_dp_cursor.h"
#include "dcn41_dp_target.h"
/* Linux v6.16 hubp32_cursor_set_attributes, hubp401_cursor_set_position,
 * dpp401 cursor functions and optc3_lock/optc1_unlock. Register fields pinned
 * by reference/dcn_4_1_0_{offset,sh_mask}.h. No HDMI pipe2 access. */
static const uint32_t base[2]={0x679u,0x90du},cm[2]={0xcf1u,0x1132u};
static const uint32_t settings[2]={0x653u,0x8e7u},mall[2]={0x5f7u,0x88bu};
uint32_t dcn41_dp_cursor_mask(uint32_t seg,uint32_t off,bool wr){
 unsigned i;if(!wr&&seg==1&&(off==0x70u||off==0x7bu))return 0xffffffffu;
 if(seg!=2)return 0;
 if(!wr&&off==0x527u)return 0x100fu;
 for(i=0;i<2;i++){
  if(off==base[i])return 0x1f131715u;
  if(off==base[i]+1)return 0xffffffffu;
  if(off==base[i]+2)return 0xffffu;
  if(off==base[i]+3)return 0x01ff01ffu;
  if(off==base[i]+4)return 0x3fffffffu;
  if(off==base[i]+5)return 0x00ff00ffu;
  if(off==base[i]+6)return 1u; /* no stereo */
  if(off==base[i]+7)return 0x3fffu;
  if(off==cm[i])return wr?0xffu:0x100ffu;
  if(off==cm[i]+3||off==cm[i]+4)return 0xffffffffu;
  if(off==cm[i]+5)return wr?3u:15u;
  if(off==settings[i])return 0x3ffu;
  if(off==mall[i])return 4u;
 }
 if(off==0x1b90u)return 0x0e000000u; /* GLOBAL_CONTROL2 lock select */
 if(off==0x1b89u)return wr?1u:0x101u;
 if(!wr&&off==0x1b4du)return 0xffffffu;
 if(!wr&&off==0x1b9eu)return 0x100u;
 return 0;
}
uint32_t dcn41_dp_cursor_status_mask(uint32_t seg,uint32_t off){
 if(seg!=2)return 0;
 if(off==cm[0]||off==cm[1])return 0x10000u;
 return off==0x1b89u?0x100u:0;
}
static bool bad(struct dcn41_dp_cursor*s,unsigned reason){if(!s->first_error)s->first_error=reason;s->state=5;return false;}
static bool readv(struct dcn41_dp_cursor*s,uint32_t off,uint32_t*v){
 return s->io.guard(s->io.ctx)&&dcn41_dp_cursor_mask(2,off,false)&&s->io.read(s->io.ctx,2,off,v);
}
static bool update(struct dcn41_dp_cursor*s,uint32_t off,uint32_t mask,uint32_t bits){
 uint32_t v=0,r=0;const uint32_t allowed=dcn41_dp_cursor_mask(2,off,true);
 if(!allowed||(mask&~allowed)||(bits&~mask)||!readv(s,off,&v))return bad(s,2);
 s->mutation_attempted=true;
 if(!s->io.guard(s->io.ctx)||!s->io.write(s->io.ctx,2,off,((v&~mask)|bits)&~dcn41_dp_cursor_status_mask(2,off)))return bad(s,3);
 if(!readv(s,off,&r)||(r&mask)!=bits)return bad(s,4);
 return true;
}
static bool lock_group(struct dcn41_dp_cursor*s){
 uint32_t v=0;
 /* A preceding paired flip releases REQUEST before hardware STATUS drops.
  * CPU serialization alone does not make that propagation instantaneous. */
 for(unsigned i=0;i<11;i++){
  if(!readv(s,0x1b89,&v)||(v&1u))return bad(s,5);
  if(!(v&0x100u))break;
  if(i==10)return bad(s,6);s->io.delay_us(s->io.ctx,1);
 }
 if(!update(s,0x1b90,0x0e000000u,0)||!update(s,0x1b89,1,1))return false;
 for(unsigned i=0;i<11;i++){if(!readv(s,0x1b89,&v))return bad(s,2);if(v&0x100u)return true;if(i<10)s->io.delay_us(s->io.ctx,1);}
 return bad(s,6);
}
static bool stamp(struct dcn41_dp_cursor*s,uint64_t now){
 if(!now||now<s->last_us||now>UINT64_MAX-250000u)return bad(s,7);
 s->last_us=now;s->deadline_us=now+250000u;return true;
}
static uint32_t cursor_dst_offset(const struct dcn41_dp_cursor*s,uint32_t x){
 const uint32_t clk=s->pixel_khz>DCN41_DP_TARGET_PIXEL_KHZ?s->pixel_khz:DCN41_DP_TARGET_PIXEL_KHZ;
 return (uint32_t)((uint64_t)x*50000u/clk);
}
static bool capture_storage(struct dcn41_dp_cursor*s,const struct dcn41_dp_cursor_io*io,
 const uint64_t mc[4],uint64_t old_mc){
 uint32_t v=0;
 if(!s||!io||!io->read||!io->write||!io->guard||!io->delay_us||!mc||s->state)return false;
 s->io=*io;
 // Config evidence v2:100MHz XTAL / GLOBAL_TIMER_REFDIV2=50MHz.
 if(!s->io.guard(s->io.ctx)||!s->io.read(s->io.ctx,1,0x7bu,&v)||v!=0x120264u||
    !s->io.guard(s->io.ctx)||!s->io.read(s->io.ctx,1,0x70u,&v)||v!=0x1186a0u||
    !readv(s,0x527u,&v)||(v&0x100fu)!=0x1002u)return false;
 for(unsigned i=0;i<4;i++){
  if(!mc[i]||(mc[i]&8191u)||mc[i]>(1ull<<48)-65536u)return false;
  for(unsigned j=0;j<i;j++)if(mc[i]<mc[j]+65536u&&mc[j]<mc[i]+65536u)return false;
  if(old_mc&&mc[i]<old_mc+65536u&&old_mc<mc[i]+65536u)return false;
  s->mc[i]=mc[i];
 }
 return true;
}
/* No active engine or latched/pending cursor update may be passed off as a
 * software source. A controller-wide lease excludes another writer between
 * these observations and the later two-frame retirement. */
static bool disabled_pair(struct dcn41_dp_cursor*s){
 uint32_t v=0;
 if(!readv(s,0x1b89u,&v)||(v&0x101u)||!readv(s,0x1b9eu,&v)||(v&0x100u))return false;
 for(unsigned i=0;i<2;i++)
  if(!readv(s,base[i],&v)||(v&1u)||!readv(s,cm[i],&v)||(v&0x10001u))return false;
 return true;
}
bool dcn41_dp_cursor_capture(struct dcn41_dp_cursor*s,const struct dcn41_dp_cursor_io*io,
 const uint64_t mc[4],uint64_t old_mc,uint32_t mode,uint32_t w,uint32_t h){
 uint32_t lo=0,hi=0,v=0,sz=0,mat=0;
 if(!old_mc||old_mc>=(1ull<<48)||mode!=2||!w||!h||w>128||h>128||
    !capture_storage(s,io,mc,old_mc))return false;
 if(!readv(s,base[0]+1,&lo)||!readv(s,base[0]+2,&hi)||
    (((uint64_t)(hi&0xffffu)<<32)|lo)!=old_mc||!readv(s,base[0],&v)||
    (v&0x1714u)!=0x204u||!readv(s,base[0]+3,&sz)||
    (sz&0x01ff01ffu)!=(w<<16|h)||!readv(s,cm[0],&s->cm_control)||
    (s->cm_control&0x10070u)!=0x20u||!readv(s,cm[0]+3,&s->fp_gy)||
    !readv(s,cm[0]+4,&s->fp_rb)||s->fp_gy!=0x3c00u||s->fp_rb!=0x3c00u||
    !readv(s,cm[0]+5,&mat)||(mat&15u))return false;
 s->cm_control&=0xfeu; /* inherit actual expansion/ROM/alpha/inversion, mode2 */
 s->captured_disabled=false;s->active_set=2u;s->state=1;return true;
}
bool dcn41_dp_cursor_capture_disabled(struct dcn41_dp_cursor*s,const struct dcn41_dp_cursor_io*io,
 const uint64_t mc[4]){
 if(!capture_storage(s,io,mc,0)||!disabled_pair(s))return false;
 /* Explicit NEW target contract, not an invented old image/color capture.
  * Same convertCursorImage premultiplied ARGB mode2 used by FB3, previously
  * visually confirmed by the user. Saved FB3 readback is CM0=0xa5 (enable1)
  * in card-data/dp120-boot-failure/current-driver.log. The source comment's
  * old Linux capture was not found: alpha/invert bits are justified by that
  * same-card FB3 contract, not attributed to Linux's attribute function.
  * Linux dpp401 sets mode2/ROM0/expansion0 and RGB matrix bypass; identity
  * FP16 scale/bias and alpha/invert preserve the established converted pixels.
  * The first submit writes the target after the modeset, never here. */
 s->cm_control=0xa4u;s->fp_gy=0x3c00u;s->fp_rb=0x3c00u;
 s->captured_disabled=true;s->active_set=2u;s->state=1;return true;
}
bool dcn41_dp_cursor_disable_old(struct dcn41_dp_cursor*s,uint64_t now){
 if(!s||s->state!=1||!stamp(s,now))return false;
 if(s->captured_disabled){
  /* There is nothing to turn off. Re-observe both engines and wait two
   * genuinely advancing OTG0 frames; do not acquire a hardware lock/write. */
  if(!disabled_pair(s)||!readv(s,0x1b4d,&s->frame))return bad(s,8);
  s->frame&=0xffffffu;s->position_only=false;s->state=2;return true;
 }
 if(!readv(s,0x1b4d,&s->frame)||!lock_group(s)||!update(s,base[0],1,0)||
    !update(s,cm[0],1,0)||!update(s,0x1b89,1,0)||!readv(s,0x1b4d,&s->frame))return bad(s,8);
 s->frame&=0xffffffu;s->position_only=false;s->state=2;return true;
}
bool dcn41_dp_cursor_disable_private(struct dcn41_dp_cursor*s,uint64_t now){
 if(!s||s->state!=3||!s->old_retired||!stamp(s,now))return false;
 if(!lock_group(s))return false;
 for(unsigned i=0;i<2;i++)
  if(!update(s,base[i],1,0)||!update(s,cm[i],1,0))return false;
 if(!update(s,0x1b89,1,0)||!readv(s,0x1b4d,&s->frame))return bad(s,8);
 s->frame&=0xffffffu;s->position_only=false;s->state=6;return true;
}
bool dcn41_dp_cursor_poll(struct dcn41_dp_cursor*s,uint64_t now){
 uint32_t a=0,b=0,v=0;if(!s||s->state==5||s->state<2)return false;
 if(!now||now<s->last_us)return bad(s,7);s->last_us=now;
 if(!s->io.guard(s->io.ctx))return bad(s,1);
 if(s->state==3||s->state==7)return true;
 if(now>=s->deadline_us)return bad(s,9);
 if(!readv(s,0x1b4d,&a)||!readv(s,0x1b89,&v))return bad(s,2);
 if(v&0x101u)return false;
 if(!readv(s,0x1b9e,&v))return bad(s,2);if(v&0x100u)return false;
 for(unsigned i=0;i<(s->state==2&&!s->captured_disabled?1u:2u);i++){
  if(!readv(s,cm[i],&v))return bad(s,2);if(v&0x10000u)return false;
  if(s->state==2||s->state==6){if(v&1u)return bad(s,4);if(!readv(s,base[i],&v)||v&1u)return bad(s,4);}
  else{
   const struct dcn41_dp_cursor_image*p=&s->submitted[i];uint32_t lo=0,hi=0;
   if((v&0xffu)!=(s->cm_control|(p->visible?1u:0u))||
      !readv(s,base[i]+1,&lo)||!readv(s,base[i]+2,&hi)||
      (((uint64_t)(hi&0xffffu)<<32)|lo)!=p->mc)return bad(s,4);
   /* A fresh source had no old color pipeline to inherit. Verify the
    * programmed identity and matrix CURRENT after the latch, not only
    * register shadow readback while holding the update lock. */
   if(!readv(s,cm[i]+3,&v)||v!=s->fp_gy||!readv(s,cm[i]+4,&v)||v!=s->fp_rb||
      !readv(s,cm[i]+5,&v)||(v&15u)||!readv(s,mall[i],&v)||(v&4u))return bad(s,4);
  }
 }
 if(!readv(s,0x1b4d,&b))return bad(s,2);a&=0xffffffu;b&=0xffffffu;
 if(a!=b)return false;uint32_t delta=(b-s->frame)&0xffffffu;
 if(delta>=0x800000u)return bad(s,7);if(delta<(s->position_only?1u:2u))return false;
 if(s->state==6){s->active_set=2u;s->state=7;return true;}
 if(s->state==2)s->old_retired=true;else s->active_set=s->pending_set;
 s->state=3;return true;
}
bool dcn41_dp_cursor_submit(struct dcn41_dp_cursor*s,unsigned set,const struct dcn41_dp_cursor_image p[2],uint64_t seq,uint64_t now){
 if(!s||!p||s->state!=3||!s->old_retired||set>1||set==s->active_set||!seq||seq<=s->sequence)return false;
 for(unsigned i=0;i<2;i++)if(p[i].mc!=s->mc[set*2+i]||!p[i].width||p[i].width>128||!p[i].height||p[i].height>128||
  p[i].x>=1920||p[i].y>=2160||p[i].hot_x>=p[i].width||p[i].hot_y>=p[i].height)return false;
 if(!stamp(s,now)||!readv(s,0x1b4d,&s->frame)||!lock_group(s))return false;
 for(unsigned i=0;i<2;i++){
  const unsigned w=p[i].width,h=p[i].height;const unsigned lpc=w<=32?4u:w<=64?3u:2u;
  const uint32_t ctl=4u|(2u<<8)|(1u<<16)|(lpc<<24)|(p[i].visible?1u:0u);
  /* Private slots are VRAM allocations; the owner has no MALL reservation.
   * Size alone does not grant cursor cache ownership. Fetch via normal HUBP
   * prefetch using the DML cursor-inclusive plan, with MALL disabled. */
  if(!update(s,base[i]+2,0xffffu,(uint32_t)(p[i].mc>>32))||
     !update(s,base[i]+1,0xffffffffu,(uint32_t)p[i].mc)||
     !update(s,base[i]+3,0x01ff01ffu,w<<16|h)||
     !update(s,base[i]+4,0x3fffffffu,p[i].x<<15|p[i].y)||
     !update(s,base[i]+5,0x00ff00ffu,(p[i].hot_x<<16)|p[i].hot_y)||!update(s,base[i]+6,1,0)||
     !update(s,base[i]+7,0x3fffu,cursor_dst_offset(s,p[i].x))||
     !update(s,settings[i],0x3ffu,0x300u)||!update(s,mall[i],4,0)||
     !update(s,base[i],0x1f131715u,ctl)||!update(s,cm[i]+3,0xffffffffu,s->fp_gy)||
     !update(s,cm[i]+4,0xffffffffu,s->fp_rb)||!update(s,cm[i]+5,3,0)||
     !update(s,cm[i],0xffu,s->cm_control|(p[i].visible?1u:0u)))return false;
  s->submitted[i]=p[i];
 }
 if(!update(s,0x1b89,1,0)||!readv(s,0x1b4d,&s->frame))return bad(s,2);
 s->frame&=0xffffffu;s->pending_set=set;s->sequence=seq;s->position_only=false;s->state=4;return true;
}
/* A normal pointer move leaves both immutable image allocations untouched.
 * The old shadow image is exactly the currently retired pair; only local
 * recout coordinates/deadline/enable change under the same OTG0 latch. */
bool dcn41_dp_cursor_move(struct dcn41_dp_cursor*s,const struct dcn41_dp_cursor_image p[2],uint64_t seq,uint64_t now){
 if(!s||!p||s->state!=3||s->active_set>1||!seq||seq<=s->sequence)return false;
 for(unsigned i=0;i<2;i++)if(p[i].mc!=s->submitted[i].mc||p[i].width!=s->submitted[i].width||
  p[i].height!=s->submitted[i].height||p[i].x>=1920||p[i].y>=2160||
  p[i].hot_x>=p[i].width||p[i].hot_y>=p[i].height)return false;
 if(!stamp(s,now)||!lock_group(s))return false;
 for(unsigned i=0;i<2;i++){
  if(!update(s,base[i]+4,0x3fffffffu,p[i].x<<15|p[i].y)||
     !update(s,base[i]+7,0x3fffu,cursor_dst_offset(s,p[i].x)))return false;
  if((p[i].hot_x!=s->submitted[i].hot_x||p[i].hot_y!=s->submitted[i].hot_y)&&
     !update(s,base[i]+5,0x00ff00ffu,(p[i].hot_x<<16)|p[i].hot_y))return false;
  if(p[i].visible!=s->submitted[i].visible&&
     (!update(s,base[i],1,p[i].visible?1u:0u)||!update(s,cm[i],1,p[i].visible?1u:0u)))return false;
  s->submitted[i]=p[i];
 }
 if(!update(s,0x1b89,1,0)||!readv(s,0x1b4d,&s->frame))return bad(s,2);
 s->frame&=0xffffffu;s->pending_set=s->active_set;s->sequence=seq;s->position_only=true;s->state=4;return true;
}
static bool single_bad(struct dcn41_dp_cursor_single*s){s->state=3;return false;}
bool dcn41_dp_cursor_restore_single(struct dcn41_dp_cursor_single*s,
 const struct dcn41_dp_cursor_io*io,const struct dcn41_dp_cursor_image*p,
 uint32_t color,uint32_t pixel_khz,uint64_t now){
 uint32_t v=0;
 if(!s||s->state||!io||!io->read||!io->write||!io->guard||!io->delay_us||!p)return false;
 /* The single-pipe source profile is the archived 4K60 pixel clock, not the
  * 120/160 target. Original CM expansion/alpha/inversion bits are retained. */
 if(!p->mc||(p->mc&8191u)||p->mc>(1ull<<48)-65536u||!p->width||p->width>128||
    !p->height||p->height>128||p->x>=3840||p->y>=2160||pixel_khz<500000u||pixel_khz>650000u||
    (color&~0xffu)||(color&0x70u)!=0x20u)return false;
 s->hw.io=*io;s->image=*p;s->hw.cm_control=color&0xfeu;
 if(!stamp(&s->hw,now)||!io->guard(io->ctx)||
    !io->read(io->ctx,1,0x7bu,&v)||v!=0x120264u||
    !io->read(io->ctx,1,0x70u,&v)||v!=0x1186a0u||
    !readv(&s->hw,0x527u,&v)||(v&0x100fu)!=0x1002u||
    !readv(&s->hw,0x1b89u,&v)||(v&0x101u)||
    !readv(&s->hw,0x1b9eu,&v)||(v&0x100u)||
    !readv(&s->hw,base[0],&v)||(v&1u)||
    !readv(&s->hw,cm[0],&v)||(v&0x10001u))return single_bad(s);
 s->control=4u|(2u<<8)|(1u<<16)|((p->width<=32?4u:p->width<=64?3u:2u)<<24);
 if(!lock_group(&s->hw)||
    !update(&s->hw,base[0]+2,0xffffu,(uint32_t)(p->mc>>32))||
    !update(&s->hw,base[0]+1,0xffffffffu,(uint32_t)p->mc)||
    !update(&s->hw,base[0]+3,0x01ff01ffu,p->width<<16|p->height)||
    !update(&s->hw,base[0]+4,0x3fffffffu,p->x<<15|p->y)||
    !update(&s->hw,base[0]+5,0x00ff00ffu,0)||!update(&s->hw,base[0]+6,1,0)||
    !update(&s->hw,base[0]+7,0x3fffu,(uint32_t)((uint64_t)p->x*50000u/pixel_khz))||
    !update(&s->hw,settings[0],0x3ffu,0x300u)||!update(&s->hw,mall[0],4,0)||
    !update(&s->hw,base[0],0x1f131715u,s->control|(p->visible?1u:0u))||
    !update(&s->hw,cm[0]+3,0xffffffffu,0x3c00u)||
    !update(&s->hw,cm[0]+4,0xffffffffu,0x3c00u)||!update(&s->hw,cm[0]+5,3,0)||
    !update(&s->hw,cm[0],0xffu,s->hw.cm_control|(p->visible?1u:0u))||
    !update(&s->hw,0x1b89u,1,0)||!readv(&s->hw,0x1b4du,&s->hw.frame))return single_bad(s);
 s->hw.frame&=0xffffffu;s->state=1;return true;
}
bool dcn41_dp_cursor_poll_single(struct dcn41_dp_cursor_single*s,uint64_t now){
 uint32_t a=0,b=0,v=0,lo=0,hi=0;
 if(!s||s->state!=1)return s&&s->state==2;
 if(!now||now<s->hw.last_us||now>=s->hw.deadline_us||!s->hw.io.guard(s->hw.io.ctx))return single_bad(s);
 s->hw.last_us=now;
 if(!readv(&s->hw,0x1b4du,&a)||!readv(&s->hw,0x1b89u,&v))return single_bad(s);
 if(v&0x101u)return false;
 if(!readv(&s->hw,0x1b9eu,&v))return single_bad(s);if(v&0x100u)return false;
 if(!readv(&s->hw,cm[0],&v))return single_bad(s);if(v&0x10000u)return false;
 if((v&0xffu)!=(s->hw.cm_control|(s->image.visible?1u:0u))||
    !readv(&s->hw,base[0],&v)||(v&0x1f131715u)!=(s->control|(s->image.visible?1u:0u))||
    !readv(&s->hw,base[0]+1,&lo)||!readv(&s->hw,base[0]+2,&hi)||
    (((uint64_t)(hi&0xffffu)<<32)|lo)!=s->image.mc||
    !readv(&s->hw,base[0]+3,&v)||(v&0x01ff01ffu)!=(s->image.width<<16|s->image.height)||
    !readv(&s->hw,base[0]+4,&v)||(v&0x3fffffffu)!=(s->image.x<<15|s->image.y)||
    !readv(&s->hw,cm[0]+3,&v)||v!=0x3c00u||!readv(&s->hw,cm[0]+4,&v)||v!=0x3c00u||
    !readv(&s->hw,cm[0]+5,&v)||(v&15u)||!readv(&s->hw,mall[0],&v)||(v&4u)||
    !readv(&s->hw,0x1b4du,&b))return single_bad(s);
 a&=0xffffffu;b&=0xffffffu;if(a!=b)return false;
 const uint32_t delta=(b-s->hw.frame)&0xffffffu;
 if(delta>=0x800000u)return single_bad(s);if(delta<2)return false;
 s->state=2;return true;
}
