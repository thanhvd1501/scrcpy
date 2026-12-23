//! Standalone simulated adb/native peer. Compile only inside a temporary test directory.
use std::{env,fs,io::{Read,Write},path::{Path,PathBuf},thread,time::Duration};
fn main(){
    let root=PathBuf::from(env::var_os("SCRCPY_TEST_ROOT").expect("fixture only"));
    let a:Vec<String>=env::args().skip(1).collect();
    if a==["devices","-l"] {print!("{}",fs::read_to_string(root.join("devices")).unwrap());return}
    let serial=a.iter().find_map(|s|s.strip_prefix("--serial=")).unwrap();
    assert!(["usb01","usb02","usb05","usb06","10.1.1.2:5555"].contains(&serial));
    let mode=fs::read_to_string(root.join(format!("mode-{serial}").replace(':',"_"))).unwrap_or_default();
    if mode=="init-error"{std::process::exit(1);}
    let ready=PathBuf::from(env::var_os("SCRCPY_SESSION_READY").unwrap());
    let record=a.iter().position(|s|s=="--record").map(|i|Path::new(&a[i+1]));
    if let Some(file)=record{fs::OpenOptions::new().write(true).create_new(true).open(file).unwrap().write_all(b"fixture-header").unwrap();}
    let kind=if a.iter().any(|a|a=="--no-video"){"first_audio"}else{"first_frame"};
    if mode!="timeout" && mode!="late"{fs::write(&ready,format!("{{\"version\":1,\"type\":\"{kind}\"}}\n")).unwrap();}
    fs::write(root.join(format!("pid-{}",std::process::id())),ready.as_os_str().to_string_lossy().as_bytes()).unwrap();
    if mode=="disconnect" {thread::sleep(Duration::from_millis(140)); std::process::exit(2);}
    if mode=="normal" {thread::sleep(Duration::from_millis(140)); return;}
    if mode=="stuck"{thread::sleep(Duration::from_secs(60));return;}
    let mut buf=vec![];std::io::stdin().read_to_end(&mut buf).unwrap();
    if mode=="late"{let _=fs::write(&ready,format!("{{\"version\":1,\"type\":\"{kind}\"}}\n"));}
    if let Some(file)=record{fs::OpenOptions::new().append(true).open(file).unwrap().write_all(b"-fixture-trailer").unwrap();}
    fs::write(root.join(format!("ended-{}",std::process::id())),"ok").unwrap();
}
