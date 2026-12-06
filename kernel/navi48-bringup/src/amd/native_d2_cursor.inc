// 0.1.133: the second display's (pipe 1) hardware cursor: two 64 KiB image slots (128 x 128 ARGB8888 each) in VRAM, allocated once and
// retained for the boot (never freed: the cursor engine may scan the last image until the boot ends). Kernel-only caller
// (n48dcn's dp2 cursor module, which serialises every call under its own lock); no user handle, no GPUVM mapping.
static VRAMAllocation gD2CurAlloc;
static bool gD2CurHeld = false;      // under gCliLock
IOReturn n1c_d2cur_storage(uint64_t *mc) {
 if(!mc||lazy_lock(&gCliLock)==nullptr)return kIOReturnBadArgument;*mc=0;
 IOReturn rc=kIOReturnSuccess;
 IOLockLock(gCliLock);
 do{
  if(gD2CurHeld){*mc=gD2CurAlloc.gpu_va;break;}
  if(!gCtx||!gCtx->dev||!gCtx->gmc.vram_alloc.is_inited()){rc=kIOReturnNotReady;break;}
  VRAMAllocation a{};
  if(!gCtx->gmc.vram_alloc.alloc(131072u,65536u,&a)){rc=kIOReturnNoMemory;break;}
  // 64 KiB aligned, both slots INSIDE the BAR0 aperture and disjoint from every snapshot/cursor range the 4K uses; else give it back
  if((a.gpu_va&65535u)||a.size<131072u||a.gpu_va<gCtx->gmc.vram_start||(a.gpu_va-gCtx->gmc.vram_start)+131072u>gCtx->dev->bar0Size||
     !dp_snapshot_allocation_disjoint(a)){gCtx->gmc.vram_alloc.free(a);rc=kIOReturnNoMemory;break;}
  gD2CurAlloc=a;gD2CurHeld=true;*mc=a.gpu_va;
 }while(false);
 IOLockUnlock(gCliLock);return rc;
}
// One 128 x 128 image (16384 pixels) into slot 0 / 1, read back. The caller's lock proves the slot is not the one being scanned.
bool n1c_d2cur_upload(unsigned slot,const uint32_t *image){
 if(slot>1u||!image||gCliLock==nullptr)return false;
 IOLockLock(gCliLock);
 auto*ctx=gCtx;auto*dev=ctx?ctx->dev:nullptr;uint64_t off=0;
 bool ok=gD2CurHeld&&dev;
 if(ok){const uint64_t mc=gD2CurAlloc.gpu_va+(uint64_t)slot*65536u;ok=mc>=ctx->gmc.vram_start;
  if(ok){off=mc-ctx->gmc.vram_start;ok=off<=dev->bar0Size&&65536u<=dev->bar0Size-off;}}
 IOLockUnlock(gCliLock);
 if(!ok)return false;
 for(unsigned i=0;i<16384u;i++)WBAR0_32(*dev,off+(uint64_t)i*4u,image[i]);
 sysmem_wmb();amdgpu_hdp_flush(*dev);
 for(unsigned i=0;i<16384u;i++)if(RBAR0_32(*dev,off+(uint64_t)i*4u)!=image[i])return false;
 return true;
}
