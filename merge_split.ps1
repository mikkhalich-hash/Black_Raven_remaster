param(
    [string]$TargetDir = ".",
    [string]$OutputDir = ".\merged_out"
)

$AllowedExt = @(".cpp", ".h", ".hpp", ".c", ".cc", ".json", ".txt", ".md", ".cmake", ".py")
$IgnoreDirs = @("build", ".git", ".vs", ".vscode", ".idea", "__pycache__", "node_modules", "out", "merged_out")

$RootPath = (Resolve-Path $TargetDir).Path
$OutRoot = [System.IO.Path]::GetFullPath($OutputDir)

if (-not (Test-Path $OutRoot)) {
    New-Item -ItemType Directory -Path $OutRoot | Out-Null
}

$Utf8NoBom = New-Object System.Text.UTF8Encoding($false)

function Write-Bundle {
    param(
        [System.IO.FileInfo[]]$FileList,
        [string]$DestFile
    )
    if (-not $FileList -or $FileList.Count -eq 0) { return }

    $Writer = New-Object System.IO.StreamWriter($DestFile, $false, $Utf8NoBom)
    try {
        foreach ($f in ($FileList | Sort-Object FullName)) {
            $Writer.WriteLine("=== FILE: $($f.FullName) ===")
            $content = [System.IO.File]::ReadAllText($f.FullName, [System.Text.Encoding]::UTF8)
            $Writer.Write($content)
            if (-not $content.EndsWith("`n")) {
                $Writer.WriteLine()
            }
        }
    }
    finally {
        $Writer.Close()
    }
    $name = [System.IO.Path]::GetFileName($DestFile)
    $cnt = $FileList.Count
    Write-Host "  -> $name (files: $cnt)" -ForegroundColor Cyan
}

# 1. Root files -> _root.txt
$RootFiles = @(Get-ChildItem -Path $RootPath -File | Where-Object {
    ($AllowedExt -contains $_.Extension.ToLower()) -or ($_.Name -eq "CMakeLists.txt")
})
Write-Bundle -FileList $RootFiles -DestFile (Join-Path $OutRoot "_root.txt")

# 2. Each first-level subfolder -> <folder>.txt
$SubDirs = Get-ChildItem -Path $RootPath -Directory | Where-Object {
    $IgnoreDirs -notcontains $_.Name
} | Sort-Object Name

foreach ($dir in $SubDirs) {
    $subRoot = $dir.FullName
    $SubFiles = @(Get-ChildItem -Path $subRoot -Recurse -File | Where-Object {
        $rel = $_.FullName.Substring($subRoot.Length).TrimStart('\', '/')
        $parts = $rel -split '[\\/]'
        if ($parts.Length -gt 1) {
            foreach ($p in $parts[0..($parts.Length - 2)]) {
                if ($IgnoreDirs -contains $p) { return $false }
            }
        }
        return ($AllowedExt -contains $_.Extension.ToLower()) -or ($_.Name -eq "CMakeLists.txt")
    })
    Write-Bundle -FileList $SubFiles -DestFile (Join-Path $OutRoot "$($dir.Name).txt")
}

Write-Host "Done! Output saved to: $OutRoot" -ForegroundColor Green
