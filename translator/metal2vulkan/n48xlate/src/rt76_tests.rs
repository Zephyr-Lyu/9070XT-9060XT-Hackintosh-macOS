use super::*;
fn validate(ll:&str,entry:&str,stage:&str,functions:Value)->(String,Value) {
    let (spv,meta)=package(&serde_json::to_vec(&json!({"ll":ll,"entry":entry,"stage":stage,"functions":functions})).unwrap()).unwrap();
    let tmp=std::env::temp_dir().join(format!("rt76-{:?}",std::thread::current().id()));std::fs::create_dir_all(&tmp).unwrap();
    metal2vulkan::tools::spirv_val_bytes(&spv,&tmp).unwrap();
    (metal2vulkan::disassemble(&spv).unwrap(),serde_json::from_slice(&meta).unwrap())
}
#[cfg(feature = "reviewer-fixtures")] // reads ref/real-air (not published)
#[test] fn real_runtime_compiler_ray_validates() {
    let (asm,meta)=validate(include_str!("../../../ref/real-air/ray72.ll"),"ray72","kernel",json!([]));
    assert!(asm.contains("OpRayQueryInitializeKHR"));assert_eq!(meta["rt72"]["as_binding"],0);
}
const PAIR:&str=r#"define { i1, i1 } @pair(ptr addrspace(1) nocapture readonly %0) {
entry:
  %v = load i32, ptr addrspace(1) %0, align 4
  %yes = icmp ne i32 %v, 0
  %r = insertvalue { i1, i1 } zeroinitializer, i1 %yes, 0
  ret { i1, i1 } %r
}
!air.intersection = !{!50}
!50 = !{ptr @pair, !51, !54, !"air.triangle", !"air.instancing", !"air.triangle_data"}
!51 = !{!52, !53}
!52 = !{!"air.accept_intersection", !"air.arg_type_name", !"bool"}
!53 = !{!"air.continue_search", !"air.arg_type_name", !"bool"}
!54 = !{!55}
!55 = !{i32 0, !"air.buffer", !"air.location_index", i32 7, i32 1, !"air.read", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"uint"}
"#;
#[test] fn pair_callback_and_table_buffer_all_stages() {
    let k=include_str!("rt72_fixture.ll").replace("%out","%0").replace("%as","%1")
        .replace("ptr addrspace(1) %1) {","ptr addrspace(1) %1, ptr addrspace(1) %2) {")
        .replace("ptr addrspace(1) null, ptr null","ptr addrspace(1) %2, ptr null")
        .replace("!2 = !{!3, !4}","!2 = !{!3, !4, !5}")+"\n!5 = !{i32 2, !\"air.intersection_function_table\", !\"air.location_index\", i32 6, i32 1, !\"air.read\", !\"air.arg_type_name\", !\"intersection_function_table<instancing, triangle_data>\"}\n";
    for stage in ["kernel","vertex","fragment"] {
        let ll=k.replace("!air.kernel",&format!("!air.{stage}"));
        let (asm,m)=validate(&ll,"k",stage,json!([{"name":"pair","ll":PAIR}]));
        assert_eq!(m["rt72"]["buffers"],json!([7]));
        assert!(asm.contains("OpBranchConditional"));assert!(asm.contains("OpRayQueryConfirmIntersectionKHR"));
    }
}
#[test] fn unsupported_winding_geometry_culling_are_explicit() {
    let ll=include_str!("rt72_fixture.ll");
    for args in ["i64 0, i32 1, i32 0, i32 0", "i64 0, i32 %winding, i32 0, i32 0", "i64 0, i32 0, i32 0, i32 1"] {
        assert!(check_source(&ll.replace("i64 0, i32 0, i32 0, i32 0",args)).is_err());
    }
}

#[test] fn mixed_direct_and_argument_buffer_as_refused() {
    let request=json!({"ll":include_str!("rt76_mixed.ll"),"entry":"k"});
    let error=package(&serde_json::to_vec(&request).unwrap()).unwrap_err();
    assert!(error.contains("mixed direct/address roots"),"{error}");
}
