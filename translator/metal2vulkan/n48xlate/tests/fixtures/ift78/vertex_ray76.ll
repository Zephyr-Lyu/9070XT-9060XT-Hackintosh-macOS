; ModuleID = 'air'
source_filename = "vertex_ray76"
target datalayout = "e-p:64:64:64-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v24:32:32-v32:32:32-v48:64:64-v64:64:64-v96:128:128-v128:128:128-v192:256:256-v256:256:256-v512:512:512-v1024:1024:1024-n8:16:32"
target triple = "air64_v28-apple-macosx26.7.0"

; Function Attrs: mustprogress nounwind willreturn
define <{ <4 x float>, <4 x float> }> @vertex_ray76(i32 noundef %id, ptr addrspace(1) %scene.coerce) local_unnamed_addr #0 {
entry:
  %cmp = icmp eq i32 %id, 1
  %cond = select fast i1 %cmp, float 3.000000e+00, float -1.000000e+00
  %cmp1 = icmp eq i32 %id, 2
  %cond2 = select fast i1 %cmp1, float 3.000000e+00, float -1.000000e+00
  %0 = insertelement <4 x float> <float poison, float poison, float 0.000000e+00, float 1.000000e+00>, float %cond, i64 0
  %vecinit5 = insertelement <4 x float> %0, float %cond2, i64 1
  %1 = tail call ptr addrspace(1) @air.get_null_intersection_function_table() #4
  %2 = tail call { i32, float, i32, i32, ptr addrspace(1), i32, i32, <2 x float>, i1 } @air.intersect.instancing.triangle_data(<3 x float> <float 0.000000e+00, float 0.000000e+00, float 8.000000e+00>, <3 x float> <float 0.000000e+00, float 0.000000e+00, float -1.000000e+00>, float 0x3F50624DE0000000, float 1.000000e+02, ptr addrspace(1) readonly %scene.coerce, i32 1, ptr addrspace(1) readonly %1, ptr null, i64 0, i32 0, i32 0, i32 0, i32 0, i32 1, i32 3, i32 -1, i32 -1, i32 0, i1 false, i1 false) #5
  %3 = extractvalue { i32, float, i32, i32, ptr addrspace(1), i32, i32, <2 x float>, i1 } %2, 0
  %4 = extractvalue { i32, float, i32, i32, ptr addrspace(1), i32, i32, <2 x float>, i1 } %2, 1
  %div.i = fmul fast float %4, 6.250000e-02
  %cmp.i = icmp eq i32 %3, 1
  %5 = tail call fast float @air.convert.f.f32.u.i1(i1 %cmp.i) #6
  %6 = insertelement <4 x float> <float poison, float poison, float 0.000000e+00, float 1.000000e+00>, float %div.i, i64 0
  %vecinit10.i = insertelement <4 x float> %6, float %5, i64 1
  %7 = insertvalue <{ <4 x float>, <4 x float> }> undef, <4 x float> %vecinit5, 0
  %8 = insertvalue <{ <4 x float>, <4 x float> }> %7, <4 x float> %vecinit10.i, 1
  ret <{ <4 x float>, <4 x float> }> %8
}

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare float @air.convert.f.f32.u.i1(i1) local_unnamed_addr #1

; Function Attrs: mustprogress nounwind willreturn
declare { i32, float, i32, i32, ptr addrspace(1), i32, i32, <2 x float>, i1 } @air.intersect.instancing.triangle_data(<3 x float>, <3 x float>, float, float, ptr addrspace(1) readonly, i32, ptr addrspace(1) readonly, ptr, i64, i32, i32, i32, i32, i32, i32, i32, i32, i32, i1, i1) local_unnamed_addr #2

; Function Attrs: inaccessiblememonly mustprogress nofree nounwind readonly willreturn
declare ptr addrspace(1) @air.get_null_intersection_function_table() local_unnamed_addr #3

attributes #0 = { mustprogress nounwind willreturn "approx-func-fp-math"="true" "frame-pointer"="all" "min-legal-vector-width"="128" "no-builtins" "no-infs-fp-math"="true" "no-nans-fp-math"="true" "no-signed-zeros-fp-math"="true" "no-trapping-math"="true" "stack-protector-buffer-size"="8" "unsafe-fp-math"="true" }
attributes #1 = { mustprogress nofree nosync nounwind readnone willreturn }
attributes #2 = { mustprogress nounwind willreturn }
attributes #3 = { inaccessiblememonly mustprogress nofree nounwind readonly willreturn }
attributes #4 = { inaccessiblememonly nounwind readonly willreturn }
attributes #5 = { nounwind willreturn }
attributes #6 = { nounwind readnone willreturn }

!llvm.module.flags = !{!0, !1, !2, !3, !4, !5, !6, !7}
!llvm.ident = !{!8}
!air.version = !{!9}
!air.language_version = !{!10}
!air.compile_options = !{!11, !12, !13}
!air.vertex = !{!14}

!0 = !{i32 1, !"wchar_size", i32 4}
!1 = !{i32 7, !"frame-pointer", i32 2}
!2 = !{i32 7, !"air.max_device_buffers", i32 31}
!3 = !{i32 7, !"air.max_constant_buffers", i32 31}
!4 = !{i32 7, !"air.max_threadgroup_buffers", i32 31}
!5 = !{i32 7, !"air.max_textures", i32 128}
!6 = !{i32 7, !"air.max_read_write_textures", i32 8}
!7 = !{i32 7, !"air.max_samplers", i32 16}
!8 = !{!"Apple metal version 32023.886 (metalfe-32023.886.1)"}
!9 = !{i32 2, i32 8, i32 0}
!10 = !{!"Metal", i32 4, i32 0, i32 0}
!11 = !{!"air.compile.denorms_disable"}
!12 = !{!"air.compile.fast_math_enable"}
!13 = !{!"air.compile.framebuffer_fetch_enable"}
!14 = !{ptr @vertex_ray76, !15, !18}
!15 = !{!16, !17}
!16 = !{!"air.position", !"air.arg_type_name", !"float4", !"air.arg_name", !"position"}
!17 = !{!"air.vertex_output", !"generated(5colorDv4_f)", !"air.arg_type_name", !"float4", !"air.arg_name", !"color"}
!18 = !{!19, !20}
!19 = !{i32 0, !"air.vertex_id", !"air.arg_type_name", !"uint", !"air.arg_name", !"id"}
!20 = !{i32 1, !"air.instance_acceleration_structure", !"air.location_index", i32 0, i32 1, !"air.read", !"air.arg_type_name", !"acceleration_structure<instancing>", !"air.arg_name", !"scene"}
