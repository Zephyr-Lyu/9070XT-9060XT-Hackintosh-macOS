// SPDX-License-Identifier: LGPL-3.0-or-later
//! n48xlate: the Navi48 in-process shader translator.
//!
//! One C-ABI entry point turns the text form of an Apple AIR module (already disassembled by the
//! caller with the operating system's own LLVM) into Vulkan SPIR-V plus the trimmed reflection the
//! Navi48 Metal bundle reads. It is the in-process equivalent of the daemon's pipeline
//! (`n48-llvm-dis`, `metal2vulkan --emit-meta [--local NAME=X,Y,Z]`, `patch_storage_formats`, `trim`),
//! minus every file and every process: a sandboxed application cannot start `spirv-val` or write a
//! scratch directory, and this code never tries to.
//!
//! The external `spirv-val` gate is skipped (see `metal2vulkan::Validation`). The daemon already runs
//! with an always-pass validator on the machine this serves, so the bytes are unchanged; the two
//! structural rejects that follow the validator still run.
//!
//! Every exported function is wrapped in `catch_unwind` and returns a code, never unwinds across the
//! C boundary. Return codes of `n48x_translate`: 0 ok, 1 refused (the translator said no), 2 panic
//! caught, 3 bad arguments.

use metal2vulkan::passes::{Stage, TransformOptions};
use metal2vulkan::reflect::ShaderReflection;
use metal2vulkan::tools::sanitize_ll_text_with_datalayout;
use serde_json::Value;
use std::os::raw::{c_char, c_int};
use std::panic::{catch_unwind, AssertUnwindSafe};
use std::path::Path;

pub mod vft;
pub use vft::n48x_translate_vft_v1;
mod tess;
pub use tess::n48x_translate_tess_v1;
mod mesh;
pub use mesh::n48x_translate_mesh_v1;
mod rt72;
mod motion262;
pub use rt72::n48x_translate_ray_v1;
mod reflected;
pub use reflected::{n48x_translate_linked_reflected_v1, n48x_translate_reflected_v1};

// roadmap-4k160 Metal 40: the raster sample count of the render pipeline being built, for modules that ask for it
// (air.get_num_samples). Set by the bundle's translator worker on ITS thread right before a translation (0 = unknown),
// the same per-thread way NullMoth's wrapper passes it (nvmtl_translate_set_raster_sample_count).
thread_local! { static RASTER_SAMPLES: std::cell::Cell<u32> = const { std::cell::Cell::new(0) }; }

/// Set (or with 0 clear) the raster sample count the next translations on this thread use.
#[no_mangle]
pub extern "C" fn n48x_set_raster_sample_count(n: u32) {
    RASTER_SAMPLES.with(|c| c.set(n));
}

/// Version of the C ABI below. The caller refuses a library whose version it does not know.
/// Version 2 adds `n48x_translate_linked` (direct visible-function references resolved to the exact authored
/// dependencies before translation); `n48x_translate` is unchanged.
/// The optional `*_reflected_v1` symbols add a separately versioned JSON envelope without changing
/// any existing C signature. M57 adds embedded_source to embedded bindings in the
/// trimmed JSON; callers that ignore additive keys keep working with ABI 2.
pub const ABI_VERSION: u32 = 2;
/// Largest LLVM text accepted (the caller caps it too).
pub const MAX_LL_BYTES: usize = 64 * 1024 * 1024;

pub const RC_OK: c_int = 0;
pub const RC_REFUSED: c_int = 1;
pub const RC_PANIC: c_int = 2;
pub const RC_BAD_ARGS: c_int = 3;

/// The ABI version.
#[no_mangle]
pub extern "C" fn n48x_abi_version() -> u32 {
    ABI_VERSION
}

/// Free a buffer returned through `n48x_translate`. `len` must be the length it reported.
///
/// # Safety
/// `ptr`/`len` must come from `n48x_translate` and be freed once.
#[no_mangle]
pub unsafe extern "C" fn n48x_free(ptr: *mut u8, len: usize) {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        if !ptr.is_null() {
            drop(Vec::from_raw_parts(ptr, len, len));
        }
    }));
}

/// Translate AIR text.
///
/// `ll`/`ll_len`: the module text as `llvm-dis` prints it. `local_xyz`: NULL, or three non-zero
/// `u32`s, the nominal kernel threadgroup size (the daemon's `--local NAME=X,Y,Z`). On success
/// `*spv`/`*spv_len` and `*meta`/`*meta_len` hold buffers to release with `n48x_free`. On a non-zero
/// return `err` (capacity `err_len`) holds a NUL-terminated message and the outputs are zeroed.
///
/// # Safety
/// All pointers must be valid for their stated lengths; the out pointers must be writable.
#[no_mangle]
pub unsafe extern "C" fn n48x_translate(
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
    if ll.is_null()
        || ll_len == 0
        || ll_len > MAX_LL_BYTES
        || spv.is_null()
        || spv_len.is_null()
        || meta.is_null()
        || meta_len.is_null()
    {
        put_err(err, err_len, "bad arguments");
        return RC_BAD_ARGS;
    }
    let local = if local_xyz.is_null() {
        [64u32, 1, 1]
    } else {
        let l = [*local_xyz, *local_xyz.add(1), *local_xyz.add(2)];
        if l.contains(&0) {
            put_err(err, err_len, "bad arguments: --local has a zero dimension");
            return RC_BAD_ARGS;
        }
        l
    };
    let bytes = std::slice::from_raw_parts(ll, ll_len);
    let outcome = catch_unwind(AssertUnwindSafe(|| translate_bytes(bytes, local)));
    finish(outcome, spv, spv_len, meta, meta_len, err, err_len)
}

/// One authored linked dependency: the logical Metal function name and the LLVM text of the AIR
/// module that defines it (as `llvm-dis` prints it; this library sanitises it).
#[repr(C)]
pub struct N48xDep {
    pub symbol: *const u8,
    pub symbol_len: usize,
    pub ll: *const u8,
    pub ll_len: usize,
}

/// Largest number of dependencies one call accepts, and the largest total LLVM text of the entry plus them.
pub const MAX_DEPS: usize = 256;

/// Translate AIR text whose direct visible-function references (`.MTL_VISIBLE_FN_REF`) are resolved
/// to the exact authored dependencies in `deps` first (the portable alternative to Metal's runtime
/// function linker; see `metal2vulkan::specialize_linked_module`). Everything else is as
/// `n48x_translate`. Each dependency is sanitised like the entry. Dependencies the entry does not
/// reach (transitively) are ignored, so a caller may pass every function the pipeline links; a
/// reference with no authored dependency is a refusal (code 1) naming it. An entry that references
/// nothing is translated exactly as `n48x_translate` would.
///
/// # Safety
/// All pointers must be valid for their stated lengths (`deps` for `ndeps` entries); the out pointers must be writable.
#[no_mangle]
pub unsafe extern "C" fn n48x_translate_linked(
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
    if ll.is_null()
        || ll_len == 0
        || ll_len > MAX_LL_BYTES
        || spv.is_null()
        || spv_len.is_null()
        || meta.is_null()
        || meta_len.is_null()
        || (ndeps > 0 && deps.is_null())
        || ndeps > MAX_DEPS
    {
        put_err(err, err_len, "bad arguments");
        return RC_BAD_ARGS;
    }
    let local = if local_xyz.is_null() {
        [64u32, 1, 1]
    } else {
        let l = [*local_xyz, *local_xyz.add(1), *local_xyz.add(2)];
        if l.contains(&0) {
            put_err(err, err_len, "bad arguments: --local has a zero dimension");
            return RC_BAD_ARGS;
        }
        l
    };
    let mut total = ll_len;
    let mut owned: Vec<(String, Vec<u8>)> = Vec::with_capacity(ndeps);
    for i in 0..ndeps {
        let d = &*deps.add(i);
        if d.symbol.is_null() || d.symbol_len == 0 || d.ll.is_null() || d.ll_len == 0 {
            put_err(err, err_len, "bad arguments: empty dependency");
            return RC_BAD_ARGS;
        }
        total = total.saturating_add(d.ll_len);
        if total > MAX_LL_BYTES {
            put_err(err, err_len, "bad arguments: dependencies too large");
            return RC_BAD_ARGS;
        }
        let sym = match std::str::from_utf8(std::slice::from_raw_parts(d.symbol, d.symbol_len)) {
            Ok(x) => x.to_string(),
            Err(_) => {
                put_err(err, err_len, "bad arguments: dependency symbol is not UTF-8");
                return RC_BAD_ARGS;
            }
        };
        owned.push((sym, std::slice::from_raw_parts(d.ll, d.ll_len).to_vec()));
    }
    let bytes = std::slice::from_raw_parts(ll, ll_len);
    let outcome = catch_unwind(AssertUnwindSafe(|| translate_bytes_linked(bytes, local, &owned)));
    finish(outcome, spv, spv_len, meta, meta_len, err, err_len)
}

#[allow(clippy::type_complexity)]
unsafe fn finish(
    outcome: std::thread::Result<Result<(Vec<u8>, Vec<u8>), String>>,
    spv: *mut *mut u8,
    spv_len: *mut usize,
    meta: *mut *mut u8,
    meta_len: *mut usize,
    err: *mut c_char,
    err_len: usize,
) -> c_int {
    match outcome {
        Ok(Ok((s, m))) => {
            let (sp, sl) = leak(s);
            let (mp, ml) = leak(m);
            *spv = sp;
            *spv_len = sl;
            *meta = mp;
            *meta_len = ml;
            RC_OK
        }
        Ok(Err(e)) => {
            put_err(err, err_len, &e);
            RC_REFUSED
        }
        Err(p) => {
            let why = if let Some(s) = p.downcast_ref::<&str>() {
                (*s).to_string()
            } else if let Some(s) = p.downcast_ref::<String>() {
                s.clone()
            } else {
                "unknown panic".to_string()
            };
            put_err(err, err_len, &format!("panic: {why}"));
            RC_PANIC
        }
    }
}

fn leak(mut v: Vec<u8>) -> (*mut u8, usize) {
    v.shrink_to_fit();
    let len = v.len();
    let ptr = v.as_mut_ptr();
    std::mem::forget(v);
    (ptr, len)
}

unsafe fn put_err(dst: *mut c_char, cap: usize, msg: &str) {
    if dst.is_null() || cap == 0 {
        return;
    }
    let n = msg.len().min(cap - 1);
    // Cut on a character boundary so the message stays valid UTF-8.
    let mut n = n;
    while n > 0 && !msg.is_char_boundary(n) {
        n -= 1;
    }
    std::ptr::copy_nonoverlapping(msg.as_ptr(), dst as *mut u8, n);
    *dst.add(n) = 0;
}

/// Pure (no unsafe, no C types) core: text in, SPIR-V and trimmed meta JSON out.
pub fn translate_bytes(ll: &[u8], local: [u32; 3]) -> Result<(Vec<u8>, Vec<u8>), String> {
    #[cfg(feature = "test-hooks")]
    {
        if ll.starts_with(b";N48X-TEST-PANIC") {
            panic!("n48x test hook panic");
        }
        if ll.starts_with(b";N48X-TEST-EXIT") {
            // A deliberate process exit mid-translation (crash-guard fixture).
            std::process::exit(77);
        }
    }
    let text = std::str::from_utf8(ll).map_err(|e| format!("LLVM text is not UTF-8: {e}"))?;
    translate_text(text, local)
}

/// [`translate_bytes`] with authored linked dependencies (`n48x_translate_linked`).
pub fn translate_bytes_linked(
    ll: &[u8],
    local: [u32; 3],
    deps: &[(String, Vec<u8>)],
) -> Result<(Vec<u8>, Vec<u8>), String> {
    #[cfg(feature = "test-hooks")]
    {
        if ll.starts_with(b";N48X-TEST-PANIC") {
            panic!("n48x test hook panic");
        }
    }
    let text = std::str::from_utf8(ll).map_err(|e| format!("LLVM text is not UTF-8: {e}"))?;
    let mut texts = Vec::with_capacity(deps.len());
    for (sym, bytes) in deps {
        let t = std::str::from_utf8(bytes)
            .map_err(|e| format!("linked dependency {sym:?}: LLVM text is not UTF-8: {e}"))?;
        texts.push((sym.as_str(), t));
    }
    translate_text_linked(text, local, &texts)
}

/// `stage` is read from the `!air.*` metadata lines exactly as `metal2vulkan::detect_stage` does.
pub fn detect_stage_text(san_ll: &str) -> Result<Stage, String> {
    if san_ll.contains("!air.vertex =") {
        Ok(Stage::Vertex)
    } else if san_ll.contains("!air.fragment =") {
        Ok(Stage::Fragment)
    } else if san_ll.contains("!air.kernel =") {
        Ok(Stage::Kernel)
    } else {
        Err("metal2vulkan: no !air.vertex/!air.fragment/!air.kernel stage metadata in module"
            .to_string())
    }
}

pub fn translate_text(ll_text: &str, local: [u32; 3]) -> Result<(Vec<u8>, Vec<u8>), String> {
    translate_text_with(ll_text, local, None)
}

/// The authored dependencies the entry reaches, transitively, each sanitised: the exact input of
/// `metal2vulkan::specialize_linked_module`. A symbol authored twice with different modules is an error;
/// a reference nobody authored is left for `specialize_linked_module` to refuse by name.
pub fn linkage_for(
    san_entry: &str,
    deps: &[(&str, &str)],
) -> Result<metal2vulkan::linked_functions::LinkedFunctionLinkage, String> {
    use metal2vulkan::linked_functions::{LinkedFunctionLinkage, LinkedFunctionReference};
    use std::collections::{BTreeMap, BTreeSet};
    let mut sanitized: BTreeMap<&str, String> = BTreeMap::new();
    for (sym, ll) in deps {
        let (s, _) = sanitize_ll_text_with_datalayout(ll);
        match sanitized.get(sym) {
            Some(prev) if *prev != s => {
                return Err(format!("linked function {sym:?} is authored twice with different modules"));
            }
            _ => {
                sanitized.insert(*sym, s);
            }
        }
    }
    let mut need: Vec<String> =
        metal2vulkan::linked_functions::visible_function_reference_symbols(san_entry)?;
    let mut done: BTreeSet<String> = BTreeSet::new();
    let mut linkage = LinkedFunctionLinkage::default();
    while let Some(sym) = need.pop() {
        if !done.insert(sym.clone()) {
            continue;
        }
        let Some(module) = sanitized.get(sym.as_str()) else {
            continue; // specialize_linked_module names it
        };
        need.extend(metal2vulkan::linked_functions::visible_function_reference_symbols(module)?);
        linkage.visible_references.push(LinkedFunctionReference {
            symbol: sym,
            module_ll: module.clone(),
        });
    }
    Ok(linkage)
}

/// [`translate_text`] with authored dependencies: (logical function name, LLVM text of its module).
pub fn translate_text_linked(
    ll_text: &str,
    local: [u32; 3],
    deps: &[(&str, &str)],
) -> Result<(Vec<u8>, Vec<u8>), String> {
    translate_text_with(ll_text, local, Some(deps))
}

/// `deps == None`: the unlinked path, exactly as before ABI 2 (an entry that names a visible function is refused by the translator). `Some`: the linked path.
fn translate_text_with(
    ll_text: &str,
    local: [u32; 3],
    deps: Option<&[(&str, &str)]>,
) -> Result<(Vec<u8>, Vec<u8>), String> {
    let (spv, reflection_json, patched) = translate_text_full(ll_text, local, deps)?;
    let meta = trim_meta(&reflection_json, patched);
    Ok((spv, meta))
}

/// Shared translation and storage-format patching for both C metadata formats. The reflection
/// remains the complete native v56 value; the legacy serializer only chooses which fields to emit.
fn translate_text_full(
    ll_text: &str,
    local: [u32; 3],
    deps: Option<&[(&str, &str)]>,
) -> Result<(Vec<u8>, Value, usize), String> {
    let (san_entry, datalayout) = sanitize_ll_text_with_datalayout(ll_text);
    let stage = detect_stage_text(&san_entry)?;
    let san_ll = match deps {
        None => san_entry,
        Some(deps) => {
            let linkage = linkage_for(&san_entry, deps)?;
            if !san_entry.contains(".MTL_VISIBLE_FN_REF")
                && !san_entry.contains("!air.visible_function_references")
                && linkage.is_empty()
            {
                san_entry // nothing to resolve: byte-identical to the unlinked path
            } else {
                metal2vulkan::specialize_linked_module(&san_entry, stage, &linkage)?
            }
        }
    };
    // The same options the command-line tool builds: only the nominal local size and the Metal
    // default vertex-amplification count of 1 are set.
    let options = TransformOptions {
        kernel_local_size: local,
        kernel_dispatch: None,
        raster_sample_count: Some(RASTER_SAMPLES.with(|c| c.get())).filter(|n| *n > 0),   // Metal 40
        vertex_amplification_count: 1,
        ..TransformOptions::default()
    };
    // Never used on the Skip path (it reaches only the scratch-file helpers, which never run).
    let tmp = Path::new("");
    // Keep the successful first attempt untouched. The NullMoth retry example enables sampler
    // handles only after a failure: enabling them initially changes some already-working shaders.
    let translate = |source: &str| {
        metal2vulkan::translate_sanitized_native_reflected_unvalidated(
            source, stage, tmp, options, datalayout.as_deref(),
        )
    };
    let (spv, reflection) = match translate(&san_ll) {
        Ok(result) => result,
        Err(original_error) => {
            let inlined = metal2vulkan::inline_and_forward_object_fields(&san_ll);
            match metal2vulkan::with_argument_buffer_samplers(|| {
                translate(inlined.as_deref().unwrap_or(&san_ll))
            }) {
                Ok(result) => result,
                Err(_) => {
                    // Static linkage can leave ordinary external helper definitions.
                    // Only after both historical paths fail, expose their local pointer
                    // fields to the same inlining/forwarding pass. Successful old paths
                    // never see this rewrite; all refusals retain the original diagnostic.
                    let closed = metal2vulkan::inline_and_forward_closed_object_fields(&san_ll);
                    match closed.and_then(|source| metal2vulkan::with_argument_buffer_samplers(|| {
                        translate(&source).ok()
                    })) {
                        Some(result) => result,
                        None => return Err(original_error),
                    }
                }
            }
        }
    };
    if spv.len() < 20 || spv[..4] != [0x03, 0x02, 0x23, 0x07] {
        return Err("bad SPIR-V magic".to_string());
    }
    // Text round trip, like the daemon's (the command-line tool writes the JSON, Python reads it):
    // `to_value` would widen `f32` fields to `f64` and print them with spurious digits.
    let reflection_text = serde_json::to_string(&reflection).map_err(|e| format!("meta: {e}"))?;
    let reflection_json: Value =
        serde_json::from_str(&reflection_text).map_err(|e| format!("meta: {e}"))?;
    let (spv, patched) = patch_storage_formats(&spv, &reflection_json);
    Ok((spv, reflection_json, patched))
}

/// Port of `patch_storage_formats` (pc-translate.py): the runtime format of a storage image is not
/// known from AIR, so declare the image `Unknown` and add the StorageImage{Read,Write}WithoutFormat
/// capabilities the module's accesses need. Returns the bytes and the number of image types patched.
/// Metal 211 (22 Nov 2026): in a kernel with a workgroup barrier, every storage buffer the kernel writes is decorated `Coherent`.
/// Metal kernels exchange DEVICE memory between the threads of a threadgroup across threadgroup_barrier (Geekbench 7's ORB
/// sort_keypoints bitonic-sorts in a device buffer; Apple GPUs keep that coherent). On RDNA a workgroup of more than 4 waves runs in
/// WGP mode on two CUs with separate L0 caches, and RADV does not invalidate L0 at a workgroup barrier of the GLSL450 memory model:
/// threads read stale elements (lol-test/bartest: 0 bad reads at <= 128 threads, thousands at 256+; kpsort 1116 of 1139 keypoints
/// out of place). `Coherent` makes those accesses bypass L0. Buffers the kernel only reads keep the cached path. A pointer whose root
/// cannot be followed (variable pointers) marks every storage buffer. Kill file /private/tmp/n48m-nocoherent.
pub fn patch_coherent_buffers(b: &[u8]) -> Vec<u8> {
    if b.len() % 4 != 0 || b.len() < 20 || std::path::Path::new("/private/tmp/n48m-nocoherent").exists() {
        return b.to_vec();
    }
    let w: Vec<u32> = b.chunks_exact(4).map(|c| u32::from_le_bytes([c[0], c[1], c[2], c[3]])).collect();
    use std::collections::{HashMap, HashSet};
    let mut consts: HashMap<u32, u32> = HashMap::new();
    let mut ptr_sc: HashMap<u32, u32> = HashMap::new();
    let mut svars: Vec<u32> = Vec::new();
    let mut root: HashMap<u32, u32> = HashMap::new(); // pointer id -> storage-buffer variable
    let mut written: HashSet<u32> = HashSet::new();
    let mut all = false;
    let mut barrier = false;
    let mut coherent: HashSet<u32> = HashSet::new();
    let mut set_of: HashMap<u32, u32> = HashMap::new();
    let mut binding_of: HashMap<u32, u32> = HashMap::new();
    let mut last_annot = 0usize;
    let mut p = 5usize;
    while p < w.len() {
        let wc = (w[p] >> 16) as usize;
        let op = w[p] & 0xffff;
        if wc == 0 || p + wc > w.len() {
            return b.to_vec();
        }
        let a = &w[p + 1..p + wc];
        match op {
            71 | 72 | 332 => last_annot = p + wc, // OpDecorate, OpMemberDecorate, OpDecorateId
            _ => {}
        }
        if op == 71 && a.len() >= 2 && a[1] == 23 {
            coherent.insert(a[0]);
        }
        if op == 71 && a.len() >= 3 && a[1] == 34 {
            set_of.insert(a[0], a[2]); // DescriptorSet
        }
        if op == 71 && a.len() >= 3 && a[1] == 33 {
            binding_of.insert(a[0], a[2]); // Binding
        }
        match op {
            43 if a.len() >= 3 => {
                consts.insert(a[1], a[2]);
            }
            32 if a.len() >= 2 => {
                ptr_sc.insert(a[0], a[1]);
            }
            59 if a.len() >= 3 && ptr_sc.get(&a[0]) == Some(&12) => {
                svars.push(a[1]);
                root.insert(a[1], a[1]);
            }
            // OpAccessChain, OpInBoundsAccessChain, OpPtrAccessChain, OpInBoundsPtrAccessChain: result <- base
            65 | 66 | 67 | 70 if a.len() >= 3 => {
                if let Some(r) = root.get(&a[2]).copied() {
                    root.insert(a[1], r);
                }
            }
            83 if a.len() >= 3 => {
                // OpCopyObject
                if let Some(r) = root.get(&a[2]).copied() {
                    root.insert(a[1], r);
                }
            }
            245 | 169 if a.len() >= 3 => {
                // OpPhi / OpSelect over storage pointers: follow conservatively
                if a[2..].iter().any(|x| root.contains_key(x)) {
                    all = true;
                }
            }
            62 if !a.is_empty() => {
                // OpStore pointer
                match root.get(&a[0]) {
                    Some(r) => {
                        written.insert(*r);
                    }
                    None => {}
                }
            }
            63 if !a.is_empty() => {
                // OpCopyMemory target
                if let Some(r) = root.get(&a[0]) {
                    written.insert(*r);
                }
            }
            227..=242 | 4606 if a.len() >= 3 => {
                // OpAtomic*: result type, result, pointer
                if let Some(r) = root.get(&a[2]) {
                    written.insert(*r);
                }
            }
            228 if !a.is_empty() => {
                // OpAtomicStore: pointer first
                if let Some(r) = root.get(&a[0]) {
                    written.insert(*r);
                }
            }
            224 if !a.is_empty() => {
                // OpControlBarrier: execution scope Workgroup (2)
                if consts.get(&a[0]) == Some(&2) {
                    barrier = true;
                }
            }
            _ => {}
        }
        p += wc;
    }
    if !barrier || svars.is_empty() || last_annot == 0 {
        return b.to_vec();
    }
    // Metal 212: the translator declares one variable per pointee type of a buffer (binding 0 as %16 for the loads and as %28 for
    // the stores in lol-test/bartest): a buffer is written when ANY of its variables is, and then every variable of that
    // (set, binding) is decorated. With only the stored-through variable decorated the loads stayed on the per-CU L0 (bartest:
    // exactly the threads whose partner sits on the other CU read the previous round, 182 / 148 / 296 of 256 / 512 / 1024).
    let key = |v: &u32| (set_of.get(v).copied(), binding_of.get(v).copied());
    let written_keys: HashSet<(Option<u32>, Option<u32>)> = written.iter().map(|v| key(v)).collect();
    let targets: Vec<u32> = svars
        .iter()
        .copied()
        .filter(|v| (all || written.contains(v) || written_keys.contains(&key(v))) && !coherent.contains(v))
        .collect();
    if targets.is_empty() {
        return b.to_vec();
    }
    let mut out: Vec<u32> = Vec::with_capacity(w.len() + targets.len() * 3);
    out.extend_from_slice(&w[..last_annot]);
    for v in targets {
        out.extend_from_slice(&[(3u32 << 16) | 71, v, 23]);
    }
    out.extend_from_slice(&w[last_annot..]);
    out.iter().flat_map(|x| x.to_le_bytes()).collect()
}

pub fn patch_storage_formats(b: &[u8], meta: &Value) -> (Vec<u8>, usize) {
    let coherent_owned = patch_coherent_buffers(b);   // Metal 211
    let b: &[u8] = &coherent_owned;
    if b.len() % 4 != 0 || b.len() < 20 {
        return (b.to_vec(), 0);
    }
    let mut w: Vec<u32> = b
        .chunks_exact(4)
        .map(|c| u32::from_le_bytes([c[0], c[1], c[2], c[3]]))
        .collect();
    let mut acc: Vec<&str> = Vec::new();
    if let Some(bs) = meta.get("bindings").and_then(Value::as_array) {
        for x in bs {
            if x.get("kind").and_then(Value::as_str) == Some("StorageImage") {
                if let Some(a) = x.get("access").and_then(Value::as_str) {
                    acc.push(a);
                } else {
                    acc.push("");
                }
            }
        }
    }
    let has = |n: &str| acc.contains(&n);
    let acc_empty = acc.is_empty();
    let mut p = 5usize;
    let mut need: Vec<u32> = Vec::new();
    let mut have: Vec<u32> = Vec::new();
    let mut patched = 0usize;
    let mut lastcap: Option<usize> = None;
    while p < w.len() {
        let op = w[p] & 0xffff;
        let wc = (w[p] >> 16) as usize;
        if wc == 0 {
            // Malformed stream: stop rather than loop.
            break;
        }
        if op == 17 && p + 1 < w.len() {
            lastcap = Some(p + wc);
            have.push(w[p + 1]);
        }
        if op == 25 && p + 8 < w.len() && w[p + 7] == 2 && w[p + 8] != 0 {
            w[p + 8] = 0;
            patched += 1;
            if has("ReadOnly") || has("ReadWrite") || acc_empty {
                if !need.contains(&55) {
                    need.push(55);
                }
            }
            if has("WriteOnly") || has("ReadWrite") || acc_empty {
                if !need.contains(&56) {
                    need.push(56);
                }
            }
        }
        p += wc;
    }
    if patched == 0 {
        return (b.to_vec(), 0);
    }
    if need.is_empty() {
        need = vec![55, 56];
    }
    need.sort_unstable();
    let mut ins: Vec<u32> = Vec::new();
    for c in need {
        if !have.contains(&c) {
            ins.push((2 << 16) | 17);
            ins.push(c);
        }
    }
    if let Some(at) = lastcap {
        if at <= w.len() {
            let tail = w.split_off(at);
            w.extend(ins);
            w.extend(tail);
        }
    }
    let mut out = Vec::with_capacity(w.len() * 4);
    for x in w {
        out.extend_from_slice(&x.to_le_bytes());
    }
    (out, patched)
}

/// Port of `trim` (pc-translate.py), serialised compactly in the daemon's key order.
pub fn trim_meta(m: &Value, patched: usize) -> Vec<u8> {
    let get = |k: &str| m.get(k).cloned().unwrap_or(Value::Null);
    let mut bindings: Vec<Value> = Vec::new();
    if let Some(bs) = m.get("bindings").and_then(Value::as_array) {
        for x in bs {
            let mut o = serde_json::Map::new();
            for k in [
                "kind",
                "metal_index",
                "descriptor",
                "param_index",
                "address_space",
                "access",
                "type_name",
                "static_sampler",
                "texture_shape",
            ] {
                if let Some(v) = x.get(k) {
                    o.insert(k.to_string(), v.clone());
                }
            }
            if matches!(x.get("kind").and_then(Value::as_str),
                Some("EmbeddedArgBufferTexture" | "EmbeddedArgBufferSampler" | "EmbeddedArgBufferBuffer")) {
                if let Some(source) = x.get("embedded_source") {
                    o.insert("embedded_source".to_string(), source.clone());
                }
            }
            bindings.push(Value::Object(o));
        }
    }
    let mut out = String::from("{");
    let mut first = true;
    let mut put = |out: &mut String, k: &str, v: &Value| {
        if !first {
            out.push(',');
        }
        first = false;
        out.push_str(&serde_json::to_string(k).unwrap());
        out.push(':');
        out.push_str(&ordered(v));
    };
    put(&mut out, "trimmed_from_reflection_version", &get("reflection_version"));
    put(&mut out, "stage", &get("stage"));
    put(&mut out, "entry_point", &get("entry_point"));
    put(&mut out, "bindings", &Value::Array(bindings));
    for k in [
        "vertex_attributes",
        "local_size",
        "max_work_group_size",
        "kernel_dispatch",
        "function_constants",
        "descriptor_layout",
        "runtime_sampler_specializations",
        "runtime_storage_image_specializations",
    ] {
        put(&mut out, k, &get(k));
    }
    if patched > 0 {
        put(
            &mut out,
            "storage_image_format_patch",
            &Value::String("Unknown + StorageImage{Read,Write}WithoutFormat".to_string()),
        );
    }
    out.push('}');
    out.into_bytes()
}

fn ordered(v: &Value) -> String {
    serde_json::to_string(v).unwrap_or_else(|_| "null".to_string())
}

/// Convenience for tests and tools: the reflection type is re-exported so a dependent can inspect it.
pub type Reflection = ShaderReflection;

mod dispatch101;
pub use dispatch101::n48x_dispatch_record_m101_v1;

pub mod binary102;

pub mod binary103;

mod tg104;

mod views105;

mod amp263;
