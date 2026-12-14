//! armlift: lifts the DS programs to C, one function per basic block.
//! usage: armlift arm9|arm7 <extracted dir> <outdir> [seeds]  generate C (arm9: the program and every overlay)
//!        armlift cc <objdir> <clang flags and .c files>       compile them with clang, several at a time
//!        armlift --one <hex> <hexaddr> [thumb] [arm7]        print the C for one instruction (Thumb pair: second half in the high 16 bits)
//!
//! Code is found by following control flow from the entry point, function prologues, pointers and jump tables, in ARM and Thumb
//! state. Finding too much is harmless: the two states have their own tables, and data taken for code is never jumped to.
mod lift;
use std::{collections::{BTreeMap, BTreeSet}, fmt::Write as _, fs, path::Path, process::exit};

const BLOCKS_PER_FILE: usize = 1500;
/// ARM9 overlays that are not lifted: their code is changed while the game runs (decrypted in place), so the runtime interprets it.
const INTERPRETED: &[i32] = &[2];

fn die(what: &str) -> ! { eprintln!("{what}"); exit(1) }
fn read(p: &Path) -> Vec<u8> { fs::read(p).unwrap_or_else(|e| die(&format!("{}: {e}", p.display()))) }
fn u32le(d: &[u8], o: usize) -> u32 { u32::from_le_bytes(d[o..o + 4].try_into().unwrap()) }

struct Region { base: u32, data: Vec<u8> }

/// An instruction address with its state (true = Thumb).
type Key = (bool, u32);

/// Code that is loaded together: a program (with its autoload blocks) or one overlay.
struct Module {
    name: String,
    overlay: i32,
    regions: Vec<Region>,
    insns: BTreeMap<Key, lift::Lifted>,
    leaders: BTreeSet<Key>,
    work: Vec<Key>,
    v4: bool,
}

impl Module {
    fn new(name: &str, overlay: i32, regions: Vec<Region>, v4: bool) -> Module {
        Module { name: name.into(), overlay, regions, insns: BTreeMap::new(), leaders: BTreeSet::new(), work: vec![], v4 }
    }
    fn at(&self, a: u32, n: u32) -> Option<(&Region, usize)> {
        self.regions.iter().find(|r| a >= r.base && (a - r.base) as usize + n as usize <= r.data.len()).map(|r| (r, (a - r.base) as usize))
    }
    fn half(&self, a: u32) -> Option<u16> { self.at(a, 2).map(|(r, o)| u16::from_le_bytes([r.data[o], r.data[o + 1]])) }
    fn word(&self, a: u32) -> Option<u32> { self.at(a, 4).map(|(r, o)| u32le(&r.data, o)) }
    fn valid(&self, (thumb, a): Key) -> bool {
        if thumb { a & 1 == 0 && self.at(a, 2).is_some() } else { a & 3 == 0 && self.at(a, 4).is_some() }
    }
    fn add(&mut self, k: Key) -> bool {
        if !self.valid(k) { return false; }
        let new = self.leaders.insert(k);
        if !self.insns.contains_key(&k) { self.work.push(k); }
        new
    }
    fn decode(&self, (thumb, a): Key) -> lift::Lifted {
        if thumb { lift::lift_thumb(a, self.half(a).unwrap(), self.half(a + 2).unwrap_or(0), self.v4) }
        else { lift::lift(a, self.word(a).unwrap(), self.v4) }
    }

    /// Does a pointer to `k` look like it points at code? Yes if it can be decoded from there up to an unconditional jump without meeting
    /// an unknown instruction or an empty word. (Functions can start with any instruction, so no prologue pattern is asked for.)
    fn plausible(&self, (thumb, mut a): Key) -> bool {
        for _ in 0..512 {
            if !self.valid((thumb, a)) { return false; }
            let empty = if thumb { self.half(a) == Some(0) && self.half(a + 2) == Some(0) } else { self.word(a) == Some(0) };
            if empty { return false; }
            let l = self.decode((thumb, a));
            if l.bad { return false; }
            if l.ends { return true; }
            a += l.len;
        }
        false
    }

    /// Entries of the jump table behind `add<cc> pc, pc, rX, lsl #2` (ARM) or `add pc, rX` (Thumb).
    fn jump_table(&self, (thumb, ad): Key) -> Vec<Key> {
        let mut out = vec![];
        if thumb {
            // CodeWarrior: cmp rN, #n / bhi / add r, r, r / add r, pc / ldrh r, [r, #6] / lsl r, #16 / asr r, #16 / add pc, r / halfword offsets
            if self.half(ad).unwrap() & 0xFF87 != 0x4487 { return out; }
            let Some(n) = (1..12).filter_map(|k| self.half(ad.wrapping_sub(2 * k))).find(|h| h & 0xF800 == 0x2800).map(|h| (h & 0xFF) as u32) else { return out };
            for i in 0..=n {
                let Some(off) = self.half(ad + 2 + 2 * i) else { break };
                out.push((true, (ad + 4).wrapping_add(off as i16 as u32) & !1));
            }
        } else {
            let w = self.word(ad).unwrap();
            if !matches!(w & 0x0FFF_F000, 0x008F_F000 | 0x028F_F000) { return out; }
            // the code after a computed jump (jump tables, unrolled loops) is only reachable through it
            out.push((false, ad + 4));
            let mut t = ad + 8;
            while t < ad + 8 + 4 * 512 && self.word(t).is_some_and(|w| w & 0x0F00_0000 == 0x0A00_0000) { out.push((false, t)); t += 4; }
            // bounded table (`cmp rX, #n` before the jump): every slot 0..=n is an entry, also one that is not a branch
            if let Some(p) = self.word(ad.wrapping_sub(4)) {
                if p & 0x0FF0_F000 == 0x0350_0000 && p & 0xF00 == 0 { out.extend((0..=(p & 0xFF)).map(|k| (false, ad + 8 + 4 * k))); }
            }
        }
        out
    }

    /// Follows everything in the work list. Returns branch targets that lie outside this module.
    fn follow(&mut self) -> Vec<Key> {
        let mut outside = vec![];
        while let Some(mut k) = self.work.pop() {
            while self.valid(k) && !self.insns.contains_key(&k) {
                let (thumb, ad) = k;
                let l = self.decode(k);
                if !l.bad {
                    for e in self.jump_table(k) { self.add(e); }
                    if !thumb {
                        let w = self.word(ad).unwrap();
                        // `mov lr, pc` / `add lr, pc, #n`: a return point of an indirect call
                        if w & 0x0FFF_FFFF == 0x01A0_E00F { self.add((false, ad + 8)); }
                        if w & 0x0FFF_FF00 == 0x028F_E000 { self.add((false, ad.wrapping_add(8).wrapping_add((w & 0xFF).rotate_right(((w >> 8) & 15) * 2)))); }
                        // `ldr lr, =label` before an indirect jump: the literal is a return point
                        if w & 0x0F7F_F000 == 0x051F_E000 || w & 0x0FFF_F000 == 0x059F_E000 {
                            let lit = if w & (1 << 23) != 0 { ad + 8 + (w & 0xFFF) } else { ad + 8 - (w & 0xFFF) };
                            if let Some(v) = self.word(lit) { let t = (v & 1 != 0, v & !1); if self.plausible(t) { self.add(t); } }
                        }
                    } else if self.half(ad) == Some(0x46FE) {
                        // Thumb `mov lr, pc` + `bx rX`: the instruction after the pair is the return point
                        self.add((true, ad + 4));
                    }
                }
                let (ends, leader, len) = (l.ends, l.next_is_leader, l.len);
                for &t in &l.targets {
                    let t = (t & 1 != 0, t & !1);
                    if self.valid(t) { self.add(t); } else { outside.push(t); }
                }
                self.insns.insert(k, l);
                if leader { self.add((thumb, ad + len)); }
                if ends { break; }
                k = (thumb, ad + len);
            }
        }
        outside
    }

    /// Words that look like pointers to functions of `of` (bit 0 = Thumb).
    fn pointers<'a>(&'a self, of: &'a Module) -> impl Iterator<Item = Key> + 'a {
        self.regions.iter().flat_map(|r| r.data.chunks_exact(4).map(|c| u32::from_le_bytes(c.try_into().unwrap())))
            .map(|v| (v & 1 != 0, v & !1))
            .filter(move |&k| of.valid(k) && !of.insns.contains_key(&k) && of.plausible(k))
    }

    /// Function prologues anywhere in the module.
    fn seed_prologues(&mut self) {
        let mut found = vec![];
        for r in &self.regions {
            for o in (0..r.data.len().saturating_sub(3)).step_by(2) {
                let a = r.base + o as u32;
                if o % 4 == 0 && u32le(&r.data, o) & 0xFFFF_4000 == 0xE92D_4000 { found.push((false, a)); }
                if r.data[o + 1] == 0xB5 { found.push((true, a)); }
            }
        }
        for k in found { self.add(k); }
    }
}

/// Splits a program into the part that stays where it was loaded and its autoload blocks. The start code holds a pointer to the table
/// {list start, list end, data start}; it is recognised by being consistent (block sizes add up to the space before the list).
fn program(d: &[u8], base: u32) -> Vec<Region> {
    let end = base + d.len() as u32;
    let inside = |a: u32| a >= base && a <= end && a & 3 == 0;
    let table = |p: usize| -> Option<Vec<Region>> {
        if p + 12 > d.len() { return None; }
        let (list, list_end, data) = (u32le(d, p), u32le(d, p + 4), u32le(d, p + 8));
        if !(inside(list) && inside(list_end) && inside(data) && data < list && list < list_end && (list_end - list) % 12 == 0) { return None; }
        let mut at = (data - base) as usize;
        let mut blocks = vec![Region { base, data: d[..at].to_vec() }];
        for e in ((list - base) as usize..(list_end - base) as usize).step_by(12) {
            let (ram, size) = (u32le(d, e), u32le(d, e + 4) as usize);
            if size > (list - base) as usize - at { return None; }
            blocks.push(Region { base: ram, data: d[at..at + size].to_vec() });
            at += size;
        }
        (at == (list - base) as usize).then_some(blocks)
    };
    // literal pool of the start code (ARM7), or the SDK's module parameters marked by two magic words (ARM9)
    let magic = (0x1C..d.len().saturating_sub(7)).step_by(4).find(|&o| u32le(d, o) == 0xDEC0_0621 && u32le(d, o + 4) == 0x2106_C0DE);
    if let Some(r) = magic.and_then(|m| table(m - 0x1C)) { return r; }
    (0..d.len().min(0x400) / 4)
        .map(|i| u32le(d, i * 4))
        .filter(|&v| inside(v))
        .find_map(|v| table((v - base) as usize))
        .unwrap_or_else(|| die("no autoload table found"))
}

fn modules(cpu: &str, dir: &Path) -> Vec<Module> {
    let header = read(&dir.join("header.bin"));
    let v4 = cpu == "arm7";
    let (entry, load) = if v4 { (u32le(&header, 0x34), u32le(&header, 0x38)) } else { (u32le(&header, 0x24), u32le(&header, 0x28)) };
    let regions = program(&read(&dir.join(format!("{cpu}.bin"))), load);
    for r in &regions { eprintln!("{cpu}: region {:#010x} size {:#x}", r.base, r.data.len()); }
    let mut m = Module::new(cpu, -1, regions, v4);
    m.add((false, entry));
    // autoload blocks in fast memory start with code
    for b in m.regions.iter().skip(1).map(|r| r.base).collect::<Vec<_>>() { if m.plausible((false, b)) { m.add((false, b)); } }
    let mut out = vec![m];
    if !v4 {
        let list = fs::read_to_string(dir.join("overlay/table.txt")).unwrap_or_default();
        for line in list.lines().filter(|l| !l.starts_with('#')) {
            let f: Vec<&str> = line.split_whitespace().collect();
            let num = |s: &str| u32::from_str_radix(s.trim_start_matches("0x"), 16).unwrap_or_else(|_| die("overlay/table.txt: bad number"));
            if f.len() != 6 { die("overlay/table.txt: bad line"); }
            let id: i32 = f[0].parse().unwrap_or_else(|_| die("overlay/table.txt: bad id"));
            if INTERPRETED.contains(&id) { continue; }
            let (ram, s0, s1) = (num(f[1]), num(f[4]), num(f[5]));
            let data = read(&dir.join(format!("overlay/ov9_{id}.bin")));
            let mut o = Module::new(&format!("ov{id}"), id, vec![Region { base: ram, data }], false);
            for a in (s0..s1).step_by(4) {
                if let Some(v) = o.word(a).filter(|&v| v != 0) { o.add((v & 1 != 0, v & !1)); }
            }
            out.push(o);
        }
    }
    out
}

/// Discovery over all modules of a CPU: module 0 is the program, the others are overlays that call into it and are called from it.
fn discover(mods: &mut [Module]) {
    for m in mods.iter_mut() { m.seed_prologues(); }
    for _pass in 0..60 {
        let mut grew = false;
        let mut outside = vec![];
        for (i, m) in mods.iter_mut().enumerate() {
            let before = m.insns.len();
            outside.extend(m.follow().into_iter().map(|k| (i, k)));
            grew |= m.insns.len() != before;
        }
        for (from, k) in outside {
            if from != 0 { if mods[0].valid(k) { grew |= mods[0].add(k); } }
            else { for o in mods.iter_mut().skip(1) { if o.plausible(k) { grew |= o.add(k); } } }
        }
        // pointers: within a module, from overlays into the program and back
        for i in 0..mods.len() {
            let mut found: Vec<(usize, Key)> = mods[i].pointers(&mods[i]).map(|k| (i, k)).collect();
            if i == 0 { for j in 1..mods.len() { found.extend(mods[0].pointers(&mods[j]).map(|k| (j, k))); } }
            else { found.extend(mods[i].pointers(&mods[0]).map(|k| (0, k))); }
            for (j, k) in found { grew |= mods[j].add(k); }
        }
        if !grew { break; }
    }
}

fn emit(cpu: &str, mods: &[Module], out: &Path) {
    let mut decls = String::from("#pragma once\n#include \"arm_rt.h\"\n");
    let mut tables = String::from("#include \"blocks.h\"\n");
    let mut regions = String::new();
    let mut nregions = 0;
    for m in mods {
        let name = if m.overlay < 0 { m.name.clone() } else { format!("{cpu}_{}", m.name) };
        let blocks: Vec<Key> = m.leaders.iter().copied().filter(|k| m.insns.contains_key(k)).collect();
        // (region, state) -> slot -> block; a block's own start wins over another block that merely runs through it
        let mut slots: BTreeMap<(usize, bool), BTreeMap<u32, (bool, String)>> = BTreeMap::new();
        for (fi, chunk) in blocks.chunks(BLOCKS_PER_FILE).enumerate() {
            let mut f = String::from("#include \"arm_rt.h\"\n#include \"blocks.h\"\n");
            for &start @ (thumb, at) in chunk {
                let func = format!("{name}_{}_{at:08X}", if thumb { 'T' } else { 'A' });
                writeln!(decls, "uint32_t {func}(Cpu *c);").unwrap();
                let mut body = String::new();
                let mut addrs = vec![];
                let mut k = start;
                loop {
                    let ret = k.1 | thumb as u32;
                    let Some(l) = m.insns.get(&k) else { writeln!(body, "  return 0x{ret:08X}u; /* not lifted */").unwrap(); break };
                    addrs.push(k.1);
                    let word = if l.len == 4 { format!("{:08X}", m.word(k.1).unwrap_or(0)) } else { format!("{:04X}", m.half(k.1).unwrap()) };
                    writeln!(body, "L_{:08X}: ; /* {word} */", k.1).unwrap();
                    // HD text (src/core/text.c): the entry of "draw a character", of the glyph blit under it, its one full return, and the general
                    // copy routine (ARM9 program only, the same addresses in both releases; the instruction is checked)
                    if m.name == "arm9" && !thumb {
                        for (at, w, call) in [(0x0208_57DC, 0xE92D_41F0, "rt_glyph_char"), (0x0208_5644, 0xE92D_4FF0, "rt_glyph_hook"),
                                              (0x0208_57D8, 0xE8BD_8FF0, "rt_glyph_done"), (0x0200_8E0C, 0xE352_0000, "rt_text_copy_hook")] {
                            if k.1 == at && m.word(at) == Some(w) { writeln!(body, "  {call}(c);").unwrap(); }
                        }
                    }
                    body.push_str(&l.code);
                    if l.ends { break; }
                    k = (thumb, k.1 + l.len);
                    if m.leaders.contains(&k) || !m.insns.contains_key(&k) { writeln!(body, "  return 0x{:08X}u;", k.1 | thumb as u32).unwrap(); break; }
                }
                for &a in &addrs {
                    let ri = m.regions.iter().position(|r| a >= r.base && ((a - r.base) as usize) < r.data.len()).unwrap();
                    let slot = (a - m.regions[ri].base) >> if thumb { 1 } else { 2 };
                    let t = slots.entry((ri, thumb)).or_default();
                    if a == at || !t.get(&slot).is_some_and(|e| e.0) { t.insert(slot, (a == at, func.clone())); }
                }
                writeln!(f, "uint32_t {func}(Cpu *c) {{\n  uint32_t *R = c->r;").unwrap();
                if addrs.len() > 1 {
                    writeln!(f, "  if (c->pc_in != 0x{at:08X}u) switch (c->pc_in) {{").unwrap();
                    for &x in &addrs[1..] { writeln!(f, "    case 0x{x:08X}u: goto L_{x:08X};").unwrap(); }
                    writeln!(f, "    default: break;\n  }}").unwrap();
                }
                f.push_str(&body);
                f.push_str("}\n");
            }
            fs::write(out.join(format!("{name}_{fi:03}.c")), f).unwrap();
        }
        for (ri, r) in m.regions.iter().enumerate() {
            let mut tab = |thumb: bool| -> String {
                let Some(t) = slots.get(&(ri, thumb)) else { return "0".into() };
                let id = format!("{name}_tab{ri}{}", if thumb { 't' } else { 'a' });
                let n = (r.data.len() >> if thumb { 1 } else { 2 }) + 1;
                writeln!(tables, "static const ArmBlock {id}[{n}] = {{").unwrap();
                for (slot, (_, func)) in t { writeln!(tables, "  [0x{slot:X}] = {func},").unwrap(); }
                tables.push_str("};\n");
                id
            };
            let (a, t) = (tab(false), tab(true));
            writeln!(regions, "  {{ 0x{:08X}u, 0x{:X}u, {a}, {t}, {} }},", r.base, r.data.len(), m.overlay).unwrap();
            nregions += 1;
        }
        let thumb = m.insns.keys().filter(|k| k.0).count();
        let bad = m.insns.values().filter(|l| l.bad).count();
        eprintln!("{name}: {} ARM + {thumb} Thumb instructions, {} blocks, {bad} undecodable", m.insns.len() - thumb, blocks.len());
    }
    writeln!(tables, "const CodeRegion {cpu}_regions[] = {{\n{regions}}};").unwrap();
    writeln!(decls, "extern const CodeRegion {cpu}_regions[];\n#define {}_NREGIONS {nregions}", cpu.to_uppercase()).unwrap();
    fs::write(out.join(format!("{cpu}_tables.c")), tables).unwrap();
    fs::write(out.join("blocks.h"), decls).unwrap();
}

/// Entry points a run missed: lines "arm9|arm7 <overlay or -1> <hex address> a|t", as the runtime prints them after MISS.
fn seeds(mods: &mut [Module], cpu: &str, path: &Path) {
    let Ok(text) = fs::read_to_string(path) else { return };
    for line in text.lines().filter(|l| !l.starts_with('#') && !l.trim().is_empty()) {
        let f: Vec<&str> = line.split_whitespace().collect();
        if f.len() != 4 || f[0] != cpu { if f.len() != 4 { die(&format!("seeds: bad line {line:?}")); } continue; }
        let overlay: i32 = f[1].parse().unwrap_or_else(|_| die(&format!("seeds: bad overlay in {line:?}")));
        let at = u32::from_str_radix(f[2], 16).unwrap_or_else(|_| die(&format!("seeds: bad address in {line:?}")));
        let found = mods.iter_mut().find(|m| m.overlay == overlay).map(|m| m.add((f[3] == "t", at)) || m.leaders.contains(&(f[3] == "t", at)));
        if found != Some(true) { eprintln!("seeds: {line:?} is outside the program"); }
    }
}

/// clang over many files with one process per core.
fn cc(objdir: &Path, args: &[String]) {
    let (files, flags): (Vec<&String>, Vec<&String>) = args.iter().partition(|a| a.ends_with(".c"));
    fs::create_dir_all(objdir).unwrap();
    let next = std::sync::atomic::AtomicUsize::new(0);
    let failed = std::sync::atomic::AtomicBool::new(false);
    std::thread::scope(|s| {
        for _ in 0..std::thread::available_parallelism().map_or(4, |n| n.get()) {
            s.spawn(|| loop {
                let Some(file) = files.get(next.fetch_add(1, std::sync::atomic::Ordering::Relaxed)) else { break };
                let obj = objdir.join(Path::new(file).file_stem().unwrap()).with_extension("o");
                let ok = std::process::Command::new("clang").args(&flags).arg("-c").arg(file).arg("-o").arg(obj).status().is_ok_and(|s| s.success());
                if !ok { failed.store(true, std::sync::atomic::Ordering::Relaxed); }
            });
        }
    });
    if failed.into_inner() { die("compiling failed"); }
}

fn main() {
    let a: Vec<String> = std::env::args().collect();
    if a.len() >= 3 && a[1] == "cc" {
        // cmd.exe does not expand wildcards: "<dir>/*.c" is expanded here
        let mut args = vec![];
        for x in &a[3..] {
            if let Some(dir) = x.strip_suffix("*.c") {
                args.extend(fs::read_dir(dir).unwrap_or_else(|e| die(&format!("{dir}: {e}"))).flatten().map(|f| f.path().to_string_lossy().into_owned()).filter(|f| f.ends_with(".c")));
            } else { args.push(x.clone()); }
        }
        cc(Path::new(&a[2]), &args);
        return;
    }
    let hex = |s: &String| u32::from_str_radix(s.trim_start_matches("0x"), 16).unwrap_or_else(|_| die("not a hex number"));
    if a.len() >= 4 && a[1] == "--one" {
        let (w, addr) = (hex(&a[2]), hex(&a[3]));
        let flag = |f: &str| a[4..].iter().any(|x| x == f);
        let l = if flag("thumb") { lift::lift_thumb(addr, w as u16, (w >> 16) as u16, flag("arm7")) } else { lift::lift(addr, w, flag("arm7")) };
        print!("{}", l.code);
        println!("/* len={} ends={} bad={} targets={:x?} */", l.len, l.ends, l.bad, l.targets);
        return;
    }
    if !(4..=5).contains(&a.len()) || !matches!(a[1].as_str(), "arm9" | "arm7") {
        eprintln!("usage: armlift arm9|arm7 <extracted dir> <outdir>\n       armlift --one <hex> <hexaddr> [thumb] [arm7]");
        exit(2);
    }
    let (cpu, dir, out) = (a[1].as_str(), Path::new(&a[2]), Path::new(&a[3]));
    let mut mods = modules(cpu, dir);
    if let Some(p) = a.get(4) { seeds(&mut mods, cpu, Path::new(p)); }
    discover(&mut mods);
    fs::create_dir_all(out).unwrap();
    // generated files of an earlier run would be compiled too
    for f in fs::read_dir(out).unwrap().flatten() {
        if matches!(f.path().extension().and_then(|e| e.to_str()), Some("c" | "h")) { fs::remove_file(f.path()).unwrap(); }
    }
    emit(cpu, &mods, out);
}
