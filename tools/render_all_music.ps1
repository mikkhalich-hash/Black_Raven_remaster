#Requires -Version 5.1
<#
    Полный рендер саундтрека с определением длины:
      1) эталонное ядро снимает поток на 3 минуты;
      2) music_trim определяет, где трек кончается (или берёт всё);
      3) z80play рендерит WAV, ffmpeg жмёт в OGG.

    Адреса загрузки у треков разные: 0xEC77 (основные), 0xEA60 (интро),
    0x6270 (crow_k, crow_h).

    .\render_all_music.ps1 [-Frames 9000]
#>
param(
    [int]$Frames = 9000,      # 9000 кадров = 3 минуты при 50 Гц
    [switch]$KeepWav
)

$ErrorActionPreference = 'Continue'

$ws = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
$game = Join-Path $ws 'br_port\src\release\nedogame'
$out = Join-Path $ws 'port\assets\music'
$node = Join-Path $env:USERPROFILE '.dsh\dsh-runtimes\dsh-primary-runtime\dependencies\node\bin\node.exe'
$python = Join-Path $env:USERPROFILE '.dsh\dsh-runtimes\dsh-primary-runtime\dependencies\python\python.exe'
$ref = Join-Path $ws 'port\tools\z80ref.mjs'
$trim = Join-Path $ws 'port\tools\music_trim.py'
$play = Join-Path $ws 'port\tools\z80play.exe'
$log = Join-Path $out 'render_log.txt'

New-Item -ItemType Directory -Force $out | Out-Null

$tracks = @(
    @{ n='crow_3';   f='bobov\crow_3.mus';   l='EC77' },
    @{ n='crow_4';   f='bobov\crow_4.mus';   l='EC77' },
    @{ n='crow_5';   f='bobov\crow_5.mus';   l='EC77' },
    @{ n='crow_a2';  f='bobov\crow_a2.mus';  l='EC77' },
    @{ n='crow_b1';  f='bobov\crow_b1.mus';  l='EC77' },
    @{ n='crow_b2';  f='bobov\crow_b2.mus';  l='EC77' },
    @{ n='crow_h';   f='bobov\crow_h.mus';   l='6270' },
    @{ n='crow_k';   f='bobov\crow_k.mus';   l='6270' },
    @{ n='osen';     f='bobov\osen.mus';     l='EC77' },
    @{ n='x_txy';    f='bobov\x_txy.mus';    l='EC77' },
    @{ n='forgivme'; f='intro\forgivme.mus'; l='EA60' }
)

"start $(Get-Date -Format 'HH:mm:ss')  tracks=$($tracks.Count)  frames=$Frames" | Set-Content $log

foreach ($t in $tracks) {
    $src = Join-Path $game $t.f
    $raw = Join-Path $out "$($t.n).raw.json"
    $trimmed = Join-Path $out "$($t.n).writes.json"
    $wav = Join-Path $out "$($t.n).wav"
    $ogg = Join-Path $out "$($t.n).ogg"

    if (-not (Test-Path $src)) { "MISSING $($t.n)" | Add-Content $log; continue }

    $t0 = Get-Date
    & $node $ref --mus $src --load $t.l --frames $Frames --out $raw *> $null
    if (-not (Test-Path $raw)) { "FAIL-REF $($t.n)" | Add-Content $log; continue }

    $analysis = & $python $trim $raw $trimmed $Frames 2>&1
    $len = ($analysis | Select-String "длина").Line

    & $play --writes $trimmed --wav $wav *> $null
    if (-not (Test-Path $wav)) { "FAIL-WAV $($t.n)" | Add-Content $log; continue }

    & ffmpeg -y -loglevel error -i $wav -c:a libvorbis -q:a 5 $ogg
    $sec = [math]::Round(((Get-Date) - $t0).TotalSeconds, 1)
    $kb = if (Test-Path $ogg) { [math]::Round((Get-Item $ogg).Length / 1KB) } else { 0 }
    "OK $($t.n)  ${sec}s  ${kb}KB  $($len -replace '\s+',' ')" | Add-Content $log

    Remove-Item $raw, $trimmed -ErrorAction SilentlyContinue
    if (-not $KeepWav) { Remove-Item $wav -ErrorAction SilentlyContinue }
}

"done $(Get-Date -Format 'HH:mm:ss')" | Add-Content $log
