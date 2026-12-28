use scrcpy_session::{device, profiles::Profile, protocol, session::retry_delay};
use serde_json::{json, Value};
use std::{fs, io::Cursor};
#[test]
fn protocol_roundtrip_fixtures() {
    for l in include_str!("../../fixtures/list.jsonl").lines() {
        let q = protocol::parse(l.as_bytes()).unwrap();
        assert_eq!(q.version, 1);
    }
    for l in include_str!("../../fixtures/invalid.jsonl").lines() {
        assert!(protocol::parse(l.as_bytes()).is_err());
    }
    for l in include_str!("../../fixtures/events.jsonl").lines() {
        let v: Value = serde_json::from_str(l).unwrap();
        let f = protocol::event(
            v["request_id"].as_str().unwrap(),
            v["session_id"].as_str().unwrap(),
            v["type"].as_str().unwrap(),
            v.clone(),
        );
        assert_eq!(v, f);
    }
    assert_eq!(
        protocol::parse(br#"{"version":99,"request_id":"q","session_id":"x"}"#).unwrap_err()
            ["code"],
        "unsupported_version"
    );
}
#[test]
fn long_line_does_not_desync_next() {
    let mut b = vec![b'a'; protocol::MAX_LINE + 1];
    b.extend_from_slice(b"\nvalid\n");
    let mut r = Cursor::new(b);
    assert_eq!(
        protocol::read_line(&mut r).unwrap(),
        Some(Err("line_too_long"))
    );
    assert_eq!(
        protocol::read_line(&mut r).unwrap().unwrap().unwrap(),
        b"valid"
    );
    assert!(protocol::read_line(&mut r).unwrap().is_none());
}
#[test]
fn distinguish_devices_without_using_model() {
    let ds = device::parse(include_str!("../../fixtures/adb.txt")).unwrap();
    assert!(device::available(&ds, "usb01").is_ok());
    assert!(device::available(&ds, "usb02").is_ok());
    assert!(device::available(&ds, "10.1.1.2:5555").is_ok());
    assert_eq!(device::available(&ds, "usb03"), Err("device_unauthorized"));
    assert_eq!(device::available(&ds, "usb04"), Err("device_offline"));
    assert_eq!(
        device::available(&ds, "Twin_Phone"),
        Err("device_not_found")
    );
    assert!(device::parse("adb server unavailable").is_err());
    assert!(device::parse("List of devices attached\nd device\nd offline\n").is_err());
}
#[test]
fn saved_profile_is_atomic_and_validated() {
    let dir = tempfile::tempdir().unwrap();
    let path = dir.path().join("p.json");
    let mut p: Profile = serde_json::from_value(
        json!({"version":1,"binary":std::env::current_exe().unwrap(),"record_dir":dir.path()}),
    )
    .unwrap();
    p.save(&path).unwrap();
    let old = fs::read(&path).unwrap();
    p.fps = 120;
    p.save(&path).unwrap();
    assert_eq!(fs::read(dir.path().join("p.json.bak")).unwrap(), old);
    let new = fs::read(&path).unwrap();
    // Simulate a real failed atomic backup publish (destination is a directory).
    let bak = dir.path().join("p.json.bak");
    fs::remove_file(&bak).unwrap();
    fs::create_dir(&bak).unwrap();
    assert!(p.save(&path).is_err());
    assert_eq!(fs::read(&path).unwrap(), new);
    p.bitrate = 0;
    assert!(p.save(&path).is_err());
    assert_eq!(fs::read(&path).unwrap(), new);
    p.bitrate = 8000000;
    p.codec = "bad".into();
    assert!(p.validate().is_err());
    p.codec = "h264".into();
    p.fps = 0;
    assert!(p.validate().is_err());
    p.fps = 60;
    p.record_dir = dir.path().join("no");
    assert!(p.validate().is_err());
}
#[test]
fn bounded_schedule() {
    let expected = [1, 2, 4, 8, 15, 15, 15, 15, 15, 15];
    for (i, n) in expected.iter().enumerate() {
        assert_eq!(retry_delay(i as u8 + 1, 0), Some(n * 1000));
        assert_eq!(retry_delay(i as u8 + 1, 250), Some(n * 1000 + 250));
    }
    assert!(retry_delay(11, 0).is_none());
    assert!(retry_delay(0, 0).is_none());
}

#[test]
fn native_session_options_are_strict_optional_and_compatible() {
    let dir = tempfile::tempdir().unwrap();
    let base =
        json!({"version":1,"binary":std::env::current_exe().unwrap(),"record_dir":dir.path()});
    let parse = |options: Value| {
        let mut doc = base.clone();
        doc["session_options"] = options;
        serde_json::from_value::<Profile>(doc)
    };
    let old: Profile = serde_json::from_value(base.clone()).unwrap();
    old.validate().unwrap();
    let baseline = old.args("usb02");
    assert_eq!(
        baseline,
        [
            "--serial=usb02",
            "--no-power-on",
            "--no-clipboard-autosync",
            "--no-audio",
            "--video-codec=h264",
            "--video-bit-rate=8000000",
            "--max-fps=60"
        ]
    );
    assert!(serde_json::to_value(&old)
        .unwrap()
        .get("session_options")
        .is_none());
    assert_eq!(parse(json!({})).unwrap().args("usb02"), baseline);
    for key in [
        "turn_screen_off",
        "stay_awake",
        "power_off_on_close",
        "show_touches",
        "no_control",
        "fullscreen",
        "always_on_top",
        "presentation",
        "software_decode",
    ] {
        let flag = if key == "software_decode" {
            "--hwdec=disabled".into()
        } else {
            format!("--{}", key.replace('_', "-"))
        };
        let mut doc = json!({});
        doc[key] = json!(true);
        let mut p = parse(doc.clone()).unwrap();
        p.validate().unwrap();
        let mut args = baseline.clone();
        args.push(flag.clone());
        assert_eq!(p.args("usb02"), args);
        assert_eq!(serde_json::to_value(&p).unwrap()["session_options"], doc);
        p.audio_only = true;
        let audio = p.args("usb02");
        assert!(audio.iter().any(|s| s == "--no-video"));
        assert_eq!(
            audio.contains(&flag),
            ![
                "always_on_top",
                "fullscreen",
                "presentation",
                "software_decode"
            ]
            .contains(&key)
        );
        if [
            "turn_screen_off",
            "power_off_on_close",
            "stay_awake",
            "show_touches",
        ]
        .contains(&key)
        {
            doc["no_control"] = json!(true);
            assert!(parse(doc).unwrap().validate().is_err());
        }
    }
    for invalid in [
        json!(null),
        json!(["--fullscreen"]),
        json!({"turn_screen_off":"true"}),
        json!({"extra_flag":true}),
    ] {
        assert!(parse(invalid).is_err());
    }
}

#[test]
fn profiler_extension_is_explicit_and_limited_to_metrics() {
    let request = |kind, profiler| {
        protocol::parse(
            json!({
                "version":1,"session_id":"desk","request_id":"a","type":kind,"profiler":profiler
            })
            .to_string()
            .as_bytes(),
        )
    };
    let old = protocol::parse(
        br#"{"version":1,"session_id":"desk","request_id":"a","type":"get_metrics"}"#,
    )
    .unwrap();
    assert_eq!(old.profiler, None);
    assert_eq!(request("get_metrics", true).unwrap().profiler, Some(true));
    assert_eq!(request("get_metrics", false).unwrap().profiler, Some(false));
    assert!(request("stop", true).is_err());
    assert!(request("retry", false).is_err());
}
