# R04 · resource sampling for the Windows lab

Nothing here starts scrcpy or touches a device. Select the **actual packaged
process** for the workload under test, not a process looked up by a partial
name. Run the following only when a separate device soak has been approved;
capture one focused log per process (CLI / dashboard / manager as applicable).
The output is a new file, never overwritten. No PID, path, serial, screen,
input, clipboard or command line is written.

```powershell
.\benchmarks\soak\sample-process.ps1 -TargetPid $chosenPid -ExpectedExe $packagedClient -OutputJsonl A24.jsonl -Samples 1441 -IntervalSeconds 60 -WithGpu
python -B benchmarks/soak/check.py A24.jsonl --hours 24
```

For a final 72 h run use 4321 samples and `--hours 72`. The process is never
stopped by the sampler. The first CPU point is intentionally missing: later
points are process CPU as percent of total logical-CPU capacity. GPU is
optional dedicated process bytes from Windows counters; shared memory is
not reported as VRAM. Temperature is not attributed without a known sensor:
record a separate operator-approved hardware-sensor log (same time base),
or mark it unavailable. No guessed readings or admin rights needed. Inspect
crashes/clean shutdown, handle trend, RAM, workload consistency, thermal
conditions, device identity alias, optional GPU temperatures and post-close
baseline separately. A sampler per active process does not observe a process
after exit; verify process/handle cleanup separately after the run.

The summary discards the first 30 min, compares the first and last steady
hours, flags RAM growth **over** 10%, and never declares device acceptance.
Exit 0 means *ready for manual review* only; 1 = insufficient/investigate,
2 = invalid log. Unit tests use simulated counter values, not measured
long-running performance: `python -B -m unittest discover -s benchmarks/soak`.
