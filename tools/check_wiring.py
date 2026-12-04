# tools/check_wiring.py —— GUI/DLL 命令接线自检（构建期）
import io, os, re, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
GUI = os.path.join(ROOT, 'src', 'gui', 'SR_DMM.cpp')
SHARED = os.path.join(ROOT, 'src', 'shared', 'dm_shared.h')

def read(p):
    with io.open(p, encoding='utf-8', errors='ignore') as f:
        return f.read()

gui = read(GUI)
shared = read(SHARED)
fails = []

# 1) on[] 必须全量同步（新增开关自动生效，不依赖表格列举）
if 'DMM_MAX_ID; ++id) g_shm->cmd.on' not in gui:
    fails.append('缺少 on[] 全量同步循环：新增开关会静默失效')

# 2) 特征表 -> on[] 同步
if 'g_shm->cmd.on[g_feat[i].id] = g_on[i]' not in gui:
    fails.append('缺少特征表 -> cmd.on 同步')

# 3) 开关持久化
if '"toggles"' not in gui:
    fails.append('开关未持久化（缺少 [toggles] 段）')

# 4) DMM_MAX_ID 定义
m = re.search(r'#define\s+DMM_MAX_ID\s+(\d+)', shared)
if not m:
    fails.append('dm_shared.h 缺少 DMM_MAX_ID')
else:
    maxid = int(m.group(1))
    # 使用到的常量 id 必须在范围内
    for line in gui.splitlines():
        if 'static bool' in line:
            continue
        for mm in re.finditer(r'g_uiOn\[(\d+)\]', line):
            if int(mm.group(1)) >= maxid:
                fails.append('开关 id 越界: ' + mm.group(1))

if fails:
    print('[WIRING] FAIL')
    for f in fails:
        print('   -', f)
    sys.exit(1)
print('[WIRING] ok')
sys.exit(0)
