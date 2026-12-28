param(
    [string]$InstallDir = "$env:LOCALAPPDATA\lwcpp",
    [string]$SourceVideo = "",
    [int]$Fps = 30,
    [ValidateSet('clone','span','single')][string]$Mode = 'clone',
    [int]$Monitor = 0,
    [switch]$Launch,
    [string]$FfmpegPath = ''
)

$ErrorActionPreference = 'Stop'

$repoRoot = Split-Path -Parent $PSScriptRoot
$srcExe   = Join-Path $repoRoot 'build\lwcpp.exe'
$srcPack  = Join-Path $repoRoot 'build\wzpack.exe'
$srcRead  = Join-Path $repoRoot 'README.md'
$prep     = Join-Path $repoRoot 'tools\prepare_wallpaper.ps1'

if (-not (Test-Path -LiteralPath $srcExe)) {
    throw "build\lwcpp.exe not found. Run build.cmd first."
}
if (-not (Test-Path -LiteralPath $srcPack)) {
    throw "build\wzpack.exe not found. Run build.cmd first."
}

# Stop running instance gracefully before overwriting binaries
$existing = Get-Process -Name lwcpp -ErrorAction SilentlyContinue
if ($existing) {
    $installedExe = Join-Path $InstallDir 'lwcpp.exe'
    $exitExe = if (Test-Path -LiteralPath $installedExe) { $installedExe } else { $srcExe }
    Start-Process -FilePath $exitExe -ArgumentList '--exit' -Wait | Out-Null
    try {
        Wait-Process -Name lwcpp -Timeout 15 -ErrorAction Stop
    } catch {
        Get-Process -Name lwcpp -ErrorAction SilentlyContinue | Stop-Process -Force -ErrorAction SilentlyContinue
        Start-Sleep -Milliseconds 300
    }
}

New-Item -ItemType Directory -Force -Path $InstallDir | Out-Null
New-Item -ItemType Directory -Force -Path (Join-Path $InstallDir 'wallpapers') | Out-Null

$dstExe  = Join-Path $InstallDir 'lwcpp.exe'
$dstPack = Join-Path $InstallDir 'wzpack.exe'
Copy-Item -LiteralPath $srcExe -Destination $dstExe -Force
Copy-Item -LiteralPath $srcPack -Destination $dstPack -Force
if (Test-Path -LiteralPath $srcRead) {
    Copy-Item -LiteralPath $srcRead -Destination (Join-Path $InstallDir 'README.md') -Force
}

$installedVideo = ""
if ($SourceVideo) {
    if (-not (Test-Path -LiteralPath $SourceVideo)) {
        throw "Source video not found: $SourceVideo"
    }
    $ext = [System.IO.Path]::GetExtension($SourceVideo).ToLowerInvariant()
    $stem = [System.IO.Path]::GetFileNameWithoutExtension($SourceVideo)

    if ($ext -eq '.wzv') {
        $installedVideo = Join-Path $InstallDir "wallpapers\$stem.wzv"
        Copy-Item -LiteralPath $SourceVideo -Destination $installedVideo -Force
        Write-Output "Copied WZV wallpaper: $installedVideo"
    } else {
        Add-Type -AssemblyName System.Windows.Forms
        if ($Mode -eq 'span') {
            $bounds = [System.Windows.Forms.SystemInformation]::VirtualScreen
        } else {
            $bounds = [System.Windows.Forms.Screen]::PrimaryScreen.Bounds
        }
        $targetW = [int]([math]::Ceiling($bounds.Width / 4.0) * 4)
        $targetH = [int]([math]::Ceiling($bounds.Height / 4.0) * 4)

        $installedVideo = Join-Path $InstallDir "wallpapers\${stem}_${targetW}x${targetH}_${Fps}fps.wzv"

        if (-not $FfmpegPath) {
            $cmd = Get-Command ffmpeg -ErrorAction SilentlyContinue
            if ($cmd) {
                $FfmpegPath = $cmd.Source
            } elseif (Test-Path 'C:\tools\ffmpeg\ffmpeg-9.1-essentials_build\bin\ffmpeg.exe') {
                $FfmpegPath = 'C:\tools\ffmpeg\ffmpeg-9.1-essentials_build\bin\ffmpeg.exe'
            } else {
                throw "ffmpeg.exe not found. Pass -FfmpegPath or add ffmpeg to PATH."
            }
        }

        Write-Output "Converting $SourceVideo -> $installedVideo (${targetW}x${targetH} @ ${Fps} fps, BC1 WZV)..."
        & $prep -InputPath $SourceVideo -OutputPath $installedVideo -Width $targetW -Height $targetH -Fps $Fps -Mode raw-bc1 -FfmpegPath $FfmpegPath -WzpackPath $dstPack
        if (-not (Test-Path -LiteralPath $installedVideo)) {
            throw "Conversion did not produce expected file: $installedVideo"
        }
    }

    $iniPath = Join-Path $InstallDir 'config.ini'
    $iniContent = "[lwcpp]`r`nvideo=$installedVideo`r`nmode=$Mode`r`nmonitor=$Monitor`r`n"
    [System.IO.File]::WriteAllText($iniPath, $iniContent, [System.Text.Encoding]::Unicode)
    Write-Output "Wrote config: $iniPath"
}

# Create Start Menu shortcut
$startMenuDir = Join-Path $env:APPDATA 'Microsoft\Windows\Start Menu\Programs'
$shortcutPath = Join-Path $startMenuDir 'lw.cpp.lnk'
$wsh = New-Object -ComObject WScript.Shell
$lnk = $wsh.CreateShortcut($shortcutPath)
$lnk.TargetPath = $dstExe
$lnk.WorkingDirectory = $InstallDir
$lnk.Description = 'lw.cpp — Ultra-lightweight live wallpaper engine'
$lnk.Save()
Write-Output "Created Start Menu shortcut: $shortcutPath"

# Always enable auto-start on Windows logon
Set-ItemProperty -Path 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Run' -Name 'lwcpp' -Value "`"$dstExe`""
Write-Output "Enabled Start with Windows (HKCU\...\Run\lwcpp)"

Write-Output "Installed lw.cpp to $InstallDir"

if ($Launch) {
    Start-Process -FilePath $dstExe -WorkingDirectory $InstallDir
    Write-Output "Launched $dstExe"
}
