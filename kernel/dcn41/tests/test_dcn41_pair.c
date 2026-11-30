#define main base_dcn41_tests
#include "test_dcn41.c"
#undef main
#include "dcn41_pair.h"
static uint32_t lost_write;
static void pair_write(void *c,uint32_t a,uint32_t v){if(a!=lost_write)m_write(c,a,v);}
int main(void){
 int base_rc=base_dcn41_tests();
 struct model *m=new_model();struct dcn41_dev d;struct dcn41_pair_result result;
 uint64_t addr=0x8012340000ull;unsigned i;int low0=-1,low3=-1,unlock=-1;
 CHECK(dcn41_dev_init(&d,m,m_read,pair_write,m_udelay,SEG,MMIO_DWORDS,0)==0,"init pair");
 m->lock_reg=0x34c0+DCN41_OTG_OTG_MASTER_UPDATE_LOCK(0);
 CHECK(dcn41_pair03_flip(&d,addr,false,&result)==DCN41_E_STATE,"qualification refuses");
 CHECK(!result.mutation_possible && m->nops==0,"no IO on refusal");
 CHECK(dcn41_pair03_flip(&d,addr+1,true,&result)==DCN41_E_ADDR,"unaligned refuses");
 CHECK(m->nops==0,"unaligned no IO");
 CHECK(dcn41_pair03_flip(&d,addr,true,&result)==0 && result.stage==6,"pair submits");
 for(i=0;i<(unsigned)m->nops;i++)if(m->ops[i].kind=='W'){
  uint32_t a=m->ops[i].addr;
  if(a==0x34c0+DCN41_HUBPREQ_DCSURF_PRIMARY_SURFACE_ADDRESS(0))low0=(int)i;
  if(a==0x34c0+DCN41_HUBPREQ_DCSURF_PRIMARY_SURFACE_ADDRESS(3))low3=(int)i;
  if(a==m->lock_reg && m->ops[i].val==0)unlock=(int)i;
  CHECK(!(a>=0x3c5b && a<=0x3d36),"no HUBP2 writes: %x",a);
 }
 CHECK(low0>=0&&low3>low0&&unlock>low3,"both addresses staged before single unlock");
 m->nops=0;m->lock_reads=0;m->lock_status_after=-1;
 CHECK(dcn41_pair03_flip(&d,addr,true,&result)==DCN41_E_TIMEOUT && result.stage==1,"lock timeout");
 for(i=0;i<(unsigned)m->nops;i++)if(m->ops[i].kind=='W')CHECK(m->ops[i].addr==m->lock_reg||m->ops[i].addr==0x34c0+DCN41_OTG_OTG_GLOBAL_CONTROL2(0),"no address on timeout");
 m->nops=0;m->lock_status_after=0;
 lost_write=0x34c0+DCN41_HUBPREQ_DCSURF_PRIMARY_SURFACE_ADDRESS(3);
 CHECK(dcn41_pair03_flip(&d,addr+256,true,&result)==DCN41_E_READBACK&&result.stage==4,"lost right write detected");
 CHECK(m->mem[m->lock_reg]==1,"no automatic unlock after partial mutation");
 lost_write=0;CHECK(dcn41_pair03_flip(&d,addr,true,&result)==0,"reset synthetic fixture");
 for(i=0;i<2;i++){unsigned p=i?3:0;m->mem[0x34c0+DCN41_HUBPREQ_DCSURF_SURFACE_EARLIEST_INUSE(p)]=(uint32_t)addr;
 m->mem[0x34c0+DCN41_HUBPREQ_DCSURF_SURFACE_EARLIEST_INUSE_HIGH(p)]=(uint32_t)(addr>>32);}
 struct dcn41_pair_sample sample;
 CHECK(dcn41_pair03_sample(&d,&sample)==0&&sample.valid&&sample.earliest[1]==addr,"pair snapshot");
 d.hubp_power_gated[3]=1;m->nops=0;
 CHECK(dcn41_pair03_sample(&d,&sample)==DCN41_E_STATE&&!sample.valid&&m->nops==0,"gated pipe no reads");
 free(m);printf("DCN41 pair: %d checks, %d failures\n",checks,failures);return base_rc||failures;
}
