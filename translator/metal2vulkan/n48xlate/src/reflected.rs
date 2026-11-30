// SPDX-License-Identifier: LGPL-3.0-or-later
//! Opt-in complete reflection. Keep legacy serialization and SPIR-V patching in `lib.rs`.

use super::{
    finish, put_err, translate_text_full, N48xDep, MAX_DEPS, MAX_LL_BYTES, RC_BAD_ARGS,
    RC_REFUSED,
};
use std::os::raw::{c_char, c_int};
use std::panic::{catch_unwind, AssertUnwindSafe};

/// Translate AIR text with complete reflection, schema 1.
///
/// The signature, ownership, local-size default and return codes match `n48x_translate`.
/// JSON is `{ "schema_version": 1, "uses_device_addresses": bool, "reflection": ... }`.
/// `reflection` is the entire translator `ShaderReflection`, with its own `reflection_version`.
/// Objects have lexicographically ordered keys; arrays retain translator order. The returned
/// SPIR-V includes the same storage-format patch as `n48x_translate`, byte for byte.
/// The complete reflection retains the native core's format facts; it is not rewritten by that patch.
///
/// # Safety
/// All pointers must be valid for their stated lengths; output pointers must be writable and
/// nonoverlapping. Release each successful output once with `n48x_free(pointer, length)`.
#[no_mangle]
pub unsafe extern "C" fn n48x_translate_reflected_v1(
    ll: *const u8,
    ll_len: usize,
    local_xyz: *const u32,
    spv: *mut *mut u8,
    spv_len: *mut usize,
    meta: *mut *mut u8,
    meta_len: *mut usize,
    err: *mut c_char,
    err_len: usize,
) -> c_int {
    translate(
        Input { ll, ll_len, local_xyz, deps: None },
        Output { spv, spv_len, meta, meta_len, err, err_len },
    )
}

/// [`n48x_translate_reflected_v1`] with authored direct visible-function dependencies.
///
/// Dependency resolution and limits match `n48x_translate_linked`. This does not add runtime
/// function-table population or specialization options to the bridge.
///
/// # Safety
/// As for [`n48x_translate_reflected_v1`], plus `deps` must be valid for `ndeps` entries and each
/// dependency's pointers must be valid for its stated lengths. NULL `deps` is allowed for zero.
#[no_mangle]
pub unsafe extern "C" fn n48x_translate_linked_reflected_v1(
    ll: *const u8,
    ll_len: usize,
    local_xyz: *const u32,
    deps: *const N48xDep,
    ndeps: usize,
    spv: *mut *mut u8,
    spv_len: *mut usize,
    meta: *mut *mut u8,
    meta_len: *mut usize,
    err: *mut c_char,
    err_len: usize,
) -> c_int {
    translate(
        Input { ll, ll_len, local_xyz, deps: Some((deps, ndeps)) },
        Output { spv, spv_len, meta, meta_len, err, err_len },
    )
}

struct Input {
    ll: *const u8,
    ll_len: usize,
    local_xyz: *const u32,
    deps: Option<(*const N48xDep, usize)>,
}

struct Output {
    spv: *mut *mut u8,
    spv_len: *mut usize,
    meta: *mut *mut u8,
    meta_len: *mut usize,
    err: *mut c_char,
    err_len: usize,
}

unsafe fn translate(input: Input, output: Output) -> c_int {
    let Output { spv, spv_len, meta, meta_len, err, err_len } = output;
    if !spv.is_null() {
        *spv = std::ptr::null_mut();
    }
    if !spv_len.is_null() {
        *spv_len = 0;
    }
    if !meta.is_null() {
        *meta = std::ptr::null_mut();
    }
    if !meta_len.is_null() {
        *meta_len = 0;
    }
    if !err.is_null() && err_len > 0 {
        *err = 0;
    }
    if spv.is_null() || spv_len.is_null() || meta.is_null() || meta_len.is_null() {
        put_err(err, err_len, "bad arguments");
        return RC_BAD_ARGS;
    }
    // Include dependency parsing/allocations, serialization and ownership transfer in the guard.
    // Pointer validity is necessarily the caller's responsibility, as for the legacy ABI.
    let outcome = catch_unwind(AssertUnwindSafe(|| match translate_input(input) {
        Ok((s, m)) => {
            // Exact allocation layouts are required by the existing n48x_free(ptr, len).
            // Convert both before publishing either, so a caught allocation panic leaks neither.
            let s = s.into_boxed_slice();
            let m = m.into_boxed_slice();
            *spv_len = s.len();
            *meta_len = m.len();
            *spv = Box::into_raw(s) as *mut u8;
            *meta = Box::into_raw(m) as *mut u8;
            super::RC_OK
        }
        Err((code, message)) => {
            put_err(err, err_len, &message);
            code
        }
    }));
    match outcome {
        Ok(code) => code,
        Err(panic) => finish(Err(panic), spv, spv_len, meta, meta_len, err, err_len),
    }
}

type TranslationResult = Result<(Vec<u8>, Vec<u8>), (c_int, String)>;

unsafe fn translate_input(input: Input) -> TranslationResult {
    let bad = |message: &str| (RC_BAD_ARGS, message.to_string());
    let refused = |message| (RC_REFUSED, message);
    if input.ll.is_null() || input.ll_len == 0 || input.ll_len > MAX_LL_BYTES {
        return Err(bad("bad arguments"));
    }
    let local = if input.local_xyz.is_null() {
        [64, 1, 1]
    } else {
        let xyz = std::slice::from_raw_parts(input.local_xyz, 3);
        if xyz.contains(&0) {
            return Err(bad("bad arguments: --local has a zero dimension"));
        }
        [xyz[0], xyz[1], xyz[2]]
    };
    let mut dependencies = Vec::new();
    if let Some((deps, ndeps)) = input.deps {
        if ndeps > MAX_DEPS || (ndeps != 0 && deps.is_null()) {
            return Err(bad("bad arguments"));
        }
        let mut total = input.ll_len;
        for i in 0..ndeps {
            let dep = &*deps.add(i);
            if dep.symbol.is_null() || dep.symbol_len == 0 || dep.ll.is_null() || dep.ll_len == 0 {
                return Err(bad("bad arguments: empty dependency"));
            }
            total = total.saturating_add(dep.ll_len);
            if total > MAX_LL_BYTES {
                return Err(bad("bad arguments: dependencies too large"));
            }
            let symbol = std::str::from_utf8(std::slice::from_raw_parts(dep.symbol, dep.symbol_len))
                .map_err(|_| bad("bad arguments: dependency symbol is not UTF-8"))?;
            let text = std::str::from_utf8(std::slice::from_raw_parts(dep.ll, dep.ll_len))
                .map_err(|error| {
                    refused(format!("linked dependency {symbol:?}: LLVM text is not UTF-8: {error}"))
                })?;
            dependencies.push((symbol, text));
        }
    }
    let bytes = std::slice::from_raw_parts(input.ll, input.ll_len);
    #[cfg(feature = "test-hooks")]
    if bytes.starts_with(b";N48X-TEST-PANIC") {
        panic!("n48x test hook panic");
    }
    let text = std::str::from_utf8(bytes)
        .map_err(|error| refused(format!("LLVM text is not UTF-8: {error}")))?;
    let deps = input.deps.map(|_| dependencies.as_slice());
    let (spv, reflection, _) = translate_text_full(text, local, deps).map_err(refused)?;
    let uses_device_addresses = uses_device_addresses(&spv).map_err(refused)?;
    let mut envelope = serde_json::json!({
        "schema_version": 1,
        "uses_device_addresses": uses_device_addresses,
        "reflection": reflection,
    });
    envelope.sort_all_objects();
    let metadata = serde_json::to_vec(&envelope)
        .map_err(|error| refused(format!("meta: {error}")))?;
    Ok((spv, metadata))
}

/// The final module's addressing model, not an AIR-text prediction or table-presence heuristic.
/// REFLECTION.md describes PhysicalStorageBuffer64 as the device-address lowering indicator.
fn uses_device_addresses(spv: &[u8]) -> Result<bool, String> {
    if spv.len() < 20 || spv.len() % 4 != 0 {
        return Err("bad SPIR-V word stream".to_string());
    }
    let word = |index: usize| {
        let offset = index * 4;
        u32::from_le_bytes([spv[offset], spv[offset + 1], spv[offset + 2], spv[offset + 3]])
    };
    let mut at = 5;
    let mut model = None;
    while at < spv.len() / 4 {
        let instruction = word(at);
        let count = (instruction >> 16) as usize;
        if count == 0 || count > spv.len() / 4 - at {
            return Err("bad SPIR-V instruction length".to_string());
        }
        // SPIR-V OpMemoryModel = 14; AddressingModel::PhysicalStorageBuffer64 = 5348.
        if instruction & 0xffff == 14 {
            if count != 3 || model.is_some() {
                return Err("bad SPIR-V memory model".to_string());
            }
            model = Some(word(at + 1) == 5348);
        }
        at += count;
    }
    model.ok_or_else(|| "missing SPIR-V memory model".to_string())
}
