# Offline tests of nfshp2-laa-patcher.exe (and laa-patcher.ps1 with -Script).  Reads the retail exes, writes only into $Work.
#   powershell -ExecutionPolicy Bypass -File compat\laa-patcher\tests\run_tests.ps1 [-Work <empty dir>] [-Script]
# Control: the patched copy must equal D:\...\nfshp2_laa.exe, which was made by hand on 2026-09-28 (md5 0e20282a...).
param(
    [string] $Work = (Join-Path $env:TEMP 'laa-patcher-tests'),
    [string] $Unpacked = 'D:\Games\Need For Speed Hot Pursuit 2\nfshp2.exe',          # v2.42 without SafeDisc
    [string] $HandMade = 'D:\Games\Need For Speed Hot Pursuit 2\nfshp2_laa.exe',      # the control
    [string] $SafeDisc = 'E:\Games\Need For Speed Hot Pursuit 2\NFSHP2.exe',          # CD build, read only
    [switch] $Script                                                                  # test laa-patcher.ps1 instead of the exe
)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$exe = Join-Path $root 'bin\Win32\Release\nfshp2-laa-patcher.exe'
$ps1 = Join-Path $root 'laa-patcher.ps1'
$plain = 'ff5e1c9ffb508722d61b745edfc77313'
$laa = '0e20282a66619b71abc8c20a9f8616b9'
$fail = 0; $pass = 0

function Md5($p) { (Get-FileHash $p -Algorithm MD5).Hash.ToLower() }
function Patcher {
    if ($Script) {
        $a = @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', $ps1) + ($args | ForEach-Object {
            switch ($_) { '--in-place' { '-InPlace' } '--restore' { '-Restore' } '--check' { '-Check' } '--force' { '-Force' } '--yes' { } '--lang' { '-Lang' } default { $_ } } })
        $out = & powershell.exe @a 2>&1 | Out-String
    } else {
        $out = & $exe --yes --lang en @args 2>&1 | Out-String
    }
    return [pscustomobject]@{ Code = $LASTEXITCODE; Text = $out }
}
function Check($name, [bool] $ok, $detail = '') {
    if ($ok) { $script:pass++; "PASS  $name" } else { $script:fail++; "FAIL  $name  $detail" }
}
function Fresh($name) {
    $d = Join-Path $Work $name
    if (Test-Path $d) { Remove-Item $d -Recurse -Force }
    New-Item -ItemType Directory $d | Out-Null
    return $d
}

if (-not $Script -and -not (Test-Path $exe)) { throw "build first: $exe" }
New-Item -ItemType Directory -Force $Work | Out-Null
Check 'control: the unpacked exe is v2.42' ((Md5 $Unpacked) -eq $plain)
Check 'control: the hand-made LAA copy' ((Md5 $HandMade) -eq $laa)

# 1  check mode on the retail exe itself (read only)
$before = Md5 $Unpacked
$r = Patcher --check $Unpacked
Check '1 --check reports OFF, changes nothing' ($r.Code -eq 0 -and $r.Text -match 'flag is OFF' -and (Md5 $Unpacked) -eq $before) $r.Text

# 2  copy mode
$d = Fresh 'copy'; Copy-Item $Unpacked "$d\nfshp2.exe"
$r = Patcher "$d\nfshp2.exe"
Check '2 copy: exit 0' ($r.Code -eq 0) $r.Text
Check '2 copy: nfshp2_laa.exe = the hand-made control' ((Test-Path "$d\nfshp2_laa.exe") -and (Md5 "$d\nfshp2_laa.exe") -eq $laa)
Check '2 copy: nfshp2.exe untouched' ((Md5 "$d\nfshp2.exe") -eq $plain)
Check '2 copy: exactly one byte differs, at 0x13E' ((& {
    $a = [IO.File]::ReadAllBytes("$d\nfshp2.exe"); $b = [IO.File]::ReadAllBytes("$d\nfshp2_laa.exe")
    $diff = @(for ($i = 0; $i -lt $a.Length; $i++) { if ($a[$i] -ne $b[$i]) { $i } })
    $diff.Count -eq 1 -and $diff[0] -eq 0x13E -and $a[0x13E] -eq 0x0F -and $b[0x13E] -eq 0x2F }))
Check '2 copy: no temporary file left' (@(Get-ChildItem $d -Filter '*.tmp-*').Count -eq 0)

# 3  copy again: identical target already there
$r = Patcher "$d\nfshp2.exe"
Check '3 copy again: exit 0, already there' ($r.Code -eq 0 -and $r.Text -match 'already there and is exactly') $r.Text

# 4  a different nfshp2_laa.exe is there
Set-Content "$d\nfshp2_laa.exe" 'not the game' -Encoding ascii
$r = Patcher "$d\nfshp2.exe"
Check '4 different target: refused (exit 2), left alone' ($r.Code -eq 2 -and (Get-Content "$d\nfshp2_laa.exe") -eq 'not the game') $r.Text
$r = Patcher --force "$d\nfshp2.exe"
Check '4 different target + --force: replaced' ($r.Code -eq 0 -and (Md5 "$d\nfshp2_laa.exe") -eq $laa) $r.Text

# 5  dropping the LAA copy itself
$r = Patcher "$d\nfshp2_laa.exe"
Check '5 the LAA copy: reports ON, writes nothing' ($r.Code -eq 0 -and $r.Text -match 'flag is ON' -and -not (Test-Path "$d\nfshp2_laa_laa.exe")) $r.Text

# 6  in place, again, restore
$d = Fresh 'inplace'; Copy-Item $Unpacked "$d\nfshp2.exe"
$r = Patcher --in-place "$d\nfshp2.exe"
Check '6 in place: exe = control' ($r.Code -eq 0 -and (Md5 "$d\nfshp2.exe") -eq $laa) $r.Text
Check '6 in place: backup = original' ((Md5 "$d\nfshp2.exe.before-laa") -eq $plain)
$r = Patcher --in-place "$d\nfshp2.exe"
Check '6 in place again: nothing to do' ($r.Code -eq 0 -and $r.Text -match 'flag is ON' -and (Md5 "$d\nfshp2.exe") -eq $laa) $r.Text
$r = Patcher --restore "$d\nfshp2.exe"
Check '6 restore: exe = original again' ($r.Code -eq 0 -and (Md5 "$d\nfshp2.exe") -eq $plain) $r.Text
$r = Patcher --restore "$d\nfshp2.exe"
Check '6 restore again: nothing to do' ($r.Code -eq 0 -and $r.Text -match 'already off') $r.Text
Set-Content "$d\nfshp2.exe.before-laa" 'other' -Encoding ascii
$r = Patcher --in-place "$d\nfshp2.exe"
Check '6 in place with a foreign backup: refused, exe untouched' ($r.Code -eq 2 -and (Md5 "$d\nfshp2.exe") -eq $plain) $r.Text

# 7  SafeDisc CD build
if (Test-Path $SafeDisc) {
    $d = Fresh 'safedisc'; Copy-Item $SafeDisc "$d\nfshp2.exe"
    foreach ($o in @(@(), @('--force'), @('--in-place', '--force'))) {
        $r = Patcher @o "$d\nfshp2.exe"
        Check "7 SafeDisc $($o -join ' '): refused, nothing written" ($r.Code -eq 2 -and $r.Text -match 'SafeDisc' -and @(Get-ChildItem $d).Count -eq 1 -and (Md5 "$d\nfshp2.exe") -eq '1201704dd896e65ae11a823487cbbc23') $r.Text
    }
} else { 'SKIP  7 SafeDisc (no CD exe here)' }

# 8  an exe it does not know (one byte changed far from the header)
$d = Fresh 'unknown'; $b = [IO.File]::ReadAllBytes($Unpacked); $b[0x200000] = $b[0x200000] -bxor 1; [IO.File]::WriteAllBytes("$d\nfshp2.exe", $b)
$r = Patcher "$d\nfshp2.exe"
Check '8 unknown: refused (exit 2), nothing written' ($r.Code -eq 2 -and $r.Text -match 'not one this program knows' -and -not (Test-Path "$d\nfshp2_laa.exe")) $r.Text
$r = Patcher --force "$d\nfshp2.exe"
Check '8 unknown + --force: copy with the flag' ($r.Code -eq 0 -and ([IO.File]::ReadAllBytes("$d\nfshp2_laa.exe"))[0x13E] -eq 0x2F) $r.Text
$r = Patcher --restore "$d\nfshp2_laa.exe"
Check '8 unknown --restore: refused without --force' ($r.Code -eq 2) $r.Text

# 9  not a program, missing file, a DLL
$d = Fresh 'notpe'; Set-Content "$d\nfshp2.exe" ('x' * 4096) -Encoding ascii
$r = Patcher --force "$d\nfshp2.exe"
Check '9 not a PE: refused even with --force' ($r.Code -eq 2 -and $r.Text -match 'not a 32-bit') $r.Text
$r = Patcher "$d\missing.exe"
Check '9 missing file: exit 1' ($r.Code -eq 1 -and $r.Text -match 'not found') $r.Text
$r = Patcher --force "$env:windir\SysWOW64\kernel32.dll"
Check '9 a DLL: refused' ($r.Code -eq 2) $r.Text

# 10  a folder Windows will not let us write to
$d = Fresh 'denied'; Copy-Item $Unpacked "$d\nfshp2.exe"
$me = [Security.Principal.WindowsIdentity]::GetCurrent().Name
icacls $d /deny "${me}:(WD,AD)" | Out-Null     # no new files in the folder, like Program Files for a normal user (not "W": it denies SYNCHRONIZE = every open)
try {
    $r = Patcher "$d\nfshp2.exe"
    Check '10 write refused: exit 1, says administrator' ($r.Code -eq 1 -and $r.Text -match 'administrator' -and -not (Test-Path "$d\nfshp2_laa.exe")) $r.Text
} finally { icacls $d /remove:d $me | Out-Null }

# 11  the exe is open (the game is running)
$d = Fresh 'inuse'; Copy-Item $Unpacked "$d\nfshp2.exe"
$h = [IO.File]::Open("$d\nfshp2.exe", 'Open', 'Read', 'Read')
try {
    $r = Patcher --in-place "$d\nfshp2.exe"
    Check '11 in use: exit 1, says close the game' ($r.Code -eq 1 -and $r.Text -match 'in use|Close the game') $r.Text
} finally { $h.Close() }
Check '11 in use: exe untouched' ((Md5 "$d\nfshp2.exe") -eq $plain)

# 12  the manifest that stops Program Files virtualization (exe only)
if (-not $Script) {
    $text = [Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes($exe))
    Check '12 manifest asks asInvoker (no VirtualStore)' ($text -match "requestedExecutionLevel level='asInvoker'")
}

"`n$pass passed, $fail failed"
exit $fail
