# Packs one mod folder into a .svmod file for OverRosa. The format is docs/svmod.md of SubVulpes.
# Usage: build_mod.ps1 -Folder official\mods\demo-map [-Out dist\packages]
# The folder needs mod.ini. Only the files of a game slot and mod.ini and urls.txt go into the package.
# The packer refuses code, links and a file outside the slots. The same folder gives the same bytes.
param([Parameter(Mandatory = $true)][string]$Folder, [string]$Out = '')
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$folder = (Get-Item -LiteralPath $Folder).FullName.TrimEnd('\')
$manifestPath = Join-Path $folder 'mod.ini'
if (-not (Test-Path -LiteralPath $manifestPath -PathType Leaf)) { throw "$folder has no mod.ini." }

# The values of mod.ini. A line is key=value. # and ; start a comment.
$values = @{}
foreach ($raw in Get-Content -LiteralPath $manifestPath -Encoding Ascii) {
    $line = $raw.Trim()
    if (-not $line -or $line.StartsWith('#') -or $line.StartsWith(';')) { continue }
    $at = $line.IndexOf('=')
    if ($at -lt 1) { continue }
    $key = $line.Substring(0, $at).Trim()
    if ($values.ContainsKey($key)) { throw "$manifestPath has $key twice." }
    $values[$key] = $line.Substring($at + 1).Trim()
}
foreach ($key in 'id', 'name', 'version', 'min_api') {
    if (-not $values.ContainsKey($key) -or -not $values[$key]) { throw "$manifestPath has no $key." }
}
$id = $values['id']
if ($id -notmatch '^[a-z0-9][a-z0-9._-]{0,47}$' -or $id.Contains('..')) { throw "$manifestPath has a bad id." }
if ($id -ne (Split-Path -Leaf $folder)) { throw "$folder must be named $id." }

# The slots of the host (asset_slots.c). A path outside them is left out.
$slots = @(
    @{ Folder = 'texture'; Ext = '.png' },
    @{ Folder = 'data/texture'; Ext = '.png' },
    @{ Folder = 'sound'; Ext = '.wav' },
    @{ Folder = 'model'; Ext = '.csm' },
    @{ Folder = 'data'; Ext = '.sbc'; Fixed = 'city.sbc' },
    @{ Folder = 'data/building'; Ext = '.sbb' },
    @{ Folder = 'data/block'; Ext = '.sbl' }
)
$code = @('.exe', '.dll', '.bat', '.cmd', '.ps1', '.psm1', '.py', '.js', '.lua', '.vbs', '.scr', '.com', '.msi',
    '.jar', '.zip', '.7z', '.rar', '.svmod', '.svplugin', '.lib', '.a', '.so', '.dylib', '.lnk', '.url', '.reg')
# The files of the Workshop, not of the game.
$workshop = @('icon.png')
$workshopFolders = @('screenshots')

function Test-Part([string]$part) {
    if ($part.Length -lt 1 -or $part.Length -gt 64) { return $false }
    if ($part -notmatch '^[A-Za-z0-9]') { return $false }
    return ($part -match '^[A-Za-z0-9][A-Za-z0-9._\- ]*$')
}

$files = New-Object System.Collections.Generic.List[object]
$skipped = New-Object System.Collections.Generic.List[string]
foreach ($item in Get-ChildItem -LiteralPath $folder -Recurse -Force -File) {
    if (($item.Attributes -band [IO.FileAttributes]::ReparsePoint) -ne 0) { throw "$($item.FullName) is a link." }
    $relative = $item.FullName.Substring($folder.Length).TrimStart('\', '/').Replace('\', '/')
    if ($relative -match '(^|/)\.') { continue }                      # .git, .gitkeep and the like
    if ($relative -match '(^|/)screenshots/') { continue }            # the pictures of the Workshop page
    if ($workshop -contains $relative) { continue }                   # the icon of the Workshop page
    $extension = [IO.Path]::GetExtension($relative).ToLowerInvariant()
    if ($code -contains $extension -or $relative -match '(^|/)scripts/') { throw "$relative is code. A mod holds data only." }
    $parts = $relative.Split('/')
    foreach ($part in $parts) { if (-not (Test-Part $part)) { throw "$relative has a part that the format refuses." } }
    if ($relative.Length -gt 512) { throw "$relative has a name over 512 bytes." }
    $keep = $false
    if ($relative -eq 'mod.ini' -or $relative -eq 'urls.txt') {
        $keep = $true
    } else {
        foreach ($slot in $slots) {
            if (-not $relative.StartsWith($slot.Folder + '/')) { continue }
            if ($extension -ne $slot.Ext) { continue }
            if ($slot.ContainsKey('Fixed')) {
                if ($relative -eq ($slot.Folder + '/' + $slot.Fixed)) { $keep = $true }
            } else {
                $keep = $true
            }
        }
    }
    if (-not $keep) { $skipped.Add($relative); continue }
    if ($item.Length -gt 16MB) { throw "$relative is above 16 MiB." }
    $files.Add([PSCustomObject]@{ Name = $relative; File = $item.FullName; Size = [int]$item.Length })
}
$content = @($files | Where-Object { $_.Name -ne 'mod.ini' -and $_.Name -ne 'urls.txt' })
if ($content.Count -eq 0) { throw "$folder has no file in a slot." }
if ($files.Count -gt 4096) { throw "$folder has more than 4096 files." }
$total = ($files | Measure-Object -Property Size -Sum).Sum
if ($total -gt 256MB) { throw "$folder is above 256 MiB." }
foreach ($name in $skipped) { Write-Warning "$name is not in a slot and is left out." }

$files.Sort([System.Comparison[object]] { param($a, $b) [string]::CompareOrdinal($a.Name, $b.Name) })
if ($Out) {
    $target = Join-Path $Out "$id-$($values['version']).svmod"
} else {
    $target = Join-Path (Join-Path $PSScriptRoot '..\dist\packages') "$id-$($values['version']).svmod"
}
$target = [IO.Path]::GetFullPath($target)
$null = New-Item -ItemType Directory -Force -Path (Split-Path -Parent $target)

# The table first, then the data, so that the file needs no second pass.
$table = New-Object System.IO.MemoryStream
$writer = New-Object System.IO.BinaryWriter($table)
$writer.Write([Text.Encoding]::ASCII.GetBytes('SVMD'))
$writer.Write([uint32]1)
$writer.Write([uint32]$files.Count)
$writer.Write([uint32]0)
foreach ($entry in $files) {
    $bytes = [IO.File]::ReadAllBytes($entry.File)
    if ($bytes.Length -ne $entry.Size) { throw "$($entry.Name) changed while the packer read it." }
    $sha = [Security.Cryptography.SHA256]::Create().ComputeHash($bytes)
    $name = [Text.Encoding]::UTF8.GetBytes($entry.Name)
    $writer.Write([uint32]$name.Length)
    $writer.Write($name)
    $writer.Write([uint32]$bytes.Length)
    $writer.Write($sha)
}

# The same bytes for the same folder: the file time stamp of a file is not in the package.
$stream = [IO.File]::Open($target, [IO.FileMode]::Create, [IO.FileAccess]::Write)
try {
    $table.WriteTo($stream)
    foreach ($entry in $files) {
        $bytes = [IO.File]::ReadAllBytes($entry.File)
        $stream.Write($bytes, 0, $bytes.Length)
    }
} finally {
    $stream.Dispose()
    $writer.Dispose()
    $table.Dispose()
}
Write-Output "OK: $target"
