"""Windows read-only observer for one exact scrcpy executable path."""
import argparse
import ctypes as C
from ctypes import wintypes as W
import json
import os
from pathlib import Path
import time


def normalized_cpu(previous, current, elapsed_us, count):
    if previous is None or current < previous or elapsed_us <= 0 or count <= 0:
        return None
    return 100 * (current - previous) / (elapsed_us * 10 * count)


def exact_path(left, right):
    return os.path.normcase(os.path.normpath(left)) == os.path.normcase(os.path.normpath(right))


def observe_once(target):
    kernel = C.WinDLL("kernel32", use_last_error=True)
    psapi = C.WinDLL("psapi", use_last_error=True)

    class Entry(C.Structure):
        _fields_ = [
            ("dwSize", W.DWORD), ("cntUsage", W.DWORD), ("th32ProcessID", W.DWORD),
            ("th32DefaultHeapID", C.c_size_t), ("th32ModuleID", W.DWORD),
            ("cntThreads", W.DWORD), ("th32ParentProcessID", W.DWORD),
            ("pcPriClassBase", W.LONG), ("dwFlags", W.DWORD),
            ("szExeFile", W.WCHAR * 260),
        ]

    class MemoryCounters(C.Structure):
        _fields_ = [
            ("cb", W.DWORD), ("PageFaultCount", W.DWORD),
            ("PeakWorkingSetSize", C.c_size_t), ("WorkingSetSize", C.c_size_t),
            ("QuotaPeakPagedPoolUsage", C.c_size_t), ("QuotaPagedPoolUsage", C.c_size_t),
            ("QuotaPeakNonPagedPoolUsage", C.c_size_t), ("QuotaNonPagedPoolUsage", C.c_size_t),
            ("PagefileUsage", C.c_size_t), ("PeakPagefileUsage", C.c_size_t),
        ]

    kernel.CreateToolhelp32Snapshot.argtypes = [W.DWORD, W.DWORD]
    kernel.CreateToolhelp32Snapshot.restype = W.HANDLE
    for func in (kernel.Process32FirstW, kernel.Process32NextW):
        func.argtypes = [W.HANDLE, C.POINTER(Entry)]
        func.restype = W.BOOL
    kernel.OpenProcess.argtypes = [W.DWORD, W.BOOL, W.DWORD]
    kernel.OpenProcess.restype = W.HANDLE
    kernel.CloseHandle.argtypes = [W.HANDLE]
    kernel.CloseHandle.restype = W.BOOL
    kernel.QueryFullProcessImageNameW.argtypes = [W.HANDLE, W.DWORD, W.LPWSTR, C.POINTER(W.DWORD)]
    kernel.QueryFullProcessImageNameW.restype = W.BOOL
    kernel.GetProcessTimes.argtypes = [W.HANDLE] + [C.POINTER(W.FILETIME)] * 4
    kernel.GetProcessTimes.restype = W.BOOL
    psapi.GetProcessMemoryInfo.argtypes = [W.HANDLE, C.POINTER(MemoryCounters), W.DWORD]
    psapi.GetProcessMemoryInfo.restype = W.BOOL

    def ticks(ft):
        return (ft.dwHighDateTime << 32) | ft.dwLowDateTime

    snapshot = kernel.CreateToolhelp32Snapshot(2, 0)  # TH32CS_SNAPPROCESS
    if snapshot == C.c_void_p(-1).value:
        raise OSError("process snapshot unavailable")
    result = []
    try:
        entry = Entry()
        entry.dwSize = C.sizeof(entry)
        ok = kernel.Process32FirstW(snapshot, C.byref(entry))
        while ok:
            if entry.szExeFile.lower() == "scrcpy.exe":
                handle = kernel.OpenProcess(0x1000 | 0x0010, False, entry.th32ProcessID)
                if handle:
                    try:
                        length = W.DWORD(32768)
                        image = C.create_unicode_buffer(length.value)
                        if (kernel.QueryFullProcessImageNameW(handle, 0, image, C.byref(length))
                                and exact_path(image.value, target)):
                            now_us = time.perf_counter_ns() // 1000
                            created, exited, kernel_ft, user_ft = (W.FILETIME() for _ in range(4))
                            times_ok = kernel.GetProcessTimes(
                                handle, C.byref(created), C.byref(exited),
                                C.byref(kernel_ft), C.byref(user_ft))
                            memory = MemoryCounters()
                            memory.cb = C.sizeof(memory)
                            memory_ok = psapi.GetProcessMemoryInfo(handle, C.byref(memory), memory.cb)
                            if times_ok:
                                result.append((
                                    int(entry.th32ProcessID), ticks(created), now_us,
                                    ticks(kernel_ft) + ticks(user_ft),
                                    memory.WorkingSetSize / 1048576 if memory_ok else None,
                                ))
                    finally:
                        kernel.CloseHandle(handle)
            ok = kernel.Process32NextW(snapshot, C.byref(entry))
    finally:
        kernel.CloseHandle(snapshot)
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    target = str(args.exe.resolve())
    previous = {}
    seen = set()
    idle = time.monotonic()
    deadline = idle + 15 * 60
    count = os.cpu_count() or 1
    rows = 0
    with args.output.open("x", encoding="utf-8") as out:
        while time.monotonic() < deadline:
            samples = observe_once(target)
            active = set()
            for pid, created, now_us, cpu_ticks, rss in samples:
                key = (pid, created)
                active.add(key)
                seen.add(key)
                old = previous.get(key)
                cpu_pct = normalized_cpu(old[1], cpu_ticks, now_us - old[0], count) if old else None
                record = {
                    "pid": pid, "t_us": now_us, "clock": "host_qpc",
                    "observer_pid": os.getpid(), "cpu_pct": cpu_pct,
                    "working_set_mib": rss, "gpu_decode_pct": None,
                }
                out.write(json.dumps(record, allow_nan=False) + "\n")
                rows += 1
                previous[key] = now_us, cpu_ticks
            out.flush()
            previous = {key: value for key, value in previous.items() if key in active}
            if active:
                idle = time.monotonic()
            elif len(seen) >= 5 or time.monotonic() - idle > 20:
                break
            time.sleep(2)
    print(f"Observer finished: {rows} samples, {len(seen)} matching processes; GPU N/A")


if __name__ == "__main__":
    main()
