; Reproducible 1A AIR defect fixture for llvm.bswap.i16 lowering (commit 16fa7af / upstream 71e96bf).
; Compute kernel reading a 16-bit integer from buffer(0), executing @llvm.bswap.i16, and writing to buffer(1).
; Old installed libn48xlate.dylib refuses this AIR with "unhandled air.* intrinsic: llvm.bswap.i16".
; Re-assemble with: probe-1a-abi --assemble fixtures/bswap16_defect.ll fixtures/bswap16_defect.air
source_filename = "bswap16_defect.ll"
target datalayout = "e-p:64:64:64-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v24:32:32-v32:32:32-v48:64:64-v64:64:64-v96:128:128-v128:128:128-v192:256:256-v256:256:256-v512:512:512-v1024:1024:1024-n8:16:32"
target triple = "air64_v28-apple-macosx26.7.0"

define void @bswap16_kernel(ptr addrspace(1) nocapture readonly %in, ptr addrspace(1) nocapture writeonly %out, i32 %tid) local_unnamed_addr #0 {
entry:
  %idx = zext i32 %tid to i64
  %src = getelementptr inbounds i16, ptr addrspace(1) %in, i64 %idx
  %val = load i16, ptr addrspace(1) %src, align 2
  %swapped = tail call i16 @llvm.bswap.i16(i16 %val)
  %dst = getelementptr inbounds i16, ptr addrspace(1) %out, i64 %idx
  store i16 %swapped, ptr addrspace(1) %dst, align 2
  ret void
}

declare i16 @llvm.bswap.i16(i16) #1

attributes #0 = { nounwind }
attributes #1 = { nounwind readnone }

!air.version = !{!0}
!air.language_version = !{!1}
!air.kernel = !{!2}

!0 = !{i32 2, i32 8, i32 0}
!1 = !{!"Metal", i32 3, i32 2, i32 0}
!2 = !{ptr @bswap16_kernel, !3, !4}
!3 = !{}
!4 = !{!5, !6, !7}
!5 = !{i32 0, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read", !"air.address_space", i32 1, !"air.arg_type_size", i32 2, !"air.arg_type_align_size", i32 2, !"air.arg_type_name", !"ushort", !"air.arg_name", !"in"}
!6 = !{i32 1, !"air.buffer", !"air.location_index", i32 1, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 2, !"air.arg_type_align_size", i32 2, !"air.arg_type_name", !"ushort", !"air.arg_name", !"out"}
!7 = !{i32 2, !"air.thread_position_in_grid", !"air.arg_type_name", !"uint", !"air.arg_name", !"tid"}
