// Needs the real AIR captures under ref/real-air (not published): cargo test --features reviewer-fixtures
#![cfg(feature = "reviewer-fixtures")]
use n48xlate::vft::package;
use serde_json::{json,Value};
fn validate(r:Value)->(Vec<u8>,Value) {
    let (spv,meta)=package(&serde_json::to_vec(&r).unwrap()).unwrap();
    let tmp=std::env::temp_dir().join(format!("m76-{:?}",std::thread::current().id()));
    std::fs::create_dir_all(&tmp).unwrap();metal2vulkan::tools::spirv_val_bytes(&spv,&tmp).unwrap();
    (spv,serde_json::from_slice(&meta).unwrap())
}
fn real()->Value {
    json!({"version":1,"ll":include_str!("../../../ref/real-air/table_compute.ll"),"deps":[
        {"symbol":"plus10","ll":include_str!("../../../ref/real-air/plus10.ll")},
        {"symbol":"plus20","ll":include_str!("../../../ref/real-air/plus20.ll")} ]})
}
#[test] fn groups_signature_superset_real_air() {
    let r=real();let (base,_)=validate(r.clone());
    let mut grouped=r;grouped["groups_policy"]=json!("signature_superset");grouped["groups"]=json!({"group_name":["plus10"]});
    let (spv,m)=validate(grouped);assert_eq!(base,spv);assert_eq!(m["visible_candidates"].as_array().unwrap().len(),2);
}
fn external()->Value {
    let ll=include_str!("../../../ref/real-air/table_compute.ll");
    let ll=ll.lines().filter(|l|!l.contains("%1 = tail call ptr")&&!l.contains("%2 = bitcast")&&!l.starts_with("declare ptr @air.get_function_pointer")).map(|l|l.replace("i32 %2(i32 noundef 7)","i32 @plus10(i32 noundef 7)").replace("!\"air.visible_function_table\"","!\"air.buffer\"").replace("!\"visible_function_table\"","!\"uint\"")).collect::<Vec<_>>().join("\n");
    // The unused original table parameter is now a plain buffer. Keep real
    // compiler attributes, numeric SSA IDs, metadata and actual external AIR.
    let mut r=real();r["ll"]=json!(ll+"\ndeclare i32 @plus10(i32)\n");r["mode"]=json!("external");r
}
#[test] fn external_definition_real_air() {let (spv,_)=validate(external());let asm=metal2vulkan::disassemble(&spv).unwrap();assert!(!asm.contains("OpFunctionPointer"));}
#[test] fn external_duplicate_unresolved_and_tables_refused() {
    let mut r=external();r["deps"][1]=r["deps"][0].clone();assert!(package(&serde_json::to_vec(&r).unwrap()).unwrap_err().contains("duplicate"));
    let mut r=external();r["deps"]=json!([r["deps"][1].clone()]);assert!(package(&serde_json::to_vec(&r).unwrap()).is_err());
    let mut r=real();r["mode"]=json!("external");assert!(package(&serde_json::to_vec(&r).unwrap()).unwrap_err().contains("tables/rays"));
}
