use n48xlate::{translate_text,n48x_dispatch_record_m101_v1,n48x_free};
const SOURCE:&str=r#"
target triple = "spirv-unknown-vulkan1.2"
define void @k(ptr addrspace(1) %out, <3 x i32> %grid, <3 x i32> %tid) {
entry:
 %x = extractelement <3 x i32> %grid, i64 0
 %t = extractelement <3 x i32> %tid, i64 0
 %condition = icmp eq i32 %t, 0
 %v = select i1 %condition, i32 %t, i32 %x
 store i32 %v, ptr addrspace(1) %out
 ret void
}
!air.kernel = !{!0}
!0 = !{ptr @k, !1, !2}
!1 = !{}
!2 = !{!3, !4, !5}
!3 = !{i32 0, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.write", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"uint", !"air.arg_name", !"out"}
!4 = !{i32 1, !"air.threads_per_grid", !"air.arg_type_name", !"uint3", !"air.arg_name", !"grid"}
!5 = !{i32 2, !"air.thread_position_in_grid", !"air.arg_type_name", !"uint3", !"air.arg_name", !"tid"}
"#;
#[test]
fn opt_in_physical_record_validates_and_leaves_default_translation_unchanged() {
 let original=translate_text(SOURCE,[16,1,1]).unwrap();
 let new=metal2vulkan::dispatch101::lower_dispatch_record(&original.0,0).unwrap();
 assert_ne!(original.0,new);assert_eq!(original,translate_text(SOURCE,[16,1,1]).unwrap());
 let tmp=std::env::temp_dir().join("m101-rust-record");std::fs::create_dir_all(&tmp).unwrap();
 metal2vulkan::tools::spirv_val_bytes(&new,&tmp).expect("GPU record SPIR-V validation");
 assert!(metal2vulkan::dispatch101::lower_dispatch_record(&original.0,2).is_err());
}
#[test]
fn abi_owned_buffer_and_bad_input() {unsafe {
 let (bytes,_)=translate_text(SOURCE,[16,1,1]).unwrap();let mut out=std::ptr::null_mut();let mut n=0;let mut err=[0i8;1024];
 assert_eq!(n48x_dispatch_record_m101_v1(bytes.as_ptr(),bytes.len(),0,&mut out,&mut n,err.as_mut_ptr(),err.len()),0);
 assert!(!out.is_null()&&n>20);n48x_free(out,n);
 assert_eq!(n48x_dispatch_record_m101_v1(std::ptr::null(),0,0,&mut out,&mut n,err.as_mut_ptr(),err.len()),3);assert!(out.is_null()&&n==0);
 assert_ne!(n48x_dispatch_record_m101_v1(b"bad".as_ptr(),3,0,&mut out,&mut n,err.as_mut_ptr(),err.len()),0);
}}

#[test]
fn nonzero_push_offset_and_barrier_are_preserved() {
 let source=SOURCE.replace(" store i32 %v", " call void @air.wg.barrier(i32 0, i32 1)\n store i32 %v")+"\ndeclare void @air.wg.barrier(i32, i32)\n";
 let tmp=std::env::temp_dir().join("m101-rust-offset");std::fs::create_dir_all(&tmp).unwrap();
 let options=metal2vulkan::passes::TransformOptions {kernel_dispatch:Some(metal2vulkan::reflect::KernelDispatch::ThreadsDynamic{offset:16}),..Default::default()};
 let original=metal2vulkan::translate_sanitized_native_with_options(&source,metal2vulkan::passes::Stage::Kernel,&tmp,options).unwrap();
 let result=metal2vulkan::dispatch101::lower_dispatch_record(&original,16).unwrap();
 metal2vulkan::tools::spirv_val_bytes(&result,&tmp).unwrap();
 fn opcodes(bytes:&[u8])->Vec<u32>{let words:Vec<_>=bytes.chunks_exact(4).map(|b|u32::from_le_bytes(b.try_into().unwrap())).collect();let mut out=Vec::new();let mut i=5;while i<words.len(){out.push(words[i]&65535);i+=(words[i]>>16) as usize;}out}
 let old=opcodes(&original);let new=opcodes(&result);
 assert_eq!(old.iter().filter(|&&op|op==224).count(),1); // OpControlBarrier
 assert_eq!(new.iter().filter(|&&op|op==224).count(),1);
 assert_eq!(old.iter().filter(|&&op|op==250).count(),new.iter().filter(|&&op|op==250).count()); // no extra control flow
}
