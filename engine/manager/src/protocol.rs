//! JSONL v1, bounded even when a peer never sends a newline.
use serde::Deserialize;
use serde_json::{json, Value};
use std::io::{self, BufRead};

pub const MAX_LINE: usize = 16 * 1024;
#[derive(Deserialize, Debug)]
#[serde(deny_unknown_fields)]
pub struct Request {
    pub version: u32,
    pub request_id: String,
    pub session_id: String,
    #[serde(rename = "type")]
    pub kind: String,
    #[serde(default)]
    pub serial: Option<String>,
    #[serde(default)]
    pub record: bool,
    #[serde(default)]
    pub auto_retry: bool,
    /// Negotiated JSONL v1 extension; omitted by old clients.
    #[serde(default)]
    pub profiler: Option<bool>,
}

pub fn id_ok(s: &str) -> bool {
    !s.is_empty()
        && s.len() <= 64
        && s.bytes()
            .all(|b| b.is_ascii_alphanumeric() || b"._-".contains(&b))
}
pub fn event(r: &str, s: &str, kind: &str, fields: Value) -> Value {
    let mut v = json!({"version":1,"request_id":r,"session_id":s,"type":kind});
    if let Some(m) = fields.as_object() {
        for (k, x) in m {
            v[k] = x.clone();
        }
    }
    v
}
pub fn error(r: &str, s: &str, code: &str) -> Value {
    event(r, s, "error", json!({"code":code}))
}

/// Consume at most MAX_LINE into memory; discard the rest of that line.
pub fn read_line<R: BufRead>(r: &mut R) -> io::Result<Option<Result<Vec<u8>, &'static str>>> {
    let mut bytes = Vec::new();
    let mut long = false;
    loop {
        let buf = r.fill_buf()?;
        if buf.is_empty() {
            return Ok(if bytes.is_empty() && !long {
                None
            } else {
                Some(Err("incomplete_line"))
            });
        }
        let end = buf.iter().position(|b| *b == b'\n');
        let n = end.unwrap_or(buf.len());
        if !long && bytes.len() + n <= MAX_LINE {
            bytes.extend_from_slice(&buf[..n]);
        } else {
            long = true;
        }
        r.consume(n + usize::from(end.is_some()));
        if end.is_some() {
            return Ok(Some(if long {
                Err("line_too_long")
            } else {
                Ok(bytes)
            }));
        }
    }
}
pub fn parse(raw: &[u8]) -> Result<Request, Value> {
    let v: Value = serde_json::from_slice(raw).map_err(|_| error("", "", "invalid_json"))?;
    let r = v["request_id"].as_str().filter(|s| id_ok(s)).unwrap_or("");
    let s = v["session_id"].as_str().filter(|s| id_ok(s)).unwrap_or("");
    if v["version"] != 1 {
        return Err(error(r, s, "unsupported_version"));
    }
    let x: Request = serde_json::from_slice(raw).map_err(|_| error(r, s, "invalid_request"))?;
    if !id_ok(&x.request_id)
        || (!(x.kind == "list" && x.session_id.is_empty()) && !id_ok(&x.session_id))
    {
        return Err(error(r, s, "invalid_id"));
    }
    if !matches!(
        x.kind.as_str(),
        "list" | "start" | "stop" | "retry" | "get_metrics"
    ) {
        return Err(error(r, s, "unknown_command"));
    }
    if x.kind != "start" && (x.serial.is_some() || x.record || x.auto_retry) {
        return Err(error(r, s, "invalid_request"));
    }
    if x.kind != "get_metrics" && x.profiler.is_some() {
        return Err(error(r, s, "invalid_request"));
    }
    Ok(x)
}
