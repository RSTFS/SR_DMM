# tools/check_hook_rva.py —— hook RVA 共享桩黑名单校验
# 依据：dump 证据包 §B.3「8 个编译器常量桩被 14,467 个方法声明共用」
# 目的：hook 到共享桩等于什么都没做，构建期就拦下来。
import io, os, re, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# 已知共享桩 RVA（来自 dump 实测，见 docs/analysis/权威dump证据包.md）
STUBS = {
    0x5106E0: '.ctor 空实现桩（6,262 次）',
    0x517890: '无参构造桩（1,840 次）',
    0x5106F0: '通用桩（1,597 次）',
    0x525680: '通用桩（1,389 次）',
    0x51DB50: '通用桩（999 次）',
    0x510860: 'return false 默认 getter（648 次）',
    0x510850: 'get_IsReliable（472 次）',
    0x2D66840: 'LMNEvent_Rsp* 共享桩（260 次）',
}

sources = []
for d in ('src/dll', 'src/gui'):
    p = os.path.join(ROOT, d)
    if os.path.isdir(p):
        for n in os.listdir(p):
            if n.endswith(('.cpp', '.h')):
                sources.append(os.path.join(p, n))

fails = []
for p in sources:
    with io.open(p, encoding='utf-8', errors='ignore') as f:
        txt = f.read()
    for m in re.finditer(r'(?:InstallDetour|ForceTrue|ForceReturn|WriteRva)\s*\(\s*0x([0-9A-Fa-f]{6,8})', txt):
        rva = int(m.group(1), 16)
        if rva in STUBS:
            fails.append('%s: hook 到共享桩 0x%X（%s）' % (os.path.basename(p), rva, STUBS[rva]))

if fails:
    print('[HOOK-RVA] FAIL')
    for x in fails:
        print('   -', x)
    sys.exit(1)
print('[HOOK-RVA] ok')
sys.exit(0)
