param(
    [string]$TargetDir = ".",
    [string]$OutputDir = ".\merged_out",
    [int]$MaxChunkBytes = 512000  # 500 КБ
)

$ErrorActionPreference = "Stop"

# Расширения файлов, которые включаем в сборку
$IncludeExt = @(
    ".cpp", ".c", ".cc", ".cxx",
    ".h", ".hpp", ".hh", ".hxx",
    ".json", ".cmake", ".txt", ".md",
    ".py", ".ps1", ".bat", ".sh", ".glsl", ".vert", ".frag"
)

# Папки, которые игнорируем
$ExcludeDirs = @(
    ".git", ".vs", ".vscode", ".idea",
    "build", "cmake-build-debug", "cmake-build-release",
    "out", "bin", "obj", "merged_out", "third_party", "external"
)

$TargetPath = (Resolve-Path $TargetDir).Path
if (-not (Test-Path $OutputDir)) {
    New-Item -ItemType Directory -Path $OutputDir | Out-Null
}
$OutputPath = (Resolve-Path $OutputDir).Path

# Очищаем старые тома перед новой генерацией
Get-ChildItem -Path $OutputPath -Filter "part_*.txt" -File | Remove-Item -Force

# Собираем список файлов
$Files = Get-ChildItem -Path $TargetPath -Recurse -File | Where-Object {
    $full = $_.FullName
    if ($full.StartsWith($OutputPath, [System.StringComparison]::OrdinalIgnoreCase)) { return $false }

    $rel = $full.Substring($TargetPath.Length).TrimStart('\', '/')
    $parts = $rel -split '[\\/]'
    foreach ($dir in $ExcludeDirs) {
        if ($parts -contains $dir) { return $false }
    }

    return $IncludeExt -contains $_.Extension.ToLowerInvariant()
} | Sort-Object FullName

$utf8NoBom = New-Object System.Text.UTF8Encoding($false)
$partIndex = 1
$currentBytes = 0
$sb = New-Object System.Text.StringBuilder

function Flush-Part {
    param([int]$Index, [System.Text.StringBuilder]$Builder, [string]$OutDir, [System.Text.Encoding]$Enc)
    if ($Builder.Length -eq 0) { return }
    $fileName = Join-Path $OutDir ("part_{0:D3}.txt" -f $Index)
    [System.IO.File]::WriteAllText($fileName, $Builder.ToString(), $Enc)
    $sizeKb = [Math]::Round((Get-Item $fileName).Length / 1024, 1)
    Write-Host ("Создан: {0} ({1} КБ)" -f (Split-Path $fileName -Leaf), $sizeKb)
    $Builder.Clear() | Out-Null
}

foreach ($file in $Files) {
    $relPath = $file.FullName.Substring($TargetPath.Length).TrimStart('\', '/')
    $content = [System.IO.File]::ReadAllText($file.FullName)

    $block = "`r`n================================================================================`r`n" +
             "FILE: $relPath`r`n" +
             "================================================================================`r`n" +
             $content + "`r`n"

    $blockBytes = $utf8NoBom.GetByteCount($block)

    # Если текущий том не пустой и добавление файла превысит лимит — сохраняем том
    if ($currentBytes -gt 0 -and ($currentBytes + $blockBytes) -gt $MaxChunkBytes) {
        Flush-Part -Index $partIndex -Builder $sb -OutDir $OutputPath -Enc $utf8NoBom
        $partIndex++
        $currentBytes = 0
    }

    $sb.Append($block) | Out-Null
    $currentBytes += $blockBytes
}

Flush-Part -Index $partIndex -Builder $sb -OutDir $OutputPath -Enc $utf8NoBom
Write-Host "Готово. Всего файлов обработано: $($Files.Count)"
