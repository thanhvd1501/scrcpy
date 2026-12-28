use serde::{Deserialize, Serialize};
use std::fs;
use std::io::{self, Read, Write};
use std::path::{Path, PathBuf};
use tempfile::NamedTempFile;

fn fps() -> u32 {
    60
}
fn rate() -> u32 {
    8_000_000
}
fn codec() -> String {
    "h264".into()
}
// Strict allowlist: profiles contain booleans, never arbitrary native arguments.
#[derive(Serialize, Deserialize, Default, PartialEq, Eq, Clone, Debug)]
#[serde(default, deny_unknown_fields)]
pub struct SessionOptions {
    #[serde(skip_serializing_if = "is_false")]
    pub turn_screen_off: bool,
    #[serde(skip_serializing_if = "is_false")]
    pub stay_awake: bool,
    #[serde(skip_serializing_if = "is_false")]
    pub power_off_on_close: bool,
    #[serde(skip_serializing_if = "is_false")]
    pub show_touches: bool,
    #[serde(skip_serializing_if = "is_false")]
    pub no_control: bool,
    #[serde(skip_serializing_if = "is_false")]
    pub fullscreen: bool,
    #[serde(skip_serializing_if = "is_false")]
    pub always_on_top: bool,
    #[serde(skip_serializing_if = "is_false")]
    pub presentation: bool,
    #[serde(skip_serializing_if = "is_false")]
    pub software_decode: bool,
}
fn is_false(value: &bool) -> bool {
    !*value
}
impl SessionOptions {
    fn is_empty(&self) -> bool {
        self == &Self::default()
    }
    fn validate(&self) -> io::Result<()> {
        if self.no_control
            && (self.turn_screen_off
                || self.stay_awake
                || self.power_off_on_close
                || self.show_touches)
        {
            return Err(invalid(
                "no_control conflicts with device power and touch options",
            ));
        }
        Ok(())
    }
    fn append_args(&self, args: &mut Vec<String>, video: bool) {
        for (enabled, flag) in [
            (self.turn_screen_off, "--turn-screen-off"),
            (self.stay_awake, "--stay-awake"),
            (self.power_off_on_close, "--power-off-on-close"),
            (self.show_touches, "--show-touches"),
            (self.no_control, "--no-control"),
            (video && self.fullscreen, "--fullscreen"),
            (video && self.always_on_top, "--always-on-top"),
            (video && self.presentation, "--presentation"),
            (video && self.software_decode, "--hwdec=disabled"),
        ] {
            if enabled {
                args.push(flag.into());
            }
        }
    }
}

#[derive(Serialize, Deserialize, Clone, Debug)]
#[serde(deny_unknown_fields)]
pub struct Profile {
    pub version: u32,
    pub binary: PathBuf,
    pub record_dir: PathBuf,
    #[serde(default = "fps")]
    pub fps: u32,
    #[serde(default = "rate")]
    pub bitrate: u32,
    #[serde(default = "codec")]
    pub codec: String,
    #[serde(default)]
    pub audio_only: bool,
    #[serde(default, skip_serializing_if = "SessionOptions::is_empty")]
    pub session_options: SessionOptions,
}
pub fn invalid(s: &str) -> io::Error {
    io::Error::new(io::ErrorKind::InvalidData, s)
}
pub fn executable(p: &Path) -> bool {
    p.is_absolute()
        && p.is_file()
        && (!cfg!(windows) || p.extension().is_some_and(|e| e.eq_ignore_ascii_case("exe")))
}
impl Profile {
    pub fn presentation_enabled(&self) -> bool {
        self.session_options.presentation && !self.audio_only
    }
    pub fn args(&self, serial: &str) -> Vec<String> {
        let mut a = vec![
            format!("--serial={serial}"),
            "--no-power-on".into(),
            "--no-clipboard-autosync".into(),
        ];
        if self.audio_only {
            a.extend(["--no-video".into(), "--require-audio".into()]);
        } else {
            a.extend([
                "--no-audio".into(),
                format!("--video-codec={}", self.codec),
                format!("--video-bit-rate={}", self.bitrate),
                format!("--max-fps={}", self.fps),
            ]);
        }
        self.session_options.append_args(&mut a, !self.audio_only);
        a
    }
    pub fn validate(&self) -> io::Result<()> {
        self.session_options.validate()?;
        if self.version != 1
            || !(1..=240).contains(&self.fps)
            || !(100_000..=200_000_000).contains(&self.bitrate)
            || !["h264", "h265", "av1"].contains(&self.codec.as_str())
        {
            return Err(invalid("unsupported version, bitrate, fps or codec"));
        }
        if !executable(&self.binary) || !self.record_dir.is_absolute() || !self.record_dir.is_dir()
        {
            return Err(invalid(
                "expected existing absolute binary and recording directory",
            ));
        }
        Ok(())
    }
    pub fn load(p: &Path) -> io::Result<Self> {
        let mut b = Vec::new();
        fs::File::open(p)?.take(32769).read_to_end(&mut b)?;
        if b.len() > 32768 {
            return Err(invalid("profile too large"));
        }
        let x: Self = serde_json::from_slice(&b)?;
        x.validate()?;
        Ok(x)
    }
    pub fn save(&self, p: &Path) -> io::Result<()> {
        self.validate()?;
        let b = serde_json::to_vec_pretty(self)?;
        if p.exists() {
            Self::load(p)?;
            let backup = p.with_file_name(format!(
                "{}.bak",
                p.file_name()
                    .ok_or_else(|| invalid("invalid profile target"))?
                    .to_string_lossy()
            ));
            if backup.exists() {
                Self::load(&backup)?;
            }
            atomic_write(&backup, &fs::read(p)?)?;
        }
        atomic_write(p, &b)
    }
}
fn atomic_write(p: &Path, b: &[u8]) -> io::Result<()> {
    let dir = p
        .parent()
        .filter(|p| !p.as_os_str().is_empty())
        .unwrap_or_else(|| Path::new("."));
    let mut tf = NamedTempFile::new_in(dir)?;
    tf.write_all(b)?;
    tf.flush()?;
    tf.as_file().sync_all()?;
    tf.persist(p).map_err(|e| e.error)?;
    Ok(())
}
