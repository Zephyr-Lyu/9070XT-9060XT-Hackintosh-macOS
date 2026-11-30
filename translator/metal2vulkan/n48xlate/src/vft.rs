//! M71: bounded runtime visible tables. Deliberately separate from the legacy ABI.
use super::*;
use metal2vulkan::linked_functions::{self as lf, LinkedFunction, LinkedFunctionTable};
use serde_json::json;
use std::collections::BTreeSet;

const LIMIT: u32 = 1024;
fn field<'a>(v: &'a Value, key: &str) -> Result<&'a str, String> {
    v[key].as_str().ok_or_else(|| format!("vft: missing {key}"))
}

pub fn package(request: &[u8]) -> Result<(Vec<u8>, Vec<u8>), String> {
    if request.is_empty() || request.len()>MAX_LL_BYTES {return Err("vft: request size".into());}
    let r: Value = serde_json::from_slice(request).map_err(|e| e.to_string())?;
    if r["version"] != 1 { return Err("vft: request version must be 1".into()); }
    if r["mode"] == "external" { return external_package(&r); }
    // M76 explicit opt-in: metadata spelling is unproven; a signature superset
    // preserves every valid table-selected target. Old requests keep their refusal.
    if r["groups_policy"] != "signature_superset" && r.get("groups").is_some_and(|v| !v.is_null() && v != &json!({})) {
        return Err("vft: authored call-site groups are not supported".into());
    }
    let (ll, _) = sanitize_ll_text_with_datalayout(field(&r, "ll")?);
    if ll.contains("%n48v.") { return Err("vft: reserved SSA prefix".into()); }
    let stage = detect_stage_text(&ll)?;
    let stage_name = match stage { Stage::Kernel => "kernel", Stage::Vertex => "vertex", Stage::Fragment => "fragment" };
    let entry = metal2vulkan::meta::entry_name(&ll, stage_name).ok_or("vft: missing entry")?;
    // Read the authored roles, not unrelated metadata nodes in the module.
    let roles: Vec<(u32,u32)> = match stage {
        Stage::Kernel => metal2vulkan::meta::parse_air_kernel_meta(&ll).ok_or("vft: kernel metadata")?.roles.iter().filter_map(|(p,r)| if let metal2vulkan::meta::KernRole::VisibleFunctionTable(i)=r {Some((*p,*i))}else{None}).collect(),
        Stage::Vertex => metal2vulkan::meta::parse_air_vertex_meta(&ll).ok_or("vft: vertex metadata")?.roles.iter().filter_map(|(p,r)| if let metal2vulkan::meta::VertRole::VisibleFunctionTable(i)=r {Some((*p,*i))}else{None}).collect(),
        Stage::Fragment => metal2vulkan::meta::parse_air_fragment_meta(&ll).ok_or("vft: fragment metadata")?.roles.iter().filter_map(|(p,r)| if let metal2vulkan::meta::FragRole::VisibleFunctionTable(i)=r {Some((*p,*i))}else{None}).collect(),
    };
    if roles.is_empty() { return Err("vft: no authored table parameters (argument-buffer tables refused)".into()); }
    let mut slots=BTreeSet::new();
    for &(_,i) in &roles { if i>=31 || !slots.insert(i) {return Err("vft: invalid/duplicate Metal table index".into());} }
    let ds=r["deps"].as_array().ok_or("vft: deps array required")?;
    if ds.is_empty() || ds.len()>MAX_DEPS {return Err("vft: requires 1..256 candidates".into());}
    let mut candidates=Vec::new(); let mut names=BTreeSet::new();
    for d in ds {
        let name=field(d,"symbol")?.to_string();
        if !names.insert(name.clone()) {return Err("vft: duplicate candidate symbol".into());}
        let (body,_)=sanitize_ll_text_with_datalayout(field(d,"ll")?);
        // A closed, acyclic call graph is checked below after specialization.
        if body.contains("@air.get_function_pointer_visible_function_table(") {return Err("vft: nested candidate table calls unsupported".into());}
        if body.contains("%n48v.") {return Err("vft: reserved SSA prefix in dependency".into());}
        candidates.push((name,body));
    }
    let deps:Vec<_>=candidates.iter().map(|(s,t)|(s.as_str(),t.as_str())).collect();
    let mut linkage=linkage_for(&ll,&deps)?;
    let mut references:BTreeSet<String>=linkage.visible_references.iter().map(|r|r.symbol.clone()).collect();
    for (_,body) in &candidates {
        for reference in linkage_for(body,&deps)?.visible_references {
            if references.insert(reference.symbol.clone()){linkage.visible_references.push(reference);}
        }
    }
    let indices:Vec<u32>=roles.iter().map(|(p,_)|*p).collect();
    let trace=lf::trace_visible_function_table_parameters(&ll,&entry,&indices)?;
    let mut rewritten=String::new();let mut function=String::new();let mut counter=0;
    for line in ll.lines() {
        let s=line.trim();
        if s.starts_with("define ") {function=s.split('@').nth(1).and_then(|v|v.split('(').next()).map(|v|format!("@{v}")).ok_or("vft: function header")?;}
        if let Some((result,inst))=s.split_once(" = ") {
            let kind=if inst.contains("@air.get_function_pointer_visible_function_table("){0}
                else if inst.contains("@air.get_size_visible_function_table("){1}
                else if inst.contains("@air.is_null_visible_function_table("){2}else{3};
            if kind<3 {
                let args=inst.split_once("visible_function_table(").ok_or("vft: intrinsic")?.1.split(')').next().unwrap_or("");
                // addrspace(1) contains a ')': take the final call ')' instead.
                let args=if args.contains("addrspace("){inst.split_once("visible_function_table(").unwrap().1.rsplit_once(')').ok_or("vft: call")?.0}else{args};
                let a:Vec<_>=args.split(',').map(str::trim).collect();
                let table=a[0].split_whitespace().last().ok_or("vft: table operand")?;
                if !a[0].starts_with("ptr addrspace(1) ") || !trace.get(&function).is_some_and(|v|v.contains(table)) {return Err("vft: untraced/non-device table".into());}
                let k=counter;counter+=1;
                rewritten.push_str(&format!("  %n48v.count{k} = load i32, ptr addrspace(1) {table}, align 4\n"));
                match kind {
                    0=>{
                        let slot=a.get(1).and_then(|v|v.strip_prefix("i32 ")).ok_or("vft: index must be i32")?;
                        rewritten.push_str(&format!("  %n48v.ok{k} = icmp ult i32 {slot}, %n48v.count{k}\n  %n48v.add{k} = add i32 {slot}, 2\n  %n48v.safe{k} = select i1 %n48v.ok{k}, i32 %n48v.add{k}, i32 1\n  %n48v.ptr{k} = getelementptr i32, ptr addrspace(1) {table}, i32 %n48v.safe{k}\n  %n48v.id{k} = load i32, ptr addrspace(1) %n48v.ptr{k}, align 4\n"));
                        let pos=inst.find("@air.get_function_pointer").unwrap();
                        rewritten.push_str(&format!("  {result} = {}@air.get_function_pointer_visible_function_table({}, i32 %n48v.id{k})\n",&inst[..pos],a[0]));
                    },
                    1=>rewritten.push_str(&format!("  {result} = add i32 %n48v.count{k}, 0\n")),
                    // Missing bindings are host errors; even an empty bound object is non-null.
                    _=>rewritten.push_str(&format!("  {result} = or i1 false, false\n")),
                }
                continue;
            }
        }
        rewritten.push_str(line);rewritten.push('\n');
    }
    let entries:Vec<_>=candidates.iter().enumerate().map(|(i,(symbol,module_ll))|LinkedFunction{index:i as u32+1,symbol:symbol.clone(),module_ll:module_ll.clone()}).collect();
    linkage.visible_tables=indices.iter().map(|p|LinkedFunctionTable{parameter_index:*p,size:entries.len() as u32+1,entries:entries.clone()}).collect();
    // Keep metadata until flow tracing and dispatch generation are finished.
    let specialized=metal2vulkan::specialize_linked_module(&rewritten,stage,&linkage)?;
    let mut source=String::new();
    for line in specialized.lines() {
        if line.trim_start().starts_with('!') && line.contains("!\"air.visible_function_table\"") {
            let mut l=line.replacen("!\"air.visible_function_table\"","!\"air.buffer\"",1);
            let start=l.find("!\"air.arg_type_name\", !\"").ok_or("vft: missing table type name")?;
            let value=start+"!\"air.arg_type_name\", !\"".len();
            let end=value+l[value..].find('"').ok_or("vft: type name quote")?;
            l.replace_range(value..end,"uint");
            // AIR table metadata lacks buffer element layout.
            l.insert_str(start,"!\"air.address_space\", i32 1, !\"air.arg_type_size\", i32 4, !\"air.arg_type_align_size\", i32 4, ");
            source.push_str(&l);
        } else {source.push_str(line);}
        source.push('\n');
    }
    reject_cycles(&source)?;
    let mut local=[64,1,1];
    if let Some(a)=r["local"].as_array() {if a.len()!=3{return Err("vft: local size".into());}for i in 0..3 {local[i]=a[i].as_u64().filter(|n|*n>0&&*n<=u32::MAX as u64).ok_or("vft: local size")? as u32;}}
    let samples=match r.get("raster_samples"){None=>0,Some(v)=>v.as_u64().filter(|n|*n<=64).ok_or("vft: raster sample count")? as u32};
    struct Samples(u32);impl Drop for Samples{fn drop(&mut self){RASTER_SAMPLES.with(|c|c.set(self.0));}}
    let previous=Samples(RASTER_SAMPLES.with(|c|c.replace(samples)));
    let result=translate_text(&source,local);drop(previous);
    let (spv,meta)=result?;
    let mut meta:Value=serde_json::from_slice(&meta).map_err(|e|e.to_string())?;
    let mut tables=Vec::new();
    for (p,i) in roles {
        let bindings=meta["bindings"].as_array().ok_or("vft: bindings")?;
        let b=bindings.iter().find(|b|b["param_index"].as_u64()==Some(p as u64)&&b["descriptor"].is_object()).ok_or("vft: table descriptor missing")?;
        if bindings.iter().any(|other|other["metal_index"].as_u64()==Some(i as u64)&&other["descriptor"]==b["descriptor"]&&other["param_index"]!=b["param_index"]){return Err("vft: table/buffer descriptor collision".into());}
        if b["metal_index"].as_u64()!=Some(i as u64){return Err("vft: wrong table binding".into());}
        tables.push(json!({"metal_index":i,"param_index":p,"descriptor":b["descriptor"],"element_size":4,"header_words":2,"count":"word0","max_count":LIMIT}));
    }
    meta["visible_tables"]=json!(tables);
    meta["visible_candidates"]=json!(candidates.iter().enumerate().map(|(k,(s,_))|json!({"symbol":s,"id":k+1})).collect::<Vec<_>>());
    meta["visible_table_version"]=json!(1);
    Ok((spv,serde_json::to_vec(&meta).unwrap()))
}

// Conservative named-function graph: no recursion; at most 32 direct nesting
// levels. Generated dispatchers count toward this ceiling. Unresolved calls
// remain the native emitter's responsibility.
fn reject_cycles(ll:&str)->Result<(),String>{
    let mut graph=std::collections::BTreeMap::<String,Vec<String>>::new();let mut cur=None;
    for line in ll.lines(){let s=line.trim();if s.starts_with("define "){cur=s.split('@').nth(1).and_then(|v|v.split('(').next()).map(str::to_string);}
        if s=="}"{cur=None;}
        if s.contains("call "){if let (Some(c),Some(t))=(cur.as_ref(),s.split('@').nth(1).and_then(|v|v.split('(').next())){graph.entry(c.clone()).or_default().push(t.into());}}
    }
    fn depth(n:&str,g:&std::collections::BTreeMap<String,Vec<String>>,active:&mut BTreeSet<String>,memo:&mut std::collections::BTreeMap<String,usize>)->Result<usize,String>{
        if let Some(d)=memo.get(n){return Ok(*d);}
        if active.len()>=32 || !active.insert(n.into()){return Err("vft: recursion or call depth exceeds 32".into());}
        let mut d=1;if let Some(es)=g.get(n){for e in es{d=d.max(1+depth(e,g,active,memo)?);}}
        active.remove(n);if d>32{return Err("vft: call depth exceeds 32".into());}memo.insert(n.into(),d);Ok(d)
    }
    let mut memo=std::collections::BTreeMap::new();
    for n in graph.keys(){depth(n,&graph,&mut BTreeSet::new(),&mut memo)?;}Ok(())
}

/// JSON v1 {version,ll,deps:[{symbol,ll}],local?}; dependency array order fixes
/// IDs 1..N. Outputs use n48x_free; invalid arguments zero every output.
/// # Safety
/// Same pointer and ownership contract as n48x_translate_mesh_v1.
#[no_mangle]
pub unsafe extern "C" fn n48x_translate_vft_v1(request:*const u8,length:usize,blob:*mut *mut u8,blob_len:*mut usize,meta:*mut *mut u8,meta_len:*mut usize,err:*mut c_char,err_len:usize)->c_int{
    if !blob.is_null(){*blob=std::ptr::null_mut();}if !blob_len.is_null(){*blob_len=0;}if !meta.is_null(){*meta=std::ptr::null_mut();}if !meta_len.is_null(){*meta_len=0;}if !err.is_null()&&err_len>0{*err=0;}
    if request.is_null()||length==0||length>MAX_LL_BYTES||blob.is_null()||blob_len.is_null()||meta.is_null()||meta_len.is_null(){put_err(err,err_len,"vft: bad arguments");return RC_BAD_ARGS;}
    finish(catch_unwind(AssertUnwindSafe(||package(std::slice::from_raw_parts(request,length)))),blob,blob_len,meta,meta_len,err,err_len)
}

// Dormant host dynamic-library adapter uses the already established definition
// linker, with no new ABI export and no dependency paths or file loading.
fn external_package(r:&Value)->Result<(Vec<u8>,Vec<u8>),String> {
    let (ll,_)=sanitize_ll_text_with_datalayout(field(r,"ll")?);
    if ll.contains("visible_function_table") || ll.contains("air.intersect") {return Err("vft: external-only package does not support tables/rays".into());}
    let ds=r["deps"].as_array().ok_or("vft: external deps required")?;
    if ds.is_empty() || ds.len()>MAX_DEPS {return Err("vft: external dependency count".into());}
    let mut names=BTreeSet::new();let mut deps=Vec::new();
    for d in ds {
        let name=field(d,"symbol")?;
        if !names.insert(name) {return Err("vft: duplicate external symbol".into());}
        let body=sanitize_ll_text_with_datalayout(field(d,"ll")?).0;
        if body.contains("visible_function_table") || body.contains("air.intersect") {return Err("vft: external dependency contains tables/rays".into());}
        deps.push((name.to_string(),body));
    }
    let refs:Vec<_>=deps.iter().map(|(n,b)|(n.as_str(),b.as_str())).collect();
    let stage=detect_stage_text(&ll)?;let linkage=linkage_for(&ll,&refs)?;
    let source=metal2vulkan::specialize_linked_module(&ll,stage,&linkage)?;
    let source=lf::link_extern_definitions(&source,&deps.iter().map(|(_,body)|body.clone()).collect::<Vec<_>>())?;
    reject_cycles(&source)?;
    let samples=match r.get("raster_samples"){None=>0,Some(v)=>v.as_u64().filter(|n|*n<=64).ok_or("vft: raster sample count")? as u32};
    struct Samples(u32);impl Drop for Samples{fn drop(&mut self){RASTER_SAMPLES.with(|c|c.set(self.0));}}
    let previous=Samples(RASTER_SAMPLES.with(|c|c.replace(samples)));
    let result=translate_text(&source,[64,1,1]);drop(previous);result
}
