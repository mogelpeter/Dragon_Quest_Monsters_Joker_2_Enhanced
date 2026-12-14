//! Pictures: the textures of 3D models (the TEX0 block of BMD0 / BTX0 files) and the 16 bit backgrounds ("D16").
use crate::arc::{u16le, u32le};
use crate::png;

fn rgb8(c: u16) -> [u8; 3] { let f = |v: u16| ((v & 31) << 3 | (v & 31) >> 2) as u8; [f(c), f(c >> 5), f(c >> 10)] }
fn rgb5(p: &[u8]) -> u16 { (p[0] >> 3) as u16 | ((p[1] >> 3) as u16) << 5 | ((p[2] >> 3) as u16) << 10 }

/* ---- D16: "D16\0", width, height, 15 bit pixels ---- */
pub fn d16_export(d: &[u8]) -> Result<Vec<u8>, String> {
    let (w, h) = (u16le(d, 4)? as usize, u16le(d, 6)? as usize);
    let px = d.get(8..8 + w * h * 2).filter(|_| w > 0 && h > 0 && w <= 1024 && h <= 1024).ok_or("D16 picture: bad size")?;
    let rgba: Vec<u8> = px.chunks(2).flat_map(|p| { let c = rgb8(u16::from_le_bytes([p[0], p[1]])); [c[0], c[1], c[2], 255] }).collect();
    Ok(png::write_rgba(w, h, &rgba))
}
pub fn d16_pack(d: &[u8], img: &png::Image) -> Result<Vec<u8>, String> {
    let (w, h) = (u16le(d, 4)? as usize, u16le(d, 6)? as usize);
    if img.w != w || img.h != h { return Err(format!("the picture must stay {w} x {h}")); }
    let rgba = rgba_of(img);
    let mut out = d.to_vec();
    for i in 0..w * h {
        let old = u16le(d, 8 + 2 * i)?;
        let new = rgb5(&rgba[4 * i..]) | old & 0x8000;                          // the top bit stays as it was
        out[8 + 2 * i..10 + 2 * i].copy_from_slice(&new.to_le_bytes());
    }
    Ok(out)
}
pub fn rgba_of(img: &png::Image) -> Vec<u8> {
    match &img.palette { Some(p) => img.px.iter().flat_map(|&i| p.get(i as usize).copied().unwrap_or([0, 0, 0, 255])).collect(), None => img.px.clone() }
}

/* ---- textures ---- */
pub struct Texture { pub name: String, format: u32, pub w: usize, pub h: usize, clear0: bool, at: usize, pal: Option<usize>, colors: usize }

/// The textures of a model or texture file, without the 4x4 compressed ones (format 5). Empty for other files.
pub fn textures(d: &[u8]) -> Result<Vec<Texture>, String> {
    if !(d.starts_with(b"BMD0") || d.starts_with(b"BTX0")) { return Ok(Vec::new()); }
    let blocks = u16le(d, 14)? as usize;
    let mut tex0 = None;
    for i in 0..blocks.min(8) { let at = u32le(d, 16 + 4 * i)? as usize; if d.get(at..at + 4) == Some(b"TEX0") { tex0 = Some(at); } }
    let Some(t) = tex0 else { return Ok(Vec::new()) };
    let data = t + u32le(d, t + 0x14)? as usize;
    let pal_size = (u32le(d, t + 0x30)? as usize & 0xFFFF) << 3;
    let pal_data = t + u32le(d, t + 0x38)? as usize;
    // a dictionary: a count, a tree (not needed), the entries, their 16 byte names
    let dict = |at: usize| -> Result<Vec<(usize, String)>, String> {
        let count = *d.get(at + 1).ok_or("texture list ends too early")? as usize;
        let entries = at + u16le(d, at + 6)? as usize;
        let size = u16le(d, entries)? as usize;
        let names = entries + 4 + count * size;
        (0..count).map(|i| {
            let n = d.get(names + 16 * i..names + 16 * i + 16).ok_or("texture names end too early")?;
            Ok((entries + 4 + i * size, String::from_utf8_lossy(n.split(|&b| b == 0).next().unwrap()).into_owned()))
        }).collect()
    };
    let list = dict(t + u16le(d, t + 0x0E)? as usize)?;
    let pals = dict(t + u32le(d, t + 0x34)? as usize)?;
    let mut out = Vec::new();
    for (i, (entry, name)) in list.iter().enumerate() {
        let param = u16le(d, entry + 2)? as u32;
        let format = param >> 10 & 7;
        let (w, h) = (8usize << (param >> 4 & 7), 8usize << (param >> 7 & 7));
        let bits = match format { 2 => 2, 3 => 4, 1 | 4 | 6 => 8, 7 => 16, _ => continue };
        let at = data + ((u16le(d, *entry)? as usize) << 3);
        if at + w * h * bits / 8 > d.len() { return Err(format!("texture {name} lies beyond the file")); }
        // the palette of the same name (often with "_pl"), else the one at the same place
        let p = pals.iter().position(|p| p.1.trim_end_matches("_pl") == name).unwrap_or(i.min(pals.len().saturating_sub(1)));
        let pal = if format == 7 { None } else { let Some(p) = pals.get(p) else { continue }; Some(pal_data + ((u16le(d, p.0)? as usize) << 3)) };
        let mut colors = match format { 1 => 32, 2 => 4, 3 => 16, 4 => 256, 6 => 8, _ => 0 };
        if let Some(p) = pal { colors = colors.min((pal_data + pal_size).min(d.len()).saturating_sub(p) / 2); if colors == 0 { continue; } }
        out.push(Texture { name: name.clone(), format, w, h, clear0: param >> 13 & 1 != 0 && matches!(format, 2..=4), at, pal, colors });
    }
    Ok(out)
}

impl Texture {
    fn palette(&self, d: &[u8]) -> Vec<[u8; 4]> {
        let p = self.pal.unwrap_or(0);
        (0..self.colors).map(|i| { let c = rgb8(u16::from_le_bytes([d[p + 2 * i], d[p + 2 * i + 1]])); [c[0], c[1], c[2], if i == 0 && self.clear0 { 0 } else { 255 }] }).collect()
    }
    fn index(&self, d: &[u8], i: usize) -> usize {
        match self.format { 2 => (d[self.at + i / 4] >> (i % 4 * 2) & 3) as usize, 3 => (d[self.at + i / 2] >> (i % 2 * 4) & 15) as usize, _ => d[self.at + i] as usize }
    }

    /// Palette textures become palette PNGs (colour numbers kept), the ones with see-through pixels and the direct ones RGBA.
    pub fn export(&self, d: &[u8]) -> Vec<u8> {
        let n = self.w * self.h;
        if matches!(self.format, 2..=4) {
            let mut pal = self.palette(d);
            let px: Vec<u8> = (0..n).map(|i| self.index(d, i) as u8).collect();
            let need = px.iter().copied().max().unwrap_or(0) as usize + 1;
            if pal.len() < need { pal.resize(need, [0, 0, 0, 255]); }
            return png::write_indexed(self.w, self.h, &pal.iter().map(|c| [c[0], c[1], c[2]]).collect::<Vec<_>>(), &px);
        }
        let pal = if self.pal.is_some() { self.palette(d) } else { Vec::new() };
        let rgba: Vec<u8> = (0..n).flat_map(|i| {
            if self.format == 7 {
                let c = u16::from_le_bytes([d[self.at + 2 * i], d[self.at + 2 * i + 1]]);
                let k = rgb8(c); [k[0], k[1], k[2], if c & 0x8000 != 0 { 255 } else { 0 }]
            } else {
                let b = d[self.at + i];
                let (idx, a) = if self.format == 1 { (b & 31, (b >> 5) as u32 * 255 / 7) } else { (b & 7, (b >> 3) as u32 * 255 / 31) };
                let k = pal.get(idx as usize).copied().unwrap_or([0, 0, 0, 255]); [k[0], k[1], k[2], a as u8]
            }
        }).collect();
        png::write_rgba(self.w, self.h, &rgba)
    }

    /// Writes the picture into `out` (a copy of the file). A palette PNG keeps its colour numbers and may bring new colours;
    /// other pictures take the nearest of the texture's colours.
    pub fn import(&self, out: &mut [u8], img: &png::Image) -> Result<(), String> {
        if img.w != self.w || img.h != self.h { return Err(format!("{}: the picture must stay {} x {}", self.name, self.w, self.h)); }
        let n = self.w * self.h;
        let rgba = rgba_of(img);
        if self.format == 7 {
            for i in 0..n { let c = rgb5(&rgba[4 * i..]) | if rgba[4 * i + 3] >= 128 { 0x8000 } else { 0 }; out[self.at + 2 * i..self.at + 2 * i + 2].copy_from_slice(&c.to_le_bytes()); }
            return Ok(());
        }
        let mut pal = self.palette(out);
        let indexed = matches!(self.format, 2..=4) && img.palette.is_some() && img.px.iter().all(|&i| (i as usize) < self.colors);
        if indexed {
            let p = self.pal.unwrap();
            for (i, c) in img.palette.as_ref().unwrap().iter().enumerate().take(self.colors) {
                if rgb5(c) != rgb5(&pal[i]) { out[p + 2 * i..p + 2 * i + 2].copy_from_slice(&rgb5(c).to_le_bytes()); pal[i] = [c[0], c[1], c[2], pal[i][3]]; }
            }
        }
        let first = if self.clear0 { 1 } else { 0 };
        let nearest = |c: &[u8]| -> usize {
            (first..pal.len()).min_by_key(|&i| (0..3).map(|k| (pal[i][k] as i32 - c[k] as i32).pow(2)).sum::<i32>()).unwrap_or(0)
        };
        for i in 0..n {
            let c = &rgba[4 * i..4 * i + 4];
            let v = match self.format {
                2..=4 => if indexed { img.px[i] as usize } else if self.clear0 && c[3] < 128 { 0 } else { nearest(c) },
                1 => nearest(c) | ((c[3] as usize * 7 + 127) / 255) << 5,
                _ => nearest(c) | ((c[3] as usize * 31 + 127) / 255) << 3,
            };
            match self.format {
                2 => { let s = i % 4 * 2; let b = &mut out[self.at + i / 4]; *b = *b & !(3 << s) | (v as u8) << s; }
                3 => { let s = i % 2 * 4; let b = &mut out[self.at + i / 2]; *b = *b & !(15 << s) | (v as u8) << s; }
                _ => out[self.at + i] = v as u8,
            }
        }
        Ok(())
    }
}
