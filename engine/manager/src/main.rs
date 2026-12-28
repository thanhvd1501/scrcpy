use scrcpy_session::{
    device,
    profiles::{executable, invalid, Profile},
    protocol,
    session::Manager,
};
use serde_json::{json, Value};
use std::{
    env,
    io::{self, BufReader, Write},
    path::{Path, PathBuf},
    sync::{
        atomic::{AtomicBool, Ordering},
        mpsc, Arc,
    },
    thread,
    time::{Duration, Instant},
};

fn emit(out: &mut impl Write, v: &Value) -> io::Result<()> {
    let line = serde_json::to_vec(v)?;
    if line.len() <= protocol::MAX_LINE {
        out.write_all(&line)?;
    } else {
        let e = protocol::error(
            v["request_id"].as_str().unwrap_or(""),
            v["session_id"].as_str().unwrap_or(""),
            "response_too_large",
        );
        serde_json::to_writer(&mut *out, &e)?;
    }
    out.write_all(b"\n")?;
    out.flush()
}
fn serve(profile_path: &Path, adb: PathBuf) -> io::Result<()> {
    if !executable(&adb) {
        return Err(invalid("ADB must be an existing absolute executable"));
    }
    let mut mgr = Manager::new(
        Profile::load(profile_path)?,
        profile_path.to_owned(),
        adb.clone(),
    );
    let start = Instant::now();
    let now = || start.elapsed().as_millis() as u64;
    // Initial enumeration is bounded; subsequent discovery cannot stall stop or child reaping.
    let mut devices = device::discover(&adb);
    let mut sampled = Instant::now();
    let (dx, dr) = mpsc::sync_channel(1);
    let end = Arc::new(AtomicBool::new(false));
    let done = end.clone();
    let watcher = thread::spawn(move || {
        while !done.load(Ordering::Relaxed) {
            for _ in 0..10 {
                if done.load(Ordering::Relaxed) {
                    return;
                }
                thread::sleep(Duration::from_millis(100));
            }
            if dx.send(device::discover(&adb)).is_err() {
                break;
            }
        }
    });
    let (tx, rx) = mpsc::sync_channel(32);
    thread::spawn(move || {
        let mut input = BufReader::new(io::stdin().lock());
        loop {
            match protocol::read_line(&mut input) {
                Ok(Some(x)) => {
                    if tx.send(x).is_err() {
                        return;
                    }
                }
                _ => return,
            }
        }
    });
    let mut output = io::stdout().lock();
    let result = (|| -> io::Result<()> {
        loop {
            if let Ok(snapshot) = dr.try_recv() {
                sampled = Instant::now();
                if snapshot != devices {
                    let v = match &snapshot {
                        Ok(d) => protocol::event(
                            "",
                            "",
                            "devices_changed",
                            json!({"devices":d,"capabilities":scrcpy_session::profiler::CAPABILITIES}),
                        ),
                        Err(e) => protocol::error("", "", e),
                    };
                    emit(&mut output, &v)?;
                }
                devices = snapshot;
            }
            let ds = if sampled.elapsed() > Duration::from_secs(4) {
                Err("adb_stale")
            } else {
                devices.as_deref().map_err(|e| *e)
            };
            for v in mgr.tick(ds, now()) {
                emit(&mut output, &v)?;
            }
            match rx.recv_timeout(Duration::from_millis(25)) {
                Ok(Ok(bytes)) => match protocol::parse(&bytes) {
                    Ok(x) => {
                        for v in mgr.request(x, ds, now()) {
                            emit(&mut output, &v)?;
                        }
                    }
                    Err(e) => emit(&mut output, &e)?,
                },
                Ok(Err(code)) => emit(&mut output, &protocol::error("", "", code))?,
                Err(mpsc::RecvTimeoutError::Disconnected) => return Ok(()),
                Err(mpsc::RecvTimeoutError::Timeout) => {}
            }
        }
    })();
    // EOF, closed stdout and normal dashboard shutdown all request the same graceful close.
    end.store(true, Ordering::Relaxed);
    drop(dr);
    mgr.close(now());
    while mgr.active() {
        for v in mgr.tick(Err("shutting_down"), now()) {
            if result.is_ok() {
                let _ = emit(&mut output, &v);
            }
            if v["type"] == "error" {
                eprintln!("scrcpy-session shutdown: {}", v["code"]);
            }
        }
        thread::sleep(Duration::from_millis(15));
    }
    let _ = watcher.join();
    result
}
fn main() {
    if let Err(e) = run() {
        eprintln!("scrcpy-session: {e}");
        std::process::exit(1);
    }
}
fn run() -> io::Result<()> {
    let a: Vec<_> = env::args_os().skip(1).collect();
    match a.as_slice() {
        [op, src, dest] if op == "save-profile" => {
            Profile::load(Path::new(src))?.save(Path::new(dest))
        }
        [op, p, adb] if op == "serve" => serve(Path::new(p), PathBuf::from(adb)),
        [op, p, serial] if op == "export-args" => {
            let prof = Profile::load(Path::new(p))?;
            let serial = serial
                .to_str()
                .filter(|s| !s.is_empty() && !s.chars().any(char::is_whitespace))
                .ok_or_else(|| invalid("expected serial"))?;
            println!("{}", json!({"binary":prof.binary,"args":prof.args(serial)}));
            Ok(())
        }
        [op] if op == "--help" => {
            println!("scrcpy-session serve PROFILE ABSOLUTE_ADB\nscrcpy-session save-profile SOURCE DESTINATION\nscrcpy-session export-args PROFILE SERIAL");
            Ok(())
        }
        _ => Err(invalid(
            "usage: scrcpy-session serve PROFILE ABSOLUTE_ADB | save-profile SOURCE DESTINATION",
        )),
    }
}
