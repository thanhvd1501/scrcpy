# Read-only sampler for one explicitly selected process; no device interaction.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][ValidateRange(1,2147483647)][int]$TargetPid,
    [Parameter(Mandatory)][string]$ExpectedExe,
    [Parameter(Mandatory)][string]$OutputJsonl,
    [ValidateRange(1,4321)][int]$Samples = 2,
    [ValidateRange(1,600)][int]$IntervalSeconds = 60,
    [switch]$WithGpu
)
$ErrorActionPreference = 'Stop'
$expected = (Get-Item -LiteralPath $ExpectedExe).FullName
$target = Get-Process -Id $TargetPid -ErrorAction Stop
if (-not [StringComparer]::OrdinalIgnoreCase.Equals($target.Path, $expected)) {
    throw "PID does not match the explicitly selected executable."
}
$started = $target.StartTime.ToUniversalTime().Ticks
$clock = [Diagnostics.Stopwatch]::StartNew()
$prevMs = $null; $prevCpu = $null
$stream = [IO.File]::Open($ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputJsonl),
    [IO.FileMode]::CreateNew, [IO.FileAccess]::Write, [IO.FileShare]::Read)
try {
    $writer = New-Object IO.StreamWriter($stream, (New-Object Text.UTF8Encoding($false)))
    for ($i=0; $i -lt $Samples; $i++) {
        $delay = [long]$i * $IntervalSeconds * 1000 - $clock.ElapsedMilliseconds
        if ($delay -gt 0) { Start-Sleep -Milliseconds ([int]$delay) }
        $target.Refresh()
        if ($target.HasExited -or $target.StartTime.ToUniversalTime().Ticks -ne $started) {
            throw "Selected process ended during sampling; partial file retained."
        }
        $ms = $clock.ElapsedMilliseconds
        $cpu = $target.TotalProcessorTime.TotalMilliseconds
        $cpuPercent = if ($null -ne $prevMs -and $ms -gt $prevMs) {
            [Math]::Round(100.0 * ($cpu-$prevCpu) / (($ms-$prevMs)*[Environment]::ProcessorCount), 3)
        } else { $null }
        $gpu = $null
        if ($WithGpu) {
            # The performance class is not available on all Windows drivers.
            try {
                $values = @(Get-CimInstance -ClassName Win32_PerfFormattedData_GPUPerformanceCounters_GPUProcessMemory -Filter "Name LIKE 'pid`_$($TargetPid)`_%'" -ErrorAction Stop | Where-Object { $_.Name -match "^pid_${TargetPid}_" })
                if ($values.Count -gt 0) { $gpu = [uint64](($values | Measure-Object -Property DedicatedUsage -Sum).Sum) }
            } catch { $gpu = $null }
        }
        $row = [ordered]@{ v=1; elapsed_ms=$ms; working_bytes=[int64]$target.WorkingSet64;
            private_bytes=[int64]$target.PrivateMemorySize64; handles=$target.HandleCount;
            cpu_host_percent=$cpuPercent; gpu_dedicated_bytes=$gpu; temperature_c=$null }
        $writer.WriteLine(($row | ConvertTo-Json -Compress))
        $writer.Flush()
        $prevMs=$ms; $prevCpu=$cpu
    }
} finally { if ($writer) { $writer.Dispose() }; $stream.Dispose(); $target.Dispose() }
