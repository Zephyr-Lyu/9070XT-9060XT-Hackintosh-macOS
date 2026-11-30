/* Streaming adaptation of ref/vcn48-client-935/h264.c (byte-identical to
 * the Task 58 parser). The batch oracle is compiled separately, unmodified. */
/* Application-side H.264 parser/DPB for the IOKit test client. No decoder library.
 * Progressive AVC 8-bit 4:2:0, Annex B; rejects unsupported FMO/fields/data partitions.
 * Parses every slice header; permits per-slice list modifications and QP changes.
 * The first slice's lists are exported for API validation; firmware reads each
 * slice's actual list/weight syntax. Marking must agree across slices. */
#include "h264_stream.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <limits.h>
struct bits {uint8_t*p;size_t n,at;int bad;};
static unsigned get(struct bits*b,unsigned n){
 if(n>32||b->at>b->n*8||n>b->n*8-b->at){b->bad=1;return 0;}
 unsigned v=0;while(n--){v=(v<<1)|((b->p[b->at/8]>>(7-b->at%8))&1);++b->at;}return v;
}
static unsigned ue(struct bits*b){unsigned z=0;while(!b->bad&&!get(b,1)){if(++z>30){b->bad=1;return 0;}}return ((1u<<z)-1)+get(b,z);}
static int se(struct bits*b){unsigned v=ue(b);return (v&1)?(int)((v+1)/2):-(int)(v/2);}
static int more(struct bits*b){if(b->at>=b->n*8)return 0;size_t at=b->at;int rest=get(b,1)!=1;while(b->at<b->n*8)rest|=get(b,1)!=0;b->at=at;return rest;}
static struct bits rbsp(const uint8_t*p,size_t n){
 struct bits b={0};b.p=malloc(n?n:1);if(!b.p){b.bad=1;return b;}
 unsigned zeros=0;for(size_t i=1;i<n;++i){unsigned v=p[i];if(zeros==2&&v==3){if(i+1>=n||p[i+1]>3)b.bad=1;zeros=0;continue;}b.p[b.n++]=(uint8_t)v;zeros=v==0?zeros+1:0;if(zeros>2)zeros=2;}return b;
}
static const uint8_t di4[16]={6,13,13,20,20,20,28,28,28,28,32,32,32,37,37,42};
static const uint8_t de4[16]={10,14,14,20,20,20,24,24,24,24,27,27,27,30,30,34};
static const uint8_t di8[64]={6,10,10,13,11,13,16,16,16,16,18,18,18,18,18,23,23,23,23,23,23,25,25,25,25,25,25,25,27,27,27,27,27,27,27,27,29,29,29,29,29,29,29,31,31,31,31,31,31,33,33,33,33,33,36,36,36,36,38,38,38,40,40,42};
static const uint8_t de8[64]={9,13,13,15,13,15,17,17,17,17,19,19,19,19,19,21,21,21,21,21,21,22,22,22,22,22,22,22,24,24,24,24,24,24,24,24,25,25,25,25,25,25,25,27,27,27,27,27,27,28,28,28,28,28,30,30,30,30,32,32,32,33,33,35};
static void scale(struct bits*b,uint8_t*out,unsigned n,const uint8_t*def){int last=8,next=8;for(unsigned j=0;j<n;++j){if(next){int d=se(b);if(d< -128||d>127)b->bad=1;next=(last+d+256)%256;if(!j&&!next){memcpy(out,def,n);return;}}out[j]=(uint8_t)(next?next:last);last=out[j];}}
struct sps {int valid;unsigned id,profile,level,w,h,wm,hm,logf,poct,logp,refs,flags,cycle;int nonref,topbottom,offset[256];uint8_t s4[6][16],s8[2][64];};
struct pps {int valid;unsigned id,sid,flags,l0,l1;int qp,qs,cq,cq2;uint8_t s4[6][16],s8[2][64];};
struct mark {unsigned op,a,b;};
struct slice {unsigned first,type,pps,frame,ref,idr,idrid,lsb,l0,l1,longidr,adaptive,nmark,nmod[2];int delta[2],bottom;struct mark marks[64],mods[2][64];};
struct dpb {int valid,longterm;unsigned frame,idx,slot;int poc,bottom;uint64_t fence;};
struct parser {struct sps s[32];struct pps p[256];struct dpb dpb[17];struct slice current;struct sps*sp;struct pps*pp;int64_t pocmsb,prevlsb,frameoffset;unsigned prevframe;struct n48_h264_picture frame;struct n48v_create config;uint64_t count;};
static int parsesps(struct parser*r,struct bits*b){
 struct sps s={0};s.profile=get(b,8);get(b,8);s.level=get(b,8);s.id=ue(b);if(s.id>=32)return 0;
 memset(s.s4,16,sizeof s.s4);memset(s.s8,16,sizeof s.s8);
 if(s.profile==100){if(ue(b)!=1||ue(b)!=0||ue(b)!=0||get(b,1))return 0;
  if(get(b,1))for(unsigned i=0;i<8;++i){uint8_t*dst=i<6?s.s4[i]:s.s8[i-6];const uint8_t*def=i<6?(i<3?di4:de4):(i==6?di8:de8);unsigned n=i<6?16:64;
   if(get(b,1))scale(b,dst,n,def);else if(i==0||i==3||i>=6)memcpy(dst,def,n);else memcpy(dst,s.s4[i-1],n);}
 }else if(s.profile!=66&&s.profile!=77)return 0;
 s.logf=ue(b);s.poct=ue(b);if(s.logf>12||s.poct>2)return 0;
 if(!s.poct){s.logp=ue(b);if(s.logp>12)return 0;}
 else if(s.poct==1){s.flags|=get(b,1)<<3;s.nonref=se(b);s.topbottom=se(b);s.cycle=ue(b);if(s.cycle>255)return 0;for(unsigned i=0;i<s.cycle;++i)s.offset[i]=se(b);}
 s.refs=ue(b);if(s.refs>16)return 0;s.flags|=get(b,1)<<4;s.wm=ue(b)+1;s.hm=ue(b)+1;
 if(!get(b,1)||s.wm>256||s.hm>144)return 0;s.flags|=4;s.flags|=get(b,1);
 s.w=s.wm*16;s.h=s.hm*16;
 if(get(b,1)){unsigned left=ue(b),right=ue(b),top=ue(b),bottom=ue(b);if(left||top||right>=s.w/2||bottom>=s.h/2)return 0;s.w-=2*right;s.h-=2*bottom;}
 // VUI is not needed to decode; JSON supplies timestamps, no HRD scheduling here.
 if(b->bad)return 0;s.valid=1;r->s[s.id]=s;return 1;
}
static int parsepps(struct parser*r,struct bits*b){
 struct pps p={0};p.id=ue(b);p.sid=ue(b);if(p.id>=256||p.sid>=32||!r->s[p.sid].valid)return 0;
 struct sps*s=&r->s[p.sid];memcpy(p.s4,s->s4,sizeof p.s4);memcpy(p.s8,s->s8,sizeof p.s8);
 p.flags=get(b,1)<<8;p.flags|=get(b,1)<<7;if(ue(b))return 0;
 p.l0=ue(b);p.l1=ue(b);p.flags|=get(b,1)<<6;p.flags|=get(b,2)<<4;
 p.qp=se(b);p.qs=se(b);p.cq=se(b);p.cq2=p.cq;
 p.flags|=get(b,1)<<3;p.flags|=get(b,1)<<2;p.flags|=get(b,1)<<1;
 if(more(b)){p.flags|=get(b,1);if(get(b,1))for(unsigned i=0;i<6+2*(p.flags&1);++i){uint8_t*dst=i<6?p.s4[i]:p.s8[i-6];const uint8_t*def=i<6?(i<3?di4:de4):(i==6?di8:de8);
   if(get(b,1))scale(b,dst,i<6?16:64,def);else if(i!=0&&i!=3&&i<6)memcpy(dst,p.s4[i-1],16);}
  p.cq2=se(b);
 }
 if(b->bad||p.l0>31||p.l1>31||p.qp< -26||p.qp>25||p.qs< -26||p.qs>25||p.cq< -12||p.cq>12||p.cq2< -12||p.cq2>12)return 0;p.valid=1;r->p[p.id]=p;return 1;
}
static int parseslice(struct parser*r,struct bits*b,unsigned header,struct slice*q){
 memset(q,0,sizeof *q);q->ref=(header>>5)&3;q->idr=(header&31)==5;q->first=ue(b);unsigned st=ue(b);if(st>9)return 0;q->type=st%5;if(q->type>2)return 0;q->pps=ue(b);
 if(q->pps>=256||!r->p[q->pps].valid)return 0;struct pps*p=&r->p[q->pps];struct sps*s=&r->s[p->sid];r->sp=s;r->pp=p;
 q->frame=get(b,s->logf+4);if(q->idr)q->idrid=ue(b);
 if(!s->poct){q->lsb=get(b,s->logp+4);if(p->flags&128)q->bottom=se(b);}
 if(s->poct==1&&!(s->flags&8)){q->delta[0]=se(b);if(p->flags&128)q->delta[1]=se(b);}
 if(p->flags&2)ue(b);
 if(q->type==1)get(b,1);
 q->l0=q->type!=2?p->l0+1:0;q->l1=q->type==1?p->l1+1:0;
 if(q->type!=2&&get(b,1)){q->l0=ue(b)+1;if(q->type==1)q->l1=ue(b)+1;}
 if(q->l0>32||q->l1>32)return 0;
 for(unsigned list=0;list<(q->type==1?2u:q->type==0?1u:0u);++list)if(get(b,1)){
  for(unsigned k=0;;++k){unsigned op=ue(b);if(op==3)break;if(k==64||op>2)return 0;struct mark*m=&q->mods[list][q->nmod[list]++];m->op=op;m->a=ue(b);}
 }
 if(((p->flags&64)&&q->type==0)||(((p->flags>>4)&3)==1&&q->type==1)){
  unsigned y=ue(b),c=ue(b);if(y>7||c>7)return 0;
  for(unsigned list=0;list<(q->type==1?2u:1u);++list)for(unsigned i=0;i<(list?q->l1:q->l0);++i){if(get(b,1)){se(b);se(b);}if(get(b,1))for(unsigned j=0;j<2;++j){se(b);se(b);}}
 }
 if(q->ref){if(q->idr){get(b,1);q->longidr=get(b,1);}else if((q->adaptive=get(b,1))){
  for(unsigned k=0;;++k){unsigned op=ue(b);if(!op)break;if(k==64||op>6)return 0;struct mark*m=&q->marks[q->nmark++];m->op=op;
   if(op==1||op==3)m->a=ue(b);if(op==2)m->a=ue(b);if(op==3||op==6)m->b=ue(b);if(op==4)m->a=ue(b);
  }
 }}
 if((p->flags&256)&&q->type!=2){if(ue(b)>2)return 0;}
 int qp=se(b);if((int64_t)qp+p->qp+26<0||(int64_t)qp+p->qp+26>51)return 0;
 if(p->flags&8){unsigned db=ue(b);if(db>2)return 0;if(db!=1){int a=se(b),c=se(b);if(a< -6||a>6||c< -6||c>6)return 0;}}
 return !b->bad&&q->first<s->wm*s->hm;
}
static int picnum(const struct parser*r,const struct dpb*d,unsigned fn){return d->frame>fn?(int)d->frame-(1<<(r->sp->logf+4)):(int)d->frame;}
static int order(const struct parser*r,unsigned a,unsigned b,unsigned list,int poc,unsigned fn,unsigned type){
 const struct dpb*x=&r->dpb[a],*y=&r->dpb[b];if(x->longterm!=y->longterm)return !x->longterm;
 if(x->longterm)return x->idx<y->idx;
 if(type==0)return picnum(r,x,fn)>picnum(r,y,fn);
 int xfirst=list?x->poc>poc:x->poc<poc,yfirst=list?y->poc>poc:y->poc<poc;
 if(xfirst!=yfirst)return xfirst;
 return (list?xfirst:!xfirst)?x->poc<y->poc:x->poc>y->poc;
}
static int lists(struct parser*r,const struct slice*q,int poc,struct n48v_picture*p){
 unsigned slots[2][64]={{0}},n[2]={0};memset(p->list0,255,32);memset(p->list1,255,32);
 for(unsigned j=0;j<(q->type==1?2u:q->type==0?1u:0u);++j){
  for(unsigned i=0;i<17;++i)if(r->dpb[i].valid)slots[j][n[j]++]=i;
  for(unsigned i=1;i<n[j];++i){unsigned v=slots[j][i],k=i;while(k&&order(r,v,slots[j][k-1],j,poc,q->frame,q->type)){slots[j][k]=slots[j][k-1];--k;}slots[j][k]=v;}
 }
 if(q->type==1&&n[0]>1&&n[0]==n[1]&&!memcmp(slots[0],slots[1],n[0]*sizeof(unsigned))){unsigned v=slots[1][0];slots[1][0]=slots[1][1];slots[1][1]=v;}
 for(unsigned j=0;j<(q->type==1?2u:q->type==0?1u:0u);++j){
  int pred=(int)q->frame,max=1<<(r->sp->logf+4);unsigned pos=0;
  for(unsigned k=0;k<q->nmod[j];++k){struct mark m=q->mods[j][k];int wanted=-1;
   if(m.op<2){if(m.a>=(unsigned)max)return 0;pred=(pred+(m.op==0?-(int)(m.a+1):(int)(m.a+1))+max)%max;int pn=pred>(int)q->frame?pred-max:pred;
    for(unsigned i=0;i<17;++i)if(r->dpb[i].valid&&!r->dpb[i].longterm&&picnum(r,&r->dpb[i],q->frame)==pn)wanted=(int)i;
   }else for(unsigned i=0;i<17;++i)if(r->dpb[i].valid&&r->dpb[i].longterm&&r->dpb[i].idx==m.a)wanted=(int)i;
   if(wanted<0||pos>=32||n[j]>=63)return 0;
   for(unsigned i=n[j];i>pos;--i)slots[j][i]=slots[j][i-1];slots[j][pos++]=(unsigned)wanted;++n[j];
   unsigned dst=pos;for(unsigned i=pos;i<n[j];++i)if(slots[j][i]!=(unsigned)wanted)slots[j][dst++]=slots[j][i];n[j]=dst;
  }
  unsigned cnt=j?q->l1:q->l0;if(cnt>n[j])return 0;
  uint8_t*out=j?p->list1:p->list0;
  for(unsigned i=0;i<cnt;++i){unsigned z=0;while(z<p->ref_count&&p->refs[z].slot!=slots[j][i])++z;if(z==p->ref_count)return 0;out[i]=(uint8_t)z;}
 }
 p->l0_count=q->l0;p->l1_count=q->l1;return 1;
}
static int begin(struct parser*r,const struct slice*q){
 struct sps*s=r->sp;struct pps*p=r->pp;
 if(r->count==UINT64_MAX)return 0;
 if(q->idr){memset(r->dpb,0,sizeof r->dpb);r->pocmsb=r->prevlsb=r->frameoffset=0;r->prevframe=0;}
 if(r->count&&q->frame<r->prevframe &&
    __builtin_add_overflow(r->frameoffset, (int64_t)(1u<<(s->logf+4)), &r->frameoffset))return 0;
 int64_t top=0,bottom=0,msb=r->pocmsb;
 if(!s->poct){
  int64_t max=1u<<(s->logp+4);
  if(q->lsb<r->prevlsb&&r->prevlsb-q->lsb>=max/2){if(__builtin_add_overflow(msb,max,&msb))return 0;}
  else if(q->lsb>r->prevlsb&&q->lsb-r->prevlsb>max/2){if(__builtin_sub_overflow(msb,max,&msb))return 0;}
  if(__builtin_add_overflow(msb,(int64_t)q->lsb,&top)||__builtin_add_overflow(top,(int64_t)q->bottom,&bottom))return 0;
 }else if(s->poct==1){
  int64_t abs,expected=0;
  if(__builtin_add_overflow(r->frameoffset,(int64_t)q->frame,&abs))return 0;
  if(!q->ref&&abs>0)--abs;
  if(abs>0&&s->cycle){
   int64_t sum=0;for(unsigned i=0;i<s->cycle;++i)sum+=s->offset[i];
   if(__builtin_mul_overflow((abs-1)/s->cycle,sum,&expected))return 0;
   for(unsigned i=0;i<=(unsigned)((abs-1)%s->cycle);++i)
    if(__builtin_add_overflow(expected,(int64_t)s->offset[i],&expected))return 0;
  }
  if(!q->ref&&__builtin_add_overflow(expected,(int64_t)s->nonref,&expected))return 0;
  if(__builtin_add_overflow(expected,(int64_t)q->delta[0],&top)||
     __builtin_add_overflow(top,(int64_t)s->topbottom,&bottom)||
     __builtin_add_overflow(bottom,(int64_t)q->delta[1],&bottom))return 0;
 }else if(!q->idr){
  if(__builtin_add_overflow(r->frameoffset,(int64_t)q->frame,&top)||
     __builtin_mul_overflow(top,2LL,&top)||__builtin_sub_overflow(top,q->ref?0LL:1LL,&top))return 0;
  bottom=top;
 }
 int mm5=0;for(unsigned i=0;i<q->nmark;++i)if(q->marks[i].op==5)mm5=1;
 if(mm5){int64_t base=top<bottom?top:bottom;
  if(__builtin_sub_overflow(top,base,&top)||__builtin_sub_overflow(bottom,base,&bottom))return 0;
 }
 if(top<INT_MIN||top>INT_MAX||bottom<INT_MIN||bottom>INT_MAX)return 0;
 struct n48_h264_picture*f=&r->frame;memset(f,0,sizeof *f);
 struct n48v_picture*v=&f->request.pic;v->sps_flags=s->flags;v->pps_flags=p->flags;v->log2_frame_minus4=s->logf;v->poc_type=s->poct;v->log2_poc_minus4=s->logp;v->max_refs=s->refs;
 v->init_qp_minus26=p->qp;v->init_qs_minus26=p->qs;v->chroma_qp_offset=p->cq;v->second_chroma_qp_offset=p->cq2;v->default_l0_minus1=p->l0;v->default_l1_minus1=p->l1;
 v->frame_num=q->frame;v->flags=(q->idr?1:0)|(q->ref?2:0)|(mm5?4:0);v->poc[0]=(int)top;v->poc[1]=(int)bottom;v->slice_type=q->type;f->display_poc=(int)(top<bottom?top:bottom);
 for(unsigned i=0;i<17;++i)if(r->dpb[i].valid){if(v->ref_count>=16)return 0;struct dpb*d=&r->dpb[i];struct n48v_ref*ref=&v->refs[v->ref_count++];ref->slot=i;ref->frame_num=d->longterm?d->idx:d->frame;ref->poc[0]=d->poc;ref->poc[1]=d->bottom;ref->long_term=d->longterm;ref->fence=d->fence;}
 unsigned slot=0;while(slot<=s->refs&&r->dpb[slot].valid)++slot;if(slot>s->refs)return 0;v->slot=slot;
 memcpy(v->scaling4,p->s4,sizeof v->scaling4);memcpy(v->scaling8,p->s8,sizeof v->scaling8);
 if(!lists(r,q,(int)top,v))return 0;
 f->request.version=1;f->request.fence=r->count+1;
 f->request.output_pitch=(s->w+255)&~255u;f->request.output_chroma_offset=(f->request.output_pitch*s->h+4095)&~4095u;
 if(!r->count)r->config=(struct n48v_create){1,1,s->w,s->h,s->profile,s->level,s->refs+1,0};
 else if(r->config.width!=s->w||r->config.height!=s->h||r->config.profile!=s->profile||r->config.level!=s->level||r->config.max_dpb!=s->refs+1)return 0;
 r->current=*q;if(q->ref){r->pocmsb=msb;r->prevlsb=q->lsb;}return 1;
}
static int finish(struct parser*r){
 struct n48_h264_picture*f=&r->frame;struct slice*q=&r->current;struct sps*s=r->sp;
 if(!f->slices)return 0;int lt=q->idr&&q->longidr;unsigned ltidx=0;int mm5=0;
 if(q->ref){
  if(!q->idr&&q->adaptive)for(unsigned k=0;k<q->nmark;++k){struct mark m=q->marks[k];int pn=(int)q->frame-(int)(m.a+1);
   if(m.op==1||m.op==3){int found=-1;for(unsigned i=0;i<17;++i)if(r->dpb[i].valid&&!r->dpb[i].longterm&&picnum(r,&r->dpb[i],q->frame)==pn)found=(int)i;if(found<0)return 0;
    if(m.op==1)r->dpb[found].valid=0;else {if(m.b>15)return 0;for(unsigned i=0;i<17;++i)if(r->dpb[i].longterm&&r->dpb[i].idx==m.b)r->dpb[i].valid=0;r->dpb[found].longterm=1;r->dpb[found].idx=m.b;}}
   else if(m.op==2){for(unsigned i=0;i<17;++i)if(r->dpb[i].longterm&&r->dpb[i].idx==m.a)r->dpb[i].valid=0;}
   else if(m.op==4){for(unsigned i=0;i<17;++i)if(r->dpb[i].longterm&&r->dpb[i].idx>=m.a)r->dpb[i].valid=0;}
   else if(m.op==5){memset(r->dpb,0,sizeof r->dpb);mm5=1;}
   else if(m.op==6){if(m.b>15)return 0;lt=1;ltidx=m.b;for(unsigned i=0;i<17;++i)if(r->dpb[i].longterm&&r->dpb[i].idx==m.b)r->dpb[i].valid=0;}
  }
  if(!q->idr&&!q->adaptive){unsigned n=0;int oldest=-1;for(unsigned i=0;i<17;++i)if(r->dpb[i].valid){++n;if(!r->dpb[i].longterm&&(oldest<0||picnum(r,&r->dpb[i],q->frame)<picnum(r,&r->dpb[oldest],q->frame)))oldest=(int)i;}
   if(n>=s->refs){if(oldest<0)return 0;r->dpb[oldest].valid=0;}}
  unsigned slot=f->request.pic.slot;r->dpb[slot]=(struct dpb){1,lt,mm5?0:q->frame,ltidx,slot,f->request.pic.poc[0],f->request.pic.poc[1],r->count+1};
 }
 if(mm5){r->prevframe=0;r->frameoffset=0;r->pocmsb=0;r->prevlsb=0;}else r->prevframe=q->frame;
 f->request.bitstream_bytes=f->bytes;++r->count;return 1;
}
static size_t startcode(const uint8_t*b,size_t n,size_t at,unsigned*len){for(size_t i=at;i+3<=n;++i)if(!b[i]&&!b[i+1]){if(b[i+2]==1){*len=3;return i;}if(i+4<=n&&!b[i+2]&&b[i+3]==1){*len=4;return i;}}return n;}

struct n48_h264 {
    struct parser committed, pending;
    int prepared;
};

struct n48_h264 *n48_h264_new(void) {
    return calloc(1, sizeof(struct n48_h264));
}

void n48_h264_cancel(struct n48_h264 *p) {
    if (!p) return;
    free(p->pending.frame.bitstream);
    p->pending.frame.bitstream = NULL;
    p->prepared = 0;
}

void n48_h264_free(struct n48_h264 *p) {
    if (!p) return;
    n48_h264_cancel(p);
    free(p);
}

int n48_h264_prepare(struct n48_h264 *p, const uint8_t *buf, size_t n,
                     const struct n48_h264_picture **out) {
    if (out) *out = NULL;
    if (!p || !out || p->prepared || !buf || n < 5 || n > N48V_MAX_BITSTREAM)
        return 0;
    struct parser *r = &p->pending;
    *r = p->committed;
    memset(&r->frame, 0, sizeof r->frame);
    r->sp = NULL;
    r->pp = NULL;
    unsigned len = 0, active = 0, nals = 0, previous_first = 0;
    size_t at = startcode(buf, n, 0, &len);
    /* Leading zeros are allowed, arbitrary bytes before a start code are not. */
    if (at == n) return 0;
    for (size_t i = 0; i < at; ++i) if (buf[i]) return 0;
    int ok = 1;
    while (at < n && ok) {
        size_t off = at + len;
        unsigned nextlen = 0;
        size_t next = startcode(buf, n, off, &nextlen), end = next;
        while (end > off && buf[end - 1] == 0) --end;
        if (off >= end || ++nals > 4096 || (buf[off] & 128)) { ok = 0; break; }
        unsigned type = buf[off] & 31;
        struct bits b = rbsp(buf + off, end - off);
        if (b.bad) { free(b.p); ok = 0; break; }
        if (type == 1 || type == 5) {
            struct slice q;
            ok = parseslice(r, &b, buf[off], &q);
            if (ok && !active) {
                ok = q.first == 0 && (r->count || q.idr) && begin(r, &q);
                active = ok;
            } else if (ok) {
                const struct slice *c = &r->current;
                ok = q.first > previous_first && q.frame == c->frame &&
                     q.pps == c->pps && q.idr == c->idr && q.idrid == c->idrid &&
                     q.ref == c->ref && q.lsb == c->lsb && q.bottom == c->bottom &&
                     q.type == c->type && q.longidr == c->longidr &&
                     q.adaptive == c->adaptive && q.nmark == c->nmark &&
                     !memcmp(q.delta, c->delta, sizeof q.delta) &&
                     !memcmp(q.marks, c->marks, sizeof q.marks);
                struct n48v_picture copy = r->frame.request.pic;
                ok = ok && lists(r, &q, copy.poc[0], &copy);
            }
            if (ok) {
                struct n48_h264_picture *f = &r->frame;
                size_t add = end - off + 4;
                if (add > N48V_MAX_BITSTREAM - f->bytes) ok = 0;
                else {
                    uint8_t *nb = realloc(f->bitstream, f->bytes + add);
                    if (!nb) ok = 0;
                    else {
                        f->bitstream = nb;
                        memcpy(nb + f->bytes, "\0\0\0\1", 4);
                        memcpy(nb + f->bytes + 4, buf + off, end - off);
                        f->bytes += (uint32_t)add;
                        ++f->slices;
                        previous_first = q.first;
                    }
                }
            }
        } else if (type == 7 || type == 8) {
            ok = !active && (type == 7 ? parsesps(r, &b) : parsepps(r, &b));
        } else if (type != 6 && type != 9 && type != 10 && type != 11 && type != 12) {
            ok = 0;
        }
        free(b.p);
        at = next;
        len = nextlen;
    }
    ok = ok && active && finish(r) && n48_create_valid(&r->config);
    if (ok) {
        const struct n48v_picture *v = &r->frame.request.pic;
        ok = ((v->pps_flags >> 4) & 3) != 3 &&
             !(r->config.profile == 66 && ((v->pps_flags & 0x171) || v->slice_type == 1)) &&
             !(r->config.profile != 100 && (v->pps_flags & 1));
    }
    if (!ok) { n48_h264_cancel(p); return 0; }
    r->frame.config = r->config;
    p->prepared = 1;
    *out = &r->frame;
    return 1;
}

int n48_h264_commit(struct n48_h264 *p) {
    if (!p || !p->prepared) return 0;
    p->committed = p->pending;
    memset(&p->committed.frame, 0, sizeof p->committed.frame);
    p->committed.sp = NULL;
    p->committed.pp = NULL;
    n48_h264_cancel(p);
    return 1;
}

/* ---- Reviewer (16 Nov): parsed parameter sets from AppleGVA. Same checks and
 * the same stored form as parsesps() / parsepps() above. */
static void inject_list(const struct n48_scaling_in *in, unsigned i, uint8_t *dst, const uint8_t *fallback) {
    unsigned n = i < 6 ? 16 : 64;
    const uint8_t *def = i < 6 ? (i < 3 ? di4 : de4) : (i == 6 ? di8 : de8);
    if (!in->present[i]) { if (fallback) memcpy(dst, fallback, n); return; }
    if (in->use_default[i]) { memcpy(dst, def, n); return; }
    memcpy(dst, i < 6 ? in->l4[i] : in->l8[i - 6], n);
}
int n48_h264_inject(struct n48_h264 *h, const struct n48_sps_in *a, const struct n48_pps_in *b) {
    if (!h || h->prepared || !a || !b) return 0;
    if (a->id >= 32 || b->id >= 256 || b->sps_id != a->id) return 0;
    if (a->profile != 66 && a->profile != 77 && a->profile != 100) return 0;
    if (a->log2_frame_minus4 > 12 || a->poc_type > 2 || a->log2_poc_minus4 > 12 || a->refs > 16 || a->cycle > 255) return 0;
    if (!a->width_mbs || !a->height_mbs || a->width_mbs > 256 || a->height_mbs > 144) return 0;
    struct sps s = {0};
    s.id = a->id; s.profile = a->profile; s.level = a->level;
    s.wm = a->width_mbs; s.hm = a->height_mbs; s.w = s.wm * 16; s.h = s.hm * 16;
    if (a->crop_right >= s.w / 2 || a->crop_bottom >= s.h / 2) return 0;
    s.w -= 2 * a->crop_right; s.h -= 2 * a->crop_bottom;
    s.logf = a->log2_frame_minus4; s.poct = a->poc_type; s.logp = a->poc_type ? 0 : a->log2_poc_minus4;
    s.refs = a->refs; s.flags = 4u | (a->direct8 ? 1u : 0u) | (a->gaps ? 16u : 0u);
    if (a->poc_type == 1) {
        s.flags |= a->delta_zero ? 8u : 0u; s.nonref = a->nonref; s.topbottom = a->topbottom; s.cycle = a->cycle;
        for (unsigned i = 0; i < s.cycle; ++i) s.offset[i] = a->offset[i];
    }
    memset(s.s4, 16, sizeof s.s4); memset(s.s8, 16, sizeof s.s8);
    if (a->profile == 100 && a->scaling.matrix_present)
        for (unsigned i = 0; i < 8; ++i) {
            uint8_t *dst = i < 6 ? s.s4[i] : s.s8[i - 6];
            const uint8_t *def = i < 6 ? (i < 3 ? di4 : de4) : (i == 6 ? di8 : de8);
            inject_list(&a->scaling, i, dst, (i == 0 || i == 3 || i >= 6) ? def : s.s4[i - 1]);
        }
    for (unsigned i = 0; i < 6; ++i) for (unsigned j = 0; j < 16; ++j) if (!s.s4[i][j]) return 0;
    for (unsigned i = 0; i < 2; ++i) for (unsigned j = 0; j < 64; ++j) if (!s.s8[i][j]) return 0;
    s.valid = 1;
    struct pps p = {0};
    p.id = b->id; p.sid = b->sps_id; p.flags = b->flags & 0x1ffu; p.l0 = b->l0; p.l1 = b->l1;
    p.qp = b->qp; p.qs = b->qs; p.cq = b->cq; p.cq2 = b->cq2;
    memcpy(p.s4, s.s4, sizeof p.s4); memcpy(p.s8, s.s8, sizeof p.s8);
    if (b->scaling.matrix_present)
        for (unsigned i = 0; i < 6 + 2 * (p.flags & 1); ++i) {
            uint8_t *dst = i < 6 ? p.s4[i] : p.s8[i - 6];
            inject_list(&b->scaling, i, dst, (i != 0 && i != 3 && i < 6) ? p.s4[i - 1] : NULL);
        }
    for (unsigned i = 0; i < 6; ++i) for (unsigned j = 0; j < 16; ++j) if (!p.s4[i][j]) return 0;
    for (unsigned i = 0; i < 2; ++i) for (unsigned j = 0; j < 64; ++j) if (!p.s8[i][j]) return 0;
    if (p.l0 > 31 || p.l1 > 31 || p.qp < -26 || p.qp > 25 || p.qs < -26 || p.qs > 25 || p.cq < -12 || p.cq > 12 ||
        p.cq2 < -12 || p.cq2 > 12) return 0;
    p.valid = 1;
    h->committed.s[s.id] = s;
    h->committed.p[p.id] = p;
    return 1;
}
