SCRCPY 5.2 / LOCAL WINDOWS x64 CANDIDATE - NOT A RELEASE
=======================================================
Extract to a fresh directory. Do not overwrite stable scrcpy 5.2 or existing recordings.

Command Prompt (inside extracted directory):
    scrcpy.exe --version
    scrcpy.exe --help
    scrcpy.exe
CLI uses its bundled matching scrcpy-server and SDL3/FFmpeg dependencies. Default video bitrate is fixed.
To avoid changing phone settings, choose the relevant flags yourself before a real session.

Dashboard: scrcpy-dashboard.exe
No automatic session, only the device list. Choose an exact serial and profile before opening. The normal
dashboard may use already saved user profiles: their native executable paths are intentional. For an
isolated test, create/select a trusted profile pointing to this candidate's scrcpy.exe and a separate
recording directory. Do not overwrite or redirect the stable profile.

Offline demo: scrcpy-dashboard.exe --demo
Quick offline test: scrcpy-dashboard.exe --demo --smoke-test
Demo uses only a synthetic local peer. No real ADB device access. Demo recordings are markers, not video.

Optional bitrate adaptivity: observe (logging only) or apply (experimental). Leave absent for fixed bitrate.
The candidate is not signed, installed, distributed, or physically accepted. Use stable 5.2 for production.
The BUILD-MANIFEST, FILES, checksums and license inventory are for local testing; not distribution clearance.
See licenses/INVENTORY-GAPS.txt; clean Windows VM, USB/Wi-Fi, graphics and recording acceptance remain separate.
