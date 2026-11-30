//! Optional ABI-2 export; no existing translation entry point calls it.
use super::*;
/// Lower an already translated ThreadsDynamic module to the GPU-record ABI.
/// Output belongs to n48x_free. Caller supplies the metadata's push offset.
/// # Safety
/// All non-null pointers must describe the supplied readable/writable spans.
#[no_mangle]
pub unsafe extern "C" fn n48x_dispatch_record_m101_v1(input:*const u8,len:usize,offset:u32,out:*mut *mut u8,out_len:*mut usize,error:*mut c_char,error_len:usize)->c_int {
    if out.is_null() || out_len.is_null(){return RC_BAD_ARGS;}
    *out=std::ptr::null_mut();*out_len=0;if !error.is_null() && error_len>0 {*error=0;}
    if input.is_null() || len==0 || len>MAX_LL_BYTES{return RC_BAD_ARGS;}
    match catch_unwind(AssertUnwindSafe(||metal2vulkan::dispatch101::lower_dispatch_record(std::slice::from_raw_parts(input,len),offset))) {
        Ok(Ok(bytes))=>{let mut b=bytes.into_boxed_slice();*out=b.as_mut_ptr();*out_len=b.len();std::mem::forget(b);RC_OK},
        result=>{let (message,rc)=match result {Ok(Err(e))=>(e,RC_REFUSED),_=>("M101 lowering panic".into(),RC_PANIC)};if !error.is_null() && error_len>0 {let n=message.len().min(error_len-1);std::ptr::copy_nonoverlapping(message.as_ptr(),error.cast(),n);*error.add(n)=0;}rc}
    }
}
