//! dqmpack: the game's texts, battle tables and pictures for editing, and back into a mod (see docs/MODS.md of the game).
mod arc;
mod pic;
mod png;
mod table;
mod text;

use std::collections::BTreeMap;
use std::fs;
use std::path::{Path, PathBuf};

const USAGE: &str = "usage:
  dqmpack texts       <extracted> <texts.txt>              every text of the game, one line each
  dqmpack texts-pack  <extracted> <texts.txt> <mod>        the files with changed lines, into the mod's data folder
  dqmpack tables      <extracted> <folder>                 the battle tables as tab separated .tsv files
  dqmpack tables-pack <extracted> <folder> <mod>           the changed tables, into the mod
  dqmpack pictures    <extracted> <folder> [name]          textures and backgrounds as PNG (name: only files with it in theirs)
  dqmpack pictures-pack <extracted> <folder> <mod>         the files with changed pictures, into the mod
<extracted> is the folder the game was built from (with arm9.bin and data/). <mod> is a mod's folder, e.g. mods/my-mod.";

struct Game { data: PathBuf, chars: text::Charset, code: String }

fn open(extracted: &Path) -> Result<Game, String> {
    let arm9 = fs::read(extracted.join("arm9.bin")).map_err(|_| format!("{} has no arm9.bin: give the 'extracted' folder of the installed game", extracted.display()))?;
    // the release (CJRP, CJRE): a mod made from one is not loaded over the other's files
    let code = fs::read(extracted.join("header.bin")).ok().and_then(|h| h.get(12..16).map(|c| String::from_utf8_lossy(c).into_owned()));
    Ok(Game { data: extracted.join("data"), chars: text::Charset::from_program(&arm9)?, code: code.filter(|c| c.starts_with("CJR")).unwrap_or_else(|| "any".into()) })
}
/// The names of the game's files, sorted.
fn files(data: &Path) -> Result<Vec<String>, String> {
    fn go(dir: &Path, prefix: &str, out: &mut Vec<String>) -> std::io::Result<()> {
        for e in fs::read_dir(dir)? {
            let e = e?; let name = format!("{prefix}{}", e.file_name().to_string_lossy());
            if e.file_type()?.is_dir() { go(&e.path(), &format!("{name}/"), out)?; } else { out.push(name); }
        }
        Ok(())
    }
    let mut v = Vec::new();
    go(data, "", &mut v).map_err(|e| format!("{}: {e}", data.display()))?;
    v.sort();
    Ok(v)
}
fn read(p: &Path) -> Result<Vec<u8>, String> { fs::read(p).map_err(|e| format!("{}: {e}", p.display())) }
fn write(p: &Path, d: &[u8]) -> Result<(), String> {
    if let Some(dir) = p.parent() { fs::create_dir_all(dir).map_err(|e| format!("{}: {e}", dir.display()))?; }
    fs::write(p, d).map_err(|e| format!("{}: {e}", p.display()))
}
/// A changed file goes to <mod>/data/<its own name>; a mod without a mod.ini gets a simple one.
fn put(moddir: &Path, game: &str, name: &str, d: &[u8]) -> Result<(), String> {
    write(&moddir.join("data").join(name), d)?;
    let ini = moddir.join("mod.ini");
    if !ini.exists() {
        let id = moddir.file_name().map_or_else(|| "mod".into(), |n| n.to_string_lossy().into_owned());
        write(&ini, format!("name = {id}\nversion = 1.0\ndescription = Made with dqmpack.\ngame = {game}\n").as_bytes())?;
    }
    Ok(())
}

/* ---- texts ---- */
fn texts(g: &Game, out: &Path) -> Result<String, String> {
    let mut s = String::from("# Change the text after the =. Keep the {..} codes ({e315} is a new line) and the [..] lines.\n");
    let mut n = 0;
    for name in files(&g.data)? {
        let d = read(&g.data.join(&name))?;
        arc::walk(&d, &name, &mut |path, d| {
            let t = text::texts_of(&g.chars, path, d);
            if t.values().any(|v| !v.is_empty()) {
                s += &format!("\n[{path}]\n");
                for (k, v) in t { s += &format!("{k} = {v}\n"); n += 1; }
            }
            Ok(None)
        })?;
    }
    write(out, s.as_bytes())?;
    Ok(format!("{n} texts written to {}", out.display()))
}
fn texts_pack(g: &Game, txt: &Path, moddir: &Path) -> Result<String, String> {
    let s = String::from_utf8(read(txt)?).map_err(|_| "the text file is not UTF-8".to_string())?;
    let mut sections: BTreeMap<String, BTreeMap<usize, String>> = BTreeMap::new();
    let mut at = None;
    for (n, line) in s.trim_start_matches('\u{feff}').lines().enumerate() {
        let line = line.trim_end_matches('\r');
        if line.starts_with('[') && line.ends_with(']') { at = Some(line[1..line.len() - 1].to_string()); continue; }
        if line.is_empty() || line.starts_with('#') { continue; }
        let parsed = line.split_once(" =").and_then(|(k, v)| Some((k.parse::<usize>().ok()?, v.strip_prefix(' ').unwrap_or(v))));
        let (Some(sec), Some((k, v))) = (&at, parsed) else { return Err(format!("line {}: expected 'number = text' under a [file] line", n + 1)) };
        sections.entry(sec.clone()).or_default().insert(k, v.to_string());
    }
    let mut count = 0;
    let tops: std::collections::BTreeSet<&str> = sections.keys().map(|k| k.split('/').next().unwrap()).collect();
    let known = files(&g.data)?;
    for top in tops {
        if !known.iter().any(|f| f == top) { return Err(format!("the game has no file {top}")); }
        let d = read(&g.data.join(top))?;
        let mut seen = 0;
        let new = arc::walk(&d, top, &mut |path, d| match sections.get(path) { Some(t) => { seen += 1; text::pack(&g.chars, path, d, t) } None => Ok(None) })?;
        if seen < sections.keys().filter(|k| k.split('/').next() == Some(top)).count() { return Err(format!("a [..] line names a part {top} does not have")); }
        if let Some(new) = new { put(moddir, &g.code, top, &new)?; count += 1; }
    }
    Ok(if count == 0 { "no line was changed".into() } else { format!("{count} files with changed texts written to {}", moddir.display()) })
}

/* ---- tables ---- */
fn tables(g: &Game, out: &Path) -> Result<String, String> {
    // monster names, to tell the rows of the enemy table apart
    let mut names = BTreeMap::new();
    if let Ok(d) = read(&g.data.join("msg_monstername.binA")) {
        arc::walk(&d, "msg_monstername.binA", &mut |path, d| { if path.ends_with('E') { names = text::texts_of(&g.chars, path, d); } Ok(None) })?;
    }
    for t in &table::TABLES {
        let tsv = t.export(&read(&g.data.join(t.file))?, &|id| names.get(&(id as usize)).cloned().filter(|_| id != 0))?;
        write(&out.join(format!("{}.tsv", t.file.trim_end_matches(".bin"))), tsv.as_bytes())?;
    }
    Ok(format!("{} tables written to {}", table::TABLES.len(), out.display()))
}
fn tables_pack(g: &Game, dir: &Path, moddir: &Path) -> Result<String, String> {
    let mut changed = Vec::new();
    for t in &table::TABLES {
        let p = dir.join(format!("{}.tsv", t.file.trim_end_matches(".bin")));
        if !p.is_file() { continue; }
        let tsv = String::from_utf8(read(&p)?).map_err(|_| format!("{} is not UTF-8", p.display()))?;
        if let Some(new) = t.pack(&read(&g.data.join(t.file))?, tsv.trim_start_matches('\u{feff}'))? { put(moddir, &g.code, t.file, &new)?; changed.push(t.file); }
    }
    Ok(if changed.is_empty() { "no value was changed".into() } else { format!("changed: {}", changed.join(", ")) })
}

/* ---- pictures ---- */
/// A path inside the game's files as one harmless file name: the names in archives are data, they never choose a folder.
fn flat(path: &str) -> String {
    path.replace('/', "__").replace(|c: char| !c.is_ascii_alphanumeric() && !matches!(c, '_' | '-' | '.'), "_")
}
/// The pictures of one file (after ASH / FPK): (PNG name, texture number; None for a D16 background).
fn pictures_of(path: &str, d: &[u8]) -> Result<Vec<(String, Option<usize>)>, String> {
    let flat = flat(path);
    if d.starts_with(b"D16\0") { return Ok(vec![(format!("{flat}.png"), None)]); }
    let t = pic::textures(d).map_err(|e| format!("{path}: {e}"))?;
    Ok(t.iter().enumerate().map(|(i, t)| (format!("{flat}__{}.png", t.name.replace(|c: char| !c.is_ascii_alphanumeric() && c != '_' && c != '-', "_")), Some(i))).collect())
}
fn pictures(g: &Game, out: &Path, only: Option<&str>) -> Result<String, String> {
    let mut n = 0;
    for name in files(&g.data)?.into_iter().filter(|f| only.is_none_or(|o| f.contains(o))) {
        let d = read(&g.data.join(&name))?;
        arc::walk(&d, &name, &mut |path, d| {
            for (file, k) in pictures_of(path, d)? {
                let png = match k { None => pic::d16_export(d)?, Some(k) => pic::textures(d)?[k].export(d) };
                write(&out.join(file), &png)?; n += 1;
            }
            Ok(None)
        })?;
    }
    Ok(format!("{n} pictures written to {} (keep the file names; delete the ones you do not change)", out.display()))
}
fn pictures_pack(g: &Game, dir: &Path, moddir: &Path) -> Result<String, String> {
    let mut wanted: BTreeMap<String, PathBuf> = BTreeMap::new();
    for e in fs::read_dir(dir).map_err(|e| format!("{}: {e}", dir.display()))? {
        let p = e.map_err(|e| e.to_string())?.path();
        let n = p.file_name().unwrap().to_string_lossy().into_owned();
        if n.ends_with(".png") { wanted.insert(n, p); }
    }
    let mut count = 0;
    let mut used = std::collections::BTreeSet::new();
    for name in files(&g.data)? {
        let flat = flat(&name);
        if !wanted.keys().any(|w| w.starts_with(&format!("{flat}.")) || w.starts_with(&format!("{flat}__"))) { continue; }
        let d = read(&g.data.join(&name))?;
        let new = arc::walk(&d, &name, &mut |path, d| {
            let mut out = d.to_vec();
            for (file, k) in pictures_of(path, d)? {
                let Some(p) = wanted.get(&file) else { continue };
                used.insert(file.clone());
                let img = png::read(&read(p)?).map_err(|e| format!("{file}: {e}"))?;
                // an untouched export is left alone, so that packing changes nothing
                let same = |a: &[u8]| png::read(a).map(|a| pic::rgba_of(&a) == pic::rgba_of(&img)).unwrap_or(false);
                match k {
                    None => if !same(&pic::d16_export(&out)?) { out = pic::d16_pack(&out, &img).map_err(|e| format!("{file}: {e}"))?; },
                    Some(k) => { let t = &pic::textures(d)?[k]; if !same(&t.export(&out)) { t.import(&mut out, &img)?; } }
                }
            }
            Ok((out != d).then_some(out))
        })?;
        if let Some(new) = new { put(moddir, &g.code, &name, &new)?; count += 1; }
    }
    if let Some(w) = wanted.keys().find(|w| !used.contains(*w)) { return Err(format!("{w}: the game has no picture of that name")); }
    Ok(if count == 0 { "no picture was changed".into() } else { format!("{count} files with changed pictures written to {}", moddir.display()) })
}

fn run(a: &[String]) -> Result<String, String> {
    let p = |i: usize| a.get(i).map(Path::new).ok_or_else(|| USAGE.to_string());
    let cmd = a.first().map(String::as_str).unwrap_or("");
    if !matches!(cmd, "texts" | "texts-pack" | "tables" | "tables-pack" | "pictures" | "pictures-pack") { return Err(USAGE.into()); }
    let g = open(p(1)?)?;
    match cmd {
        "texts" => texts(&g, p(2)?),
        "texts-pack" => texts_pack(&g, p(2)?, p(3)?),
        "tables" => tables(&g, p(2)?),
        "tables-pack" => tables_pack(&g, p(2)?, p(3)?),
        "pictures" => pictures(&g, p(2)?, a.get(3).map(String::as_str)),
        _ => pictures_pack(&g, p(2)?, p(3)?),
    }
}

fn main() {
    let a: Vec<String> = std::env::args().skip(1).collect();
    match run(&a) {
        Ok(m) => println!("{m}"),
        Err(e) => { eprintln!("dqmpack: {e}"); std::process::exit(1) }
    }
}

#[cfg(test)]
mod tests {
    #[test]
    fn archive_names_stay_file_names() {
        assert_eq!(super::flat("a.e/..\\..\\x:y/b.d16"), "a.e__.._.._x_y__b.d16");
        assert_eq!(super::flat("cool.m"), "cool.m");
    }
}
