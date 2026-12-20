param(
    [string]$DaemonExe = "build\daemon\Debug\SantosDesk.Daemon.exe",
    [int]$Port = 28500,
    [int]$TimeoutSec = 10
)

$ErrorActionPreference = "Stop"

$script:passed = 0
$script:failed = 0

function Assert-True {
    param(
        [bool]$Condition,
        [string]$Name,
        [string]$Detail = ""
    )
    if ($Condition) {
        $script:passed++
        Write-Host "[PASS] $Name" -ForegroundColor Green
    } else {
        $script:failed++
        if ($Detail) {
            Write-Host "[FAIL] $Name :: $Detail" -ForegroundColor Red
        } else {
            Write-Host "[FAIL] $Name" -ForegroundColor Red
        }
    }
}

function Invoke-JsonRequest {
    param(
        [string]$Method,
        [string]$Url,
        [string]$Body = $null
    )
    $req = [System.Net.HttpWebRequest]::Create($Url)
    $req.Method = $Method
    $req.Timeout = $TimeoutSec * 1000
    $req.ReadWriteTimeout = $TimeoutSec * 1000
    if ($Method -ne "GET" -and $PSBoundParameters.ContainsKey("Body") -and $Body.Length -gt 0) {
        $bytes = [System.Text.Encoding]::UTF8.GetBytes($Body)
        $req.ContentType = "application/json; charset=utf-8"
        $req.ContentLength = $bytes.Length
        $reqStream = $req.GetRequestStream()
        $reqStream.Write($bytes, 0, $bytes.Length)
        $reqStream.Close()
    }
    try {
        $resp = [System.Net.HttpWebResponse]$req.GetResponse()
        $status = [int]$resp.StatusCode
        $reader = New-Object System.IO.StreamReader($resp.GetResponseStream(), [System.Text.Encoding]::UTF8)
        $text = $reader.ReadToEnd()
        $reader.Close()
        $resp.Close()
        return [pscustomobject]@{ Status = $status; Body = $text }
    } catch [System.Net.WebException] {
        $errResp = $_.Exception.Response
        if ($null -ne $errResp) {
            $status = [int]$errResp.StatusCode
            $reader = New-Object System.IO.StreamReader($errResp.GetResponseStream(), [System.Text.Encoding]::UTF8)
            $text = $reader.ReadToEnd()
            $reader.Close()
            $errResp.Close()
            return [pscustomobject]@{ Status = $status; Body = $text }
        }
        throw
    }
}

function Write-IpcFrame {
    param(
        [System.IO.Pipes.NamedPipeClientStream]$Pipe,
        [string]$Type,
        [long]$Seq,
        [hashtable]$Payload = @{}
    )
    $env = @{
        version = 1
        type    = $Type
        seq     = $Seq
        payload = $Payload
    }
    $json = $env | ConvertTo-Json -Depth 10 -Compress
    $bodyBytes = [System.Text.Encoding]::UTF8.GetBytes($json)
    $lenBytes = [System.BitConverter]::GetBytes([uint32]$bodyBytes.Length)
    $frame = New-Object byte[] ($lenBytes.Length + $bodyBytes.Length)
    [System.Array]::Copy($lenBytes, 0, $frame, 0, $lenBytes.Length)
    [System.Array]::Copy($bodyBytes, 0, $frame, $lenBytes.Length, $bodyBytes.Length)

    $task = $Pipe.WriteAsync($frame, 0, $frame.Length)
    if (-not $task.Wait($TimeoutSec * 1000)) {
        throw "IPC WriteAsync timed out for $Type"
    }
    $Pipe.Flush()
}

function Read-ExactBytes {
    param(
        [System.IO.Pipes.NamedPipeClientStream]$Pipe,
        [int]$Count,
        [int]$TimeoutMs
    )
    $buf = New-Object byte[] $Count
    $offset = 0
    $deadline = [DateTime]::UtcNow.AddMilliseconds($TimeoutMs)
    while ($offset -lt $Count) {
        $remaining = [int]($deadline - [DateTime]::UtcNow).TotalMilliseconds
        if ($remaining -le 0) {
            throw "IPC ReadExactBytes timed out (got $offset / $Count)"
        }
        $task = $Pipe.ReadAsync($buf, $offset, $Count - $offset)
        if (-not $task.Wait($remaining)) {
            throw "IPC ReadAsync timed out (got $offset / $Count)"
        }
        $n = $task.Result
        if ($n -le 0) {
            throw "IPC pipe closed unexpectedly"
        }
        $offset += $n
    }
    return $buf
}

function Read-IpcFrame {
    param(
        [System.IO.Pipes.NamedPipeClientStream]$Pipe,
        [int]$TimeoutMs = 3000
    )
    $lenBytes = Read-ExactBytes -Pipe $Pipe -Count 4 -TimeoutMs $TimeoutMs
    $len = [System.BitConverter]::ToUInt32($lenBytes, 0)
    if ($len -eq 0 -or $len -gt 65536) {
        throw "Invalid IPC frame length: $len"
    }
    $bodyBytes = Read-ExactBytes -Pipe $Pipe -Count ([int]$len) -TimeoutMs $TimeoutMs
    $json = [System.Text.Encoding]::UTF8.GetString($bodyBytes)
    return ($json | ConvertFrom-Json)
}

function Wait-IpcMessageType {
    param(
        [System.IO.Pipes.NamedPipeClientStream]$Pipe,
        [string]$ExpectedType,
        [int]$TimeoutMs = 3000
    )
    $deadline = [DateTime]::UtcNow.AddMilliseconds($TimeoutMs)
    while ($true) {
        $remaining = [int]($deadline - [DateTime]::UtcNow).TotalMilliseconds
        if ($remaining -le 0) {
            throw "Timed out waiting for IPC message '$ExpectedType'"
        }
        $msg = Read-IpcFrame -Pipe $Pipe -TimeoutMs $remaining
        if ($msg.type -eq $ExpectedType) {
            return $msg
        }
    }
}

$resolvedExe = Resolve-Path -LiteralPath $DaemonExe -ErrorAction SilentlyContinue
if (-not $resolvedExe) {
    Write-Host "[FAIL] Daemon executable not found: $DaemonExe" -ForegroundColor Red
    exit 1
}

$existing = Get-Process -Name "SantosDesk.Daemon" -ErrorAction SilentlyContinue
if ($existing) {
    Write-Host "[FAIL] Existing SantosDesk.Daemon process is already running (PID: $($existing.Id -join ',')). Stop it before running tests." -ForegroundColor Red
    exit 1
}

$baseUrl = "http://127.0.0.1:$Port"
$proc = $null
$pipe = $null
$originalConfig = $null
$configPath = Join-Path $env:LOCALAPPDATA "SantosDesk\config.json"
$hadConfigFile = Test-Path -LiteralPath $configPath
$rawConfigBackup = $null
if ($hadConfigFile) {
    $rawConfigBackup = [System.IO.File]::ReadAllText($configPath, [System.Text.Encoding]::UTF8)
}

try {
    $proc = Start-Process -FilePath $resolvedExe.Path -PassThru
    $ready = $false
    $waitDeadline = [DateTime]::UtcNow.AddSeconds($TimeoutSec)
    while ([DateTime]::UtcNow -lt $waitDeadline) {
        if ($proc.HasExited) {
            throw "Daemon exited prematurely with ExitCode=$($proc.ExitCode)"
        }
        try {
            $probe = Invoke-JsonRequest -Method "GET" -Url "$baseUrl/api/status"
            if ($probe.Status -eq 200) {
                $ready = $true
                break
            }
        } catch {
            Start-Sleep -Milliseconds 150
        }
    }
    Assert-True $ready "Daemon HTTP server ready on $baseUrl"

    # 1. Dashboard HTML
    $htmlResp = Invoke-JsonRequest -Method "GET" -Url "$baseUrl/"
    Assert-True ($htmlResp.Status -eq 200) "GET / returns HTTP 200" "Status=$($htmlResp.Status)"
    Assert-True ($htmlResp.Body -match "SantosDesk Control Panel") "GET / contains title"
    Assert-True ($htmlResp.Body -match "requireVirtualDisplay") "GET / contains requireVirtualDisplay toggle"
    Assert-True ($htmlResp.Body -match "coverTaskbar") "GET / contains coverTaskbar toggle"
    Assert-True ($htmlResp.Body -match "wallpaperPath") "GET / contains wallpaperPath control"

    # 2. Initial /api/status
    $statusResp = Invoke-JsonRequest -Method "GET" -Url "$baseUrl/api/status"
    $statusJson = $statusResp.Body | ConvertFrom-Json
    $originalConfig = $statusJson.config
    $vddInstalled = [bool]$statusJson.vddInstalled
    Assert-True ($null -ne $statusJson.config) "/api/status has config"
    Assert-True ($null -ne $statusJson.telemetry) "/api/status has telemetry"
    Assert-True ($null -ne $statusJson.PSObject.Properties["vddInstalled"]) "/api/status has vddInstalled"
    Assert-True ($null -ne $statusJson.PSObject.Properties["vddMounted"]) "/api/status has vddMounted"
    Assert-True ($statusJson.displays -is [System.Array] -or $null -ne $statusJson.displays) "/api/status has displays array"

    # 3. POST /api/config (including Phase 2 fields + clamping)
    $patch = @{
        rcasEnabled           = $false
        rcasSharpness         = 1.5
        hdrOutput             = $true
        vramTrimEnabled       = $false
        lockCursorOnFallback  = $true
        requireVirtualDisplay = $true
        coverTaskbar          = $false
        wallpaperPath         = "C:\nonexistent\test_wallpaper.png"
    } | ConvertTo-Json -Compress
    $cfgResp = Invoke-JsonRequest -Method "POST" -Url "$baseUrl/api/config" -Body $patch
    Assert-True ($cfgResp.Status -eq 200) "POST /api/config returns HTTP 200" "Status=$($cfgResp.Status)"

    $verifyStatus = (Invoke-JsonRequest -Method "GET" -Url "$baseUrl/api/status").Body | ConvertFrom-Json
    $vc = $verifyStatus.config
    Assert-True ($vc.rcasEnabled -eq $false) "Config rcasEnabled updated"
    Assert-True ([Math]::Abs([double]$vc.rcasSharpness - 1.0) -lt 0.001) "Config rcasSharpness clamped 1.5 -> 1.0" "Got=$($vc.rcasSharpness)"
    Assert-True ($vc.hdrOutput -eq $true) "Config hdrOutput updated"
    Assert-True ($vc.vramTrimEnabled -eq $false) "Config vramTrimEnabled updated"
    Assert-True ($vc.lockCursorOnFallback -eq $true) "Config lockCursorOnFallback updated"
    Assert-True ($vc.requireVirtualDisplay -eq $true) "Config requireVirtualDisplay updated"
    Assert-True ($vc.coverTaskbar -eq $false) "Config coverTaskbar updated"
    Assert-True ($vc.wallpaperPath -eq "C:\nonexistent\test_wallpaper.png") "Config wallpaperPath updated"

    # 4. Invalid config & missing action validation
    $badCfg = Invoke-JsonRequest -Method "POST" -Url "$baseUrl/api/config" -Body "{invalid-json"
    Assert-True ($badCfg.Status -eq 400) "POST /api/config invalid JSON returns 400" "Status=$($badCfg.Status)"

    $badAct = Invoke-JsonRequest -Method "POST" -Url "$baseUrl/api/action" -Body "{}"
    Assert-True ($badAct.Status -eq 400) "POST /api/action missing action returns 400" "Status=$($badAct.Status)"

    $refreshAct = Invoke-JsonRequest -Method "POST" -Url "$baseUrl/api/action" -Body '{"action":"refresh_displays"}'
    Assert-True ($refreshAct.Status -eq 200) "POST /api/action refresh_displays returns 200" "Status=$($refreshAct.Status)"

    # 5. Named Pipe IPC (OVERLAPPED asynchronous client)
    $pipe = New-Object System.IO.Pipes.NamedPipeClientStream(
        ".",
        "SantosDesk_IPC",
        [System.IO.Pipes.PipeDirection]::InOut,
        [System.IO.Pipes.PipeOptions]::Asynchronous
    )
    $pipe.Connect($TimeoutSec * 1000)
    Assert-True $pipe.IsConnected "Connected to \\.\pipe\SantosDesk_IPC"

    Write-IpcFrame -Pipe $pipe -Type "RegisterClient" -Seq 1 -Payload @{
        pid         = $PID
        processName = "test_daemon.ps1"
    }
    $regCfg = Wait-IpcMessageType -Pipe $pipe -ExpectedType "ConfigUpdated" -TimeoutMs 3000
    Assert-True ($null -ne $regCfg.payload.PSObject.Properties["requireVirtualDisplay"]) "RegisterClient pushed ConfigUpdated with requireVirtualDisplay"
    Assert-True ($null -ne $regCfg.payload.PSObject.Properties["coverTaskbar"]) "RegisterClient pushed ConfigUpdated with coverTaskbar"
    Assert-True ($null -ne $regCfg.payload.PSObject.Properties["wallpaperPath"]) "RegisterClient pushed ConfigUpdated with wallpaperPath"

    Write-IpcFrame -Pipe $pipe -Type "Heartbeat" -Seq 42 -Payload @{}
    $hb = Wait-IpcMessageType -Pipe $pipe -ExpectedType "Heartbeat" -TimeoutMs 3000
    Assert-True ([long]$hb.seq -eq 42 -and [long]$hb.payload.timestampMs -gt 0) "Heartbeat ack seq=42 with timestampMs"

    # Bidirectional HTTP -> IPC push (ensures no pipe deadlock)
    $livePatch = @{ rcasEnabled = $true; rcasSharpness = 0.55; requireVirtualDisplay = $false; coverTaskbar = $true; wallpaperPath = "" } | ConvertTo-Json -Compress
    $liveCfgResp = Invoke-JsonRequest -Method "POST" -Url "$baseUrl/api/config" -Body $livePatch
    Assert-True ($liveCfgResp.Status -eq 200) "Live POST /api/config succeeded while IPC connected"
    $pushedCfg = Wait-IpcMessageType -Pipe $pipe -ExpectedType "ConfigUpdated" -TimeoutMs 2500
    Assert-True ($pushedCfg.payload.rcasEnabled -eq $true -and $pushedCfg.payload.coverTaskbar -eq $true) "IPC received live ConfigUpdated push"

    $erResp = Invoke-JsonRequest -Method "POST" -Url "$baseUrl/api/action" -Body '{"action":"emergency_release"}'
    Assert-True ($erResp.Status -eq 200) "POST emergency_release succeeded"
    $erMsg = Wait-IpcMessageType -Pipe $pipe -ExpectedType "EmergencyRelease" -TimeoutMs 2500
    Assert-True ($erMsg.type -eq "EmergencyRelease") "IPC received EmergencyRelease push"

    $poResp = Invoke-JsonRequest -Method "POST" -Url "$baseUrl/api/action" -Body '{"action":"power_off"}'
    Assert-True ($poResp.Status -eq 200) "POST power_off succeeded"
    $poMsg = Wait-IpcMessageType -Pipe $pipe -ExpectedType "PowerOffRequested" -TimeoutMs 2500
    Assert-True ($poMsg.type -eq "PowerOffRequested") "IPC received PowerOffRequested push"

    # Client StateChanged -> HTTP /api/status
    Write-IpcFrame -Pipe $pipe -Type "StateChanged" -Seq 50 -Payload @{
        state             = "ACTIVE_PC"
        channel           = "HDMI_2_PC"
        fps               = 60.0
        captureMs         = 1.25
        isVirtualDisplay  = $false
        isFallbackDisplay = $true
        vramUsageMb       = 512.0
        vramBudgetMb      = 8192.0
    }
    Start-Sleep -Milliseconds 200
    $telStatus = (Invoke-JsonRequest -Method "GET" -Url "$baseUrl/api/status").Body | ConvertFrom-Json
    Assert-True ($telStatus.telemetry.state -eq "ACTIVE_PC") "StateChanged reflected in /api/status" "Got=$($telStatus.telemetry.state)"

    # MountDisplayRequest with requireVirtualDisplay = true
    Write-IpcFrame -Pipe $pipe -Type "MountDisplayRequest" -Seq 60 -Payload @{
        width                 = 1920
        height                = 1080
        refreshHz             = 60
        allowFallback         = $true
        requireVirtualDisplay = $true
    }
    $mountReqVirt = Wait-IpcMessageType -Pipe $pipe -ExpectedType "MountDisplayResponse" -TimeoutMs 5000
    if ($vddInstalled) {
        Assert-True ($mountReqVirt.payload.ok -eq $true -and $mountReqVirt.payload.isVirtual -eq $true) "MountDisplayRequest(requireVirtual=true) mounted virtual display" "Payload=$($mountReqVirt.payload | ConvertTo-Json -Compress)"
    } else {
        Assert-True ($mountReqVirt.payload.ok -eq $false -and -not [string]::IsNullOrWhiteSpace([string]$mountReqVirt.payload.error)) "MountDisplayRequest(requireVirtual=true) blocks physical fallback" "Payload=$($mountReqVirt.payload | ConvertTo-Json -Compress)"
    }

    # MountDisplayRequest with fallback allowed
    Write-IpcFrame -Pipe $pipe -Type "MountDisplayRequest" -Seq 61 -Payload @{
        width                 = 1920
        height                = 1080
        refreshHz             = 60
        allowFallback         = $true
        requireVirtualDisplay = $false
    }
    $mountFallback = Wait-IpcMessageType -Pipe $pipe -ExpectedType "MountDisplayResponse" -TimeoutMs 5000
    $dr = $mountFallback.payload.desktopRect
    Assert-True ($mountFallback.payload.ok -eq $true -and $dr.r -gt $dr.l -and $dr.b -gt $dr.t) "MountDisplayRequest(fallback allowed) returns valid desktopRect" "Payload=$($mountFallback.payload | ConvertTo-Json -Compress)"

    # UnmountDisplayRequest
    Write-IpcFrame -Pipe $pipe -Type "UnmountDisplayRequest" -Seq 62 -Payload @{ saveLayout = $false }
    $unmountResp = Wait-IpcMessageType -Pipe $pipe -ExpectedType "UnmountDisplayResponse" -TimeoutMs 3000
    Assert-True ($unmountResp.payload.ok -eq $true) "UnmountDisplayRequest returns ok=true"

    # Restore original config before quitting
    if ($null -ne $originalConfig) {
        $restoreBody = $originalConfig | ConvertTo-Json -Compress
        $null = Invoke-JsonRequest -Method "POST" -Url "$baseUrl/api/config" -Body $restoreBody
    }

    if ($null -ne $pipe) {
        $pipe.Dispose()
        $pipe = $null
    }

    # 6. Clean quit_daemon shutdown
    $quitResp = Invoke-JsonRequest -Method "POST" -Url "$baseUrl/api/action" -Body '{"action":"quit_daemon"}'
    Assert-True ($quitResp.Status -eq 200) "POST quit_daemon returns HTTP 200"
    $exited = $proc.WaitForExit(5000)
    Assert-True $exited "Daemon exited cleanly within 5s"
    if ($exited) {
        Assert-True ($proc.ExitCode -eq 0) "Daemon ExitCode is 0" "ExitCode=$($proc.ExitCode)"
    }
}
finally {
    if ($null -ne $pipe) {
        $pipe.Dispose()
    }
    if ($null -ne $proc -and -not $proc.HasExited) {
        try {
            $null = Invoke-JsonRequest -Method "POST" -Url "$baseUrl/api/action" -Body '{"action":"quit_daemon"}'
            if (-not $proc.WaitForExit(3000)) {
                $proc.Kill()
            }
        } catch {
            try { $proc.Kill() } catch {}
        }
    }
    if ($hadConfigFile -and $null -ne $rawConfigBackup) {
        [System.IO.File]::WriteAllText($configPath, $rawConfigBackup, [System.Text.Encoding]::UTF8)
    } elseif (-not $hadConfigFile -and (Test-Path -LiteralPath $configPath)) {
        Remove-Item -LiteralPath $configPath -Force -ErrorAction SilentlyContinue
    }
}

Write-Host ""
Write-Host "PASSED=$script:passed / FAILED=$script:failed"
if ($script:failed -gt 0) {
    exit 1
}
exit 0
