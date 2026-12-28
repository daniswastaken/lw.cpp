param(
    [string]$InstallDir = "$env:LOCALAPPDATA\lwcpp"
)

$ErrorActionPreference = 'Stop'

# Stop running instance gracefully
$existing = Get-Process -Name lwcpp -ErrorAction SilentlyContinue
if ($existing) {
    $exe = Join-Path $InstallDir 'lwcpp.exe'
    if (Test-Path -LiteralPath $exe) {
        Start-Process -FilePath $exe -ArgumentList '--exit' -Wait | Out-Null
    }
    try {
        Wait-Process -Name lwcpp -Timeout 15 -ErrorAction Stop
    } catch {
        Get-Process -Name lwcpp -ErrorAction SilentlyContinue | Stop-Process -Force -ErrorAction SilentlyContinue
        Start-Sleep -Milliseconds 300
    }
}

# Remove Run key and Uninstall entry
Remove-ItemProperty -Path 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Run' -Name 'lwcpp' -ErrorAction SilentlyContinue
Remove-Item -Path 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\lwcpp' -Recurse -Force -ErrorAction SilentlyContinue

# Remove Start Menu shortcut
$shortcutPath = Join-Path $env:APPDATA 'Microsoft\Windows\Start Menu\Programs\lw.cpp.lnk'
if (Test-Path -LiteralPath $shortcutPath) {
    Remove-Item -LiteralPath $shortcutPath -Force
}

# Remove install directory
if (Test-Path -LiteralPath $InstallDir) {
    Remove-Item -LiteralPath $InstallDir -Recurse -Force
}

Write-Output "Uninstalled lw.cpp from $InstallDir"
