//! Metal 262: primitive motion blur for ray queries, by emulation (Vulkan / RADV have no motion acceleration structures).
//!
//! The host builds a motion triangle geometry as AABBs (each box covers the triangle over all its keyframes) and keeps a
//! packed copy of the keyframe vertices. `air.intersect.*.primitive_motion[.instance_motion]` carries one extra `float time`
//! after the acceleration structure (after the mask when instancing). Each such call becomes a call of a helper, written
//! here as AIR text with the explicit intersection-query intrinsics the ray-query lowering already carries: for every box
//! candidate it reads the two keyframes around `time`, interpolates the triangle, runs the ray/triangle test in object
//! space and commits the hit as a generated intersection; the result reports it as a triangle with its own barycentrics
//! and facing. Ordinary triangle candidates (static geometry in the same structure) are confirmed as before.
//!
//! Data: the entry function gets one more device buffer at buffer index MOTION_SLOT (contract key "motion"), bound by the
//! host with the motion directory of the bound structure, 8-byte slots: [0] instance count, [1 + i] address of instance
//! i's record or 0. A record is 32-bit words: [0] geometry count; geometry g at 2 + 6 g: keyframe count K (0 = not motion),
//! start time, end time, flags (1 = vanish before start, 2 = vanish after end), word offset D of the vertices, primitive
//! count; vertices of primitive p at keyframe k: 9 floats at D + (p K + k) 9.
//! Not carried: instance motion transforms (the time only moves primitives), world_space_data, intersection function
//! tables, the Metal 4 record ABI. Kill switch: N48X_NOMOTION=1.


pub(crate) const MOTION_SLOT: u32 = 30;

fn operands(s: &str) -> Vec<&str> {
    let mut depth = 0i32;
    let mut start = 0;
    let mut out = Vec::new();
    for (i, c) in s.char_indices() {
        match c {
            '(' | '<' | '[' | '{' => depth += 1,
            ')' | '>' | ']' | '}' => depth -= 1,
            ',' if depth == 0 => {
                out.push(s[start..i].trim());
                start = i + 1;
            }
            _ => {}
        }
    }
    out.push(s[start..].trim());
    out
}

fn matching_paren(s: &str, open: usize) -> Option<usize> {
    let mut depth = 0i32;
    for (i, c) in s[open..].char_indices() {
        match c {
            '(' => depth += 1,
            ')' => {
                depth -= 1;
                if depth == 0 {
                    return Some(open + i);
                }
            }
            _ => {}
        }
    }
    None
}

/// The traversal for one tag shape, as a template: locals are plain `%name`, block labels plain `name:`; the call's
/// operands are the names o d tmin tmax as mask a9..a19 time mb, `entry` is the block the call sits in and `res` its result.
/// `instancing` and `triangle_data` pick the result members.
fn template(ret: &str, instancing: bool, triangle_data: bool) -> (String, Vec<String>) {
    const QT: &str = "instancing.triangle_data";
    let q = |f: &str| format!("@air.{f}_intersection_query.{QT}");
    let mut decl: Vec<String> = Vec::new();
    decl.push(format!("declare ptr {}()", q("allocate")));
    decl.push(format!(
        "declare void {}(ptr, <3 x float>, <3 x float>, float, float, ptr addrspace(1), i32, i32, i32, i32, i32, i32, i32, i32, i32, i32, i1, i1)",
        q("reset")
    ));
    decl.push(format!("declare i1 {}(ptr)", q("next")));
    decl.push(format!("declare void @air.commit_triangle_intersection_intersection_query.{QT}(ptr)"));
    decl.push(format!("declare void @air.commit_bounding_box_intersection_intersection_query.{QT}(ptr, float)"));
    let mut get = |what: &str, ty: &str, committed: bool| -> String {
        let g = format!(
            "@air.get_{}_{what}_intersection_query.{QT}",
            if committed { "committed" } else { "candidate" }
        );
        let d = format!("declare {ty} {g}(ptr)");
        if !decl.contains(&d) {
            decl.push(d);
        }
        format!("call {ty} {g}(ptr %q)")
    };
    let mut s = String::new();
    s.push_str(&format!("  %q = call ptr {}()\n", q("allocate")));
    s.push_str(&format!(
        "  call void {}(ptr %q, <3 x float> %o, <3 x float> %d, float %tmin, float %tmax, ptr addrspace(1) %as, i32 %mask, i32 %a9, i32 %a10, i32 %a11, i32 %a12, i32 %a13, i32 %a14, i32 %a15, i32 %a16, i32 %a17, i1 %a18, i1 %a19)\n",
        q("reset")
    ));
    s.push_str("  %cnt = load i64, ptr addrspace(1) %mb, align 8\n  br label %loop\n");
    // loop header: the barycentrics and facing of the last generated hit ride in phis.
    s.push_str("loop:\n  %bu = phi float [ 0.000000e+00, %entry ], [ %bu.n, %cont ]\n  %bv = phi float [ 0.000000e+00, %entry ], [ %bv.n, %cont ]\n  %ff = phi i1 [ false, %entry ], [ %ff.n, %cont ]\n");
    s.push_str(&format!("  %more = call i1 {}(ptr %q)\n  br i1 %more, label %cand, label %done\n", q("next")));
    s.push_str(&format!("cand:\n  %cty = {}\n  %isbox = icmp eq i32 %cty, 2\n  br i1 %isbox, label %box, label %tri\n", get("intersection_type", "i32", false)));
    s.push_str(&format!("tri:\n  call void @air.commit_triangle_intersection_intersection_query.{QT}(ptr %q)\n  br label %cont\n"));
    s.push_str(&format!("box:\n  %iid = {}\n  %iid64 = zext i32 %iid to i64\n  %inr = icmp ult i64 %iid64, %cnt\n  br i1 %inr, label %box1, label %cont\n", get("instance_id", "i32", false)));
    s.push_str("box1:\n  %slot = add i64 %iid64, 1\n  %recn = getelementptr i64, ptr addrspace(1) %mb, i64 %slot\n  %reci = load i64, ptr addrspace(1) %recn, align 8\n  %has = icmp ne i64 %reci, 0\n  br i1 %has, label %box2, label %cont\n");
    s.push_str("box2:\n  %recp = getelementptr ptr addrspace(1), ptr addrspace(1) %mb, i64 %slot\n  %rec = load ptr addrspace(1), ptr addrspace(1) %recp, align 8\n");
    s.push_str(&format!("  %geo = {}\n  %prim = {}\n", get("geometry_id", "i32", false), get("primitive_id", "i32", false)));
    s.push_str("  %gc = load i32, ptr addrspace(1) %rec, align 4\n  %gin = icmp ult i32 %geo, %gc\n  br i1 %gin, label %box3, label %cont\n");
    s.push_str("box3:\n  %g6 = mul i32 %geo, 6\n  %gb = add i32 %g6, 2\n");
    for (k, n) in ["kk", "stb", "enb", "fl", "dd", "pc"].iter().enumerate() {
        s.push_str(&format!("  %{n}.i = add i32 %gb, {k}\n  %{n}.z = zext i32 %{n}.i to i64\n  %{n}.p = getelementptr i32, ptr addrspace(1) %rec, i64 %{n}.z\n  %{n} = load i32, ptr addrspace(1) %{n}.p, align 4\n"));
    }
    s.push_str("  %kz = icmp ne i32 %kk, 0\n  %pin = icmp ult i32 %prim, %pc\n  %okg = and i1 %kz, %pin\n  br i1 %okg, label %box4, label %cont\n");
    s.push_str("box4:\n  %st = bitcast i32 %stb to float\n  %en = bitcast i32 %enb to float\n  %span = fsub float %en, %st\n  %rel = fsub float %time, %st\n  %sz = fcmp oeq float %span, 0.000000e+00\n  %fq = fdiv float %rel, %span\n  %f0 = select i1 %sz, float 0.000000e+00, float %fq\n");
    s.push_str("  %lo = fcmp olt float %f0, 0.000000e+00\n  %hi = fcmp ogt float %f0, 1.000000e+00\n  %vsb = and i32 %fl, 1\n  %veb = and i32 %fl, 2\n  %vs = icmp ne i32 %vsb, 0\n  %ve = icmp ne i32 %veb, 0\n  %van0 = and i1 %lo, %vs\n  %van1 = and i1 %hi, %ve\n  %van = or i1 %van0, %van1\n  br i1 %van, label %cont, label %box5\n");
    s.push_str("box5:\n  %fc0 = select i1 %lo, float 0.000000e+00, float %f0\n  %fc = select i1 %hi, float 1.000000e+00, float %fc0\n  %km1 = sub i32 %kk, 1\n  %km1f = uitofp i32 %km1 to float\n  %sk = fmul float %fc, %km1f\n  %k0a = fptoui float %sk to i32\n  %k0c = icmp ult i32 %k0a, %km1\n  %k0 = select i1 %k0c, i32 %k0a, i32 %km1\n  %k1a = add i32 %k0, 1\n  %k1c = icmp ult i32 %k1a, %kk\n  %k1 = select i1 %k1c, i32 %k1a, i32 %k0\n  %k0f = uitofp i32 %k0 to float\n  %fr = fsub float %sk, %k0f\n");
    s.push_str("  %pk = mul i32 %prim, %kk\n  %i0 = add i32 %pk, %k0\n  %i1 = add i32 %pk, %k1\n  %w0 = mul i32 %i0, 9\n  %w1 = mul i32 %i1, 9\n  %b0 = add i32 %w0, %dd\n  %b1 = add i32 %w1, %dd\n");
    // 9 interpolated coordinates: v{vertex}{axis}
    let mut c = Vec::new();
    for j in 0..9 {
        let n = format!("c{j}");
        for (side, base) in [("a", "b0"), ("b", "b1")] {
            s.push_str(&format!("  %{n}{side}.i = add i32 %{base}, {j}\n  %{n}{side}.z = zext i32 %{n}{side}.i to i64\n  %{n}{side}.p = getelementptr i32, ptr addrspace(1) %rec, i64 %{n}{side}.z\n  %{n}{side}.w = load i32, ptr addrspace(1) %{n}{side}.p, align 4\n  %{n}{side} = bitcast i32 %{n}{side}.w to float\n"));
        }
        s.push_str(&format!("  %{n}.d = fsub float %{n}b, %{n}a\n  %{n}.m = fmul float %{n}.d, %fr\n  %{n} = fadd float %{n}a, %{n}.m\n"));
        c.push(format!("%{n}"));
    }
    s.push_str(&format!("  %ro = {}\n  %rd = {}\n", get("ray_origin", "<3 x float>", false), get("ray_direction", "<3 x float>", false)));
    for (k, ax) in ["x", "y", "z"].iter().enumerate() {
        s.push_str(&format!("  %o{ax} = extractelement <3 x float> %ro, i64 {k}\n  %d{ax} = extractelement <3 x float> %rd, i64 {k}\n"));
        s.push_str(&format!("  %e1{ax} = fsub float {}, {}\n  %e2{ax} = fsub float {}, {}\n  %t{ax} = fsub float %o{ax}, {}\n", c[3 + k], c[k], c[6 + k], c[k], c[k]));
    }
    let cross = |s: &mut String, r: &str, a: &str, b: &str| {
        for (ax, (m, n)) in [("x", ("y", "z")), ("y", ("z", "x")), ("z", ("x", "y"))] {
            s.push_str(&format!("  %{r}{ax}.0 = fmul float %{a}{m}, %{b}{n}\n  %{r}{ax}.1 = fmul float %{a}{n}, %{b}{m}\n  %{r}{ax} = fsub float %{r}{ax}.0, %{r}{ax}.1\n"));
        }
    };
    let dot = |s: &mut String, r: &str, a: &str, b: &str| {
        s.push_str(&format!("  %{r}.x = fmul float %{a}x, %{b}x\n  %{r}.y = fmul float %{a}y, %{b}y\n  %{r}.z = fmul float %{a}z, %{b}z\n  %{r}.xy = fadd float %{r}.x, %{r}.y\n  %{r} = fadd float %{r}.xy, %{r}.z\n"));
    };
    cross(&mut s, "pv", "d", "e2");
    dot(&mut s, "det", "e1", "pv");
    dot(&mut s, "un", "t", "pv");
    cross(&mut s, "qv", "t", "e1");
    dot(&mut s, "vn", "d", "qv");
    dot(&mut s, "tn", "e2", "qv");
    s.push_str("  %inv = fdiv float 1.000000e+00, %det\n  %u = fmul float %un, %inv\n  %v = fmul float %vn, %inv\n  %t = fmul float %tn, %inv\n  %uv = fadd float %u, %v\n");
    s.push_str(&format!("  %cmt = {}\n  %cd = {}\n  %none = icmp eq i32 %cmt, 0\n  %cur = select i1 %none, float %tmax, float %cd\n", get("intersection_type", "i32", true), get("distance", "float", true)));
    // Facing as the native triangles of this driver report it (measured on the card with a static triangle, Metal 261):
    // det = e1 . (d x e2) > 0 is the front for the default clockwise winding.
    s.push_str("  %dnz = fcmp one float %det, 0.000000e+00\n  %uge = fcmp oge float %u, 0.000000e+00\n  %vge = fcmp oge float %v, 0.000000e+00\n  %uvle = fcmp ole float %uv, 1.000000e+00\n  %tge = fcmp oge float %t, %tmin\n  %tle = fcmp ole float %t, %cur\n  %front = fcmp ogt float %det, 0.000000e+00\n  %back = xor i1 %front, true\n  %cf = icmp eq i32 %a10, 1\n  %cb = icmp eq i32 %a10, 2\n  %cull0 = and i1 %cf, %front\n  %cull1 = and i1 %cb, %back\n  %cull = or i1 %cull0, %cull1\n  %keep = xor i1 %cull, true\n");
    s.push_str("  %h0 = and i1 %dnz, %uge\n  %h1 = and i1 %h0, %vge\n  %h2 = and i1 %h1, %uvle\n  %h3 = and i1 %h2, %tge\n  %h4 = and i1 %h3, %tle\n  %hit = and i1 %h4, %keep\n  br i1 %hit, label %hitb, label %cont\n");
    s.push_str(&format!("hitb:\n  call void @air.commit_bounding_box_intersection_intersection_query.{QT}(ptr %q, float %t)\n  br i1 %a19, label %done, label %cont\n"));
    let preds = ["tri", "box", "box1", "box2", "box3", "box4", "box5"];
    for (n, new, ty) in [("bu", "%u", "float"), ("bv", "%v", "float"), ("ff", "%front", "i1")] {
        s.push_str(if n == "bu" { "cont:\n" } else { "" });
        let mut arms: Vec<String> = preds.iter().map(|p| format!("[ %{n}, %{p} ]")).collect();
        arms.push(format!("[ {new}, %hitb ]"));
        s.push_str(&format!("  %{n}.n = phi {ty} {}\n", arms.join(", ")));
    }
    s.push_str("  br label %loop\n");
    s.push_str("done:\n  %fbu = phi float [ %bu, %loop ], [ %u, %hitb ]\n  %fbv = phi float [ %bv, %loop ], [ %v, %hitb ]\n  %fff = phi i1 [ %ff, %loop ], [ %front, %hitb ]\n");
    s.push_str(&format!("  %ft = {}\n  switch i32 %ft, label %fin [ i32 1, label %nat i32 2, label %gen ]\n", get("intersection_type", "i32", true)));
    // result members
    let mut members: Vec<(&str, &str)> = vec![("i32", "type"), ("float", "distance"), ("i32", "primitive_id"), ("i32", "geometry_id"), ("ptr addrspace(1)", "")];
    if instancing {
        members.push(("i32", "instance_id"));
        members.push(("i32", "user_instance_id"));
    }
    if triangle_data {
        members.push(("<2 x float>", "bary"));
        members.push(("i1", "front"));
    }
    for (blk, generated) in [("nat", false), ("gen", true)] {
        s.push_str(&format!("{blk}:\n"));
        let mut agg = "undef".to_string();
        for (k, (ty, what)) in members.iter().enumerate() {
            let val = match *what {
                "type" => "i32 1".to_string(),
                "" => "ptr addrspace(1) null".to_string(),
                "bary" if generated => {
                    s.push_str(&format!("  %{blk}.b0 = insertelement <2 x float> undef, float %fbu, i64 0\n  %{blk}.b1 = insertelement <2 x float> %{blk}.b0, float %fbv, i64 1\n"));
                    format!("<2 x float> %{blk}.b1")
                }
                "bary" => {
                    s.push_str(&format!("  %{blk}.v{k} = {}\n", get("triangle_barycentric_coord", "<2 x float>", true)));
                    format!("<2 x float> %{blk}.v{k}")
                }
                "front" if generated => "i1 %fff".to_string(),
                "front" => {
                    s.push_str(&format!("  %{blk}.v{k} = {}\n", get("triangle_front_facing", "i1", true)));
                    format!("i1 %{blk}.v{k}")
                }
                other => {
                    s.push_str(&format!("  %{blk}.v{k} = {}\n", get(other, ty, true)));
                    format!("{ty} %{blk}.v{k}")
                }
            };
            s.push_str(&format!("  %{blk}.r{k} = insertvalue {ret} {agg}, {val}, {k}\n"));
            agg = format!("%{blk}.r{k}");
        }
        s.push_str("  br label %fin\n");
    }
    let last = members.len() - 1;
    s.push_str(&format!("fin:\n  %res = phi {ret} [ zeroinitializer, %done ], [ %nat.r{last}, %nat ], [ %gen.r{last}, %gen ]\n"));
    (s, decl)
}

/// Gives every local and label of a template the prefix `p` and puts the call's values in.
fn instantiate(template: &str, p: &str, values: &[(&str, String)]) -> String {
    let ident = |c: char| c.is_ascii_alphanumeric() || c == '_' || c == '.';
    let mut out = String::with_capacity(template.len() * 2);
    for line in template.lines() {
        let line_owned;
        let mut line = line;
        // a label definition
        if !line.starts_with(' ') && line.ends_with(':') {
            line_owned = format!("{p}.{line}");
            line = &line_owned;
            out.push_str(line);
            out.push('\n');
            continue;
        }
        let mut chars = line.char_indices().peekable();
        while let Some((i, c)) = chars.next() {
            if c != '%' {
                out.push(c);
                continue;
            }
            let start = i + 1;
            let mut end = start;
            while let Some(&(j, d)) = chars.peek() {
                if ident(d) {
                    end = j + d.len_utf8();
                    chars.next();
                } else {
                    break;
                }
            }
            let name = &line[start..end];
            match values.iter().find(|(n, _)| *n == name) {
                Some((_, v)) => out.push_str(v),
                None => {
                    out.push('%');
                    out.push_str(p);
                    out.push('.');
                    out.push_str(name);
                }
            }
        }
        out.push('\n');
    }
    out
}

/// The bare value of a typed call operand (`ptr addrspace(1) readonly %as` -> `%as`).
fn bare(operand: &str, ty: &str) -> Result<String, String> {
    let rest = operand.trim().strip_prefix(ty).ok_or_else(|| format!("Metal 262: operand {operand} is not a {ty}"))?;
    Ok(rest
        .split_whitespace()
        .filter(|w| !matches!(*w, "readonly" | "noundef" | "nocapture" | "captures(none)" | "nonnull" | "writeonly"))
        .collect::<Vec<_>>()
        .join(" "))
}

/// Returns the rewritten module and whether it uses the motion buffer.
pub(crate) fn rewrite(ll: &str, entry: &str, stage: &str) -> Result<(String, bool), String> {
    let is_motion_call = |l: &str| l.contains("call ") && is_motion_decl(l);
    if !ll.lines().any(is_motion_call) {
        return Ok((ll.to_string(), false));
    }
    if std::env::var_os("N48X_NOMOTION").is_some() {
        return Err("Metal 262: motion ray queries are switched off (N48X_NOMOTION)".into());
    }
    let label_of = |l: &str| -> Option<String> {
        let head = l.split(';').next().unwrap_or("").trim_end();
        (!l.starts_with(' ') && !l.starts_with('\t') && head.ends_with(':') && !head.contains(' '))
            .then(|| head.trim_end_matches(':').to_string())
    };
    let mut lines: Vec<String> = ll.lines().map(str::to_string).collect();
    let mut declares: Vec<String> = Vec::new();
    let mut serial = 0usize;
    let entry_head = format!("@{entry}(");
    while let Some(at_line) = lines.iter().position(|l| is_motion_call(l)) {
        // the enclosing function and the label of the block the call sits in
        let mut def_line = None;
        let mut label: Option<String> = None;
        for i in (0..at_line).rev() {
            if lines[i].trim_start().starts_with("define ") {
                def_line = Some(i);
                break;
            }
            if label.is_none() {
                label = label_of(&lines[i]);
            }
        }
        let def_line = def_line.ok_or("Metal 262: a motion intersect outside any function")?;
        if !lines[def_line].contains(&entry_head) {
            return Err("Metal 262: a motion intersect outside the entry function is not carried".into());
        }
        let orig = match label {
            Some(l) => format!("%{l}"),
            None => {
                // the unnamed first block: its number follows the unnamed parameters
                let def = &lines[def_line];
                let open = def.find(&entry_head).unwrap() + entry_head.len() - 1;
                let close = matching_paren(def, open).ok_or("Metal 262: entry parameter list unterminated")?;
                let params = def[open + 1..close].trim();
                let unnamed = if params.is_empty() {
                    0
                } else {
                    operands(params).iter().filter(|a| !a.rsplit(' ').next().is_some_and(|t| t.starts_with('%'))).count()
                };
                format!("%{unnamed}")
            }
        };
        let line = lines[at_line].clone();
        let at = line.find("@air.intersect.").unwrap();
        let open = line[at..].find('(').map(|e| at + e).ok_or("Metal 262: malformed motion intersect")?;
        let close = matching_paren(&line, open).ok_or("Metal 262: unterminated motion intersect")?;
        let tags: Vec<&str> = line[at + "@air.intersect.".len()..open].split('.').collect();
        if let Some(bad) = tags.iter().find(|t| !matches!(**t, "instancing" | "triangle_data" | "primitive_motion" | "instance_motion")) {
            return Err(format!("Metal 262: motion intersect with {bad} is not carried"));
        }
        let instancing = tags.contains(&"instancing");
        let triangle_data = tags.contains(&"triangle_data");
        let call_at = line[..at].rfind("call ").ok_or("Metal 262: motion intersect is not a call")?;
        let ret = line[call_at + 5..at].trim().to_string();
        let res = line[..call_at].split('=').next().map(str::trim).filter(|r| r.starts_with('%')).ok_or("Metal 262: motion intersect result is unused or unnamed")?.to_string();
        let mut args: Vec<String> = operands(&line[open + 1..close]).into_iter().map(str::to_string).collect();
        let want = if instancing { 21 } else { 19 };
        if args.len() != want {
            return Err(format!("Metal 262: motion intersect has {} arguments, not {want}", args.len()));
        }
        let time = args.remove(if instancing { 6 } else { 5 });
        if !instancing {
            args.insert(5, "i32 255".into());
            args.insert(18, "i1 false".into());
        }
        // args[6] is the intersection function table (rt72 refuses a real one for motion), args[7] the payload
        if !args[7].ends_with("null") {
            return Err("Metal 262: motion intersect with a payload is not carried".into());
        }
        if args[9] != "i32 0" {
            return Err("Metal 262: only default clockwise intersector winding is carried".into());
        }
        if args[11] != "i32 0" {
            return Err("Metal 262: geometry culling is not carried".into());
        }
        let p = format!("n48m{serial}");
        serial += 1;
        let mut values: Vec<(&str, String)> = vec![
            ("o", bare(&args[0], "<3 x float>")?),
            ("d", bare(&args[1], "<3 x float>")?),
            ("tmin", bare(&args[2], "float")?),
            ("tmax", bare(&args[3], "float")?),
            ("as", bare(&args[4], "ptr addrspace(1)")?),
            ("mask", bare(&args[5], "i32")?),
            ("time", bare(&time, "float")?),
            ("mb", "%n48mb".to_string()),
            ("entry", orig.clone()),
            ("res", res),
        ];
        const INTS: [&str; 9] = ["a9", "a10", "a11", "a12", "a13", "a14", "a15", "a16", "a17"];
        for (k, n) in INTS.iter().enumerate() {
            values.push((n, bare(&args[9 + k], "i32")?));
        }
        values.push(("a18", bare(&args[18], "i1")?));
        values.push(("a19", bare(&args[19], "i1")?));
        let (text, decl) = template(&ret, instancing, triangle_data);
        for d in decl {
            if !declares.contains(&d) {
                declares.push(d);
            }
        }
        let body = instantiate(&text, &p, &values);
        // the rest of the block now runs in <p>.fin: its successors' phis must name that block
        let mut targets: Vec<String> = Vec::new();
        for l in lines[at_line + 1..].iter() {
            if label_of(l).is_some() || l.trim() == "}" {
                break;
            }
            let mut rest = l.as_str();
            while let Some(i) = rest.find("label %") {
                let t = &rest[i + 7..];
                let end = t.find(|c: char| c == ',' || c == ' ' || c == ']').unwrap_or(t.len());
                targets.push(t[..end].to_string());
                rest = &t[end..];
            }
        }
        let end_of_fn = lines[def_line..].iter().position(|l| l.trim() == "}").map(|e| def_line + e).ok_or("Metal 262: entry function unterminated")?;
        for target in targets {
            let Some(tl) = (def_line..end_of_fn).find(|i| label_of(&lines[*i]).as_deref() == Some(target.as_str())) else { continue };
            let mut m = tl + 1;
            while m < end_of_fn && lines[m].contains(" = phi ") {
                lines[m] = lines[m].replace(&format!(", {orig} ]"), &format!(", %{p}.fin ]"));
                m += 1;
            }
        }
        let new_lines: Vec<String> = body.lines().map(str::to_string).collect();
        lines.splice(at_line..=at_line, new_lines);
    }
    let text = lines.join("\n") + "\n";
    // the intersect itself is gone; its declaration must go too (the ray-query lowering refuses motion names)
    let text = text
        .lines()
        .filter(|l| !(l.trim_start().starts_with("declare ") && is_motion_decl(l)))
        .collect::<Vec<_>>()
        .join("\n")
        + "\n";
    // entry parameter + argument metadata
    let def_at = text
        .lines()
        .position(|l| l.trim_start().starts_with("define ") && l.contains(&entry_head))
        .ok_or("Metal 262: entry definition not found")?;
    let mut lines: Vec<String> = text.lines().map(str::to_string).collect();
    let def = lines[def_at].clone();
    let open = def.find(&entry_head).unwrap() + entry_head.len() - 1;
    let close = matching_paren(&def, open).ok_or("Metal 262: entry parameter list unterminated")?;
    let params = def[open + 1..close].trim();
    let count = if params.is_empty() { 0 } else { operands(params).len() };
    lines[def_at] = format!(
        "{}{}ptr addrspace(1) %n48mb{}",
        &def[..close],
        if count == 0 { "" } else { ", " },
        &def[close..]
    );
    // metadata: !air.<stage> = !{!E}; !E = !{ptr @entry, !outs, !args}; !args = !{...}
    let node = |lines: &[String], id: &str| -> Option<(usize, String)> {
        let head = format!("{id} = ");
        lines.iter().enumerate().find(|(_, l)| l.starts_with(&head)).map(|(i, l)| (i, l[head.len()..].to_string()))
    };
    let refs = |body: &str| -> Vec<String> {
        body.split(|c: char| c == ',' || c == '{' || c == '}' || c.is_whitespace())
            .filter(|s| s.starts_with('!') && s.len() > 1 && s[1..].bytes().all(|b| b.is_ascii_digit()))
            .map(str::to_string)
            .collect()
    };
    let (_, root) = node(&lines, &format!("!air.{stage}")).ok_or("Metal 262: no stage metadata")?;
    let needle = format!("@{entry},");
    let entry_node = refs(&root)
        .into_iter()
        .filter_map(|id| node(&lines, &id))
        .find(|(_, body)| body.contains(&needle))
        .ok_or("Metal 262: entry has no stage metadata")?;
    let entry_refs = refs(&entry_node.1);
    let args_id = entry_refs.get(1).ok_or("Metal 262: entry has no argument list")?.clone();
    let (args_at, args_body) = node(&lines, &args_id).ok_or("Metal 262: argument list node missing")?;
    for id in refs(&args_body) {
        if let Some((_, body)) = node(&lines, &id) {
            if body.contains("!\"air.buffer\"") && body.contains(&format!("!\"air.location_index\", i32 {MOTION_SLOT},")) {
                return Err(format!("Metal 262: motion ray queries need buffer index {MOTION_SLOT}, which this shader uses itself"));
            }
        }
    }
    let max_id = lines
        .iter()
        .filter_map(|l| l.strip_prefix('!'))
        .filter_map(|l| l.split(' ').next())
        .filter_map(|n| n.parse::<u64>().ok())
        .max()
        .unwrap_or(0);
    let new_id = format!("!{}", max_id + 1);
    let inner = args_body.trim();
    let inner = inner.strip_prefix("!{").and_then(|s| s.strip_suffix('}')).ok_or("Metal 262: argument list has an unexpected shape")?;
    lines[args_at] = if inner.trim().is_empty() {
        format!("{args_id} = !{{{new_id}}}")
    } else {
        format!("{args_id} = !{{{inner}, {new_id}}}")
    };
    lines.push(format!(
        "{new_id} = !{{i32 {count}, !\"air.buffer\", !\"air.location_index\", i32 {MOTION_SLOT}, i32 1, !\"air.read\", !\"air.address_space\", i32 1, !\"air.arg_type_size\", i32 8, !\"air.arg_type_align_size\", i32 8, !\"air.arg_type_name\", !\"ulong\", !\"air.arg_name\", !\"n48mb\"}}"
    ));
    let mut text = lines.join("\n") + "\n";
    for d in declares {
        let head = d.split('(').next().unwrap_or(&d).to_string();
        if !text.lines().any(|l| l.starts_with(&head) && l[head.len()..].starts_with('(')) {
            text.push_str(&d);
            text.push('\n');
        }
    }
    if let Some(path) = std::env::var_os("N48X_M262_DUMP") {
        let _ = std::fs::write(path, &text);
    }
    Ok((text, true))
}

fn is_motion_decl(l: &str) -> bool {
    l.split("@air.intersect.").nth(1).is_some_and(|tail| {
        tail.split('(').next().unwrap_or("").split('.').any(|t| t == "primitive_motion" || t == "instance_motion")
    })
}
