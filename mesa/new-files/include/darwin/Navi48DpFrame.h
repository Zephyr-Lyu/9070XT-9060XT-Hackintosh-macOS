// Private final-copy protocol. Byte-identical kernel/Metal; old ABI is unchanged.
#pragma once
#include <stdint.h>
// Include the existing native/Metal scan ABI before this header.
#define N48DPF_SELECTOR 28u
#define N48DPF_VERSION 1u
#define N48DPF_CAP_COPY 1ull
enum { N48DPF_CAPS, N48DPF_STATUS, N48DPF_PRESENT };
// PRESENT is issued only after the actual Vulkan copy fence returned VK_SUCCESS.
// The slot remains reserved by the producer until this call has returned. There
// is no caller MC, native completion sequence, or arbitrary copy size/address.
struct n48dpf_request {
 uint32_t version,size;
 uint64_t epoch,session,generation,request,ticket;
 uint32_t slot,reserved0;
 uint64_t reserved1;
};
struct n48dpf_reply {
 uint32_t version,size;
 uint64_t caps,epoch,session,generation,request,ticket,present_id,target_frame;
 uint32_t active,fault;
 struct n48n_scan_status scan;
};
#if defined(__cplusplus)
static_assert(sizeof(n48dpf_request)==64,"DP frame request");
static_assert(sizeof(n48dpf_reply)==336,"DP frame reply");
#endif
