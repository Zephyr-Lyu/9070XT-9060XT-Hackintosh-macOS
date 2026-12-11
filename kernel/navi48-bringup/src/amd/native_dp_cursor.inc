// Included after the actual owner/allocation predicates. Kernel-only caller;
// no native selector, user handle, GPUVM mapping, release or reuse across boots.
static bool dp_cursor_identity(const N1cDpCursorStorage&a,const N1cDpCursorStorage&b){
 return a.range.mc==b.range.mc&&a.range.bytes==b.range.bytes&&a.epoch==b.epoch&&
  a.session==b.session&&a.request==b.request&&a.generation==b.generation&&!a.reserved&&!b.reserved;
}
IOReturn n1c_dp_cursor_prepare(const N1cRef&ref,const n48dp_msg&owner,N1cDpCursorStorage*out){
 if(!out)return kIOReturnBadArgument;*out={};
 if(!dp_producer_enabled())return kIOReturnUnsupported;
 Session*s=sess_lock(ref,true);if(!s)return kIOReturnNotReady;
 IOLockLock(gCliLock);IOReturn rc=kIOReturnNotReady;
 do{
  if(!dp_snapshot_owner_locked(s,owner)||!gCtx->gmc.vram_alloc.is_inited())break;
  VRAMAllocation a{};
  if(gDpCursorStorage.held){
   // roadmap-4k160 827 (D1b-2): another round binds the SAME retained 256 KiB to its new owner message. Only after
   // n1c_dp_round_rearm marked it reusable; never while faulted or uploading. No allocation, nothing freed.
   if(!gDpCursorStorage.spare||gDpCursorStorage.faulted||gDpCursorStorage.uploading)break;
   a=gDpCursorStorage.allocation;gDpCursorStorage.spare=false;gDpCursorStorage.held=false;   // not "held" during its own disjointness check
  }else if(!gCtx->gmc.vram_alloc.alloc(262144u,65536u,&a)){rc=kIOReturnNoMemory;break;}
  const bool disjoint=dp_snapshot_allocation_disjoint(a);
  gDpCursorStorage.held=true;gDpCursorStorage.allocation=a;
  auto&q=gDpCursorStorage.info;q.range={a.gpu_va,a.size};q.epoch=owner.epoch;q.session=owner.session;
  q.request=owner.request;q.generation=(uint32_t)owner.generation;
  if(a.size<262144u||(a.gpu_va&65535u)||!disjoint){
   gDpCursorStorage.faulted=true;dp_pause_retain(s,N48DP_F_GPU_UNKNOWN);break;
  }
  *out=q;rc=kIOReturnSuccess;
 }while(false);
 IOLockUnlock(gCliLock);sess_unlock(s);return rc;
}
bool n1c_dp_cursor_upload(const N1cRef&ref,const n48dp_msg&owner,const N1cDpCursorStorage&q,unsigned set,const uint32_t*image){
 if(!dp_producer_enabled()||!image||set>1u)return false;
 Session*s=sess_lock(ref,true);if(!s)return false;
 IOLockLock(gCliLock);
 bool ok=gDpCursorStorage.held&&!gDpCursorStorage.faulted&&!gDpCursorStorage.uploading&&
  dp_cursor_identity(q,gDpCursorStorage.info)&&q.epoch==owner.epoch&&q.session==owner.session&&
  q.request==owner.request&&q.generation==owner.generation&&dp_snapshot_owner_locked(s,owner,true);   /* 0.0.810: live */
 auto*ctx=gCtx;auto*dev=ctx?ctx->dev:nullptr;uint64_t off=0;
 if(ok){const uint64_t mc=q.range.mc+(uint64_t)set*131072u;
  ok=mc>=ctx->gmc.vram_start;if(ok){off=mc-ctx->gmc.vram_start;
   ok=off<=dev->bar0Size&&131072u<=dev->bar0Size-off;}}
 if(ok)gDpCursorStorage.uploading=true;
 IOLockUnlock(gCliLock);sess_unlock(s);
 if(!ok)return false;
 // The reservation and provider are retained for this boot. Release BOTH
 // native locks during the bounded CPU copy so HDMI submits remain admitted.
 // The caller's private cursor lock proves this is the inactive generation.
 // Burst-write through WC BAR0 with a single trailing fence + HDP flush and
 // spot-check 8 sentinels across both 64 KiB pipe slots (avoids 32,768
 // per-dword sfences + 32,768 uncached PCIe BAR0 reads = ~25-45 ms stall).
 static constexpr unsigned kCheckIdx[8]={0u,1u,8192u,16383u,16384u,16385u,24576u,32767u};
 if(!dev->bar0||gN48NoHwAccess){
  ok=false;
 }else{
  bar0_memcpy_to_vram(*dev,off,image,131072u);
  sysmem_wmb();amdgpu_hdp_flush(*dev);
  for(unsigned idx:kCheckIdx)if(RBAR0_32(*dev,off+(uint64_t)idx*4u)!=image[idx]){ok=false;break;}
 }
 s=sess_lock(ref,true);
 if(!s){IOLockLock(gCliLock);gDpCursorStorage.faulted=true;gDpCursorStorage.uploading=false;IOLockUnlock(gCliLock);return false;}
 IOLockLock(gCliLock);
 ok=ok&&gCtx==ctx&&dp_cursor_identity(q,gDpCursorStorage.info)&&dp_snapshot_owner_locked(s,owner,true);
 gDpCursorStorage.uploading=false;
 if(!ok){gDpCursorStorage.faulted=true;dp_pause_retain(s,N48DP_F_GPU_UNKNOWN);}
 IOLockUnlock(gCliLock);sess_unlock(s);return ok;
}
