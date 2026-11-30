//! Opt-in two-view raster specialization. Historical exports do not call here.
use super::*;
fn patch(bytes:&[u8],stage:Stage,layers:[u32;2],views:[u32;2])->Result<Vec<u8>,String>{
    let mut w:Vec<u32>=bytes.chunks_exact(4).map(|b|u32::from_le_bytes(b.try_into().unwrap())).collect();
    let mut ops=Vec::<Vec<u32>>::new();let mut at=5;
    while at<w.len(){let n=(w[at]>>16)as usize;if n==0||at+n>w.len(){return Err("views105: malformed SPIR-V".into());}ops.push(w[at..at+n].to_vec());at+=n;}
    let mut next=w[3];let mut id=||{let n=next;next+=1;n};
    let inst=|op:u32,a:Vec<u32>|{let mut v=vec![(((a.len()+1)as u32)<<16)|op];v.extend(a);v};
    let mut view=None;let mut viewport=None;
    for o in &ops {if o[0]&65535==71&&o.len()==4&&o[2]==11 {match o[3]{4440=>view=Some(o[1]),10=>viewport=Some(o[1]),9 if stage==Stage::Vertex=>return Err("views105: shader-authored layer requires layered amplification lowering".into()),_=>{}}}}
    let entry=ops.iter().find(|o|o[0]&65535==15).ok_or("views105: missing entry")?[2];
    let mut declarations=Vec::new();let mut annotations=Vec::new();let mut interfaces=Vec::new();
    let uint=if let Some(o)=ops.iter().find(|o|o[0]&65535==21&&o.len()==4&&o[2]==32&&o[3]==0){o[1]}else{let n=id();declarations.push(inst(21,vec![n,32,0]));n};
    let boolean=if let Some(o)=ops.iter().find(|o|o[0]&65535==20){o[1]}else{let n=id();declarations.push(inst(20,vec![n]));n};
    let variable_type=|var:u32|->Result<u32,String>{let ptr=ops.iter().find(|o|o[0]&65535==59&&o[2]==var).ok_or("views105: missing variable")?[1];let t=ops.iter().find(|o|o[0]&65535==32&&o[1]==ptr).ok_or("views105: missing pointer")?[3];if !ops.iter().any(|o|o[0]&65535==21&&o[1]==t&&o[2]==32){return Err("views105: builtin must be a 32-bit integer".into());}Ok(t)};
    let (view,view_type)=if let Some(v)=view{(v,variable_type(v)?)}else{let ptr=id();let v=id();declarations.push(inst(32,vec![ptr,1,uint]));declarations.push(inst(59,vec![ptr,v,1]));annotations.push(inst(71,vec![v,11,4440]));interfaces.push(v);(v,uint)};
    let new_viewport=stage==Stage::Vertex&&viewport.is_none();
    let (viewport,out_type)=if stage==Stage::Vertex {if let Some(v)=viewport{(v,variable_type(v)?)}else{let ptr=id();let v=id();declarations.push(inst(32,vec![ptr,3,uint]));declarations.push(inst(59,vec![ptr,v,3]));annotations.push(inst(71,vec![v,11,10]));interfaces.push(v);(v,uint)}}else{(0,uint)};
    let mut constant=|ty:u32,value:u32|{let n=id();declarations.push(inst(43,vec![ty,n,value]));n};
    let layer0=constant(view_type,layers[0]);let zero=constant(view_type,0);let one=constant(view_type,1);let offset0=constant(out_type,views[0]);let offset1=constant(out_type,views[1]);
    let mut result=Vec::new();let mut annotation_done=false;let mut declaration_done=false;let mut function=0;let mut caps_done=false;
    // Capabilities precede the memory model; version 1.5 supplies viewport output.
    let has_cap=|cap|ops.iter().any(|o|o[0]&65535==17&&o[1]==cap);
    for o in ops.iter(){let op=o[0]&65535;
        if op!=17&&result.is_empty(){return Err("views105: missing Shader capability".into());}
        if op!=17&&!caps_done {caps_done=true;if !has_cap(4439){result.push(inst(17,vec![4439]));}if stage==Stage::Vertex&&!has_cap(70){result.push(inst(17,vec![70]));}}
        if !annotation_done && (19..=70).contains(&op) {result.extend(annotations.clone());annotation_done=true;}
        if op==54&&!declaration_done {result.extend(declarations.clone());declaration_done=true;}
        if op==54{function=o[2];}
        if op==15 {let mut e=o.clone();e.extend(&interfaces);e[0]=((e.len()as u32)<<16)|15;result.push(e);continue;}
        if op==61&&o.len()>=4&&o[3]==view {
            let raw=id();let cond=id();let mut load=o.clone();load[2]=raw;result.push(load);
            result.push(inst(170,vec![boolean,cond,raw,layer0]));result.push(inst(169,vec![view_type,o[2],cond,zero,one]));continue;
        }
        let store=stage==Stage::Vertex&&op==62&&o[1]==viewport;
        if store || (new_viewport&&function==entry&&op==253) {
            let raw=id();let cond=id();let offset=id();result.push(inst(61,vec![view_type,raw,view]));result.push(inst(170,vec![boolean,cond,raw,layer0]));result.push(inst(169,vec![out_type,offset,cond,offset0,offset1]));
            if store {let sum=id();result.push(inst(128,vec![out_type,sum,o[2],offset]));let mut s=o.clone();s[2]=sum;result.push(s);continue;}
            result.push(inst(62,vec![viewport,offset]));
        }
        result.push(o.clone());
    }
    if !declaration_done||!annotation_done{return Err("views105: incomplete module".into());}
    w.truncate(5);w[1]=w[1].max(0x00010500);w[3]=next;for o in result{w.extend(o);}Ok(w.into_iter().flat_map(u32::to_le_bytes).collect())
}
fn package(request:&[u8])->Result<(Vec<u8>,Vec<u8>),String>{
    let r:Value=serde_json::from_slice(request).map_err(|e|e.to_string())?;
    if r["version"]!=1{return Err("views105: version".into());}
    let ll=r["ll"].as_str().ok_or("views105: ll")?;let entry=r["entry"].as_str().ok_or("views105: entry")?;
    let stage_name=r["stage"].as_str().ok_or("views105: stage")?;let stage=match stage_name{"vertex"=>Stage::Vertex,"fragment"=>Stage::Fragment,_=>return Err("views105: raster stages only".into())};
    let pair=|name:&str,limit:u64|->Result<[u32;2],String>{let a=r[name].as_array().filter(|a|a.len()==2).ok_or("views105: two mappings required")?;let mut out=[0;2];for i in 0..2{out[i]=a[i].as_u64().filter(|n|*n<limit).ok_or("views105: mapping outside limits")? as u32;}Ok(out)};
    let layers=pair("layers",32)?;let views=pair("viewports",16)?;if layers[0]==layers[1]{return Err("views105: duplicate target layers require separate amplification passes".into());}
    let samples=r["samples"].as_u64().filter(|n|*n>0&&*n<=64&&n.is_power_of_two()).ok_or("views105: sample count")?;
    let selected=crate::mesh::select(ll,entry,stage_name)?;let(san,layout)=sanitize_ll_text_with_datalayout(&selected);
    let options=TransformOptions{vertex_amplification_count:2,raster_sample_count:Some(samples as u32),..TransformOptions::default()};
    let(spv,refl)=metal2vulkan::translate_sanitized_native_reflected_unvalidated(&san,stage,Path::new(""),options,layout.as_deref())?;
    let refl=serde_json::to_value(refl).map_err(|e|e.to_string())?;let(spv,n)=patch_storage_formats(&spv,&refl);let spv=patch(&spv,stage,layers,views)?;
    Ok((spv,trim_meta(&refl,n)))
}
#[no_mangle]
pub unsafe extern "C" fn n48x_render_views_m105_v1(request:*const u8,length:usize,blob:*mut *mut u8,blob_len:*mut usize,meta:*mut *mut u8,meta_len:*mut usize,err:*mut c_char,err_len:usize)->c_int {
    if !err.is_null()&&err_len>0{*err=0;}if !blob.is_null(){*blob=std::ptr::null_mut();}if !blob_len.is_null(){*blob_len=0;}if !meta.is_null(){*meta=std::ptr::null_mut();}if !meta_len.is_null(){*meta_len=0;}
    if request.is_null()||length==0||length>MAX_LL_BYTES||blob.is_null()||blob_len.is_null()||meta.is_null()||meta_len.is_null(){put_err(err,err_len,"views105: bad arguments");return RC_BAD_ARGS;}
    finish(catch_unwind(AssertUnwindSafe(||package(std::slice::from_raw_parts(request,length)))),blob,blob_len,meta,meta_len,err,err_len)
}
#[cfg(test)]
mod tests {
    use super::*;
    const LL:&str=r#"
target datalayout = "e-p:64:64:64"
target triple = "air64-apple-macosx14.0.0"
define <4 x float> @v() {
entry:
  ret <4 x float> <float 0.0, float 0.0, float 0.0, float 1.0>
}
!air.vertex = !{!0}
!0 = !{ptr @v, !1, !3}
!1 = !{!2}
!2 = !{!"air.position", !"air.arg_type_name", !"float4"}
!3 = !{}
"#;
    #[test]
    fn implicit_viewport_validates_and_mapping_changes_bytes() {
        let run=|layers,viewports|package(&serde_json::to_vec(&serde_json::json!({"version":1,"ll":LL,"entry":"v","stage":"vertex","layers":layers,"viewports":viewports,"samples":1})).unwrap()).unwrap();
        let(a,_)=run([0,1],[0,1]);let(b,_)=run([1,0],[1,0]);assert_ne!(a,b);
        for module in [&a,&b]{metal2vulkan::tools::spirv_val_bytes(module,&std::env::temp_dir()).unwrap();}
        assert_eq!(a,run([0,1],[0,1]).0);
    }
    #[test]
    fn invalid_view_domain_is_explicit() {
        for (layers,viewports) in [([0,0],[0,1]),([0,32],[0,1]),([0,1],[0,16])] {
            let request=serde_json::to_vec(&serde_json::json!({"version":1,"ll":LL,"entry":"v","stage":"vertex","layers":layers,"viewports":viewports,"samples":1})).unwrap();
            assert!(package(&request).is_err());
        }
    }
}
