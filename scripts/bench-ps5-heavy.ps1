param(
    [ValidateSet("psn", "replay")]
    [string]$Mode = "psn",
    [int]$Seconds = 12
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$dist = Join-Path $root "build-offline\PS5Link-Win"
$exe = Join-Path $dist "PS5Link.exe"
$clip = Join-Path $dist "motion-1080p60.hevc"

if (-not (Test-Path $exe)) { throw "PS5Link.exe not found in $dist" }

$baseArgs = if ($Mode -eq "psn") {
    @("--online", "--psn-test", "$Seconds", "--dx12", "--dx12-present", "low")
} else {
    @("--replay", $clip, "--fullscreen", "--dx12", "--dx12-present", "low")
}

$presets = @(
    @{ Name = "FSR 1.0 + AMD FSR 3.1 FG x2";         Args = @("--fsr", "--sharpness", "auto", "--fsr-fg") }
    @{ Name = "FSR 1.0 + DLSS FG x2";                Args = @("--fsr", "--sharpness", "auto", "--dlss-fg") }
    @{ Name = "DLSS 4.5 SR (4K 2160p)";              Args = @("--dlss-sr", "4.5", "--upscale-target", "2160", "--no-frame-generation") }
    @{ Name = "RTX VSR Med (1800p) + FSR 3.1 FG";    Args = @("--rtx-vsr", "2", "--upscale-target", "1800", "--fsr-fg") }
    @{ Name = "RTX VSR Ultra (4K 2160p) + FSR 3.1 FG"; Args = @("--rtx-vsr", "4", "--upscale-target", "2160", "--fsr-fg") }
    @{ Name = "RTX VSR Ultra (1800p) + DLSS FG x2";  Args = @("--rtx-vsr", "4", "--upscale-target", "1800", "--dlss-fg") }
    @{ Name = "RTX VSR Ultra (4K 2160p) + DLSS FG";  Args = @("--rtx-vsr", "4", "--upscale-target", "2160", "--dlss-fg") }
    @{ Name = "RTX VSR Ultra (1800p) + Interp x2";   Args = @("--rtx-vsr", "4", "--upscale-target", "1800", "--frame-interpolation") }
)

Write-Host "Running $($presets.Count) heavy DX12 presets (mode=$Mode)..." -ForegroundColor Cyan
$results = @()

foreach ($preset in $presets) {
    Write-Host "`n=== $($preset.Name) ===" -ForegroundColor Yellow
    $outFile = [System.IO.Path]::GetTempFileName()
    $errFile = [System.IO.Path]::GetTempFileName()
    try {
        $allArgs = $baseArgs + $preset.Args
        $p = Start-Process -FilePath $exe -ArgumentList $allArgs -WorkingDirectory $dist `
            -Wait -PassThru -RedirectStandardOutput $outFile -RedirectStandardError $errFile
        $stdout = Get-Content $outFile -Raw -ErrorAction SilentlyContinue
        $stderr = Get-Content $errFile -Raw -ErrorAction SilentlyContinue

        $presentLine = ($stdout -split "`r?`n" | Where-Object { $_ -match "^DX12 present:" } | Select-Object -Last 1)
        $fgLine      = ($stdout -split "`r?`n" | Where-Object { $_ -match "^DX12 (DLSS FG|FSR FG|interpolation):" } | Select-Object -Last 1)
        $spaceLine   = ($stdout -split "`r?`n" | Where-Object { $_ -match "^DX12 FG half-frame spacing(?:\s|:)" } | Select-Object -Last 1)
        $psnLine     = ($stdout -split "`r?`n" | Where-Object { $_ -match "^\[PSN test\] Playback" } | Select-Object -Last 1)

        if ($presentLine) { Write-Host "  $presentLine" }
        if ($fgLine)      { Write-Host "  $fgLine" }
        if ($spaceLine)   { Write-Host "  $spaceLine" }
        if ($psnLine)     { Write-Host "  $psnLine" }
        if ($p.ExitCode -ne 0 -and $stderr) {
            Write-Host "  STDERR: $($stderr.Trim())" -ForegroundColor Red
        }

        $results += [PSCustomObject]@{
            Preset   = $preset.Name
            ExitCode = $p.ExitCode
            Present  = $presentLine
            Spacing  = $spaceLine
        }
    } finally {
        Remove-Item $outFile, $errFile -ErrorAction SilentlyContinue
    }
    if ($Mode -eq "psn") { Start-Sleep -Seconds 3 }
}

Write-Host "`n=== SUMMARY ===" -ForegroundColor Green
$results | Format-Table -AutoSize
