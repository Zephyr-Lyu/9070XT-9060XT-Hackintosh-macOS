//! Opt-in M4 threadgroup allocations. No changes to historical exports/options.
use super::*;
use std::collections::BTreeMap;

// Conservative storage footprint of the emitted Workgroup variables. Unknown
// types/spec-dependent extents are refused, never treated as zero bytes.
fn footprint(bytes: &[u8]) -> Result<u64,String> {
    let w:Vec<u32>=bytes.chunks_exact(4).map(|b|u32::from_le_bytes(b.try_into().unwrap())).collect();
    let mut types=BTreeMap::new();let mut constants=BTreeMap::new();let mut vars=Vec::new();let mut at=5;
    while at<w.len(){let n=(w[at]>>16)as usize;let op=w[at]&65535;if n==0||at+n>w.len(){return Err("tg104: malformed SPIR-V".into());}let a=&w[at+1..at+n];
        if (20..=32).contains(&op)&&!a.is_empty(){types.insert(a[0],(op,a[1..].to_vec()));}
        if op==43&&a.len()==3{constants.insert(a[1],a[2] as u64);}
        if op==59&&a.len()>=3&&a[2]==4{vars.push(a[0]);}at+=n;
    }
    fn layout(t:u32,ts:&BTreeMap<u32,(u32,Vec<u32>)>,cs:&BTreeMap<u32,u64>,depth:usize)->Result<(u64,u64),String>{
        if depth>64{return Err("tg104: recursive storage type".into());}
        let (op,a)=ts.get(&t).ok_or("tg104: unknown storage type")?;
        let child=|t|layout(t,ts,cs,depth+1);
        let round=|n:u64,k:u64|n.checked_add(k-1).map(|n|n/k*k).ok_or("tg104: footprint overflow".to_string());
        match *op {
            20=>Ok((4,4)),
            21|22 if !a.is_empty()&&a[0]>0&&a[0]<=64=>{let n=(a[0] as u64).div_ceil(8);Ok((n,n))},
            23 if a.len()==2&&(2..=4).contains(&a[1])=>{let (s,k)=child(a[0])?;let lanes=a[1] as u64;let align=k*if lanes==3{4}else{lanes};Ok((round(s.checked_mul(lanes).ok_or("tg104: footprint overflow")?,align)?,align))},
            24 if a.len()==2&&(2..=4).contains(&a[1])=>{let (s,k)=child(a[0])?;Ok((round(s,k)?.checked_mul(a[1] as u64).ok_or("tg104: footprint overflow")?,k))},
            28 if a.len()==2=>{let (s,k)=child(a[0])?;let n=*cs.get(&a[1]).ok_or("tg104: specialization-dependent workgroup extent")?;Ok((round(s,k)?.checked_mul(n).ok_or("tg104: footprint overflow")?,k))},
            30=>{let mut size=0;let mut align=1;for t in a{let(s,k)=child(*t)?;size=round(size,k)?.checked_add(s).ok_or("tg104: footprint overflow")?;align=align.max(k);}Ok((round(size,align)?,align))},
            32 if a.len()==2&&a[0]==4=>child(a[1]),
            _=>Err("tg104: unsupported workgroup storage type".into())
        }
    }
    let mut total=0u64;for t in vars{let(s,k)=layout(t,&types,&constants,0)?;total=total.checked_add(k-1).map(|n|n/k*k).and_then(|n|n.checked_add(s)).ok_or("tg104: total overflow")?;}Ok(total)
}
fn package(request:&[u8])->Result<(Vec<u8>,Vec<u8>),String>{
    let r:Value=serde_json::from_slice(request).map_err(|e|e.to_string())?;
    if r["version"]!=1{return Err("tg104: version".into());}
    let ll=r["ll"].as_str().ok_or("tg104: ll")?;let entry=r["entry"].as_str().ok_or("tg104: entry")?;
    if ll.contains("air.intersect")||ll.contains("air.visible_function_table"){return Err("tg104: ray/table pipelines require a separate callable contract".into());}
    let lengths=r["lengths"].as_array().filter(|v|v.len()==31).ok_or("tg104: 31 lengths required")?;
    let limit=r["limit"].as_u64().filter(|n|*n>0&&*n<=u32::MAX as u64).ok_or("tg104: limit")?;
    let mut options=TransformOptions{kernel_local_size:[64,1,1],vertex_amplification_count:1,..TransformOptions::default()};
    let mut sum=0u64;
    for (i,v) in lengths.iter().enumerate(){let n=v.as_u64().filter(|n|*n<=u32::MAX as u64&&n%16==0).ok_or("tg104: lengths must be multiples of 16")?;sum=sum.checked_add(n).ok_or("tg104: length overflow")?;if n>0{options=options.with_threadgroup_memory_length(i as u32,n as u32)?;}}
    if sum>limit{return Err("tg104: requested memory exceeds device limit".into());}
    let selected=crate::mesh::select(ll,entry,"kernel")?;let(san,layout)=sanitize_ll_text_with_datalayout(&selected);
    // Metal 209 (22 Nov 2026): MPS / MPSGraph kernels (reduce_multiple_passes_axes_add, ndArrayConvolution2DAMD_NHWC, ...) carry optional
    // prefix/postfix hooks as visible-function references that their function constants switch off. The ordinary (linked) translation
    // renames such references to unresolved stubs (specialize_linked_module) and fails only if one is called on a live path; this
    // threadgroup path refused the whole module instead, and the dispatch ran WITHOUT its threadgroup memory (softmax / mean / normalization
    // and several convolutions wrote zeros: lol-test/mlops; Geekbench 7 Background Blur / Face Tracking / Super Resolution failed validation).
    // The pipeline's linked functions come with the request ("deps": [{"symbol", "ll"}], the bundle's MTLLinkedFunctions functions +
    // privateFunctions + groups) and are linked exactly as the ordinary in-process translation links them (linkage_for +
    // specialize_linked_module); a reference nobody supplies becomes an unresolved stub that is refused only on a live path.
    let mut deps_owned:Vec<(String,String)>=Vec::new();
    if let Some(list)=r.get("deps").and_then(|v|v.as_array()){
        if list.len()>256{return Err("tg104: too many linked functions".into());}
        for d in list{let sym=d["symbol"].as_str().ok_or("tg104: dep symbol")?;let dll=d["ll"].as_str().ok_or("tg104: dep ll")?;deps_owned.push((sym.to_string(),dll.to_string()));}
    }
    let san=if san.contains(".MTL_VISIBLE_FN_REF")||san.contains("!air.visible_function_references")||!deps_owned.is_empty(){
        let deps:Vec<(&str,&str)>=deps_owned.iter().map(|(a,b)|(a.as_str(),b.as_str())).collect();
        let linkage=linkage_for(&san,&deps)?;
        metal2vulkan::specialize_linked_module(&san,Stage::Kernel,&linkage)?
    }else{san};
    for line in san.lines().filter(|l|l.starts_with('!')&&l.contains("!\"air.address_space\", i32 3")){
        let index=line.split("!\"air.location_index\", i32 ").nth(1).and_then(|s|s.split(',').next()).and_then(|s|s.trim().parse::<usize>().ok()).ok_or("tg104: threadgroup argument index")?;
        if index>=31||lengths[index].as_u64()==Some(0){return Err("tg104: active threadgroup argument has no allocation".into());}
    }
    let(spv,refl)=metal2vulkan::translate_sanitized_native_reflected_unvalidated(&san,Stage::Kernel,Path::new(""),options,layout.as_deref())?;
    let total=footprint(&spv)?;if total>limit{return Err("tg104: static plus dynamic workgroup memory exceeds device limit".into());}
    let r=serde_json::to_value(refl).map_err(|e|e.to_string())?;let(spv,patched)=patch_storage_formats(&spv,&r);
    let mut meta:Value=serde_json::from_slice(&trim_meta(&r,patched)).map_err(|e|e.to_string())?;meta["m104_workgroup_bytes"]=total.into();
    Ok((spv,serde_json::to_vec(&meta).map_err(|e|e.to_string())?))
}
/// Same ownership/pointer contract as n48x_translate_vft_v1.
#[no_mangle]
pub unsafe extern "C" fn n48x_threadgroup_m104_v1(request:*const u8,length:usize,blob:*mut *mut u8,blob_len:*mut usize,meta:*mut *mut u8,meta_len:*mut usize,err:*mut c_char,err_len:usize)->c_int {
    if !err.is_null()&&err_len>0{*err=0;}
    if !blob.is_null(){*blob=std::ptr::null_mut();}if !blob_len.is_null(){*blob_len=0;}if !meta.is_null(){*meta=std::ptr::null_mut();}if !meta_len.is_null(){*meta_len=0;}
    if request.is_null()||length==0||length>MAX_LL_BYTES||blob.is_null()||blob_len.is_null()||meta.is_null()||meta_len.is_null(){put_err(err,err_len,"tg104: bad arguments");return RC_BAD_ARGS;}
    finish(catch_unwind(AssertUnwindSafe(||package(std::slice::from_raw_parts(request,length)))),blob,blob_len,meta,meta_len,err,err_len)
}
#[cfg(test)] mod tests {
    use super::*;
    const LL:&str=include_str!("tg104.ll");
    fn run(length:u32,limit:u32)->Result<(Vec<u8>,Vec<u8>),String>{let mut v=[0;31];v[0]=length;package(&serde_json::to_vec(&serde_json::json!({"version":1,"ll":LL,"entry":"k","lengths":v.to_vec(),"limit":limit})).unwrap())}
    #[test] fn dynamic_lengths_change_storage_and_validate(){let(a,ma)=run(16,32768).unwrap();let(b,mb)=run(64,32768).unwrap();assert_ne!(a,b);assert_eq!(serde_json::from_slice::<Value>(&ma).unwrap()["m104_workgroup_bytes"],16);assert_eq!(serde_json::from_slice::<Value>(&mb).unwrap()["m104_workgroup_bytes"],64);for s in [&a,&b]{metal2vulkan::tools::spirv_val_bytes(s,&std::env::temp_dir()).unwrap();}}
    // 22 Nov 2026: DaVinci Resolve's kernels are named "<hash>::<hash>": quoted in the IR (@"a::b"). Their threadgroup specialisation was refused
    // ("mesh: unsupported entry spelling") and the dispatch ran without the memory it asked for (black row bands in Resolve's viewer).
    #[test] fn quoted_namespace_entry(){
        let ll=LL.replace("@k","@\"zf5b::z066\"");
        let mut v=[0;31];v[0]=64;
        let (spv,meta)=package(&serde_json::to_vec(&serde_json::json!({"version":1,"ll":ll,"entry":"zf5b::z066","lengths":v.to_vec(),"limit":32768})).unwrap()).unwrap();
        assert!(!spv.is_empty());assert_eq!(serde_json::from_slice::<Value>(&meta).unwrap()["m104_workgroup_bytes"],64);
        let (spv2,_)=run(64,32768).unwrap();assert!(spv.len()>=spv2.len()&&spv.len()<=spv2.len()+16,"same kernel, only the name differs: {} vs {}",spv.len(),spv2.len());
        let text=String::from_utf8_lossy(&spv);eprintln!("entry names in the module: main {} / quoted name {}",text.contains("main"),text.contains("zf5b::z066"));
        for bad in ["a\"b","a b","a(b","a,b",""]{let r=package(&serde_json::to_vec(&serde_json::json!({"version":1,"ll":ll,"entry":bad,"lengths":v.to_vec(),"limit":32768})).unwrap());assert!(r.is_err(),"{bad}");}
    }
    #[test] fn invalid_and_missing_lengths(){for n in [0,1,15,17,u32::MAX]{assert!(run(n,32768).is_err(),"{n}");}assert!(run(64,32).is_err());}
    #[test] fn static_memory_counts_toward_limit(){let ll=LL.replace("define void", "@static = internal addrspace(3) global [16 x i32] undef, align 4\ndefine void").replace("entry:\n", "entry:\n store i32 1, ptr addrspace(3) @static, align 4\n");let mut v=[0;31];v[0]=16;let req=serde_json::json!({"version":1,"ll":ll,"entry":"k","lengths":v.to_vec(),"limit":32});assert!(package(&serde_json::to_vec(&req).unwrap()).unwrap_err().contains("static plus dynamic"));}
}
