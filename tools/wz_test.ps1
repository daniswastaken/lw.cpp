param(
    [Parameter(Mandatory=$true)][string]$ExePath,
    [Parameter(Mandatory=$true)][string]$VideoClone,
    [Parameter(Mandatory=$true)][string]$VideoSpan,
    [string]$ExtraArgs = '--tier 1',
    [string]$Label = 'tier1',
    [string]$OutDir = 'X:\lw.cpp\scratch',
    [string]$BenchDir = 'X:\lw.cpp\docs\bench',
    [switch]$SkipLongBench
)

$ErrorActionPreference = 'Stop'
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
New-Item -ItemType Directory -Force -Path $BenchDir | Out-Null

Add-Type -AssemblyName System.Drawing
Add-Type -TypeDefinition @"
using System;
using System.Runtime.InteropServices;
using System.Text;

public static class WzWin32 {
    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    public static extern IntPtr FindWindow(string lpClassName, string lpWindowName);

    [DllImport("user32.dll")]
    public static extern bool PostMessage(IntPtr hWnd, uint Msg, IntPtr wParam, IntPtr lParam);

    [DllImport("user32.dll")]
    public static extern bool MoveWindow(IntPtr hWnd, int X, int Y, int nWidth, int nHeight, bool bRepaint);

    [DllImport("user32.dll")]
    public static extern bool ShowWindow(IntPtr hWnd, int nCmdShow);

    [StructLayout(LayoutKind.Sequential)]
    public struct POINT { public int X; public int Y; }

    [DllImport("user32.dll")]
    public static extern IntPtr WindowFromPoint(POINT pt);

    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    public static extern int GetClassName(IntPtr hWnd, StringBuilder lpClassName, int nMaxCount);

    public static string GetClassAtPoint(int x, int y) {
        POINT p; p.X = x; p.Y = y;
        IntPtr h = WindowFromPoint(p);
        StringBuilder sb = new StringBuilder(128);
        GetClassName(h, sb, sb.Capacity);
        return sb.ToString();
    }
}
"@

function Capture-VirtualScreen([string]$Path) {
    $bmp = New-Object System.Drawing.Bitmap(2732, 768)
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.CopyFromScreen(-1366, 0, 0, 0, $bmp.Size)
    $g.Dispose()
    $bmp.Save($Path, [System.Drawing.Imaging.ImageFormat]::Png)
    $bmp.Dispose()
}

function Assert-NoLwCpp {
    $deadline = (Get-Date).AddSeconds(10)
    while ((Get-Date) -lt $deadline) {
        if (-not (Get-Process -Name lwcpp -ErrorAction SilentlyContinue)) {
            return
        }
        Start-Sleep -Milliseconds 200
    }
    $procs = Get-Process -Name lwcpp -ErrorAction SilentlyContinue
    if ($procs) {
        throw "lwcpp process still running: $(($procs | ForEach-Object Id) -join ',')"
    }
}

function Stop-LwCpp {
    $procs = Get-Process -Name lwcpp -ErrorAction SilentlyContinue
    if (-not $procs) { return }
    $sw = [System.Diagnostics.Stopwatch]::StartNew()
    $ep = Start-Process -FilePath $ExePath -ArgumentList '--exit' -WorkingDirectory 'X:\lw.cpp' -Wait -PassThru
    $waited = $false
    try {
        Wait-Process -Name lwcpp -Timeout 20 -ErrorAction Stop
        $waited = $true
    } catch {
        $still = Get-Process -Name lwcpp -ErrorAction SilentlyContinue
        if ($still) {
            Write-Output "EXIT_TIMEOUT (exit-cmd rc=$($ep.ExitCode), elapsed=$([math]::Round($sw.Elapsed.TotalSeconds,2))s); forcing Stop-Process"
            $still | Stop-Process -Force -ErrorAction SilentlyContinue
            Start-Sleep -Milliseconds 300
        }
    }
    $sw.Stop()
    if ($waited) {
        Write-Output "Stop-LwCpp exited cleanly in $([math]::Round($sw.Elapsed.TotalSeconds,2))s"
    }
}

function Start-LwCppInteractive([string]$ArgLine, [string]$Tag) {
    Assert-NoLwCpp
    $p = Start-Process -FilePath $ExePath -ArgumentList $ArgLine -WorkingDirectory 'X:\lw.cpp' -PassThru
    Start-Sleep -Seconds 3
    if ($p.HasExited) {
        throw "EARLY_EXIT tag=$Tag code=$($p.ExitCode)"
    }
    return $p
}

$origWallpaper = (Get-ItemProperty 'HKCU:\Control Panel\Desktop').WallPaper
Write-Output "[$Label] Original wallpaper: $origWallpaper"

$shell = New-Object -ComObject Shell.Application
$shell.MinimizeAll()
Start-Sleep -Milliseconds 600

try {
    # 1. Clone test + WindowFromPoint check
    Write-Output "=== [$Label] Test 1: Clone mode ==="
    $p1 = Start-LwCppInteractive "--video `"$VideoClone`" --mode clone $ExtraArgs" 'clone'
    Capture-VirtualScreen (Join-Path $OutDir "${Label}_01_clone.png")
    $c0 = [WzWin32]::GetClassAtPoint(683, 384)
    $c1 = [WzWin32]::GetClassAtPoint(-683, 384)
    Write-Output "WindowFromPoint M0(683,384)=$c0  M1(-683,384)=$c1 (pid=$($p1.Id))"
    Stop-LwCpp

    # 2. Span test
    Write-Output "=== [$Label] Test 2: Span mode ==="
    $p2 = Start-LwCppInteractive "--video `"$VideoSpan`" --mode span $ExtraArgs" 'span'
    Capture-VirtualScreen (Join-Path $OutDir "${Label}_02_span.png")
    Write-Output "Span running (pid=$($p2.Id))"
    Stop-LwCpp

    # 3. Single monitor 1 test
    Write-Output "=== [$Label] Test 3: Single monitor 1 ==="
    $p3 = Start-LwCppInteractive "--video `"$VideoClone`" --mode single --monitor 1 $ExtraArgs" 'single_m1'
    Capture-VirtualScreen (Join-Path $OutDir "${Label}_03_single_m1.png")
    Write-Output "Single M1 running (pid=$($p3.Id))"
    Stop-LwCpp

    # 4. Partial occlusion (notepad maximized on M1)
    Write-Output "=== [$Label] Test 4: Partial occlusion ==="
    Assert-NoLwCpp
    $np1 = Start-Process -FilePath 'notepad.exe' -PassThru
    Start-Sleep -Milliseconds 800
    [WzWin32]::MoveWindow($np1.MainWindowHandle, -1300, 50, 600, 400, $true) | Out-Null
    [WzWin32]::ShowWindow($np1.MainWindowHandle, 3) | Out-Null
    Start-Sleep -Milliseconds 500
    $partialCsv = Join-Path $OutDir "${Label}_partial_occ.csv"
    $pp = Start-Process -FilePath $ExePath -ArgumentList "--video `"$VideoClone`" --mode clone $ExtraArgs --bench 6 --bench-out `"$partialCsv`"" -WorkingDirectory 'X:\lw.cpp' -Wait -PassThru
    Write-Output "Partial occlusion ExitCode=$($pp.ExitCode)"
    if (Test-Path $partialCsv) {
        Write-Output (Get-Content $partialCsv | Out-String)
    } else {
        throw "Missing partial occlusion CSV: $partialCsv"
    }

    # 5. Full occlusion (notepad maximized on both monitors)
    Write-Output "=== [$Label] Test 5: Full occlusion ==="
    Assert-NoLwCpp
    $np0 = Start-Process -FilePath 'notepad.exe' -PassThru
    Start-Sleep -Milliseconds 800
    [WzWin32]::MoveWindow($np0.MainWindowHandle, 50, 50, 600, 400, $true) | Out-Null
    [WzWin32]::ShowWindow($np0.MainWindowHandle, 3) | Out-Null
    Start-Sleep -Milliseconds 500
    $occSec = if ($SkipLongBench) { 10 } else { 60 }
    $occCsv = Join-Path $BenchDir "${Label}_occluded.csv"
    $po = Start-Process -FilePath $ExePath -ArgumentList "--video `"$VideoClone`" --mode clone $ExtraArgs --bench $occSec --bench-out `"$occCsv`"" -WorkingDirectory 'X:\lw.cpp' -Wait -PassThru
    Write-Output "Full occlusion ExitCode=$($po.ExitCode)"
    if (Test-Path "$occCsv.summary.txt") {
        Write-Output (Get-Content "$occCsv.summary.txt" | Out-String)
    } else {
        throw "Missing full occlusion summary: $occCsv.summary.txt"
    }

    if (-not $np0.HasExited) { $np0.CloseMainWindow() | Out-Null }
    if (-not $np1.HasExited) { $np1.CloseMainWindow() | Out-Null }
    Start-Sleep -Milliseconds 600

    # 6. Hot-plug WM_DISPLAYCHANGE stress/leak test
    Write-Output "=== [$Label] Test 6: Hot-plug WM_DISPLAYCHANGE leak test ==="
    Assert-NoLwCpp
    $shell.MinimizeAll()
    Start-Sleep -Milliseconds 500
    $hpCsv = Join-Path $OutDir "${Label}_hotplug_leak.csv"
    $hpProc = Start-Process -FilePath $ExePath -ArgumentList "--video `"$VideoClone`" --mode clone $ExtraArgs --bench 120 --bench-out `"$hpCsv`"" -WorkingDirectory 'X:\lw.cpp' -PassThru
    Start-Sleep -Seconds 10
    if ($hpProc.HasExited) {
        throw "EARLY_EXIT tag=hotplug code=$($hpProc.ExitCode)"
    }
    $wmHwnd = [WzWin32]::FindWindow('LwCppMain', $null)
    for ($i = 0; $i -lt 40; $i++) {
        if ($hpProc.HasExited) { break }
        [WzWin32]::PostMessage($wmHwnd, 0x007E, [IntPtr]32, [IntPtr]((768 -shl 16) -bor 1366)) | Out-Null
        Start-Sleep -Seconds 2
    }
    Start-Sleep -Seconds 2
    if (-not $hpProc.HasExited) {
        Capture-VirtualScreen (Join-Path $OutDir "${Label}_06_after_hotplug.png")
    }
    $hpProc.WaitForExit()
    Write-Output "Hot-plug ExitCode=$($hpProc.ExitCode)"
    $rows = Import-Csv $hpCsv
    $t10 = [double](($rows | Where-Object { [int]$_.t_s -eq 10 }).private_mb)
    $tEnd = [double](($rows | Select-Object -Last 1).private_mb)
    $delta = [math]::Round($tEnd - $t10, 3)
    Write-Output "Hot-plug PrivateUsage: t=10s=$t10 MB  end=$tEnd MB  delta=$delta MB"

    # 7. Wallpaper restore check
    Write-Output "=== [$Label] Test 7: Wallpaper restore ==="
    Start-Sleep -Milliseconds 800
    Capture-VirtualScreen (Join-Path $OutDir "${Label}_07_restored.png")
    $afterWallpaper = (Get-ItemProperty 'HKCU:\Control Panel\Desktop').WallPaper
    Write-Output "After exit wallpaper: $afterWallpaper (match=$($origWallpaper -eq $afterWallpaper))"
} finally {
    Stop-LwCpp
    $shell.UndoMinimizeAll()
}
