; Authored M60 pair: fullscreen triangle, red payload, one active group per object.
target datalayout = "e-p:64:64-i64:64-n8:16:32:64"
target triple = "air64-apple-macosx13.0.0"
define void @object60(ptr addrspace(6) %payload, ptr addrspace(3) %grid, i32 %tid) {
entry:
  %leader = icmp eq i32 %tid, 0
  br i1 %leader, label %emit, label %done
emit:
  store <4 x float> <float 1.0, float 0.0, float 0.0, float 1.0>, ptr addrspace(6) %payload, align 16
  call void @air.set_threadgroups_per_grid_mesh_properties(ptr addrspace(3) %grid, <3 x i32> <i32 1, i32 1, i32 1>)
  br label %done
done:
  ret void
}
define void @mesh60(ptr addrspace(7) %mesh, ptr addrspace(6) %payload, i32 %tid) {
entry:
  %leader = icmp eq i32 %tid, 0
  br i1 %leader, label %emit, label %done
emit:
  %color = load <4 x float>, ptr addrspace(6) %payload, align 16
  call void @air.set_position_mesh(ptr addrspace(7) %mesh, i32 0, <4 x float> <float -1.0, float -1.0, float 0.0, float 1.0>)
  call void @air.set_position_mesh(ptr addrspace(7) %mesh, i32 1, <4 x float> <float 3.0, float -1.0, float 0.0, float 1.0>)
  call void @air.set_position_mesh(ptr addrspace(7) %mesh, i32 2, <4 x float> <float -1.0, float 3.0, float 0.0, float 1.0>)
  call void @air.set_vertex_data_mesh.v4f32(ptr addrspace(7) %mesh, i32 0, i32 0, <4 x float> %color)
  call void @air.set_vertex_data_mesh.v4f32(ptr addrspace(7) %mesh, i32 0, i32 1, <4 x float> %color)
  call void @air.set_vertex_data_mesh.v4f32(ptr addrspace(7) %mesh, i32 0, i32 2, <4 x float> %color)
  call void @air.set_index_mesh(ptr addrspace(7) %mesh, i32 0, i32 0)
  call void @air.set_index_mesh(ptr addrspace(7) %mesh, i32 1, i32 1)
  call void @air.set_index_mesh(ptr addrspace(7) %mesh, i32 2, i32 2)
  call void @air.set_primitive_count_mesh(ptr addrspace(7) %mesh, i32 1)
  br label %done
done:
  ret void
}
declare void @air.set_threadgroups_per_grid_mesh_properties(ptr addrspace(3), <3 x i32>)
declare void @air.set_position_mesh(ptr addrspace(7), i32, <4 x float>)
declare void @air.set_vertex_data_mesh.v4f32(ptr addrspace(7), i32, i32, <4 x float>)
declare void @air.set_index_mesh(ptr addrspace(7), i32, i32)
declare void @air.set_primitive_count_mesh(ptr addrspace(7), i32)
!air.object = !{!0}
!air.mesh = !{!10}
!0 = !{ptr @object60, !1, !2, !20}
!1 = !{}
!2 = !{!3, !4, !5}
!3 = !{i32 0, !"air.payload", !"air.arg_type_size", i32 16, !"air.arg_type_align_size", i32 16, !"air.arg_type_name", !"float4", !"air.arg_name", !"payload"}
!4 = !{i32 1, !"air.mesh_grid_properties", !"air.arg_type_name", !"mesh_grid_properties", !"air.arg_name", !"grid"}
!5 = !{i32 2, !"air.thread_index_in_threadgroup", !"air.arg_type_name", !"uint", !"air.arg_name", !"tid"}
!10 = !{ptr @mesh60, !1, !11, !20}
!11 = !{!12, !13, !5}
!12 = !{i32 0, !"air.mesh", !14}
!13 = !{i32 1, !"air.payload", !"air.arg_type_size", i32 16, !"air.arg_type_align_size", i32 16, !"air.arg_type_name", !"float4", !"air.arg_name", !"payload"}
!14 = !{!"air.mesh_type_info", !15, !1, i32 3, i32 1, !"air.triangle"}
!15 = !{!16, !17}
!16 = !{!"air.position", !"air.arg_type_name", !"float4", !"air.arg_name", !"position"}
!17 = !{!"air.mesh_vertex_data", i32 0, !"generated(5colorDv4_f)", !"air.arg_type_name", !"float4", !"air.arg_name", !"color"}
!20 = !{!"air.max_work_group_size", i32 32}
