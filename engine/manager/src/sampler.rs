//! Opt-in profiler sources. All fields are measured, never derived from profile limits.
//! Android commands are read-only and use the exact session serial. No root or server change.
use std::{
    io::{self, Read},
    path::Path,
    process::{Child, Command, Stdio},
    sync::atomic::{AtomicBool, Ordering},
    thread,
    time::{Duration, Instant},
};

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum SampleError {
    PermissionDenied,
    NotAvailable,
    Timeout,
    Cancelled,
    OutputLimit,
    InvalidFormat,
    WrongUnit,
    FirstSample,
    CounterReset,
    ZeroElapsed,
    IdentityChanged,
    Io,
}
impl SampleError {
    pub fn status(self) -> &'static str {
        match self {
            Self::PermissionDenied => "permission_denied",
            Self::NotAvailable => "not_available",
            Self::Timeout => "timeout",
            Self::Cancelled => "cancelled",
            Self::OutputLimit => "output_limit",
            Self::InvalidFormat => "invalid_format",
            Self::WrongUnit => "wrong_unit",
            Self::FirstSample => "first_sample",
            Self::CounterReset => "counter_reset",
            Self::ZeroElapsed => "zero_elapsed",
            Self::IdentityChanged => "identity_changed",
            Self::Io => "io_error",
        }
    }
}

#[derive(Debug, Clone, Copy)]
pub struct HostSample {
    pub cpu_percent: Result<f64, SampleError>,
    pub working_set_mib: Result<f64, SampleError>,
}
impl HostSample {
    pub fn unavailable(error: SampleError) -> Self {
        Self {
            cpu_percent: Err(error),
            working_set_mib: Err(error),
        }
    }
}

#[cfg(any(windows, test))]
fn host_cpu_delta(
    previous: u64,
    next: u64,
    elapsed: Duration,
    logical_cpus: u32,
) -> Result<f64, SampleError> {
    let ticks = next
        .checked_sub(previous)
        .ok_or(SampleError::CounterReset)?;
    if elapsed.is_zero() || logical_cpus == 0 {
        return Err(SampleError::ZeroElapsed);
    }
    // Windows process CPU times are in 100 ns ticks. Normalize to all logical cores.
    Ok(
        (ticks as f64 / 10_000_000.0 / elapsed.as_secs_f64() / f64::from(logical_cpus) * 100.0)
            .clamp(0.0, 100.0),
    )
}

#[cfg(any(windows, test))]
fn verify_identity(expected_creation: u64, observed_creation: u64) -> Result<(), SampleError> {
    (expected_creation == observed_creation)
        .then_some(())
        .ok_or(SampleError::IdentityChanged)
}

#[cfg(windows)]
mod host {
    use super::*;
    use std::{ffi::c_void, ptr::NonNull};

    #[repr(C)]
    #[derive(Default)]
    struct FileTime {
        low: u32,
        high: u32,
    }
    impl FileTime {
        fn ticks(&self) -> u64 {
            (u64::from(self.high) << 32) | u64::from(self.low)
        }
    }
    #[repr(C)]
    struct MemoryCounters {
        cb: u32,
        page_fault_count: u32,
        peak_working_set_size: usize,
        working_set_size: usize,
        quota_peak_paged_pool_usage: usize,
        quota_paged_pool_usage: usize,
        quota_peak_non_paged_pool_usage: usize,
        quota_non_paged_pool_usage: usize,
        pagefile_usage: usize,
        peak_pagefile_usage: usize,
    }

    #[link(name = "kernel32")]
    extern "system" {
        fn OpenProcess(access: u32, inherit: i32, pid: u32) -> *mut c_void;
        fn CloseHandle(handle: *mut c_void) -> i32;
        fn WaitForSingleObject(handle: *mut c_void, timeout_ms: u32) -> u32;
        fn GetProcessTimes(
            handle: *mut c_void,
            created: *mut FileTime,
            exited: *mut FileTime,
            kernel: *mut FileTime,
            user: *mut FileTime,
        ) -> i32;
        fn GetActiveProcessorCount(group: u16) -> u32;
        fn K32GetProcessMemoryInfo(
            handle: *mut c_void,
            counters: *mut MemoryCounters,
            size: u32,
        ) -> i32;
    }

    fn last_error() -> SampleError {
        match io::Error::last_os_error().raw_os_error() {
            Some(5) => SampleError::PermissionDenied,
            Some(6 | 87 | 1168) => SampleError::NotAvailable,
            _ => SampleError::Io,
        }
    }

    /// Owns the process *handle*, not just a PID. Windows retains this process identity
    /// even if the process exits and an unrelated process later receives the same PID.
    pub struct ProcessSampler {
        handle: NonNull<c_void>,
        pid: u32,
        creation_time: u64,
        previous: Option<(u64, Instant)>,
        logical_cpus: u32,
    }
    // SAFETY: the unique process handle may be used/closed from any Windows thread;
    // mutable sampling remains exclusively borrowed, so no concurrent mutation occurs.
    unsafe impl Send for ProcessSampler {}

    impl Drop for ProcessSampler {
        fn drop(&mut self) {
            unsafe { CloseHandle(self.handle.as_ptr()) };
        }
    }

    impl ProcessSampler {
        /// Call immediately after creating the owned child, never with a protocol PID.
        pub fn new(pid: u32) -> Result<Self, SampleError> {
            let mut handle = unsafe { OpenProcess(0x0010_1010, 0, pid) }; // QUERY_LIMITED_INFORMATION | VM_READ | SYNCHRONIZE
            if handle.is_null() {
                handle = unsafe { OpenProcess(0x0010_1000, 0, pid) }; // CPU may still be available without VM_READ
            }
            let handle = NonNull::new(handle).ok_or_else(last_error)?;
            let mut sampler = Self {
                handle,
                pid,
                creation_time: 0,
                previous: None,
                logical_cpus: unsafe { GetActiveProcessorCount(0xffff) }, // ALL_PROCESSOR_GROUPS
            };
            sampler.check_alive()?;
            sampler.creation_time = sampler.times()?.0;
            sampler.check_alive()?;
            Ok(sampler)
        }

        pub fn identity(&self) -> (u32, u64) {
            (self.pid, self.creation_time)
        }

        fn check_alive(&self) -> Result<(), SampleError> {
            match unsafe { WaitForSingleObject(self.handle.as_ptr(), 0) } {
                0 => Err(SampleError::NotAvailable), // dead process, don't report its stale counters
                258 => Ok(()),                       // WAIT_TIMEOUT: still running
                _ => Err(last_error()),
            }
        }

        fn times(&self) -> Result<(u64, u64), SampleError> {
            let (mut created, mut exited, mut kernel, mut user) = (
                FileTime::default(),
                FileTime::default(),
                FileTime::default(),
                FileTime::default(),
            );
            if unsafe {
                GetProcessTimes(
                    self.handle.as_ptr(),
                    &mut created,
                    &mut exited,
                    &mut kernel,
                    &mut user,
                )
            } == 0
            {
                return Err(last_error());
            }
            Ok((
                created.ticks(),
                kernel
                    .ticks()
                    .checked_add(user.ticks())
                    .ok_or(SampleError::InvalidFormat)?,
            ))
        }

        fn ram(&self) -> Result<f64, SampleError> {
            let mut counters: MemoryCounters = unsafe { std::mem::zeroed() };
            counters.cb = std::mem::size_of::<MemoryCounters>() as u32;
            let size = counters.cb;
            if unsafe { K32GetProcessMemoryInfo(self.handle.as_ptr(), &mut counters, size) } == 0 {
                return Err(last_error());
            }
            Ok(counters.working_set_size as f64 / 1_048_576.0)
        }

        pub fn read(&mut self) -> HostSample {
            if let Err(error) = self.check_alive() {
                self.previous = None;
                return HostSample::unavailable(error);
            }
            let now = Instant::now();
            let cpu_percent = match self.times() {
                Ok((created, _)) if verify_identity(self.creation_time, created).is_err() => {
                    self.previous = None;
                    return HostSample::unavailable(SampleError::IdentityChanged);
                }
                Ok((_, cpu)) => {
                    let before = self.previous.replace((cpu, now));
                    before.map_or(Err(SampleError::FirstSample), |(prev, at)| {
                        host_cpu_delta(
                            prev,
                            cpu,
                            now.saturating_duration_since(at),
                            self.logical_cpus,
                        )
                    })
                }
                Err(error) => {
                    self.previous = None;
                    Err(error)
                }
            };
            let working_set_mib = self.ram();
            // Exit between CPU and RAM reads invalidates both fields.
            if let Err(error) = self.check_alive() {
                self.previous = None;
                return HostSample::unavailable(error);
            }
            HostSample {
                cpu_percent,
                working_set_mib,
            }
        }
    }
}
#[cfg(windows)]
pub use host::ProcessSampler;

// Prompt09 measures Windows processes; other host platforms safely report unsupported.
#[cfg(not(windows))]
pub struct ProcessSampler;
#[cfg(not(windows))]
impl ProcessSampler {
    pub fn new(_pid: u32) -> Result<Self, SampleError> {
        Err(SampleError::NotAvailable)
    }
    pub fn identity(&self) -> (u32, u64) {
        (0, 0)
    }
    pub fn read(&mut self) -> HostSample {
        HostSample::unavailable(SampleError::NotAvailable)
    }
}

#[derive(Clone, Copy, Debug, Default)]
pub struct AndroidGroups {
    pub cpu_memory: bool,
    pub battery: bool,
}
#[derive(Clone, Copy, Debug, Default)]
pub struct AndroidSample {
    pub cpu_percent: Option<Result<f64, SampleError>>,
    pub memory_mib: Option<Result<f64, SampleError>>,
    pub battery_celsius: Option<Result<f64, SampleError>>,
    // Host monotonic completion for each independent read, including errors.
    // Do not stamp both reads with the later battery deadline.
    pub cpu_memory_at: Option<Instant>,
    pub battery_at: Option<Instant>,
}

#[derive(Clone, Copy, Debug)]
struct CpuCounters([u64; 8]);

fn parse_proc_stat(text: &str) -> Result<CpuCounters, SampleError> {
    let line = text
        .lines()
        .find(|line| line.split_whitespace().next() == Some("cpu"))
        .ok_or(SampleError::NotAvailable)?;
    let mut fields = line.split_whitespace().skip(1);
    let mut out = [0u64; 8];
    // user, nice, system, idle, iowait, irq, softirq, steal.
    // guest/guest_nice are already included in user/nice, so never add them.
    for (i, counter) in out.iter_mut().enumerate() {
        match fields.next() {
            Some(value) => *counter = value.parse().map_err(|_| SampleError::InvalidFormat)?,
            None if i < 4 => return Err(SampleError::InvalidFormat),
            None => break,
        }
    }
    Ok(CpuCounters(out))
}

fn android_cpu_delta(before: CpuCounters, now: CpuCounters) -> Result<f64, SampleError> {
    let mut delta = [0u64; 8];
    for (i, value) in delta.iter_mut().enumerate() {
        *value = now.0[i]
            .checked_sub(before.0[i])
            .ok_or(SampleError::CounterReset)?;
    }
    let total: u64 = delta
        .iter()
        .try_fold(0u64, |sum, value| sum.checked_add(*value))
        .ok_or(SampleError::InvalidFormat)?;
    if total == 0 {
        return Err(SampleError::ZeroElapsed);
    }
    let idle = delta[3] + delta[4]; // I/O wait counts as idle; see docs metric definition.
    Ok((total - idle) as f64 / total as f64 * 100.0)
}

fn mem_kib(text: &str, name: &str) -> Result<u64, SampleError> {
    let mut lines = text
        .lines()
        .filter_map(|line| line.trim().strip_prefix(name));
    let line = lines.next().ok_or(SampleError::NotAvailable)?;
    if lines.next().is_some() {
        return Err(SampleError::InvalidFormat);
    }
    let mut words = line.split_whitespace();
    let value = words
        .next()
        .ok_or(SampleError::InvalidFormat)?
        .parse()
        .map_err(|_| SampleError::InvalidFormat)?;
    if words.next() != Some("kB") || words.next().is_some() {
        return Err(SampleError::WrongUnit);
    }
    Ok(value)
}

fn parse_meminfo(text: &str) -> Result<f64, SampleError> {
    let total = mem_kib(text, "MemTotal:")?;
    let available = mem_kib(text, "MemAvailable:")?;
    if total == 0 || available > total {
        return Err(SampleError::InvalidFormat);
    }
    // Linux calls these kB, but they represent 1024 bytes.
    Ok((total - available) as f64 / 1024.0)
}

fn parse_battery(text: &str) -> Result<f64, SampleError> {
    let mut lines = text
        .lines()
        .filter_map(|line| line.trim().strip_prefix("temperature:"));
    let value = lines.next().ok_or(SampleError::NotAvailable)?.trim();
    if lines.next().is_some() {
        return Err(SampleError::InvalidFormat);
    }
    // dumpsys battery's bare signed integer denotes tenths of a degree Celsius.
    // Reject a decimal, a suffix or an impossible physical range rather than guessing units.
    let tenths: i64 = value.parse().map_err(|_| SampleError::WrongUnit)?;
    if !(-1000..=2000).contains(&tenths) {
        return Err(SampleError::WrongUnit);
    }
    Ok(tenths as f64 / 10.0)
}

const ADB_TIMEOUT: Duration = Duration::from_secs(2);
const OUTPUT_LIMIT: usize = 128 * 1024;

struct AdbOutput {
    stdout: String,
    stderr: String,
    success: bool,
}
impl AdbOutput {
    fn failure(&self) -> SampleError {
        let text = format!("{}\n{}", self.stdout, self.stderr).to_ascii_lowercase();
        if text.contains("permission denied")
            || text.contains("permission denial")
            || text.contains("not permitted")
            || text.contains("unauthorized")
        {
            SampleError::PermissionDenied
        } else {
            SampleError::NotAvailable
        }
    }
    fn with_status<T>(&self, result: Result<T, SampleError>) -> Result<T, SampleError> {
        match result {
            Err(SampleError::NotAvailable) => Err(self.failure()),
            other => other,
        }
    }
}

/// Child guard kills and reaps only the ADB command created here, not the shared server.
struct AdbChild(Child);
impl Drop for AdbChild {
    fn drop(&mut self) {
        if !matches!(self.0.try_wait(), Ok(Some(_))) {
            let _ = self.0.kill();
            let _ = self.0.wait();
        }
    }
}

// Drain child pipes without unbounded reader threads (an inherited pipe handle may outlive
// the ADB client). Peek/poll only reads ready data; no wait/join depends on an EOF.
#[cfg(windows)]
fn read_ready<T: Read + std::os::windows::io::AsRawHandle>(
    pipe: &mut T,
    buf: &mut [u8],
) -> io::Result<usize> {
    use std::ffi::c_void;
    #[link(name = "kernel32")]
    extern "system" {
        fn PeekNamedPipe(
            handle: *mut c_void,
            buffer: *mut c_void,
            size: u32,
            bytes_read: *mut u32,
            available: *mut u32,
            left: *mut u32,
        ) -> i32;
    }
    let mut available = 0u32;
    let ok = unsafe {
        PeekNamedPipe(
            pipe.as_raw_handle().cast(),
            std::ptr::null_mut(),
            0,
            std::ptr::null_mut(),
            &mut available,
            std::ptr::null_mut(),
        )
    };
    if ok == 0 {
        let error = io::Error::last_os_error();
        if matches!(error.raw_os_error(), Some(109 | 232 | 233)) {
            return Ok(0);
        } // broken/closing pipe
        return Err(error);
    }
    if available == 0 {
        return Ok(0);
    }
    let size = buf.len().min(available as usize);
    pipe.read(&mut buf[..size])
}

#[cfg(unix)]
fn read_ready<T: Read + std::os::fd::AsRawFd>(pipe: &mut T, buf: &mut [u8]) -> io::Result<usize> {
    #[repr(C)]
    struct PollFd {
        fd: std::ffi::c_int,
        events: i16,
        revents: i16,
    }
    #[cfg(any(target_os = "linux", target_os = "android"))]
    type Count = usize;
    #[cfg(not(any(target_os = "linux", target_os = "android")))]
    type Count = std::ffi::c_uint;
    extern "C" {
        fn poll(fds: *mut PollFd, count: Count, timeout: std::ffi::c_int) -> std::ffi::c_int;
    }
    let mut p = PollFd {
        fd: pipe.as_raw_fd(),
        events: 1,
        revents: 0,
    }; // POLLIN
    let ready = unsafe { poll(&mut p, 1, 0) };
    if ready < 0 {
        let error = io::Error::last_os_error();
        if error.kind() == io::ErrorKind::Interrupted {
            return Ok(0);
        }
        return Err(error);
    }
    if ready == 0 || p.revents == 0 {
        return Ok(0);
    }
    // No other reader owns this pipe; POLLIN/HUP implies read returns immediately.
    pipe.read(buf)
}

fn run_bounded(
    mut command: Command,
    cancel: &AtomicBool,
    timeout: Duration,
    limit: usize,
) -> Result<AdbOutput, SampleError> {
    if cancel.load(Ordering::Acquire) {
        return Err(SampleError::Cancelled);
    }
    #[cfg(windows)]
    {
        use std::os::windows::process::CommandExt;
        command.creation_flags(0x0800_0000); // CREATE_NO_WINDOW
    }
    let mut child = AdbChild(
        command
            .stdin(Stdio::null())
            .stdout(Stdio::piped())
            .stderr(Stdio::piped())
            .spawn()
            .map_err(|_| SampleError::Io)?,
    );
    let (mut out, mut err) = (
        child.0.stdout.take().unwrap(),
        child.0.stderr.take().unwrap(),
    );
    let mut stdout = Vec::new();
    let mut stderr = Vec::new();
    let mut buf = [0u8; 8192];
    let start = Instant::now();
    loop {
        if cancel.load(Ordering::Acquire) {
            return Err(SampleError::Cancelled);
        }
        if start.elapsed() >= timeout {
            return Err(SampleError::Timeout);
        }
        // Check for exit *before* draining the pipes. If the child just exited after a
        // zero-byte peek, the following iteration still sees its final buffered bytes.
        let finished = child.0.try_wait().map_err(|_| SampleError::Io)?;
        let n1 = read_ready(&mut out, &mut buf).map_err(|_| SampleError::Io)?;
        if stdout.len() + stderr.len() + n1 > limit {
            return Err(SampleError::OutputLimit);
        }
        stdout.extend_from_slice(&buf[..n1]);
        let n2 = read_ready(&mut err, &mut buf).map_err(|_| SampleError::Io)?;
        if stdout.len() + stderr.len() + n2 > limit {
            return Err(SampleError::OutputLimit);
        }
        stderr.extend_from_slice(&buf[..n2]);
        if let Some(status) = finished {
            if n1 == 0 && n2 == 0 {
                return Ok(AdbOutput {
                    stdout: String::from_utf8(stdout).map_err(|_| SampleError::InvalidFormat)?,
                    stderr: String::from_utf8_lossy(&stderr).into_owned(),
                    success: status.success(),
                });
            }
        }
        if n1 == 0 && n2 == 0 {
            thread::sleep(Duration::from_millis(10));
        }
    }
}

fn adb_read(
    adb: &Path,
    serial: &str,
    shell_args: &[&str],
    cancel: &AtomicBool,
) -> Result<AdbOutput, SampleError> {
    // Serial only occupies the argument following -s; it is never part of the shell command.
    if serial.is_empty() || serial.len() > 512 || serial.chars().any(char::is_whitespace) {
        return Err(SampleError::InvalidFormat);
    }
    let mut cmd = Command::new(adb);
    cmd.args(["-s", serial, "shell"]).args(shell_args);
    run_bounded(cmd, cancel, ADB_TIMEOUT, OUTPUT_LIMIT)
}

/// Worker-owned per session. First Android CPU sample has no delta; invalid or cancelled
/// samples break continuity. No Android clock is used for PC sample age.
#[derive(Default)]
pub struct AndroidSampler {
    cpu_previous: Option<CpuCounters>,
}
impl AndroidSampler {
    pub fn new() -> Self {
        Self::default()
    }
    pub fn read(
        &mut self,
        adb: &Path,
        serial: &str,
        groups: AndroidGroups,
        cancel: &AtomicBool,
    ) -> AndroidSample {
        let mut sample = AndroidSample::default();
        if groups.cpu_memory {
            let out = adb_read(adb, serial, &["cat", "/proc/stat", "/proc/meminfo"], cancel);
            sample.cpu_memory_at = Some(Instant::now());
            let (cpu, memory) = match out {
                Ok(out) => (
                    out.with_status(parse_proc_stat(&out.stdout)),
                    out.with_status(parse_meminfo(&out.stdout)),
                ),
                Err(error) => (Err(error), Err(error)),
            };
            sample.cpu_percent = Some(match cpu {
                Ok(now) => self
                    .cpu_previous
                    .replace(now)
                    .map_or(Err(SampleError::FirstSample), |before| {
                        android_cpu_delta(before, now)
                    }),
                Err(error) => {
                    self.cpu_previous = None;
                    Err(error)
                }
            });
            sample.memory_mib = Some(memory);
        }
        if groups.battery {
            sample.battery_celsius = Some(
                adb_read(adb, serial, &["dumpsys", "battery"], cancel).and_then(|o| {
                    if o.success {
                        o.with_status(parse_battery(&o.stdout))
                    } else {
                        Err(o.failure())
                    }
                }),
            );
            sample.battery_at = Some(Instant::now());
        }
        sample
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn host_cpu_scales_by_logical_cores_and_rejects_reset_or_recycled_pid() {
        let second = Duration::from_secs(1);
        assert_eq!(host_cpu_delta(1_000, 10_001_000, second, 4), Ok(25.0));
        assert_eq!(host_cpu_delta(100, 100, second, 4), Ok(0.0));
        assert_eq!(
            host_cpu_delta(20, 10, second, 4),
            Err(SampleError::CounterReset)
        );
        assert_eq!(
            host_cpu_delta(0, 10, Duration::ZERO, 4),
            Err(SampleError::ZeroElapsed)
        );
        assert_eq!(verify_identity(42, 42), Ok(()));
        assert_eq!(verify_identity(42, 43), Err(SampleError::IdentityChanged));
    }

    #[test]
    fn android_cpu_ignores_guest_and_counts_iowait_as_idle() {
        let before = parse_proc_stat("cpu 100 20 5 30 5 0 0 0 50 10\ncpu0 1 2 3 4\n").unwrap();
        let after = parse_proc_stat("cpu 130 20 5 90 15 0 0 0 500 100\ncpu0 1 2 3 4\n").unwrap();
        assert!((android_cpu_delta(before, after).unwrap() - 30.0).abs() < 1e-12);
        assert_eq!(
            android_cpu_delta(before, before),
            Err(SampleError::ZeroElapsed)
        );
        assert_eq!(
            android_cpu_delta(after, before),
            Err(SampleError::CounterReset)
        );
        assert_eq!(
            parse_proc_stat("cpu0 1 2 3 4\n").unwrap_err(),
            SampleError::NotAvailable
        );
        assert_eq!(
            parse_proc_stat("cpu 1 2 x 4\n").unwrap_err(),
            SampleError::InvalidFormat
        );
    }

    #[test]
    fn android_memory_and_battery_require_units_and_valid_ranges() {
        assert_eq!(
            parse_meminfo("MemTotal: 4096000 kB\r\nMemAvailable: 2048000 kB\n"),
            Ok(2000.0)
        );
        assert_eq!(
            parse_meminfo("MemTotal: 2048 kB\nMemAvailable: 2048 kB\n"),
            Ok(0.0)
        );
        assert_eq!(
            parse_meminfo("MemTotal: 2048 MiB\nMemAvailable: 1000 kB\n"),
            Err(SampleError::WrongUnit)
        );
        assert_eq!(
            parse_meminfo("MemTotal: 2048 kB\nMemFree: 1 kB\n"),
            Err(SampleError::NotAvailable)
        );
        assert_eq!(
            parse_meminfo("MemTotal: 2000 kB\nMemAvailable: 2048 kB\n"),
            Err(SampleError::InvalidFormat)
        );
        assert_eq!(
            parse_battery("Current Battery Service state:\n  temperature: 385\r\n"),
            Ok(38.5)
        );
        assert_eq!(parse_battery("temperature: 0\n"), Ok(0.0));
        assert_eq!(parse_battery("temperature: -54\n"), Ok(-5.4));
        assert_eq!(
            parse_battery("temperature: 38.5 C\n"),
            Err(SampleError::WrongUnit)
        );
        assert_eq!(
            parse_battery("temperature: 38500\n"),
            Err(SampleError::WrongUnit)
        );
        assert_eq!(parse_battery("temp: 385\n"), Err(SampleError::NotAvailable));
    }

    #[test]
    fn android_proc_partial_permission_denial_keeps_valid_memory() {
        let result = AdbOutput {
            stdout: "MemTotal: 3072 kB\nMemAvailable: 1024 kB\n".to_string(),
            stderr: "cat: /proc/stat: Permission denied\r\n".to_string(),
            success: false,
        };
        assert_eq!(
            result
                .with_status(parse_proc_stat(&result.stdout))
                .unwrap_err(),
            SampleError::PermissionDenied
        );
        assert_eq!(result.with_status(parse_meminfo(&result.stdout)), Ok(2.0));
    }

    #[test]
    fn android_cancelled_groups_keep_independent_host_timestamps() {
        let mut sampler = AndroidSampler::new();
        let cancelled = AtomicBool::new(true);
        // A nonexistent path enforces no spawn even if a real ADB is installed.
        let sample = sampler.read(
            Path::new("nonexistent-android-sampler-fixture"),
            "fixture-serial",
            AndroidGroups {
                cpu_memory: true,
                battery: true,
            },
            &cancelled,
        );
        assert_eq!(sample.cpu_percent, Some(Err(SampleError::Cancelled)));
        assert_eq!(sample.memory_mib, Some(Err(SampleError::Cancelled)));
        assert_eq!(sample.battery_celsius, Some(Err(SampleError::Cancelled)));
        assert!(sample.cpu_memory_at.unwrap() <= sample.battery_at.unwrap());
        let sample = sampler.read(
            Path::new("nonexistent"),
            "fixture-serial",
            AndroidGroups::default(),
            &cancelled,
        );
        assert!(sample.cpu_memory_at.is_none() && sample.battery_at.is_none());
    }

    // Reuse this test executable as a subprocess: no real adb/remote command needed.
    // --exact ensures only the single synthetic helper runs in the child.
    #[test]
    fn bounded_child_fixture() {
        let Ok(mode) = std::env::var("SCRCPY_TEST_SAMPLER_CHILD") else {
            return;
        };
        match mode.as_str() {
            "hang" => thread::sleep(Duration::from_secs(30)),
            "flood" => println!("{}", "x".repeat(200_000)),
            "valid" => println!("temperature: 385"),
            _ => panic!("invalid fixture mode"),
        }
    }

    fn fixture(mode: &str) -> Command {
        let mut cmd = Command::new(std::env::current_exe().unwrap());
        cmd.args([
            "--exact",
            "sampler::tests::bounded_child_fixture",
            "--nocapture",
        ])
        .env("SCRCPY_TEST_SAMPLER_CHILD", mode);
        cmd
    }

    #[test]
    fn adb_child_timeout_cancel_and_output_limit_are_bounded() {
        let active = AtomicBool::new(false);
        let start = Instant::now();
        assert!(matches!(
            run_bounded(fixture("hang"), &active, Duration::from_millis(100), 4096),
            Err(SampleError::Timeout)
        ));
        assert!(start.elapsed() < Duration::from_secs(2));
        assert!(matches!(
            run_bounded(fixture("flood"), &active, Duration::from_secs(2), 4096),
            Err(SampleError::OutputLimit)
        ));
        let cancel = AtomicBool::new(false);
        thread::scope(|s| {
            // The worker checks cancellation while the synthetic child is alive.
            let cancellation = &cancel;
            let start = Instant::now();
            s.spawn(move || {
                thread::sleep(Duration::from_millis(50));
                cancellation.store(true, Ordering::Release);
            });
            assert!(matches!(
                run_bounded(fixture("hang"), &cancel, Duration::from_secs(2), 4096),
                Err(SampleError::Cancelled)
            ));
            assert!(start.elapsed() < Duration::from_secs(1));
        });
        let output = run_bounded(fixture("valid"), &active, Duration::from_secs(2), 4096).unwrap();
        assert!(output.success);
        assert!(output.stdout.contains("temperature: 385"));
    }

    #[cfg(windows)]
    #[test]
    fn windows_sampling_retains_creation_identity_and_rejects_exited_child() {
        let mut child = fixture("hang")
            .stdout(Stdio::null())
            .stderr(Stdio::null())
            .spawn()
            .unwrap();
        let mut sampler = ProcessSampler::new(child.id()).unwrap();
        assert_eq!(sampler.identity().0, child.id());
        assert!(sampler.identity().1 > 0);
        assert_eq!(sampler.read().cpu_percent, Err(SampleError::FirstSample));
        thread::sleep(Duration::from_millis(30));
        let next = sampler.read();
        assert!((0.0..=100.0).contains(&next.cpu_percent.unwrap()));
        assert!(next.working_set_mib.unwrap() > 0.0);
        child.kill().unwrap();
        child.wait().unwrap();
        let exited = sampler.read();
        assert_eq!(exited.cpu_percent, Err(SampleError::NotAvailable));
        assert_eq!(exited.working_set_mib, Err(SampleError::NotAvailable));
    }
}
