//! Metal 267 (5 Dec 2026): MetalPerformancePrimitives matmul2d without Apple's GPU library.
//!
//! The front end turns `matmul2d<...>::run(A, B, C)` into a call of an "externally defined" function, e.g.
//!   call void @__tensorops_impl_matmul2d_op_run_dv_f16_dv_f16_dv_f32(ptr desc, ptr A, i32 kindA, ptr B, i32 kindB, ptr C, i32 kindC, i32 threads)
//!   call void @__tensorops_impl_matmul2d_op_run_single_thread_dv_f16_dv_f16_th_f32(ptr desc, ptr A, i32 kindA, ptr B, i32 kindB, ptr C, i32 kindC)
//! that Apple links from MetalPerformancePrimitives.framework/Resources/libTensorOps.rtlib (AIR for Apple GPUs: agx3 intrinsics).
//! Here the call is rewritten at its site: each operand (kind 0 = tensor handle, 1 = handle + i32 offsets, 2 = inline descriptor)
//! becomes (data pointer, extent 0, extent 1, stride 0, stride 1, base element), and the call goes to our own portable function
//! __n48mpp_mm_<spaces/types> (MSL in mpp267/impl.metal, its AIR text embedded from mpp267/impl.ll.txt), linked into the module.
//! Metal 268 adds convolution2d the same way (rank-4 operands, `__n48mpp_cv_*`, see rewrite_conv).
//! Cooperative destinations and int4 operands are not implemented: their calls stay and the module is refused by name.
use std::fmt::Write;

static LIB: &str = include_str!("mpp267/impl.ll.txt");

fn library(name: &str) -> Option<String> {
    let tag = format!(";N48MPP {name}\n");
    let at = LIB.find(&tag)? + tag.len();
    let end = LIB[at..].find(";N48MPP ").map_or(LIB.len(), |e| at + e);
    Some(LIB[at..end].to_string())
}

fn ptype(sp: &str) -> Option<(&'static str, u32)> {
    match sp {
        "dv" => Some(("ptr addrspace(1)", 1)),
        "tg" => Some(("ptr addrspace(3)", 3)),
        "th" => Some(("ptr", 0)),
        _ => None,
    }
}

/// `<sa>_<ta>_<sb>_<tb>_<sc>_<tc>` -> the three (space, type) pairs.
fn parse_variant(v: &str) -> Option<[(String, String); 3]> {
    let p: Vec<&str> = v.split('_').collect();
    if p.len() != 6 {
        return None;
    }
    let pair = |i: usize| -> Option<(String, String)> {
        ptype(p[i])?;
        if !matches!(p[i + 1], "f16" | "f32" | "b16" | "bf" | "i8" | "ui8" | "i32") {
            return None;
        }
        Some((p[i].to_string(), p[i + 1].to_string()))
    };
    Some([pair(0)?, pair(2)?, pair(4)?])
}

/// One operand of rank `rk` (2 for matmul2d, 4 for convolution2d) -> lines computing (ptr, d0.., s0.., base); `fwd` gives an inline
/// descriptor's data operand + address space.
fn operand(o: &mut String, p: &str, x: &str, kind: u32, sp: &str, rk: usize, fwd: &dyn Fn(&str) -> Option<(String, u32)>, paths: &dyn Fn(&str) -> Option<(String, String, Option<String>, Option<String>)>) -> Option<String> {
    let (pt, asp) = ptype(sp)?;
    match kind {
        0 | 1 => {
            if asp != 1 {
                return None;
            }
            // The operand is the caller's own tensor object (an alloca of its struct type): address its members with that type.
            let (ty, hpath, o2, o4) = paths(x)?;
            let opath = if rk == 4 { o4 } else { o2 };
            writeln!(o, "  {p}hp = getelementptr inbounds {ty}, ptr {x}, i64 0{hpath}").ok()?;
            writeln!(o, "  {p}h = load ptr addrspace(1), ptr {p}hp, align 8").ok()?;
            if kind == 0 {
                for k in 0..rk {
                    writeln!(o, "  {p}o{k} = add i64 0, 0").ok()?;
                }
            } else {
                let opath = opath?;
                for k in 0..rk {
                    writeln!(o, "  {p}q{k}p = getelementptr inbounds {ty}, ptr {x}, i64 0{opath}, i64 {k}").ok()?;
                    writeln!(o, "  {p}q{k} = load i32, ptr {p}q{k}p, align 4").ok()?;
                    writeln!(o, "  {p}o{k} = sext i32 {p}q{k} to i64").ok()?;
                }
            }
            writeln!(o, "  {p}dp = getelementptr inbounds %n48.mrec, ptr addrspace(1) {p}h, i64 0, i32 0").ok()?;
            writeln!(o, "  {p}d = load ptr addrspace(1), ptr addrspace(1) {p}dp, align 8").ok()?;
            for k in 0..rk {
                writeln!(o, "  {p}e{k}p = getelementptr inbounds %n48.mrec, ptr addrspace(1) {p}h, i64 0, i32 4, i64 {k}").ok()?;
                writeln!(o, "  {p}e{k} = load i64, ptr addrspace(1) {p}e{k}p, align 8").ok()?;
                writeln!(o, "  {p}x{k} = sub i64 {p}e{k}, {p}o{k}").ok()?;
                writeln!(o, "  {p}s{k}p = getelementptr inbounds %n48.mrec, ptr addrspace(1) {p}h, i64 0, i32 5, i64 {k}").ok()?;
                writeln!(o, "  {p}s{k} = load i64, ptr addrspace(1) {p}s{k}p, align 8").ok()?;
                writeln!(o, "  {p}b{k} = mul i64 {p}o{k}, {p}s{k}").ok()?;
            }
            writeln!(o, "  {p}c0 = add i64 {p}b0, 0").ok()?;
            for k in 1..rk {
                writeln!(o, "  {p}c{k} = add i64 {p}c{}, {p}b{k}", k - 1).ok()?;
            }
            writeln!(o, "  {p}base = add i64 {p}c{}, 0", rk - 1).ok()?;
            let xs: Vec<String> = (0..rk).map(|k| format!("i64 {p}x{k}")).collect();
            let ss: Vec<String> = (0..rk).map(|k| format!("i64 {p}s{k}")).collect();
            Some(format!("ptr addrspace(1) {p}d, {}, {}, i64 {p}base", xs.join(", "), ss.join(", ")))
        }
        2 => {
            let data = match fwd(x) {
                Some((d, a)) if a == asp => d,
                _ if asp == 1 => {
                    writeln!(o, "  {p}dp = getelementptr inbounds %n48.pt1, ptr {x}, i64 0, i32 0").ok()?;
                    writeln!(o, "  {p}d = load ptr addrspace(1), ptr {p}dp, align 8").ok()?;
                    format!("{p}d")
                }
                _ => return None,
            };
            for (f, t) in [(3, "x"), (4, "s")] {
                for k in 0..rk {
                    writeln!(o, "  {p}{t}{k}p = getelementptr inbounds %n48.pt1, ptr {x}, i64 0, i32 {f}, i64 {k}").ok()?;
                    writeln!(o, "  {p}{t}{k} = load i64, ptr {p}{t}{k}p, align 8").ok()?;
                }
            }
            let xs: Vec<String> = (0..rk).map(|k| format!("i64 {p}x{k}")).collect();
            let ss: Vec<String> = (0..rk).map(|k| format!("i64 {p}s{k}")).collect();
            Some(format!("{pt} {data}, {}, {}, i64 0", xs.join(", "), ss.join(", ")))
        }
        _ => None,
    }
}


/// Named struct types of the module: name -> member type texts.
fn struct_types(ll: &str) -> std::collections::HashMap<String, Vec<String>> {
    let mut m = std::collections::HashMap::new();
    for l in ll.lines() {
        let t = l.trim_start();
        if !t.starts_with('%') { continue; }
        let Some((name, body)) = t.split_once(" = type ") else { continue };
        let body = body.trim();
        let body = body.strip_prefix('<').and_then(|b| b.strip_suffix('>')).unwrap_or(body);
        let Some(inner) = body.strip_prefix('{').and_then(|b| b.strip_suffix('}')) else { continue };
        m.insert(name.trim().to_string(), crate::tensor266::split_args_pub(inner).iter().map(|x| x.trim().to_string()).collect());
    }
    m
}
/// Index path (", i32 a, i32 b ...") from `ty` to the first member whose type satisfies `want`, depth first.
fn path_to(types: &std::collections::HashMap<String, Vec<String>>, ty: &str, want: &dyn Fn(&str) -> bool, depth: usize) -> Option<String> {
    if depth > 8 { return None; }
    let members = types.get(ty)?;
    for (i, m) in members.iter().enumerate() {
        if want(m) { return Some(format!(", i32 {i}")); }
        if m.starts_with('%') { if let Some(rest) = path_to(types, m, want, depth + 1) { return Some(format!(", i32 {i}{rest}")); } }
    }
    None
}
/// Per function: operand SSA -> (its alloca's struct type, path to the handle, paths to the [2 x i32] / [4 x i32] slice offsets).
fn operand_paths(body: &[&str], types: &std::collections::HashMap<String, Vec<String>>) -> std::collections::HashMap<String, (String, String, Option<String>, Option<String>)> {
    use std::collections::HashMap;
    let mut alloca: HashMap<String, String> = HashMap::new();
    let mut alias: HashMap<String, String> = HashMap::new();
    for l in body {
        let t = l.trim_start();
        if let Some((res, rest)) = t.split_once(" = alloca ") {
            let ty = rest.split(", align").next().unwrap_or("").trim();
            if ty.starts_with('%') { alloca.insert(res.trim().to_string(), ty.to_string()); }
        } else if let Some((res, rest)) = t.split_once(" = bitcast ptr ") {
            if let Some(src) = rest.trim_end().strip_suffix(" to ptr") { alias.insert(res.trim().to_string(), src.trim().to_string()); }
        }
    }
    let mut out = HashMap::new();
    let names: Vec<String> = alloca.keys().chain(alias.keys()).cloned().collect();
    for n in names {
        let mut r = n.clone();
        for _ in 0..16 { match alias.get(&r) { Some(x) => r = x.clone(), None => break } }
        let Some(ty) = alloca.get(&r) else { continue };
        let Some(h) = path_to(types, ty, &|m| m == "ptr addrspace(1)", 0) else { continue };
        let off2 = path_to(types, ty, &|m| m == "[2 x i32]", 0);
        let off4 = path_to(types, ty, &|m| m == "[4 x i32]", 0);
        out.insert(n, (ty.clone(), h, off2, off4));
    }
    out
}

/// Metal 268: `__tensorops_impl_convolution2d_op_run_<sa>_<ta>_<sw>_<tw>_<sd>_<td>(desc, A, kindA, W, kindW, D, kindD, threads, ptr int2 offset)`
/// -> `__n48mpp_cv_<variant>(desc, A rank 4, W rank 4, D rank 4, threads, offset)`.
fn rewrite_conv(line: &str, serial: usize, fwd: &dyn Fn(&str) -> Option<(String, u32)>, paths: &dyn Fn(&str) -> Option<(String, String, Option<String>, Option<String>)>) -> Option<(String, String)> {
    let at = line.find("@__tensorops_impl_convolution2d_op_run_")?;
    let open = at + line[at..].find('(')?;
    let variant = line[at + 1..open].strip_prefix("__tensorops_impl_convolution2d_op_run_")?;
    let ops = parse_variant(variant)?;
    if ops.iter().any(|(sp, _)| sp == "th") {
        return None;
    }
    let close = line.rfind(')')?;
    let args = crate::tensor266::split_args_pub(&line[open + 1..close]);
    if args.len() != 9 {
        return None;
    }
    let last = |a: &str| a.trim().rsplit(' ').next().unwrap_or("").to_string();
    let p = format!("%n48c{serial}.");
    let mut o = String::new();
    let mut parts = Vec::new();
    for (i, (sp, _)) in ops.iter().enumerate() {
        let x = last(args[1 + 2 * i]);
        let kind = last(args[2 + 2 * i]).parse::<u32>().ok()?;
        parts.push(operand(&mut o, &format!("{p}{i}"), &x, kind, sp, 4, fwd, paths)?);
    }
    let callee = format!("__n48mpp_cv_{variant}");
    writeln!(o, "  call void @{callee}(ptr {}, {}, {}, {}, i32 {}, ptr {})", last(args[0]), parts[0], parts[1], parts[2], last(args[7]), last(args[8])).ok()?;
    Some((o, callee))
}

fn rewrite_call(line: &str, serial: usize, fwd: &dyn Fn(&str) -> Option<(String, u32)>, paths: &dyn Fn(&str) -> Option<(String, String, Option<String>, Option<String>)>) -> Option<(String, String)> {
    if line.contains("@__tensorops_impl_convolution2d_op_run_") {
        return rewrite_conv(line, serial, fwd, paths);
    }
    let at = line.find("@__tensorops_impl_matmul2d_op_run_")?;
    let open = at + line[at..].find('(')?;
    let name = &line[at + 1..open];
    let rest = name.strip_prefix("__tensorops_impl_matmul2d_op_run_")?;
    let (single, variant) = match rest.strip_prefix("single_thread_") {
        Some(v) => (true, v),
        None => (false, rest),
    };
    let ops = parse_variant(variant)?;
    let close = line.rfind(')')?;
    let args = crate::tensor266::split_args_pub(&line[open + 1..close]);
    if args.len() != if single { 7 } else { 8 } {
        return None;
    }
    let last = |a: &str| a.trim().rsplit(' ').next().unwrap_or("").to_string();
    let desc = last(args[0]);
    let threads = if single { "1".to_string() } else { last(args[7]) };
    let p = format!("%n48m{serial}.");
    let mut o = String::new();
    let mut parts = Vec::new();
    for (i, (sp, _)) in ops.iter().enumerate() {
        let x = last(args[1 + 2 * i]);
        let kind = last(args[2 + 2 * i]).parse::<u32>().ok()?;
        parts.push(operand(&mut o, &format!("{p}{i}"), &x, kind, sp, 2, fwd, paths)?);
    }
    let callee = format!("__n48mpp_mm_{variant}");
    writeln!(o, "  call void @{callee}(ptr {desc}, {}, {}, {}, i32 {threads}, i32 {})", parts[0], parts[1], parts[2], single as u32).ok()?;
    Some((o, callee))
}

/// Metal 268: the front end copies a constant op descriptor (`@_ZTAX...convolution2d_descriptor...`, template parameter object)
/// into the descriptor alloca with llvm.memcpy, which the translator cannot do from a constant global. The scalar values of the
/// initializer -> (global name, values); the copy then becomes one typed store per member of the alloca's own type.
fn descriptor_globals(ll: &str) -> std::collections::HashMap<String, Vec<String>> {
    let mut m = std::collections::HashMap::new();
    for l in ll.lines() {
        if !l.starts_with("@_ZTAX") || !l.contains("tensor_ops") || !l.contains(" constant ") || l.contains("zeroinitializer") {
            continue;
        }
        let Some((name, rest)) = l.split_once(" = ") else { continue };
        let Some(init) = rest.split_once(" constant ").map(|x| x.1) else { continue };
        let mut vals = Vec::new();
        let b = init.as_bytes();
        let mut i = 0;
        while i + 4 < b.len() {
            if b[i] == b'i' && (init[i..].starts_with("i32 ") || init[i..].starts_with("i8 ")) && (i == 0 || !b[i - 1].is_ascii_alphanumeric()) {
                let w = if init[i..].starts_with("i32 ") { 4 } else { 3 };
                let num: String = init[i + w..].chars().take_while(|c| c.is_ascii_digit() || *c == '-').collect();
                if !num.is_empty() {
                    vals.push(format!("{} {}", &init[i..i + w - 1], num));
                }
                i += w;
            } else {
                i += 1;
            }
        }
        m.insert(name.trim().to_string(), vals);
    }
    m
}
/// The store lines replacing `memcpy(dst, @G, ...)`, or None. Members: vectors take their lane count of values, scalars one,
/// padding arrays none.
fn descriptor_copy(line: &str, globals: &std::collections::HashMap<String, Vec<String>>, allocas: &std::collections::HashMap<String, String>, types: &std::collections::HashMap<String, Vec<String>>, serial: usize) -> Option<String> {
    let t = line.trim_start();
    if !t.starts_with("call void @llvm.memcpy.p0.p0.i64(") {
        return None;
    }
    let open = t.find('(')?;
    let args = crate::tensor266::split_args_pub(&t[open + 1..t.rfind(')')?]);
    let last = |a: &str| a.trim().rsplit(' ').next().unwrap_or("").to_string();
    let (dst, src) = (last(args.first()?), last(args.get(1)?));
    let vals = globals.get(&src)?;
    let ty = allocas.get(&dst)?;
    let members = types.get(ty)?;
    let mut o = String::new();
    let mut k = 0;
    for (i, m) in members.iter().enumerate() {
        if m.starts_with('[') {
            continue;
        }
        let lanes = if let Some(v) = m.strip_prefix('<') { v.split(' ').next()?.parse::<usize>().ok()? } else { 1 };
        let elem = if lanes > 1 { m.rsplit(' ').next()?.trim_end_matches('>').to_string() } else { m.clone() };
        let vs = vals.get(k..k + lanes)?;
        if vs.iter().any(|v| !v.starts_with(&format!("{elem} "))) {
            return None;
        }
        k += lanes;
        let value = if lanes > 1 { format!("<{}>", vs.join(", ")) } else { vs[0].split(' ').nth(1)?.to_string() };
        writeln!(o, "  %n48d{serial}.{i} = getelementptr inbounds {ty}, ptr {dst}, i64 0, i32 {i}").ok()?;
        writeln!(o, "  store {m} {value}, ptr %n48d{serial}.{i}, align 4").ok()?;
    }
    if k != vals.len() {
        return None;
    }
    Some(o)
}

pub fn lower(ll: &str) -> String {
    let ops = |t: &str| t.contains("@__tensorops_impl_matmul2d_op_run_") || t.contains("@__tensorops_impl_convolution2d_op_run_");
    if !ops(ll) || std::path::Path::new("/private/tmp/n48m-nompp267").exists() {
        return ll.to_string();
    }
    let lines: Vec<&str> = ll.lines().collect();
    let mut out = String::with_capacity(ll.len() + 4096);
    let mut fmap = std::collections::HashMap::new();
    let types = struct_types(ll);
    let mut pmap = std::collections::HashMap::new();
    let globals = descriptor_globals(ll);
    let mut amap: std::collections::HashMap<String, String> = std::collections::HashMap::new();
    let mut need: Vec<String> = Vec::new();
    let mut serial = 0;
    let mut typed = false;
    for (li, line) in lines.iter().enumerate() {
        let t = line.trim_start();
        if !typed && (t.starts_with("define ") || t.starts_with("declare ") || t.starts_with('@')) {
            out.push_str("%n48.moff = type { [2 x i32], ptr addrspace(1) }\n%n48.mrec = type { ptr addrspace(1), i64, i32, i32, [16 x i64], [16 x i64], i64, i64 }\n");
            typed = true;
        }
        if t.starts_with("define ") {
            let end = lines[li..].iter().position(|l| l.trim_start().starts_with('}')).map_or(lines.len(), |e| li + e);
            fmap = crate::tensor266::private_inits_pub(&lines[li..end]);
            pmap = operand_paths(&lines[li..end], &types);
            amap.clear();
            let mut alias: std::collections::HashMap<String, String> = std::collections::HashMap::new();
            for l in &lines[li..end] {
                let t = l.trim_start();
                if let Some((res, rest)) = t.split_once(" = alloca ") {
                    let ty = rest.split(", align").next().unwrap_or("").trim();
                    if ty.starts_with('%') { amap.insert(res.trim().to_string(), ty.to_string()); }
                } else if let Some((res, rest)) = t.split_once(" = bitcast ptr ") {
                    if let Some(src) = rest.trim_end().strip_suffix(" to ptr") { alias.insert(res.trim().to_string(), src.trim().to_string()); }
                }
            }
            for (a, src) in &alias {
                let mut r = src.clone();
                for _ in 0..16 { match alias.get(&r) { Some(x) => r = x.clone(), None => break } }
                if let Some(ty) = amap.get(&r).cloned() { amap.insert(a.clone(), ty); }
            }
        }
        if !globals.is_empty() && t.starts_with("call void @llvm.memcpy.p0.p0.i64(") {
            if let Some(stores) = descriptor_copy(line, &globals, &amap, &types, serial) {
                serial += 1;
                out.push_str(&stores);
                continue;
            }
        }
        if t.starts_with("declare ") && ops(t) {
            continue;
        }
        if t.contains("call ") && ops(t) {
            let fwd = |d: &str| fmap.get(d).cloned();
            let paths = |x: &str| pmap.get(x).cloned();
            if let Some((repl, callee)) = rewrite_call(line, serial, &fwd, &paths) {
                serial += 1;
                out.push_str(&repl);
                if !need.contains(&callee) {
                    need.push(callee);
                }
                continue;
            }
        }
        out.push_str(line);
        out.push('\n');
    }
    let mut modules = Vec::new();
    for n in &need {
        let Some(m) = library(n) else { return ll.to_string() };
        out.push_str(&format!("declare void @{n}()\n"));
        modules.push(m);
    }
    match crate::linked_functions::link_extern_definitions(&out, &modules) {
        Ok(linked) => linked,
        Err(_) => ll.to_string(),
    }
}
