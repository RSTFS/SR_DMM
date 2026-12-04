#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""设备指纹工具：优先调用 Fingerprint.exe；缺失时用纯 Python 复算（算法一致）"""
import ctypes, hashlib, os, struct, subprocess, sys, tkinter as tk
from ctypes import wintypes

def machine_guid():
    import winreg
    for extra in (winreg.KEY_WOW64_64KEY, 0):
        try:
            with winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE, r"SOFTWARE\Microsoft\Cryptography",
                                0, winreg.KEY_READ | extra) as k:
                v, _ = winreg.QueryValueEx(k, "MachineGuid")
                if v:
                    return v
        except OSError:
            continue
    return ""

def smbios_uuid():
    k32 = ctypes.windll.kernel32
    sig = 0x52534D42  # 'RSMB'
    size = k32.GetSystemFirmwareTable(sig, 0, None, 0)
    if not size:
        return ""
    buf = ctypes.create_string_buffer(size)
    if k32.GetSystemFirmwareTable(sig, 0, buf, size) != size:
        return ""
    data = buf.raw[8:]           # 跳过 RawSMBIOSData 头
    p = 0
    for _ in range(256):
        if p + 4 > len(data):
            break
        typ, ln = data[p], data[p + 1]
        if ln < 4:
            break
        if typ == 1 and ln >= 0x19 and p + 0x19 <= len(data):
            u = data[p + 0x08:p + 0x18]
            return "".join("%02X" % b for b in u)
        q = p + ln
        while q + 1 < len(data) and not (data[q] == 0 and data[q + 1] == 0):
            q += 1
        p = q + 2
    return ""

def disk_serial():
    k32 = ctypes.windll.kernel32
    h = k32.CreateFileA(b"\\\\.\\PhysicalDrive0", 0, 3, None, 3, 0, None)
    if h == -1 or h is None:
        return ""
    try:
        buf = ctypes.create_string_buffer(1024)
        ret = wintypes.DWORD(0)
        query = ctypes.create_string_buffer(12)   # PropertyId=0, QueryType=0, extra=0
        # IOCTL_STORAGE_QUERY_PROPERTY
        ok = k32.DeviceIoControl(h, 0x2D1400, query, 12, buf, 1024, ctypes.byref(ret), None)
        if not ok:
            return ""
        off = struct.unpack_from("<I", buf.raw, 24)[0]   # STORAGE_DEVICE_DESCRIPTOR.SerialNumberOffset
        if not off or off >= 1024:
            return ""
        s = buf.raw[off:].split(b"\x00")[0].decode("ascii", "ignore")
        return s
    finally:
        k32.CloseHandle(h)

def volume_serial(root="C:\\"):
    k32 = ctypes.windll.kernel32
    serial = wintypes.DWORD(0)
    ok = k32.GetVolumeInformationA(root.encode(), None, 0, ctypes.byref(serial), None, None, None, 0)
    return serial.value if ok else 0

def compute():
    raw = "%s|%s|%s|%08X" % (machine_guid(), smbios_uuid(), disk_serial(), volume_serial())
    return hashlib.sha256(raw.encode("ascii", "ignore")).hexdigest()[:16].upper(), raw

def from_exe():
    base = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    exe = os.path.join(base, "build", "Fingerprint.exe")
    if not os.path.exists(exe):
        return None
    try:
        out = subprocess.run([exe], capture_output=True, timeout=10,
                             creationflags=0x08000000).stdout.decode("ascii", "ignore")
        for line in out.splitlines():
            line = line.strip()
            if len(line) == 16 and all(c in "0123456789ABCDEF" for c in line):
                return line
    except Exception:
        return None
    return None

def get_fp():
    fp = from_exe()
    if fp:
        return fp, "Fingerprint.exe"
    fp, _ = compute()
    return fp, "Python 复算"

def main():
    fp, src = get_fp()
    root = tk.Tk(); root.title("设备指纹"); root.geometry("420x170"); root.resizable(False, False)
    tk.Label(root, text="本机设备指纹（16 位）", font=("Segoe UI", 10)).pack(pady=(14, 4))
    var = tk.StringVar(value=fp or "计算失败")
    e = tk.Entry(root, textvariable=var, justify="center", font=("Consolas", 13), width=24)
    e.pack(pady=6)
    tk.Label(root, text="来源：" + src, fg="#666").pack()
    if fp:
        root.clipboard_clear(); root.clipboard_append(fp)
        tk.Label(root, text="已复制到剪贴板", fg="#11823b").pack(pady=(2, 0))
    tk.Button(root, text="关闭", command=root.destroy).pack(pady=8)
    root.mainloop()

if __name__ == "__main__":
    if "--print" in sys.argv:
        v, s = get_fp(); print(v); print("source:", s, file=sys.stderr)
    else:
        main()
