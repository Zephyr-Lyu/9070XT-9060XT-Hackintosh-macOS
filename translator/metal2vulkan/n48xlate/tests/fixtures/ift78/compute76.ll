; ModuleID = 'air'
source_filename = "compute76"
target datalayout = "e-p:64:64:64-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v24:32:32-v32:32:32-v48:64:64-v64:64:64-v96:128:128-v128:128:128-v192:256:256-v256:256:256-v512:512:512-v1024:1024:1024-n8:16:32"
target triple = "air64_v28-apple-macosx26.7.0"

%struct.Params76 = type { i32, i32, i32, i32 }
%struct.Hit76 = type { i32, i32, i32, i32, float, i32 }

; Function Attrs: mustprogress nounwind willreturn
define void @compute76(ptr addrspace(1) %scene.coerce, ptr addrspace(1) nocapture noundef writeonly "air-buffer-no-alias" %out, ptr addrspace(2) nocapture noundef readonly align 4 dereferenceable(16) "air-buffer-no-alias" %p, i32 noundef %tid) local_unnamed_addr #0 {
entry:
  %rem.i = and i32 %tid, 7
  %0 = tail call fast float @air.convert.f.f32.u.i32(i32 %rem.i) #4
  %add.i = fadd fast float %0, 0x3FD7AE1480000000
  %mul.i = fmul fast float %add.i, 2.500000e-01
  %add1.i = fadd fast float %mul.i, -1.000000e+00
  %div9.i = lshr i32 %tid, 3
  %1 = tail call fast float @air.convert.f.f32.u.i32(i32 %div9.i) #4
  %add2.i = fadd fast float %1, 0x3FCD70A3E0000000
  %mul3.i = fmul fast float %add2.i, 2.500000e-01
  %add4.i = fadd fast float %mul3.i, -1.000000e+00
  %2 = insertelement <3 x float> <float poison, float poison, float 8.000000e+00>, float %add1.i, i64 0
  %vecinit6.i = insertelement <3 x float> %2, float %add4.i, i64 1
  %mask = getelementptr inbounds %struct.Params76, ptr addrspace(2) %p, i64 0, i32 0
  %3 = load i32, ptr addrspace(2) %mask, align 4, !tbaa !23, !alias.scope !28, !noalias !31
  %4 = tail call ptr addrspace(1) @air.get_null_intersection_function_table() #5
  %5 = tail call { i32, float, i32, i32, ptr addrspace(1), i32, i32, <2 x float>, i1 } @air.intersect.instancing.triangle_data(<3 x float> %vecinit6.i, <3 x float> <float 0.000000e+00, float 0.000000e+00, float -1.000000e+00>, float 0x3F50624DE0000000, float 1.000000e+02, ptr addrspace(1) readonly %scene.coerce, i32 %3, ptr addrspace(1) readonly %4, ptr null, i64 0, i32 0, i32 0, i32 0, i32 0, i32 1, i32 3, i32 -1, i32 -1, i32 0, i1 false, i1 false) #6
  %6 = extractvalue { i32, float, i32, i32, ptr addrspace(1), i32, i32, <2 x float>, i1 } %5, 0
  %7 = extractvalue { i32, float, i32, i32, ptr addrspace(1), i32, i32, <2 x float>, i1 } %5, 1
  %8 = extractvalue { i32, float, i32, i32, ptr addrspace(1), i32, i32, <2 x float>, i1 } %5, 2
  %9 = extractvalue { i32, float, i32, i32, ptr addrspace(1), i32, i32, <2 x float>, i1 } %5, 3
  %10 = extractvalue { i32, float, i32, i32, ptr addrspace(1), i32, i32, <2 x float>, i1 } %5, 5
  %11 = extractvalue { i32, float, i32, i32, ptr addrspace(1), i32, i32, <2 x float>, i1 } %5, 6
  %cmp = icmp ne i32 %6, 0
  %conv = zext i1 %cmp to i32
  %idxprom = zext i32 %tid to i64
  %v.sroa.0.0..sroa_idx = getelementptr inbounds %struct.Hit76, ptr addrspace(1) %out, i64 %idxprom, i32 0
  store i32 %conv, ptr addrspace(1) %v.sroa.0.0..sroa_idx, align 4, !tbaa.struct !34, !alias.scope !38, !noalias !39
  %v.sroa.4.0..sroa_idx6 = getelementptr inbounds %struct.Hit76, ptr addrspace(1) %out, i64 %idxprom, i32 1
  store i32 %8, ptr addrspace(1) %v.sroa.4.0..sroa_idx6, align 4, !tbaa.struct !40, !alias.scope !38, !noalias !39
  %v.sroa.5.0..sroa_idx8 = getelementptr inbounds %struct.Hit76, ptr addrspace(1) %out, i64 %idxprom, i32 2
  store i32 %10, ptr addrspace(1) %v.sroa.5.0..sroa_idx8, align 4, !tbaa.struct !41, !alias.scope !38, !noalias !39
  %v.sroa.6.0..sroa_idx10 = getelementptr inbounds %struct.Hit76, ptr addrspace(1) %out, i64 %idxprom, i32 3
  store i32 %11, ptr addrspace(1) %v.sroa.6.0..sroa_idx10, align 4, !tbaa.struct !42, !alias.scope !38, !noalias !39
  %v.sroa.7.0..sroa_idx12 = getelementptr inbounds %struct.Hit76, ptr addrspace(1) %out, i64 %idxprom, i32 4
  store float %7, ptr addrspace(1) %v.sroa.7.0..sroa_idx12, align 4, !tbaa.struct !43, !alias.scope !38, !noalias !39
  %v.sroa.8.0..sroa_idx14 = getelementptr inbounds %struct.Hit76, ptr addrspace(1) %out, i64 %idxprom, i32 5
  store i32 %9, ptr addrspace(1) %v.sroa.8.0..sroa_idx14, align 4, !tbaa.struct !44, !alias.scope !38, !noalias !39
  ret void
}

; Function Attrs: mustprogress nounwind willreturn
declare { i32, float, i32, i32, ptr addrspace(1), i32, i32, <2 x float>, i1 } @air.intersect.instancing.triangle_data(<3 x float>, <3 x float>, float, float, ptr addrspace(1) readonly, i32, ptr addrspace(1) readonly, ptr, i64, i32, i32, i32, i32, i32, i32, i32, i32, i32, i1, i1) local_unnamed_addr #1

; Function Attrs: inaccessiblememonly mustprogress nofree nounwind readonly willreturn
declare ptr addrspace(1) @air.get_null_intersection_function_table() local_unnamed_addr #2

; Function Attrs: mustprogress nofree nosync nounwind readnone willreturn
declare float @air.convert.f.f32.u.i32(i32) local_unnamed_addr #3

attributes #0 = { mustprogress nounwind willreturn "approx-func-fp-math"="true" "frame-pointer"="all" "min-legal-vector-width"="96" "no-builtins" "no-infs-fp-math"="true" "no-nans-fp-math"="true" "no-signed-zeros-fp-math"="true" "no-trapping-math"="true" "stack-protector-buffer-size"="8" "unsafe-fp-math"="true" }
attributes #1 = { mustprogress nounwind willreturn }
attributes #2 = { inaccessiblememonly mustprogress nofree nounwind readonly willreturn }
attributes #3 = { mustprogress nofree nosync nounwind readnone willreturn }
attributes #4 = { nounwind readnone willreturn }
attributes #5 = { inaccessiblememonly nounwind readonly willreturn }
attributes #6 = { nounwind willreturn }

!llvm.module.flags = !{!0, !1, !2, !3, !4, !5, !6, !7}
!llvm.ident = !{!8}
!air.version = !{!9}
!air.language_version = !{!10}
!air.compile_options = !{!11, !12, !13}
!air.kernel = !{!14}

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
!14 = !{ptr @compute76, !15, !16}
!15 = !{}
!16 = !{!17, !18, !20, !22}
!17 = !{i32 0, !"air.instance_acceleration_structure", !"air.location_index", i32 0, i32 1, !"air.read", !"air.arg_type_name", !"acceleration_structure<instancing>", !"air.arg_name", !"scene"}
!18 = !{i32 1, !"air.buffer", !"air.location_index", i32 1, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.struct_type_info", !19, !"air.arg_type_size", i32 24, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"Hit76", !"air.arg_name", !"out"}
!19 = !{i32 0, i32 4, i32 0, !"uint", !"hit", i32 4, i32 4, i32 0, !"uint", !"primitive", i32 8, i32 4, i32 0, !"uint", !"instance", i32 12, i32 4, i32 0, !"uint", !"user", i32 16, i32 4, i32 0, !"float", !"distance", i32 20, i32 4, i32 0, !"uint", !"geometry"}
!20 = !{i32 2, !"air.buffer", !"air.buffer_size", i32 16, !"air.location_index", i32 2, i32 1, !"air.read", !"air.address_space", i32 2, !"air.struct_type_info", !21, !"air.arg_type_size", i32 16, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"Params76", !"air.arg_name", !"p"}
!21 = !{i32 0, i32 4, i32 0, !"uint", !"mask", i32 4, i32 4, i32 0, !"uint", !"pad0", i32 8, i32 4, i32 0, !"uint", !"pad1", i32 12, i32 4, i32 0, !"uint", !"pad2"}
!22 = !{i32 3, !"air.thread_position_in_grid", !"air.arg_type_name", !"uint", !"air.arg_name", !"tid"}
!23 = !{!24, !25, i64 0}
!24 = !{!"_ZTS8Params76", !25, i64 0, !25, i64 4, !25, i64 8, !25, i64 12}
!25 = !{!"int", !26, i64 0}
!26 = !{!"omnipotent char", !27, i64 0}
!27 = !{!"Simple C++ TBAA"}
!28 = !{!29}
!29 = distinct !{!29, !30, !"air-alias-scope-arg(2)"}
!30 = distinct !{!30, !"air-alias-scopes(compute76)"}
!31 = !{!32, !33}
!32 = distinct !{!32, !30, !"air-alias-scope-arg(0)"}
!33 = distinct !{!33, !30, !"air-alias-scope-arg(1)"}
!34 = !{i64 0, i64 4, !35, i64 4, i64 4, !35, i64 8, i64 4, !35, i64 12, i64 4, !35, i64 16, i64 4, !36, i64 20, i64 4, !35}
!35 = !{!25, !25, i64 0}
!36 = !{!37, !37, i64 0}
!37 = !{!"float", !26, i64 0}
!38 = !{!33}
!39 = !{!32, !29}
!40 = !{i64 0, i64 4, !35, i64 4, i64 4, !35, i64 8, i64 4, !35, i64 12, i64 4, !36, i64 16, i64 4, !35}
!41 = !{i64 0, i64 4, !35, i64 4, i64 4, !35, i64 8, i64 4, !36, i64 12, i64 4, !35}
!42 = !{i64 0, i64 4, !35, i64 4, i64 4, !36, i64 8, i64 4, !35}
!43 = !{i64 0, i64 4, !36, i64 4, i64 4, !35}
!44 = !{i64 0, i64 4, !35}
