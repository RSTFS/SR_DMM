#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""SR_DMM 授权工具：Ed25519 / 期限 / 设备指纹"""
import base64, hashlib, os, re, struct, zipfile, tkinter as tk
from datetime import date, timedelta
from tkinter import filedialog, ttk

# ---------------- Ed25519 ----------------
p = 2**255 - 19
d = -121665 * pow(121666, p - 2, p) % p
I = pow(2, (p - 1) // 4, p)
def inv(x): return pow(x, p - 2, p)
def xrecover(y):
    xx = (y*y - 1) * inv(d*y*y + 1)
    x = pow(xx, (p + 3) // 8, p)
    if (x*x - xx) % p != 0: x = (x * I) % p
    if x % 2 != 0: x = p - x
    return x
By = 4 * inv(5) % p; Bx = xrecover(By); B = [Bx % p, By % p, 1, Bx*By % p]
def edwards(P, Q):
    x1,y1,z1,t1 = P; x2,y2,z2,t2 = Q
    A=(y1-x1)*(y2-x2)%p; Bv=(y1+x1)*(y2+x2)%p; C=t1*2*d*t2%p; D=z1*2*z2%p
    E,F,G,H = Bv-A, D-C, D+C, Bv+A
    return [E*F%p, G*H%p, F*G%p, E*H%p]
def scalarmult(P, e):
    if e == 0: return [0,1,1,0]
    Q = scalarmult(P, e//2); Q = edwards(Q,Q)
    if e & 1: Q = edwards(Q,P)
    return Q
def encodepoint(P):
    x,y,z,t = P; zi = inv(z); x,y = x*zi%p, y*zi%p
    bits = [(y>>i)&1 for i in range(255)] + [x & 1]
    return bytes(sum(bits[i*8+j] << j for j in range(8)) for i in range(32))
def H(m): return hashlib.sha512(m).digest()
def hint(m):
    hv = H(m); return sum(2**i * ((hv[i//8] >> (i%8)) & 1) for i in range(512))
def publickey(sk):
    h = H(sk); a = 2**254 + sum(2**i * ((h[i//8] >> (i%8)) & 1) for i in range(3, 254))
    return encodepoint(scalarmult(B, a))
def sign(msg, sk, pk):
    h = H(sk); a = 2**254 + sum(2**i * ((h[i//8] >> (i%8)) & 1) for i in range(3, 254))
    r = hint(h[32:64] + msg); R = scalarmult(B, r)
    S = (r + hint(encodepoint(R) + pk + msg) * a) % (2**252 + 27742317777372353535851937790883648493)
    return encodepoint(R) + S.to_bytes(32, "little")

KEYS = ["sub", "exp", "hw", "note", "tier", "mode"]
PERM = "9999-12-31"

def payload_of(f): return "|".join("%s=%s" % (k, f.get(k, "")) for k in KEYS)

def write_license(sk_hex, fields, path):
    sk = bytes.fromhex(sk_hex); pk = publickey(sk)
    sig = sign(payload_of(fields).encode(), sk, pk)
    lines = ["%s=%s" % (k, fields[k]) for k in KEYS if fields.get(k, "")]
    lines += ["ver=2", "pk=" + base64.b64encode(pk).decode(),
              "sig=" + base64.b64encode(sig).decode()]
    open(path, "w", encoding="utf-8", newline="\n").write("\n".join(lines) + "\n")
    return pk, payload_of(fields)

# ---------------- UI ----------------
BG=None; PANEL=None; FG=None; DIM="#6b7280"; ACC="#2f6fed"; OK="#11823b"; ERR="#c62828"; WARN="#a15c00"
SK_DEFAULT = ""   # 不再内置任何私钥

class App:
    def __init__(self, root):
        self.root = root
        root.title("SR_DMM 授权工具")
        root.geometry("700x500"); root.resizable(False, False); 

        st = ttk.Style()
        for theme in ("vista", "winnative", "xpnative", "clam"):
            if theme in st.theme_names():
                st.theme_use(theme)
                break
        st.configure(".", font=("Segoe UI", 9))
        st.configure("H1.TLabel", font=("Segoe UI", 11, "bold"))
        st.configure("Field.TLabel", foreground="#666666")
        st.configure("Sec.TLabel", font=("Segoe UI", 9, "bold"), foreground="#444444")
        st.configure("Accent.TButton", font=("Segoe UI", 9, "bold"))

        # 顶部
        head = ttk.Frame(root); head.place(x=16, y=12, width=668, height=24)
        ttk.Label(head, text="SR_DMM 授权工具", style="H1.TLabel").pack(side="left")
        self.state = ttk.Label(head, text="就绪", style="Field.TLabel"); self.state.pack(side="right")

        def section(y, title):
            ttk.Label(root, text=title, style="Sec.TLabel").place(x=16, y=y, width=120, height=18)
            sep = ttk.Separator(root, orient="horizontal"); sep.place(x=16, y=y+18, width=668)

        def label(x, y, text, w=64):
            ttk.Label(root, text=text, style="Field.TLabel").place(x=x, y=y, width=w, height=16)

        # 密钥
        section(44, "密钥")
        label(16, 70, "私钥")
        self.priv = ttk.Entry(root); self.priv.place(x=76, y=66, width=468, height=24)
        try:
            _kp = os.path.join(os.path.expanduser("~"), ".srdmm", "sign_key.txt")
            if os.path.exists(_kp):
                _v = open(_kp, encoding="utf-8").read().strip()
                if len(_v) == 64: self.priv.insert(0, _v)
        except Exception:
            pass
        ttk.Button(root, text="生成", width=8, command=self.gen_key).place(x=552, y=66, width=60, height=24)

        # 客户
        section(100, "客户")
        label(16, 126, "用户", 40)
        self.sub = ttk.Entry(root); self.sub.place(x=60, y=122, width=250, height=24)
        label(322, 126, "等级", 40)
        self.tier = ttk.Combobox(root, state="readonly", values=["BASIC", "PRO", "RS"])
        self.tier.set("PRO"); self.tier.place(x=366, y=122, width=90, height=24)
        label(16, 156, "备注", 40)
        self.note = ttk.Entry(root); self.note.place(x=60, y=152, width=624, height=24)

        # 设备
        section(186, "设备")
        label(16, 212, "模式", 40)
        self.mode = ttk.Combobox(root, state="readonly", values=["指定", "无"])
        self.mode.set("指定"); self.mode.place(x=60, y=208, width=80, height=24)
        self.mode.bind("<<ComboboxSelected>>", self.on_mode)
        label(152, 212, "指纹(16 位)", 90)
        self.hw = ttk.Entry(root); self.hw.place(x=246, y=208, width=180, height=24)
        self.hw.configure(state="disabled")
        self.hint = ttk.Label(root, text="指定：需填 16 位指纹", style="Field.TLabel")
        self.hint.place(x=436, y=212, width=248, height=18)

        # 有效期
        section(242, "有效期")
        label(16, 268, "天数", 40)
        self.days = ttk.Spinbox(root, from_=1, to=36500, width=6, command=self.on_days)
        self.days.set("30"); self.days.place(x=60, y=264, width=60, height=24)
        label(130, 268, "到期日", 50)
        self.exp = ttk.Entry(root); self.exp.place(x=184, y=264, width=110, height=24)
        self.exp.insert(0, (date.today()+timedelta(days=30)).isoformat())
        qx = 304
        for txt, kind in (("一天",1), ("一周",7), ("一月",30), ("一年",365), ("永久",0)):
            ttk.Button(root, text=txt, style="Quick.TButton",
                       command=lambda k=kind: self.quick(k)).place(x=qx, y=264, width=52, height=24)
            qx += 58
        self.preview = ttk.Label(root, text="", style="Field.TLabel")
        self.preview.place(x=16, y=294, width=668, height=18)

        # 操作
        ttk.Button(root, text="生成许可证", style="Accent.TButton", command=self.gen_lic)\
            .place(x=16, y=320, width=110, height=28)
        ttk.Button(root, text="打包 zip", command=self.pack_zip).place(x=134, y=320, width=90, height=28)
        ttk.Button(root, text="打开目录", command=self.open_dir).place(x=232, y=320, width=90, height=28)

        # 日志
        self.log = tk.Text(root, relief="sunken", bd=1,
                           font=("Consolas", 9), wrap="word")
        self.log.place(x=16, y=358, width=668, height=126)
        for tag, col in (("ok", OK), ("err", ERR), ("dim", DIM), ("warn", WARN)):
            self.log.tag_config(tag, foreground=col)

        for w in (self.sub, self.note, self.hw, self.exp):
            w.bind("<KeyRelease>", lambda e: self.refresh())
        self.refresh()

    # ---------- helpers ----------
    def info(self, s, tag=None):
        self.log.insert("end", s + "\n", tag or ()); self.log.see("end")

    def on_mode(self, _=None):
        need = self.mode.get() == "指定"
        self.hw.configure(state="normal" if need else "disabled")
        if not need: self.hw.delete(0, "end")
        self.hint.configure(text="指定：需填 16 位指纹" if need else "无：不校验指纹（不防复制）")
        self.refresh()

    def on_days(self):
        try: self.set_days(int(self.days.get()))
        except Exception: pass

    def quick(self, kind):
        if kind == 0:
            self.perm_exp = True
            self.days.configure(state="disabled"); self.exp.configure(state="disabled")
            self.exp.delete(0, "end"); self.exp.insert(0, PERM)
        else:
            self.perm_exp = False
            self.days.configure(state="normal"); self.exp.configure(state="normal")
            self.set_days(kind)
        self.refresh()

    def set_days(self, days):
        self.days.set(str(days)); self.exp.delete(0, "end")
        self.exp.insert(0, (date.today() + timedelta(days=days)).isoformat())
        self.refresh()

    def is_perm(self): return getattr(self, "perm_exp", False) or self.exp.get().strip() == PERM

    def refresh(self):
        if self.is_perm():
            self.preview.configure(text="有效期：永久", foreground=OK)
            self.state.configure(text="永久"); return
        e = self.exp.get().strip()
        if not re.fullmatch(r"\d{4}-\d{2}-\d{2}", e):
            self.preview.configure(text="到期日格式应为 YYYY-MM-DD", foreground=ERR); return
        try: dd = date.fromisoformat(e)
        except ValueError:
            self.preview.configure(text="到期日不是合法日期", foreground=ERR); return
        delta = (dd - date.today()).days
        if delta < 0:
            self.preview.configure(text="到期日早于今天", foreground=ERR)
        else:
            self.preview.configure(text="有效期：%s（剩 %d 天）" % (e, delta),
                                   foreground=OK if delta > 7 else WARN)
        self.state.configure(text="就绪")

    # ---------- actions ----------
    def gen_key(self):
        sk = os.urandom(32)
        self.priv.delete(0, "end"); self.priv.insert(0, sk.hex())
        d = os.path.join(os.path.expanduser("~"), ".srdmm")
        try:
            os.makedirs(d, exist_ok=True)
            # 审查 R-18：覆盖前先备份旧钥，避免误点"生成"导致已发许可证无法续签
            _kp = os.path.join(d, "sign_key.txt")
            if os.path.exists(_kp):
                import shutil, datetime
                _bak = _kp + ".bak." + datetime.datetime.now().strftime("%Y%m%d_%H%M%S")
                shutil.copy2(_kp, _bak)
                self.info("旧私钥已备份为 " + os.path.basename(_bak), "ok")
            open(_kp, "w", encoding="utf-8").write(sk.hex())
            self.info("新私钥已写入 " + _kp, "ok")
            self.info("注意：换钥后需重新编译客户端（公钥内置）", "warn")
        except Exception as e:
            self.info("私钥保存失败：" + str(e), "err")
        self.info("公钥: " + base64.b64encode(publickey(sk)).decode(), "ok")

    def validate(self):
        priv = self.priv.get().strip()
        if not re.fullmatch(r"[0-9a-fA-F]{64}", priv): return None, "私钥必须是 64 位十六进制"
        sub = self.sub.get().strip()
        if not sub: return None, "用户不能为空"
        if re.search(r"[|\r\n]", sub): return None, "用户不能包含 | 或换行"
        mode = {"指定":"specified", "无":"none"}[self.mode.get()]
        hw = self.hw.get().strip().upper()
        if mode == "specified":
            if not re.fullmatch(r"[0-9A-F]{16}", hw): return None, "指定模式需填 16 位十六进制指纹"
        else: hw = ""
        if self.is_perm():
            exp = PERM
        else:
            exp = self.exp.get().strip()
            if not re.fullmatch(r"\d{4}-\d{2}-\d{2}", exp): return None, "到期日格式必须是 YYYY-MM-DD"
            try: dd = date.fromisoformat(exp)
            except ValueError: return None, "到期日不是合法日期"
            if dd < date.today(): return None, "到期日不能早于今天"
            try: days = int(self.days.get())
            except ValueError: return None, "天数必须是数字"
            if days < 1 or days > 36500: return None, "天数必须在 1~36500 之间"
            if (dd - date.today()).days != days: return None, "到期日与天数不一致"
        note = self.note.get().strip()
        if re.search(r"[|\r\n]", note): return None, "备注不能包含 | 或换行"
        return {"sub": sub, "exp": exp, "hw": hw, "note": note,
                "tier": self.tier.get().strip().upper(), "mode": mode}, None

    def gen_lic(self):
        fields, err = self.validate()
        if err: self.info("✗ " + err, "err"); return
        path = filedialog.asksaveasfilename(defaultextension=".lic", initialfile="license.lic",
                                            filetypes=[("License","*.lic")])
        if not path: return
        pk, payload = write_license(self.priv.get().strip(), fields, path)
        # 备份到用户目录，避免重建/更新后丢失
        try:
            bdir = os.path.join(os.path.expanduser("~"), ".srdmm")
            os.makedirs(bdir, exist_ok=True)
            import shutil as _sh
            _sh.copy2(path, os.path.join(bdir, "license.lic"))
            self.info("已备份到 " + os.path.join(bdir, "license.lic"), "ok")
        except Exception as _e:
            self.info("备份失败：" + str(_e), "warn")
        srdmm_backup = True
        self.state.configure(text="已生成")
        self.info("✓ " + path, "ok"); self.info("载荷: " + payload, "dim")

    def pack_zip(self):
        lic = filedialog.askopenfilename(title="选择 license.lic", filetypes=[("License","*.lic")])
        if not lic: return
        base = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
        exe, dll = os.path.join(base,"build","SR_DMM.exe"), os.path.join(base,"build","SR_DMM.dll")
        if not (os.path.exists(exe) and os.path.exists(dll)):
            self.info("✗ 找不到 build\\SR_DMM.exe 或 SR_DMM.dll", "err"); return
        out = filedialog.asksaveasfilename(defaultextension=".zip",
                                           initialfile="SR_DMM_%s.zip" % (self.sub.get().strip() or "客户"))
        if not out: return
        with zipfile.ZipFile(out,"w",zipfile.ZIP_DEFLATED) as z:
            z.write(exe,"SR_DMM.exe"); z.write(dll,"SR_DMM.dll"); z.write(lic,"license.lic")

        self.info("✓ " + out, "ok")

    def open_dir(self):
        base = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
        os.startfile(os.path.join(base,"build"))

if __name__ == "__main__":
    r = tk.Tk(); App(r); r.mainloop()
