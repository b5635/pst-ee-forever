# SPDX-License-Identifier: GPL-2.0-or-later
# Puts a running process in a Job Object whose commit limit is LimitMB: past it, its allocations fail as on a PC that
# ran out of memory. With every HD pack on, a 7000 MB limit closed the game during the effects preload (0.2.5, cache
# 6144 MB); a 16 GB laptop with integrated graphics did the same (Nexus 2026-12-18).
#   . tools\memcap.ps1; Set-MemoryCap -Id $pid -LimitMB 7000
#   tools\launch.ps1 -MemLimitMB 7000 ...   (the same, right after the game starts)
if (-not ('PstfJobCap' -as [type])) {   # compiled when the file is dot-sourced, so the cap itself is quick
    Add-Type @"
using System; using System.Runtime.InteropServices;
public static class PstfJobCap {
  [StructLayout(LayoutKind.Sequential)] struct BASIC { public long a, b; public uint LimitFlags; public UIntPtr c, d; public uint e; public UIntPtr f; public uint g, h; }
  [StructLayout(LayoutKind.Sequential)] struct IO { public ulong a, b, c, d, e, f; }
  [StructLayout(LayoutKind.Sequential)] struct EXT { public BASIC Basic; public IO Io; public UIntPtr ProcessMemoryLimit, JobMemoryLimit, PeakProcess, PeakJob; }
  [DllImport("kernel32")] static extern IntPtr CreateJobObject(IntPtr a, string n);
  [DllImport("kernel32", SetLastError = true)] static extern bool SetInformationJobObject(IntPtr j, int c, ref EXT i, int l);
  [DllImport("kernel32", SetLastError = true)] static extern bool AssignProcessToJobObject(IntPtr j, IntPtr p);
  [DllImport("kernel32")] static extern IntPtr OpenProcess(uint acc, bool inh, int pid);
  public static string Cap(int pid, long bytes) {
    IntPtr j = CreateJobObject(IntPtr.Zero, null);
    EXT e = new EXT(); e.Basic.LimitFlags = 0x100; /* JOB_OBJECT_LIMIT_PROCESS_MEMORY */ e.ProcessMemoryLimit = (UIntPtr)(ulong)bytes;
    if (!SetInformationJobObject(j, 9, ref e, Marshal.SizeOf(typeof(EXT)))) return "set failed " + Marshal.GetLastWin32Error();
    IntPtr p = OpenProcess(0x1F0FFF, false, pid);
    if (!AssignProcessToJobObject(j, p)) return "assign failed " + Marshal.GetLastWin32Error();
    return "capped";   // the job handle is left open on purpose: the limit lasts as long as the process
  }
}
"@
}
function Set-MemoryCap([int]$Id, [int]$LimitMB) {
  [PstfJobCap]::Cap($Id, [long]$LimitMB * 1MB)
}
