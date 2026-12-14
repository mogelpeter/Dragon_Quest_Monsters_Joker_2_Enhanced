//! The two containers of the game's files: ASH (LZ compression) and FPK (an archive of named files).

pub fn u16le(d: &[u8], o: usize) -> Result<u16, String> { d.get(o..o + 2).map(|b| u16::from_le_bytes([b[0], b[1]])).ok_or_else(|| "file ends too early".into()) }
pub fn u32le(d: &[u8], o: usize) -> Result<u32, String> { d.get(o..o + 4).map(|b| u32::from_le_bytes(b.try_into().unwrap())).ok_or_else(|| "file ends too early".into()) }

/// ASH: "ASH\0", unpacked size, two words the game does not check, then tokens. A flag byte with bit 0 clear is a run of
/// `flag >> 1` literal bytes; with bit 0 set it is, with the next byte, a copy of 3..18 bytes from the last 0x800 bytes.
pub fn unash(d: &[u8]) -> Result<Vec<u8>, String> {
    if d.len() < 16 || &d[..4] != b"ASH\0" { return Err("not an ASH file".into()); }
    let n = u32le(d, 4)? as usize;
    if n > 32 << 20 { return Err("ASH file claims an impossible size".into()); }
    let mut out = Vec::with_capacity(n);
    let mut p = 16;
    let byte = |p: usize| d.get(p).copied().ok_or_else(|| "ASH file ends too early".to_string());
    while out.len() < n {
        let flag = byte(p)? as usize; p += 1;
        if flag & 1 == 0 {
            if flag == 0 { return Err("ASH file holds an empty run".into()); }
            out.extend_from_slice(d.get(p..p + (flag >> 1)).ok_or("ASH file ends too early")?); p += flag >> 1;
        } else {
            let v = flag | (byte(p)? as usize) << 8; p += 1;
            let from = out.len().saturating_sub(0x800) + ((v >> 1) & 0x7FF);
            if from >= out.len() { return Err("ASH file copies from beyond its end".into()); }
            for k in 0..(v >> 12) + 3 { out.push(out[from + k]); }
        }
    }
    out.truncate(n);
    Ok(out)
}

/// Packs `data`; the two unchecked words are taken over from `like` (the file that is replaced).
pub fn ash(data: &[u8], like: &[u8]) -> Vec<u8> {
    let mut out = b"ASH\0".to_vec();
    out.extend_from_slice(&(data.len() as u32).to_le_bytes());
    match like.get(8..16) { Some(w) => out.extend_from_slice(w), None => out.extend_from_slice(&[0x64, 0, 0, 0, 0, 0, 0, 0]) }
    let mut head = vec![usize::MAX; 1 << 15];
    let mut prev = vec![usize::MAX; data.len()];
    let key = |i: usize| ((data[i] as usize) << 10 ^ (data[i + 1] as usize) << 5 ^ data[i + 2] as usize) & 0x7FFF;
    let (mut i, mut lit) = (0, 0);
    let flush = |out: &mut Vec<u8>, from: usize, to: usize| for run in data[from..to].chunks(127) { out.push((run.len() as u8) << 1); out.extend_from_slice(run); };
    while i < data.len() {
        let (mut best, mut at) = (0, 0);
        if i + 3 <= data.len() {
            let start = i.saturating_sub(0x800);
            let mut j = head[key(i)]; let mut tries = 0;
            while j != usize::MAX && j >= start && tries < 64 {
                let max = 18.min(data.len() - i).min(i - j);          // the copy never overlaps what it writes
                let mut l = 0; while l < max && data[j + l] == data[i + l] { l += 1; }
                if l > best { best = l; at = j - start; }
                j = prev[j]; tries += 1;
            }
        }
        let step = if best >= 3 { best } else { 1 };
        if best >= 3 {
            flush(&mut out, lit, i);
            let v = (best - 3) << 12 | at << 1 | 1;
            out.push(v as u8); out.push((v >> 8) as u8);
            lit = i + best;
        }
        for k in i..i + step { if k + 3 <= data.len() { let h = key(k); prev[k] = head[h]; head[h] = k; } }
        i += step;
    }
    flush(&mut out, lit, data.len());
    out
}

/// FPK: "FPK\0", a count, then per file a 32 byte name, offset and size. Files follow, aligned to 4 bytes.
pub fn unfpk(d: &[u8]) -> Result<Vec<(String, &[u8])>, String> {
    if d.len() < 8 || &d[..4] != b"FPK\0" { return Err("not an FPK archive".into()); }
    let n = u32le(d, 4)? as usize;
    if n > (d.len() - 8) / 40 { return Err("FPK archive claims too many files".into()); }
    (0..n).map(|i| {
        let e = 8 + i * 40;
        let name = d[e..e + 32].split(|&b| b == 0).next().unwrap();
        let (at, size) = (u32le(d, e + 32)? as usize, u32le(d, e + 36)? as usize);
        let body = at.checked_add(size).and_then(|end| d.get(at..end)).ok_or("FPK archive: a file lies beyond its end")?;
        Ok((String::from_utf8_lossy(name).into_owned(), body))
    }).collect()
}

/// The archive `orig` with other contents for its files, in the same order.
pub fn fpk(orig: &[u8], bodies: &[Vec<u8>]) -> Vec<u8> {
    let head = 8 + bodies.len() * 40;
    let mut out = orig[..head].to_vec();
    for (i, b) in bodies.iter().enumerate() {
        let at = out.len();
        out[8 + i * 40 + 32..8 + i * 40 + 36].copy_from_slice(&(at as u32).to_le_bytes());
        out[8 + i * 40 + 36..8 + i * 40 + 40].copy_from_slice(&(b.len() as u32).to_le_bytes());
        out.extend_from_slice(b);
        while out.len() % 4 != 0 { out.push(0); }
    }
    out
}

/// Visits every file inside `d` (through ASH and FPK, to any depth) with its path inside; where `f` gives new bytes, the
/// containers around them are rebuilt. None: nothing changed.
pub fn walk(d: &[u8], path: &str, f: &mut dyn FnMut(&str, &[u8]) -> Result<Option<Vec<u8>>, String>) -> Result<Option<Vec<u8>>, String> {
    if d.starts_with(b"ASH\0") {
        let inner = unash(d).map_err(|e| format!("{path}: {e}"))?;
        return Ok(walk(&inner, path, f)?.map(|n| ash(&n, d)));
    }
    if d.starts_with(b"FPK\0") {
        let files = unfpk(d).map_err(|e| format!("{path}: {e}"))?;
        let mut bodies = Vec::with_capacity(files.len());
        let mut changed = false;
        for (name, body) in files {
            let new = walk(body, &format!("{path}/{name}"), f)?;
            changed |= new.is_some();
            bodies.push(new.unwrap_or_else(|| body.to_vec()));
        }
        return Ok(changed.then(|| fpk(d, &bodies)));
    }
    f(path, d)
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn ash_round_trip() {
        let data: Vec<u8> = (0..20000u32).map(|i| if i % 7000 < 3000 { (i % 13) as u8 } else { (i.wrapping_mul(2654435761) >> 24) as u8 }).collect();
        let packed = ash(&data, &[]);
        assert_eq!(unash(&packed).unwrap(), data);
        assert!(packed.len() < data.len());
        assert_eq!(unash(&ash(&[], &[])).unwrap(), Vec::<u8>::new());
    }
    #[test]
    fn broken_files_are_refused() {
        assert!(unash(b"ASH\0\xff\xff\xff\xff\0\0\0\0\0\0\0\0").is_err());
        assert!(unash(b"ASH\0\x08\0\0\0\0\0\0\0\0\0\0\0\x01\x00").is_err());
        assert!(unfpk(b"FPK\0\xff\xff\xff\x7f").is_err());
    }
}
