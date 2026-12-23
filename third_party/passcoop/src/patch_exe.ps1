# Planescape: Torment Passenger Co-op: makes a patched COPY of Planescape: Torment EE's Torment.exe (the original is never touched).
# Five small fixes the multiplayer code needs:
#   1. The 8-character, case-insensitive resource-name compare at RVA 0x4866E0 crashed when its first argument was NULL (the game-load path of a
#      joining client). The replacement treats a NULL/tiny pointer as an empty name and is otherwise identical.
#   2. At RVA 0x161F06 a per-area list function reads a flag at [object + 0x3910]; on a joining client the object ID 0 names a small object, the flag
#      lies past its end in unmapped memory and the game dies when an area changes. The replacement jumps to a short routine in the unused tail of
#      .text that skips the entry when the flag cannot be read (IsBadReadPtr, found through the exe's own GetModuleHandleA/GetProcAddress imports);
#      readable objects get exactly the original test.
#   3. When the host saved, a joining player's game rebuilt a Planescape-type creature animation (IDs 0xF000 and up) without its colour
#      description and died. The jump at RVA 0x39DEF4 leads to a routine that, when no description was passed in, builds the same default
#      one the engine builds elsewhere (from the creature's colour bytes).
#   4. The 8-character upper-casing resource-name copy at RVA 0x486420 crashed on a NULL source, e.g. when a script passed no item name after a
#      double click on an inventory slot in a multiplayer game. A NULL source now gives an empty name; otherwise it is identical.
#   5. Chat barks (text floating over the speaker's character) stayed invisible in combat: the console puts a command at the END of the
#      character's action queue, which a fighting character never reaches. For the one command the barks use (DisplayStringHeadNoLog aimed at a
#      party slot) the jump at RVA 0x225AF7 leads to a routine that calls the engine's head-text function at once, without touching the queue.
# The script only writes when the bytes at both sites are exactly those of the supported build (v3.2.2.0); anything else is refused.
#
#   patch_exe.ps1 -Source <Torment.exe> -Dest <patched exe> [-Check]
param(
  [Parameter(Mandatory)][string]$Source,
  [Parameter(Mandatory)][string]$Dest,
  [switch]$Check
)
$ErrorActionPreference = 'Stop'
function Hex([string]$h) { $o = New-Object byte[] ($h.Length / 2); for ($i = 0; $i -lt $o.Length; $i++) { $o[$i] = [Convert]::ToByte($h.Substring(2 * $i, 2), 16) }; return ,$o }
function FileOffset([byte[]]$b, [int]$rva) {
  $pe = [BitConverter]::ToUInt32($b, 0x3C); $nSec = [BitConverter]::ToUInt16($b, $pe + 6); $optSize = [BitConverter]::ToUInt16($b, $pe + 20); $secOff = $pe + 24 + $optSize
  for ($i = 0; $i -lt $nSec; $i++) {
    $o = $secOff + 40 * $i; $va = [BitConverter]::ToUInt32($b, $o + 12); $raw = [BitConverter]::ToUInt32($b, $o + 20); $rs = [BitConverter]::ToUInt32($b, $o + 16)
    if ($rva -ge $va -and $rva -lt $va + $rs) { return [int]($raw + ($rva - $va)) }
  }
  throw "RVA 0x$($rva.ToString('X')) is not inside the file"
}
function Same([byte[]]$b, [int]$off, [byte[]]$want) { for ($i = 0; $i -lt $want.Length; $i++) { if ($b[$off + $i] -ne $want[$i]) { return $false } }; return $true }

# ---- patch 1: NULL-safe name compare (98 bytes at RVA 0x4866E0; the new code is 84 bytes, padded with int3)
$rva1 = 0x4866E0; $len1 = 98
$head1 = Hex '48895C2408488BDA33C0482BD94C8BD1460FBE0413'
[byte[]]$new1 = @(
 0x48,0x81,0xF9,0x00,0x00,0x01,0x00, 0x72,0x42, 0x33,0xC0,
 0x44,0x0F,0xB6,0x04,0x02, 0x44,0x0F,0xB6,0x0C,0x01,
 0x45,0x8D,0x50,0x9F, 0x41,0x80,0xFA,0x19, 0x77,0x04, 0x41,0x83,0xE8,0x20,
 0x45,0x8D,0x51,0x9F, 0x41,0x80,0xFA,0x19, 0x77,0x04, 0x41,0x83,0xE9,0x20,
 0x45,0x3B,0xC1, 0x75,0x12, 0x45,0x85,0xC0, 0x74,0x07, 0xFF,0xC0, 0x83,0xF8,0x08, 0x72,0xC9,
 0xB8,0x01,0x00,0x00,0x00, 0xC3, 0x33,0xC0, 0xC3, 0x33,0xC0, 0x80,0x3A,0x00, 0x0F,0x94,0xC0, 0xC3
)
if ($new1.Length -ne 84) { throw "internal error: patch 1 is $($new1.Length) bytes" }
$full1 = New-Object byte[] $len1; for ($i = 0; $i -lt $len1; $i++) { if ($i -lt $new1.Length) { $full1[$i] = $new1[$i] } else { $full1[$i] = 0xCC } }

# ---- patch 2: skip the entry when the flag address is unreadable (17 bytes at RVA 0x161F06 -> jump to a 158-byte routine at RVA 0x61BE80)
$rva2 = 0x161F06; $cave = 0x61BE80
$site2Orig = Hex '488b45b083b810390000000f8462040000'
$site2New  = Hex 'e9759f4b00cccccccccccccccccccccccc'
$caveCode  = Hex '488b45b04885c00f84720000004883ec304889442420488d0d67000000ff155d0600004885c00f84340000004889c1488d155b000000ff15040700004885c00f841b000000488b4c24204881c110390000ba04000000ffd085c00f851b000000488b4424204883c43083b810390000000f848364b4ffe91c60b4ff4883c430e97564b4ff6b65726e656c33322e646c6c0049734261645265616450747200'
if ($site2Orig.Length -ne 17 -or $site2New.Length -ne 17 -or $caveCode.Length -ne 158) { throw 'internal error: patch 2 data has the wrong length' }
if ($rva2 + 5 + [BitConverter]::ToInt32($site2New, 1) -ne $cave) { throw 'internal error: patch 2 jump does not reach the routine' }

# ---- patch 3: default colour description for creature animations built without one (19 bytes at RVA 0x39DEF4 -> routine at RVA 0x61BF20)
$rva3 = 0x39DEF4; $cave3 = 0x61BF20
$site3Orig = Hex '488bc848896c24204c8bc60fb7d7e8f924feff'
$site3New  = Hex 'e927e02700cccccccccccccccccccccccccccc'
$cave3Code = Hex '4889c14885ed75704883ec600fb68424880000008844242831c0488944243048894424384889442440488944244848894424504889442458c744243020000000c7442434200000004885f6740d8b06894424528b460389442455488d44243048894424204989f00fb7d7e87144d6ff4883c460e96f1fd8ff48896c24204989f00fb7d7e85844d6ffe95a1fd8ff'
if ($site3Orig.Length -ne 19 -or $site3New.Length -ne 19 -or $cave3Code.Length -ne 141) { throw 'internal error: patch 3 data has the wrong length' }
if ($rva3 + 5 + [BitConverter]::ToInt32($site3New, 1) -ne $cave3) { throw 'internal error: patch 3 jump does not reach the routine' }
if ($cave + $caveCode.Length -gt $cave3) { throw 'internal error: the two routines overlap' }

# ---- patch 4: NULL-safe resource-name copy (64 bytes at RVA 0x486420: the 57-byte function plus its padding)
$rva4 = 0x486420
$orig4 = Hex '33c04533c9488901482bd14c8bc16690420fb6040284c0741c4188003c6076093c7b73052c2041880041ffc149ffc04183f90872db488bc1c3cccccccccccccc'
$new4  = Hex '31c04889014881fa00000100722e4531c94829ca4989c8420fb6040284c0741c4188003c6076093c7b73052c2041880041ffc149ffc04183f90872db4889c8c3'
if ($orig4.Length -ne 64 -or $new4.Length -ne 64) { throw 'internal error: patch 4 data has the wrong length' }

# ---- patch 5: chat barks at once (12 bytes at RVA 0x225AF7 -> call of a 76-byte routine at RVA 0x61BFB0)
$rva5 = 0x225AF7; $cave5 = 0x61BFB0
$site5Orig = Hex '488b01488bd7ff9010010000'
$site5New  = Hex 'e8b4643f0090909090909090'
$cave5Code = Hex '66813f8401753983feff74348b078781f0030000508b475087814004000050514883ec204889cae8a403b6ff4883c4205958898140040000588981f0030000c3488b014889faffa010010000'
if ($site5Orig.Length -ne 12 -or $site5New.Length -ne 12 -or $cave5Code.Length -ne 76) { throw 'internal error: patch 5 data has the wrong length' }
if ($rva5 + 5 + [BitConverter]::ToInt32($site5New, 1) -ne $cave5) { throw 'internal error: patch 5 call does not reach the routine' }
if ($cave3 + $cave3Code.Length -gt $cave5 -or $cave5 + $cave5Code.Length -gt 0x61C000) { throw 'internal error: the routines overlap or leave the code area' }

$b = [IO.File]::ReadAllBytes($Source)
if ($b.Length -lt 1MB -or $b[0] -ne 0x4D -or $b[1] -ne 0x5A) { throw "$Source does not look like Torment.exe" }
$o1 = FileOffset $b $rva1; $o2 = FileOffset $b $rva2; $oc = FileOffset $b $cave
$state1 = if (Same $b $o1 $full1) { 'patched' } elseif ((Same $b $o1 $head1) -and $b[$o1 + 0x61] -eq 0xC3) { 'original' } else { 'unknown' }
$state2 = if ((Same $b $o2 $site2New) -and (Same $b $oc $caveCode)) { 'patched' } elseif (Same $b $o2 $site2Orig) { 'original' } else { 'unknown' }
$caveFree = $true; for ($i = 0; $i -lt $caveCode.Length; $i++) { if ($b[$oc + $i] -ne 0) { $caveFree = $false } }
$o3 = FileOffset $b $rva3; $oc3 = FileOffset $b $cave3; $o4 = FileOffset $b $rva4
$state3 = if ((Same $b $o3 $site3New) -and (Same $b $oc3 $cave3Code)) { 'patched' } elseif (Same $b $o3 $site3Orig) { 'original' } else { 'unknown' }
$state4 = if (Same $b $o4 $new4) { 'patched' } elseif (Same $b $o4 $orig4) { 'original' } else { 'unknown' }
$cave3Free = $true; for ($i = 0; $i -lt $cave3Code.Length; $i++) { if ($b[$oc3 + $i] -ne 0) { $cave3Free = $false } }
$o5 = FileOffset $b $rva5; $oc5 = FileOffset $b $cave5
$state5 = if ((Same $b $o5 $site5New) -and (Same $b $oc5 $cave5Code)) { 'patched' } elseif (Same $b $o5 $site5Orig) { 'original' } else { 'unknown' }
$cave5Free = $true; for ($i = 0; $i -lt $cave5Code.Length; $i++) { if ($b[$oc5 + $i] -ne 0) { $cave5Free = $false } }
"patch 1 (name compare):  $state1"
"patch 2 (area guard)  :  $state2" + $(if ($state2 -eq 'original' -and -not $caveFree) { ' (but the routine space is not empty)' } else { '' })
"patch 3 (save/colours):  $state3" + $(if ($state3 -eq 'original' -and -not $cave3Free) { ' (but the routine space is not empty)' } else { '' })
"patch 4 (name copy)   :  $state4"
"patch 5 (chat barks)  :  $state5" + $(if ($state5 -eq 'original' -and -not $cave5Free) { ' (but the routine space is not empty)' } else { '' })
if ($state1 -eq 'unknown' -or $state2 -eq 'unknown' -or $state3 -eq 'unknown' -or $state4 -eq 'unknown' -or
    $state5 -eq 'unknown' -or ($state2 -eq 'original' -and -not $caveFree) -or ($state3 -eq 'original' -and -not $cave3Free) -or ($state5 -eq 'original' -and -not $cave5Free)) {
  throw 'This Torment.exe is not the supported build (v3.2.2.0): the bytes at the patch sites are different. Nothing was written.'
}
if ($Check) { 'check only: nothing written.'; return }
if ($state1 -eq 'original') { for ($i = 0; $i -lt $len1; $i++) { $b[$o1 + $i] = $full1[$i] } }
if ($state2 -eq 'original') {
  for ($i = 0; $i -lt 17; $i++) { $b[$o2 + $i] = $site2New[$i] }
  for ($i = 0; $i -lt $caveCode.Length; $i++) { $b[$oc + $i] = $caveCode[$i] }
}
if ($state3 -eq 'original') {
  for ($i = 0; $i -lt $site3New.Length; $i++) { $b[$o3 + $i] = $site3New[$i] }
  for ($i = 0; $i -lt $cave3Code.Length; $i++) { $b[$oc3 + $i] = $cave3Code[$i] }
}
if ($state4 -eq 'original') { for ($i = 0; $i -lt $new4.Length; $i++) { $b[$o4 + $i] = $new4[$i] } }
if ($state5 -eq 'original') {
  for ($i = 0; $i -lt $site5New.Length; $i++) { $b[$o5 + $i] = $site5New[$i] }
  for ($i = 0; $i -lt $cave5Code.Length; $i++) { $b[$oc5 + $i] = $cave5Code[$i] }
}
$tmp = $Dest + '.tmp'
[IO.File]::WriteAllBytes($tmp, $b)
$chk = [IO.File]::ReadAllBytes($tmp)
if (-not ((Same $chk $o1 $full1) -and (Same $chk $o2 $site2New) -and (Same $chk $oc $caveCode) -and (Same $chk $o3 $site3New) -and (Same $chk $oc3 $cave3Code) -and (Same $chk $o4 $new4) -and (Same $chk $o5 $site5New) -and (Same $chk $oc5 $cave5Code))) { Remove-Item -LiteralPath $tmp -Force; throw 'verification of the written file failed; nothing was kept.' }
if (Test-Path -LiteralPath $Dest) { Remove-Item -LiteralPath $Dest -Force }
Move-Item -LiteralPath $tmp -Destination $Dest
"wrote $Dest (all five patches verified in the written file)"
