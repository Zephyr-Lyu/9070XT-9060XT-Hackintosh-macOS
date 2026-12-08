// Needs the reviewer AIR captures under ref/probe2 (not published): cargo test --features reviewer-fixtures
#![cfg(feature = "reviewer-fixtures")]
//! CPU-only witnesses from the reviewer's AIR. No Metal device or bundle load.
use serde_json::{json, Value};
use n48xlate::{translate_text, trim_meta};
#[path = "support/address_graph_v56.rs"] mod graph;
use graph::{Asm, AddressProbe, OUTPUT};
const KARR: &str = include_str!("../../../ref/probe2/karr.ll");
const KELEM: &str = include_str!("../../../ref/probe2/kelem.ll");
fn translate(ll: &str, tag: &str) -> (Asm, Value) {
    let (spv, meta) = translate_text(ll, [64,1,1]).unwrap();
    let tmp = std::path::Path::new(env!("CARGO_MANIFEST_DIR")).join("../target/m57-validation").join(tag);
    metal2vulkan::tools::spirv_val_bytes(&spv, &tmp).unwrap();
    std::fs::remove_dir_all(tmp).unwrap();
    (Asm::new(&spv), serde_json::from_slice(&meta).unwrap())
}
#[test]
fn trim_adds_only_sources_to_embedded_kinds() {
    let kinds = ["EmbeddedArgBufferTexture", "EmbeddedArgBufferSampler", "EmbeddedArgBufferBuffer", "Texture", "Sampler", "Buffer"];
    for kind in kinds {
        let full = json!({"bindings":[{"kind":kind,"descriptor":{"set":0,"binding":32,"count":3},"embedded_source":{"buffer_index":5,"field_offset":24}}]});
        let trimmed: Value = serde_json::from_slice(&trim_meta(&full,0)).unwrap();
        let b = &trimmed["bindings"][0];
        assert_eq!(b["descriptor"],full["bindings"][0]["descriptor"]);
        assert_eq!(b.get("embedded_source").is_some(),kind.starts_with("Embedded"));
        if kind.starts_with("Embedded") { assert_eq!(b["embedded_source"],full["bindings"][0]["embedded_source"]); }
    }
    assert_eq!(n48xlate::n48x_abi_version(),2);
}
#[test]
fn karr_retains_fixed_array_and_complete_source() {
    let (a,m)=translate(KARR,"karr");
    let b=m["bindings"].as_array().unwrap().iter().find(|b| b["kind"]=="EmbeddedArgBufferTexture").unwrap();
    assert_eq!(b["descriptor"],json!({"set":0,"binding":32,"count":3}));
    assert_eq!(b["embedded_source"]["buffer_index"],0);
    assert_eq!(b["embedded_source"]["field_offset"],0);
    let var=a.binding(0,32); let pointer=a.def(&a.def(&var)[1]);
    let array=a.def(&pointer[2]); assert_eq!(array[0],"OpTypeArray"); assert_eq!(a.constant(&array[2]),3);
    let old: Value=serde_json::from_str(include_str!("../../../ref/probe2/karr.trimmed-meta.json")).unwrap();
    let mut projected=m.clone(); for b in projected["bindings"].as_array_mut().unwrap() { b.as_object_mut().unwrap().remove("embedded_source"); }
    assert_eq!(projected,old);
}
fn check_selected(ll: &str, tag: &str, elements: &[u64], dynamic: bool) {
    let (a,m)=translate(ll,tag);
    assert!(!m["bindings"].as_array().unwrap().iter().any(|b| b["kind"]=="EmbeddedArgBufferTexture"));
    assert!(!a.rows.iter().any(|r| r.len()==4 && r[0]=="OpDecorate" && r[2]=="Binding" && r[3]=="32"));
    let image=a.image_operand("OpImageFetch");
    let slot=a.heap(&image,0,"2D",0,1,"Unknown"); let low=a.masked_low_word(&slot,131071);
    // The existing expression evaluator maps binding 0 to OUTPUT. Seed the actual
    // argument-buffer base there; each 24-byte element has a distinct 64-bit ID.
    for &element in elements {
        let mut p=AddressProbe::empty(&a,element);
        for i in 0..5 { p.word(OUTPUT+24*i,0xaabbccdd_00020000+91+i); }
        let wanted=if dynamic {element} else {1};
        assert_eq!(p.address(&a.def(&low)[2]),OUTPUT+24*wanted,"actual handle address");
        assert_eq!(p.scalar(&slot),91+wanted,"selected handle low word masked, not element zero");
    }
}
#[test]
fn kelem_constant_one_loads_handle_at_24_via_heap() { check_selected(KELEM,"kelem",&[0],false); }
#[test]
fn kelem_dynamic_element_loads_each_selected_handle() {
    let ll=KELEM.replace("<2 x i32> noundef %gid)", "<2 x i32> noundef %gid, i32 %element)")
        .replace("entry:\n", "entry:\n  %element64 = zext i32 %element to i64\n")
        .replace("%args, i64 1,", "%args, i64 %element64,")
        .replace("!16 = !{!17, !22, !23}", "!16 = !{!17, !22, !23, !1000}");
    let ll=format!("{ll}\n!1000 = !{{i32 3, !\"air.thread_index_in_threadgroup\", !\"air.arg_type_name\", !\"uint\", !\"air.arg_name\", !\"element\"}}\n");
    check_selected(&ll,"kelem-dynamic",&[0,1,2,4],true);
}
#[test]
fn scalar_sampler_source_and_indexed_sampler_heap() {
    let ll=include_str!("fixtures/argbuf_sampler.ll");
    let (_,m)=translate(ll,"sampler");
    let s=m["bindings"].as_array().unwrap().iter().find(|b| b["kind"]=="EmbeddedArgBufferSampler").unwrap();
    assert_eq!(s["descriptor"],json!({"set":0,"binding":160,"count":1}));
    assert_eq!(s["embedded_source"]["buffer_index"],5);
    assert_eq!(s["embedded_source"]["field_offset"],8);
    for index in ["1","%index"] {
        let selected=ll.replace("%args, i64 0,",&format!("%args, i32 {index},"));
        let (a,m)=translate(&selected,if index=="1" {"sampler-one"} else {"sampler-dynamic"});
        assert!(!m["bindings"].as_array().unwrap().iter().any(|b| b["kind"]=="EmbeddedArgBufferSampler"));
        let sampled=a.rows.iter().find(|r| r.first().map(String::as_str)==Some("OpSampledImage")).unwrap();
        let chain=a.chain_for_image(&sampled[3],1); let slot=&chain[3]; let low=a.masked_low_word(slot,2047);
        for element in 0..3 {
            let mut p=AddressProbe::empty(&a,element);
            for i in 0..3 { p.word(graph::ROOT+16*i+8,0x12345678_00001000+41+i); }
            let wanted=if index=="1" {1} else {element};
            assert_eq!(p.address(&a.def(&low)[2]),graph::ROOT+16*wanted+8);
            assert_eq!(p.scalar(slot),41+wanted);
        }
    }
}
#[test]
fn separate_whole_struct_gep_preserves_element_selection() {
    let ll=KELEM.replace("entry:\n","entry:\n  %selected = getelementptr inbounds %struct.Args, ptr addrspace(1) %args, i64 1\n")
        .replace("%args, i64 1,", "%selected, i64 0,");
    check_selected(&ll,"kelem-split",&[0],false);
}
#[test]
fn writable_scalar_keeps_storage_band_and_source() {
    let ll=r#"
%Args = type { ptr addrspace(1) }
define void @k(ptr addrspace(2) %args) {
entry:
  %field = getelementptr inbounds %Args, ptr addrspace(2) %args, i64 0, i32 0
  %tex = load ptr addrspace(1), ptr addrspace(2) %field, align 8
  call void @air.write_texture_2d.v4f32(ptr addrspace(1) %tex, <2 x i32> zeroinitializer, <4 x float> zeroinitializer, i32 0, i32 2)
  ret void
}
declare void @air.write_texture_2d.v4f32(ptr addrspace(1), <2 x i32>, <4 x float>, i32, i32)
!air.kernel = !{!0}
!0 = !{ptr @k, !1, !2}
!1 = !{}
!2 = !{!3}
!3 = !{i32 0, !"air.indirect_buffer", !"air.location_index", i32 5, i32 1, !"air.read", !"air.address_space", i32 2, !"air.struct_type_info", !4, !"air.arg_type_size", i32 8, !"air.arg_type_name", !"Args"}
!4 = !{i32 0, i32 8, i32 0, !"texture2d<float, write>", !"tex", !"air.indirect_argument", !5}
!5 = !{i32 0, !"air.texture", !"air.location_index", i32 0, i32 1, !"air.write", !"air.arg_type_name", !"texture2d<float, write>"}
"#;
    let (a,m)=translate(ll,"storage");
    let b=m["bindings"].as_array().unwrap().iter().find(|b| b["kind"]=="EmbeddedArgBufferTexture").unwrap();
    assert_eq!(b["descriptor"],json!({"set":0,"binding":480,"count":1}));
    assert_eq!(b["embedded_source"]["buffer_index"],5);
    assert_eq!(b["embedded_source"]["field_offset"],0);
    assert_eq!(a.def(&a.image_operand("OpImageWrite"))[2],a.binding(0,480));
}
