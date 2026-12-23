# USB video-only preflight (Windows)

Unlock the phone yourself and connect exactly one authorized USB device.
Close existing scrcpy sessions yourself. Leave the synthetic M1 test video
ready to play. From the repository root:

```powershell
python -B benchmarks/preflight/video_only.py --adb "C:\path\to\adb.exe"
python -B -m unittest discover -s benchmarks/preflight -v
```

Exit 0 means the narrow readiness checks passed. Exit 1 means a check failed or
was ambiguous; follow the printed status, then run again. The script queries
only host scrcpy process count, selected USB device state (`adb -d get-state`),
display wakefulness and keyguard status, and the exact synthetic fixture file
created for M1 on the device. It does not read/snapshot the video or screen, echo
serial identifiers, play content, start scrcpy or change any phone settings.
ADB may automatically start its local daemon when first used.

An affirmative result is not a lock or authorization that persists: check
again if device or host state changes. It cannot verify which app is in front,
that the video is playing, display visibility, or that benchmark setup
is otherwise complete. The user must confirm only synthetic content is visible
before running the separate benchmark.
