//! The battle tables as tab separated text: one row a record, one column a value. Columns whose meaning is known have a name,
//! the others their byte offset; every value can be changed. Rows and columns are never added or removed.

pub struct Table { pub file: &'static str, head: usize, record: usize, size: usize, names: &'static [(usize, &'static str)] }

pub const TABLES: [Table; 5] = [
    Table { file: "BtlEnmyPrm2.bin", head: 8, record: 100, size: 2, names: &[(0, "species"), (48, "hp"), (50, "mp"), (52, "attack"), (54, "defence"), (56, "agility"), (58, "wisdom")] },
    Table { file: "ItemTbl.bin", head: 8, record: 88, size: 2, names: &[] },
    Table { file: "SkillTbl.bin", head: 8, record: 180, size: 2, names: &[] },
    Table { file: "LevelUpTbl.bin", head: 0, record: 400, size: 4, names: &[] },        // a row is a curve: experience for each of 100 levels
    Table { file: "SkillPointTbl.bin", head: 0, record: 1, size: 1, names: &[(0, "points")] },   // a row is a level
];

impl Table {
    fn column(&self, at: usize) -> String { self.names.iter().find(|n| n.0 == at).map_or_else(|| format!("at{at}"), |n| n.1.to_string()) }
    fn value(&self, d: &[u8], at: usize) -> u32 { d[at..at + self.size].iter().rev().fold(0, |v, &b| v << 8 | b as u32) }
    fn rows(&self, d: &[u8]) -> Result<usize, String> {
        match d.len().checked_sub(self.head) { Some(n) if n % self.record == 0 => Ok(n / self.record), _ => Err(format!("{}: not the expected size", self.file)) }
    }

    /// `name(row)`: a readable name shown in a column of its own (ignored when packing).
    pub fn export(&self, d: &[u8], name: &dyn Fn(u32) -> Option<String>) -> Result<String, String> {
        let columns: Vec<usize> = (0..self.record).step_by(self.size).collect();
        let named = !self.names.is_empty() && self.names[0].1 == "species";
        let mut out = String::from("row");
        if named { out += "\tname"; }
        for &c in &columns { out += "\t"; out += &self.column(c); }
        out += "\n";
        for r in 0..self.rows(d)? {
            let base = self.head + r * self.record;
            out += &r.to_string();
            if named { out += "\t"; out += &name(self.value(d, base)).unwrap_or_default(); }
            for &c in &columns { out += "\t"; out += &self.value(d, base + c).to_string(); }
            out += "\n";
        }
        Ok(out)
    }

    /// The table with the values of `tsv`; None when all are as they were.
    pub fn pack(&self, d: &[u8], tsv: &str) -> Result<Option<Vec<u8>>, String> {
        let rows = self.rows(d)?;
        let mut lines = tsv.lines();
        let head: Vec<&str> = lines.next().ok_or_else(|| format!("{}: the file is empty", self.file))?.trim_end().split('\t').collect();
        let offsets: Vec<Option<usize>> = head.iter().map(|h| {
            if *h == "row" || *h == "name" { return Ok(None); }
            (0..self.record).step_by(self.size).find(|&c| self.column(c) == *h).map(Some).ok_or_else(|| format!("{}: unknown column '{h}'", self.file))
        }).collect::<Result<_, String>>()?;
        let key = head.iter().position(|h| *h == "row").ok_or_else(|| format!("{}: the column 'row' is missing", self.file))?;
        let mut out = d.to_vec();
        for (n, line) in lines.enumerate() {
            if line.trim().is_empty() { continue; }
            let cells: Vec<&str> = line.split('\t').collect();
            let at = |what: &str| format!("{}, line {}: {what}", self.file, n + 2);
            if cells.len() != head.len() { return Err(at("a column is missing or there is one too many")); }
            let r: usize = cells[key].trim().parse().ok().filter(|&r| r < rows).ok_or_else(|| at("no such row"))?;
            for (cell, off) in cells.iter().zip(&offsets) {
                let Some(off) = off else { continue };
                let max = if self.size == 4 { u32::MAX } else { (1 << (8 * self.size)) - 1 };
                let v: u32 = cell.trim().parse().ok().filter(|&v| v <= max).ok_or_else(|| at(&format!("'{cell}' is not a number from 0 to {max}")))?;
                let p = self.head + r * self.record + off;
                out[p..p + self.size].copy_from_slice(&v.to_le_bytes()[..self.size]);
            }
        }
        Ok((out != d).then_some(out))
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn a_changed_value_and_nothing_else() {
        let t = &TABLES[0];
        let mut d = vec![0u8; 8 + 200];
        d[8] = 5; d[8 + 48] = 30;
        let tsv = t.export(&d, &|id| Some(format!("m{id}"))).unwrap();
        assert!(tsv.starts_with("row\tname\tspecies\tat2\t"));
        assert!(t.pack(&d, &tsv).unwrap().is_none());
        let out = t.pack(&d, &tsv.replacen("\t30\t", "\t999\t", 1)).unwrap().unwrap();
        assert_eq!(u16::from_le_bytes([out[56], out[57]]), 999);
        assert_eq!(out.iter().zip(&d).filter(|(a, b)| a != b).count(), 2);
        assert!(t.pack(&d, &tsv.replacen("\t30\t", "\t70000\t", 1)).is_err());
        assert!(t.pack(&d, "row\tnope\n").is_err());
    }
}
