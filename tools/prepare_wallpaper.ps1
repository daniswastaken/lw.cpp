param(
    [Parameter(Mandatory=$true)][string]$InputPath,
    [Parameter(Mandatory=$true)][string]$OutputPath,
    [int]$Width = 1366,
    [int]$Height = 768,
    [int]$Fps = 24,
    [ValidateSet('h264','raw-bc1')][string]$Mode = 'h264',
    [string]$FfmpegPath = 'ffmpeg',
    [string]$WzpackPath = '',
    [string]$Level = ''
)

$ErrorActionPreference = 'Stop'

if (-not (Test-Path -LiteralPath $InputPath)) {
    throw "Input file not found: $InputPath"
}

$outDir = Split-Path -Parent $OutputPath
if ($outDir -and -not (Test-Path -LiteralPath $outDir)) {
    New-Item -ItemType Directory -Force -Path $outDir | Out-Null
}

if ($Mode -eq 'h264') {
    # Ensure even dimensions for H.264 yuv420p
    $Width  = $Width  - ($Width  % 2)
    $Height = $Height - ($Height % 2)

    # Deviation from PRD's fixed level 3.1:
    # 1366x768 is 4128 macroblocks (exceeds Level 3.1 max 3600) and
    # 2732x768 is 8208 macroblocks (exceeds Level 4.0/4.1 limits for fps/bitrate).
    # Select the lowest standard H.264 level that legally fits the frame size.
    $mbW = [math]::Ceiling($Width / 16.0)
    $mbH = [math]::Ceiling($Height / 16.0)
    $mbs = [int]($mbW * $mbH)
    if ($Level) {
        $chosenLevel = $Level
    } elseif ($mbs -le 3600) {
        $chosenLevel = '3.1'
    } elseif ($mbs -le 8704) {
        $chosenLevel = '4.2'
    } else {
        $chosenLevel = '5.1'
    }

    $vf = "scale=${Width}:${Height}:force_original_aspect_ratio=increase:out_color_matrix=bt709:out_range=tv,crop=${Width}:${Height},fps=$Fps"
    $gop = $Fps * 2

    & $FfmpegPath -y -i $InputPath `
        -vf $vf `
        -an -sn -dn `
        -c:v libx264 -profile:v main -level $chosenLevel -pix_fmt yuv420p `
        -colorspace bt709 -color_primaries bt709 -color_trc bt709 `
        -bf 0 -refs 1 -g $gop `
        -crf 20 -preset slow -movflags +faststart `
        $OutputPath

    if ($LASTEXITCODE -ne 0) {
        throw "ffmpeg failed with exit code $LASTEXITCODE"
    }
    Write-Output "Encoded H.264 ($Width x $Height @ $Fps fps, level $chosenLevel, $mbs MBs): $OutputPath"
} else {
    if (-not $WzpackPath) {
        $WzpackPath = Join-Path $PSScriptRoot '..\build\wzpack.exe'
    }
    if (-not (Test-Path -LiteralPath $WzpackPath)) {
        throw "wzpack.exe not found: $WzpackPath"
    }

    # Round UP to a multiple of 4 for BC1 4x4 block alignment
    $Width  = [int]([math]::Ceiling($Width / 4.0) * 4)
    $Height = [int]([math]::Ceiling($Height / 4.0) * 4)

    $vf = "scale=${Width}:${Height}:force_original_aspect_ratio=increase,crop=${Width}:${Height},fps=$Fps,format=rgba"
    # PowerShell 5.1 corrupts binary stdin/stdout pipes, so run the pipe via cmd.exe
    $cmdLine = "`"$FfmpegPath`" -v error -i `"$InputPath`" -vf `"$vf`" -an -sn -dn -f rawvideo -pix_fmt rgba - | `"$WzpackPath`" --width $Width --height $Height --fps $Fps --out `"$OutputPath`""
    & cmd.exe /c $cmdLine

    if ($LASTEXITCODE -ne 0) {
        throw "raw-bc1 pipeline failed with exit code $LASTEXITCODE"
    }
    Write-Output "Packed BC1 WZV ($Width x $Height @ $Fps fps): $OutputPath"
}
