// SPDX-License-Identifier: LGPL-3.0-or-later
//! Shared CPU-only expression checks for Task 6 contract probes.
#![allow(dead_code)]
use std::collections::{HashMap, HashSet};
use std::path::Path;

pub struct Asm { pub text: String, pub defs: HashMap<String, Vec<String>>, pub rows: Vec<Vec<String>> }
impl Asm {
    pub fn new(bytes: &[u8]) -> Self {
        static NEXT: std::sync::atomic::AtomicU64 = std::sync::atomic::AtomicU64::new(0);
        let dir = Path::new(env!("CARGO_MANIFEST_DIR")).join("../target/contract-validation")
            .join(format!("{}-{}", std::process::id(), NEXT.fetch_add(1, std::sync::atomic::Ordering::Relaxed)));
        std::fs::create_dir_all(&dir).unwrap();
        let text = metal2vulkan::disassemble(bytes).unwrap();
        metal2vulkan::tools::spirv_val_bytes(bytes, &dir).unwrap_or_else(|e| panic!("{e}\n{text}"));
        std::fs::remove_dir_all(&dir).unwrap();
        let mut defs = HashMap::new();
        let mut rows = Vec::new();
        for line in text.lines() {
            let words: Vec<String> = line.split_whitespace().map(str::to_string).collect();
            if words.get(1).map(String::as_str) == Some("=") { defs.insert(words[0].clone(), words[2..].to_vec()); rows.push(words[2..].to_vec()); }
            else { rows.push(words); }
        }
        Self { text, defs, rows }
    }
    pub fn def(&self, id: &str) -> &[String] { self.defs.get(id).unwrap_or_else(|| panic!("undefined {id}\n{}", self.text)) }
    pub fn decorated(&self, id: &str, name: &str, value: &str) -> bool {
        self.rows.iter().any(|r| r.iter().map(String::as_str).eq(["OpDecorate", id, name, value]))
    }
    pub fn binding(&self, set: u32, binding: u32) -> String {
        self.defs.keys().find(|id| self.decorated(id, "DescriptorSet", &set.to_string()) && self.decorated(id, "Binding", &binding.to_string()))
            .unwrap_or_else(|| panic!("missing set{set} binding{binding}\n{}", self.text)).clone()
    }
    pub fn constant(&self, id: &str) -> u64 { let d = self.def(id); assert_eq!(d[0], "OpConstant"); d[2].parse().unwrap() }
    pub fn capability(&self, name: &str) -> bool { self.rows.iter().any(|r| r.iter().map(String::as_str).eq(["OpCapability", name])) }
    pub fn image_operand(&self, opcode: &str) -> String {
        let row = self.rows.iter().find(|r| r.first().map(String::as_str) == Some(opcode)).unwrap_or_else(|| panic!("missing {opcode}\n{}", self.text));
        row[if opcode == "OpImageWrite" { 1 } else { 2 }].clone()
    }
    pub fn chain_for_image(&self, image: &str, binding: u32) -> &[String] {
        let load = self.def(image); assert_eq!(load[0], "OpLoad", "{}", self.text);
        let chain = self.def(&load[2]); assert_eq!(chain[0], "OpAccessChain", "{}", self.text);
        assert_eq!(chain[2], self.binding(2, binding));
        assert!(self.decorated(image, "NonUniform", "") || self.rows.iter().any(|r| r.iter().map(String::as_str).eq(["OpDecorate", image, "NonUniform"])));
        chain
    }
    pub fn heap(&self, image: &str, binding: u32, dim: &str, arrayed: u32, sampled: u32, format: &str) -> String {
        let chain = self.chain_for_image(image, binding);
        let var = self.def(&chain[2]); let pointer = self.def(&var[1]);
        assert_eq!(&pointer[..2], &["OpTypePointer", "UniformConstant"]);
        let array = self.def(&pointer[2]); assert_eq!(array[0], "OpTypeRuntimeArray");
        let ty = self.def(&array[1]);
        assert_eq!(ty[0], "OpTypeImage"); assert_eq!(&ty[2..], &[dim, "0", &arrayed.to_string(), "0", &sampled.to_string(), format]);
        assert!(self.capability("RuntimeDescriptorArray"));
        assert!(self.capability("SampledImageArrayNonUniformIndexing"));
        let capability = match binding { 2 => "StorageImageArrayNonUniformIndexing", 3 => "UniformTexelBufferArrayNonUniformIndexing", 4 => "StorageTexelBufferArrayNonUniformIndexing", _ => "SampledImageArrayNonUniformIndexing" };
        assert!(self.capability(capability), "{}", self.text);
        assert!(self.text.contains("SPV_EXT_descriptor_indexing"));
        chain[3].clone()
    }
    pub fn masked_low_word(&self, slot: &str, mask: u64) -> String {
        let and = self.def(slot); assert_eq!(and[0], "OpBitwiseAnd", "{}", self.text);
        assert_eq!(self.constant(&and[3]), mask);
        let load = self.def(&and[2]); assert_eq!(load[0], "OpLoad");
        assert_eq!(self.def(&load[1]), ["OpTypeInt", "32", "0"]);
        and[2].clone()
    }
    pub fn depends(&self, id: &str, wanted: &str) -> bool {
        let mut stack = vec![id]; let mut seen = HashSet::new();
        while let Some(id) = stack.pop() {
            if id == wanted { return true; }
            if !seen.insert(id) { continue; }
            if let Some(d) = self.defs.get(id) { stack.extend(d.iter().filter(|x| x.starts_with('%')).map(String::as_str)); }
        }
        false
    }
}


// Interpret only the integer/pointer expression feeding a heap access. This is not a
// shader emulator: unexpected operations fail the test. Distinct seeded words catch
// a wrong buffer, pointer hop, member offset, array stride, high word, or slot mask.
pub const ROOT: u64 = 0x100000;
pub const CHILD: u64 = 0x00000002_00001000;
pub const OUTPUT: u64 = 0x200000;
pub const ADDRESS_TABLE: u64 = 0x300000;
#[derive(Clone)]
pub struct AddressProbe<'a> {
    pub asm: &'a Asm,
    pub index: u64,
    pub memory: HashMap<u64, u8>,
    locals: HashMap<String, Vec<u64>>,
}
impl<'a> AddressProbe<'a> {
    pub fn empty(asm: &'a Asm, index: u64) -> Self {
        Self { asm, index, memory: HashMap::new(), locals: HashMap::new() }
    }
    pub fn new(asm: &'a Asm, index: u64, child: bool) -> Self {
        let mut p = Self::empty(asm, index);
        p.word(ROOT + 40, CHILD);
        for i in 0..3 { p.word((if child { CHILD } else { ROOT }) + 8 + 8 * i, 0xaabbccdd_00020000 + 97 + i); }
        p
    }
    pub fn word(&mut self, address: u64, value: u64) { for (i, byte) in value.to_le_bytes().iter().enumerate() { self.memory.insert(address + i as u64, *byte); } }
    pub fn bits(&self, ty: &str) -> u32 { let d = self.asm.def(ty); assert!(matches!(d[0].as_str(), "OpTypeInt" | "OpTypeFloat")); d[1].parse().unwrap() }
    pub fn scalar(&self, id: &str) -> u64 { let v = self.value(id); assert_eq!(v.len(), 1); v[0] }
    pub fn value(&self, id: &str) -> Vec<u64> {
        if let Some(value) = self.locals.get(id) { return value.clone(); }
        let d = self.asm.def(id); let arg = |n: usize| self.scalar(d[n].as_str());
        let scalar = match d[0].as_str() {
            "OpConstant" => d[2].parse().unwrap(), "OpConstantNull" => 0,
            "OpIAdd" => arg(2).wrapping_add(arg(3)), "OpISub" => arg(2).wrapping_sub(arg(3)),
            "OpIMul" => arg(2).wrapping_mul(arg(3)), "OpUDiv" => arg(2) / arg(3),
            "OpShiftLeftLogical" => arg(2) << arg(3), "OpShiftRightLogical" => arg(2) >> arg(3),
            "OpBitwiseAnd" => arg(2) & arg(3), "OpBitwiseOr" => arg(2) | arg(3),
            "OpIEqual" => u64::from(arg(2) == arg(3)),
            "OpINotEqual" => u64::from(arg(2) != arg(3)),
            "OpSelect" => if arg(2) != 0 { arg(3) } else { arg(4) },
            "OpCopyObject" | "OpUConvert" | "OpSConvert" => arg(2),
            "OpCompositeConstruct" => return d[2..].iter().flat_map(|id| self.value(id)).collect(),
            "OpCompositeExtract" => self.value(&d[2])[d[3].parse::<usize>().unwrap()],
            "OpFunctionCall" => return self.call(&d[2], &d[3..]),
            "OpBitcast" => {
                let input = self.value(&d[2]); let target = self.asm.def(&d[1]);
                if target[0] == "OpTypeVector" {
                    let bits = self.bits(&target[1]);
                    return (0..target[2].parse::<u32>().unwrap()).map(|i| (input[0] >> (bits * i)) & ((1u64 << bits) - 1)).collect();
                }
                input.iter().enumerate().fold(0, |value, (i, lane)| value | (lane << (32 * i)))
            },
            "OpLoad" => {
                if self.asm.decorated(&d[2], "BuiltIn", "LocalInvocationIndex") { return vec![self.index]; }
                let address = self.address(&d[2]); let ty = self.asm.def(&d[1]);
                let (bits, lanes) = if ty[0] == "OpTypeVector" { (self.bits(&ty[1]), ty[2].parse::<usize>().unwrap()) } else { (self.bits(&d[1]), 1) };
                return (0..lanes).map(|lane| (0..bits / 8).fold(0, |value, i| {
                    let byte_address = address + lane as u64 * u64::from(bits / 8) + u64::from(i);
                    let byte = self.memory.get(&byte_address).unwrap_or_else(|| panic!("unseeded memory {byte_address:#x} from {id}: {d:?}\n{}", self.asm.text));
                    value | (u64::from(*byte) << (i * 8))
                })).collect();
            },
            _ => panic!("unexpected address value {id}: {d:?}\n{}", self.asm.text),
        };
        vec![scalar]
    }
    // The core wraps physical scalar loads in tiny null-checked functions. Follow
    // their actual condition, predecessor-sensitive phi and returned expression;
    // never evaluate the load on the null branch. Loops/effects are unsupported.
    fn call(&self, function: &str, arguments: &[String]) -> Vec<u64> {
        let lines: Vec<Vec<&str>> = self.asm.text.lines().map(|l| l.split_whitespace().collect()).collect();
        let begin = lines.iter().position(|r| r.len() >= 3 && r[0] == function && r[1] == "=" && r[2] == "OpFunction").unwrap();
        let end = (begin + 1..lines.len()).find(|i| lines[*i].first() == Some(&"OpFunctionEnd")).unwrap();
        let body = &lines[begin + 1..end];
        let parameters: Vec<&str> = body.iter().filter(|r| r.get(2) == Some(&"OpFunctionParameter")).map(|r| r[0]).collect();
        assert_eq!(parameters.len(), arguments.len());
        let mut scope = self.clone();
        for (parameter, argument) in parameters.into_iter().zip(arguments) {
            scope.locals.insert(parameter.to_string(), self.value(argument));
        }
        let labels: HashMap<&str, usize> = body.iter().enumerate().filter(|(_, r)| r.get(2) == Some(&"OpLabel"))
            .map(|(i, r)| (r[0], i)).collect();
        let (mut at, mut current, mut previous) = (0, "", "");
        for _ in 0..100 {
            let row = &body[at];
            let op = if row.get(1) == Some(&"=") { row[2] } else { row[0] };
            match op {
                "OpFunctionParameter" => (),
                "OpLabel" => current = row[0],
                "OpSelectionMerge" => (),
                "OpBranch" | "OpBranchConditional" => {
                    let target = if op == "OpBranch" { row[1] }
                        else if scope.scalar(row[1]) != 0 { row[2] } else { row[3] };
                    previous = current;
                    at = labels[target];
                    continue;
                },
                "OpPhi" => {
                    let incoming = row[4..].chunks_exact(2).find(|pair| pair[1] == previous).unwrap();
                    scope.locals.insert(row[0].to_string(), scope.value(incoming[0]));
                },
                "OpReturnValue" => return scope.value(row[1]),
                "OpINotEqual" | "OpConvertUToPtr" | "OpAccessChain" | "OpInBoundsAccessChain" | "OpLoad" => (),
                _ => panic!("unexpected checked-load helper instruction {row:?}"),
            }
            at += 1;
        }
        panic!("checked-load helper did not return");
    }
    pub fn address(&self, id: &str) -> u64 {
        let d = self.asm.def(id);
        match d[0].as_str() {
            "OpVariable" => {
                assert!(self.asm.decorated(id, "DescriptorSet", "0"), "unexpected descriptor set for {id}");
                for (binding, address) in [("5", ROOT), ("0", OUTPUT), ("640", ADDRESS_TABLE)] {
                    if self.asm.decorated(id, "Binding", binding) { return address; }
                }
                panic!("unexpected descriptor root {id}");
            },
            "OpConvertUToPtr" => self.scalar(&d[2]),
            "OpCopyObject" | "OpBitcast" => self.address(&d[2]),
            "OpAccessChain" | "OpInBoundsAccessChain" => {
                let mut address = self.address(&d[2]);
                let base = self.asm.def(&d[2]); let pointer = self.asm.def(&base[1]); let mut ty = pointer[2].as_str();
                for index in &d[3..] {
                    let index = self.scalar(index); let def = self.asm.def(ty);
                    match def[0].as_str() {
                        "OpTypeStruct" => {
                            let offset = self.asm.rows.iter().find(|r| r.len() == 5 && r[0] == "OpMemberDecorate" && r[1] == ty && r[2] == index.to_string() && r[3] == "Offset").unwrap();
                            address += offset[4].parse::<u64>().unwrap(); ty = &def[1 + index as usize];
                        },
                        "OpTypeArray" | "OpTypeRuntimeArray" => {
                            let stride = self.asm.rows.iter().find(|r| r.len() == 4 && r[0] == "OpDecorate" && r[1] == ty && r[2] == "ArrayStride").unwrap();
                            address += index * stride[3].parse::<u64>().unwrap(); ty = &def[1];
                        },
                        "OpTypeVector" => { address += index * u64::from(self.bits(&def[1]) / 8); ty = &def[1]; },
                        _ => panic!("unexpected pointer aggregate {ty}: {def:?}"),
                    }
                }
                address
            },
            _ => panic!("unexpected pointer {id}: {d:?}\n{}", self.asm.text),
        }
    }
}

