use super::*;
const TABLE: &str = include_str!("../tests/fixtures/ift78/table/compute76.ll");
const BOOL: &str = include_str!("../tests/fixtures/ift78/table/callback76.ll");
const PAIR: &str = include_str!("../tests/fixtures/ift78/pair/callback76.ll");
const BOX: &str = include_str!("../tests/fixtures/ift78/box/callback76.ll");
fn validate(ll: &str, entry: &str, stage: &str, callback: Option<&str>, tag: &str) -> String {
    let functions: Vec<Value> = callback.into_iter().map(|ll|json!({"name":"callback76","ll":ll})).collect();
    let (spv, meta) = package(&serde_json::to_vec(&json!({"ll":ll,"entry":entry,"stage":stage,"functions":functions})).unwrap()).unwrap();
    let meta: Value = serde_json::from_slice(&meta).unwrap();
    assert_eq!(meta["rt72"]["tables"], json!([3]));
    assert_eq!(meta["rt72"]["signature"], 3);
    assert_eq!(meta["rt72"]["buffers"], if callback.is_some(){json!([7])}else{json!([])});
    assert_eq!(meta["rt72"]["functions"], if callback.is_some(){json!([{"name":"callback76","id":1}])}else{json!([])});
    let dir = std::env::temp_dir().join(format!("m78-{tag}-{stage}"));
    std::fs::create_dir_all(&dir).unwrap();
    metal2vulkan::tools::spirv_val_bytes(&spv,&dir).unwrap();
    let asm = metal2vulkan::disassemble(&spv).unwrap();
    assert!(asm.contains("Binding 3"));
    assert!(asm.contains("OpRayQueryInitializeKHR"));
    asm
}
#[test] fn real_bool() { let asm=validate(TABLE,"compute76","kernel",Some(BOOL),"bool");assert!(asm.contains("OpRayQueryConfirmIntersectionKHR")); }
#[test] fn real_pair() { validate(include_str!("../tests/fixtures/ift78/pair/compute76.ll"),"compute76","kernel",Some(PAIR),"pair"); }
#[test] fn real_box() { let asm=validate(include_str!("../tests/fixtures/ift78/box/compute76.ll"),"compute76","kernel",Some(BOX),"box");assert!(asm.contains("OpRayQueryGenerateIntersectionKHR")); }
#[test] fn real_empty_and_opaque() { validate(TABLE,"compute76","kernel",None,"empty"); }
// The captured render entries have no table. Add a direct parameter/metadata
// and replace their null-table call operand; keep the real stage IO and body.
fn render_table(stage: &str) -> String {
    let src=if stage=="vertex" {include_str!("../tests/fixtures/ift78/vertex_ray76.ll")} else {include_str!("../tests/fixtures/ift78/fragment_ray76.ll")};
    let mut lines:Vec<String>=src.lines().map(str::to_string).collect();
    let name=format!("{stage}_ray76");
    let def=lines.iter_mut().find(|s|s.starts_with("define ")&&s.contains(&format!("@{name}("))).unwrap();
    let end=def.rfind(") local_unnamed_addr").unwrap();
    let start=def.find(&format!("@{name}(")).unwrap()+name.len()+2;
    let index=operands(&def[start..end]).len();
    def.insert_str(end,", ptr addrspace(1) %table.coerce");
    let root=lines.iter().find(|s|s.starts_with(&format!("!air.{stage} ="))).unwrap();
    let entry_id=root.split("!{").nth(1).unwrap().trim_end_matches('}');
    let entry=lines.iter().find(|s|s.starts_with(&format!("{entry_id} ="))).unwrap();
    let args_id=entry.split(',').nth(2).unwrap().trim().trim_end_matches('}').to_string();
    let args=lines.iter_mut().find(|s|s.starts_with(&format!("{args_id} ="))).unwrap();
    args.insert_str(args.rfind('}').unwrap(),", !900");
    // Null is produced by get_null_intersection_function_table in real AIR.
    let null=lines.iter().find(|s|s.contains("call ")&&s.contains("@air.get_null_intersection_function_table")).unwrap().split(" = ").next().unwrap().trim().to_string();
    for l in &mut lines { if l.contains("call ")&&l.contains("@air.intersect."){*l=l.replace(&format!("readonly {null}, ptr null"),"readonly %table.coerce, ptr null").replace("i32 0, i32 1, i32 3,", "i32 0, i32 2, i32 3,");} }
    lines.push(format!("!900 = !{{i32 {index}, !\"air.intersection_function_table\", !\"air.location_index\", i32 3, i32 1, !\"air.read_write\", !\"air.arg_type_name\", !\"intersection_function_table<instancing, triangle_data>\"}}"));
    lines.join("\n")+"\n"
}
#[test] fn real_render_tables() { for stage in ["vertex","fragment"] {for (tag,cb) in [("bool",BOOL),("pair",PAIR),("box",BOX)] {validate(&render_table(stage),&format!("{stage}_ray76"),stage,Some(cb),tag);}} }
