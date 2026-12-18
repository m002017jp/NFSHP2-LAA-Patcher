# NFSHP2 LAA Patcher 1.0.0.0 (PowerShell edition) -- the same as nfshp2-laa-patcher.exe, for anyone who prefers to read
# every line before running it.  Sets the Large Address Aware flag (0x0020) in nfshp2.exe's PE header: one byte, the low
# byte of FileHeader.Characteristics (offset 0x13E in v2.42: 0x0F -> 0x2F).  The 32-bit game then gets 4 GB of address
# space on 64-bit Windows instead of 2 GB.
#
#   Right-click > Run with PowerShell, in the game folder.  Or:
#   powershell -ExecutionPolicy Bypass -File laa-patcher.ps1 [-Path <nfshp2.exe>] [-InPlace | -Restore | -Check] [-Force]
#
#   (default)  write nfshp2_laa.exe next to nfshp2.exe; nfshp2.exe is not changed
#   -InPlace   change nfshp2.exe itself; the original is kept as nfshp2.exe.before-laa
#   -Restore   clear the flag again (undo -InPlace)
#   -Check     only tell what the file is
#   -Force     also patch a file this script does not recognise, or overwrite a different file
# Exit code: 0 done / nothing to do, 1 error, 2 refused.
param(
    [string] $Path,
    [switch] $InPlace,
    [switch] $Restore,
    [switch] $Check,
    [switch] $Force,
    [string] $Lang   # accepted for the same command line as the exe; messages are English
)
$ErrorActionPreference = 'Stop'

$known = @{
    'ff5e1c9ffb508722d61b745edfc77313' = @{ Laa = $false; SafeDisc = $false; Pair = '0e20282a66619b71abc8c20a9f8616b9'; What = 'nfshp2.exe v2.42 (without SafeDisc) -- the version the mods are made for' }
    '0e20282a66619b71abc8c20a9f8616b9' = @{ Laa = $true;  SafeDisc = $false; Pair = 'ff5e1c9ffb508722d61b745edfc77313'; What = 'nfshp2.exe v2.42 (without SafeDisc) with the LAA flag' }
    '1201704dd896e65ae11a823487cbbc23' = @{ Laa = $false; SafeDisc = $true;  Pair = $null; What = 'nfshp2.exe from the CD (SafeDisc)' }
}

function Md5([byte[]] $bytes) {
    $h = [Security.Cryptography.MD5]::Create()
    try { return (($h.ComputeHash($bytes) | ForEach-Object { $_.ToString('x2') }) -join '') } finally { $h.Dispose() }
}

# Offset of FileHeader.Characteristics, or 0 if this is not a 32-bit i386 executable.  Sets $script:safeDisc.
function CharacteristicsOffset([byte[]] $f) {
    $script:safeDisc = $false
    if ($f.Length -lt 0x200 -or $f[0] -ne 0x4D -or $f[1] -ne 0x5A) { return 0 }
    $pe = [BitConverter]::ToUInt32($f, 0x3C)
    if ($pe -lt 0x40 -or $pe + 24 + 0x60 -gt $f.Length) { return 0 }
    if ($f[$pe] -ne 0x50 -or $f[$pe + 1] -ne 0x45 -or $f[$pe + 2] -ne 0 -or $f[$pe + 3] -ne 0) { return 0 }
    $machine = [BitConverter]::ToUInt16($f, $pe + 4); $sections = [BitConverter]::ToUInt16($f, $pe + 6)
    $optSize = [BitConverter]::ToUInt16($f, $pe + 20); $chars = [BitConverter]::ToUInt16($f, $pe + 22)
    $magic = [BitConverter]::ToUInt16($f, $pe + 24)
    if ($machine -ne 0x14C -or $magic -ne 0x10B -or ($chars -band 0x0002) -eq 0 -or ($chars -band 0x2000) -ne 0) { return 0 }
    $table = $pe + 24 + $optSize
    if ($table + $sections * 40 -gt $f.Length) { return 0 }
    for ($i = 0; $i -lt $sections; $i++) {
        $name = [Text.Encoding]::ASCII.GetString($f, $table + $i * 40, 8).TrimEnd([char]0)
        if ($name -eq 'stxt774' -or $name -eq 'stxt371') { $script:safeDisc = $true }
    }
    return $pe + 22
}

# Write to a temporary file in the same folder, move it into place, read it back.  Returns $null or an error message.
function WriteReplace([string] $target, [byte[]] $bytes) {
    $temp = "$target.tmp-$PID"
    try {
        [IO.File]::WriteAllBytes($temp, $bytes)
        if (Test-Path -LiteralPath $target) { [IO.File]::Replace($temp, $target, [NullString]::Value) } else { [IO.File]::Move($temp, $target) }
    } catch {
        if (Test-Path -LiteralPath $temp) { Remove-Item -LiteralPath $temp -Force -ErrorAction SilentlyContinue }
        $m = $_.Exception.InnerException; if (-not $m) { $m = $_.Exception }
        $text = "Could not write $target ($($m.Message)). Nothing was changed."
        if ($m -is [UnauthorizedAccessException]) {
            $text += "`nWindows refused to write in this folder. If the game is under ""Program Files"", start PowerShell with ""Run as administrator""."
        } elseif ($m -is [IO.IOException]) { $text += "`nThe file is in use. Close the game and try again." }
        return $text
    }
    $back = [IO.File]::ReadAllBytes($target)
    if ((Md5 $back) -ne (Md5 $bytes)) { return "Check after writing FAILED for $target. Do not use it; delete it and report this." }
    return $null
}

function Main {
    'NFSHP2 LAA Patcher 1.0.0.0 (PowerShell) -- 4 GB address space for Need for Speed: Hot Pursuit 2 (PC)'
    if (-not $Path) {
        $beside = Join-Path $PSScriptRoot 'nfshp2.exe'
        $Path = if ((Test-Path -LiteralPath $beside) -or -not (Test-Path 'nfshp2.exe')) { $beside } else { (Resolve-Path 'nfshp2.exe').Path }
    }
    if (-not (Test-Path -LiteralPath $Path -PathType Leaf)) {
        "nfshp2.exe was not found: $Path`nPut this script in the game folder, or give -Path."
        return 1
    }
    $Path = (Resolve-Path -LiteralPath $Path).Path
    $file = [IO.File]::ReadAllBytes($Path)
    $md5 = Md5 $file
    "File:  $Path`n       $($file.Length) bytes, MD5 $md5"
    $k = $known[$md5]
    if ($k) { "Known: $($k.What)" }
    $at = CharacteristicsOffset $file
    if ($script:safeDisc -or ($k -and $k.SafeDisc)) {
        "This is the SafeDisc-protected CD version of nfshp2.exe. It is not patched: SafeDisc checks its own file, and it`ndoes not run on Windows 10/11 anyway. The mods need the v2.42 nfshp2.exe without SafeDisc. Nothing was changed."
        return 2
    }
    if ($at -eq 0) { 'This is not a 32-bit Windows program (or the file is damaged). Nothing was changed.'; return 2 }
    $laa = ($file[$at] -band 0x20) -ne 0
    if ($laa) { 'State: LAA flag is ON (4 GB address space).' } else { 'State: LAA flag is OFF (2 GB address space).' }
    if ($Check) { return 0 }
    if (-not $k -and -not $Force) {
        "This file is not one this program knows. It looks like a 32-bit Windows program, but it may be a different version`nor a modified exe. Nothing was changed. To patch it anyway, run again with -Force (a copy is written; keep a backup)."
        return 2
    }

    if ($Restore) {
        if (-not $laa) { 'The LAA flag is already off. Nothing to do.'; return 0 }
        $plain = [byte[]]$file.Clone(); $plain[$at] = $plain[$at] -band 0xDF
        $e = WriteReplace $Path $plain
        if ($e) { $e; return 1 }
        "Done: the LAA flag of $Path is off again (checked after writing)."
        return 0
    }

    $patched = [byte[]]$file.Clone(); $patched[$at] = $patched[$at] -bor 0x20
    if ($k -and -not $k.Laa -and (Md5 $patched) -ne $k.Pair) { "Check FAILED for $Path. Nothing was changed."; return 1 }
    if ($laa) { return 0 }

    if (-not $InPlace) {
        $target = Join-Path (Split-Path $Path) ([IO.Path]::GetFileNameWithoutExtension($Path) + '_laa.exe')
        if (Test-Path -LiteralPath $target) {
            if ((Md5 ([IO.File]::ReadAllBytes($target))) -eq (Md5 $patched)) {
                "$target is already there and is exactly the patched file. Nothing to do."
                "Start the game with $target from now on (make a shortcut to it if you use one)."
                return 0
            }
            if (-not $Force) { "$target is already there but is a different file. It was not overwritten.`nRun again with -Force to do it anyway."; return 2 }
        }
        $e = WriteReplace $target $patched
        if ($e) { $e; return 1 }
        "Done: wrote $target (LAA on, checked after writing). $(Split-Path -Leaf $Path) was not changed."
        "Start the game with $target from now on (make a shortcut to it if you use one)."
        return 0
    }

    # in place: can it be replaced at all (running game, protected folder)?
    try { $s = [IO.File]::Open($Path, 'Open', 'ReadWrite', 'Read'); $s.Close() } catch {
        $m = $_.Exception.InnerException; if (-not $m) { $m = $_.Exception }
        if ($m -is [UnauthorizedAccessException]) { "Could not write $Path. Windows refused to write in this folder. If the game is under ""Program Files"", start PowerShell with ""Run as administrator""." }
        else { "Could not write $Path. The file is in use. Close the game and try again." }
        return 1
    }
    $backup = "$Path.before-laa"
    if (Test-Path -LiteralPath $backup) {
        if ((Md5 ([IO.File]::ReadAllBytes($backup))) -ne $md5 -and -not $Force) {
            "$backup already exists and is not this file without the flag. It was not overwritten.`nRun again with -Force to do it anyway."
            return 2
        }
    }
    if (-not (Test-Path -LiteralPath $backup) -or (Md5 ([IO.File]::ReadAllBytes($backup))) -ne $md5) {
        $e = WriteReplace $backup $file
        if ($e) { $e; return 1 }
    }
    "Backup of the original: $backup"
    $e = WriteReplace $Path $patched
    if ($e) { $e; return 1 }
    "Done: $Path now has the LAA flag (checked after writing)."
    'Start the game as before.'
    return 0
}

$out = @(Main)
$code = $out[-1]
$out[0..($out.Count - 2)] | ForEach-Object { $_ }
exit $code
