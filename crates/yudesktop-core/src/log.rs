//! 操作日志：记录每次移动，支持一键回滚。

use std::fs::{self, OpenOptions};
use std::io::{BufRead, BufReader, Write};
use std::path::{Path, PathBuf};

use chrono::Local;
use serde::{Deserialize, Serialize};

use crate::MovePlan;

/// 一条移动记录。
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct ActionRecord {
    /// ISO 风格本地时间
    pub timestamp: String,
    pub from: PathBuf,
    pub to: PathBuf,
    /// 是否已回滚
    pub rolled_back: bool,
}

impl ActionRecord {
    pub fn new(plan: &MovePlan) -> Self {
        Self {
            timestamp: Local::now().to_rfc3339(),
            from: plan.from.clone(),
            to: plan.to.clone(),
            rolled_back: false,
        }
    }
}

/// JSONL 日志：每行一条记录，追加写入，便于人工检查与程序回滚。
#[derive(Debug, Clone)]
pub struct ActionLog {
    path: PathBuf,
}

impl ActionLog {
    pub fn new(path: impl Into<PathBuf>) -> Self {
        Self { path: path.into() }
    }

    /// 追加一条记录。
    pub fn append(&self, record: &ActionRecord) -> Result<(), LogError> {
        if let Some(parent) = self.path.parent() {
            fs::create_dir_all(parent)?;
        }
        let mut file = OpenOptions::new()
            .create(true)
            .append(true)
            .open(&self.path)?;
        let line = serde_json::to_string(record)?;
        writeln!(file, "{}", line)?;
        Ok(())
    }

    /// 读取全部记录。文件不存在时返回空列表。
    pub fn read_all(&self) -> Result<Vec<ActionRecord>, LogError> {
        if !self.path.exists() {
            return Ok(Vec::new());
        }
        let file = fs::File::open(&self.path)?;
        let mut records = Vec::new();
        for line in BufReader::new(file).lines() {
            let line = line?;
            if line.trim().is_empty() {
                continue;
            }
            records.push(serde_json::from_str(&line)?);
        }
        Ok(records)
    }

    /// 统计未回滚的记录数。
    pub fn pending_count(&self) -> Result<usize, LogError> {
        Ok(self.read_all()?.iter().filter(|r| !r.rolled_back).count())
    }

    /// 回滚最近 N 条未回滚记录（LIFO），返回成功回滚的路径对。
    pub fn rollback_last(&self, n: usize) -> Result<Vec<(PathBuf, PathBuf)>, LogError> {
        let mut records = self.read_all()?;
        let mut done = Vec::new();
        for record in records.iter_mut().rev().filter(|r| !r.rolled_back).take(n) {
            if record.to.exists() {
                if let Some(parent) = record.from.parent() {
                    fs::create_dir_all(parent)?;
                }
                fs::rename(&record.to, &record.from)?;
                done.push((record.to.clone(), record.from.clone()));
            }
            record.rolled_back = true;
        }
        if !done.is_empty() {
            self.rewrite_all(&records)?;
        }
        Ok(done)
    }

    fn rewrite_all(&self, records: &[ActionRecord]) -> Result<(), LogError> {
        let mut file = fs::File::create(&self.path)?;
        for record in records {
            let line = serde_json::to_string(record)?;
            writeln!(file, "{}", line)?;
        }
        Ok(())
    }

    pub fn path(&self) -> &Path {
        &self.path
    }
}

#[derive(Debug, thiserror::Error)]
pub enum LogError {
    #[error("IO error: {0}")]
    Io(#[from] std::io::Error),
    #[error("JSON error: {0}")]
    Json(#[from] serde_json::Error),
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::{Category, DesktopItem};

    fn plan(from: &Path, to: &Path) -> MovePlan {
        MovePlan {
            item: DesktopItem::new(from),
            category: Category::Other,
            from: from.to_path_buf(),
            to: to.to_path_buf(),
        }
    }

    #[test]
    fn append_read_and_rollback() {
        let dir = tempfile::tempdir().unwrap();
        let log = ActionLog::new(dir.path().join("actions.jsonl"));
        let from = dir.path().join("a.txt");
        let to = dir.path().join("_sorted/others/a.txt");
        fs::create_dir_all(to.parent().unwrap()).unwrap();
        fs::write(&from, "hello").unwrap();
        fs::rename(&from, &to).unwrap();

        log.append(&ActionRecord::new(&plan(&from, &to))).unwrap();
        assert_eq!(log.pending_count().unwrap(), 1);

        let done = log.rollback_last(1).unwrap();
        assert_eq!(done.len(), 1);
        assert!(from.exists());
        assert!(!to.exists());
        assert_eq!(log.pending_count().unwrap(), 0);
    }

    #[test]
    fn missing_file_returns_empty() {
        let dir = tempfile::tempdir().unwrap();
        let log = ActionLog::new(dir.path().join("missing.jsonl"));
        assert!(log.read_all().unwrap().is_empty());
    }
}
