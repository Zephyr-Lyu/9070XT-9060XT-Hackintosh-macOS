//! Metal 263: vertex amplification for the classic render encoder, by draw replay.
//!
//! The host repeats a draw once per view and binds a pipeline specialised for that view. This entry makes the shader of
//! one view: `[[amplification_id]]` (which the translator lowers to BuiltIn ViewIndex) becomes the constant `id`,
//! `[[amplification_count]]` the constant `count`, and in the vertex stage the view's render-target-array-index offset is
//! added to the layer the shader writes (a shader that writes none gets one). No multiview: the ViewIndex input, its
//! decorations and the MultiView capability are removed, so the result runs in an ordinary render pass.
//! The viewport offset needs no shader change: the host selects the viewport / scissor of the view before its draw.
use super::*;

const OP_NAME: u32 = 5;
const OP_EXTENSION: u32 = 10;
const OP_ENTRY_POINT: u32 = 15;
const OP_CAPABILITY: u32 = 17;
const OP_TYPE_INT: u32 = 21;
const OP_TYPE_POINTER: u32 = 32;
const OP_CONSTANT: u32 = 43;
const OP_FUNCTION: u32 = 54;
const OP_VARIABLE: u32 = 59;
const OP_LOAD: u32 = 61;
const OP_STORE: u32 = 62;
const OP_DECORATE: u32 = 71;
const OP_COPY_OBJECT: u32 = 83;
const OP_IADD: u32 = 128;
const OP_RETURN: u32 = 253;
const BUILTIN: u32 = 11;
const BUILTIN_LAYER: u32 = 9;
const BUILTIN_VIEW_INDEX: u32 = 4440;
const CAP_SHADER_LAYER: u32 = 69;
const CAP_MULTIVIEW: u32 = 4439;
const CAP_VIEWPORT_INDEX_LAYER_EXT: u32 = 5254;
const STORAGE_OUTPUT: u32 = 3;

fn literal(words: &[u32]) -> String {
    let bytes: Vec<u8> = words.iter().flat_map(|w| w.to_le_bytes()).collect();
    String::from_utf8_lossy(&bytes[..bytes.iter().position(|b| *b == 0).unwrap_or(bytes.len())]).into_owned()
}

fn patch(bytes: &[u8], stage: Stage, id: u32, layer: u32) -> Result<Vec<u8>, String> {
    let mut w: Vec<u32> = bytes.chunks_exact(4).map(|b| u32::from_le_bytes(b.try_into().unwrap())).collect();
    if w.len() < 5 {
        return Err("amp263: malformed SPIR-V".into());
    }
    let mut ops = Vec::<Vec<u32>>::new();
    let mut at = 5;
    while at < w.len() {
        let n = (w[at] >> 16) as usize;
        if n == 0 || at + n > w.len() {
            return Err("amp263: malformed SPIR-V".into());
        }
        ops.push(w[at..at + n].to_vec());
        at += n;
    }
    let mut next = w[3];
    let mut fresh = || {
        let n = next;
        next += 1;
        n
    };
    let inst = |op: u32, a: Vec<u32>| {
        let mut v = vec![(((a.len() + 1) as u32) << 16) | op];
        v.extend(a);
        v
    };
    let builtin = |b: u32| ops.iter().find(|o| o[0] & 65535 == OP_DECORATE && o.len() == 4 && o[2] == BUILTIN && o[3] == b).map(|o| o[1]);
    let pointee = |var: u32| -> Result<u32, String> {
        let ptr = ops.iter().find(|o| o[0] & 65535 == OP_VARIABLE && o[2] == var).ok_or("amp263: missing variable")?[1];
        let t = ops.iter().find(|o| o[0] & 65535 == OP_TYPE_POINTER && o[1] == ptr).ok_or("amp263: missing pointer type")?[3];
        if !ops.iter().any(|o| o[0] & 65535 == OP_TYPE_INT && o[1] == t && o[2] == 32) {
            return Err("amp263: builtin must be a 32-bit integer".into());
        }
        Ok(t)
    };
    let view = builtin(BUILTIN_VIEW_INDEX);
    let layer_var = if stage == Stage::Vertex && layer != 0 { builtin(BUILTIN_LAYER) } else { None };
    let new_layer = stage == Stage::Vertex && layer != 0 && layer_var.is_none();
    if view.is_none() && !(stage == Stage::Vertex && layer != 0) {
        return Ok(bytes.to_vec());
    }
    let entry = ops.iter().find(|o| o[0] & 65535 == OP_ENTRY_POINT).ok_or("amp263: missing entry point")?[2];
    if let Some(v) = view {
        // only loads may read the view index
        if ops.iter().any(|o| !matches!(o[0] & 65535, OP_NAME | OP_ENTRY_POINT | OP_DECORATE | OP_VARIABLE | OP_LOAD) && o[1..].contains(&v) && matches!(o[0] & 65535, 57 | 62 | 63 | 65 | 66 | 67 | 70)) {
            return Err("amp263: the view index is used by something other than a load".into());
        }
    }
    let mut declarations = Vec::new();
    let mut annotations = Vec::new();
    let mut interfaces = Vec::new();
    // constants per integer type, made on demand
    let mut constants: Vec<(u32, u32, u32)> = Vec::new();
    let mut constant = |declarations: &mut Vec<Vec<u32>>, fresh: &mut dyn FnMut() -> u32, ty: u32, value: u32| -> u32 {
        if let Some(c) = constants.iter().find(|c| c.0 == ty && c.1 == value) {
            return c.2;
        }
        let n = fresh();
        declarations.push(inst(OP_CONSTANT, vec![ty, n, value]));
        constants.push((ty, value, n));
        n
    };
    let (layer_var, layer_type) = if let Some(v) = layer_var {
        (v, pointee(v)?)
    } else if new_layer {
        let uint = if let Some(o) = ops.iter().find(|o| o[0] & 65535 == OP_TYPE_INT && o.len() == 4 && o[2] == 32 && o[3] == 0) {
            o[1]
        } else {
            let n = fresh();
            declarations.push(inst(OP_TYPE_INT, vec![n, 32, 0]));
            n
        };
        let ptr = fresh();
        let v = fresh();
        declarations.push(inst(OP_TYPE_POINTER, vec![ptr, STORAGE_OUTPUT, uint]));
        declarations.push(inst(OP_VARIABLE, vec![ptr, v, STORAGE_OUTPUT]));
        annotations.push(inst(OP_DECORATE, vec![v, BUILTIN, BUILTIN_LAYER]));
        interfaces.push(v);
        (v, uint)
    } else {
        (0, 0)
    };
    let layer_const = if layer_var != 0 { constant(&mut declarations, &mut fresh, layer_type, layer) } else { 0 };
    // the constants that replace the view-index loads, by the type each load asks for
    let mut view_consts: Vec<(u32, u32)> = Vec::new();
    if let Some(v) = view {
        for o in ops.iter().filter(|o| o[0] & 65535 == OP_LOAD && o.len() >= 4 && o[3] == v) {
            if !view_consts.iter().any(|c| c.0 == o[1]) {
                let c = constant(&mut declarations, &mut fresh, o[1], id);
                view_consts.push((o[1], c));
            }
        }
    }
    let has_cap = |cap: u32| ops.iter().any(|o| o[0] & 65535 == OP_CAPABILITY && o[1] == cap);
    let need_layer_cap = new_layer && !has_cap(CAP_SHADER_LAYER) && !has_cap(CAP_VIEWPORT_INDEX_LAYER_EXT);
    let mut result = Vec::new();
    let (mut annotation_done, mut declaration_done, mut caps_done) = (false, false, false);
    let mut function = 0;
    for o in ops.iter() {
        let op = o[0] & 65535;
        if op != OP_CAPABILITY && !caps_done {
            caps_done = true;
            if need_layer_cap {
                result.push(inst(OP_CAPABILITY, vec![CAP_SHADER_LAYER]));
            }
        }
        if !annotation_done && (19..=70).contains(&op) {
            result.extend(annotations.clone());
            annotation_done = true;
        }
        if op == OP_FUNCTION && !declaration_done {
            result.extend(declarations.clone());
            declaration_done = true;
        }
        if op == OP_FUNCTION {
            function = o[2];
        }
        if let Some(v) = view {
            if op == OP_CAPABILITY && o[1] == CAP_MULTIVIEW {
                continue;
            }
            if op == OP_EXTENSION && literal(&o[1..]) == "SPV_KHR_multiview" {
                continue;
            }
            if (op == OP_NAME || op == OP_DECORATE) && o[1] == v {
                continue;
            }
            if op == OP_VARIABLE && o[2] == v {
                continue;
            }
            if op == OP_LOAD && o.len() >= 4 && o[3] == v {
                let c = view_consts.iter().find(|c| c.0 == o[1]).ok_or("amp263: view constant")?.1;
                result.push(inst(OP_COPY_OBJECT, vec![o[1], o[2], c]));
                continue;
            }
        }
        if op == OP_ENTRY_POINT {
            // model, function, name (to its terminating zero), then the interface
            let mut end = 3;
            while end < o.len() && o[end].to_le_bytes().iter().all(|b| *b != 0) {
                end += 1;
            }
            let end = (end + 1).min(o.len());
            let mut e: Vec<u32> = o[..end].to_vec();
            e.extend(o[end..].iter().filter(|i| Some(**i) != view));
            e.extend(&interfaces);
            e[0] = ((e.len() as u32) << 16) | OP_ENTRY_POINT;
            result.push(e);
            continue;
        }
        if layer_var != 0 && !new_layer && op == OP_STORE && o[1] == layer_var {
            let sum = fresh();
            result.push(inst(OP_IADD, vec![layer_type, sum, o[2], layer_const]));
            let mut s = o.clone();
            s[2] = sum;
            result.push(s);
            continue;
        }
        if new_layer && function == entry && op == OP_RETURN {
            result.push(inst(OP_STORE, vec![layer_var, layer_const]));
        }
        result.push(o.clone());
    }
    if !declaration_done || (!annotations.is_empty() && !annotation_done) {
        return Err("amp263: incomplete module".into());
    }
    w.truncate(5);
    if need_layer_cap {
        w[1] = w[1].max(0x0001_0500);
    }
    w[3] = next;
    for o in result {
        w.extend(o);
    }
    Ok(w.into_iter().flat_map(u32::to_le_bytes).collect())
}

fn package(request: &[u8]) -> Result<(Vec<u8>, Vec<u8>), String> {
    if std::env::var_os("N48X_NOAMP263").is_some() {
        return Err("amp263: switched off (N48X_NOAMP263)".into());
    }
    let r: Value = serde_json::from_slice(request).map_err(|e| e.to_string())?;
    if r["version"] != 1 {
        return Err("amp263: version".into());
    }
    let ll = r["ll"].as_str().ok_or("amp263: ll")?;
    let entry = r["entry"].as_str().ok_or("amp263: entry")?;
    let stage_name = r["stage"].as_str().ok_or("amp263: stage")?;
    let stage = match stage_name {
        "vertex" => Stage::Vertex,
        "fragment" => Stage::Fragment,
        _ => return Err("amp263: raster stages only".into()),
    };
    let number = |name: &str, limit: u64| r[name].as_u64().filter(|n| *n < limit).map(|n| n as u32).ok_or(format!("amp263: {name} missing or outside limits"));
    let count = number("count", 9)?;
    let id = number("id", 8)?;
    let layer = number("layer", 2048)?;
    if count == 0 || id >= count {
        return Err("amp263: id outside count".into());
    }
    let samples = r["samples"].as_u64().filter(|n| *n > 0 && *n <= 64 && n.is_power_of_two()).ok_or("amp263: sample count")?;
    let selected = crate::mesh::select(ll, entry, stage_name)?;
    let (san, layout) = sanitize_ll_text_with_datalayout(&selected);
    let options = TransformOptions { vertex_amplification_count: count, raster_sample_count: Some(samples as u32), ..TransformOptions::default() };
    let (spv, refl) = metal2vulkan::translate_sanitized_native_reflected_unvalidated(&san, stage, Path::new(""), options, layout.as_deref())?;
    let refl = serde_json::to_value(refl).map_err(|e| e.to_string())?;
    let (spv, n) = patch_storage_formats(&spv, &refl);
    let spv = patch(&spv, stage, id, layer)?;
    Ok((spv, trim_meta(&refl, n)))
}

/// One view's shader for a replayed, amplified draw. Request: JSON {version: 1, ll, entry, stage, samples, count, id, layer}.
#[no_mangle]
pub unsafe extern "C" fn n48x_render_amp263_v1(request: *const u8, length: usize, blob: *mut *mut u8, blob_len: *mut usize, meta: *mut *mut u8, meta_len: *mut usize, err: *mut c_char, err_len: usize) -> c_int {
    if !err.is_null() && err_len > 0 {
        *err = 0;
    }
    if !blob.is_null() {
        *blob = std::ptr::null_mut();
    }
    if !blob_len.is_null() {
        *blob_len = 0;
    }
    if !meta.is_null() {
        *meta = std::ptr::null_mut();
    }
    if !meta_len.is_null() {
        *meta_len = 0;
    }
    if request.is_null() || length == 0 || length > MAX_LL_BYTES || blob.is_null() || blob_len.is_null() || meta.is_null() || meta_len.is_null() {
        put_err(err, err_len, "amp263: bad arguments");
        return RC_BAD_ARGS;
    }
    finish(catch_unwind(AssertUnwindSafe(|| package(std::slice::from_raw_parts(request, length)))), blob, blob_len, meta, meta_len, err, err_len)
}
