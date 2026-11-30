use n48xlate::vft::package;
use serde_json::{json,Value};
const ENTRY:&str=r#"
define void @main(ptr addrspace(1) %out, ptr addrspace(1) %table, ptr addrspace(1) %indices) {
entry:
  %i = load i32, ptr addrspace(1) %indices
  %fp = call ptr @air.get_function_pointer_visible_function_table(ptr addrspace(1) %table, i32 %i)
  %v = call i32 %fp(i32 7)
  store i32 %v, ptr addrspace(1) %out
  ret void
}
!air.kernel = !{!0}
!0 = !{ptr @main, !1, !2}
!1 = !{}
!2 = !{!3,!4,!5}
!3 = !{i32 0, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.write", !"air.arg_type_name", !"uint"}
!4 = !{i32 1, !"air.visible_function_table", !"air.location_index", i32 1, i32 1, !"air.read", !"air.arg_type_name", !"visible_function_table<uint (uint)>"}
!5 = !{i32 2, !"air.buffer", !"air.location_index", i32 2, i32 1, !"air.read", !"air.arg_type_name", !"uint"}
"#;
fn req(n:usize)->Value {json!({"version":1,"ll":ENTRY,"deps":(0..n).map(|i|json!({"symbol":format!("f{i}"),"ll":format!("define i32 @f{i}(i32 %x) {{\nentry:\n %v = add i32 %x, {}\n ret i32 %v\n}}\n",i+1)})).collect::<Vec<_>>()})}
fn check(r:Value)->(Vec<u8>,Value){
 let (spv,m)=package(&serde_json::to_vec(&r).unwrap()).unwrap();
 let path=std::env::temp_dir().join(format!("vft-{}-{:?}.spv",std::process::id(),std::thread::current().id()));
 std::fs::write(&path,&spv).unwrap();
 let o=std::process::Command::new(std::env::var("METAL2VULKAN_SPIRV_VAL").unwrap()).arg(&path).output().unwrap();std::fs::remove_file(path).unwrap();assert!(o.status.success(),"{}",String::from_utf8_lossy(&o.stderr));
 (spv,serde_json::from_slice(&m).unwrap())
}
#[test]fn one_two_five(){for n in [1,2,5]{let(s,m)=check(req(n));assert_eq!(m["visible_candidates"].as_array().unwrap().len(),n);assert_eq!(m["visible_tables"][0]["metal_index"],1);assert_eq!(m["visible_tables"][0]["element_size"],4);let w:Vec<_>=s.chunks_exact(4).map(|c|u32::from_le_bytes(c.try_into().unwrap())).collect();let mut p=5;let mut ops=vec![];while p<w.len(){ops.push(w[p]&65535);p+=(w[p]>>16)as usize;}assert!(ops.contains(&251));assert!(ops.contains(&169));assert!(ops.contains(&61));}}
#[test]fn signature_mismatch_excluded(){let mut r=req(2);r["deps"][1]["ll"]=json!("define float @f1(float %x) {\nentry:\n ret float %x\n}\n");check(r);}
#[test]fn helper(){let mut r=req(2);let ll=ENTRY.replace("  %fp = call ptr @air.get_function_pointer_visible_function_table(ptr addrspace(1) %table, i32 %i)\n  %v = call i32 %fp(i32 7)","  %v = call i32 @helper(ptr addrspace(1) %table, i32 %i)");r["ll"]=json!(format!("{ll}\ndefine internal i32 @helper(ptr addrspace(1) %t, i32 %i) {{\nentry:\n %fp = call ptr @air.get_function_pointer_visible_function_table(ptr addrspace(1) %t, i32 %i)\n %v = call i32 %fp(i32 7)\n ret i32 %v\n}}\n"));check(r);}
#[test]fn two_tables(){let mut r=req(2);r["ll"]=json!(ENTRY.replace("%indices) {","%indices, ptr addrspace(1) %t2) {").replace("  store i32 %v,", "  %fp2 = call ptr @air.get_function_pointer_visible_function_table(ptr addrspace(1) %t2, i32 %i)\n  %v2 = call i32 %fp2(i32 %v)\n  store i32 %v2,").replace("!{!3,!4,!5}","!{!3,!4,!5,!6}")+"\n!6 = !{i32 3, !\"air.visible_function_table\", !\"air.location_index\", i32 3, i32 1, !\"air.read\", !\"air.arg_type_name\", !\"visible_function_table\"}\n");let(_,m)=check(r);assert_eq!(m["visible_tables"].as_array().unwrap().len(),2);}
#[test]fn queries(){let mut r=req(1);r["ll"]=json!(ENTRY.replace("  %i = load", "  %sz = call i32 @air.get_size_visible_function_table(ptr addrspace(1) %table)\n  %null = call i1 @air.is_null_visible_function_table(ptr addrspace(1) %table)\n  %i = load"));check(r);}
#[test]fn rejects_groups_duplicate_and_recursion(){let mut r=req(1);r["groups"]=json!({"g":["f0"]});assert!(package(&serde_json::to_vec(&r).unwrap()).unwrap_err().contains("groups"));let mut r=req(2);r["deps"][1]=r["deps"][0].clone();assert!(package(&serde_json::to_vec(&r).unwrap()).unwrap_err().contains("duplicate"));let mut r=req(1);r["deps"][0]["ll"]=json!("define i32 @f0(i32 %x) {\nentry:\n %y = call i32 @f0(i32 %x)\n ret i32 %y\n}\n");assert!(package(&serde_json::to_vec(&r).unwrap()).unwrap_err().contains("recursion"));}
#[test]fn fragment_and_vertex(){
 for stage in ["fragment","vertex"] {
 let mut r=req(3);
 r["ll"]=json!(format!(r#"
define <4 x float> @main(ptr addrspace(1) %table, ptr addrspace(1) %indices) {{
entry:
 %i = load i32, ptr addrspace(1) %indices
 %fp = call ptr @air.get_function_pointer_visible_function_table(ptr addrspace(1) %table, i32 %i)
 %v = call i32 %fp(i32 7)
 %f = uitofp i32 %v to float
 %color = insertelement <4 x float> zeroinitializer, float %f, i32 0
 ret <4 x float> %color
}}
!air.{stage} = !{{!0}}
!0 = !{{ptr @main, !1, !2}}
!1 = !{{!6}}
!2 = !{{!3,!4}}
!3 = !{{i32 0, !"air.visible_function_table", !"air.location_index", i32 7, i32 1, !"air.read", !"air.arg_type_name", !"visible_function_table"}}
!4 = !{{i32 1, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read", !"air.arg_type_name", !"uint"}}
!6 = !{{{}, !"air.arg_type_name", !"float4"}}
"#,if stage=="fragment"{"!\"air.render_target\", i32 0, i32 0"}else{"!\"air.position\""}));
 let(_,m)=check(r);assert_eq!(m["visible_tables"][0]["metal_index"],7);
 }
}
#[test]fn null_default_is_zero(){
 let(s,_)=check(req(2));let w:Vec<_>=s.chunks_exact(4).map(|c|u32::from_le_bytes(c.try_into().unwrap())).collect();
 let mut constants=std::collections::BTreeSet::new();let mut phis=vec![];let mut p=5;
 while p<w.len(){let n=(w[p]>>16)as usize;let op=w[p]&65535;let a=&w[p+1..p+n];if op==43&&a.len()==3&&a[2]==0{constants.insert(a[1]);}if op==245{phis.push(a.to_vec());}p+=n;}
 assert!(phis.iter().any(|a|a[2..].chunks_exact(2).any(|pair|constants.contains(&pair[0]))),"null/invalid dispatcher arm must merge a constant zero");
}
#[test]fn c_abi_errors_zero_outputs(){unsafe{
 let mut b=1usize as *mut u8;let mut m=b;let mut nb=1;let mut nm=1;let mut err=[0i8;100];
 let rc=n48xlate::n48x_translate_vft_v1(std::ptr::null(),0,&mut b,&mut nb,&mut m,&mut nm,err.as_mut_ptr(),err.len());assert_eq!(rc,3);assert!(b.is_null()&&m.is_null()&&nb==0&&nm==0);
 let bad=b"{}";let rc=n48xlate::n48x_translate_vft_v1(bad.as_ptr(),bad.len(),&mut b,&mut nb,&mut m,&mut nm,err.as_mut_ptr(),err.len());assert_eq!(rc,1);assert!(b.is_null()&&m.is_null()&&nb==0&&nm==0);
}}
#[test]fn candidate_calls_linked_private_helper(){
 let mut r=req(1);
 r["deps"][0]["ll"]=json!(r#"
define i32 @f0(i32 %x) {
entry:
 %y = call i32 @helper.MTL_VISIBLE_FN_REF(i32 %x, i32 3)
 ret i32 %y
}
declare i32 @helper.MTL_VISIBLE_FN_REF(i32, i32) section "air.externally_defined"
!air.visible_function_references = !{!0}
!0 = !{!"air.visible_function_reference", ptr @helper.MTL_VISIBLE_FN_REF, !"helper"}
"#);
 r["deps"].as_array_mut().unwrap().push(json!({"symbol":"helper","ll":"define i32 @helper(i32 %x, i32 %y) {\nentry:\n %z = add i32 %x, %y\n ret i32 %z\n}\n"}));
 check(r);
}
#[test]fn sample_count_is_request_scoped(){
 let mut r=req(1);
 r["ll"]=json!(ENTRY.replace("  %v = call i32 %fp(i32 7)","  %samples = call i32 @air.get_num_samples.i32(i32 0)\n  %v = call i32 %fp(i32 %samples)"));
 r["ll"]=json!(r["ll"].as_str().unwrap().replace("define void @main", "define <4 x float> @main")
  .replace("  store i32 %v, ptr addrspace(1) %out\n  ret void", "  %f = uitofp i32 %v to float\n  %color = insertelement <4 x float> zeroinitializer, float %f, i32 0\n  ret <4 x float> %color")
  .replace("!air.kernel", "!air.fragment").replace("!1 = !{}", "!1 = !{!6}")
  + "\ndeclare i32 @air.get_num_samples.i32(i32)\n!6 = !{!\"air.render_target\", i32 0, i32 0, !\"air.arg_type_name\", !\"float4\"}\n");
 r["raster_samples"]=json!(4);let(a,_)=check(r.clone());r["raster_samples"]=json!(2);let(b,_)=check(r.clone());assert_ne!(a,b);
 r["raster_samples"]=json!(4);let(c,_)=check(r);assert_eq!(a,c);
}
