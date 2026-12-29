"""Small Win32 ctypes helper for GUI smoke screenshots and clicks (stdlib only).

Usage:
  python gui_smoke_helper.py launch <exe> <pidfile>
  python gui_smoke_helper.py shot <pidfile> <out.bmp> [wait_seconds]
  python gui_smoke_helper.py click <pidfile> <rel_x> <rel_y> [settle_seconds]
  python gui_smoke_helper.py key <pidfile> <vk_hex> [settle_seconds]
  python gui_smoke_helper.py close <pidfile>
Coordinates for click are relative to the window client area's top-left pixel.
"""
import ctypes
import ctypes.wintypes as w
import os
import struct
import subprocess
import sys
import time

user32 = ctypes.WinDLL("user32", use_last_error=True)
gdi32 = ctypes.WinDLL("gdi32", use_last_error=True)

# Explicit pointer return types so 64-bit HDC / HWND / HBITMAP handles never truncate.
for fn_name in ("GetDC", "FindWindowW"):
    getattr(user32, fn_name).restype = w.HANDLE
for fn_name in ("CreateCompatibleDC", "CreateCompatibleBitmap", "SelectObject"):
    getattr(gdi32, fn_name).restype = w.HANDLE
gdi32.SelectObject.argtypes = [w.HANDLE, w.HANDLE]
gdi32.BitBlt.argtypes = [w.HANDLE, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_int,
                         w.HANDLE, ctypes.c_int, ctypes.c_int, w.DWORD]
gdi32.GetDIBits.argtypes = [w.HANDLE, w.HANDLE, w.UINT, w.UINT, ctypes.c_void_p,
                            ctypes.c_void_p, w.UINT]
user32.GetDC.argtypes = [w.HANDLE]
user32.ReleaseDC.argtypes = [w.HANDLE, w.HANDLE]
gdi32.CreateCompatibleDC.argtypes = [w.HANDLE]
gdi32.CreateCompatibleBitmap.argtypes = [w.HANDLE, ctypes.c_int, ctypes.c_int]
gdi32.DeleteObject.argtypes = [w.HANDLE]
gdi32.DeleteDC.argtypes = [w.HANDLE]
user32.SetCursorPos.argtypes = [ctypes.c_int, ctypes.c_int]
user32.GetClientRect.argtypes = [w.HANDLE, ctypes.c_void_p]
user32.ClientToScreen.argtypes = [w.HANDLE, ctypes.c_void_p]
user32.PostMessageW.argtypes = [w.HANDLE, w.UINT, ctypes.c_size_t, ctypes.c_ssize_t]
user32.FindWindowW.argtypes = [w.LPCWSTR, w.LPCWSTR]

CLASS_NAME = "GameLoopTunerHost"


def find_hwnd(pid):
    hwnd = user32.FindWindowW(CLASS_NAME, None)
    if hwnd:
        win_pid = w.DWORD()
        user32.GetWindowThreadProcessId(hwnd, ctypes.byref(win_pid))
        if int(pid) in (0, win_pid.value):
            return hwnd
    # Fallback: enumerate windows by PID.
    found = w.HWND(0)

    @ctypes.WINFUNCTYPE(w.BOOL, w.HWND, w.LPARAM)
    def enum_proc(h, lparam):
        p = w.DWORD()
        user32.GetWindowThreadProcessId(h, ctypes.byref(p))
        if p.value == int(pid) and user32.IsWindowVisible(h):
            found.value = h
            return False
        return True

    user32.EnumWindows(enum_proc, 0)
    return found.value


def bring_front(hwnd):
    user32.ShowWindow(hwnd, 9)  # SW_RESTORE
    fg = user32.GetForegroundWindow()
    cur_tid = user32.GetCurrentThreadId() if hasattr(user32, "GetCurrentThreadId") else 0
    kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
    tid_self = kernel32.GetCurrentThreadId()
    tid_fg = user32.GetWindowThreadProcessId(fg, None)
    user32.AttachThreadInput(tid_self, tid_fg, True)
    user32.SetForegroundWindow(hwnd)
    user32.BringWindowToTop(hwnd)
    user32.AttachThreadInput(tid_self, tid_fg, False)
    time.sleep(0.15)


def client_origin(hwnd):
    pt = w.POINT(0, 0)
    user32.ClientToScreen(hwnd, ctypes.byref(pt))
    return pt.x, pt.y


def screenshot(hwnd, path):
    from PIL import ImageGrab
    bring_front(hwnd)
    ox, oy = client_origin(hwnd)
    rect = w.RECT()
    user32.GetClientRect(hwnd, ctypes.byref(rect))
    width = rect.right - rect.left
    height = rect.bottom - rect.top
    img = ImageGrab.grab(bbox=(ox, oy, ox + width, oy + height), all_screens=True)
    os.makedirs(os.path.dirname(os.path.abspath(path)), exist_ok=True)
    # Save as PNG regardless of extension for universal viewing
    img.save(path)
    print(f"saved {path} ({width}x{height})")


def main():
    cmd = sys.argv[1]
    if cmd == "launch":
        exe, pidfile = sys.argv[2], sys.argv[3]
        env = os.environ.copy()
        env["__COMPAT_LAYER"] = "RunAsInvoker"
        p = subprocess.Popen([exe], env=env)
        with open(pidfile, "w") as f:
            f.write(str(p.pid))
        print("launched pid", p.pid)
        return

    with open(sys.argv[2]) as f:
        pid = int(f.read().strip())

    if cmd == "close":
        hwnd = find_hwnd(pid)
        if hwnd:
            user32.PostMessageW(hwnd, 0x0010, 0, 0)  # WM_CLOSE
        time.sleep(1.5)
        print("closed")
        return

    hwnd = find_hwnd(pid)
    if not hwnd:
        print("window not found (process exited?)", file=sys.stderr)
        sys.exit(2)

    if cmd == "shot":
        out = sys.argv[3]
        wait_s = float(sys.argv[4]) if len(sys.argv) > 4 else 0.5
        bring_front(hwnd)
        time.sleep(wait_s)
        screenshot(hwnd, out)
    elif cmd == "click":
        rx, ry = float(sys.argv[3]), float(sys.argv[4])
        settle = float(sys.argv[5]) if len(sys.argv) > 5 else 1.5
        bring_front(hwnd)
        ox, oy = client_origin(hwnd)
        user32.SetCursorPos(int(ox + rx), int(oy + ry))
        time.sleep(0.08)
        user32.mouse_event(0x0002, 0, 0, 0, 0)  # LEFTDOWN
        time.sleep(0.04)
        user32.mouse_event(0x0004, 0, 0, 0, 0)  # LEFTUP
        time.sleep(settle)
    elif cmd == "scroll":
        delta = int(sys.argv[3])
        settle = float(sys.argv[4]) if len(sys.argv) > 4 else 0.6
        bring_front(hwnd)
        ox, oy = client_origin(hwnd)
        user32.SetCursorPos(int(ox + 600), int(oy + 420))
        time.sleep(0.08)
        user32.mouse_event(0x0800, 0, 0, ctypes.c_uint(delta).value, 0)  # MOUSEEVENTF_WHEEL
        time.sleep(settle)
    elif cmd == "key":
        vk = int(sys.argv[3], 0)
        settle = float(sys.argv[4]) if len(sys.argv) > 4 else 0.5
        bring_front(hwnd)
        user32.keybd_event(vk, 0, 0, 0)
        time.sleep(0.05)
        user32.keybd_event(vk, 0, 2, 0)
        time.sleep(settle)


if __name__ == "__main__":
    main()
