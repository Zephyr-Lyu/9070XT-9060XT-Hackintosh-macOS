//! Creation-time callable translation. Existing exports are unchanged.
use super::*;
pub fn package(request: &[u8]) -> Result<(Vec<u8>,Vec<u8>),String> {
    let r:Value=serde_json::from_slice(request).map_err(|e|e.to_string())?;
    if r["version"]!=1 {return Err("binary103: version".into());}
    let ll=r["ll"].as_str().ok_or("binary103: ll")?;
    let symbol=r["symbol"].as_str().ok_or("binary103: symbol")?;
    let (san,_)=sanitize_ll_text_with_datalayout(ll);
    let source=metal2vulkan::native::binary103::validation_source(&san,symbol)?;
    let result=translate_text(&source,[1,1,1])?;
    // Binary creation promises a compile verdict now, including full SPIR-V
    // validation. Reuse the existing validator and its unique scratch cleanup.
    metal2vulkan::tools::spirv_val_bytes(&result.0,&std::env::temp_dir())?;
    Ok(result)
}
/// Same ownership and pointer contract as n48x_translate_vft_v1.
#[no_mangle]
pub unsafe extern "C" fn n48x_binary_m103_v1(request:*const u8,length:usize,blob:*mut *mut u8,blob_len:*mut usize,meta:*mut *mut u8,meta_len:*mut usize,err:*mut c_char,err_len:usize)->c_int {
    if !err.is_null()&&err_len>0{*err=0;}
    if !blob.is_null(){*blob=std::ptr::null_mut();}if !blob_len.is_null(){*blob_len=0;}if !meta.is_null(){*meta=std::ptr::null_mut();}if !meta_len.is_null(){*meta_len=0;}
    if request.is_null()||length==0||length>MAX_LL_BYTES||blob.is_null()||blob_len.is_null()||meta.is_null()||meta_len.is_null(){put_err(err,err_len,"binary103: bad arguments");return RC_BAD_ARGS;}
    finish(catch_unwind(AssertUnwindSafe(||package(std::slice::from_raw_parts(request,length)))),blob,blob_len,meta,meta_len,err,err_len)
}
#[cfg(test)] mod tests {
    use super::*;
    #[test] fn translates_callable_and_rejects_bad_body() {
        let ll="define i32 @plus(i32 %x) {\nentry:\n %y = add i32 %x, 10\n ret i32 %y\n}\n";
        let request=serde_json::json!({"version":1,"ll":ll,"symbol":"plus"});
        let (spv,_)=package(&serde_json::to_vec(&request).unwrap()).unwrap();assert_eq!(&spv[..4],&[3,2,35,7]);
        let bad=ll.replace("add i32 %x, 10","call i32 @unknown(i32 %x)");
        assert!(package(&serde_json::to_vec(&serde_json::json!({"version":1,"ll":bad,"symbol":"plus"})).unwrap()).is_err());
    }
}

#[cfg(test)] mod signature_tests {
    use super::*;
    fn compile(ll:&str) -> Result<(Vec<u8>,Vec<u8>),String> {package(&serde_json::to_vec(&serde_json::json!({"version":1,"ll":ll,"symbol":"f"})).unwrap())}
    #[test] fn aggregate_input() {compile("define i32 @f({ i32, i32 } %x) {\nentry:\n %a = extractvalue { i32, i32 } %x, 0\n %b = extractvalue { i32, i32 } %x, 1\n %sum = add i32 %a, %b\n ret i32 %sum\n}\n").unwrap();}
    #[test] fn byval_input() {compile("%Pair = type { i32, i32 }\ndefine i32 @f(ptr byval(%Pair) %x) {\nentry:\n %p = getelementptr %Pair, ptr %x, i32 0, i32 1\n %v = load i32, ptr %p, align 4\n ret i32 %v\n}\n").unwrap();}
    #[test] fn device_pointer_input() {compile("define i32 @f(ptr addrspace(1) %x) {\nentry:\n %v = load i32, ptr addrspace(1) %x, align 4\n ret i32 %v\n}\n").unwrap();}
    #[test] fn private_pointer_still_refused() {assert!(compile("define i32 @f(ptr %x) {\nentry:\n %v = load i32, ptr %x, align 4\n ret i32 %v\n}\n").unwrap_err().contains("requires a caller"));}
}
