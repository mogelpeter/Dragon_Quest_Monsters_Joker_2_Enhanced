//! ndsx: local NDS ROM reader. Never uploads or copies the ROM anywhere;
//! extraction goes to `extracted/` which is git-ignored.
//!
//! The programs are written as the lifter needs them: arm9.bin and the overlays decompressed (BLZ), the SDK's
//! "compressed" mark in arm9.bin cleared so the start code does not unpack it a second time.
use std::{env, fs, path::{Component, Path, PathBuf}, process::exit};

fn u32le(d: &[u8], o: usize) -> u32 { u32::from_le_bytes(d[o..o + 4].try_into().unwrap()) }
fn u16le(d: &[u8], o: usize) -> u16 { u16::from_le_bytes(d[o..o + 2].try_into().unwrap()) }
fn slice(d: &[u8], off: u32, len: u32) -> &[u8] {
    let (o, l) = (off as usize, len as usize);
    d.get(o..o + l).unwrap_or_else(|| { eprintln!("out of range: {o:#x}+{l:#x}"); exit(1) })
}

/// BLZ ("backward LZ") as used by the Nitro SDK: `d` is unpacked in place from its end towards its start.
/// The 8 bytes before the end say how much is packed and how much longer the result is.
fn blz(d: &mut Vec<u8>) -> Result<(), &'static str> {
    let end = d.len();
    if end < 8 { return Err("too short"); }
    let (info, grow) = (u32le(d, end - 8), u32le(d, end - 4) as usize);
    if grow == 0 { return Ok(()); }
    let (footer, packed) = ((info >> 24) as usize, (info & 0x00FF_FFFF) as usize);
    if footer < 8 || footer > packed || packed > end || grow > 0x40_0000 { return Err("bad footer"); }
    let (bottom, mut src, mut dst) = (end - packed, end - footer, end + grow);
    d.resize(dst, 0);
    while src > bottom {
        src -= 1;
        let mut flags = d[src];
        for _ in 0..8 {
            if src <= bottom { break; }
            if flags & 0x80 != 0 {
                if src < bottom + 2 { return Err("cut reference"); }
                src -= 2;
                let v = u16le(d, src);
                let (len, disp) = ((v >> 12) as usize + 3, (v & 0xFFF) as usize + 3);
                if len > dst - bottom || dst - 1 + disp >= d.len() { return Err("reference out of range"); }
                for _ in 0..len { dst -= 1; d[dst] = d[dst + disp]; }
            } else {
                if dst == bottom { return Err("output overrun"); }
                src -= 1; dst -= 1; d[dst] = d[src];
            }
            flags <<= 1;
        }
    }
    if dst != bottom { return Err("length mismatch"); }
    Ok(())
}

/// The SDK's module parameters inside the ARM9 program (found by their two magic words): autoload table and compression.
fn module_params(a9: &[u8]) -> Option<usize> {
    (0x1C..a9.len().saturating_sub(7)).step_by(4).find(|&o| u32le(a9, o) == 0xDEC0_0621 && u32le(a9, o + 4) == 0x2106_C0DE).map(|o| o - 0x1C)
}

fn die(what: &str) -> ! { eprintln!("{what}"); exit(1) }

/// Returns the ARM9 program, unpacked, and prints its autoload blocks.
fn arm9(packed: &[u8], load: u32) -> Vec<u8> {
    let mut a = packed.to_vec();
    let Some(mp) = module_params(&a) else { println!("ARM9: no SDK module parameters, taken as it is"); return a };
    let end = u32le(&a, mp + 0x14);
    if end != 0 {
        let n = end.wrapping_sub(load) as usize;
        if n > a.len() || n <= mp + 0x18 { die("ARM9: compressed end outside the program"); }
        let tail = a.split_off(n);
        blz(&mut a).unwrap_or_else(|e| die(&format!("ARM9: decompression failed: {e}")));
        if a.len() == n { a.extend(tail); }
        a[mp + 0x14..mp + 0x18].fill(0);
        println!("ARM9 decompressed {n:#x} -> {:#x}", a.len());
    }
    let (list, list_end, mut data) = (u32le(&a, mp), u32le(&a, mp + 4), u32le(&a, mp + 8).wrapping_sub(load) as usize);
    let (first, last) = (list.wrapping_sub(load) as usize, list_end.wrapping_sub(load) as usize);
    println!("SDK {:#010x}", u32le(&a, mp + 0x18));
    for e in (first..last.min(a.len().saturating_sub(11))).step_by(12) {
        let (ram, size, bss) = (u32le(&a, e), u32le(&a, e + 4), u32le(&a, e + 8));
        println!("autoload {ram:#010x} size {size:#x} bss {bss:#x} at file offset {data:#x}");
        data += size as usize;
    }
    a
}

/// ARM9 overlays: code and data loaded into shared RAM ranges while the game runs. They have no names in the file table.
fn overlays(rom: &[u8], fat: &[u8], out: &Path) {
    let table = slice(rom, u32le(rom, 0x50), u32le(rom, 0x54));
    if table.is_empty() { return; }
    fs::create_dir_all(out.join("overlay")).unwrap();
    let mut list = String::from("# id ram size bss sinit_start sinit_end\n");
    for e in table.chunks_exact(32) {
        let [id, ram, size, bss, s0, s1, file, flags] = std::array::from_fn(|i| u32le(e, i * 4));
        let f = file as usize * 8;
        if f + 8 > fat.len() { die("overlay: file id outside the file table"); }
        let (s, en) = (u32le(fat, f), u32le(fat, f + 4));
        let mut d = slice(rom, s, en.wrapping_sub(s)).to_vec();
        if flags & 0x0100_0000 != 0 {
            d.truncate((flags & 0x00FF_FFFF) as usize);
            blz(&mut d).unwrap_or_else(|e| die(&format!("overlay {id}: decompression failed: {e}")));
        }
        if d.len() != size as usize { die(&format!("overlay {id}: {:#x} bytes, table says {size:#x}", d.len())); }
        fs::write(out.join(format!("overlay/ov9_{id}.bin")), &d).unwrap();
        list += &format!("{id} {ram:#010x} {size:#x} {bss:#x} {s0:#010x} {s1:#010x}\n");
        println!("overlay {id}: {ram:#010x} size {size:#x} bss {bss:#x}{}", if flags & 0x0100_0000 != 0 { " (was compressed)" } else { "" });
    }
    fs::write(out.join("overlay/table.txt"), list).unwrap();
}

fn walk(rom: &[u8], fnt: &[u8], fat: &[u8], dir_id: u16, path: &Path, out: &mut u32) {
    let e = (dir_id as usize & 0xFFF) * 8;
    let mut p = u32le(fnt, e) as usize;
    let mut file_id = u16le(fnt, e + 4) as usize;
    loop {
        let t = fnt[p];
        p += 1;
        if t == 0 { break; }
        let len = (t & 0x7F) as usize;
        let name = String::from_utf8_lossy(&fnt[p..p + len]).into_owned();
        p += len;
        // Names come from the ROM (untrusted): reject anything that could escape `path`.
        let comps: Vec<_> = Path::new(&name).components().collect();
        if name.is_empty()
            || name.contains(['/', '\\', '\0', ':'])
            || comps.len() != 1
            || !matches!(comps[0], Component::Normal(_))
        {
            eprintln!("unsafe file name in ROM: {name:?}");
            exit(1);
        }
        let target = path.join(&name);
        if t & 0x80 != 0 {
            let sub = u16le(fnt, p);
            p += 2;
            fs::create_dir_all(&target).unwrap();
            walk(rom, fnt, fat, sub, &target, out);
        } else {
            let (s, en) = (u32le(fat, file_id * 8), u32le(fat, file_id * 8 + 4));
            fs::write(&target, slice(rom, s, en - s)).unwrap();
            file_id += 1;
            *out += 1;
        }
    }
}

fn main() {
    let a: Vec<String> = env::args().collect();
    if a.len() < 2 {
        eprintln!("usage: ndsx <rom.nds> [outdir]   (default outdir: extracted/)");
        exit(2);
    }
    let rom = fs::read(&a[1]).expect("cannot read ROM");
    if rom.len() < 0x200 { eprintln!("not an NDS ROM"); exit(1); }
    let title = String::from_utf8_lossy(&rom[0..12]).trim_end_matches('\0').to_string();
    let code = String::from_utf8_lossy(&rom[12..16]);
    let (a9o, a9e, a9l, a9s) = (u32le(&rom, 0x20), u32le(&rom, 0x24), u32le(&rom, 0x28), u32le(&rom, 0x2C));
    let (a7o, a7e, a7l, a7s) = (u32le(&rom, 0x30), u32le(&rom, 0x34), u32le(&rom, 0x38), u32le(&rom, 0x3C));
    println!("title {title}  code {code}  size {:#x}", rom.len());
    println!("ARM9 off {a9o:#x} entry {a9e:#x} load {a9l:#x} size {a9s:#x}");
    println!("ARM7 off {a7o:#x} entry {a7e:#x} load {a7l:#x} size {a7s:#x}");
    let out = PathBuf::from(a.get(2).map(String::as_str).unwrap_or("extracted"));
    fs::create_dir_all(out.join("data")).unwrap();
    fs::write(out.join("arm9.bin"), arm9(slice(&rom, a9o, a9s), a9l)).unwrap();
    fs::write(out.join("arm7.bin"), slice(&rom, a7o, a7s)).unwrap();
    fs::write(out.join("header.bin"), &rom[..0x200]).unwrap();
    let fnt = slice(&rom, u32le(&rom, 0x40), u32le(&rom, 0x44));
    let fat = slice(&rom, u32le(&rom, 0x48), u32le(&rom, 0x4C));
    overlays(&rom, fat, &out);
    let mut n = 0;
    walk(&rom, fnt, fat, 0xF000, &out.join("data"), &mut n);
    println!("extracted {n} files to {}", out.display());
    let bn = u32le(&rom, 0x68) as usize;                                   // banner: 32x32 4bpp icon at +0x20, BGR555 palette at +0x220
    if bn != 0 && bn + 0x240 <= rom.len() { fs::write(out.join("icon.ico"), banner_icon(&rom[bn..bn + 0x240])).unwrap(); println!("wrote icon.ico (the game's title icon)"); }
}

/// The DS banner icon as a Windows .ico (32x32 and a 4x enlarged 128x128 copy, 32-bit BMP entries; palette index 0 is transparent).
fn banner_icon(b: &[u8]) -> Vec<u8> {
    let mut px = [[0u32; 32]; 32];
    for y in 0..32 { for x in 0..32 {
        let tile = (y / 8) * 4 + x / 8; let off = 0x20 + tile * 32 + (y % 8) * 4 + (x % 8) / 2;
        let idx = if x % 2 == 0 { b[off] & 15 } else { b[off] >> 4 } as usize;
        if idx == 0 { continue; }
        let c = u16::from_le_bytes([b[0x220 + idx * 2], b[0x221 + idx * 2]]) as u32;
        let (r, g, bl) = ((c & 31) * 255 / 31, ((c >> 5) & 31) * 255 / 31, ((c >> 10) & 31) * 255 / 31);
        px[y][x] = 0xFF00_0000 | (r << 16) | (g << 8) | bl;
    } }
    let entry = |size: usize| -> Vec<u8> {
        let k = size / 32; let mut d = Vec::new();
        for v in [40u32, size as u32, size as u32 * 2] { d.extend(v.to_le_bytes()); }
        d.extend(1u16.to_le_bytes()); d.extend(32u16.to_le_bytes()); d.extend([0u8; 24]);
        for y in (0..size).rev() { for x in 0..size { d.extend(px[y / k][x / k].to_le_bytes()); } }
        d.extend(vec![0u8; size * ((size + 31) / 32 * 4)]);               // AND mask: all zero, alpha channel decides
        d
    };
    let (e1, e2) = (entry(32), entry(128));
    let mut o = vec![0, 0, 1, 0, 2, 0];
    let base = 6 + 32;
    for (i, (e, sz)) in [(&e1, 32u8), (&e2, 0u8)].iter().enumerate() {
        let off = base + if i == 0 { 0 } else { e1.len() };
        o.extend([*sz, *sz, 0, 0, 1, 0, 32, 0]); o.extend((e.len() as u32).to_le_bytes()); o.extend((off as u32).to_le_bytes());
    }
    o.extend(e1); o.extend(e2); o
}

#[cfg(test)]
mod tests {
    use super::*;

    /// "xy" kept as it is, then three literals and one 18-byte reference, read from the end.
    fn packed() -> Vec<u8> {
        let mut d = b"xy".to_vec();
        d.extend([0x00, 0xF0, b'a', b'b', b'c', 0x10]);
        d.extend((8u32 << 24 | 14).to_le_bytes());
        d.extend(7u32.to_le_bytes());
        d
    }

    #[test]
    fn blz_unpacks() {
        let mut d = packed();
        blz(&mut d).unwrap();
        assert_eq!(d, [&b"xy"[..], &b"abc".repeat(7)].concat());
    }

    #[test]
    fn blz_refuses_damaged_input() {
        let mut d = packed();
        d[3] = 0xFF; // reference far outside the output
        assert!(blz(&mut d).is_err());
        let mut d = packed();
        let n = d.len();
        d[n - 4..].copy_from_slice(&0u32.wrapping_sub(1).to_le_bytes());
        assert!(blz(&mut d).is_err());
    }
}
