//! Bounded test peer; never delegates to a real adb or launches app_process.
use std::{env, fs, path::PathBuf, process::exit};
fn main() {
    let dest = PathBuf::from(env::var_os("TEST_SCRCPY_ARGV").expect("fixture only"));
    let args: Vec<String> = env::args().skip(1).collect();
    if args == ["start-server"] { return; }
    if args == ["devices", "-l"] {
        println!("List of devices attached\nfixture01\tdevice product:fixture model:fixture device:fixture transport_id:1\n");
        return;
    }
    if args.len() >= 3 && args[0] == "-s" && args[1] == "fixture01" {
        match args[2].as_str() {
            "forward" | "reverse" | "push" => return,
            "shell" => {
                if let Some(i) = args.iter().position(|s| s == "com.genymobile.scrcpy.Server") {
                    fs::write(dest, args[i+1..].join("\n")).unwrap();
                    exit(1); // deliberate stop before media transport; no handset
                }
            }
            _ => {}
        }
    }
    eprintln!("unexpected fixture command {:?}", args);
    exit(2);
}
