define void @k(ptr addrspace(3) %temp, ptr addrspace(1) %out, i32 %i) {
entry:
 %slot = getelementptr i32, ptr addrspace(3) %temp, i32 %i
 store i32 %i, ptr addrspace(3) %slot, align 4
 %v = load i32, ptr addrspace(3) %slot, align 4
 store i32 %v, ptr addrspace(1) %out, align 4
 ret void
}
!air.kernel = !{!0}
!0 = !{ptr @k, !1, !2}
!1 = !{}
!2 = !{!3, !4, !5}
!3 = !{i32 0, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 3, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"uint", !"air.arg_name", !"temp"}
!4 = !{i32 1, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.write", !"air.address_space", i32 1, !"air.arg_type_name", !"uint*", !"air.arg_name", !"out"}
!5 = !{i32 2, !"air.thread_position_in_threadgroup", !"air.arg_type_name", !"uint", !"air.arg_name", !"i"}
