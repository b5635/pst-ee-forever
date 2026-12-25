// SPDX-License-Identifier: GPL-2.0-or-later
// Mutes one process in the Windows volume mixer (its audio sessions on the default output), for recordings with two
// games open: the loopback records the speakers, so only the game on screen may be heard.
// Windows remembers a mute per program, so whoever mutes must unmute again.
using System;
using System.Runtime.InteropServices;

namespace Pstf {
public static class AppMute {
  [ComImport, Guid("BCDE0395-E52F-467C-8E3D-C4579291692E")] class Enumerator { }

  [Guid("A95664D2-9614-4F35-A746-DE8DB63617E6"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
  interface IMMDeviceEnumerator {
    int EnumAudioEndpoints(int flow, int mask, out IntPtr devices);
    int GetDefaultAudioEndpoint(int flow, int role, out IMMDevice device);
  }
  [Guid("D666063F-1587-4E43-81F1-B948E807363F"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
  interface IMMDevice {
    int Activate(ref Guid iid, int ctx, IntPtr p, [MarshalAs(UnmanagedType.IUnknown)] out object o);
  }
  [Guid("77AA99A0-1BD6-484F-8BC7-2C654C9A9B6F"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
  interface IAudioSessionManager2 {
    int GetAudioSessionControl(IntPtr g, int f, out IntPtr c);
    int GetSimpleAudioVolume(IntPtr g, int f, out IntPtr v);
    int GetSessionEnumerator(out IAudioSessionEnumerator e);
  }
  [Guid("E2F5BB11-0570-40CA-ACDD-3AA01277DEE8"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
  interface IAudioSessionEnumerator {
    int GetCount(out int n);
    int GetSession(int i, out IAudioSessionControl2 s);
  }
  [Guid("bfb7ff88-7239-4fc9-8fa2-07c950be9c6d"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
  interface IAudioSessionControl2 {
    int GetState(out int s);
    int GetDisplayName(out IntPtr s);
    int SetDisplayName(IntPtr s, IntPtr g);
    int GetIconPath(out IntPtr s);
    int SetIconPath(IntPtr s, IntPtr g);
    int GetGroupingParam(out Guid g);
    int SetGroupingParam(IntPtr g, IntPtr c);
    int RegisterAudioSessionNotification(IntPtr n);
    int UnregisterAudioSessionNotification(IntPtr n);
    int GetSessionIdentifier(out IntPtr s);
    int GetSessionInstanceIdentifier(out IntPtr s);
    int GetProcessId(out uint pid);
  }
  [Guid("87CE5498-68D6-44E5-9215-6DA47EF883D8"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
  interface ISimpleAudioVolume {
    int SetMasterVolume(float v, IntPtr g);
    int GetMasterVolume(out float v);
    int SetMute([MarshalAs(UnmanagedType.Bool)] bool mute, IntPtr g);
  }

  // Returns how many sessions of that process were set (0 = it has not played a sound yet).
  public static int Set(int pid, bool mute) {
    var en = (IMMDeviceEnumerator)new Enumerator();
    IMMDevice dev; Marshal.ThrowExceptionForHR(en.GetDefaultAudioEndpoint(0, 1, out dev));
    var iid = typeof(IAudioSessionManager2).GUID;
    object o; Marshal.ThrowExceptionForHR(dev.Activate(ref iid, 23, IntPtr.Zero, out o));
    IAudioSessionEnumerator list; Marshal.ThrowExceptionForHR(((IAudioSessionManager2)o).GetSessionEnumerator(out list));
    int n, done = 0; list.GetCount(out n);
    for (int i = 0; i < n; i++) {
      IAudioSessionControl2 s; list.GetSession(i, out s);
      uint p; s.GetProcessId(out p);
      if (p == pid) { ((ISimpleAudioVolume)s).SetMute(mute, IntPtr.Zero); done++; }
    }
    return done;
  }
}
}
