; Reproducible AIR regression fixture for Safari WebGPU SROA i64+inttoptr texture loads (commit 788ae24).
; Derived directly from SROA_I64_BDA_FRAGMENT in translator/metal2vulkan/tests/argument_buffer_wrapped_resource.rs.
; Re-assemble with: probe-1a-abi --assemble fixtures/sroa_788ae24.ll fixtures/sroa_788ae24.air
source_filename = "sroa_788ae24.ll"
target datalayout = "e-p:64:64:64-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v24:32:32-v32:32:32-v48:64:64-v64:64:64-v96:128:128-v128:128:128-v192:256:256-v256:256:256-v512:512:512-v1024:1024:1024-n8:16:32"
target triple = "air64_v28-apple-macosx26.7.0"

%struct.__ArgumentBufferT_1_0 = type { ptr addrspace(2), %"struct.metal::texture2d" }
%"struct.metal::texture2d" = type { ptr addrspace(1) }
%struct.Uniforms = type { float }

define <{ <4 x float> }> @function1(<4 x float> %pos, ptr addrspace(2) %__ArgumentBuffer_0) local_unnamed_addr #0 {
entry:
  %tex_slot = getelementptr inbounds %struct.__ArgumentBufferT_1_0, ptr addrspace(2) %__ArgumentBuffer_0, i64 0, i32 1
  %tex_bc = bitcast ptr addrspace(2) %tex_slot to ptr addrspace(2)
  %tex_bits = load i64, ptr addrspace(2) %tex_bc, align 8
  %buf_slot = getelementptr inbounds %struct.__ArgumentBufferT_1_0, ptr addrspace(2) %__ArgumentBuffer_0, i64 0, i32 0
  %buf_ptr = load ptr addrspace(2), ptr addrspace(2) %buf_slot, align 8
  %.cast = inttoptr i64 %tex_bits to ptr addrspace(1)
  %smp = tail call ptr addrspace(2) @air.get_read_sampler()
  %read = tail call { <4 x float>, i8 } @air.read_texture_2d.v4f32(ptr addrspace(1) %.cast, ptr addrspace(2) %smp, <2 x i32> zeroinitializer, <2 x i32> zeroinitializer, i32 0, i32 0)
  %rgba = extractvalue { <4 x float>, i8 } %read, 0
  %scale_ptr = getelementptr inbounds %struct.Uniforms, ptr addrspace(2) %buf_ptr, i64 0, i32 0
  %scale = load float, ptr addrspace(2) %scale_ptr, align 4
  %alpha = extractelement <4 x float> %rgba, i64 3
  %scaled_a = fmul float %scale, %alpha
  %out_v = insertelement <4 x float> %rgba, float %scaled_a, i64 3
  %out = insertvalue <{ <4 x float> }> undef, <4 x float> %out_v, 0
  ret <{ <4 x float> }> %out
}

declare { <4 x float>, i8 } @air.read_texture_2d.v4f32(ptr addrspace(1), ptr addrspace(2), <2 x i32>, <2 x i32>, i32, i32)
declare ptr addrspace(2) @air.get_read_sampler()

attributes #0 = { convergent nounwind }

!air.fragment = !{!0}
!0 = !{ptr @function1, !1, !3}
!1 = !{!2}
!2 = !{!"air.render_target", i32 0, i32 0, !"air.arg_type_name", !"float4", !"air.arg_name", !"__value"}
!3 = !{!4, !5}
!4 = !{i32 0, !"air.position", !"air.center", !"air.arg_type_name", !"float4", !"air.arg_name", !"pos"}
!5 = !{i32 1, !"air.indirect_buffer", !"air.buffer_size", i32 16, !"air.location_index", i32 0, i32 1, !"air.read", !"air.address_space", i32 2, !"air.struct_type_info", !6, !"air.arg_type_name", !"__ArgumentBufferT_1_0", !"air.arg_name", !"__ArgumentBuffer_0"}
!6 = !{i32 0, i32 8, i32 0, !"Uniforms", !"global0", !"air.indirect_argument", !7, i32 8, i32 8, i32 0, !"texture2d<float, sample>", !"global1", !"air.indirect_argument", !9}
!7 = !{i32 0, !"air.buffer", !"air.buffer_size", i32 4, !"air.location_index", i32 0, i32 1, !"air.read", !"air.address_space", i32 2, !"air.struct_type_info", !8, !"air.arg_type_name", !"Uniforms", !"air.arg_name", !"global0"}
!8 = !{i32 0, i32 4, i32 0, !"float", !"scale"}
!9 = !{i32 1, !"air.texture", !"air.location_index", i32 1, i32 1, !"air.sample", !"air.arg_type_name", !"texture2d<float, sample>", !"air.arg_name", !"global1"}
