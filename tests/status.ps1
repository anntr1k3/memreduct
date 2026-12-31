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
