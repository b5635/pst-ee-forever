# SPDX-License-Identifier: GPL-2.0-or-later
# One game, several sessions: launch.ps1, deploy.ps1, with_ini.ps1 and with_option.ps1 dot-source this and hold the lock
# while they use the game, so a second test waits for the first instead of closing its game or changing its ini.
# The lock is a named mutex: the same script can take it twice (with_ini.ps1 around launch.ps1), and a killed
# PowerShell gives it up. It does not cover a person playing: a game nobody holds the lock for gets closed as before.
function Enter-Game([int]$WaitMinutes = 60) {
  $m = New-Object Threading.Mutex($false, "Local\pst_forever_game$env:PSTF_MP_LINUX")  # the Linux games are not the Windows one
  try {
    if (-not $m.WaitOne(0)) {
      Write-Host 'game lock: another test is using the game, waiting for it'
      if (-not $m.WaitOne([TimeSpan]::FromMinutes($WaitMinutes))) { throw "game lock: still taken after $WaitMinutes minutes" }
    }
  } catch [Threading.AbandonedMutexException] { }  # its owner was killed: the lock is ours
  return $m
}
function Exit-Game($m) { if ($m) { try { $m.ReleaseMutex() } catch { }; $m.Dispose() } }
