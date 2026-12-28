use crate::{
    device::{available, Device},
    profiler::{AndroidPool, Profiler, CAPABILITIES},
    profiles::Profile,
    protocol::{error, event},
};
use serde::Deserialize;
use serde_json::{json, Value};
use std::{
    collections::BTreeMap,
    fs, io,
    io::Read,
    path::{Path, PathBuf},
    process::{Child, Command, Stdio},
};
use tempfile::{Builder, TempDir};

// Clock values are monotonic milliseconds; tests can advance without sleeping.
const CONNECT: u64 = 15_000;
const GRACE: u64 = 3_000;
#[derive(Debug, Clone, Copy, PartialEq)]
enum State {
    Idle,
    Opening,
    Streaming,
    Backoff,
    Stopping,
}
impl State {
    fn label(self) -> &'static str {
        match self {
            Self::Idle => "idle",
            Self::Opening => "opening",
            Self::Streaming => "streaming",
            Self::Backoff => "retry_wait",
            Self::Stopping => "stopping",
        }
    }
}
pub fn retry_delay(attempt: u8, jitter: u64) -> Option<u64> {
    if !(1..=10).contains(&attempt) {
        return None;
    }
    Some([1000, 2000, 4000, 8000, 15000][usize::from(attempt - 1).min(4)] + jitter % 251)
}
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct NativeSample {
    version: u32,
    sequence: u64,
    codec: Option<String>,
    frames: u32,
    elapsed_us: u64,
}
impl NativeSample {
    fn read(path: &Path) -> Option<Self> {
        let mut b = Vec::new();
        fs::File::open(path)
            .ok()?
            .take(513)
            .read_to_end(&mut b)
            .ok()?;
        if b.len() > 512 {
            return None;
        }
        let x: Self = serde_json::from_slice(&b).ok()?;
        if x.version != 1
            || x.sequence == 0
            || !(250_000..=5_000_000).contains(&x.elapsed_us)
            || x.frames as u64 * 1000 > x.elapsed_us
            || x.codec
                .as_deref()
                .is_some_and(|c| !matches!(c, "h264" | "h265" | "av1"))
        {
            return None;
        }
        Some(x)
    }
    fn fps(&self) -> f64 {
        self.frames as f64 * 1_000_000.0 / self.elapsed_us as f64
    }
}
#[derive(Default)]
struct NativeMetrics {
    next_poll: u64,
    received: Option<(NativeSample, u64)>,
}
impl NativeMetrics {
    fn poll(&mut self, path: &Path, now: u64) {
        if now < self.next_poll {
            return;
        }
        self.next_poll = now.saturating_add(250);
        if let Some(new) = NativeSample::read(path) {
            if self
                .received
                .as_ref()
                .is_none_or(|(old, _)| new.sequence > old.sequence)
            {
                self.received = Some((new, now));
            }
        }
    }
    fn current(&self, now: u64) -> Option<(&NativeSample, u64)> {
        let (sample, at) = self.received.as_ref()?;
        let age = now.saturating_sub(*at);
        (age <= 2_000).then_some((sample, age))
    }
}
struct Worker {
    child: Child,
    ipc: TempDir,
    metrics: NativeMetrics,
    recording: Option<PathBuf>,
    generation: u64,
    start_ms: u64,
    profiler: Option<Profiler>,
}
impl Drop for Worker {
    fn drop(&mut self) {
        if !matches!(self.child.try_wait(), Ok(Some(_))) {
            let _ = self.child.kill();
            let _ = self.child.wait();
        }
    }
}
pub struct Session {
    id: String,
    serial: String,
    request: String,
    profile: Profile,
    profile_path: PathBuf,
    auto: bool,
    record: bool,
    state: State,
    generation: u64,
    attempts: u8,
    deadline: u64,
    stable: u64,
    worker: Option<Worker>,
    terminal: &'static str,
    jitter: u64,
}
impl Session {
    fn emit(&self, kind: &str, f: Value) -> Value {
        event(&self.request, &self.id, kind, f)
    }
    fn state(&mut self, state: State, reason: &str, out: &mut Vec<Value>) {
        self.state = state;
        out.push(self.emit("state_changed",json!({"state":state.label(),"generation":self.generation,"reason":reason,"retry_attempt":self.attempts,"capabilities":CAPABILITIES})));
    }
    fn fail(&self, code: &str, out: &mut Vec<Value>) {
        out.push(self.emit("error", json!({"code":code,"generation":self.generation})))
    }
    fn start(&mut self, adb: &Path, now: u64, out: &mut Vec<Value>) {
        self.generation += 1;
        match Profile::load(&self.profile_path) {
            Ok(p) => self.profile = p,
            Err(e) => {
                eprintln!("scrcpy-session: profile reload: {e}");
                self.fail("invalid_profile", out);
                self.state(State::Idle, "invalid_profile", out);
                return;
            }
        }
        if self.record && self.profile.presentation_enabled() {
            self.fail("presentation_record_conflict", out);
            self.state(State::Idle, "presentation_record_conflict", out);
            return;
        }
        let result = (|| -> io::Result<Worker> {
            let ipc = Builder::new().prefix("scrcpy-session-").tempdir()?;
            let mut cmd = Command::new(&self.profile.binary);
            #[cfg(windows)]
            {
                use std::os::windows::process::CommandExt;
                cmd.creation_flags(0x08000000); // SDL still owns its video window
            }
            cmd.env("ADB", adb)
                .env("SCRCPY_SESSION_READY", ipc.path().join("ready.json"))
                .env("SCRCPY_SESSION_METRICS", ipc.path().join("metrics.json"))
                .stdin(Stdio::piped())
                .stdout(Stdio::null())
                .stderr(Stdio::inherit())
                .args(self.profile.args(&self.serial));
            let reservation = if self.record {
                Some(
                    Builder::new()
                        .prefix("scrcpy-take-")
                        .tempdir_in(&self.profile.record_dir)?,
                )
            } else {
                None
            };
            let recording = reservation.as_ref().map(|d| d.path().join("capture.mkv"));
            if let Some(f) = &recording {
                cmd.arg("--record").arg(f);
            }
            let child = cmd.spawn()?;
            if let Some(dir) = reservation {
                let _ = dir.keep();
            }
            Ok(Worker {
                child,
                ipc,
                metrics: NativeMetrics::default(),
                recording,
                generation: self.generation,
                start_ms: now,
                profiler: None,
            })
        })();
        match result {
            Ok(w) => {
                if let Some(f) = &w.recording {
                    out.push(self.emit("recording", json!({"generation":self.generation,"path":f})))
                }
                self.worker = Some(w);
                self.deadline = now + CONNECT;
                self.terminal = "";
                self.state(State::Opening, "spawned", out);
            }
            Err(e) => {
                eprintln!("scrcpy-session: spawn: {e}");
                self.fail("spawn_failed", out);
                self.state(State::Idle, "spawn_failed", out);
            }
        }
    }
    fn schedule(&mut self, now: u64, out: &mut Vec<Value>) {
        if !self.auto {
            self.state(State::Idle, "disconnected", out);
            return;
        }
        if self.serial.contains(':') || self.serial.contains("._adb") {
            self.fail("tcp_reselection_required", out);
            self.state(State::Idle, "reselect_device", out);
            return;
        }
        self.attempts += 1;
        self.jitter = self
            .jitter
            .wrapping_mul(6364136223846793005)
            .wrapping_add(1);
        if let Some(d) = retry_delay(self.attempts, self.jitter >> 32) {
            self.deadline = now + d;
            self.state(State::Backoff, "disconnected", out);
        } else {
            self.attempts = 10;
            self.fail("retry_exhausted", out);
            self.state(State::Idle, "retry_exhausted", out);
        }
    }
    fn stop(&mut self, now: u64, why: &'static str, out: &mut Vec<Value>) {
        if let Some(w) = &mut self.worker {
            if self.state != State::Stopping {
                w.profiler = None;
                drop(w.child.stdin.take());
                self.deadline = now + GRACE;
                self.terminal = why;
                self.state(State::Stopping, why, out);
            }
        } else {
            self.deadline = 0;
            self.state(State::Idle, why, out);
        }
    }
    fn tick(&mut self, adb: &Path, ds: Result<&[Device], &str>, now: u64, out: &mut Vec<Value>) {
        if self.state == State::Streaming && now.saturating_sub(self.stable) >= 60_000 {
            self.attempts = 0;
        }
        if self.state == State::Backoff && now >= self.deadline {
            match ds.ok().map(|ds| available(ds, &self.serial)) {
                Some(Ok(())) => self.start(adb, now, out),
                Some(Err("device_unauthorized")) => {
                    self.fail("device_unauthorized", out);
                    self.state(State::Idle, "authorization_required", out);
                }
                _ => self.schedule(now, out),
            }
            return;
        }
        if matches!(self.state, State::Opening | State::Streaming) {
            if let Ok(devices) = ds {
                // A failed ADB enumeration is not evidence of a disconnect.
                // Only act on a valid snapshot for the exact pinned serial.
                if let Err(code) = available(devices, &self.serial) {
                    if code == "device_unauthorized" {
                        self.fail(code, out);
                        self.stop(now, "authorization_required", out);
                    } else {
                        self.stop(now, "device_lost", out);
                    }
                }
            }
        }
        let Some(w) = &mut self.worker else { return };
        if self.state == State::Opening && w.generation == self.generation {
            let expected = if self.profile.audio_only {
                b"{\"version\":1,\"type\":\"first_audio\"}\n".as_slice()
            } else {
                b"{\"version\":1,\"type\":\"first_frame\"}\n".as_slice()
            };
            if fs::read(w.ipc.path().join("ready.json")).is_ok_and(|b| b == expected) {
                self.stable = now;
                self.state(State::Streaming, "native_ready", out);
            }
        }
        let w = self.worker.as_mut().unwrap();
        if self.state == State::Streaming && !self.profile.audio_only {
            w.metrics.poll(&w.ipc.path().join("metrics.json"), now);
        }
        match w.child.try_wait() {
            Ok(Some(status)) => {
                self.worker.take();
                let code = status.code();
                if self.state == State::Stopping && self.terminal == "device_lost" {
                    self.schedule(now, out);
                } else if self.state == State::Stopping {
                    if !status.success() {
                        self.fail("stop_unsuccessful", out);
                    }
                    self.state(State::Idle, self.terminal, out);
                } else {
                    match code {
                        Some(0) => self.state(State::Idle, "normal_exit", out),
                        Some(2) => self.schedule(now, out),
                        _ => {
                            let reason = if self.state == State::Opening {
                                "initialization_failed"
                            } else {
                                "runtime_failed"
                            };
                            self.fail(reason, out);
                            self.state(State::Idle, reason, out);
                        }
                    }
                }
            }
            Err(_) => {
                self.fail("wait_failed", out);
                self.stop(now, "wait_failed", out);
            }
            Ok(None) => match self.state {
                State::Opening if now >= self.deadline => {
                    self.fail("startup_timeout", out);
                    self.stop(now, "startup_timeout", out);
                }
                State::Stopping if now >= self.deadline => {
                    // Never target a serial, image name, PID from the protocol, or the shared ADB server.
                    let recording = w.recording.is_some();
                    let _ = w.child.kill();
                    let _ = w.child.wait();
                    self.worker.take();
                    self.fail(
                        if recording {
                            "recording_may_be_incomplete"
                        } else {
                            "forced_stop"
                        },
                        out,
                    );
                    self.state(State::Idle, "forced_stop", out);
                }
                _ => {}
            },
        }
    }
}
pub struct Manager {
    sessions: BTreeMap<String, Session>,
    profile: Profile,
    profile_path: PathBuf,
    adb: PathBuf,
    next: u64,
    seed: u64,
    android_pool: AndroidPool,
}
impl Manager {
    pub fn new(profile: Profile, profile_path: PathBuf, adb: PathBuf) -> Self {
        let seed = std::time::SystemTime::now()
            .duration_since(std::time::UNIX_EPOCH)
            .unwrap_or_default()
            .as_nanos() as u64;
        Self {
            profile,
            profile_path,
            adb,
            sessions: BTreeMap::new(),
            next: 0,
            seed,
            android_pool: AndroidPool::default(),
        }
    }
    pub fn request(
        &mut self,
        x: crate::protocol::Request,
        ds: Result<&[Device], &str>,
        now: u64,
    ) -> Vec<Value> {
        let mut out = vec![];
        let id = &x.session_id;
        let r = &x.request_id;
        let err = |why| vec![error(r, id, why)];
        if x.kind == "list" {
            return if let Ok(ds) = ds {
                vec![event(
                    r,
                    id,
                    "devices",
                    json!({"devices":ds,"capabilities":CAPABILITIES}),
                )]
            } else {
                err(ds.unwrap_err())
            };
        }
        if x.kind == "start" {
            if x.record && self.profile.presentation_enabled() {
                return err("presentation_record_conflict");
            }
            let Some(serial) = x.serial.as_deref() else {
                return err("serial_required");
            };
            if let Err(e) = ds.and_then(|ds| available(ds, serial)) {
                return err(e);
            }
            if self
                .sessions
                .get(id)
                .is_some_and(|s| s.state != State::Idle)
            {
                return err("session_active");
            }
            if self
                .sessions
                .values()
                .any(|s| s.serial == serial && s.state != State::Idle)
            {
                return err("serial_busy");
            }
            if self.sessions.len() >= 32 && !self.sessions.contains_key(id) {
                if let Some(old) = self
                    .sessions
                    .iter()
                    .find(|(_, s)| s.state == State::Idle)
                    .map(|(k, _)| k.clone())
                {
                    self.sessions.remove(&old);
                } else {
                    return err("session_limit");
                }
            }
            // New logical sessions never share IPC directories or generation numbers with prior owners.
            self.next += 1;
            let generation = self.next << 32;
            let s = Session {
                id: id.clone(),
                serial: serial.into(),
                request: r.clone(),
                profile: self.profile.clone(),
                profile_path: self.profile_path.clone(),
                auto: x.auto_retry,
                record: x.record,
                state: State::Idle,
                generation,
                attempts: 0,
                deadline: 0,
                stable: 0,
                worker: None,
                terminal: "",
                jitter: self.seed ^ generation,
            };
            self.sessions.insert(id.clone(), s);
            self.sessions
                .get_mut(id)
                .unwrap()
                .start(&self.adb, now, &mut out);
            return out;
        }
        let busy = self.sessions.get(id).is_some_and(|s| {
            self.sessions
                .values()
                .any(|q| q.id != s.id && q.serial == s.serial && q.state != State::Idle)
        });
        let Some(s) = self.sessions.get_mut(id) else {
            return err("unknown_session");
        };
        match x.kind.as_str() {
            "stop" => {
                s.request = r.clone();
                if s.state == State::Stopping {
                    s.terminal = "user_stop"; // cancel reconnect even if loss and stop race
                    s.state(State::Stopping, "user_stop", &mut out);
                } else {
                    s.stop(now, "user_stop", &mut out);
                }
            }
            "retry" => {
                if !matches!(s.state, State::Idle | State::Backoff) {
                    return err("session_active");
                }
                if busy {
                    return err("serial_busy");
                }
                if s.serial.contains(':') || s.serial.contains("._adb") {
                    return err("tcp_reselection_required");
                }
                if let Err(e) = ds.and_then(|ds| available(ds, &s.serial)) {
                    return err(e);
                }
                s.request = r.clone();
                s.attempts = 0;
                s.start(&self.adb, now, &mut out);
            }
            "get_metrics" => {
                let streaming_ms =
                    (s.state == State::Streaming).then(|| now.saturating_sub(s.stable));
                let retry_in_ms =
                    (s.state == State::Backoff).then(|| s.deadline.saturating_sub(now));
                let measured = if s.state == State::Streaming && !s.profile.audio_only {
                    s.worker.as_ref().and_then(|w| w.metrics.current(now))
                } else {
                    None
                };
                let mut fields = json!({
                    "capabilities": CAPABILITIES,
                    "state": s.state.label(), "generation": s.generation, "attempts": s.attempts,
                    "pid": s.worker.as_ref().map(|w| w.child.id()), "streaming_ms": streaming_ms, "retry_in_ms": retry_in_ms,
                    "codec_actual": measured.and_then(|(m, _)| m.codec.as_deref()),
                    "fps_actual": measured.map(|(m, _)| m.fps()),
                    "sample_age_ms": measured.map(|(_, age)| age)
                });
                if let Some(w) = &mut s.worker {
                    if x.profiler == Some(true)
                        && matches!(s.state, State::Opening | State::Streaming)
                    {
                        let p = w
                            .profiler
                            .get_or_insert_with(|| Profiler::new(w.generation, w.start_ms, now));
                        p.renew(now);
                        if let Some(snapshot) = p.snapshot() {
                            fields["profiler"] = snapshot.clone();
                        }
                    } else {
                        // Legacy and explicit-off requests keep the old path unchanged.
                        w.profiler = None;
                    }
                }
                out.push(event(r, id, "metrics", fields));
            }
            _ => return err("unknown_command"),
        }
        out
    }
    pub fn tick(&mut self, ds: Result<&[Device], &str>, now: u64) -> Vec<Value> {
        let mut out = vec![];
        for s in self.sessions.values_mut() {
            s.tick(&self.adb, ds, now, &mut out);
            if let Some(w) = &mut s.worker {
                if w.profiler.as_ref().is_some_and(|p| !p.enabled(now))
                    || !matches!(s.state, State::Opening | State::Streaming)
                {
                    w.profiler = None;
                }
            }
        }
        for completed in self.android_pool.reap() {
            // No sample from a cancelled process, old generation or expired lease can enter a new session.
            if let Some(p) =
                self.sessions.values_mut().find_map(|s| {
                    if s.serial != completed.serial {
                        return None;
                    }
                    s.worker.as_mut()?.profiler.as_mut().filter(|p| {
                        p.generation == completed.generation && p.token == completed.token
                    })
                })
            {
                p.accept_android(completed, now);
            }
        }
        let mut owners = Vec::new();
        for s in self.sessions.values_mut() {
            let ok = ds.is_ok_and(|devices| available(devices, &s.serial).is_ok());
            let Some(w) = &mut s.worker else { continue };
            let Some(p) = &mut w.profiler else { continue };
            let fps = if s.state == State::Streaming && !s.profile.audio_only {
                w.metrics
                    .received
                    .as_ref()
                    .map(|(m, at)| (m.fps(), now.saturating_sub(*at)))
            } else {
                None
            };
            if ok {
                owners.push((s.serial.clone(), p.generation, p.token));
            }
            p.poll_snapshot(
                w.child.id(),
                now,
                fps,
                s.profile.fps,
                s.profile.audio_only,
                ok,
            );
            p.poll_android(&mut self.android_pool, &self.adb, &s.serial, now, ok);
        }
        self.android_pool.retain(&owners);
        out
    }
    pub fn close(&mut self, now: u64) {
        for s in self.sessions.values_mut() {
            s.auto = false;
            s.stop(now, "dashboard_closed", &mut vec![]);
        }
        self.android_pool.retain(&[]);
    }
    pub fn active(&self) -> bool {
        self.sessions.values().any(|s| s.worker.is_some())
    }
}

#[cfg(test)]
mod state_tests {
    use super::*;
    use crate::protocol::Request;
    use serde_json::json;
    fn make(dir: &Path) -> (Manager, Vec<Device>) {
        let p: Profile = serde_json::from_value(
            json!({"version":1,"binary":std::env::current_exe().unwrap(),"record_dir":dir}),
        )
        .unwrap();
        let file = dir.join("profile.json");
        p.save(&file).unwrap();
        (
            Manager::new(p, file, PathBuf::from("fixture")),
            vec![Device {
                serial: "stable".into(),
                state: "device".into(),
                model: None,
            }],
        )
    }
    fn req(k: &str) -> Request {
        serde_json::from_value(json!({"version":1,"request_id":"r","session_id":"desk","type":k,"serial":"stable","auto_retry":true})).unwrap()
    }
    #[test]
    fn fake_clock_ten_timers_and_user_cancellation() {
        let d = tempfile::tempdir().unwrap();
        let (mut m, _) = make(d.path());
        let s = Session {
            id: "desk".into(),
            serial: "stable".into(),
            request: "r".into(),
            profile: m.profile.clone(),
            profile_path: m.profile_path.clone(),
            auto: true,
            record: false,
            state: State::Streaming,
            generation: 1,
            attempts: 0,
            deadline: 0,
            stable: 0,
            worker: None,
            terminal: "",
            jitter: 11,
        };
        m.sessions.insert("desk".into(), s);
        let s = m.sessions.get_mut("desk").unwrap();
        s.attempts = 4;
        s.stable = 100;
        m.tick(Err("fixture_without_snapshot"), 60_099);
        assert_eq!(m.sessions["desk"].attempts, 4);
        m.tick(Err("fixture_without_snapshot"), 60_100);
        assert_eq!(m.sessions["desk"].attempts, 0);
        let mut out = vec![];
        m.sessions.get_mut("desk").unwrap().schedule(0, &mut out);
        for i in 1..=10 {
            let s = &m.sessions["desk"];
            assert_eq!(s.attempts, i);
            assert_eq!(s.state, State::Backoff);
            let at = s.deadline;
            assert!(m.tick(Ok(&[]), at - 1).is_empty());
            m.tick(Ok(&[]), at);
        }
        assert_eq!(m.sessions["desk"].state, State::Idle);
        assert!(!m.active());
        let s = m.sessions.get_mut("desk").unwrap();
        s.attempts = 0;
        s.schedule(100000, &mut out);
        let at = s.deadline;
        m.request(req("stop"), Ok(&[]), at);
        assert!(m.tick(Ok(&[]), at).is_empty());
        assert_eq!(m.sessions["desk"].state, State::Idle);
    }
    #[test]
    fn raw_record_and_presentation_never_spawn_even_after_profile_reload() {
        let d = tempfile::tempdir().unwrap();
        let (mut m, ds) = make(d.path());
        let mut draft = m.profile.clone();
        draft.session_options.presentation = true;
        draft.save(&m.profile_path).unwrap();
        let req = serde_json::from_value(json!({
            "version":1,"request_id":"r","session_id":"secure","type":"start",
            "serial":"stable","record":true
        }))
        .unwrap();
        let events = m.request(req, Ok(&ds), 0);
        assert!(events
            .iter()
            .any(|v| v["code"] == "presentation_record_conflict"));
        assert!(!m.active());
        assert!(!fs::read_dir(d.path()).unwrap().any(|e| e
            .unwrap()
            .file_name()
            .to_string_lossy()
            .starts_with("scrcpy-take-")));
        m.profile = draft;
        let req = serde_json::from_value(json!({
            "version":1,"request_id":"r2","session_id":"other","type":"start",
            "serial":"stable","record":true
        }))
        .unwrap();
        assert_eq!(
            m.request(req, Ok(&ds), 100)[0]["code"],
            "presentation_record_conflict"
        );
        assert!(!m.active());
    }
    #[test]
    fn native_metrics_valid_bounded_fresh_and_monotonic() {
        let d = tempfile::tempdir().unwrap();
        let path = d.path().join("metrics.json");
        let mut metrics = NativeMetrics::default();
        assert!(metrics.current(0).is_none());
        let first =
            json!({"version":1,"sequence":1,"codec":"h265","frames":30,"elapsed_us":500000});
        fs::write(&path, first.to_string()).unwrap();
        metrics.poll(&path, 0);
        let (sample, age) = metrics.current(5).unwrap();
        assert_eq!(sample.codec.as_deref(), Some("h265"));
        assert_eq!(sample.fps(), 60.0);
        assert_eq!(age, 5);
        // No seq advance: repeated read cannot refresh old data.
        metrics.poll(&path, 2000);
        assert!(metrics.current(2001).is_none());
        let second =
            json!({"version":1,"sequence":2,"codec":"h264","frames":0,"elapsed_us":510000});
        fs::write(&path, second.to_string()).unwrap();
        metrics.poll(&path, 2250);
        assert_eq!(metrics.current(2250).unwrap().0.fps(), 0.0);
        for (i, bad) in [
            json!({"version":2,"sequence":3,"codec":"h264","frames":30,"elapsed_us":500000}),
            json!({"version":1,"sequence":3,"codec":"requested","frames":30,"elapsed_us":500000}),
            json!({"version":1,"sequence":3,"codec":"av1","frames":u32::MAX,"elapsed_us":500000}),
            json!({"version":1,"sequence":3,"codec":"av1","frames":1,"elapsed_us":0}),
        ]
        .into_iter()
        .enumerate()
        {
            fs::write(&path, bad.to_string()).unwrap();
            metrics.poll(&path, 2500 + i as u64 * 250);
            assert_eq!(metrics.received.as_ref().unwrap().0.sequence, 2);
        }
        fs::write(&path, vec![b' '; 513]).unwrap();
        metrics.poll(&path, 3500);
        assert_eq!(metrics.received.as_ref().unwrap().0.sequence, 2);
        assert!(metrics.current(4251).is_none());
        // New child generation always gets a fresh cache and directory.
        assert!(NativeMetrics::default().current(0).is_none());
    }
    #[test]
    fn bad_executable_never_starts_and_does_not_retry() {
        let d = tempfile::tempdir().unwrap();
        let (mut m, devices) = make(d.path());
        let bad = d.path().join("not a binary.exe");
        fs::write(&bad, b"fixture").unwrap();
        let mut p = m.profile.clone();
        p.binary = bad;
        p.save(&m.profile_path).unwrap();
        let e = m.request(req("start"), Ok(&devices), 0);
        assert!(e.iter().any(|v| v["code"] == "spawn_failed"));
        assert!(!m.active());
        assert!(m.tick(Ok(&devices), 60000).is_empty());
    }
}
