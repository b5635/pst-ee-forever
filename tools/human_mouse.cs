// SPDX-License-Identifier: GPL-2.0-or-later
// Human-looking mouse motion for screen recordings (tools\record.ps1 -Clicks): a glide is a cubic Bezier
// with its control points pushed off the straight line (a hand moves in an arc), timed with a minimum-jerk
// profile (fast start, long settle), a small tremor, and on long moves an overshoot past the target with a
// short correction back. Clicks wait a human beat before the press and hold the button 60-110 ms.
using System;
using System.Diagnostics;
using System.Runtime.InteropServices;
using System.Threading;

namespace Pstf {
public static class Human {
  [DllImport("user32.dll")] static extern bool SetProcessDPIAware();
  [DllImport("user32.dll")] static extern bool SetCursorPos(int x, int y);
  [DllImport("user32.dll")] static extern bool GetCursorPos(out POINT p);
  [DllImport("user32.dll")] public static extern int GetSystemMetrics(int i);
  [DllImport("user32.dll")] static extern void mouse_event(uint f, int x, int y, uint d, UIntPtr e);
  [DllImport("winmm.dll")] static extern uint timeBeginPeriod(uint p);
  [StructLayout(LayoutKind.Sequential)] struct POINT { public int X, Y; }

  static readonly Random R = new Random();
  static double U(double a, double b) { return a + (b - a) * R.NextDouble(); }

  public static void Init() { SetProcessDPIAware(); timeBeginPeriod(1); }
  public static int[] Pos() { POINT p; GetCursorPos(out p); return new[] { p.X, p.Y }; }

  // Default glide time for a distance (Fitts-like): ~300 ms for a short hop, ~800 ms across the screen.
  public static int DefaultMs(double d) { return (int)(260 + 120 * Math.Log(1 + d / 30, 2) + U(-40, 60)); }

  static double MinJerk(double u) { return u * u * u * (10 - 15 * u + 6 * u * u); }

  static void Segment(double ax, double ay, double bx, double by, int ms, double bend) {
    double dx = bx - ax, dy = by - ay, d = Math.Sqrt(dx * dx + dy * dy);
    if (d < 1 || ms < 10) { SetCursorPos((int)bx, (int)by); return; }
    double nx = -dy / d, ny = dx / d;
    double o1 = d * bend * U(0.6, 1.2), o2 = d * bend * U(0.3, 0.9);
    double t1 = U(0.2, 0.4), t2 = U(0.6, 0.8);
    double c1x = ax + dx * t1 + nx * o1, c1y = ay + dy * t1 + ny * o1;
    double c2x = ax + dx * t2 + nx * o2, c2y = ay + dy * t2 + ny * o2;
    var sw = Stopwatch.StartNew();
    double jx = 0, jy = 0;
    while (true) {
      double u = Math.Min(1.0, sw.Elapsed.TotalMilliseconds / ms);
      double s = MinJerk(u), r = 1 - s;
      double x = r * r * r * ax + 3 * r * r * s * c1x + 3 * r * s * s * c2x + s * s * s * bx;
      double y = r * r * r * ay + 3 * r * r * s * c1y + 3 * r * s * s * c2y + s * s * s * by;
      // tremor: low-passed noise, gone at the end so the cursor lands exactly
      jx = jx * 0.8 + U(-0.7, 0.7); jy = jy * 0.8 + U(-0.7, 0.7);
      double k = Math.Sin(Math.PI * u);
      SetCursorPos((int)Math.Round(x + jx * k), (int)Math.Round(y + jy * k));
      if (u >= 1) break;
      Thread.Sleep(4);
    }
    SetCursorPos((int)Math.Round(bx), (int)Math.Round(by));
  }

  // Glides to (tx, ty) in about ms milliseconds (<= 0: DefaultMs).
  public static void Move(int tx, int ty, int ms) {
    var p = Pos();
    double dx = tx - p[0], dy = ty - p[1], d = Math.Sqrt(dx * dx + dy * dy);
    if (d < 2) { SetCursorPos(tx, ty); return; }
    if (ms <= 0) ms = DefaultMs(d);
    double bend = U(0.06, 0.16) * (R.Next(2) == 0 ? -1 : 1);
    if (d > 220 && R.NextDouble() < 0.75) {
      // overshoot by 2-5 % (and a little sideways), then correct
      double ux = dx / d, uy = dy / d, over = d * U(0.02, 0.05);
      double side = U(-6, 6);
      double ox = tx + ux * over - uy * side, oy = ty + uy * over + ux * side;
      int corr = (int)U(110, 190);
      Segment(p[0], p[1], ox, oy, Math.Max(60, ms - corr), bend);
      Thread.Sleep((int)U(20, 60));
      Segment(ox, oy, tx, ty, corr, U(-0.1, 0.1));
    } else {
      Segment(p[0], p[1], tx, ty, ms, bend);
    }
  }

  // button 0 = left, 1 = right
  public static void Click(int button) {
    Thread.Sleep((int)U(90, 220));
    mouse_event(button == 1 ? 8u : 2u, 0, 0, 0, UIntPtr.Zero);
    Thread.Sleep((int)U(60, 110));
    mouse_event(button == 1 ? 16u : 4u, 0, 0, 0, UIntPtr.Zero);
  }

  // A small idle wander around where the cursor rests (a hand on the mouse is never quite still).
  public static void Fidget() {
    var p = Pos();
    Segment(p[0], p[1], p[0] + U(-7, 7), p[1] + U(-5, 5), (int)U(250, 500), U(-0.2, 0.2));
  }
}
}
