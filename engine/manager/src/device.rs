use serde::Serialize;
use std::collections::BTreeSet;
use std::io::Read;
use std::path::Path;
use std::process::{Command, Stdio};
use std::thread;
use std::time::{Duration, Instant};

#[derive(Serialize, Clone, Debug, Eq, PartialEq)]
pub struct Device {
    pub serial: String,
    pub state: String,
    pub model: Option<String>,
}

pub fn parse(text: &str) -> Result<Vec<Device>, &'static str> {
    let mut lines = text.lines();
    if lines.next().map(str::trim) != Some("List of devices attached") {
        return Err("adb_invalid_response");
    }
    let mut ds = Vec::new();
    let mut seen = BTreeSet::new();
    for l in lines.filter(|l| !l.trim().is_empty()) {
        let mut w = l.split_whitespace();
        let serial = w.next().ok_or("adb_invalid_response")?;
        let state = w.next().ok_or("adb_invalid_response")?;
        if !seen.insert(serial) || serial.len() > 512 {
            return Err("adb_ambiguous_response");
        }
        ds.push(Device {
            serial: serial.into(),
            state: state.into(),
            model: w.find_map(|w| w.strip_prefix("model:").map(String::from)),
        });
    }
    ds.sort_by(|a, b| a.serial.cmp(&b.serial));
    Ok(ds)
}
pub fn discover(adb: &Path) -> Result<Vec<Device>, &'static str> {
    const LIMIT: u64 = 128 * 1024;
    let mut cmd = Command::new(adb);
    #[cfg(windows)]
    {
        use std::os::windows::process::CommandExt;
        cmd.creation_flags(0x08000000); // CREATE_NO_WINDOW: no console flash on discovery
    }
    let mut c = cmd
        .args(["devices", "-l"])
        .stdin(Stdio::null())
        .stdout(Stdio::piped())
        .stderr(Stdio::null())
        .spawn()
        .map_err(|_| "adb_spawn_failed")?;
    let mut out = c.stdout.take().unwrap();
    let reader = thread::spawn(move || {
        let mut bytes = Vec::new();
        out.by_ref()
            .take(LIMIT + 1)
            .read_to_end(&mut bytes)
            .map(|_| bytes)
    });
    let start = Instant::now();
    loop {
        match c.try_wait() {
            Ok(Some(x)) => {
                if !x.success() {
                    return Err("adb_unavailable");
                }
                break;
            }
            Ok(None) if start.elapsed() < Duration::from_secs(2) => {
                thread::sleep(Duration::from_millis(10))
            }
            _ => {
                let _ = c.kill();
                let _ = c.wait();
                return Err("adb_timeout");
            }
        }
    }
    let bytes = reader
        .join()
        .ok()
        .and_then(Result::ok)
        .ok_or("adb_read_failed")?;
    if bytes.len() as u64 > LIMIT {
        return Err("adb_output_limit");
    }
    parse(std::str::from_utf8(&bytes).map_err(|_| "adb_invalid_response")?)
}
pub fn available(ds: &[Device], serial: &str) -> Result<(), &'static str> {
    match ds
        .iter()
        .find(|d| d.serial == serial)
        .map(|d| d.state.as_str())
    {
        Some("device") => Ok(()),
        Some("unauthorized") => Err("device_unauthorized"),
        Some("offline") => Err("device_offline"),
        Some(_) => Err("device_unavailable"),
        None => Err("device_not_found"),
    }
}
