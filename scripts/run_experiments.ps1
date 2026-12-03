param([int]$StudentId = 0)
$ErrorActionPreference = "Stop"
$root = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
$exe = Join-Path $root "bin\x64\Release\CpuMonitor.exe"
if (-not (Test-Path $exe)) { throw "First build Release x64 in Visual Studio." }
New-Item -ItemType Directory -Force -Path (Join-Path $root "data") | Out-Null
$summary = Join-Path $root "data\summary.csv"
$samples = Join-Path $root "data\samples.csv"
if (Test-Path $summary) { Remove-Item $summary }
if (Test-Path $samples) { Remove-Item $samples }
Push-Location $root
try {
    foreach ($interval in @(100, 500, 1000)) {
        foreach ($load in @(0, 1)) {
            for ($run = 1; $run -le 3; $run++) {
                Write-Host "Interval=$interval ms  Load=$load  Run=$run"
                & $exe --interval $interval --samples 8 --load $load --run $run `
                   --student-id $StudentId --csv "data\samples.csv" --summary "data\summary.csv"
                if ($LASTEXITCODE -ne 0) { throw "A measurement failed." }
            }
        }
    }
} finally { Pop-Location }
Write-Host "DONE. Real measurements saved to data\summary.csv and data\samples.csv."
