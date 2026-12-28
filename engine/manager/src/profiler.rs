//! Optional manager-side sampler. Keep only the latest snapshot; history lives in Qt.
use crate::sampler::{AndroidGroups, AndroidSample, AndroidSampler, ProcessSampler, SampleError};
use serde_json::{json, Value};
use std::{
    collections::BTreeMap,
    path::Path,
    sync::{
        atomic::{AtomicBool, Ordering},
        mpsc, Arc,
    },
    thread,
};

pub const CAPABILITIES: &[&str] = &["profiler_v1"];
const LEASE_MS: u64 = 4_000;
const SAMPLE_MS: u64 = 1_000;

type Reading = (Result<f64, SampleError>, u64);

fn metric(
    key: &str,
    unit: &str,
    value: Option<&Reading>,
    now: u64,
    period: u64,
    absent: &str,
) -> Value {
    let (reading, age, status) = match value {
        None => (None, None, absent),
        Some((v, at)) => {
            let age = now.saturating_sub(*at);
            if age > period * 3 {
                (None, Some(age), "stale")
            } else {
                match v {
                    Ok(n) if n.is_finite() => (Some(*n), Some(age), "ok"),
                    Ok(_) => (None, Some(age), "invalid_format"),
                    Err(e) => (None, Some(age), e.status()),
                }
            }
        }
    };
    json!({"key":key,"value":reading,"unit":unit,"age_ms":age,"status":status})
}

/// All Android subprocesses run outside the manager thread. The pool is keyed by physical
/// ADB serial (not model, session_id or PID), so even a rapid reconnect cannot overlap jobs.
/// A cancelled job retains its slot until its subprocesses have been reaped.
#[derive(Default)]
pub struct AndroidPool {
    flights: BTreeMap<String, Flight>,
}
struct Flight {
    generation: u64,
    token: u64,
    cancel: Arc<AtomicBool>,
    rx: mpsc::Receiver<(AndroidSampler, AndroidSample)>,
    thread: thread::JoinHandle<()>,
}
pub struct Completed {
    pub serial: String,
    pub generation: u64,
    pub token: u64,
    sampler: AndroidSampler,
    sample: AndroidSample,
}
impl AndroidPool {
    fn launch(
        &mut self,
        adb: &Path,
        serial: &str,
        generation: u64,
        token: u64,
        sampler: AndroidSampler,
        groups: AndroidGroups,
    ) -> bool {
        if self.flights.len() >= 32 || self.flights.contains_key(serial) {
            return false;
        }
        let (tx, rx) = mpsc::sync_channel(1);
        let cancel = Arc::new(AtomicBool::new(false));
        let flag = cancel.clone();
        let adb = adb.to_path_buf();
        let name = serial.to_owned();
        let Ok(thread) = thread::Builder::new()
            .name("profiler-adb".into())
            .spawn(move || {
                let mut sampler = sampler;
                let sample = sampler.read(&adb, &name, groups, &flag);
                let _ = tx.send((sampler, sample));
            })
        else {
            return false;
        };
        self.flights.insert(
            serial.into(),
            Flight {
                generation,
                token,
                cancel,
                rx,
                thread,
            },
        );
        true
    }
    pub fn reap(&mut self) -> Vec<Completed> {
        let mut finished = Vec::new();
        let keys: Vec<_> = self
            .flights
            .iter()
            .filter(|(_, f)| f.thread.is_finished())
            .map(|(key, _)| key.clone())
            .collect();
        for serial in keys {
            let flight = self.flights.remove(&serial).unwrap();
            let _ = flight.thread.join();
            if !flight.cancel.load(Ordering::Relaxed) {
                if let Ok((sampler, sample)) = flight.rx.try_recv() {
                    finished.push(Completed {
                        serial,
                        generation: flight.generation,
                        token: flight.token,
                        sampler,
                        sample,
                    });
                }
            }
        }
        finished
    }
    pub fn retain(&mut self, owners: &[(String, u64, u64)]) {
        for (serial, flight) in &self.flights {
            if !owners
                .iter()
                .any(|(s, g, t)| s == serial && *g == flight.generation && *t == flight.token)
            {
                flight.cancel.store(true, Ordering::Relaxed);
            }
        }
    }
}
impl Drop for AndroidPool {
    fn drop(&mut self) {
        // The sampler kills and reaps its own ADB process after observing cancellation.
        // Wait only at final manager destruction, never during a user stop/reconnect.
        for flight in self.flights.values() {
            flight.cancel.store(true, Ordering::Relaxed);
        }
        for (_, f) in std::mem::take(&mut self.flights) {
            let _ = f.thread.join();
        }
    }
}

pub struct Profiler {
    pub generation: u64,
    pub token: u64,
    lease_until: u64,
    start_ms: u64,
    next_snapshot: u64,
    host: Option<ProcessSampler>,
    pc_cpu: Option<Reading>,
    pc_ram: Option<Reading>,
    android: Option<AndroidSampler>,
    android_cpu: Option<Reading>,
    android_ram: Option<Reading>,
    battery: Option<Reading>,
    next_cpu_memory: u64,
    next_battery: u64,
    cpu_failures: u32,
    battery_failures: u32,
    snapshot: Option<Value>,
}
impl Profiler {
    pub fn new(generation: u64, worker_start: u64, now: u64) -> Self {
        Self {
            generation,
            token: now.saturating_add(1),
            lease_until: now.saturating_add(LEASE_MS),
            start_ms: worker_start,
            next_snapshot: 0,
            host: None,
            pc_cpu: None,
            pc_ram: None,
            android: Some(AndroidSampler::new()),
            android_cpu: None,
            android_ram: None,
            battery: None,
            next_cpu_memory: 0,
            next_battery: 0,
            cpu_failures: 0,
            battery_failures: 0,
            snapshot: None,
        }
    }
    pub fn renew(&mut self, now: u64) {
        self.lease_until = now.saturating_add(LEASE_MS);
    }
    pub fn enabled(&self, now: u64) -> bool {
        now < self.lease_until
    }
    pub fn snapshot(&self) -> Option<&Value> {
        self.snapshot.as_ref()
    }
    pub fn accept_android(&mut self, result: Completed, now: u64) {
        let sample = result.sample;
        let age = |at: Option<std::time::Instant>| {
            at.map_or(0, |t| {
                t.elapsed().as_millis().min(u128::from(u64::MAX)) as u64
            })
        };
        let cpu_memory_at = now.saturating_sub(age(sample.cpu_memory_at));
        let battery_at = now.saturating_sub(age(sample.battery_at));
        self.android = Some(result.sampler);
        if sample.cpu_percent.is_some() || sample.memory_mib.is_some() {
            if sample.cpu_percent.as_ref().is_some_and(Result::is_ok)
                || sample.memory_mib.as_ref().is_some_and(Result::is_ok)
            {
                self.cpu_failures = 0;
            } else {
                self.cpu_failures = (self.cpu_failures + 1).min(3);
            }
            self.next_cpu_memory = now.saturating_add(3_000 << self.cpu_failures);
        }
        if let Some(v) = sample.cpu_percent {
            self.android_cpu = Some((v, cpu_memory_at));
        }
        if let Some(v) = sample.memory_mib {
            self.android_ram = Some((v, cpu_memory_at));
        }
        if let Some(v) = sample.battery_celsius {
            self.battery_failures = if v.is_ok() {
                0
            } else {
                (self.battery_failures + 1).min(3)
            };
            self.next_battery = now.saturating_add(5_000 << self.battery_failures);
            self.battery = Some((v, battery_at));
        }
    }
    pub fn poll_android(
        &mut self,
        pool: &mut AndroidPool,
        adb: &Path,
        serial: &str,
        now: u64,
        available: bool,
    ) {
        if !available {
            return;
        }
        let groups = AndroidGroups {
            cpu_memory: now >= self.next_cpu_memory,
            battery: now >= self.next_battery,
        };
        if !groups.cpu_memory && !groups.battery {
            return;
        }
        if pool.flights.contains_key(serial) {
            return;
        }
        // A worker returns its cumulative CPU counters with the result; only a new generation resets them.
        let sampler = self.android.take().unwrap_or_default();
        if !pool.launch(adb, serial, self.generation, self.token, sampler, groups) {
            self.next_cpu_memory = now.saturating_add(3_000);
            self.next_battery = now.saturating_add(5_000);
        }
    }
    pub fn poll_snapshot(
        &mut self,
        pid: u32,
        now: u64,
        fps: Option<(f64, u64)>,
        requested: u32,
        audio_only: bool,
        available: bool,
    ) {
        if now < self.next_snapshot {
            return;
        }
        self.next_snapshot = now.saturating_add(SAMPLE_MS);
        if self.host.is_none() {
            match ProcessSampler::new(pid) {
                Ok(p) => self.host = Some(p),
                Err(e) => {
                    self.pc_cpu = Some((Err(e), now));
                    self.pc_ram = Some((Err(e), now));
                }
            }
        }
        if let Some(p) = &mut self.host {
            let h = p.read();
            self.pc_cpu = Some((h.cpu_percent, now));
            self.pc_ram = Some((h.working_set_mib, now));
        }
        let fps = fps.map(|(v, age)| {
            (
                if age <= 2_000 {
                    Ok(v)
                } else {
                    Err(SampleError::NotAvailable)
                },
                now.saturating_sub(age),
            )
        });
        let target = (!audio_only).then_some((Ok(f64::from(requested)), now));
        let no_video = if audio_only {
            "unsupported_audio_only"
        } else {
            "waiting"
        };
        let phone = |key, unit, reading: Option<&Reading>, period| {
            metric(
                key,
                unit,
                if available { reading } else { None },
                now,
                period,
                if available { "waiting" } else { "offline" },
            )
        };
        let mut battery = phone("android_battery_temp", "°C", self.battery.as_ref(), 5000);
        battery["source_unit"] = json!("0.1 °C");
        self.snapshot = Some(json!({
            "generation": self.generation, "seq": now.saturating_add(1),
            "elapsed_ms":now.saturating_sub(self.start_ms),
            "metrics": [
                metric("fps","fps",fps.as_ref(),now,1000,no_video),
                metric("fps_requested","fps",target.as_ref(),now,1000,no_video),
                metric("pc_cpu","%",self.pc_cpu.as_ref(),now,1000,"waiting"),
                metric("pc_ram","MiB",self.pc_ram.as_ref(),now,1000,"waiting"),
                phone("android_cpu","%",self.android_cpu.as_ref(),3000),
                phone("android_ram","MiB",self.android_ram.as_ref(),3000),
                battery
            ]
        }));
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn ages_zero_and_units() {
        let zero = Some((Ok(0.0), 100));
        assert_eq!(
            metric("fps", "fps", zero.as_ref(), 100, 1000, "waiting")["value"],
            0.0
        );
        assert_eq!(
            metric("fps", "fps", zero.as_ref(), 3100, 1000, "waiting")["status"],
            "ok"
        );
        assert_eq!(
            metric("fps", "fps", zero.as_ref(), 3101, 1000, "waiting")["status"],
            "stale"
        );
        assert!(metric("pc_cpu", "%", None, 0, 1000, "waiting")["value"].is_null());
        let p = Profiler::new(1, 0, 100);
        assert!(p.enabled(4099));
        assert!(!p.enabled(4100));
    }
}
