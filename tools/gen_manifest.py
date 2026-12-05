# -*- coding: utf-8 -*-
"""gen_manifest.py - 从 dump.cs 生成 SR_DMM.manifest

审查 M4：版本化元数据。Manifest 记录游戏标识与字段/方法偏移，
运行时不匹配则只读。

用法：
  python tools/gen_manifest.py                       # 默认 dump 路径，输出 build/SR_DMM.manifest
  python tools/gen_manifest.py --dump <path> --out <path> --game-version <ver>
"""
import argparse, io, os, re, struct, sys, datetime

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DEF_DUMP = os.path.join(os.path.dirname(ROOT), 'Dump', 'dmmdzz_dump', 'il2cpp_out', 'dump.cs')

FIELDS = [
    ('PlayerController.MovementProperties.speed',            'PlayerController.MovementProperties', 'speed'),
    ('PlayerController.MovementProperties.speedUpFactor',    'PlayerController.MovementProperties', 'speedUpFactor'),
    ('PlayerController.MovementProperties.speedDownFactor',  'PlayerController.MovementProperties', 'speedDownFactor'),
    ('PlayerController.MovementProperties.jumpVelocity',     'PlayerController.MovementProperties', 'jumpVelocity'),
    ('PlayerController.MovementProperties.jumpInterval',     'PlayerController.MovementProperties', 'jumpInterval'),
    ('PlayerController.MovementProperties.dyingMove',        'PlayerController.MovementProperties', 'dyingMove'),
    ('PlayerController.BattleProperties.life',               'PlayerController.BattleProperties',   'life'),
    ('PlayerController.BattleProperties.maxLife',            'PlayerController.BattleProperties',   'maxLife'),
    ('PlayerController.TalentProperties.doorSpeedUp',        'PlayerController.TalentProperties',   'doorSpeedUp'),
    ('PlayerController.UsableObject.m_TimeComsuption',       'UsableObject',                        'm_TimeComsuption'),
    ('PlayerController.UsableObject.m_MinUsingTimeLimit',    'UsableObject',                        'm_MinUsingTimeLimit'),
]

METHODS = [
    ('UsableObject.NotifyQTEResult/3',  'UsableObject',     'NotifyQTEResult', 3),
    ('UsableObject.AddUsingTime/1',     'UsableObject',     'AddUsingTime',    1),
    ('PlayerController.SubCoin/3',      'PlayerController', 'SubCoin',         3),
]

def load(path):
    with io.open(path, encoding='utf-8', errors='ignore') as f:
        return f.read().split('\n')

def class_bodies(lines, cls):
    """同名类可能多处定义（dump 中有空壳和真实定义），全部返回"""
    pat = re.compile(r'^\s*(?:public|internal)?\s*(?:sealed\s+|abstract\s+)?class\s+' + re.escape(cls) + r'\b')
    out = []
    for i, l in enumerate(lines):
        if not pat.match(l):
            continue
        body, depth = [], 0
        for k in range(i, min(i + 4000, len(lines))):
            body.append(lines[k])
            depth += lines[k].count('{') - lines[k].count('}')
            if k > i and depth <= 0:
                break
        out.append(body)
    return out

def field_off(bodies, name):
    pat = re.compile(r'\b' + re.escape(name) + r'\s*;\s*//\s*0x([0-9A-Fa-f]+)')
    for body in (bodies or []):
        for l in body:
            m = pat.search(l)
            if m:
                return int(m.group(1), 16)
    return None

def method_rva(lines, name, argc):
    pat = re.compile(r'\b' + re.escape(name) + r'\s*\(')
    for i, l in enumerate(lines):
        if not pat.search(l):
            continue
        if not re.match(r'\s*(public|private|protected|internal|virtual|override)', l):
            continue
        seg = l[l.find('(') + 1:l.rfind(')')] if '(' in l else ''
        n = 0 if not seg.strip() else seg.count(',') + 1
        if argc and n != argc:
            continue
        for k in range(max(0, i - 3), i):
            m = re.search(r'RVA:\s*0x([0-9A-Fa-f]+)', lines[k])
            if m:
                return int(m.group(1), 16)
    return None

def pe_identity(path):
    """读 PE 头：SizeOfImage / TimeDateStamp / CheckSum"""
    try:
        with open(path, 'rb') as f:
            d = f.read(0x400)
    except Exception:
        return None
    if len(d) < 0x100 or d[:2] != b'MZ':
        return None
    e_lfanew = struct.unpack_from('<I', d, 0x3C)[0]
    if e_lfanew + 0x60 > len(d) or d[e_lfanew:e_lfanew+4] != b'PE\0\0':
        return None
    tds = struct.unpack_from('<I', d, e_lfanew + 8)[0]
    opt = e_lfanew + 24
    size_of_image = struct.unpack_from('<I', d, opt + 56)[0]
    checksum = struct.unpack_from('<I', d, opt + 64)[0]
    return size_of_image, tds, checksum

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--dump', default=DEF_DUMP)
    ap.add_argument('--out', default=os.path.join(ROOT, 'build', 'SR_DMM.manifest'))
    ap.add_argument('--game-version', default='unknown')
    ap.add_argument('--ga', default=r'D:\CC\GameAssembly.dll', help='可选：直接读 GameAssembly.dll 的 PE 标识')
    a = ap.parse_args()

    if not os.path.exists(a.dump):
        print('[SKIP] dump.cs 不存在:', a.dump)
        return 0

    lines = load(a.dump)
    out = []
    out.append('# SR_DMM manifest v1（自动生成，不要手改）')
    out.append('[meta]')
    out.append('format=1')
    out.append('gameVersion=%s' % a.game_version)

    ident = pe_identity(a.ga) if a.ga else None
    if ident:
        out.append('gaSizeOfImage=0x%X' % ident[0])
        out.append('gaTimeDateStamp=0x%X' % ident[1])
        out.append('gaChecksum=0x%X' % ident[2])
    else:
        out.append('# 未读到 GameAssembly.dll，标识留空（运行时不做标识比对）')
    out.append('generatedBy=gen_manifest.py 1.0')
    out.append('generatedAt=%s' % datetime.datetime.now().strftime('%Y-%m-%d %H:%M:%S'))

    out.append('')
    out.append('[fields]')
    fmiss = 0
    for key, cls, field in FIELDS:
        # dump 里嵌套类的声明形式是全名：'public class PlayerController.MovementProperties'
        bodies = class_bodies(lines, cls) or class_bodies(lines, cls.split('.')[-1])
        off = field_off(bodies, field)
        if off is None:
            out.append('# MISS %s' % key)
            fmiss += 1
        else:
            out.append('%s=0x%X:1' % (key, off))

    out.append('')
    out.append('[methods]')
    mmiss = 0
    for key, cls, m, argc in METHODS:
        rva = method_rva(lines, m, argc)
        if rva is None:
            out.append('# MISS %s' % key)
            mmiss += 1
        else:
            out.append('%s=0x%X:1' % (key, rva))

    os.makedirs(os.path.dirname(a.out), exist_ok=True)
    with io.open(a.out, 'w', encoding='utf-8', newline='\n') as f:
        f.write('\n'.join(out) + '\n')

    print('[MANIFEST] 已写入 %s' % a.out)
    print('  字段 %d 方法 %d，MISS 字段 %d 方法 %d'
          % (len(FIELDS) - fmiss, len(METHODS) - mmiss, fmiss, mmiss))
    return 1 if (fmiss or mmiss) else 0

if __name__ == '__main__':
    sys.exit(main())
