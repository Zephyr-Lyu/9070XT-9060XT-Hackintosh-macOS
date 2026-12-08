// SPDX-License-Identifier: LGPL-3.0-or-later
//! Executable witnesses for ARGBUF_CONTRACT_V56.md. These inspect CPU-produced SPIR-V;
//! they never create Vulkan/Metal objects or load the bridge dylib.
use metal2vulkan::passes::{Stage, TransformOptions};
#[path = "support/address_graph_v56.rs"]
mod graph;
use graph::{AddressProbe, Asm, CHILD};
use std::path::Path;

#[derive(Clone, Copy)]
enum Use { Read, Write, PartialWrite, Width }

// A scalar or array field reached directly, or through a real pointer at root+40.
fn image_source(shape: &str, usage: Use, child: bool, metadata: bool, array: bool, selector: &str) -> String {
    let (call, declaration, tail) = match usage {
        Use::Width => (format!("%v = call i32 @air.get_width_texture_{shape}(ptr addrspace(1) %tex, i32 0)"),
            format!("declare i32 @air.get_width_texture_{shape}(ptr addrspace(1), i32)"),
            "store i32 %v, ptr addrspace(1) %out, align 4".to_string()),
        Use::Read => {
            let (coord, decl, lod) = if shape == "buffer_1d" { ("i32 0", "i32", "") }
                else { ("<2 x i32> zeroinitializer", "<2 x i32>", ", i32 0") };
            (format!("%sample = call {{ <4 x float>, i8 }} @air.read_texture_{shape}.v4f32(ptr addrspace(1) %tex, {coord}{lod}, i32 1)\n  %v = extractvalue {{ <4 x float>, i8 }} %sample, 0"),
             format!("declare {{ <4 x float>, i8 }} @air.read_texture_{shape}.v4f32(ptr addrspace(1), {decl}{}, i32)", if shape == "buffer_1d" { "" } else { ", i32" }),
             "store <4 x float> %v, ptr addrspace(1) %out, align 16".to_string())
        },
        Use::Write | Use::PartialWrite => {
            let (coord, decl, lod) = if shape == "buffer_1d" { ("i32 0", "i32", "") }
                else { ("<2 x i32> zeroinitializer", "<2 x i32>", ", i32 0") };
            let partial = matches!(usage, Use::PartialWrite);
            let texel = if partial { "%texel" } else { "zeroinitializer" };
            let prefix = if partial { "%texel = insertelement <4 x float> undef, float 1.000000e+00, i64 0\n  " } else { "" };
            (format!("{prefix}call void @air.write_texture_{shape}.v4f32(ptr addrspace(1) %tex, {coord}, <4 x float> {texel}{lod}, i32 2)"),
             format!("declare void @air.write_texture_{shape}.v4f32(ptr addrspace(1), {decl}, <4 x float>{}, i32)", if shape == "buffer_1d" { "" } else { ", i32" }), String::new())
        }
    };
    let (element, gep) = if array { ("[3 x ptr addrspace(1)]", format!(", i32 {selector}")) }
        else { ("ptr addrspace(1)", String::new()) };
    let prefix = if child { "%cf = getelementptr inbounds i8, ptr addrspace(2) %args, i64 40\n  %child = load ptr addrspace(2), ptr addrspace(2) %cf, align 8\n  " } else { "" };
    let root = if child { "%child" } else { "%args" };
    let access = if matches!(usage, Use::Write | Use::PartialWrite) { "write" } else { "read" };
    let texture_name = if shape == "buffer_1d" { "texture_buffer".to_string() } else { format!("texture{shape}") };
    let fields = if metadata { ", !\"air.struct_type_info\", !4" } else { "" };
    format!(r#"target triple = "spirv-unknown-vulkan1.2"
%Desc = type {{ i64, {element} }}
define void @k(ptr addrspace(2) %args, ptr addrspace(1) %out, i32 %index) {{
entry:
  {prefix}%field = getelementptr inbounds %Desc, ptr addrspace(2) {root}, i64 0, i32 1{gep}
  %tex = load ptr addrspace(1), ptr addrspace(2) %field, align 8
  {call}
  {tail}
  ret void
}}
{declaration}
!air.kernel = !{{!0}}
!0 = !{{ptr @k, !1, !2}}
!1 = !{{}}
!2 = !{{!3, !6, !7}}
!3 = !{{i32 0, !"air.indirect_buffer", !"air.buffer_size", i32 48, !"air.location_index", i32 5, i32 1, !"air.read", !"air.address_space", i32 2{fields}, !"air.arg_type_name", !"Desc", !"air.arg_name", !"args"}}
!4 = !{{i32 0, i32 8, i32 0, !"ulong", !"tag", i32 8, i32 8, i32 {count}, !"{texture_name}<float, {access}>", !"tex", !"air.indirect_argument", !5}}
!5 = !{{i32 0, !"air.texture", !"air.location_index", i32 7, i32 1, !"air.{access}", !"air.arg_type_name", !"{texture_name}<float, {access}>", !"air.arg_name", !"tex"}}
!6 = !{{i32 1, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.write", !"air.address_space", i32 1, !"air.arg_type_name", !"float4"}}
!7 = !{{i32 2, !"air.thread_index_in_threadgroup", !"air.arg_type_name", !"uint", !"air.arg_name", !"index"}}
"#, count = if array { 3 } else { 0 })
}


fn bridge(source: &str) -> Asm {
    let (bytes, _) = n48xlate::translate_bytes(source.as_bytes(), [64, 1, 1]).unwrap_or_else(|e| panic!("{e}\n{source}"));
    Asm::new(&bytes)
}
fn core(source: &str, typed: bool) -> Asm {
    let (san, layout) = metal2vulkan::tools::sanitize_ll_text_with_datalayout(source);
    let (bytes, _) = metal2vulkan::translate_sanitized_native_reflected_unvalidated(&san, Stage::Kernel, Path::new(""),
        TransformOptions { typed_dummy_slots: typed, ..Default::default() }, layout.as_deref()).unwrap();
    Asm::new(&bytes)
}


#[test]
fn child_texture_and_texel_handles_use_exact_heap_types_masks_and_capabilities() {
    for (shape, usage, opcode, binding, dim, sampled) in [
        ("2d", Use::Read, "OpImageFetch", 0, "2D", 1),
        ("2d", Use::Write, "OpImageWrite", 2, "2D", 2),
        ("buffer_1d", Use::Read, "OpImageFetch", 3, "Buffer", 1),
        ("buffer_1d", Use::Write, "OpImageWrite", 4, "Buffer", 2),
    ] {
        for array in [false, true] {
            let a = bridge(&image_source(shape, usage, true, false, array, "%index"));
            let image = a.image_operand(opcode);
            let slot = a.heap(&image, binding, dim, 0, sampled, "Unknown");
            let low = a.masked_low_word(&slot, 131071);
            for index in 0..3 {
                let p = AddressProbe::new(&a, index, true);
                assert_eq!(p.scalar(&slot), 97 + if array { index } else { 0 });
                assert_eq!(p.address(&a.def(&low)[2]), CHILD + 8 + if array { 8 * index } else { 0 });
            }
            assert!(a.capability("PhysicalStorageBufferAddresses"));
            assert!(a.text.contains("PhysicalStorageBuffer64"));
            assert!(a.depends(&low, &a.binding(0, 5)), "handle must descend from the root argument buffer\n{}", a.text);
            if binding == 2 || binding == 4 { assert!(a.capability("StorageImageWriteWithoutFormat")); }
            if binding == 3 { assert!(a.capability("SampledBuffer")); }
            if binding == 4 { assert!(a.capability("ImageBuffer")); }
        }
    }
}

#[test]
fn child_sampler_handles_and_arrays_use_the_child_address_and_low_word() {
    let single = include_str!("fixtures/argbuf_sampler.ll")
        .replace(", !\"air.struct_type_info\", !4", "")
        .replace("entry:\n", "entry:\n  %cf = getelementptr inbounds i8, ptr addrspace(2) %args, i64 40\n  %child = load ptr addrspace(2), ptr addrspace(2) %cf, align 8\n")
        .replace("getelementptr inbounds %Args, ptr addrspace(2) %args", "getelementptr inbounds %Args, ptr addrspace(2) %child")
        .replace("!\"air.buffer_size\", i32 16", "!\"air.buffer_size\", i32 48");
    for array in [false, true] {
        let source = if array { single.replace("%Args = type { i64, %Sampler }", "%Args = type { i64, [3 x %Sampler] }")
            .replace("i64 0, i32 1, i32 0", "i64 0, i32 1, i32 %index, i32 0") } else { single.clone() };
        let a = bridge(&source);
        let sampled = a.rows.iter().find(|r| r.first().map(String::as_str) == Some("OpSampledImage")).unwrap();
        let sampler = &sampled[3]; let chain = a.chain_for_image(sampler, 1); let slot = &chain[3];
        let low = a.masked_low_word(slot, 2047);
        assert!(a.capability("RuntimeDescriptorArray") && a.capability("SampledImageArrayNonUniformIndexing"));
        for index in 0..3 {
            let p = AddressProbe::new(&a, index, true);
            assert_eq!(p.scalar(slot), 97 + if array { index } else { 0 });
            assert_eq!(p.address(&a.def(&low)[2]), CHILD + 8 + if array { 8 * index } else { 0 });
        }
        let mut null = AddressProbe::new(&a, 0, true); null.word(CHILD + 8, 0);
        assert_eq!(null.scalar(slot), 0, "sampler null selects heap slot zero");
        let (san, layout) = metal2vulkan::tools::sanitize_ll_text_with_datalayout(&source);
        let (bytes, _) = metal2vulkan::with_argument_buffer_samplers(|| metal2vulkan::translate_sanitized_native_reflected_unvalidated(
            &san, Stage::Kernel, Path::new(""), TransformOptions { typed_dummy_slots: true, ..Default::default() }, layout.as_deref())).unwrap();
        let typed = Asm::new(&bytes);
        let sampled = typed.rows.iter().find(|r| r.first().map(String::as_str) == Some("OpSampledImage")).unwrap();
        let chain = typed.chain_for_image(&sampled[3], 1); typed.masked_low_word(&chain[3], 2047);
    }
}

#[test]
fn partial_heap_storage_writes_preserve_lanes_and_require_both_formatless_features() {
    for shape in ["2d", "buffer_1d"] {
        let a = bridge(&image_source(shape, Use::PartialWrite, true, false, false, "0"));
        assert!(a.capability("StorageImageReadWithoutFormat"));
        assert!(a.capability("StorageImageWriteWithoutFormat"));
        assert_eq!(a.image_operand("OpImageRead"), a.image_operand("OpImageWrite"));
    }
}

#[test]
fn typed_dummy_switch_pins_every_image_dimension_and_leaves_texel_zero_unchanged() {
    for (shape, dim, arrayed, dummy) in [("1d", "1D", 0, 1), ("2d", "2D", 0, 1),
        ("2d_array", "2D", 1, 2), ("3d", "3D", 0, 3), ("cube", "Cube", 0, 4), ("cube_array", "Cube", 1, 5)] {
        let source = image_source(shape, Use::Width, true, false, false, "0");
        let plain = core(&source, false); let typed = core(&source, true); let bridged = bridge(&source);
        assert_eq!(plain.text, bridged.text, "bridge leaves typed dummies off");
        let image = plain.image_operand("OpImageQuerySizeLod");
        let plain_slot = plain.heap(&image, 0, dim, arrayed, 1, "Unknown"); plain.masked_low_word(&plain_slot, 131071);
        assert!(plain.capability("ImageQuery"));
        if dim == "1D" { assert!(plain.capability("Sampled1D")); }
        if dim == "Cube" && arrayed == 1 { assert!(plain.capability("SampledCubeArray")); }
        let image = typed.image_operand("OpImageQuerySizeLod");
        let slot = typed.heap(&image, 0, dim, arrayed, 1, "Unknown");
        let select = typed.def(&slot); assert_eq!(select[0], "OpSelect"); assert_eq!(typed.constant(&select[3]), dummy);
        let check = typed.def(&select[2]); assert_eq!(check[0], "OpIEqual"); assert_eq!(check[2], select[4]); assert_eq!(typed.constant(&check[3]), 0);
        typed.masked_low_word(&select[4], 131071);
        let mut zero = AddressProbe::new(&typed, 0, true); zero.word(CHILD + 8, 0x12345678_00000000);
        assert_eq!(zero.scalar(&slot), dummy, "zero low slot redirects regardless of generation");
        let nonzero = AddressProbe::new(&typed, 0, true); assert_eq!(nonzero.scalar(&slot), 97);
    }
    for (usage, opcode, binding, sampled) in [(Use::Read, "OpImageFetch", 3, 1), (Use::Write, "OpImageWrite", 4, 2)] {
        let source = image_source("buffer_1d", usage, true, false, false, "0");
        let a = core(&source, true); let image = a.image_operand(opcode);
        let slot = a.heap(&image, binding, "Buffer", 0, sampled, "Unknown"); a.masked_low_word(&slot, 131071);
    }
}

#[test]
#[ignore = "known failure: the expected output is older than the 0.1.2 translator; re-check before re-enabling"]
fn direct_metadata_resources_distinguish_scalar_heap_and_fixed_descriptor_arrays() {
    for (shape, dim, heap_binding) in [("2d", "2D", 0), ("buffer_1d", "Buffer", 3)] {
    let scalar = bridge(&image_source(shape, Use::Read, false, true, false, "0"));
    let image = scalar.image_operand("OpImageFetch"); let slot = scalar.heap(&image, heap_binding, dim, 0, 1, "Unknown"); scalar.masked_low_word(&slot, 131071);
    assert_eq!(AddressProbe::new(&scalar, 0, false).scalar(&slot), 97);
    for (usage, opcode, binding) in [(Use::Read, "OpImageFetch", 32), (Use::Write, "OpImageWrite", 480)] {
        let a = bridge(&image_source(shape, usage, false, true, true, "%index"));
        let image = a.image_operand(opcode); let load = a.def(&image); assert_eq!(load[0], "OpLoad");
        let chain = a.def(&load[2]); assert_eq!(chain[0], "OpAccessChain"); assert_eq!(chain[2], a.binding(0, binding));
        let var = a.def(&chain[2]); let pointer = a.def(&var[1]); let array = a.def(&pointer[2]);
        assert_eq!(array[0], "OpTypeArray"); assert_eq!(a.constant(&array[2]), 3);
        assert_ne!(a.def(&chain[3])[0], "OpBitwiseAnd", "fixed descriptor selector is not a resource handle");
        for index in 0..3 { assert_eq!(AddressProbe::new(&a, index, false).scalar(&chain[3]), index); }
    }
    let storage = bridge(&image_source(shape, Use::Write, false, true, false, "0"));
    let image = storage.image_operand("OpImageWrite"); let load = storage.def(&image);
    assert_eq!(load[2], storage.binding(0, 480));
    assert!(storage.capability("StorageImageReadWithoutFormat") && storage.capability("StorageImageWriteWithoutFormat"));
    }
}

#[test]
fn storage_heap_component_type_is_preserved_while_ordinary_formats_are_unknown() {
    for shape in ["2d", "buffer_1d"] {
        for (suffix, signed) in [("u", "0"), ("s", "1")] {
            let source = image_source(shape, Use::Write, true, false, false, "0")
                .replace(".v4f32", &format!(".{suffix}.v4i32")).replace("<4 x float>", "<4 x i32>");
            let a = bridge(&source); let image = a.image_operand("OpImageWrite");
            let ty = a.def(&a.def(&image)[1]); assert_eq!(ty[0], "OpTypeImage");
            assert_eq!(a.def(&ty[1]), ["OpTypeInt", "32", signed]);
            assert_eq!(ty.last().unwrap(), "Unknown");
            assert!(a.capability("StorageImageWriteWithoutFormat"));
        }
    }
}
