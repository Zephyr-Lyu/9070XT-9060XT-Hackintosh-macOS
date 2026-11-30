// SPDX-License-Identifier: LGPL-3.0-or-later
//! CPU witnesses for real device pointers and inline data in argument-buffer memory.
//! The assertions follow the emitted SPIR-V address/value graph; no device is created.

#[path = "support/address_graph_v56.rs"]
mod graph;
use graph::{AddressProbe, Asm, ADDRESS_TABLE, CHILD, OUTPUT, ROOT};
use std::collections::BTreeMap;

fn translate(source: &str) -> Asm {
    let (bytes, _) = n48xlate::translate_bytes(source.as_bytes(), [64, 1, 1])
        .unwrap_or_else(|error| panic!("{error}\n{source}"));
    Asm::new(&bytes)
}

fn probe(asm: &Asm, index: u64, child: bool) -> AddressProbe<'_> {
    let mut p = AddressProbe::empty(asm, index);
    if child { p.word(ROOT + 40, CHILD); }
    p
}

// Follow each output store's actual pointer and value. The sparse byte map deliberately
// contains only the expected source locations: a wrong offset or truncated device
// address either reads missing bytes or produces a different exact output.
fn assert_stored_bytes(p: &AddressProbe<'_>, expected: &[u8]) {
    let mut writes = BTreeMap::new();
    for row in p.asm.rows.iter().filter(|r| r.first().map(String::as_str) == Some("OpStore")) {
        let address = p.address(&row[1]);
        let value = p.value(&row[2]);
        let definition = p.asm.def(&row[2]);
        let ty = p.asm.def(&definition[1]);
        let bits = if ty[0] == "OpTypeVector" { p.bits(&ty[1]) } else { p.bits(&definition[1]) };
        for (lane, value) in value.iter().enumerate() {
            for byte in 0..bits / 8 {
                assert!(writes.insert(address + lane as u64 * u64::from(bits / 8) + u64::from(byte),
                    (value >> (8 * byte)) as u8).is_none(), "unexpected overlapping stores");
            }
        }
    }
    let expected: BTreeMap<_, _> = expected.iter().enumerate()
        .map(|(offset, byte)| (OUTPUT + offset as u64, *byte)).collect();
    assert_eq!(writes, expected, "{}", p.asm.text);
}

fn assert_physical_address_model(asm: &Asm) {
    assert!(asm.capability("PhysicalStorageBufferAddresses"), "{}", asm.text);
    assert!(asm.capability("Int64"), "{}", asm.text);
    assert!(asm.rows.iter().any(|r| r.iter().map(String::as_str)
        .eq(["OpMemoryModel", "PhysicalStorageBuffer64", "GLSL450"])), "{}", asm.text);
}

fn source(body: &str, types: &str, child: bool) -> String {
    let prefix = if child {
        "%child_field = getelementptr inbounds i8, ptr addrspace(2) %args, i64 40\n  \
         %child = load ptr addrspace(2), ptr addrspace(2) %child_field, align 8\n  "
    } else { "" };
    let body = body.replace("ROOT", if child { "%child" } else { "%args" });
    format!(r#"target triple = "spirv-unknown-vulkan1.2"
{types}
define void @k(ptr addrspace(2) %args, ptr addrspace(1) %out, i32 %index) {{
entry:
  {prefix}{body}
  ret void
}}
!air.kernel = !{{!0}}
!0 = !{{ptr @k, !1, !2}}
!1 = !{{}}
!2 = !{{!3, !4, !5}}
!3 = !{{i32 0, !"air.indirect_buffer", !"air.buffer_size", i32 48, !"air.location_index", i32 5, i32 1, !"air.read", !"air.address_space", i32 2, !"air.arg_type_name", !"Args", !"air.arg_name", !"args"}}
!4 = !{{i32 1, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.write", !"air.address_space", i32 1, !"air.arg_type_name", !"uint", !"air.arg_name", !"out"}}
!5 = !{{i32 2, !"air.thread_index_in_threadgroup", !"air.arg_type_name", !"uint", !"air.arg_name", !"index"}}
"#)
}

fn pointer_array(child: bool) -> String {
    source(r#"%field = getelementptr inbounds %Args, ptr addrspace(2) ROOT, i64 0, i32 1, i32 %index
  %pointer = load ptr addrspace(1), ptr addrspace(2) %field, align 8
  %element = getelementptr inbounds i32, ptr addrspace(1) %pointer, i64 2
  %value = load i32, ptr addrspace(1) %element, align 4
  store i32 %value, ptr addrspace(1) %out, align 4"#,
        "%Args = type { i64, [3 x ptr addrspace(1)] }", child)
}

fn nested_inline(child: bool) -> String {
    source(r#"%left_field = getelementptr inbounds %Args, ptr addrspace(2) ROOT, i64 0, i32 1, i32 0
  %left = load i32, ptr addrspace(2) %left_field, align 4
  %scale_field = getelementptr inbounds %Args, ptr addrspace(2) ROOT, i64 0, i32 1, i32 1
  %scale = load float, ptr addrspace(2) %scale_field, align 4
  %bits = bitcast float %scale to i32
  %right_field = getelementptr inbounds %Args, ptr addrspace(2) ROOT, i64 0, i32 1, i32 2, i32 %index
  %right = load i32, ptr addrspace(2) %right_field, align 4
  %sum = add i32 %left, %right
  %value = add i32 %sum, %bits
  store i32 %value, ptr addrspace(1) %out, align 4"#,
        "%Args = type { i64, %Inner }\n%Inner = type { i32, float, [2 x i32] }", child)
}

const SERIALIZE_BOUND_POINTER: &str = r#"target triple = "spirv-unknown-vulkan1.2"
define void @k(ptr addrspace(1) %out, ptr addrspace(1) %source) {
entry:
  store ptr addrspace(1) %source, ptr addrspace(1) %out, align 8
  ret void
}
!air.kernel = !{!0}
!0 = !{ptr @k, !1, !2}
!1 = !{}
!2 = !{!3, !4}
!3 = !{i32 0, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.write", !"air.address_space", i32 1, !"air.arg_type_name", !"ulong", !"air.arg_name", !"out"}
!4 = !{i32 1, !"air.buffer", !"air.location_index", i32 2, i32 1, !"air.read", !"air.address_space", i32 1, !"air.arg_type_name", !"char", !"air.arg_name", !"source"}
"#;

#[test]
fn pointer_arrays_load_full_addresses_at_eight_byte_stride_direct_and_through_parent() {
    for child in [false, true] {
        let asm = translate(&pointer_array(child));
        assert_physical_address_model(&asm);
        for selected in 0..3 {
            let mut p = probe(&asm, selected, child);
            for index in 0..3 {
                let pointer = 0x12345678_00001000 + index * 0x10000;
                p.word((if child { CHILD } else { ROOT }) + 8 + 8 * index, pointer);
                p.word(pointer + 8, 701 + 17 * index);
            }
            assert_stored_bytes(&p, &(701u32 + 17 * selected as u32).to_le_bytes());
        }
    }
}

#[test]
fn nested_inline_members_keep_exact_integer_float_and_array_offsets() {
    for child in [false, true] {
        let asm = translate(&nested_inline(child));
        if child { assert_physical_address_model(&asm); }
        for selected in 0..2 {
            let mut p = probe(&asm, selected, child);
            let base = if child { CHILD } else { ROOT };
            p.word(base + 8, (u64::from(1.25f32.to_bits()) << 32) | 17);
            p.word(base + 16, (47u64 << 32) | 31);
            let expected = 17u32 + if selected == 0 { 31 } else { 47 } + 1.25f32.to_bits();
            assert_stored_bytes(&p, &expected.to_le_bytes());
        }
    }
}

#[test]
fn serialized_direct_and_array_ref_addresses_use_table_i_and_32_plus_i() {
    for (type_name, slot) in [("char", 2), ("array_ref<void>", 34)] {
        let asm = translate(&SERIALIZE_BOUND_POINTER.replace("!\"char\"", &format!("!\"{type_name}\"")));
        let mut p = probe(&asm, 0, false);
        let address = 0xaabbccdd_12345678u64;
        p.word(ADDRESS_TABLE + 8 * slot, address);
        assert_stored_bytes(&p, &address.to_le_bytes());
    }
}

#[test]
fn null_loaded_device_pointer_and_null_parent_reads_take_zero_return_branch() {
    for child in [false, true] {
        let asm = translate(&pointer_array(child));
        let mut p = probe(&asm, 1, child);
        p.word((if child { CHILD } else { ROOT }) + 16, 0);
        assert_stored_bytes(&p, &0u32.to_le_bytes());
        if child {
            // No child or pointee bytes are seeded: following a null-derived
            // address instead of the actual checked-load branch must fail.
            let mut p = probe(&asm, 1, false);
            p.word(ROOT + 40, 0);
            assert_stored_bytes(&p, &0u32.to_le_bytes());
        }
    }
    let asm = translate(&nested_inline(true));
    let mut p = probe(&asm, 1, false);
    p.word(ROOT + 40, 0);
    assert_stored_bytes(&p, &0u32.to_le_bytes());
}
