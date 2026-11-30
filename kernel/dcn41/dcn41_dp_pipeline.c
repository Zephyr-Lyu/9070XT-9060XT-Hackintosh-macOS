#include "dcn41_dp_pipeline.h"
static bool healthy(void *ctx){
 struct dcn41_dp_pipeline *p=ctx;
 return !p->faulted&&!p->phy->poisoned&&!p->stream->faulted&&!p->link->aux.poisoned&&p->guard(p->ctx);
}
static bool pattern(void *ctx,unsigned value){
 struct dcn41_dp_pipeline*p=ctx;
 return healthy(p)&&dcn41_dp_stream_pattern(p->stream,value);
}
static bool lanes(void *ctx,uint8_t v,uint8_t e){
 struct dcn41_dp_pipeline*p=ctx;
 return healthy(p)&&dcn41_dp_phy_lanes(p->phy,v,e);
}
static bool wait_us(void *ctx,uint32_t us){
 struct dcn41_dp_pipeline*p=ctx;return healthy(p)&&p->wait_us(p->ctx,us);
}
static bool fault(struct dcn41_dp_pipeline*p){
 if(!p->faulted)p->first_error=p->stage;
 p->faulted=true;return false; /* Retain owner/buffers/clock; no cleanup IO. */
}
static bool stream_guard(void *ctx){
 struct dcn41_dp_pipeline*p=ctx;return healthy(p)&&p->stream_io.guard(p->stream_io.ctx);
}
static bool stream_read(void *ctx,uint32_t reg,uint32_t *v){
 struct dcn41_dp_pipeline*p=ctx;return stream_guard(p)&&p->stream_io.read(p->stream_io.ctx,reg,v);
}
static bool stream_write(void *ctx,uint32_t reg,uint32_t v){
 struct dcn41_dp_pipeline*p=ctx;return stream_guard(p)&&p->stream_io.write(p->stream_io.ctx,reg,v);
}
static bool stream_wait(void *ctx,uint32_t us){
 struct dcn41_dp_pipeline*p=ctx;return stream_guard(p)&&p->stream_io.wait_us(p->stream_io.ctx,us);
}
static bool stream_aux_read(void *ctx,uint32_t addr,uint8_t *v,unsigned n){
 struct dcn41_dp_pipeline*p=ctx;
 return healthy(p)&&dcn41_aux1_transfer(&p->link->aux_io,&p->link->aux,true,false,addr,v,n)==DCN41_AUX_OK;
}
static bool stream_aux_write(void *ctx,uint32_t addr,const uint8_t *v,unsigned n){
 struct dcn41_dp_pipeline*p=ctx;uint8_t bytes[16];unsigned i;
 if(!v||!n||n>16||!healthy(p))return false;
 for(i=0;i<n;i++)bytes[i]=v[i];
 return dcn41_aux1_transfer(&p->link->aux_io,&p->link->aux,true,true,addr,bytes,n)==DCN41_AUX_OK;
}
bool dcn41_dp_pipeline_start(struct dcn41_dp_pipeline*p,const struct dcn41_dp_training_config*c){
 struct dcn41_dp_stream_io *s;struct dcn41_aux1_io *a;
 if(!p||!c||!p->link||!p->phy||!p->stream||!p->guard||!p->wait_us||
    p->started||p->faulted||p->complete||!c->qualified||!p->phy->route_qualified||
    !p->stream->qualified||!p->phy->ring||!p->phy->ring->dev||
    !p->phy->guard||!p->phy->consumed||!p->phy->now_us||p->phy->skip_ssc>1||
    p->link->training.attempted||p->stream->enabled||p->stream->link_ready||
    p->stream->attributes_ready||p->stream->pps_ready||
    c->cr_wait_us<100||c->cr_wait_us>64000||c->eq_wait_us<400||c->eq_wait_us>64000)return false;
 s=&p->stream->io;a=&p->link->aux_io;
 if(!s->read||!s->write||!s->wait_us||!s->guard||
    !a->read||!a->write||!a->guard||!a->delay_us||!healthy(p)||
    !s->guard(s->ctx)||!a->guard(a->ctx)||!p->phy->guard(p->phy->ctx))return false;
 /* Binding is persistent; no stack callback cookies or ownership hand-off. */
 p->link->source_ctx=p;p->link->pattern=pattern;p->link->lanes=lanes;
 p->link->wait=wait_us;p->link->healthy=healthy;
 p->stream_io=*s;
 *s=(struct dcn41_dp_stream_io){p,stream_read,stream_write,stream_aux_read,stream_aux_write,stream_wait,stream_guard};
 p->started=true;p->stage=1;
 if(dcn41_dp_link_train(p->link,c)!=DCN41_DP_TRAIN_OK)return fault(p);
 p->stage=2;
 if(!healthy(p)||!dcn41_dp_stream_finish_training(p->stream,p->link->training.equalized))return fault(p);
 p->stage=3;
 if(!healthy(p)||!dcn41_dp_stream_attributes(p->stream))return fault(p);
 p->stage=4;
 if(!healthy(p)||!dcn41_dp_stream_pps_enable(p->stream))return fault(p);
 p->stage=5;
 if(!healthy(p)||!dcn41_dp_stream_unblank(p->stream))return fault(p);
 p->stage=6;
 if(!healthy(p)||!p->stream->enabled)return fault(p);
 p->complete=true;return true;
}
