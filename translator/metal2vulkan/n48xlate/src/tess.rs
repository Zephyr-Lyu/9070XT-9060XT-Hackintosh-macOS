//! M67 additive tessellation package. The legacy translation path is untouched.
use super::*;
use serde_json::json;
use std::collections::BTreeMap;

// Small typed SPIR-V emitter: declarations and function instructions are kept in
// separate sections. All generated memory accesses are read-only and bounded.
struct Spv { next:u32, d:Vec<u32>, a:Vec<u32>, b:Vec<u32>, iface:Vec<u32>, cache:BTreeMap<Vec<u32>,u32>, buffers:BTreeMap<u32,u32>, ext:u32 }
fn ins(v:&mut Vec<u32>, op:u32, args:&[u32]) { v.push(((args.len() as u32+1)<<16)|op); v.extend(args); }
fn string(s:&str)->Vec<u32> { let mut b=s.as_bytes().to_vec(); b.push(0); while b.len()%4!=0 { b.push(0); } b.chunks(4).map(|x|u32::from_le_bytes(x.try_into().unwrap())).collect() }
impl Spv {
 fn new()->Self { Self{next:1,d:vec![],a:vec![],b:vec![],iface:vec![],cache:BTreeMap::new(),buffers:BTreeMap::new(),ext:0} }
 fn id(&mut self)->u32 { let n=self.next; self.next+=1;n }
 fn decl(&mut self,op:u32,args:&[u32])->u32 { let mut key=vec![op];key.extend(args); if let Some(n)=self.cache.get(&key){return *n;} let n=self.id();let mut v=vec![n];v.extend(args);ins(&mut self.d,op,&v);self.cache.insert(key,n);n }
 fn u(&mut self)->u32 { self.decl(21,&[32,0]) }
 fn wide(&mut self)->u32 { self.decl(21,&[64,0]) }
 fn f(&mut self)->u32 { self.decl(22,&[32]) }
 fn boolean(&mut self)->u32 {self.decl(20,&[])}
 fn c(&mut self,n:u32)->u32 { let t=self.u();self.constant(t,&[n]) }
 fn constant(&mut self,t:u32,words:&[u32])->u32 {let mut key=vec![43,t];key.extend(words);if let Some(n)=self.cache.get(&key){return *n;}let n=self.id();let mut a=vec![t,n];a.extend(words);ins(&mut self.d,43,&a);self.cache.insert(key,n);n}
 fn fc(&mut self,n:f32)->u32 {let t=self.f();self.constant(t,&[n.to_bits()])}
 fn ptr(&mut self,sc:u32,t:u32)->u32 {self.decl(32,&[sc,t])}
 fn array(&mut self,t:u32,n:u32)->u32 {let n=self.c(n);self.decl(28,&[t,n])}
 fn var(&mut self,t:u32,sc:u32,dec:u32,value:u32,patch:bool)->u32 {let p=self.ptr(sc,t);let id=self.id();ins(&mut self.d,59,&[p,id,sc]);ins(&mut self.a,71,&[id,dec,value]);if patch{ins(&mut self.a,71,&[id,15]);}self.iface.push(id);id}
 fn op(&mut self,op:u32,t:u32,args:&[u32])->u32 {let n=self.id();let mut a=vec![t,n];a.extend(args);ins(&mut self.b,op,&a);n}
 fn load(&mut self,t:u32,p:u32)->u32 {self.op(61,t,&[p])}
 fn store(&mut self,p:u32,v:u32){ins(&mut self.b,62,&[p,v]);}
 fn at(&mut self,sc:u32,t:u32,p:u32,idx:u32)->u32 {let pt=self.ptr(sc,t);self.op(65,pt,&[p,idx])}
 fn bin(&mut self,op:u32,a:u32,b:u32)->u32 {let t=self.u();self.op(op,t,&[a,b])}
 fn wbin(&mut self,op:u32,a:u32,b:u32)->u32 {let t=self.wide();self.op(op,t,&[a,b])}
 fn widen(&mut self,v:u32)->u32 {let t=self.wide();self.op(113,t,&[v])}
 fn mulc(&mut self,a:u32,n:u32)->u32 {let b=self.c(n);self.bin(132,a,b)}
 fn choose(&mut self,t:u32,test:u32,a:u32,b:u32)->u32 {self.op(169,t,&[test,a,b])}
 fn eq(&mut self,a:u32,b:u32)->u32 {let t=self.boolean();self.op(170,t,&[a,b])}
 fn buffer(&mut self,binding:u32)->u32 {if let Some(v)=self.buffers.get(&binding){return *v;}let u=self.u();let ar=self.decl(29,&[u]);ins(&mut self.a,71,&[ar,6,4]);let st=self.decl(30,&[ar]);ins(&mut self.a,71,&[st,2]);ins(&mut self.a,72,&[st,0,35,0]);let p=self.ptr(12,st);let v=self.id();ins(&mut self.d,59,&[p,v,12]);ins(&mut self.a,71,&[v,34,0]);ins(&mut self.a,71,&[v,33,binding]);ins(&mut self.a,71,&[v,24]);self.iface.push(v);self.buffers.insert(binding,v);v}
 // byte address is u64. Clamp before access, then zero the result if OOB.
 fn read(&mut self,binding:u32,addr:u32)->u32 {let v=self.buffer(binding);let u=self.u();let w=self.wide();let bt=self.boolean();let len=self.op(68,u,&[v,0]);let len=self.widen(len);let four=self.c(4);let four=self.widen(four);let ix=self.op(134,w,&[addr,four]);let ok=self.op(176,bt,&[ix,len]);let ix=self.op(113,u,&[ix]);let zero=self.c(0);let safe=self.choose(u,ok,ix,zero);let p=self.ptr(12,u);let p=self.op(65,p,&[v,zero,safe]);let word=self.load(u,p);self.choose(u,ok,word,zero)}
 fn param(&mut self,n:u32)->u32 {let a=self.c(n*4);let a=self.widen(a);self.read(30,a)}
 fn address(&mut self,base:u32,index:u32,stride:u32)->u32 {let i=self.widen(index);self.address_wide(base,i,stride)}
 fn address_wide(&mut self,base:u32,index:u32,stride:u32)->u32 {let a=self.widen(base);let s=self.widen(stride);let p=self.wbin(132,index,s);self.wbin(128,a,p)}
 fn half(&mut self,binding:u32,addr:u32)->u32 {let word=self.read(binding,addr);let u=self.u();let lo=self.op(113,u,&[addr]);let two=self.c(2);let hi=self.bin(199,lo,two);let shift=self.mulc(hi,8);let word=self.bin(194,word,shift);let f=self.f();let v2=self.decl(23,&[f,2]);let pair=self.op(12,v2,&[self.ext,62,word]);self.op(81,f,&[pair,0])}
 fn start(&mut self)->u32 {let void=self.decl(19,&[]);let ft=self.decl(33,&[void]);let f=self.id();ins(&mut self.b,54,&[void,f,0,ft]);let label=self.id();ins(&mut self.b,248,&[label]);f}
 fn finish(mut self,model:u32,entry:u32,modes:&[(u32,u32)])->Vec<u8> {ins(&mut self.b,253,&[]);ins(&mut self.b,56,&[]);let mut v=vec![0x07230203,0x00010300,0,self.next,0];ins(&mut v,17,&[1]);if model==1{ins(&mut v,17,&[3]);ins(&mut v,17,&[11]);}if self.ext!=0{let mut x=vec![self.ext];x.extend(string("GLSL.std.450"));ins(&mut v,11,&x);}ins(&mut v,14,&[0,1]);let mut ep=vec![model,entry];ep.extend(string("main")); // SPIR-V 1.3 entry interfaces contain only Input/Output.
 for id in &self.iface {if !self.buffers.values().any(|b|b==id){ep.push(*id);}}ins(&mut v,15,&ep);for &(mode,n) in modes {if n==0 {ins(&mut v,16,&[entry,mode]);}else{ins(&mut v,16,&[entry,mode,n]);}}let mut seen=std::collections::BTreeSet::new();let mut at=0;while at<self.a.len(){let end=at+(self.a[at]>>16) as usize;let a=&self.a[at..end];if seen.insert(a.to_vec()){v.extend(a);}at=end;}v.extend(self.d);v.extend(self.b);v.iter().flat_map(|w|w.to_le_bytes()).collect()}
}
fn vertex()->Vec<u8>{let mut s=Spv::new();let u=s.u();let inp=s.var(u,1,11,43,false);let out=s.var(u,3,30,0,false);let f=s.start();let v=s.load(u,inp);s.store(out,v);s.finish(0,f,&[])}
fn number(r:&Value,k:&str,max:u32)->Result<u32,String>{let n=r[k].as_u64().ok_or_else(||format!("tess: missing/invalid {k}"))?;if n>max as u64{return Err(format!("tess: {k} exceeds {max}"));}Ok(n as u32)}
fn ty(s:&mut Spv,name:&str)->Result<(u32,u32,u32),String>{let (base,n)=if let Some(x)=name.strip_prefix("float"){(0,x)}else if let Some(x)=name.strip_prefix("uint"){(1,x)}else if let Some(x)=name.strip_prefix("int"){(2,x)}else{return Err(format!("tess: unsupported interface type {name}"));};let n=if n.is_empty(){1}else{n.parse().map_err(|_|"tess: vector type")?};if !(1..=4).contains(&n){return Err("tess: vector width".into());}let scalar=match base{0=>s.f(),1=>s.u(),_=>s.decl(21,&[32,1])};Ok((if n==1{scalar}else{s.decl(23,&[scalar,n])},scalar,n))}

pub fn package(request:&[u8])->Result<(Vec<u8>,Vec<u8>),String>{
 let r:Value=serde_json::from_slice(request).map_err(|e|e.to_string())?;
 let partition=number(&r,"partition",3)?;let winding=number(&r,"winding",1)?;
 let ll=r["ll"].as_str().ok_or("tess: missing ll")?;let entry=r["entry"].as_str().ok_or("tess: missing entry")?;
 let ll=super::mesh::select(ll,entry,"vertex")?;
 if r["attributes"].as_array().into_iter().flatten().any(|a|a["location"].as_u64().is_none_or(|n|n>=28)){return Err("tess: attribute locations 28..31 reserved".into());}
 // The new package carries Metal patch/base IDs as patch locations. Legacy ABI
 // keeps its original bytes (including the old PrimitiveId lowering).
 use metal2vulkan::meta::{parse_air_vertex_meta,VertRole};
 let original=parse_air_vertex_meta(&ll).ok_or("tess: missing vertex metadata")?;
 if original.roles.iter().any(|(_,role)|matches!(role,VertRole::VertexId|VertRole::BaseVertex)){return Err("tess: vertex_id/base_vertex invalid in patch function".into());}
 let max_location=original.roles.iter().filter_map(|(_,role)|if let VertRole::PatchInput(n)=role{Some(*n)}else{None})
  .chain(original.tessellation.iter().flat_map(|t|t.control_point_fields.iter().map(|f|f.location))).max();
 if max_location.is_some_and(|n|n>=28){return Err("tess: authored interface locations 28..31 reserved".into());}
 let pidloc=max_location.map_or(0,|n|n+1);
 let baseloc=pidloc+1;
 let ll=ll.replace("!\"air.patch_id\"",&format!("!\"air.patch_input\", !\"air.location_index\", i32 {pidloc}, i32 1"))
          .replace("!\"air.base_instance\"",&format!("!\"air.patch_input\", !\"air.location_index\", i32 {baseloc}, i32 1"));
 let (mut tes,reflection,patched)=translate_text_full(&ll,[1,1,1],None)?;
 let t=&reflection["tessellation"];let cp=number(t,"control_point_count",32)?;let n=cp.max(1);
 if cp==0 && t["control_point_attributes"].as_array().is_some_and(|v|!v.is_empty()){return Err("tess: zero-control-point patch cannot read control points".into());}
 let quad=match t["domain"].as_str(){Some("Triangle")=>false,Some("Quad")=>true,_=>return Err("tess: triangle/quad domain required".into())};
 if t["amplification_id"].is_object()||t["amplification_count"].is_object(){return Err("tess: amplification unsupported".into());}
 let mut words:Vec<u32>=tes.chunks_exact(4).map(|b|u32::from_le_bytes(b.try_into().unwrap())).collect();let mut p=5;
 while p<words.len(){let wc=(words[p]>>16) as usize;let op=words[p]&65535;if wc==0||p+wc>words.len(){return Err("tess: malformed evaluation module".into());}if op==16&&wc>=3 {match words[p+2]{1..=3=>words[p+2]=match partition{2=>3,3=>2,_=>1},4|5=>words[p+2]=if winding==0{4}else{5},_=>{}}}p+=wc;}
 tes=words.iter().flat_map(|n|n.to_le_bytes()).collect();
 let mut s=Spv::new();s.ext=s.id();let u=s.u();let f32t=s.f();let bt=s.boolean();let inst_ty=s.array(u,n);let inst=s.var(inst_ty,1,30,0,false);let inv=s.var(u,1,11,8,false);let prim=s.var(u,1,11,7,false);
 let outer_ty=s.array(f32t,4);let outer=s.var(outer_ty,3,11,11,true);let inner_ty=s.array(f32t,2);let inner=s.var(inner_ty,3,11,12,true);
 let func=s.start();let zero=s.c(0);let invocation=s.load(u,inv);let primitive=s.load(u,prim);let ip=s.at(1,u,inst,zero);let instance=s.load(u,ip);let start=s.param(0);let patch0=s.bin(128,primitive,start);let base=s.param(1);let local=s.bin(130,instance,base);
 let poff=s.param(9);let four=s.c(4);let pa=s.address(poff,patch0,four);let pi=s.read(28,pa);let flags=s.param(2);let one=s.c(1);let has=s.bin(199,flags,one);let has=s.eq(has,one);let patch=s.choose(u,has,pi,patch0);
 let count=s.c(cp);let count=s.widen(count);let patch64=s.widen(patch);let invocation64=s.widen(invocation);let point=s.wbin(132,patch64,count);let point=s.wbin(128,point,invocation64);
 let cpoff=s.param(8);let it=s.param(10);let two=s.c(2);let is16=s.eq(it,one);let bytes=s.choose(u,is16,two,four);let ca=s.address_wide(cpoff,point,bytes);let word=s.read(29,ca);let lo=s.op(113,u,&[ca]);let hi=s.bin(199,lo,two);let shift=s.mulc(hi,8);let short=s.bin(194,word,shift);let mask=s.c(65535);let short=s.bin(199,short,mask);let index=s.choose(u,is16,short,word);let indexed=s.eq(it,zero);let index=s.widen(index);let wide=s.wide();let point=s.choose(wide,indexed,point,index);
 let mut used=vec![];let mut components=0;let mut patch_components=0;let mut vertex_span=0;let mut patch_span=0;
 for (key,is_patch) in [("control_point_attributes",false),("patch_attributes",true)] {
  for a in t[key].as_array().ok_or("tess: interface array")? {
   let loc=number(a,"location",31)?;let name=a["type_name"].as_str().ok_or("tess: interface type missing")?;let (at,scalar,lanes)=ty(&mut s,name)?;
   if is_patch{patch_components+=lanes;patch_span=patch_span.max(loc*4+lanes);}else{components+=lanes;vertex_span=vertex_span.max(loc*4+lanes);}
   let out_ty=if is_patch{at}else{s.array(at,n)};let out=s.var(out_ty,3,30,loc,is_patch);
   let value=if is_patch&&loc==pidloc {patch} else if is_patch&&loc==baseloc {base} else {
    if loc>=28 {return Err("tess: locations 28 and above reserved for system values".into());}
    let a=r["attributes"].as_array().and_then(|v|v.iter().find(|v|v["location"].as_u64()==Some(loc as u64))).ok_or_else(||format!("tess: missing attribute {loc}"))?;
    let binding=number(a,"buffer",26)?;let off=number(a,"offset",2047)?;let stride=number(a,"stride",2048)?;let step=number(a,"step",4)?;let rate=number(a,"rate",u32::MAX)?;
    if rate==0 || (step!=0 && step!=2 && step!=if is_patch{3}else{4}) {return Err("tess: incompatible vertex step function".into());}
    let format=number(a,"format",55)?;
    let expected=if name.starts_with("float"){27+lanes}else if name.starts_with("uint"){35+lanes}else{31+lanes};
    if format!=expected || off%4!=0 || stride%4!=0 {return Err("tess: requires matching 32-bit float/int/uint vertex format, aligned offset/stride".into());}
    let ix=match step{0=>s.widen(zero),2=>s.widen(instance),3=>s.widen(patch),_=>point};let rate=s.c(rate);let rate=s.widen(rate);let ix=s.wbin(134,ix,rate);let off=s.c(off);let bindoff=s.param(16+binding);let off=s.bin(128,off,bindoff);let st=s.c(stride);let addr=s.address_wide(off,ix,st);
    let mut values=vec![];for lane in 0..lanes {let a=s.c(lane*4);let a=s.widen(a);let a=s.wbin(128,addr,a);let v=s.read(binding,a);values.push(if scalar==u{v}else{s.op(124,scalar,&[v])});}
    used.push(binding);if lanes==1{values[0]}else{s.op(80,at,&values)}
   };
   if is_patch { // exactly one invocation writes each patch variable
    let test=s.eq(invocation,zero);let yes=s.id();let merge=s.id();ins(&mut s.b,247,&[merge,0]);ins(&mut s.b,250,&[test,yes,merge]);ins(&mut s.b,248,&[yes]);s.store(out,value);ins(&mut s.b,249,&[merge]);ins(&mut s.b,248,&[merge]);
   }else{let ptr=s.at(3,at,out,invocation);s.store(ptr,value);}
  }
 }
 if let Some(loc)=t["instance_id"]["location"].as_u64(){let out=s.var(u,3,30,loc as u32,true);patch_components+=1;patch_span=patch_span.max(loc as u32*4+1);let test=s.eq(invocation,zero);let yes=s.id();let merge=s.id();ins(&mut s.b,247,&[merge,0]);ins(&mut s.b,250,&[test,yes,merge]);ins(&mut s.b,248,&[yes]);s.store(out,instance);ins(&mut s.b,249,&[merge]);ins(&mut s.b,248,&[merge]);}
 let test=s.eq(invocation,zero);let yes=s.id();let merge=s.id();ins(&mut s.b,247,&[merge,0]);ins(&mut s.b,250,&[test,yes,merge]);ins(&mut s.b,248,&[yes]);
 let step=s.param(3);let stride=s.param(4);let off=s.param(5);let perpatch=s.bin(199,step,one);let perpatch=s.eq(perpatch,one);let pp=s.choose(u,perpatch,patch,zero);let perinst=s.bin(199,step,two);let perinst=s.eq(perinst,two);let ii=s.choose(u,perinst,local,zero);let addr=s.address(off,ii,stride);let size=s.c(if quad{12}else{8});let po=s.address(zero,pp,size);let addr=s.wbin(128,addr,po);
 let scale=s.param(6);let scale=s.op(124,f32t,&[scale]);let max=s.param(7);let max=s.op(124,f32t,&[max]);let fzero=s.fc(0.);let fone=s.fc(1.);
 for k in 0..if quad{6}else{4} {let delta=s.c(k*2);let delta=s.widen(delta);let a=s.wbin(128,addr,delta);let v=s.half(27,a);let v=s.op(133,f32t,&[v,scale]);let positive=s.op(186,bt,&[v,fzero]);let v=s.choose(f32t,positive,v,fzero);let over=s.op(186,bt,&[v,max]);let mut v=s.choose(f32t,over,max,v);
  if partition==0 {let mut rounded=fone;for p in [1.,2.,4.,8.,16.,32.] {let c=s.fc(p);let d=s.fc(p*2.);let test=s.op(186,bt,&[v,c]);rounded=s.choose(f32t,test,d,rounded);}v=s.choose(f32t,positive,rounded,fzero);}
  let edges=if quad{4}else{3};let (out,i)=if k<edges{(outer,k)}else{(inner,k-edges)};let idx=s.c(i);let ptr=s.at(3,f32t,out,idx);s.store(ptr,v);
 }
 ins(&mut s.b,249,&[merge]);ins(&mut s.b,248,&[merge]);
 used.sort();used.dedup();
 // Reject descriptor collisions and unsupported push constants before shipping.
 for b in reflection["bindings"].as_array().into_iter().flatten(){if let Some(n)=b["descriptor"]["binding"].as_u64(){if b["descriptor"]["set"].as_u64()!=Some(0)||n>=27&&n<=30||used.contains(&(n as u32)){return Err("tess: evaluation descriptor collides with generated buffers or uses a heap".into());}}}
 let tc=s.finish(1,func,&[(26,n)]);let vs=vertex();let mut blob=vec![];let mut stages=serde_json::Map::new();for (name,spv) in [("vertex",vs),("control",tc),("evaluation",tes)]{let off=blob.len();blob.extend(&spv);stages.insert(name.into(),json!({"offset":off,"length":spv.len()}));}
 let meta:Value=serde_json::from_slice(&trim_meta(&reflection,patched)).map_err(|e|e.to_string())?;
 Ok((blob,serde_json::to_vec(&json!({"version":1,"stages":stages,"meta":meta,"interface":t,"control_points":cp,"quad":quad,"attribute_buffers":used,"components":components,"patch_components":patch_components+6,"vertex_span":vertex_span,"patch_span":patch_span})).unwrap()))
}

/// # Safety
/// Same ownership and pointer rules as n48x_translate_mesh_v1.
#[no_mangle]
pub unsafe extern "C" fn n48x_translate_tess_v1(request:*const u8,length:usize,blob:*mut *mut u8,blob_len:*mut usize,meta:*mut *mut u8,meta_len:*mut usize,err:*mut c_char,err_len:usize)->c_int {
 if !blob.is_null(){*blob=std::ptr::null_mut();}if !blob_len.is_null(){*blob_len=0;}if !meta.is_null(){*meta=std::ptr::null_mut();}if !meta_len.is_null(){*meta_len=0;}if !err.is_null()&&err_len>0{*err=0;}
 if request.is_null()||length==0||length>MAX_LL_BYTES||blob.is_null()||blob_len.is_null()||meta.is_null()||meta_len.is_null(){put_err(err,err_len,"tess: bad arguments");return RC_BAD_ARGS;}
 finish(catch_unwind(AssertUnwindSafe(||package(std::slice::from_raw_parts(request,length)))),blob,blob_len,meta,meta_len,err,err_len)
}

#[cfg(test)]
mod tests {
 use super::*;
 fn fixture(domain:&str,cp:u32)->String {
  let cp_arg=if cp==0{""}else{"ptr %patch, "};
  let cp_body=if cp==0{"  %x = fadd float %p, %id\n"}else{"  %cp = call { <4 x float> } @control.MTL_CONTROL_POINT_FN(i32 0, ptr %patch)\n  %a = extractvalue { <4 x float> } %cp, 0\n  %b = extractelement <4 x float> %a, i32 0\n  %c = fadd float %b, %p\n  %x = fadd float %c, %id\n"};
  let offset=if cp==0{0}else{1};
  format!(r#"target triple = "spirv-unknown-vulkan1.2"
define <{{ <4 x float> }}> @main({cp_arg}<4 x float> %data, i32 %pid, i32 %iid, i32 %base, <2 x float> %uv) {{
entry:
  %p = extractelement <4 x float> %data, i32 0
  %sum = add i32 %pid, %iid
  %sum2 = add i32 %sum, %base
  %id = uitofp i32 %sum2 to float
{cp_body}  %coord = extractelement <2 x float> %uv, i32 0
  %xx = fadd float %x, %coord
  %v = insertelement <4 x float> zeroinitializer, float %xx, i32 0
  %ret = insertvalue <{{ <4 x float> }}> undef, <4 x float> %v, 0
  ret <{{ <4 x float> }}> %ret
}}
{decl}
!air.vertex = !{{!0}}
!0 = !{{ptr @main, !1, !2, !7}}
!1 = !{{!3}}
!2 = !{{{cp_meta}!8, !9, !10, !11, !12}}
!3 = !{{!"air.position", !"air.arg_type_name", !"float4"}}
!4 = !{{i32 0, !"air.patch_control_point_input", !5, !6}}
!5 = !{{!"air.patch_control_point_function", ptr @control.MTL_CONTROL_POINT_FN}}
!6 = !{{!"air.location_index", i32 0, i32 1, !"air.arg_type_name", !"float4"}}
!7 = !{{!"air.patch", !"{domain}", !"air.patch_control_point", i32 {cp}}}
!8 = !{{i32 {offset}, !"air.patch_input", !"air.location_index", i32 1, i32 1, !"air.arg_type_name", !"float4"}}
!9 = !{{i32 {pid}, !"air.patch_id", !"air.arg_type_name", !"uint"}}
!10 = !{{i32 {iid}, !"air.instance_id", !"air.arg_type_name", !"uint"}}
!11 = !{{i32 {base}, !"air.base_instance", !"air.arg_type_name", !"uint"}}
!12 = !{{i32 {uv}, !"air.position_in_patch", !"air.arg_type_name", !"float2"}}
"#,decl=if cp==0{""}else{"declare { <4 x float> } @control.MTL_CONTROL_POINT_FN(i32, ptr) section \"air.externally_defined\""},cp_meta=if cp==0{""}else{"!4, "},pid=offset+1,iid=offset+2,base=offset+3,uv=offset+4)
 }
 fn request(domain:&str,cp:u32,p:u32,w:u32)->Value {json!({"ll":fixture(domain,cp),"entry":"main","partition":p,"winding":w,"attributes":[{"location":0,"buffer":0,"offset":0,"stride":16,"step":4,"rate":1,"format":31},{"location":1,"buffer":1,"offset":0,"stride":16,"step":3,"rate":1,"format":31}]})}
 // Match the live SPIR-V interfaces, independently of metadata type spelling.
 fn signature(bytes:&[u8],storage:u32)->BTreeMap<(u32,bool),String> {
  let words:Vec<u32>=bytes.chunks_exact(4).map(|b|u32::from_le_bytes(b.try_into().unwrap())).collect();
  let mut defs=BTreeMap::new();let mut locations=BTreeMap::new();let mut patches=std::collections::BTreeSet::new();let mut vars=vec![];let mut at=5;
  while at<words.len(){let wc=(words[at]>>16) as usize;let op=words[at]&65535;let a=&words[at+1..at+wc];
   match op {21..=32=>{defs.insert(a[0],(op,a[1..].to_vec()));},43=>{defs.insert(a[1],(op,a[2..].to_vec()));},59 if a[2]==storage=>vars.push((a[1],a[0])),71 if a[1]==30=>{locations.insert(a[0],a[2]);},71 if a[1]==15=>{patches.insert(a[0]);},_=>{}}at+=wc;
  }
  fn ty(defs:&BTreeMap<u32,(u32,Vec<u32>)>,id:u32)->String {let (op,a)=&defs[&id];match *op {21=>format!("int{}:{}",a[0],a[1]),22=>format!("float{}",a[0]),23=>format!("vec{}<{}>",a[1],ty(defs,a[0])),28=>format!("array{}<{}>",defs[&a[1]].1[0],ty(defs,a[0])),32=>ty(defs,a[1]),_=>panic!("unsupported live interface type {op}")}}
  vars.into_iter().filter_map(|(id,t)|locations.get(&id).map(|loc|((*loc,patches.contains(&id)),ty(&defs,t)))).collect()
 }
 #[test] fn tess_domains_counts_modes_validate() {
  for domain in ["triangle","quad"] {for cp in [0,3,4,16,32] {for p in 0..4 {for w in 0..2 {
   let r=request(domain,cp,p,w);let (blob,m)=package(&serde_json::to_vec(&r).unwrap()).unwrap();let m:Value=serde_json::from_slice(&m).unwrap();assert_eq!(m["control_points"],cp);
   let stage_bytes=|name:&str|{let v=&m["stages"][name];let o=v["offset"].as_u64().unwrap() as usize;let n=v["length"].as_u64().unwrap() as usize;&blob[o..o+n]};
   let control=signature(stage_bytes("control"),3);
   for (k,v) in signature(stage_bytes("evaluation"),1){assert_eq!(control.get(&k),Some(&v),"evaluation input {k:?} must match control output");}
   for stage in ["vertex","control","evaluation"] {let st=&m["stages"][stage];let off=st["offset"].as_u64().unwrap() as usize;let len=st["length"].as_u64().unwrap() as usize;let bytes=&blob[off..off+len];
    let dir=Path::new(env!("CARGO_MANIFEST_DIR")).join("../target/tess-validation").join(format!("{domain}-{cp}-{p}-{w}-{stage}"));
    metal2vulkan::tools::spirv_val_bytes(bytes,&dir).unwrap_or_else(|e|panic!("{domain}/{cp}/{p}/{w}/{stage}: {e}"));std::fs::remove_dir_all(dir).unwrap();
    let asm=metal2vulkan::disassemble(bytes).unwrap();
    if stage=="control" {assert!(asm.contains("BuiltIn TessLevelOuter")&&asm.contains("BuiltIn TessLevelInner"));assert!(asm.contains("OpArrayLength"));assert!(asm.contains("UnpackHalf2x16"));}
    if stage=="evaluation" {assert!(asm.contains(match p{2=>"SpacingFractionalOdd",3=>"SpacingFractionalEven",_=>"SpacingEqual"}));assert!(asm.contains(if w==0{"VertexOrderCw"}else{"VertexOrderCcw"}));assert!(!asm.contains("BuiltIn PrimitiveId"));assert!(!asm.contains("BuiltIn BaseInstance"));assert!(asm.contains("BuiltIn TessCoord"));}
   }
  }}}}
 }
 #[test] fn tess_bad_requests_refuse() {
  for (k,v) in [("partition",json!(4)),("winding",json!(2)),("partition",json!(-1))] {let mut r=request("triangle",3,1,0);r[k]=v;assert!(package(&serde_json::to_vec(&r).unwrap()).is_err());}
  let mut r=request("quad",4,1,0);r["attributes"][0]["format"]=json!(3);assert!(package(&serde_json::to_vec(&r).unwrap()).is_err());
  let r=request("triangle",33,1,0);assert!(package(&serde_json::to_vec(&r).unwrap()).is_err());
  let mut missing=request("triangle",3,1,0);missing["attributes"]=json!([]);assert!(package(&serde_json::to_vec(&missing).unwrap()).is_err());
  for field in ["buffer","location"] {let mut r=request("triangle",3,1,0);r["attributes"][0][field]=json!(28);assert!(package(&serde_json::to_vec(&r).unwrap()).is_err());}
 }
 #[test] fn tess_abi_errors_clear_outputs() {unsafe {let (mut b,mut m)=(1usize as *mut u8,1usize as *mut u8);let(mut nb,mut nm)=(1,1);let mut e=[0i8;100];assert_eq!(n48x_translate_tess_v1(std::ptr::null(),1,&mut b,&mut nb,&mut m,&mut nm,e.as_mut_ptr(),100),RC_BAD_ARGS);assert!(b.is_null()&&m.is_null()&&nb==0&&nm==0);
 let request=serde_json::to_vec(&request("quad",4,1,0)).unwrap();assert_eq!(n48x_translate_tess_v1(request.as_ptr(),request.len(),&mut b,&mut nb,&mut m,&mut nm,e.as_mut_ptr(),100),RC_OK);assert!(nb>20&&nm>0);n48x_free(b,nb);n48x_free(m,nm);
 assert_eq!(n48x_translate_tess_v1(b"{".as_ptr(),1,&mut b,&mut nb,&mut m,&mut nm,e.as_mut_ptr(),100),RC_REFUSED);assert!(b.is_null()&&m.is_null()&&nb==0&&nm==0);}}
}
