// SPDX-License-Identifier: LGPL-3.0-or-later
//! The opt-in bridge must carry the reflection of the SPIR-V it actually returns.
//! All translations are CPU-only. Selected contract outputs use the configured spirv-val.

use metal2vulkan::passes::TransformOptions;
use metal2vulkan::tools::sanitize_ll_text_with_datalayout;
use n48xlate::{
    n48x_free, n48x_translate_linked_reflected_v1, n48x_translate_reflected_v1, N48xDep,
    RC_BAD_ARGS, RC_OK, RC_REFUSED,
};
use serde_json::Value;
use std::os::raw::c_char;
use std::path::Path;

const WRAPPED_TESTS: &str = include_str!("../../tests/argument_buffer_wrapped_resource.rs");
const HANDLE_TESTS: &str = include_str!("../../tests/reflection_sizes_argument_buffer_handles.rs");
const UNIQUE_TESTS: &str = include_str!("../../tests/reflection_describes_each_resource_once.rs");
const COVERAGE_TESTS: &str = include_str!("../../tests/reflection_covers_declared_bindings.rs");

/// Borrow the repository's literal fixture, so its owner remains the product regression test.
/// Do not include the Rust test module itself: those tests invoke external validation tools.
fn fixture<'a>(source: &'a str, name: &str) -> &'a str {
    let marker = format!("const {name}: &str = r#\"");
    source
        .split_once(&marker)
        .unwrap_or_else(|| panic!("missing repository fixture {name}"))
        .1
        .split_once("\"#;")
        .expect("raw fixture terminator")
        .0
}

struct Output {
    rc: i32,
    error: String,
    spv: Vec<u8>,
    meta: Vec<u8>,
}

fn call(
    f: impl FnOnce(*mut *mut u8, *mut usize, *mut *mut u8, *mut usize, *mut c_char, usize) -> i32,
) -> Output {
    // Nonzero sentinels also prove failures clear every output slot.
    let mut spv = std::ptr::NonNull::<u8>::dangling().as_ptr();
    let mut meta = std::ptr::NonNull::<u8>::dangling().as_ptr();
    let (mut spv_len, mut meta_len) = (99usize, 99usize);
    let mut error = [0 as c_char; 512];
    let rc = f(
        &mut spv,
        &mut spv_len,
        &mut meta,
        &mut meta_len,
        error.as_mut_ptr(),
        error.len(),
    );
    let message = unsafe { std::ffi::CStr::from_ptr(error.as_ptr()) }
        .to_string_lossy()
        .into_owned();
    let (s, m) = if rc == RC_OK {
        assert!(!spv.is_null() && !meta.is_null());
        assert!(spv_len >= 20 && meta_len > 0);
        unsafe {
            let s = std::slice::from_raw_parts(spv, spv_len).to_vec();
            let m = std::slice::from_raw_parts(meta, meta_len).to_vec();
            n48x_free(spv, spv_len);
            n48x_free(meta, meta_len);
            (s, m)
        }
    } else {
        assert!(spv.is_null() && meta.is_null());
        assert_eq!((spv_len, meta_len), (0, 0));
        (Vec::new(), Vec::new())
    };
    Output { rc, error: message, spv: s, meta: m }
}

fn plain(bytes: &[u8], local: Option<[u32; 3]>) -> Output {
    call(|s, sl, m, ml, e, el| unsafe {
        n48x_translate_reflected_v1(
            bytes.as_ptr(),
            bytes.len(),
            local.as_ref().map_or(std::ptr::null(), |l| l.as_ptr()),
            s,
            sl,
            m,
            ml,
            e,
            el,
        )
    })
}

fn linked(bytes: &[u8], dependencies: &[N48xDep]) -> Output {
    call(|s, sl, m, ml, e, el| unsafe {
        n48x_translate_linked_reflected_v1(
            bytes.as_ptr(),
            bytes.len(),
            std::ptr::null(),
            dependencies.as_ptr(),
            dependencies.len(),
            s,
            sl,
            m,
            ml,
            e,
            el,
        )
    })
}

fn native(source: &str, local: [u32; 3]) -> (Vec<u8>, Value) {
    let (sanitized, datalayout) = sanitize_ll_text_with_datalayout(source);
    let stage = n48xlate::detect_stage_text(&sanitized).unwrap();
    let options = TransformOptions {
        kernel_local_size: local,
        vertex_amplification_count: 1,
        ..TransformOptions::default()
    };
    let (spv, reflection) = metal2vulkan::translate_sanitized_native_reflected_unvalidated(
        &sanitized,
        stage,
        Path::new(""),
        options,
        datalayout.as_deref(),
    )
    .expect("repository fixture translates directly");
    // Match serde's text representation of f32 fields without widening through to_value.
    let reflection = serde_json::from_str(&serde_json::to_string(&reflection).unwrap()).unwrap();
    let (spv, _) = n48xlate::patch_storage_formats(&spv, &reflection);
    (spv, reflection)
}

fn physical_addressing(spv: &[u8]) -> bool {
    let words: Vec<u32> = spv
        .chunks_exact(4)
        .map(|w| u32::from_le_bytes(w.try_into().unwrap()))
        .collect();
    let mut cursor = 5;
    while cursor < words.len() {
        let count = (words[cursor] >> 16) as usize;
        assert!(count > 0 && cursor + count <= words.len());
        if words[cursor] & 0xffff == 14 {
            assert_eq!(count, 3);
            return words[cursor + 1] == 5348;
        }
        cursor += count;
    }
    panic!("no SPIR-V memory model");
}

fn compare(source: &str, local: [u32; 3]) -> Value {
    let (expected_spv, expected_reflection) = native(source, local);
    let actual = plain(source.as_bytes(), Some(local));
    assert_eq!(actual.rc, RC_OK, "{}", actual.error);
    assert_eq!(actual.spv, expected_spv, "reflected ABI returns identically patched SPIR-V");
    assert_eq!(actual.spv, n48xlate::translate_bytes(source.as_bytes(), local).unwrap().0);
    let envelope: Value = serde_json::from_slice(&actual.meta).expect("metadata JSON");
    assert_eq!(envelope["schema_version"], 1);
    assert_eq!(envelope["reflection"]["reflection_version"], 56);
    assert_eq!(envelope["reflection"], expected_reflection, "no reflection fields lost");
    assert_eq!(envelope["uses_device_addresses"], physical_addressing(&expected_spv));
    assert_eq!(actual.meta, serde_json::to_vec(&envelope).unwrap(), "canonical key order");
    let repeated = plain(source.as_bytes(), Some(local));
    assert_eq!(repeated.rc, RC_OK, "{}", repeated.error);
    assert_eq!(actual.meta, repeated.meta, "deterministic metadata bytes");
    assert_eq!(actual.spv, repeated.spv, "deterministic SPIR-V bytes");
    validate(&actual.spv);
    envelope["reflection"].clone()
}

fn validate(bytes: &[u8]) {
    static NEXT: std::sync::atomic::AtomicU64 = std::sync::atomic::AtomicU64::new(0);
    let directory = Path::new(env!("CARGO_MANIFEST_DIR")).join("../target/reflected-validation")
        .join(format!("{}-{}", std::process::id(), NEXT.fetch_add(1, std::sync::atomic::Ordering::Relaxed)));
    metal2vulkan::tools::spirv_val_bytes(bytes, &directory).expect("configured spirv-val");
    std::fs::remove_dir_all(directory).unwrap();
}

fn bindings(reflection: &Value, kind: &str) -> Vec<Value> {
    reflection["bindings"]
        .as_array()
        .unwrap()
        .iter()
        .filter(|binding| binding["kind"] == kind)
        .cloned()
        .collect()
}

#[test]
fn wrapped_and_array_textures_keep_descriptor_and_owner_coordinates() {
    for name in ["FLAT", "WRAPPED", "WRAPPED_SAMPLE", "WRAPPED_1D", "FLAT_C_ARRAY"] {
        let reflection = compare(fixture(WRAPPED_TESTS, name), [8, 4, 1]);
        let textures = bindings(&reflection, "EmbeddedArgBufferTexture");
        assert_eq!(textures.len(), 1, "{name}");
        let texture = &textures[0];
        assert!(texture["descriptor"]["set"].is_u64());
        assert!(texture["descriptor"]["binding"].is_u64());
        assert_eq!(texture["descriptor"]["count"], if name == "FLAT_C_ARRAY" { 32 } else { 1 });
        assert!(texture["metal_index"].is_u64());
        assert!(!texture["access"].is_null());
        assert!(!texture["texture_shape"]["dimension"].is_null());
        let owner = &texture["embedded_source"];
        for key in [
            "buffer_param_index",
            "buffer_index",
            "field_offset",
            "field_ordinal",
            "argument_index",
        ] {
            assert!(owner[key].is_u64(), "{name}: missing {key}");
        }
        // Native reflection currently omits recursively wrapped textures from its shared field
        // list even though embedded_source identifies them. The whole-value comparison above
        // proves that the bridge preserves both native results; it must not fabricate a census.
        if matches!(name, "FLAT" | "FLAT_C_ARRAY") {
            assert!(
                reflection["argument_buffer_fields"].as_array().unwrap().contains(owner),
                "{name}: texture owner {owner} differs from fields {}",
                reflection["argument_buffer_fields"]
            );
        }
        if name == "WRAPPED" {
            assert_eq!(owner["argument_index"], 10);
        }
    }
}

#[test]
fn nested_buffers_and_inline_layouts_survive_the_bridge() {
    for (tests, name) in [
        (HANDLE_TESTS, "ARGUMENT_BUFFER_OF_HANDLES"),
        (HANDLE_TESTS, "ARGUMENT_BUFFER_WITH_NESTED_STRUCT"),
        (UNIQUE_TESTS, "FRAGMENT_ARGUMENT_BUFFER"),
    ] {
        let reflection = compare(fixture(tests, name), [64, 1, 1]);
        assert!(reflection["argument_buffer_fields"]
            .as_array()
            .unwrap()
            .iter()
            .any(|field| field["resource_buffer_index"].is_u64()));
        let buffers = bindings(&reflection, "EmbeddedArgBufferBuffer");
        assert!(!buffers.is_empty(), "{name}");
        for buffer in buffers {
            assert!(buffer["descriptor"].is_null());
            assert!(buffer["embedded_source"]["resource_buffer_index"].is_u64());
        }
        assert!(bindings(&reflection, "Buffer").iter().any(|b| b["type_layout"].is_object()));
    }
}

#[test]
fn static_samplers_keep_the_complete_translator_state() {
    let reflection = compare(fixture(COVERAGE_TESTS, "CONSTEXPR_SAMPLERS"), [64, 1, 1]);
    let samplers = bindings(&reflection, "StaticSampler");
    assert_eq!(samplers.len(), 2);
    assert!(samplers.iter().all(|sampler| sampler["static_sampler"].is_object()));
}

#[test]
fn device_address_indicator_follows_the_returned_memory_model() {
    let source = fixture(include_str!("../../tests/deterministic_output.rs"), "DEVICE_ADDRESS_KERNEL");
    let reflection = compare(source, [64, 1, 1]);
    assert!(!bindings(&reflection, "BufferAddressTable").is_empty());
    let actual = plain(source.as_bytes(), None);
    assert_eq!(actual.rc, RC_OK, "{}", actual.error);
    let envelope: Value = serde_json::from_slice(&actual.meta).unwrap();
    assert_eq!(envelope["uses_device_addresses"], true);
}

// Existing VFT corpus inputs query table contents and need a populated LinkedFunctionTable,
// which neither C ABI accepts. This minimal fixture follows their AIR metadata convention and
// tests the descriptor-free table inventory without inventing runtime population semantics.
const UNUSED_TABLES: &str = r#"
define void @tables(ptr addrspace(1) %visible, ptr addrspace(1) %intersection) {
entry:
  ret void
}
!air.kernel = !{!0}
!0 = !{ptr @tables, !1, !2}
!1 = !{}
!2 = !{!3, !4}
!3 = !{i32 0, !"air.visible_function_table", !"air.location_index", i32 7, i32 1, !"air.read", !"air.arg_type_name", !"visible_function_table"}
!4 = !{i32 1, !"air.intersection_function_table", !"air.location_index", i32 9, i32 1, !"air.read", !"air.arg_type_name", !"intersection_function_table"}
"#;

#[test]
fn function_table_entries_remain_descriptor_free() {
    let reflection = compare(UNUSED_TABLES, [64, 1, 1]);
    for (kind, index) in [("VisibleFunctionTable", 7), ("IntersectionFunctionTable", 9)] {
        let tables = bindings(&reflection, kind);
        assert_eq!(tables.len(), 1);
        assert_eq!(tables[0]["metal_index"], index);
        assert!(tables[0]["descriptor"].is_null());
    }
}

#[test]
fn linked_entry_preserves_reflection_of_the_resolved_module() {
    let entry = fixture(include_str!("linked.rs"), "ENTRY");
    let symbol = "add_one";
    let dependency = "define i32 @add_one(i32 %x) {\nentry:\n  %y = add i32 %x, 1\n  ret i32 %y\n}\n";
    let dependencies = [N48xDep {
        symbol: symbol.as_ptr(),
        symbol_len: symbol.len(),
        ll: dependency.as_ptr(),
        ll_len: dependency.len(),
    }];
    let actual = linked(entry.as_bytes(), &dependencies);
    assert_eq!(actual.rc, RC_OK, "{}", actual.error);
    let legacy = call(|s, sl, m, ml, e, el| unsafe {
        n48xlate::n48x_translate_linked(
            entry.as_ptr(), entry.len(), std::ptr::null(),
            dependencies.as_ptr(), dependencies.len(), s, sl, m, ml, e, el,
        )
    });
    assert_eq!(legacy.rc, RC_OK, "{}", legacy.error);
    assert_eq!(actual.spv, legacy.spv, "both linked C entries return identical bytes");
    let (sanitized, _) = sanitize_ll_text_with_datalayout(entry);
    let linkage = n48xlate::linkage_for(&sanitized, &[(symbol, dependency)]).unwrap();
    let resolved = metal2vulkan::specialize_linked_module(
        &sanitized,
        n48xlate::detect_stage_text(&sanitized).unwrap(),
        &linkage,
    )
    .unwrap();
    let (spv, reflection) = native(&resolved, [64, 1, 1]);
    assert_eq!(actual.spv, spv);
    let envelope: Value = serde_json::from_slice(&actual.meta).unwrap();
    assert_eq!(envelope["reflection"], reflection);
    let missing = linked(entry.as_bytes(), &[]);
    assert_eq!(missing.rc, RC_REFUSED);
    assert!(missing.error.contains("add_one"));

    let source = fixture(WRAPPED_TESTS, "FLAT");
    let ordinary = plain(source.as_bytes(), None);
    let empty_linkage = linked(source.as_bytes(), &[]);
    assert_eq!(ordinary.rc, RC_OK, "{}", ordinary.error);
    assert_eq!(empty_linkage.rc, RC_OK, "{}", empty_linkage.error);
    assert_eq!((ordinary.spv, ordinary.meta), (empty_linkage.spv, empty_linkage.meta));
}

#[test]
fn invalid_input_has_bounded_errors_and_clears_all_outputs() {
    assert_eq!(plain(b"", None).rc, RC_BAD_ARGS);
    assert_eq!(plain(b"x", Some([0, 1, 1])).rc, RC_BAD_ARGS);
    assert_eq!(plain(b"not LLVM", None).rc, RC_REFUSED);
    assert_eq!(plain(&[0xff], None).rc, RC_REFUSED);
    let invalid = N48xDep {
        symbol: std::ptr::null(),
        symbol_len: 0,
        ll: std::ptr::null(),
        ll_len: 0,
    };
    assert_eq!(linked(UNUSED_TABLES.as_bytes(), &[invalid]).rc, RC_BAD_ARGS);
    let missing = call(|s, sl, m, ml, e, el| unsafe {
        n48x_translate_reflected_v1(std::ptr::null(), 8, std::ptr::null(), s, sl, m, ml, e, el)
    });
    assert_eq!(missing.rc, RC_BAD_ARGS);
    let mut error = [42 as c_char; 1];
    let result = call(|s, sl, m, ml, _, _| unsafe {
        n48x_translate_reflected_v1(
            b"x".as_ptr(),
            1,
            std::ptr::null(),
            s,
            sl,
            m,
            ml,
            error.as_mut_ptr(),
            1,
        )
    });
    assert_eq!(result.rc, RC_REFUSED);
    assert_eq!(error[0], 0);
}

#[cfg(feature = "test-hooks")]
#[test]
fn reflected_entrypoints_contain_panics_and_remain_usable() {
    for output in [plain(b";N48X-TEST-PANIC\n", None), linked(b";N48X-TEST-PANIC\n", &[])] {
        assert_eq!(output.rc, n48xlate::RC_PANIC);
        assert!(output.error.starts_with("panic:"));
    }
    assert_eq!(plain(UNUSED_TABLES.as_bytes(), None).rc, RC_OK);
}

#[test]
fn reflected_spirv_matches_legacy_over_every_original_fixture() {
    std::thread::Builder::new().stack_size(64 * 1024 * 1024).spawn(|| {
        let root = Path::new(env!("CARGO_MANIFEST_DIR")).parent().unwrap();
        let (mut compared, mut refused, mut physical) = (0, 0, 0);
        for path in include_str!("support/prechange_fixtures.txt").lines() {
            let source = std::fs::read(root.join(path)).unwrap();
            for local in [[64, 1, 1], [8, 2, 1]] {
                let legacy = n48xlate::translate_bytes(&source, local);
                let reflected = plain(&source, Some(local));
                match legacy {
                    Ok((spv, _)) => {
                        assert_eq!(reflected.rc, RC_OK, "{path}: {}", reflected.error);
                        assert_eq!(reflected.spv, spv, "{path} @ {local:?}");
                        let envelope: Value = serde_json::from_slice(&reflected.meta).unwrap();
                        assert_eq!(envelope["schema_version"], 1);
                        assert_eq!(envelope["reflection"]["reflection_version"], 56);
                        assert_eq!(envelope["uses_device_addresses"], physical_addressing(&spv));
                        physical += usize::from(physical_addressing(&spv));
                        compared += 1;
                    }
                    Err(error) => {
                        assert_eq!(reflected.rc, RC_REFUSED, "{path}: {}", reflected.error);
                        assert_eq!(reflected.error, error, "{path}");
                        refused += 1;
                    }
                }
            }
        }
        assert_eq!(compared + refused, 134);
        eprintln!("v56 reflected fixture comparison: {compared} successful byte-identical SPIR-V, {refused} matching refusals, {physical} physical-addressing outputs");
        assert!(compared >= 116);
    }).unwrap().join().unwrap();
}

#[test]
fn storage_patch_is_shared_while_full_native_format_facts_are_preserved() {
    let source = fixture(WRAPPED_TESTS, "FLAT");
    let (san, layout) = sanitize_ll_text_with_datalayout(source);
    let (unpatched, reflection) = metal2vulkan::translate_sanitized_native_reflected_unvalidated(
        &san, n48xlate::detect_stage_text(&san).unwrap(), Path::new(""),
        TransformOptions { vertex_amplification_count: 1, ..TransformOptions::default() },
        layout.as_deref(),
    ).unwrap();
    let reflection: Value = serde_json::from_str(&serde_json::to_string(&reflection).unwrap()).unwrap();
    let (patched, count) = n48xlate::patch_storage_formats(&unpatched, &reflection);
    assert!(count > 0, "must cover the path the task-4 reflected bridge omitted");
    assert_ne!(patched, unpatched);
    let reflected = plain(source.as_bytes(), None);
    assert_eq!(reflected.rc, RC_OK, "{}", reflected.error);
    assert_eq!(reflected.spv, patched);
    assert_eq!(reflected.spv, n48xlate::translate_bytes(source.as_bytes(), [64, 1, 1]).unwrap().0);
    let envelope: Value = serde_json::from_slice(&reflected.meta).unwrap();
    assert_eq!(envelope["reflection"], reflection);
    validate(&reflected.spv);
}

#[test]
fn sampler_array_retry_keeps_available_fields_without_inventing_member_metadata() {
    let single = include_str!("fixtures/argbuf_sampler.ll");
    let array = single
        .replace("%Args = type { i64, %Sampler }", "%Args = type { i64, [3 x %Sampler] }")
        .replace("i64 0, i32 1, i32 0", "i64 0, i32 1, i32 %index, i32 0")
        .replace("!\"air.buffer_size\", i32 16", "!\"air.buffer_size\", i32 32")
        .replace("i32 8, i32 8, i32 0, !\"sampler\"", "i32 8, i32 8, i32 3, !\"sampler\"");
    let first = plain(single.as_bytes(), None);
    assert_eq!(first.rc, RC_OK, "{}", first.error);
    let first: Value = serde_json::from_slice(&first.meta).unwrap();
    let single_sampler = bindings(&first["reflection"], "EmbeddedArgBufferSampler");
    assert_eq!(single_sampler.len(), 1);
    assert_eq!(single_sampler[0]["embedded_source"]["argument_index"], 7);

    let result = plain(array.as_bytes(), None);
    assert_eq!(result.rc, RC_OK, "{}", result.error);
    assert_eq!(result.spv, n48xlate::translate_bytes(array.as_bytes(), [64, 1, 1]).unwrap().0);
    validate(&result.spv);
    let envelope: Value = serde_json::from_slice(&result.meta).unwrap();
    let reflection = &envelope["reflection"];
    // v56's generic field inventory expands sampler handles but has no sampler-array binding
    // record or per-member names/types. Preserve that real limitation instead of synthesizing it.
    assert!(bindings(reflection, "EmbeddedArgBufferSampler").is_empty());
    let fields = reflection["argument_buffer_fields"].as_array().unwrap();
    assert_eq!(fields.len(), 3);
    for (index, field) in fields.iter().enumerate() {
        assert_eq!(field["buffer_index"], 5);
        assert_eq!(field["field_ordinal"], 1);
        assert_eq!(field["field_offset"], 8 + index * 8);
        assert_eq!(field["argument_index"], 7 + index);
        assert!(field.get("name").is_none() && field.get("type").is_none());
    }
    let buffer = bindings(reflection, "Buffer").into_iter()
        .find(|b| b["metal_index"] == 5).unwrap();
    let members = buffer["type_layout"]["Struct"].as_array().unwrap();
    assert_eq!(members[1]["offset"], 8);
    assert_eq!(members[1]["ty"]["Array"]["len"], 3);
    assert_eq!(members[1]["ty"]["Array"]["elem"]["Scalar"], "ULong");
    assert!(members[1].get("name").is_none());
    let linked = linked(array.as_bytes(), &[]);
    assert_eq!(linked.rc, RC_OK, "{}", linked.error);
    assert_eq!((result.spv, result.meta), (linked.spv, linked.meta));
}

#[test]
fn reflected_linked_arguments_enforce_existing_limits_before_reading_payloads() {
    let bad_count = call(|s, sl, m, ml, e, el| unsafe {
        n48x_translate_linked_reflected_v1(
            b"x".as_ptr(), 1, std::ptr::null(), std::ptr::null(), n48xlate::MAX_DEPS + 1,
            s, sl, m, ml, e, el,
        )
    });
    assert_eq!(bad_count.rc, RC_BAD_ARGS);
    let null_deps = call(|s, sl, m, ml, e, el| unsafe {
        n48x_translate_linked_reflected_v1(
            b"x".as_ptr(), 1, std::ptr::null(), std::ptr::null(), 1, s, sl, m, ml, e, el,
        )
    });
    assert_eq!(null_deps.rc, RC_BAD_ARGS);
    let too_large = call(|s, sl, m, ml, e, el| unsafe {
        n48x_translate_reflected_v1(
            b"x".as_ptr(), n48xlate::MAX_LL_BYTES + 1, std::ptr::null(), s, sl, m, ml, e, el,
        )
    });
    assert_eq!(too_large.rc, RC_BAD_ARGS);
    let invalid_symbol = N48xDep {
        symbol: b"\xff".as_ptr(), symbol_len: 1, ll: b"x".as_ptr(), ll_len: 1,
    };
    assert_eq!(linked(UNUSED_TABLES.as_bytes(), &[invalid_symbol]).rc, RC_BAD_ARGS);
    let invalid_text = N48xDep {
        symbol: b"f".as_ptr(), symbol_len: 1, ll: b"\xff".as_ptr(), ll_len: 1,
    };
    assert_eq!(linked(UNUSED_TABLES.as_bytes(), &[invalid_text]).rc, RC_REFUSED);
    let oversized_dep = N48xDep {
        symbol: b"f".as_ptr(), symbol_len: 1, ll: b"x".as_ptr(), ll_len: n48xlate::MAX_LL_BYTES,
    };
    assert_eq!(linked(UNUSED_TABLES.as_bytes(), &[oversized_dep]).rc, RC_BAD_ARGS);
}

