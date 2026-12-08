//! Captured MPS pipelines through the same public C entry point as the bundle.
use n48xlate::{n48x_translate_linked, n48x_free, N48xDep};
use std::{path::PathBuf, fs};

#[test]
#[ignore = "needs captured app pipelines that are not published"]
fn captured_linked_pipelines() {
    std::thread::Builder::new().stack_size(64*1024*1024).spawn(check).unwrap().join().unwrap();
}
fn check() {
    let root=PathBuf::from(env!("CARGO_MANIFEST_DIR")).join("../..");
    let mut entries=fs::read_dir(root.join("fixtures/ll")).unwrap().map(|e|e.unwrap().path())
        .filter(|p|p.to_string_lossy().contains(".kernel.entry.")).collect::<Vec<_>>();
    entries.sort(); assert_eq!(entries.len(),11);
    let baseline=std::env::var_os("X3_EXPECT_BASELINE").is_some();
    fs::create_dir_all(root.join("build/x3")).unwrap();
    let mut failures=vec![];
    for entry in entries {
        let filename=entry.file_name().unwrap().to_str().unwrap();
        let key=filename.split('.').next().unwrap();
        let ll=fs::read_to_string(&entry).unwrap();
        let mut paths=fs::read_dir(entry.parent().unwrap()).unwrap().map(|e|e.unwrap().path())
            .filter(|p|p.file_name().unwrap().to_str().unwrap().starts_with(&format!("{key}.kernel.dep"))).collect::<Vec<_>>();
        paths.sort_by_key(|p|p.file_name().unwrap().to_str().unwrap().split(".dep").nth(1).unwrap().split('.').next().unwrap().parse::<usize>().unwrap());
        let deps=paths.iter().map(|p| (p.file_name().unwrap().to_str().unwrap().splitn(4,'.').nth(3).unwrap().trim_end_matches(".ll").to_string(),fs::read_to_string(p).unwrap())).collect::<Vec<_>>();
        let ds=deps.iter().map(|(s,t)|N48xDep {symbol:s.as_ptr(),symbol_len:s.len(),ll:t.as_ptr(),ll_len:t.len()}).collect::<Vec<_>>();
        let mut spv=std::ptr::null_mut(); let mut meta=std::ptr::null_mut(); let mut ns=0; let mut nm=0;
        let mut err=vec![0i8;65536];
        let rc=unsafe {n48x_translate_linked(ll.as_ptr(),ll.len(),[64,1,1].as_ptr(),ds.as_ptr(),ds.len(),&mut spv,&mut ns,&mut meta,&mut nm,err.as_mut_ptr(),err.len())};
        let error=unsafe {std::ffi::CStr::from_ptr(err.as_ptr())}.to_str().unwrap();
        eprintln!("{key}: rc={rc} {error}");
        if rc==0 {
            let bytes=unsafe {std::slice::from_raw_parts(spv,ns)};
            fs::write(root.join(format!("build/x3/{key}.spvasm")),metal2vulkan::disassemble(bytes).unwrap()).unwrap();
            let dir=root.join("m2v-nmcore/target/x3-validation").join(key);
            let valid=metal2vulkan::tools::spirv_val_bytes(bytes,&dir);
            unsafe {n48x_free(spv,ns);n48x_free(meta,nm);}
            if let Err(e)=valid {failures.push(format!("{key}: {e}"));}
            if baseline {failures.push(format!("unexpected baseline success: {key}"));}
        } else {
            assert!(spv.is_null() && meta.is_null() && ns==0 && nm==0);
            if baseline {
                assert_eq!(rc,1);
                assert!(error.contains("cannot reinterpret load"));
                assert!(fs::read_to_string(root.join(format!("fixtures/fail/{key}.fail"))).unwrap().contains(error));
            } else {failures.push(format!("{key}: {error}"));}
        }
        if std::env::var_os("X3_INSPECT_RETRY").is_some() {
            let (san,layout)=metal2vulkan::tools::sanitize_ll_text_with_datalayout(&ll);
            let d=deps.iter().map(|(s,t)|(s.as_str(),t.as_str())).collect::<Vec<_>>();
            let linkage=n48xlate::linkage_for(&san,&d).unwrap();
            let linked=metal2vulkan::specialize_linked_module(&san,metal2vulkan::passes::Stage::Kernel,&linkage).unwrap();
            let retry=metal2vulkan::inline_and_forward_object_fields(&linked).unwrap_or(linked.clone());
            if let Some(closed)=metal2vulkan::inline_and_forward_closed_object_fields(&linked) {
                fs::write(root.join(format!("build/x3/{key}.closed.ll")),&closed).unwrap();
            }
            fs::write(root.join(format!("build/x3/{key}.linked.ll")),&linked).unwrap();
            fs::write(root.join(format!("build/x3/{key}.retry.ll")),&retry).unwrap();
            let out=metal2vulkan::with_argument_buffer_samplers(|| metal2vulkan::translate_sanitized_native_reflected_unvalidated(&retry,metal2vulkan::passes::Stage::Kernel,std::path::Path::new(""),metal2vulkan::passes::TransformOptions{kernel_local_size:[64,1,1],vertex_amplification_count:1,..Default::default()},layout.as_deref()));
            eprintln!("{key} RETRY: {:?}",out.as_ref().map(|_|"OK"));
            if let Ok((spv,_))=out {
                fs::write(root.join(format!("build/x3/{key}.retry.spvasm")),metal2vulkan::disassemble(&spv).unwrap()).unwrap();
            }
        }
    }
    assert!(failures.is_empty(),"{}",failures.join("\n"));
}
