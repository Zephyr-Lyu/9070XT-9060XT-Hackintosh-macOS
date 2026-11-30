// SPDX-License-Identifier: LGPL-3.0-or-later
//! CPU-only tests of the bridge retry and the actual descriptor used by OpSampledImage.
use metal2vulkan::passes::TransformOptions;
use std::path::Path;

const SINGLE: &str = include_str!("fixtures/argbuf_sampler.ll");

// AIR may omit member reflection. The complete-metadata fixture above already translated
// before this change; dropping metadata here represents the refused handle-loading path.
fn single_without_field_metadata() -> String {
    SINGLE.replace(", !\"air.struct_type_info\", !4", "")
}

fn array_source(metal_array: bool, selector: &str) -> String {
    let element = if metal_array { "%Array" } else { "[3 x %Sampler]" };
    let path = if metal_array { format!("i32 1, i32 0, i32 {selector}, i32 0") }
        else { format!("i32 1, i32 {selector}, i32 0") };
    let source = SINGLE.replace("%Args = type { i64, %Sampler }",
        &format!("%Args = type {{ i64, {element} }}\n%Array = type {{ [3 x %Sampler] }}"))
        .replace("i64 0, i32 1, i32 0", &format!("i64 0, {path}"))
        .replace("!\"air.buffer_size\", i32 16", "!\"air.buffer_size\", i32 32");
    if metal_array {
        source.replace("i32 8, i32 8, i32 0, !\"sampler\"", "i32 8, i32 24, i32 0, !\"array<sampler, 3>\"")
            .replace("i32 7, i32 1, !\"air.arg_type_name\", !\"sampler\"",
                "i32 7, i32 3, !\"air.arg_type_name\", !\"array<sampler, 3>\"")
    } else {
        source.replace("i32 8, i32 8, i32 0, !\"sampler\"", "i32 8, i32 8, i32 3, !\"sampler\"")
    }
}

fn compare_source(source: &str) -> String {
    source.replace("texture2d<float, sample>", "depth2d<float, sample>")
        .replace("@air.sample_texture_2d.v4f32", "@air.sample_compare_depth_2d.f32")
        .replace("{ <4 x float>, i8 }", "{ float, i8 }")
        .replace("ptr addrspace(2) %smp, <2 x float> zeroinitializer",
            "ptr addrspace(2) %smp, i32 0, <2 x float> zeroinitializer, float 5.000000e-01")
        .replace("ptr addrspace(2), <2 x float>, i1", "ptr addrspace(2), i32, <2 x float>, float, i1")
        .replace("store <4 x float> %color", "store float %color")
}

fn translate(source: &str) -> String {
    let (bytes, _) = n48xlate::translate_bytes(source.as_bytes(), [64, 1, 1]).expect("bridge retry");
    validate_and_disassemble(&bytes)
}

fn validate_and_disassemble(bytes: &[u8]) -> String {
    static NEXT: std::sync::atomic::AtomicU64 = std::sync::atomic::AtomicU64::new(0);
    let dir = Path::new(env!("CARGO_MANIFEST_DIR")).join("../target/sampler-validation")
        .join(format!("{}-{}", std::process::id(), NEXT.fetch_add(1, std::sync::atomic::Ordering::Relaxed)));
    std::fs::create_dir_all(&dir).unwrap();
    metal2vulkan::tools::spirv_val_bytes(bytes, &dir).expect("real spirv-val");
    std::fs::remove_dir_all(&dir).unwrap();
    metal2vulkan::disassemble(bytes).unwrap()
}

fn first_pass(source: &str) -> Result<(Vec<u8>, n48xlate::Reflection), String> {
    let (san, layout) = metal2vulkan::tools::sanitize_ll_text_with_datalayout(source);
    let stage = n48xlate::detect_stage_text(&san)?;
    metal2vulkan::translate_sanitized_native_reflected_unvalidated(
        &san, stage, Path::new(""), TransformOptions {
            kernel_local_size: [64, 1, 1], vertex_amplification_count: 1,
            ..TransformOptions::default()
        }, layout.as_deref())
}

fn assert_first_pass_sampler_refusal(source: &str) {
    let error = first_pass(source).expect_err("must exercise the fallback, not a prior success");
    assert!(error.contains("sampler operand"), "{error}");
}

fn definition<'a>(asm: &'a str, id: &str) -> Vec<&'a str> {
    asm.lines().map(|l| l.split_whitespace().collect::<Vec<_>>())
        .find(|w| w.first() == Some(&id) && w.get(1) == Some(&"=")).unwrap()
}

fn assert_heap_sampler(asm: &str) -> &str {
    let sampled = asm.lines().find(|l| l.contains("= OpSampledImage ")).unwrap();
    let sampler = sampled.split_whitespace().nth(5).unwrap();
    let load = definition(asm, sampler);
    assert_eq!(load[2], "OpLoad");
    let chain = definition(asm, load[4]);
    assert_eq!(chain[2], "OpAccessChain");
    let heap = chain[4];
    assert!(asm.contains(&format!("OpDecorate {heap} DescriptorSet 2\n")), "{asm}");
    assert!(asm.contains(&format!("OpDecorate {heap} Binding 1\n")), "{asm}");
    let slot = definition(asm, chain[5]);
    assert_eq!(slot[2], "OpBitwiseAnd");
    assert_eq!(definition(asm, slot[5]).last(), Some(&"2047"));
    let low = definition(asm, slot[4]);
    assert_eq!(low[2], "OpLoad", "slot must come from buffer memory");
    let low_type = definition(asm, low[3]);
    assert_eq!(&low_type[2..], &["OpTypeInt", "32", "0"]);
    assert!(asm.contains("OpTypeRuntimeArray"));
    assert!(asm.contains("OpCapability RuntimeDescriptorArray"));
    assert!(asm.contains("OpCapability SampledImageArrayNonUniformIndexing"));
    assert!(asm.contains(&format!("OpDecorate {sampler} NonUniform")));
    low[4]
}

// Evaluate only the small integer address expression of these fixtures. Unrecognized
// instructions fail rather than silently accepting a changed load source.
fn evaluate_index(asm: &str, id: &str, invocation_index: u64) -> u64 {
    let instruction = definition(asm, id);
    let operand = |n| evaluate_index(asm, instruction[n], invocation_index);
    match instruction[2] {
        "OpConstant" => instruction[4].parse().unwrap(),
        "OpConstantNull" => 0,
        "OpIAdd" => operand(4) + operand(5),
        "OpIMul" => operand(4) * operand(5),
        "OpUDiv" => operand(4) / operand(5),
        "OpShiftRightLogical" => operand(4) >> operand(5),
        "OpShiftLeftLogical" => operand(4) << operand(5),
        "OpUConvert" | "OpSConvert" | "OpBitcast" | "OpCopyObject" => operand(4),
        "OpLoad" => {
            assert!(asm.contains(&format!("OpDecorate {} BuiltIn LocalInvocationIndex\n", instruction[4])),
                "unexpected address input: {instruction:?}");
            invocation_index
        }
        _ => panic!("unexpected address expression: {instruction:?}"),
    }
}

fn assert_selected_low_word(asm: &str, selector: &str) {
    let address = definition(asm, assert_heap_sampler(asm));
    assert!(matches!(address[2], "OpAccessChain" | "OpInBoundsAccessChain"));
    assert_eq!(address.len(), 7, "raw buffer member and word index: {address:?}");
    let buffer = address[4];
    assert!(asm.contains(&format!("OpDecorate {buffer} DescriptorSet 0\n")));
    assert!(asm.contains(&format!("OpDecorate {buffer} Binding 5\n")));
    let variable = definition(asm, buffer);
    let pointer_type = definition(asm, variable[3]);
    let block = definition(asm, pointer_type[4]);
    assert_eq!(block[2], "OpTypeStruct");
    let array = definition(asm, block[3]);
    assert_eq!(array[2], "OpTypeRuntimeArray");
    assert!(asm.contains(&format!("OpDecorate {} ArrayStride 4\n", array[0])));
    assert_eq!(evaluate_index(asm, address[5], 0), 0);
    for invocation_index in [0, 1, 2] {
        let selected: u64 = if selector == "%index" { invocation_index } else { selector.parse().unwrap() };
        assert_eq!(4 * evaluate_index(asm, address[6], invocation_index), 8 + 8 * selected,
            "must load the low word at byte 8 + 8 * selected element, not its high word");
    }
}

#[test]
fn refused_sampler_retries_to_set_two_binding_one_low_word_mask() {
    let source = single_without_field_metadata();
    assert_first_pass_sampler_refusal(&source);
    assert_selected_low_word(&translate(&source), "0");
}

#[test]
fn c_and_metal_sampler_arrays_load_selected_handle_from_buffer() {
    for metal_array in [false, true] {
        for selector in ["0", "2", "%index"] {
            let source = array_source(metal_array, selector);
            assert_first_pass_sampler_refusal(&source);
            assert_selected_low_word(&translate(&source), selector);
        }
    }
}

#[test]
fn heap_comparison_sampler_uses_hardware_dref_and_runtime_compare_state() {
    for source in [single_without_field_metadata(), array_source(false, "2"), array_source(true, "%index")] {
        let source = compare_source(&source);
        assert_first_pass_sampler_refusal(&source);
        let asm = translate(&source);
        assert_heap_sampler(&asm);
        assert!(asm.contains("OpImageSampleDrefExplicitLod"), "{asm}");
        assert!(!asm.contains("OpFOrdGreaterThanEqual") && !asm.contains("OpFOrdLessThanEqual"));
    }
}

#[test]
fn already_translatable_embedded_and_constexpr_samplers_keep_exact_bytes() {
    for source in [SINGLE, compare_source(SINGLE).as_str(),
        include_str!("../../tests/fixtures/gl/global_sampler_table_constant_index.ll"),
        include_str!("../../tests/fixtures/gl/global_sampler_table_dynamic_index.ll")] {
        let (bytes, reflection) = first_pass(source).expect("legacy first pass");
        let json: serde_json::Value = serde_json::from_str(&serde_json::to_string(&reflection).unwrap()).unwrap();
        let (bytes, patched) = n48xlate::patch_storage_formats(&bytes, &json);
        let meta = n48xlate::trim_meta(&json, patched);
        assert_eq!(n48xlate::translate_bytes(source.as_bytes(), [64, 1, 1]).unwrap(), (bytes.clone(), meta));
        let asm = validate_and_disassemble(&bytes);
        assert!(!asm.contains("DescriptorSet 2"), "legacy samplers do not move to the heap");
        if source == SINGLE {
            let sampler = asm.lines().find(|l| l.contains("= OpSampledImage ")).unwrap()
                .split_whitespace().nth(5).unwrap();
            let load = definition(&asm, sampler);
            assert_eq!(load[2], "OpLoad");
            assert_eq!(definition(&asm, load[4])[2], "OpVariable");
            assert!(asm.contains(&format!("OpDecorate {} DescriptorSet 0\n", load[4])));
            assert!(asm.contains(&format!("OpDecorate {} Binding 160\n", load[4])));
        } else if source.contains("@__air_sampler_state") {
            assert!(reflection.bindings.iter().any(|b| b.static_sampler.is_some()));
        }
    }
}

#[test]
fn linked_c_entry_retries_after_resolving_authored_dependencies() {
    let source = array_source(false, "%index")
        .replace("entry:\n", "entry:\n  %selected = call i32 @index.MTL_VISIBLE_FN_REF(i32 %index)\n")
        .replace("i32 %index, i32 0", "i32 %selected, i32 0")
        + "\ndeclare i32 @index.MTL_VISIBLE_FN_REF(i32) section \"air.externally_defined\"\n\
           !air.visible_function_references = !{!30}\n\
           !30 = !{!\"air.visible_function_reference\", ptr @index.MTL_VISIBLE_FN_REF, !\"index\"}\n";
    let dependency = "define i32 @index(i32 %x) {\nentry:\n  ret i32 %x\n}\n";
    let symbol = b"index";
    let dep = n48xlate::N48xDep { symbol: symbol.as_ptr(), symbol_len: symbol.len(),
        ll: dependency.as_ptr(), ll_len: dependency.len() };
    let (mut spv, mut meta) = (std::ptr::null_mut(), std::ptr::null_mut());
    let (mut spv_len, mut meta_len) = (0, 0);
    let mut error = [0 as std::os::raw::c_char; 4096];
    let rc = unsafe { n48xlate::n48x_translate_linked(source.as_ptr(), source.len(),
        std::ptr::null(), &dep, 1, &mut spv, &mut spv_len, &mut meta, &mut meta_len,
        error.as_mut_ptr(), error.len()) };
    assert_eq!(rc, 0, "{}", unsafe { std::ffi::CStr::from_ptr(error.as_ptr()) }.to_string_lossy());
    let (bytes, metadata) = unsafe {
        let result = (std::slice::from_raw_parts(spv, spv_len).to_vec(),
            std::slice::from_raw_parts(meta, meta_len).to_vec());
        n48xlate::n48x_free(spv, spv_len);
        n48xlate::n48x_free(meta, meta_len);
        result
    };
    assert_heap_sampler(&validate_and_disassemble(&bytes));
    let json: serde_json::Value = serde_json::from_slice(&metadata).unwrap();
    assert!(json["runtime_sampler_specializations"].as_array().unwrap().is_empty());
}

#[test]
fn retry_scope_restores_after_nested_calls_and_panic() {
    // A first-pass fixture with typed buffer construction detects a leaked RAW_BUFFERS_FIRST.
    let source = include_str!("../../validation/fixtures/public/kernel_nested_loop_constant_weight_walk.ll");
    let before = n48xlate::translate_bytes(source.as_bytes(), [64, 1, 1]).unwrap();
    let sampler_before = n48xlate::translate_bytes(SINGLE.as_bytes(), [64, 1, 1]).unwrap();
    let panic = std::panic::catch_unwind(|| metal2vulkan::with_argument_buffer_samplers(|| {
        metal2vulkan::with_argument_buffer_samplers(|| ());
        assert_heap_sampler(&translate(SINGLE));
        panic!("unwind the retry scope");
    }));
    assert!(panic.is_err());
    let after = n48xlate::translate_bytes(source.as_bytes(), [64, 1, 1]).unwrap();
    assert_eq!(before, after);
    assert_eq!(sampler_before, n48xlate::translate_bytes(SINGLE.as_bytes(), [64, 1, 1]).unwrap());
}

#[test]
fn failed_retry_preserves_the_original_diagnostic() {
    let source = include_str!("../../tests/fixtures/app_shapes/fnptr1.ll");
    let original = first_pass(source).expect_err("unsupported dynamic function pointer");
    assert_eq!(n48xlate::translate_bytes(source.as_bytes(), [64, 1, 1]).unwrap_err(), original);
}
