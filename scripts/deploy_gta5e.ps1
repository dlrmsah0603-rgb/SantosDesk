param(
    [string]$GameDir = "C:\Program Files\Epic Games\GTAVEnhanced",
    [ValidateSet("Debug", "Release")]
    [string]$Config = "Debug",
    [switch]$Uninstall
)

$ErrorActionPreference = "Stop"

$exePath = Join-Path $GameDir "GTA5_Enhanced.exe"
if (-not (Test-Path -LiteralPath $exePath)) {
    Write-Host "[ERROR] GTA5_Enhanced.exe not found in: $GameDir" -ForegroundColor Red
    exit 1
}

$destAsi = Join-Path $GameDir "SantosDesk.Adapter.GTA5E.asi"

if ($Uninstall) {
    if (Test-Path -LiteralPath $destAsi) {
        Remove-Item -LiteralPath $destAsi -Force
        Write-Host "[OK] Removed $destAsi" -ForegroundColor Green
    } else {
        Write-Host "[INFO] Not installed: $destAsi"
    }
    exit 0
}

$srcAsi = Join-Path $PSScriptRoot "..\build\adapters\gta5_enhanced\$Config\SantosDesk.Adapter.GTA5E.asi"
$resolvedSrc = Resolve-Path -LiteralPath $srcAsi -ErrorAction SilentlyContinue
if (-not $resolvedSrc) {
    Write-Host "[ERROR] Built adapter not found: $srcAsi" -ForegroundColor Red
    Write-Host "Build it first with cmake --build build --config $Config --parallel"
    exit 1
}

Write-Host "Checking GTA V Enhanced prerequisites in: $GameDir"
$ver = (Get-Item -LiteralPath $exePath).VersionInfo.FileVersion
Write-Host "  GTA5_Enhanced.exe version : $ver"

$hasShv = Test-Path -LiteralPath (Join-Path $GameDir "ScriptHookV.dll")
$hasLoader = (Test-Path -LiteralPath (Join-Path $GameDir "dinput8.dll")) -or
             (Test-Path -LiteralPath (Join-Path $GameDir "version.dll"))

if ($hasShv) {
    Write-Host "  ScriptHookV.dll           : OK" -ForegroundColor Green
} else {
    Write-Host "  ScriptHookV.dll           : MISSING" -ForegroundColor Yellow
    Write-Host "    -> Install ScriptHookV for GTA V Enhanced (offline single-player only) from dev-c.com."
}

if ($hasLoader) {
    Write-Host "  ASI Loader (dinput8/ver)  : OK" -ForegroundColor Green
} else {
    Write-Host "  ASI Loader (dinput8/ver)  : MISSING" -ForegroundColor Yellow
    Write-Host "    -> Copy dinput8.dll (bundled with ScriptHookV or Ultimate ASI Loader) into $GameDir."
}

try {
    Copy-Item -LiteralPath $resolvedSrc.Path -Destination $destAsi -Force
    Write-Host "[OK] Deployed: $destAsi" -ForegroundColor Green
} catch {
    Write-Host "[ERROR] Failed to copy .asi (try running PowerShell as Administrator): $($_.Exception.Message)" -ForegroundColor Red
    exit 1
}

Write-Host ""
Write-Host "Single-player offline launch checklist:" -ForegroundColor Cyan
Write-Host "  1. Disable BattlEye in Rockstar Games Launcher Settings."
Write-Host "  2. Launch GTA5_Enhanced.exe with -nobattleye argument (required by AntiCheatGuard)."
Write-Host "  3. Start SantosDesk.Daemon.exe before entering Story Mode."
Write-Host "  4. In Story Mode: sit on sofa + turn TV ON -> press [H] for HDMI 2 / PC -> press [E] or [F8] to boot."
Write-Host "  5. Optional dev overlay: press [F9] to open RT Inspector / Bypass RP Check / Lock & Save TV FBO."
