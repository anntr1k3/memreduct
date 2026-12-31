param([Parameter(Mandatory)][string]$Executable)

$ErrorActionPreference = 'Stop'
foreach ($argsToTest in @('-status', '-status -json', '-json')) {
    $process = [Diagnostics.Process]::new()
    try {
        $process.StartInfo.FileName = (Resolve-Path -LiteralPath $Executable).Path
        $process.StartInfo.Arguments = $argsToTest
        $process.StartInfo.UseShellExecute = $false
        $process.StartInfo.RedirectStandardOutput = $true
        if (!$process.Start()) { throw "Cannot start $Executable" }
        $reader = $process.StandardOutput.ReadToEndAsync()
        if (!$process.WaitForExit(10000)) {
            $process.Kill()
            throw "$argsToTest timed out"
        }
        if ($process.ExitCode -ne 0) { throw "$argsToTest failed: $($process.ExitCode)" }
        $output = $reader.GetAwaiter().GetResult()
        if ($argsToTest -eq '-status') {
            if ($output -notmatch 'Physical RAM \(bytes\)') { throw 'Missing status output' }
            continue
        }
        $sample = $output | ConvertFrom-Json
        if ($sample.total_bytes -le 0 -or $sample.used_bytes + $sample.available_bytes -ne $sample.total_bytes) {
            throw 'Invalid physical memory totals'
        }
        if ('committed_bytes' -notin $sample.PSObject.Properties.Name -or 'commit_limit_bytes' -notin $sample.PSObject.Properties.Name) {
            throw 'Missing commit counters'
        }
        if ($null -ne $sample.committed_percent) {
            if ($sample.commit_limit_bytes -le 0 -or $null -eq $sample.committed_bytes -or
                [math]::Floor(100.0 * $sample.committed_bytes / $sample.commit_limit_bytes) -ne $sample.committed_percent) {
                throw 'Inconsistent commit counters'
            }
        } elseif ($null -ne $sample.committed_bytes -or $null -ne $sample.commit_limit_bytes) {
            throw 'Expected null commit counters'
        }
        foreach ($name in 'ram_percent','committed_percent','standby_percent','standby_priority0_percent') {
            if ($name -notin $sample.PSObject.Properties.Name) { throw "Missing $name" }
            if ($null -ne $sample.$name -and ($sample.$name -lt 0 -or $sample.$name -gt 100)) {
                throw "Invalid $name"
            }
        }
    } finally {
        $process.Dispose()
    }
}
Write-Host '3 read-only CLI cases passed'
