//! Local synthetic ADB for rollback testing. Never invokes adb or external networking.
use std::{env,fs,io::{Read,Write},net::{TcpStream,Ipv4Addr,SocketAddrV4},path::PathBuf,time::Duration,thread};
fn main() {
    let root=PathBuf::from(env::var_os("SCRCPY_ROLLBACK_FIXTURE").expect("isolated fixture root"));
    assert!(root.is_absolute() && root.join("wire.bin").is_file());
    let args:Vec<String>=env::args().skip(1).collect();
    if args == ["devices","-l"] {
        println!("List of devices attached\nrollback-test device product:fixture model:Synthetic device:fixture transport_id:1"); return;
    }
    if args == ["start-server"] { return; }
    assert!(args.len() >= 3 && args[0]=="-s" && args[1]=="rollback-test", "{args:?}");
    match args[2].as_str() {
        "push" => {
            assert!(args.len()==5 && args[4]=="/data/local/tmp/scrcpy-server.jar");
            let p=PathBuf::from(&args[3]); assert!(p.is_file() && p.is_absolute());
            fs::write(root.join("pushed-path"),p.to_string_lossy().as_bytes()).unwrap();
        }
        "reverse" => {
            if args[3]=="--remove" { return; }
            assert!(args[3].starts_with("localabstract:scrcpy_"));
            let port:u16=args[4].strip_prefix("tcp:").unwrap().parse().unwrap();
            fs::write(root.join("port"),port.to_string()).unwrap();
        }
        "shell" => {
            assert!(args.iter().any(|x| x=="com.genymobile.scrcpy.Server"));
            let adaptive=args.iter().any(|x| x.starts_with("adaptive_bit_rate="));
            let expected=if adaptive {"5.2-adb-adaptive-v1"} else {"5.2"};
            assert!(args.iter().any(|x| x==expected), "{args:?}");
            assert!(args.iter().any(|x| x=="audio=false"));
            let control=!args.iter().any(|x| x=="control=false");
            fs::write(root.join("server-argv"),args.join("\n")).unwrap();
            let p:u16=fs::read_to_string(root.join("port")).unwrap().parse().unwrap();
            let addr=SocketAddrV4::new(Ipv4Addr::LOCALHOST,p);
            let mut vid=TcpStream::connect_timeout(&addr.into(),Duration::from_secs(2)).unwrap();
            vid.set_write_timeout(Some(Duration::from_secs(3))).unwrap();
            let _ctrl=if control {Some(TcpStream::connect_timeout(&addr.into(),Duration::from_secs(2)).unwrap())}else{None};
            let data=fs::read(root.join("wire.bin")).unwrap();
            vid.write_all(&data).unwrap();
            fs::write(root.join("all-frames-sent"),b"yes").unwrap();
            // Stay alive until the owned native client closes or the bounded
            // fixture timeout. Never touch another service or port.
            vid.set_read_timeout(Some(Duration::from_secs(6))).unwrap();
            let _=vid.read(&mut [0;1]);
            thread::sleep(Duration::from_millis(20));
        }
        other => panic!("unsupported fixture ADB action: {other}"),
    }
}
