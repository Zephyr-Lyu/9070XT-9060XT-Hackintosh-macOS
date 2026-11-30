//! Additive, versioned mesh package. No changes to legacy translation or metadata.
use super::*;
use metal2vulkan::mesh_lower::*;
use serde_json::json;

// 22 Nov 2026: an entry name outside LLVM's bare identifier set ([-a-zA-Z$._0-9], e.g. DaVinci Resolve's "zf5b..::z066..")
// is written QUOTED in the IR (@"a::b"). Names read from the IR lose their quotes; references to an entry are written the same way.
fn ir_unquote(s: &str) -> &str { let t = s.trim(); if t.len() >= 2 && t.starts_with('"') && t.ends_with('"') { &t[1..t.len() - 1] } else { t } }
fn bare_ident(n: &str) -> bool { !n.is_empty() && n.bytes().all(|b| b.is_ascii_alphanumeric() || b"-_.$".contains(&b)) && !n.as_bytes()[0].is_ascii_digit() }
pub(super) fn ir_ref(entry: &str) -> String { if bare_ident(entry) { format!("@{entry}") } else { format!("@\"{entry}\"") } }

// Select one AIR entry from multi-entry compiler modules. Keep helper definitions and
// all numbered metadata; remove other entry definitions and stage roots before lowering.
pub(super) fn select(ll: &str, entry: &str, stage: &str) -> Result<String, String> {
    // ':' added 22 Nov 2026 (quoted IR names); quotes, backslashes, spaces, commas and parentheses stay refused (they would break the parsing below).
    if entry.is_empty() || !entry.bytes().all(|b| b.is_ascii_alphanumeric() || b"_.$:".contains(&b)) {
        return Err("mesh: unsupported entry spelling".into());
    }
    let roots = ["mesh", "object", "vertex", "fragment", "kernel"];
    let mut entries = std::collections::BTreeSet::new();
    let mut selected = None;
    for kind in roots {
        let prefix = format!("!air.{kind} = !{{");
        for line in ll.lines().filter(|l| l.starts_with(&prefix)) {
            for id in line[prefix.len()..].trim_end_matches('}').split(',') {
                let needle = format!("{} = ", id.trim());
                if let Some(node) = ll.lines().find(|l| l.starts_with(&needle)) {
                    if let Some(name) = node.split('@').nth(1).and_then(|s| s.split(',').next()).map(ir_unquote) {
                        entries.insert(name.to_string());
                        if kind == stage && name == entry { selected = Some(id.trim().to_string()); }
                    }
                }
            }
        }
    }
    let id = selected.ok_or_else(|| format!("mesh: @{entry} is not an air.{stage} entry"))?;
    let mut result = String::new();
    let mut skip = false;
    for line in ll.lines() {
        if roots.iter().any(|s| line.starts_with(&format!("!air.{s} ="))) { continue; }
        if line.starts_with("define ") {
            let name = ir_unquote(line.split('@').nth(1).and_then(|s| s.split('(').next()).unwrap_or(""));
            skip = entries.contains(name) && name != entry;
        }
        if !skip && !(stage == "object" && line.starts_with("declare ") && line.contains("addrspace(7)")) { result.push_str(line); result.push('\n'); }
        if line == "}" { skip = false; }
    }
    result.push_str(&format!("!air.{stage} = !{{{id}}}\n"));
    Ok(result)
}

// Uniform group guard: inactive object-linked groups must not execute user side
// effects or race on the shared trash block. Repair entry-block phi predecessors.
fn guard_inactive(ll: &str, entry: &str) -> Result<String, String> {
    let mut out = String::new();
    let mut inside = false;
    let mut label = String::new();
    let mut inserted = false;
    for line in ll.lines() {
        if line.starts_with("define ") && line.contains(&format!("{}(", ir_ref(entry))) { inside = true; }
        if inside && label.is_empty() && line.split(';').next().unwrap().trim_end().ends_with(':') {
            label = line.split(':').next().unwrap().trim().to_string();
        }
        if inside && !inserted && line.contains("%m2v.boff = select i1 %m2v.dead") {
            out.push_str(line); out.push('\n');
            out.push_str("  br i1 %m2v.dead, label %m2v.inactive, label %m2v.active\nm2v.inactive:\n  ret void\nm2v.active:\n");
            inserted = true;
            continue;
        }
        let line = if inside && inserted && line.contains(" phi ") {
            line.replace(&format!(", %{label} ]"), ", %m2v.active ]")
        } else { line.to_string() };
        out.push_str(&line); out.push('\n');
        if line == "}" { inside = false; }
    }
    if !inserted || label.is_empty() { return Err("mesh: cannot guard linked entry".into()); }
    Ok(out)
}

// Only entry-attached attributes affect the contract; unrelated entries cannot
// accidentally change these limits.
fn attribute(ll: &str, entry: &str, key: &str) -> Option<u64> {
    let node=ll.lines().find(|l| l.starts_with('!') && l.contains(&format!("{},", ir_ref(entry))))?;
    for part in node.split('!').skip(1) {
        let id: String=part.chars().take_while(|c| c.is_ascii_digit()).collect();
        if id.is_empty() { continue; }
        let line=ll.lines().find(|l| l.starts_with(&format!("!{id} = ")))?;
        let marker=format!("!\"{key}\", i32 ");
        if let Some(t)=line.split(&marker).nth(1) {
            return t.split(|c:char| !c.is_ascii_digit()).next()?.parse().ok();
        }
    }
    None
}
fn ceiling(r: &Value, field: &str, authored: Option<u64>, default: u64) -> Result<u32,String> {
    let value=match r.get(field) { None => 0, Some(v) => v.as_u64().ok_or_else(||format!("mesh: {field} must be an unsigned integer"))? };
    if value!=0 && authored.is_some_and(|n| n!=value) { return Err(format!("mesh: {field} disagrees with AIR attribute")); }
    let n=if value!=0 { value } else { authored.unwrap_or(default) };
    if n==0 || n>1024 { return Err(format!("mesh: {field} must be 1..1024")); }
    Ok(n as u32)
}

// Conservative Workgroup storage bound: pad each scalar to 16 bytes. This can
// refuse a valid large packed array, but never understates its ordinary layout.
// Specialization-sized arrays/pointers/unknown types are refused, not guessed.
fn shared_bound(spv: &[u8]) -> Result<u64,String> {
    use std::collections::BTreeMap;
    let w:Vec<u32>=spv.chunks_exact(4).map(|b|u32::from_le_bytes(b.try_into().unwrap())).collect();
    let mut types=BTreeMap::new(); let mut constants=BTreeMap::new(); let mut vars=Vec::new();
    let mut decorated=std::collections::BTreeSet::new();
    let mut at=5;
    while at<w.len() {
        let n=(w[at]>>16) as usize; let op=w[at]&65535;
        if n==0 || at+n>w.len() { return Err("mesh: malformed SPIR-V".into()); }
        let a=&w[at+1..at+n];
        if (20..=32).contains(&op) && !a.is_empty() { types.insert(a[0],(op,a[1..].to_vec())); }
        if op==43 && a.len()==3 { constants.insert(a[1],a[2] as u64); }
        if op==59 && a.len()>=3 && a[2]==4 { vars.push(a[0]); }
        if (op==71 && a.len()>=2 && a[1]==6) || (op==72 && a.len()>=3 && (a[2]==35 || a[2]==7)) { decorated.insert(a[0]); }
        at+=n;
    }
    fn size(id:u32,t:&BTreeMap<u32,(u32,Vec<u32>)>,c:&BTreeMap<u32,u64>,decorated:&std::collections::BTreeSet<u32>,d:u32)->Option<u64> {
        if d>32 || decorated.contains(&id) { return None; } let (op,a)=t.get(&id)?;
        match op {
            20..=22=>Some(16),
            23|24=>size(*a.first()?,t,c,decorated,d+1)?.checked_mul(*a.get(1)? as u64),
            28=>size(*a.first()?,t,c,decorated,d+1)?.checked_mul(*c.get(a.get(1)?)?),
            30=>a.iter().try_fold(0u64,|n,id|n.checked_add(size(*id,t,c,decorated,d+1)?)),
            _=>None,
        }
    }
    let mut sum=0u64;
    for p in vars {
        let (op,a)=types.get(&p).ok_or("mesh: unknown Workgroup pointer")?;
        if *op!=32 || a.len()!=2 { return Err("mesh: invalid Workgroup pointer".into()); }
        let n=size(a[1],&types,&constants,&decorated,0).ok_or("mesh: cannot bound Workgroup storage")?;
        sum=sum.checked_add(n).ok_or("mesh: Workgroup storage overflow")?;
    }
    Ok(sum)
}

pub fn package(request: &[u8]) -> Result<(Vec<u8>, Vec<u8>), String> {
    let r: Value = serde_json::from_slice(request).map_err(|e| e.to_string())?;
    let text = |key: &str| r[key].as_str().ok_or_else(|| format!("mesh: missing {key}"));
    let entry = text("mesh_entry")?;
    let ll = select(text("mesh_ll")?, entry, "mesh")?;
    let object = r["object_entry"].as_str();
    // Slot 29 is reserved by the host even in the direct case. Never bind a
    // user buffer there to the output allocation by accident.
    if ll.lines().any(|line| line.contains("!\"air.buffer\"") && line.split("!\"air.location_index\", i32 ").nth(1)
        .and_then(|tail|tail.split(',').next()).is_some_and(|n|n.trim()=="29")) {
        return Err("mesh: buffer 29 is reserved for the payload binding".into());
    }
    let oll = if let Some(o) = object { Some(select(text("object_ll")?, o, "object")?) } else { None };
    let cap = ceiling(&r,"max_mesh_groups",oll.as_ref().and_then(|o|attribute(o,object.unwrap(),"air.max_total_threadgroups_per_mesh_grid")),1024)?;
    let max_mesh=ceiling(&r,"max_mesh_threads",attribute(&ll,entry,"air.max_work_group_size"),1024)?;
    let max_object=ceiling(&r,"max_object_threads",oll.as_ref().and_then(|o|attribute(o,object.unwrap(),"air.max_work_group_size")),1024)?;
    let declared = if let Some(ref o) = oll { payload_len(o, object.unwrap())? } else { 0 };
    let requested=match r.get("payload_length") { None=>0, Some(v)=>v.as_u64().ok_or("mesh: payload_length must be an unsigned integer")? };
    if requested>16384 || (requested!=0 && requested<u64::from(declared)) { return Err("mesh: invalid payloadMemoryLength".into()); }
    let payload=if requested==0 { declared } else { requested as u32 };
    if payload > 16384 || payload_len(&ll, entry)? > payload { return Err("mesh: payload mismatch or exceeds 16 KiB".into()); }
    if object.is_none() && payload!=0 { return Err("mesh: payloadMemoryLength requires an object stage".into()); }
    let rs = if object.is_some() { record_stride(payload) } else { 0 };
    let m = lower_mesh_linked(&ll, entry, if object.is_some() { Link::Object } else { Link::Direct }, rs, cap as u32)?;
    let l = &m.layout;
    if l.nv == 0 || l.nv > 256 || l.np == 0 || l.np > 256 || l.k != 3 {
        return Err("mesh: only triangles with 1..256 vertices/primitives are supported".into());
    }
    if ll.contains("!\"air.threadgroup\"") || oll.as_ref().is_some_and(|o|o.contains("!\"air.threadgroup\"")) {
        return Err("mesh: dynamic threadgroup memory arguments are unsupported".into());
    }
    let mut blob = Vec::new();
    let mut stages = serde_json::Map::new();
    let mut add = |name: &str, source: &str, limit: u32| -> Result<(), String> {
        let (spv, meta) = translate_text(source, [limit.min(32),1,1])?;
        let offset = blob.len(); blob.extend_from_slice(&spv);
        stages.insert(name.into(), json!({"offset":offset,"length":spv.len(),"workgroup_bytes_bound":shared_bound(&spv)?,"meta":serde_json::from_slice::<Value>(&meta).map_err(|e|e.to_string())?}));
        Ok(())
    };
    let kernel = if object.is_some() { guard_inactive(&m.kernel_ll, entry)? } else { m.kernel_ll.clone() };
    add("mesh", &kernel,max_mesh)?;
    add("vertex", &m.vertex_ll,32)?;
    if let Some(o) = oll { add("object", &lower_object(&o, object.unwrap(), l, m.tr, rs)?,max_object)?; }
    let meta = json!({"version":1,"stages":stages,"layout":{
        "nv":l.nv,"np":l.np,"k":l.k,"vs":l.vs,"ps":l.ps,"idx_off":l.idx_off,"block":l.block,
        "header_bytes":HEADER_BYTES,"records_offset":m.tr,"record_stride":rs,"payload_length":payload,
        "max_mesh_threads":max_mesh,"max_object_threads":max_object,"max_mesh_groups":cap,"output_buffer":MESH_OUT_BUFFER,"payload_buffer":PAYLOAD_BUFFER,
        "linked":object.is_some(),"inactive_groups_return":true}});
    Ok((blob, serde_json::to_vec(&meta).map_err(|e|e.to_string())?))
}

/// JSON request: mesh_ll, mesh_entry, optional object_ll/object_entry, max_mesh_groups.
/// Returns concatenated SPIR-V and a version-1 JSON package containing byte ranges,
/// unchanged trimmed stage metadata and layout. Free BOTH buffers with n48x_free.
/// # Safety
/// Same pointer/length and ownership rules as n48x_translate. No pointers are retained.
#[no_mangle]
pub unsafe extern "C" fn n48x_translate_mesh_v1(request: *const u8, length: usize,
    blob: *mut *mut u8, blob_len: *mut usize, meta: *mut *mut u8, meta_len: *mut usize,
    err: *mut c_char, err_len: usize) -> c_int {
    if !blob.is_null() { *blob = std::ptr::null_mut(); }
    if !blob_len.is_null() { *blob_len = 0; }
    if !meta.is_null() { *meta = std::ptr::null_mut(); }
    if !meta_len.is_null() { *meta_len = 0; }
    if !err.is_null() && err_len > 0 { *err = 0; }
    if request.is_null() || length == 0 || length > MAX_LL_BYTES || blob.is_null() || blob_len.is_null() || meta.is_null() || meta_len.is_null() {
        put_err(err,err_len,"mesh: bad arguments"); return RC_BAD_ARGS;
    }
    finish(catch_unwind(AssertUnwindSafe(|| package(std::slice::from_raw_parts(request,length)))),blob,blob_len,meta,meta_len,err,err_len)
}

#[cfg(test)]
mod tests {
    use super::*;
    const M: &str = include_str!("../../src/testdata/m42_mesh.ll");
    const O: &str = include_str!("../../src/testdata/mesh_object.ll");
    fn run(ll: &str, mesh: &str, object: Option<&str>) -> Value {
        let r = json!({"mesh_ll":ll,"mesh_entry":mesh,"object_ll":ll,"object_entry":object,"max_mesh_groups":8});
        let (blob, meta) = package(&serde_json::to_vec(&r).unwrap()).unwrap();
        let v: Value = serde_json::from_slice(&meta).unwrap();
        for (stage,s) in v["stages"].as_object().unwrap() {
            let o=s["offset"].as_u64().unwrap() as usize; let n=s["length"].as_u64().unwrap() as usize;
            assert_eq!(&blob[o..o+4], &[3,2,35,7]); assert!(o+n<=blob.len());
            let dir=Path::new(env!("CARGO_MANIFEST_DIR")).join("../target/mesh-validation").join(format!("{}-{mesh}-{stage}",std::process::id()));
            metal2vulkan::tools::spirv_val_bytes(&blob[o..o+n],&dir).unwrap();
            std::fs::remove_dir_all(dir).unwrap();
            if stage!="vertex" { assert!(s["meta"]["kernel_dispatch"]["ThreadsDynamic"].is_object()); }
        }
        v
    }
    #[test] fn direct_fixture() { let v=run(M,"m_cols",None); assert_eq!(v["layout"]["block"],384); assert_eq!(v["stages"].as_object().unwrap().len(),2); }
    #[test] fn object_fixture() { let v=run(O,"m_quad",Some("o_quads")); assert_eq!(v["layout"]["payload_length"],16); assert_eq!(v["stages"].as_object().unwrap().len(),3); }
    #[test] fn other_entry() { run(O,"m_only",None); run(M,"m_2d",None); }
    #[test] fn refuses_unpaired_payload_and_limits() {
        for r in [json!({"mesh_ll":O,"mesh_entry":"m_quad"}),json!({"mesh_ll":M,"mesh_entry":"m_cols","max_mesh_groups":1025})] {
            assert!(package(&serde_json::to_vec(&r).unwrap()).is_err());
        }
    }
    #[test] fn inactive_groups_exit_before_user_body() {
        let m=lower_mesh_linked(&select(O,"m_quad","mesh").unwrap(),"m_quad",Link::Object,32,8).unwrap();
        let guarded=guard_inactive(&m.kernel_ll,"m_quad").unwrap();
        assert!(guarded.contains("m2v.inactive:\n  ret void"));
        assert!(guarded.find("m2v.active:\n").unwrap()<guarded.find("%6 = icmp").unwrap());
    }
    const OWN: &str = include_str!("../tests/fixtures/mesh_v60.ll");
    #[test] fn authored_pair() { let v=run(OWN,"mesh60",Some("object60")); assert_eq!(v["layout"]["max_mesh_threads"],32); }
    #[test] fn authored_ceiling_and_payload_contract() {
        let mut r=json!({"mesh_ll":OWN,"mesh_entry":"mesh60","object_ll":OWN,"object_entry":"object60","max_mesh_threads":64});
        assert!(package(&serde_json::to_vec(&r).unwrap()).unwrap_err().contains("disagrees"));
        r["max_mesh_threads"]=json!(32); r["payload_length"]=json!(8);
        assert!(package(&serde_json::to_vec(&r).unwrap()).is_err());
        r["payload_length"]=json!(17);
        let (_,m)=package(&serde_json::to_vec(&r).unwrap()).unwrap();
        let m:Value=serde_json::from_slice(&m).unwrap(); assert_eq!(m["layout"]["record_stride"],48);
    }
    #[test] fn malformed_and_unsupported_layouts_refuse() {
        for ll in [M.replace("air.triangle","air.point"), M.replace("i32 8, i32 4","i32 4294967295, i32 4"), M.replace("air.set_primitive_count_mesh","air.set_primitive_culled_mesh")] {
            let r=json!({"mesh_ll":ll,"mesh_entry":"m_cols"});
            assert!(package(&serde_json::to_vec(&r).unwrap()).is_err());
        }
    }
    #[test] fn c_abi_ownership_and_error_outputs() {
        unsafe {
            let r=serde_json::to_vec(&json!({"mesh_ll":M,"mesh_entry":"m_cols"})).unwrap();
            let (mut b,mut m)=(std::ptr::null_mut(),std::ptr::null_mut()); let(mut nb,mut nm)=(0,0);let mut err=[0i8;256];
            assert_eq!(n48x_translate_mesh_v1(r.as_ptr(),r.len(),&mut b,&mut nb,&mut m,&mut nm,err.as_mut_ptr(),256),RC_OK);
            assert!(nb>20 && nm>0); n48x_free(b,nb);n48x_free(m,nm);
            assert_eq!(n48x_translate_mesh_v1(std::ptr::null(),1,&mut b,&mut nb,&mut m,&mut nm,err.as_mut_ptr(),256),RC_BAD_ARGS);
            assert!(b.is_null() && m.is_null() && nb==0 && nm==0 && err[0]!=0);
            assert_eq!(n48x_translate_mesh_v1(b"{".as_ptr(),1,&mut b,&mut nb,&mut m,&mut nm,err.as_mut_ptr(),256),RC_REFUSED);
            assert!(b.is_null() && m.is_null() && nb==0 && nm==0);
        }
    }

    #[test] fn guard_repairs_entry_phi_predecessor() {
        let m=lower_mesh_linked(&select(OWN,"mesh60","mesh").unwrap(),"mesh60",Link::Object,32,8).unwrap();
        let ll=m.kernel_ll.replace("done:\n  ret void", "done:\n  %test.phi = phi i32 [ 1, %emit ], [ 0, %entry ]\n  ret void");
        let guarded=guard_inactive(&ll,"mesh60").unwrap();
        assert!(guarded.contains("[ 0, %m2v.active ]"));
        assert!(!guarded.contains("[ 0, %entry ]"));
        translate_text(&guarded,[32,1,1]).unwrap();
    }
    #[test] fn invalid_json_policy_numbers_refuse() {
        for value in [json!(-1),json!("32"),json!(1.5)] {
            let r=json!({"mesh_ll":M,"mesh_entry":"m_cols","max_mesh_threads":value});
            assert!(package(&serde_json::to_vec(&r).unwrap()).is_err());
        }
    }

    #[test] fn shared_storage_bound_is_checked() {
        fn bytes(w:&[u32])->Vec<u8> { w.iter().flat_map(|n|n.to_le_bytes()).collect() }
        let w=[0x07230203,0x10000,0,6,0, (3<<16)|22,1,32, (4<<16)|28,2,1,3,
               (4<<16)|43,1,3,10, (4<<16)|32,4,4,2, (4<<16)|59,4,5,4];
        assert_eq!(shared_bound(&bytes(&w)).unwrap(),160);
        let mut explicit=w.to_vec(); explicit.extend_from_slice(&[(4<<16)|71,2,6,1024]);
        assert!(shared_bound(&bytes(&explicit)).is_err());
        let mut bad=w;bad[12]=(4<<16)|50; // spec constant cannot bound an array
        assert!(shared_bound(&bytes(&bad)).is_err());
    }

    #[test] fn direct_payload_slot_is_reserved_too() {
        let bad=M.replace("!\"air.location_index\", i32 0", "!\"air.location_index\", i32 29");
        assert_ne!(bad,M);
        let r=json!({"mesh_ll":bad,"mesh_entry":"m_cols"});
        assert!(package(&serde_json::to_vec(&r).unwrap()).unwrap_err().contains("29 is reserved"));
    }

}
