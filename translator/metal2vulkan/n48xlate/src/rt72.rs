//! M72 opt-in native ray-query and finite intersection-function linkage package.
//! Legacy ABI-2 entry points and their frozen output remain untouched.
use super::*;
use serde_json::json;

fn operands(s: &str) -> Vec<&str> {
    let mut depth=0i32;let mut start=0;let mut out=Vec::new();
    for (i,c) in s.char_indices() {match c {'('| '<' | '[' | '{'=>depth+=1,')'|'>'|']'|'}'=>depth-=1,',' if depth==0=>{out.push(s[start..i].trim());start=i+1;},_=>{}}}
    out.push(s[start..].trim());out
}
fn check_source(ll:&str)->Result<(),String> {
    for bad in ["_intersection_query.","get_instance_count_instance_acceleration_structure","get_primitive_acceleration_structure_instance_acceleration_structure"] {
        if ll.contains(bad){return Err(format!("M72: explicit query/shadow accessor {bad} is outside the packaged contract"));}
    }
    check_calls(ll)
}
fn check_calls(ll:&str)->Result<(),String> {
    for l in ll.lines().filter(|l|l.contains("call ") && l.contains("@air.intersect.")) {
        let tail=l.split("@air.intersect.").nth(1).unwrap();let (tags,rest)=tail.split_once('(').ok_or("M72: malformed intersect")?;
        if tags.split('.').any(|t|!matches!(t,"instancing"|"triangle_data"|"world_space_data")) {return Err(format!("M72: unsupported intersect family {tags}"));}
        let end=rest.rfind(')').ok_or("M72: malformed intersect arguments")?;let args=operands(&rest[..end]);
        let count=if tags.contains("instancing"){20}else{18};
        if args.len()!=count {return Err("M72: unexpected intersect argument count".into());}
        // Native lowering does not consume the winding operand. Refuse rather
        // than silently promise counterclockwise or dynamic intersector winding.
        if args[if count==20 {9}else{8}]!="i32 0" {return Err("M72: only default clockwise intersector winding is carried".into());}
        if args[if count==20 {11}else{10}]!="i32 0" {return Err("M72: geometry culling requires the unrequested rayTraversalPrimitiveCulling feature".into());}
    }
    Ok(())
}
// ift_runtime targets shader-converter device-address operands. An authored
// direct Metal AS parameter must stay a pointer until ray_query replaces its
// descriptor root; ptrtoint of that opaque parameter otherwise becomes zero.
fn direct_table_roots(source: &str) -> String {
    let mut roots=Vec::new();
    for l in source.lines() {
        if let Some((name,rest))=l.trim().split_once(" = ptrtoint ptr addrspace(1) ") {
            if name.starts_with("%ift") && name.ends_with(".asaddr") {
                if let Some(value)=rest.strip_suffix(" to i64") {roots.push((l.to_string(),name.to_string(),value.to_string()));}
            }
        }
    }
    let mut out=source.to_string();
    for (line,name,value) in roots {
        out=out.replace(&(line+"\n"),"").replace(&format!("i64 {name}"),&format!("ptr addrspace(1) {value}"));
    }
    out.lines().map(|l| if l.starts_with("declare void @air.reset_intersection_query.") {
        l.replacen("float, float, i64, i32", "float, float, ptr addrspace(1), i32",1)
    } else {l.to_string()}).collect::<Vec<_>>().join("\n")+"\n"
}
// The converter rewrite treats zero/unknown IDs as opaque. Native Metal
// tables require an unset slot to ignore a nonopaque triangle candidate.
fn table_null_entries(source:&str)->String {
    source.lines().map(|line|{
        if line.trim_start().starts_with("switch i64 %ift") {
            if let Some((_,tail))=line.split_once(", label %") {
                if let Some((label,_))=tail.split_once(" [") {
                    if let Some(root)=label.strip_suffix(".tri_commit") {
                        return line.replacen(&format!(", label %{label} ["),&format!(", label %{root}.loop ["),1)
                            .replacen(&format!("i64 0, label %{label} "),&format!("i64 0, label %{root}.loop "),1);
                    }
                }
            }
        }
        line.to_string()
    }).collect::<Vec<_>>().join("\n")+"\n"
}
// Native direct-query tail indexing assumes the two instancing flags. Route
// primitive queries through the identity TLAS with the same instance-shaped
// operands, then project out the instance fields. This is opt-in only.
fn primitive_queries(source:&str)->Result<String,String> {
    let mut out=String::new();let mut helpers=String::new();let mut serial=0;
    for line in source.lines() {
        let Some(at)=line.find("@air.intersect.") else {out.push_str(line);out.push('\n');continue;};
        if !line.contains("call "){out.push_str(line);out.push('\n');continue;}
        let end=line[at..].find('(').unwrap()+at;let name=&line[at+1..end];
        let family=metal2vulkan::meta::AirIntersectionFamily::parse(name)?.ok_or("M72: invalid primitive family")?;
        if family.instancing!=metal2vulkan::meta::AirIntersectionInstancing::None {out.push_str(line);out.push('\n');continue;}
        let args=operands(&line[end+1..line.rfind(')').ok_or("M72: primitive call missing close")?]);
        if args.len()!=18{return Err("M72: primitive query argument count".into());}
        let ret=family.llvm_result_type();let mut inst=family.clone();inst.instancing=metal2vulkan::meta::AirIntersectionInstancing::SingleLevel;let ir=inst.llvm_result_type();
        let types=["<3 x float>","<3 x float>","float","float","ptr addrspace(1)","ptr addrspace(1)","ptr","i64","i32","i32","i32","i32","i32","i32","i32","i32","i32","i1"];
        let params=types.iter().enumerate().map(|(i,t)|format!("{t} %p{i}")).collect::<Vec<_>>();
        let mut call=params.clone();call.insert(5,"i32 255".into());call.insert(18,"i1 false".into());
        let callee=format!("m72.primitive.{serial}");serial+=1;
        out.push_str(&line.replacen(&format!("@{name}("),&format!("@{callee}("),1));out.push('\n');
        helpers.push_str(&format!("define internal {ret} @{callee}({}) {{\nentry:\n  %hit = call {ir} @air.intersect.instancing.{}({})\n",params.join(", "),name.strip_prefix("air.intersect.").unwrap(),call.join(", ")));
        for (i,field) in family.result_fields().iter().enumerate() {
            let from=if i<5{i}else{i+2};let ty=field.llvm_type();let prev=if i==0{"poison".into()}else{format!("%r{}",i-1)};
            helpers.push_str(&format!("  %v{i} = extractvalue {ir} %hit, {from}\n  %r{i} = insertvalue {ret} {prev}, {ty} %v{i}, {i}\n"));
        }
        helpers.push_str(&format!("  ret {ret} %r{}\n}}\n",family.result_fields().len()-1));
        helpers.push_str(&format!("declare {ir} @air.intersect.instancing.{}({})\n",name.strip_prefix("air.intersect.").unwrap(),call.iter().map(|a|a.rsplit_once(' ').unwrap().0).collect::<Vec<_>>().join(", ")));
    }
    out.push_str(&helpers);Ok(out)
}
// Bitcode may contain several entries. Buffer requirements belong to the
// selected entry/callback, never to unrelated numbered metadata in its module.
fn entry_args<'a>(ll:&'a str,name:&str,stage:&str)->Result<Vec<&'a str>,String> {
    let nodes:std::collections::BTreeMap<&str,&str>=ll.lines().filter_map(|l|l.trim().split_once(" = ")).filter(|(k,_)|k.starts_with('!')).collect();
    let refs=|body:&'a str|->Vec<&'a str>{body.split(|c:char|c==','||c=='{'||c=='}'||c.is_whitespace()).filter(|s|s.starts_with('!')&&s.len()>1&&s[1..].bytes().all(|b|b.is_ascii_digit())).collect()};
    let root=nodes.get(format!("!air.{stage}").as_str()).ok_or("M72: missing entry metadata")?;
    let needle=format!("@{name},");
    let entry=refs(root).into_iter().filter_map(|id|nodes.get(id).copied()).find(|node|node.contains(&needle)).ok_or("M72: selected function has no stage metadata")?;
    let entry_refs=refs(entry);let args=entry_refs.get(1).and_then(|id|nodes.get(id)).ok_or("M72: missing argument metadata")?;
    refs(args).into_iter().map(|id|nodes.get(id).copied().ok_or_else(||"M72: missing argument node".to_string())).collect()
}
fn package(request:&[u8])->Result<(Vec<u8>,Vec<u8>),String> {
    let req:Value=serde_json::from_slice(request).map_err(|e|format!("M72 JSON: {e}"))?;
    let ll=req["ll"].as_str().ok_or("M72: missing ll")?;
    let entry=req["entry"].as_str().ok_or("M72: missing entry")?;
    let stage=req["stage"].as_str().unwrap_or("kernel");
    if !matches!(stage,"kernel"|"vertex"|"fragment"){return Err("M72: invalid stage".into());}
    let selected=crate::mesh::select(ll,entry,stage)?;
    let (san,layout)=sanitize_ll_text_with_datalayout(&selected);
    // Metal 262: motion intersects become helpers built on the explicit query intrinsics; the source itself may still not use those.
    let (motion_san,motion)=crate::motion262::rewrite(&san,entry,stage)?;
    if motion {
        for bad in ["_intersection_query.","get_instance_count_instance_acceleration_structure","get_primitive_acceleration_structure_instance_acceleration_structure"] {
            if san.contains(bad){return Err(format!("M72: explicit query/shadow accessor {bad} is outside the packaged contract"));}
        }
        check_calls(&motion_san)?;
    } else {check_source(&san)?;}
    let san=motion_san;
    let arguments=entry_args(&san,entry,stage)?;
    let table_nodes:Vec<String>=arguments.into_iter().filter(|l|l.contains("!\"air.intersection_function_table\"")).map(str::to_string).collect();
    if motion && !table_nodes.is_empty(){return Err("Metal 262: motion ray queries with an intersection function table are not carried".into());}
    if !table_nodes.is_empty() && san.lines().any(|l| l.contains("call ") && l.contains("@air.intersect.") && !l.contains("@air.intersect.instancing.")) {return Err("M72: primitive intersection tables require an instance-AS shader".into());}
    let san=primitive_queries(&san)?;
    let mut required_buffers=std::collections::BTreeSet::new();
    let mut candidates=Vec::new();let mut names=std::collections::BTreeSet::new();
    if let Some(ds)=req["functions"].as_array() {
        if ds.len()>256{return Err("M72: too many linked candidates".into());}
        for d in ds {let name=d["name"].as_str().ok_or("M72: missing function name")?;let text=d["ll"].as_str().ok_or("M72: missing function ll")?;
            if !names.insert(name){return Err("M72: duplicate candidate name".into());}
            let module=sanitize_ll_text_with_datalayout(text).0;
            for line in entry_args(&module,name,"intersection")?.into_iter().filter(|l|l.contains("!\"air.buffer\"")) {
                let b=line.split("!\"air.location_index\", i32 ").nth(1).and_then(|s|s.split(',').next()).and_then(|s|s.trim().parse::<u32>().ok()).ok_or("M72: callback buffer without location")?;
                if b>=31{return Err("M72: callback buffer index outside table".into());}required_buffers.insert(b);
            }
            candidates.push((name.to_string(),module));
        }
    }
    let mut tables=Vec::new();
    for l in &table_nodes {
        let b=l.split("!\"air.location_index\", i32 ").nth(1).and_then(|s|s.split(',').next()).and_then(|s|s.trim().parse::<u32>().ok()).ok_or("M72: table without buffer index")?;
        if b>=31{return Err("M72: table index outside 0..30".into());}tables.push(b);
    }
    if tables.len()>1{return Err("M72: one intersection table per stage supported".into());}
    let refs:Vec<(&str,&str)>=candidates.iter().map(|(a,b)|(a.as_str(),b.as_str())).collect();
    let linkage=crate::linkage_for(&san,&refs)?;
    let st=detect_stage_text(&san)?;
    let source=if tables.is_empty(){metal2vulkan::specialize_linked_module(&san,st,&linkage)?}
        else{metal2vulkan::specialize_runtime_table_module(&san,st,linkage.visible_references,&candidates)?};
    let source=if tables.is_empty(){source}else{table_null_entries(&direct_table_roots(&source))};
    if !tables.is_empty() && source.lines().any(|l|l.contains("!\"air.intersection_function_table\"")) {return Err("M72: table metadata was not converted to runtime storage".into());}
    let records=req["as_record_abi"].as_u64()==Some(1);
    let options=TransformOptions{as_record_abi:records,kernel_local_size:[64,1,1],raster_sample_count:req["samples"].as_u64().and_then(|n|u32::try_from(n).ok()).filter(|n|*n>0),vertex_amplification_count:1,..TransformOptions::default()};
    let (spv,refl)=metal2vulkan::translate_sanitized_native_reflected_unvalidated(&source,st,Path::new(""),options,layout.as_deref())?;
    let r=serde_json::to_value(refl).map_err(|e|e.to_string())?;
    let (spv,patched)=patch_storage_formats(&spv,&r);
    let mut meta:Value=serde_json::from_slice(&trim_meta(&r,patched)).map_err(|e|e.to_string())?;
    // Read the actual emitted types, not the stale shadow resource kind.
    let w:Vec<u32>=spv.chunks_exact(4).map(|b|u32::from_le_bytes(b.try_into().unwrap())).collect();
    let mut as_types=std::collections::BTreeSet::new();let mut pointers=std::collections::BTreeMap::new();let mut vars=Vec::new();let mut binds=std::collections::BTreeMap::new();let mut at=5;let mut address_as=false;
    while at<w.len(){let n=(w[at]>>16)as usize;let op=w[at]&65535;if n==0||at+n>w.len(){return Err("M72: invalid SPIR-V".into());}let a=&w[at+1..at+n];
        match op {4447=>{address_as=true;},5341 if a.len()==1=>{as_types.insert(a[0]);},32 if a.len()==3=>{pointers.insert(a[0],a[2]);},59 if a.len()>=3=>vars.push((a[0],a[1])),71 if a.len()==3&&a[1]==33=>{binds.insert(a[0],a[2]);},_=>{}}at+=n;
    }
    let as_bindings:Vec<u32>=vars.into_iter().filter(|(t,_)|pointers.get(t).is_some_and(|p|as_types.contains(p))).filter_map(|(_,v)|binds.get(&v).copied()).collect();
    if (!records && as_bindings.len()!=1) || as_bindings.len()>1 || as_bindings.iter().any(|b|*b>=31){
        return Err(format!("M72: exactly one direct acceleration structure per stage required: {as_bindings:?}"));}
    // One descriptor is not sufficient proof of one AS: a second query may
    // convert a buffer-carried address. The host has no stable ID or user-ID
    // mapping for that root. OpConvertUToAccelerationStructureKHR = 4447.
    if address_as && !records {return Err("M76: buffer-carried acceleration structures are unsupported, including mixed direct/address roots".into());}
    if records && address_as && !tables.is_empty(){return Err("M99: address-root intersection tables require per-root extent validation".into());}
    if motion && (address_as || as_bindings.is_empty()){return Err("Metal 262: motion ray queries need a directly bound acceleration structure".into());}
    let signature=1u32 | if san.contains(".triangle_data"){2}else{0} | if san.contains(".world_space_data"){4}else{0};
    if as_bindings.is_empty() {
        if !address_as || !tables.is_empty(){return Err("M99: address-only queries require an AS root and no intersection table".into());}
        meta["rt99"]=json!({"as_record_abi":1});
    } else {
    meta["rt72"]=json!({"version":1,"as_binding":as_bindings[0],"tables":tables,"signature":signature,"buffers":required_buffers,"functions":candidates.iter().enumerate().map(|(i,(n,_))|json!({"name":n,"id":i+1})).collect::<Vec<_>>()});
    if motion {meta["rt72"]["motion"]=json!(crate::motion262::MOTION_SLOT);}
    }
    Ok((spv,serde_json::to_vec(&meta).map_err(|e|e.to_string())?))
}
/// JSON: {ll,entry,stage,functions:[{name,ll}]}. Output is SPIR-V and ordinary
/// trimmed metadata with an additive rt72 contract. Free both with n48x_free.
/// # Safety
/// Same ownership and pointer validity rules as n48x_translate.
#[no_mangle]
pub unsafe extern "C" fn n48x_translate_ray_v1(request:*const u8,length:usize,blob:*mut *mut u8,blob_len:*mut usize,meta:*mut *mut u8,meta_len:*mut usize,err:*mut c_char,err_len:usize)->c_int {
    if !blob.is_null(){*blob=std::ptr::null_mut();}if !blob_len.is_null(){*blob_len=0;}if !meta.is_null(){*meta=std::ptr::null_mut();}if !meta_len.is_null(){*meta_len=0;}if !err.is_null()&&err_len>0{*err=0;}
    if request.is_null()||length==0||length>MAX_LL_BYTES||blob.is_null()||blob_len.is_null()||meta.is_null()||meta_len.is_null(){put_err(err,err_len,"M72: bad arguments");return RC_BAD_ARGS;}
    finish(catch_unwind(AssertUnwindSafe(||package(std::slice::from_raw_parts(request,length)))),blob,blob_len,meta,meta_len,err,err_len)
}
/// M99 entry selected once at bridge initialization by Metal 4 processes.
/// Its record ABI cannot add a per-shader policy check to legacy lookups.
/// # Safety
/// Identical pointer/ownership rules to n48x_translate_ray_v1.
#[no_mangle]
pub unsafe extern "C" fn n48x_translate_ray_m99_v1(request:*const u8,length:usize,blob:*mut *mut u8,blob_len:*mut usize,meta:*mut *mut u8,meta_len:*mut usize,err:*mut c_char,err_len:usize)->c_int {
    if !blob.is_null(){*blob=std::ptr::null_mut();}if !blob_len.is_null(){*blob_len=0;}if !meta.is_null(){*meta=std::ptr::null_mut();}if !meta_len.is_null(){*meta_len=0;}if !err.is_null()&&err_len>0{*err=0;}
    if request.is_null()||length==0||length>MAX_LL_BYTES||blob.is_null()||blob_len.is_null()||meta.is_null()||meta_len.is_null(){put_err(err,err_len,"M99: bad arguments");return RC_BAD_ARGS;}
    finish(catch_unwind(AssertUnwindSafe(|| {
        let mut r:Value=serde_json::from_slice(std::slice::from_raw_parts(request,length)).map_err(|e|format!("M99 JSON: {e}"))?;
        if !r.is_object(){return Err("M99: request must be an object".into());}
        r["as_record_abi"]=json!(1);package(&serde_json::to_vec(&r).map_err(|e|e.to_string())?)
    })),blob,blob_len,meta,meta_len,err,err_len)
}
#[cfg(test)]
mod tests {
    use super::*;
    const K:&str=include_str!("rt72_fixture.ll");
    #[test] fn argument_contract_ignores_unrelated_module_entries(){
        let ll=K.to_string()+"\n!90 = !{i32 0, !\"air.buffer\", !\"air.location_index\", i32 30}\n!91 = !{i32 1, !\"air.intersection_function_table\", !\"air.location_index\", i32 29}\n";
        let args=entry_args(&ll,"k","kernel").unwrap();assert_eq!(args.len(),2);assert!(!args.iter().any(|l|l.contains("i32 30")||l.contains("i32 29")));
        let (_,m)=package(&serde_json::to_vec(&json!({"ll":ll,"entry":"k"})).unwrap()).unwrap();let m:Value=serde_json::from_slice(&m).unwrap();assert_eq!(m["rt72"]["tables"],json!([]));
    }
    #[test] fn native_contract(){
        let req=json!({"ll":K,"entry":"k"});let (spv,meta)=package(&serde_json::to_vec(&req).unwrap()).unwrap();
        let r:Value=serde_json::from_slice(&meta).unwrap();assert_eq!(r["rt72"]["as_binding"],5);
        let tmp=std::env::temp_dir().join("m72-native-contract");std::fs::create_dir_all(&tmp).unwrap();
        metal2vulkan::tools::spirv_val_bytes(&spv,&tmp).unwrap();
        let asm=metal2vulkan::disassemble(&spv).unwrap();assert!(asm.contains("OpRayQueryInitializeKHR"));assert!(asm.contains("OpTypeAccelerationStructureKHR"));assert!(asm.contains("Binding 31"));
    }
    #[test] fn primitive_queries_use_identity_tlas_and_correct_flag_tail(){
        let ll=K.replace("instancing.triangle_data","triangle_data")
            .replace("ptr addrspace(1), i32, i32, <2 x float>","ptr addrspace(1), <2 x float>")
            .replace("ptr addrspace(1) %as, i32 255,","ptr addrspace(1) %as,")
            .replace("float, float, ptr addrspace(1), i32, ptr", "float, float, ptr addrspace(1), ptr")
            .replace("i1 false, i1 false)","i1 false)").replace("i1, i1)","i1)")
            .replace("%hit, 6","%hit, 2").replace("air.instance_acceleration_structure","air.primitive_acceleration_structure");
        let normalized=primitive_queries(&ll).unwrap();assert!(normalized.contains("i32 %p12"));assert!(normalized.contains("i1 false, i1 %p17"));
        let (spv,_)=package(&serde_json::to_vec(&json!({"ll":ll,"entry":"k"})).unwrap()).unwrap();
        let tmp=std::env::temp_dir().join("m72-primitive");std::fs::create_dir_all(&tmp).unwrap();metal2vulkan::tools::spirv_val_bytes(&spv,&tmp).unwrap();
    }
    #[test] fn render_stages_validate(){
        for stage in ["vertex","fragment"] {
            let ll=K.replace("air.kernel",&format!("air.{stage}"));
            let request=json!({"ll":ll,"entry":"k","stage":stage});
            let (spv,_)=package(&serde_json::to_vec(&request).unwrap()).unwrap();
            let tmp=std::env::temp_dir().join(format!("m72-{stage}"));std::fs::create_dir_all(&tmp).unwrap();metal2vulkan::tools::spirv_val_bytes(&spv,&tmp).unwrap();
        }
    }
    #[test] fn refuses_unimplemented_contracts(){
        for suffix in ["instancing.motion.triangle_data","multi_level_instancing.triangle_data","instancing.curve_data"] {assert!(check_source(&K.replace("instancing.triangle_data",suffix)).is_err());}
        assert!(check_source(&K.replace("i64 0, i32 0, i32 0","i64 0, i32 1, i32 0")).is_err());
    }
    #[test] fn linked_triangle_and_box_tables_validate(){
        let nulls=table_null_entries("  switch i64 %ift0.fid, label %ift0.tri_commit [ i64 0, label %ift0.tri_commit i64 9223372036854775809, label %ift0.tri_commit i64 1, label %ift0.tri1 ]");
        assert!(nulls.contains("%ift0.fid, label %ift0.loop [ i64 0, label %ift0.loop"));
        assert!(nulls.contains("i64 9223372036854775809, label %ift0.tri_commit"));
        assert!(nulls.contains("i64 1, label %ift0.tri1"));
        let k=K.replace("%out","%0").replace("%as","%1")
            .replace("ptr addrspace(1) %1) {","ptr addrspace(1) %1, ptr addrspace(1) %2) {")
            .replace("ptr addrspace(1) null, ptr null","ptr addrspace(1) %2, ptr null")
            .replace("!2 = !{!3, !4}","!2 = !{!3, !4, !5}") + "\n!5 = !{i32 2, !\"air.intersection_function_table\", !\"air.location_index\", i32 6, i32 1, !\"air.read\", !\"air.arg_type_name\", !\"intersection_function_table<instancing, triangle_data>\"}\n";
        let triangle=r#"define i1 @accept(i32 %0) {
entry:
  %a = icmp eq i32 %0, 0
  ret i1 %a
}
!air.intersection = !{!40}
!40 = !{ptr @accept, !41, !42, !"air.triangle", !"air.instancing", !"air.triangle_data"}
!41 = !{!43}
!42 = !{!44}
!43 = !{!"air.accept_intersection", !"air.arg_type_name", !"bool"}
!44 = !{i32 0, !"air.primitive_id", !"air.arg_type_name", !"uint"}
"#;
        let bbox=r#"define { i1, float } @box() {
entry:
  ret { i1, float } { i1 true, float 5.000000e-01 }
}
!air.intersection = !{!50}
!50 = !{ptr @box, !51, !52, !"air.bounding_box", !"air.instancing", !"air.triangle_data"}
!51 = !{!53, !54}
!52 = !{}
!53 = !{!"air.accept_intersection", !"air.arg_type_name", !"bool"}
!54 = !{!"air.distance", !"air.arg_type_name", !"float"}
"#;
        let request=json!({"ll":k,"entry":"k","functions":[{"name":"accept","ll":triangle},{"name":"box","ll":bbox}]});
        let (spv,meta)=package(&serde_json::to_vec(&request).unwrap()).unwrap();
        let r:Value=serde_json::from_slice(&meta).unwrap();assert_eq!(r["rt72"]["tables"],json!([6]));assert_eq!(r["rt72"]["functions"][1]["id"],2);
        let tmp=std::env::temp_dir().join("m72-table-contract");std::fs::create_dir_all(&tmp).unwrap();metal2vulkan::tools::spirv_val_bytes(&spv,&tmp).unwrap();
        let asm=metal2vulkan::disassemble(&spv).unwrap();assert!(asm.contains("OpRayQueryGenerateIntersectionKHR"));assert!(asm.contains("Binding 6"));
    }
    #[test] fn bad_abi_and_json(){unsafe{let(mut b,mut m)=(std::ptr::null_mut(),std::ptr::null_mut());let(mut nb,mut nm)=(0,0);let mut err=[0;256];assert_eq!(n48x_translate_ray_v1(std::ptr::null(),1,&mut b,&mut nb,&mut m,&mut nm,err.as_mut_ptr(),256),RC_BAD_ARGS);assert_eq!(n48x_translate_ray_v1(b"{".as_ptr(),1,&mut b,&mut nb,&mut m,&mut nm,err.as_mut_ptr(),256),RC_REFUSED);assert!(b.is_null()&&m.is_null());assert_eq!(n48x_abi_version(),2);}}
}

#[cfg(test)]
#[path="rt76_tests.rs"]
mod m76_tests;

#[cfg(test)]
#[path="rt78_tests.rs"]
mod m78_tests;

#[cfg(test)]
mod m99_tests {
    use super::*;
    #[test] fn record_address_and_full_user_id() {
        let src=include_str!("rt76_mixed.ll");
        for stage in ["kernel","vertex","fragment"] {
            let ll=src.replace("!air.kernel", &format!("!air.{stage}"));
            let req=json!({"ll":ll,"entry":"k","stage":stage,"as_record_abi":1});
            let (spv,meta)=package(&serde_json::to_vec(&req).unwrap()).unwrap();
            let path=std::env::temp_dir().join(format!("rt99-{stage}"));std::fs::create_dir_all(&path).unwrap();
            metal2vulkan::tools::spirv_val_bytes(&spv,&path).unwrap();
            let asm=metal2vulkan::disassemble(&spv).unwrap();
            assert!(asm.contains("PhysicalStorageBuffer64"));assert!(asm.contains("OpConvertUToAccelerationStructureKHR"));
            assert!(asm.contains("Aligned 8") && asm.contains("Aligned 4"));
            let m:Value=serde_json::from_slice(&meta).unwrap();assert_eq!(m["rt72"]["as_binding"],5);
        }
        let only=src.lines().filter(|l|!l.contains("%hit =") && !l.contains("%instance =") && !l.contains("%sum =")).collect::<Vec<_>>().join("\n")
            .replace(", ptr addrspace(1) %as,", ",")
            .replace("store i32 %sum,", "store i32 %instance2,")
            .replace("!2 = !{!3, !4, !5}", "!2 = !{!3, !5}")
            .replace("!5 = !{i32 2,", "!5 = !{i32 1,");
        let (spv,m)=package(&serde_json::to_vec(&json!({"ll":only,"entry":"k","as_record_abi":1})).unwrap()).unwrap();
        let path=std::env::temp_dir().join("rt99-address-only");std::fs::create_dir_all(&path).unwrap();metal2vulkan::tools::spirv_val_bytes(&spv,&path).unwrap();
        let m:Value=serde_json::from_slice(&m).unwrap();assert_eq!(m["rt99"]["as_record_abi"],1);assert!(m["rt72"].is_null());
        let request=serde_json::to_vec(&json!({"ll":src,"entry":"k"})).unwrap();
        unsafe {
            let (mut b,mut m)=(std::ptr::null_mut(),std::ptr::null_mut());let (mut nb,mut nm)=(0,0);let mut err=[0;1024];
            assert_eq!(n48x_translate_ray_m99_v1(request.as_ptr(),request.len(),&mut b,&mut nb,&mut m,&mut nm,err.as_mut_ptr(),err.len()),0);
            assert!(nb>20 && nm>0);n48x_free(b,nb);n48x_free(m,nm);
            assert_eq!(n48x_translate_ray_m99_v1(b"[]".as_ptr(),2,&mut b,&mut nb,&mut m,&mut nm,err.as_mut_ptr(),err.len()),RC_REFUSED);
            assert!(b.is_null() && m.is_null() && nb==0 && nm==0);
        }
        assert!(package(&serde_json::to_vec(&json!({"ll":src,"entry":"k"})).unwrap()).unwrap_err().contains("mixed direct/address roots"));
    }
}
#[cfg(test)]
mod motion262_tests {
    use super::*;
    fn run(ll:&str,entry:&str)->(String,Value) {
        let (spv,meta)=package(&serde_json::to_vec(&json!({"ll":ll,"entry":entry,"stage":"kernel","functions":[]})).unwrap()).unwrap();
        let tmp=std::env::temp_dir().join(format!("m262-{:?}",std::thread::current().id()));std::fs::create_dir_all(&tmp).unwrap();
        if let Ok(dir)=std::env::var("N48X_M262_DUMP"){std::fs::write(std::path::Path::new(&dir).join(format!("{entry}.spv")),&spv).unwrap();}
        metal2vulkan::tools::spirv_val_bytes(&spv,&tmp).unwrap();
        (metal2vulkan::disassemble(&spv).unwrap(),serde_json::from_slice(&meta).unwrap())
    }
    // Both read AIR captured from the motion-blur sample in the private metal3/ tree.
    #[cfg(feature = "reviewer-fixtures")]
    #[test] fn primitive_motion_intersect_becomes_a_box_query() {
        let (asm,meta)=run(include_str!("../../../../metal3/motion/kp.ll"),"kp");
        assert!(asm.contains("OpRayQueryGenerateIntersectionKHR"),"{asm}");assert_eq!(meta["rt72"]["motion"],30);
    }
    #[cfg(feature = "reviewer-fixtures")]
    #[test] fn instanced_motion_intersect_becomes_a_box_query() {
        let (asm,meta)=run(include_str!("../../../../metal3/motion/ki.ll"),"ki");
        assert!(asm.contains("OpRayQueryGenerateIntersectionKHR"),"{asm}");assert_eq!(meta["rt72"]["motion"],30);
    }
}
