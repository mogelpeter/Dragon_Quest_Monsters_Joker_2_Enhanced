//! The game's texts: its own character set (a table in the program), message archives (msg_*.binA, message*.binA: strings ended
//! by E3 1B) and scripts ("SCR", inside the .e archives: dialogue as operands of two instructions).
use crate::arc::u32le;
use std::collections::{BTreeMap, HashMap};

const TABLE: usize = 0x020C_6F62 - 0x0200_0000;          // u16 code points; the same address in the European and American program
const END: [u8; 2] = [0xE3, 0x1B];
fn prefix_base(b: u8) -> Option<usize> { match b { 0xE0 => Some(0xE6), 0xE1 => Some(0x118), 0xE4 => Some(0x2AF), _ => None } }

pub struct Charset { table: Vec<u16>, back: HashMap<u16, Vec<u8>> }

impl Charset {
    pub fn from_program(arm9: &[u8]) -> Result<Charset, String> {
        let t = arm9.get(TABLE..TABLE + 2 * 0x400).ok_or("arm9.bin is too short for the character table")?;
        let table: Vec<u16> = t.chunks(2).map(|c| u16::from_le_bytes([c[0], c[1]])).collect();
        if table[0x0D] != 'A' as u16 || table[0x27] != 'a' as u16 { return Err("this arm9.bin has no character table where it is expected (another release?)".into()); }
        let mut back = HashMap::new();
        for b in 0..0xE0usize { if table[b] >= 0x20 { back.entry(table[b]).or_insert_with(|| vec![b as u8]); } }
        for p in [0xE0u8, 0xE1, 0xE4] {
            for s in 0..=255u8 { let c = table[prefix_base(p).unwrap() + s as usize]; if c >= 0x20 { back.entry(c).or_insert_with(|| vec![p, s]); } }
        }
        Ok(Charset { table, back })
    }

    /// Bytes to text: control codes and unknown bytes as {hh} or {hhhh}; {, } and \ are written \{ \} \\.
    pub fn decode(&self, d: &[u8]) -> String {
        let mut out = String::new();
        let mut i = 0;
        while i < d.len() {
            let b = d[i];
            let two = i + 1 < d.len();
            if two && prefix_base(b).is_some() {
                let c = self.table[prefix_base(b).unwrap() + d[i + 1] as usize];
                match char::from_u32(c as u32).filter(|_| c >= 0x20) { Some(c) => push(&mut out, c), None => out += &format!("{{{b:02x}{:02x}}}", d[i + 1]) }
                i += 2;
            } else if two && matches!(b, 0xE2 | 0xE3) {
                out += &format!("{{{b:02x}{:02x}}}", d[i + 1]); i += 2;
                if b == 0xE3 && d[i - 1] == 0x1C && i < d.len() { out += &format!("{{{:02x}}}", d[i]); i += 1; }   // a colour number follows
            } else {
                let c = self.table[b as usize];
                match char::from_u32(c as u32).filter(|_| c >= 0x20 && b < 0xE0) { Some(c) => push(&mut out, c), None => out += &format!("{{{b:02x}}}") }
                i += 1;
            }
        }
        out
    }

    pub fn encode(&self, s: &str) -> Result<Vec<u8>, String> {
        let mut out = Vec::new();
        let mut it = s.chars().peekable();
        while let Some(c) = it.next() {
            if c == '{' {
                let hex: String = it.by_ref().take_while(|&c| c != '}').collect();
                if !(hex.len() == 2 || hex.len() == 4) || !hex.chars().all(|c| c.is_ascii_hexdigit()) { return Err(format!("{{{hex}}} is not a code: two or four hex digits")); }
                for k in (0..hex.len()).step_by(2) { out.push(u8::from_str_radix(&hex[k..k + 2], 16).unwrap()); }
                continue;
            }
            let c = if c == '\\' { it.next().ok_or("a \\ at the end of the line")? } else { c };
            let code = u16::try_from(c as u32).ok().and_then(|u| self.back.get(&u)).ok_or_else(|| format!("the game has no letter '{c}'"))?;
            out.extend_from_slice(code);
        }
        Ok(out)
    }
}
fn push(out: &mut String, c: char) { if matches!(c, '{' | '}' | '\\') { out.push('\\'); } out.push(c); }

/* ---- message files ---- */
fn message_parts(d: &[u8]) -> Vec<&[u8]> {
    let mut parts = Vec::new();
    let (mut from, mut i) = (0, 0);
    while i < d.len() {
        if d[i..].starts_with(&END) { parts.push(&d[from..i]); i += 2; from = i; }
        else { i += if matches!(d[i], 0xE0..=0xE4) { 2 } else { 1 }; }      // a two byte code is not split
    }
    parts.push(&d[from.min(d.len())..]);                                           // what follows the last end mark
    parts
}

/* ---- scripts ---- */
const CODE_AT: usize = 4 + 0x1000;                        // "SCR\0", 1024 entry points, then the instructions
fn op_size(op: u32) -> Option<usize> {
    Some(match op {
        0x401..=0x408 => 4, 0x400 => 8, 0x409 | 0x40A | 0x40C..=0x40E => 12, 0x40B => 16, 0x40F..=0x415 => 24, 0x416..=0x41D => 32, _ => return None,
    })
}
struct Ins { at: usize, len: usize, op: u32 }
/// The instructions of a script; None when it cannot be followed (it is then left alone).
fn instructions(code: &[u8]) -> Option<Vec<Ins>> {
    let mut v = Vec::new();
    let mut p = 0;
    while p + 4 <= code.len() {
        let op = u32le(code, p).ok()?;
        let len = match op_size(op) {
            Some(n) => n,
            None if (1..0x400).contains(&op) && p + 8 <= code.len() => {
                let n = u32le(code, p + 4).ok()? as usize;
                if n >= 8 && n % 4 == 0 && n <= 0x400 { n } else { 4 }
            }
            None => 4,
        };
        if p + len > code.len() { return None; }
        v.push(Ins { at: p, len, op });
        p += len;
    }
    Some(v)
}
fn is_text(i: &Ins) -> bool { (i.op == 0x47 || i.op == 0x87) && i.len >= 8 }
/// The text bytes of a say / name instruction: up to its end mark (what follows that mark is padding, not always zeros).
fn operand<'a>(code: &'a [u8], i: &Ins) -> &'a [u8] {
    let b = &code[i.at + 8..i.at + i.len];
    let mut p = 0;
    while p < b.len() {
        if b[p..].starts_with(&END) { return &b[..p]; }
        p += if matches!(b[p], 0xE0..=0xE4) { if b[p..].starts_with(&[0xE3, 0x1C]) { 3 } else { 2 } } else { 1 };
    }
    let mut n = b.len();
    while n > 0 && b[n - 1] == 0 { n -= 1; }
    &b[..n]
}

/// The texts of one file (after ASH / FPK): number -> text. Empty when it holds none.
pub fn texts_of(cs: &Charset, name: &str, d: &[u8]) -> BTreeMap<usize, String> {
    let mut m = BTreeMap::new();
    if d.starts_with(b"SCR\0") && d.len() > CODE_AT {
        let code = &d[CODE_AT..];
        if let Some(ins) = instructions(code) {
            for (n, i) in ins.iter().filter(|i| is_text(i)).enumerate() { m.insert(n, cs.decode(operand(code, i))); }
        }
    } else if is_message_file(name) {
        for (n, p) in message_parts(d).iter().enumerate() { if !p.is_empty() { m.insert(n, cs.decode(p)); } }
    }
    m
}
pub fn is_message_file(path: &str) -> bool { let top = path.split('/').next().unwrap_or(""); top.starts_with("msg_") || top.starts_with("message") }

/// The file with the changed texts of `new`; None when all are as they were. A script's jumps and entry points follow.
pub fn pack(cs: &Charset, name: &str, d: &[u8], new: &BTreeMap<usize, String>) -> Result<Option<Vec<u8>>, String> {
    let old = texts_of(cs, name, d);
    let mut changed = BTreeMap::new();
    for (n, t) in new {
        match old.get(n) {
            Some(o) if o == t => {}
            _ => { changed.insert(*n, cs.encode(t).map_err(|e| format!("{name} [{n}]: {e}"))?); }
        }
    }
    if changed.is_empty() { return Ok(None); }
    if !d.starts_with(b"SCR\0") {
        let parts = message_parts(d);
        if let Some(n) = changed.keys().find(|&&n| n >= parts.len()) { return Err(format!("{name} has no text number {n}")); }
        let parts: Vec<&[u8]> = parts.iter().enumerate().map(|(n, p)| changed.get(&n).map_or(*p, |v| &v[..])).collect();
        return Ok(Some(parts.join(&END[..])));
    }
    let code = &d[CODE_AT..];
    let ins = instructions(code).ok_or_else(|| format!("{name}: this script cannot be followed"))?;
    let mut bodies: Vec<Vec<u8>> = ins.iter().map(|i| code[i.at..i.at + i.len].to_vec()).collect();
    let mut left = changed.clone();
    for (n, k) in ins.iter().enumerate().filter(|(_, i)| is_text(i)).map(|(k, _)| k).enumerate() {
        let Some(t) = left.remove(&n) else { continue };
        let mut b = code[ins[k].at..ins[k].at + 4].to_vec();
        let mut text = t; text.extend_from_slice(&END);
        while text.len() % 4 != 0 { text.push(0); }
        if text.len() + 8 > 0x400 { return Err(format!("{name} [{n}]: the text is too long")); }
        b.extend_from_slice(&(text.len() as u32 + 8).to_le_bytes()); b.extend_from_slice(&text);
        bodies[k] = b;
    }
    if let Some(n) = left.keys().next() { return Err(format!("{name} has no text number {n}")); }
    // where every instruction was -> where it is now (and the end of the code)
    let mut moved = HashMap::new();
    let mut at = 0;
    for (i, b) in ins.iter().zip(&bodies) { moved.insert(i.at as u32, at as u32); at += b.len(); }
    moved.insert(code.len() as u32, at as u32);
    let to = |v: u32| moved.get(&v).copied().ok_or_else(|| format!("{name}: a jump leads into the middle of an instruction"));
    for (i, b) in ins.iter().zip(bodies.iter_mut()) {
        match i.op {
            0x409 | 0x40A | 0x40C..=0x40E => { let v = u32le(b, 8)?; b[8..12].copy_from_slice(&to(v)?.to_le_bytes()); }        // second operand: absolute
            0x400 => { let v = u32le(b, 4)?; let target = to((i.at as u32).wrapping_add(v))?; b[4..8].copy_from_slice(&target.wrapping_sub(moved[&(i.at as u32)]).to_le_bytes()); }
            _ => {}
        }
    }
    let mut out = d[..CODE_AT].to_vec();
    for e in 0..1024 {
        let v = u32le(d, 4 + e * 4)?;
        if v & 0x8000_0000 == 0 { out[4 + e * 4..8 + e * 4].copy_from_slice(&to(v)?.to_le_bytes()); }
    }
    for b in bodies { out.extend_from_slice(&b); }
    Ok(Some(out))
}

#[cfg(test)]
mod tests {
    use super::*;
    fn charset() -> Charset {
        let mut a = vec![0u8; TABLE + 0x800];
        for (i, c) in ('A'..='Z').enumerate() { a[TABLE + 2 * (0x0D + i)] = c as u8; }
        for (i, c) in ('a'..='z').enumerate() { a[TABLE + 2 * (0x27 + i)] = c as u8; }
        a[TABLE + 2 * 0x0B] = b' ';
        Charset::from_program(&a).unwrap()
    }
    #[test]
    fn codes_and_letters_round_trip() {
        let cs = charset();
        let d = [0x0D, 0x0B, 0x27, 0xE3, 0x15, 0xE3, 0x1C, 0x02, 0x28];
        let s = cs.decode(&d);
        assert_eq!(s, "A a{e315}{e31c}{02}b");
        assert_eq!(cs.encode(&s).unwrap(), d);
        assert!(cs.encode("é").is_err());
        assert!(cs.encode("{zz}").is_err());
    }
    #[test]
    fn a_longer_line_moves_the_jumps() {
        let cs = charset();
        let mut d = b"SCR\0".to_vec();
        d.extend([0xFF; 0x1000]);
        d[4..8].copy_from_slice(&0u32.to_le_bytes());                 // entry 0 -> say
        d[8..12].copy_from_slice(&12u32.to_le_bytes());               // entry 1 -> the instruction after it
        let words: &[u32] = &[0x47, 12, 0x00E3_1B0D_u32.swap_bytes() >> 8, 0x40C, 0, 0, 0x400, (-12i32) as u32, 0x402];
        for w in words { d.extend(w.to_le_bytes()); }
        d[CODE_AT + 8..CODE_AT + 12].copy_from_slice(&[0x0D, 0xE3, 0x1B, 0]);
        d[CODE_AT + 20..CODE_AT + 24].copy_from_slice(&12u32.to_le_bytes());          // jump to the instruction after the say
        d[CODE_AT + 28..CODE_AT + 32].copy_from_slice(&((-12i32) as u32).to_le_bytes());  // relative: to the absolute jump
        assert_eq!(texts_of(&cs, "x", &d)[&0], "A");
        let new = BTreeMap::from([(0, "Longer words".to_string())]);
        let out = pack(&cs, "x", &d, &new).unwrap().unwrap();
        assert_eq!(texts_of(&cs, "x", &out)[&0], "Longer words");
        let code = &out[CODE_AT..];
        let grown = u32le(code, 4).unwrap();
        assert_eq!(u32le(&out, 8).unwrap(), grown);                   // entry 1 followed
        assert_eq!(u32le(code, grown as usize + 8).unwrap(), grown);  // the absolute jump too
        assert_eq!(u32le(code, grown as usize + 16).unwrap() as i32, -12);
        assert!(pack(&cs, "x", &d, &BTreeMap::from([(0, "A".to_string())])).unwrap().is_none());
    }
}
