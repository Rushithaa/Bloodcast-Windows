# Puts the icon and the version into a bloodcast.exe that `blood build` made, before it is signed or packed. Blood links no
# resources but its own.
param([string]$Exe = 'bloodcast.exe')
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
Add-Type -Namespace Bloodcast -Name Resources -MemberDefinition @'
[DllImport("kernel32", CharSet = CharSet.Unicode, SetLastError = true)] public static extern IntPtr BeginUpdateResourceW(string file, bool delete);
[DllImport("kernel32", CharSet = CharSet.Unicode, SetLastError = true)] public static extern bool UpdateResourceW(IntPtr file, IntPtr type, IntPtr name, ushort language, byte[] data, uint size);
[DllImport("kernel32", SetLastError = true)] public static extern bool EndUpdateResourceW(IntPtr file, bool discard);
'@

function Bytes([scriptblock]$write) {
    $m = New-Object System.IO.MemoryStream
    $w = New-Object System.IO.BinaryWriter $m
    & $write $w
    $w.Flush()
    return , $m.ToArray()
}
# A block of a version: three lengths, its name, its value and the blocks in it, each at a multiple of four.
function Block([string]$name, [byte[]]$value, [int]$count, [int]$isText, [byte[][]]$within = @()) {
    $head = [Text.Encoding]::Unicode.GetBytes("$name`0")
    $body = New-Object System.Collections.Generic.List[byte]
    $body.AddRange([byte[]](New-Object byte[] 6)); $body.AddRange([byte[]]$head)
    foreach ($part in (, $value) + $within) {
        if (-not $part) { continue }
        while ($body.Count % 4) { $body.Add(0) }
        $body.AddRange([byte[]]$part)
    }
    $all = $body.ToArray()
    [BitConverter]::GetBytes([uint16]$all.Length).CopyTo($all, 0)
    [BitConverter]::GetBytes([uint16]$count).CopyTo($all, 2)
    [BitConverter]::GetBytes([uint16]$isText).CopyTo($all, 4)
    return , $all
}
function Entry([string]$name, [string]$text) { return , (Block $name ([Text.Encoding]::Unicode.GetBytes("$text`0")) ($text.Length + 1) 1) }

$found = [regex]::Match((Get-Content -Raw "$root/package.blood"), 'version: "(\d+)\.(\d+)\.(\d+)"')
if (-not $found.Success) { throw 'package.blood has no version' }
$n = $found.Groups[1..3].Value | ForEach-Object { [int]$_ }
$version = $n -join '.'
$fixed = Bytes { param($w) foreach ($v in 0xFEEF04BDL, 0x10000L, ($n[0] * 65536 + $n[1]), ($n[2] * 65536), ($n[0] * 65536 + $n[1]), ($n[2] * 65536), 0x3FL, 0L, 0x40004L, 1L, 0L, 0L, 0L) { $w.Write([uint32]$v) } }
$entries = @((Entry 'FileDescription' 'Bloodcast'), (Entry 'FileVersion' $version), (Entry 'InternalName' 'bloodcast'), (Entry 'LegalCopyright' 'MIT License'), (Entry 'OriginalFilename' 'bloodcast.exe'), (Entry 'ProductName' 'Bloodcast'), (Entry 'ProductVersion' $version))
$strings = Block 'StringFileInfo' @() 0 1 @(, (Block '040904B0' @() 0 1 $entries))
$languages = Block 'VarFileInfo' @() 0 1 @(, (Block 'Translation' ([byte[]](9, 4, 0xB0, 4)) 4 0))
$about = Block 'VS_VERSION_INFO' $fixed 52 0 @($strings, $languages)

$sides = 16, 20, 24, 32, 40, 48, 64, 256
$pictures = foreach ($side in $sides) { , [System.IO.File]::ReadAllBytes("$root/assets/windows/icon-$side.png") }
$list = Bytes {
    param($w)
    foreach ($v in 0, 1, $sides.Count) { $w.Write([uint16]$v) }
    for ($i = 0; $i -lt $sides.Count; $i++) {
        foreach ($v in ($sides[$i] % 256), ($sides[$i] % 256), 0, 0) { $w.Write([byte]$v) }
        $w.Write([uint16]1); $w.Write([uint16]32); $w.Write([uint32]$pictures[$i].Length); $w.Write([uint16]($i + 1))
    }
}

$file = [Bloodcast.Resources]::BeginUpdateResourceW((Resolve-Path $Exe).Path, $false)
if ($file -eq [IntPtr]::Zero) { throw "$Exe can't be changed. Is it running?" }
$ok = $true
for ($i = 0; $i -lt $sides.Count; $i++) { $ok = $ok -and [Bloodcast.Resources]::UpdateResourceW($file, [IntPtr]3, [IntPtr]($i + 1), 1033, $pictures[$i], $pictures[$i].Length) }
$ok = $ok -and [Bloodcast.Resources]::UpdateResourceW($file, [IntPtr]14, [IntPtr]1, 1033, $list, $list.Length)
$ok = $ok -and [Bloodcast.Resources]::UpdateResourceW($file, [IntPtr]16, [IntPtr]1, 1033, $about, $about.Length)
if (-not [Bloodcast.Resources]::EndUpdateResourceW($file, -not $ok) -or -not $ok) { throw "The icon and the version did not go into $Exe" }
Write-Output "$Exe is Bloodcast $version"
