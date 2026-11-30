// VCN46-BEGIN
// Host only: no runtime caller or changed n48dml ABI/output digest.
#ifdef KERNEL
#error host only
#endif
#include <stdio.h>
#include <stdlib.h>
#include <assert.h>
struct dml2_instance;struct dml2_display_cfg_programming;struct n48dml_out;
static void vcn46_force(struct dml2_instance*);
static void vcn46_capture(struct dml2_instance*,struct dml2_display_cfg_programming*,const struct n48dml_out*);
#define N48VCN46_DML_HOST 1
#include "../../../dml/n48dml.c"
static unsigned forced=0;
static void vcn46_force(struct dml2_instance*i){
 if(!forced)return;
 // cfg.overrides.hw.dcfclk_mhz is DECLARED but UNUSED in this vendor revision.
 // ms reads these entries (calcs.c:7934); mp takes the resulting active clock
 // (10367). Force every candidate, including the maximum. FCLK remains modeled.
 i->min_clk_table.max_clocks_khz.dcfclk=forced;
 for(unsigned n=0;n<i->min_clk_table.dram_bw_table.num_entries;++n)i->min_clk_table.dram_bw_table.entries[n].min_dcfclk_khz=forced;
}
static void vcn46_capture(struct dml2_instance*i,struct dml2_display_cfg_programming*p,const struct n48dml_out*o){
 const struct dml2_core_internal_display_mode_lib*m=&i->core_instance.clean_me_up.mode_lib;
 printf("\"support_dcf_mhz\":%.9f,\"program_dcf_mhz\":%.9f,\"model_fclk_mhz\":%.9f,",m->ms.DCFCLK,m->mp.Dcfclk,m->ms.FabricClock);
 printf("\"prefetch_supported\":%d,\"prefetch_bw_supported\":%d,\"urgent_hiding_supported\":%d,",
  m->ms.support.PrefetchSupported,m->ms.support.PrefetchBandwidthSupported,m->ms.support.EnoughUrgentLatencyHidingSupport);
 printf("\"wm\":[%u,%u,%u,%u],\"planes\":[",o->wm_urgent,o->wm_sr_enter,o->wm_sr_exit,o->wm_frac_urg_bw_nom);
 for(unsigned n=0;n<2;++n){
  const double line_us=n?2200.0/148.5:3936.0/1404.370;
  double urgent_margin=0;
  if(o->programmed){
   const double lines=m->mp.DETBufferSizeY[n]/m->mp.BytePerPixelInDETY[n]/m->mp.swath_width_luma_ub[n];
   const double rounded=(unsigned)(lines/m->mp.SwathHeightY[n])*m->mp.SwathHeightY[n];
   urgent_margin=rounded*line_us-m->mp.UrgentLatency; // calcs.c:3449-3453, vratio=1
  }
  printf("%s{\"dram_change_margin_us\":%.9f,\"urgent_margin_us\":%.9f,\"urgent_latency_us\":%.9f,\"active_hiding_us\":%.9f,\"prefetch_lines\":%.9f,\"prefetch_vratio\":%.9f,\"prefetch_no_time\":%d,\"urgent_pre_fail\":%d,\"vstartup\":%u,\"vstartup_min\":%u,\"vstartup_margin_lines\":%d,\"prefetch_line_margin_over_min2\":%.9f,\"det_size\":%u,\"min_ttu_vblank\":%u}",n?",":"",
   m->ms.VActiveLatencyHidingMargin[n],urgent_margin,m->mp.UrgentLatency,m->ms.VActiveLatencyHidingUs[n],m->mp.dst_y_prefetch[n],m->mp.VRatioPrefetchY[n],
   m->mp.NoTimeToPrefetch[n],m->mp.NotEnoughUrgentLatencyHidingPre[n],o->stream[n].vstartup_lines,m->mp.VStartupMin[n],
   (int)o->stream[n].vstartup_lines-(int)m->mp.VStartupMin[n],m->mp.dst_y_prefetch[n]-2.0,o->stream[n].pipe[0].det_size,o->stream[n].pipe[0].min_ttu_vblank);
 }
 printf("],");
 (void)p;
}
static void*alloc_mem(unsigned long n){return calloc(1,n);}
static void free_mem(void*p,unsigned long n){(void)n;free(p);}
int main(int argc,char**argv){
 if(argc!=2)return 2;forced=(unsigned)strtoul(argv[1],0,10);
 const struct n48dml_stream streams[2]={
  {3840,2160,3936,2230,48,3,32,1404370,1,1,1,10,3},
  {1920,1080,2200,1125,88,4,44,148500,0,0,0,8,0}};
 // The 160 profile requests DET0=7, DET3=7, DET2=5 units of 64 KiB;
 // its shared clock owner binds DISP/DPP=705882 kHz, DTB=392470 kHz.
 const struct n48dml_clocks clocks={705882,{705882,705882},{448,320}};
 const struct n48dml_mem mem={alloc_mem,free_mem};struct n48dml_out out;
 printf("{\"forced_dcf_khz\":%u,",forced);
 int rc=n48dml_run(streams,2,&clocks,&mem,&out);
 printf("\"rc\":%d,\"supported\":%u,\"programmed\":%u,\"dcfclk_khz\":%u,\"fclk_khz\":%u,\"digest\":%u}\n",rc,out.supported,out.programmed,out.dcfclk_khz,out.fclk_khz,n48dml_digest(&out));
 return 0;
}
// VCN46-END
