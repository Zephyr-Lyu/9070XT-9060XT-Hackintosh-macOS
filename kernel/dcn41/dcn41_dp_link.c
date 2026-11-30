#include "dcn41_dp_link.h"
static bool healthy(void *p){
 struct dcn41_dp_link *l=p;
 return !l->aux.poisoned&&l->healthy(l->source_ctx);
}
static bool read_dpcd(void *p,uint32_t address,uint8_t *out,unsigned size){
 struct dcn41_dp_link *l=p;
 return healthy(l)&&dcn41_aux1_transfer(&l->aux_io,&l->aux,true,false,address,out,size)==DCN41_AUX_OK;
}
static bool write_dpcd(void *p,uint32_t address,const uint8_t *in,unsigned size){
 struct dcn41_dp_link *l=p;uint8_t bytes[16];unsigned i;
 if(size>16||!healthy(l))return false;
 for(i=0;i<size;i++)bytes[i]=in[i];
 return dcn41_aux1_transfer(&l->aux_io,&l->aux,true,true,address,bytes,size)==DCN41_AUX_OK;
}
static bool pattern(void *p,unsigned value){struct dcn41_dp_link*l=p;return healthy(l)&&l->pattern(l->source_ctx,value);}
static bool lanes(void *p,uint8_t v,uint8_t e){struct dcn41_dp_link*l=p;return healthy(l)&&l->lanes(l->source_ctx,v,e);}
static bool wait(void *p,uint32_t us){struct dcn41_dp_link*l=p;return healthy(l)&&l->wait(l->source_ctx,us);}
enum dcn41_dp_training_error dcn41_dp_link_train(struct dcn41_dp_link *l,const struct dcn41_dp_training_config *c){
 struct dcn41_dp_training_io io={l,pattern,lanes,write_dpcd,read_dpcd,wait,healthy};
 if(!l||!c||!c->qualified||!l->pattern||!l->lanes||!l->wait||!l->healthy||
    !l->aux_io.read||!l->aux_io.write||!l->aux_io.guard||!l->aux_io.delay_us)return DCN41_DP_TRAIN_REFUSED;
 if(l->aux.poisoned)return DCN41_DP_TRAIN_BLOCKED;
 return dcn41_dp_train_hbr3(&io,c,&l->training);
}
