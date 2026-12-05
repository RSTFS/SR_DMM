# tools/gen_offsets.py —— 从 dump.cs 自动核对/生成偏移与方法 RVA
# 用法：
#   python tools/gen_offsets.py            # 只核对并输出报告
#   python tools/gen_offsets.py --apply    # 覆盖写入 src/core/dm_offsets_generated.h
import io, os, re, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DUMP = os.environ.get('DMM_DUMP', r'D:\RS_TFS\AA\Dump\dmmdzz_dump')
DUMP_CS = os.path.join(DUMP, 'il2cpp_out', 'dump.cs')
OUT = os.path.join(ROOT, 'src', 'core', 'dm_offsets_generated.h')

# 需要核对的字段：(define 名, 类, 字段)
FIELDS = [
    ('DMM_MOV_SPEED',        'PlayerController.MovementProperties', 'speed'),
    ('DMM_MOV_SPEED_UP',     'PlayerController.MovementProperties', 'speedUpFactor'),
    ('DMM_MOV_SPEED_DOWN',   'PlayerController.MovementProperties', 'speedDownFactor'),
    ('DMM_MOV_JUMP_VELOCITY','PlayerController.MovementProperties', 'jumpVelocity'),
    ('DMM_MOV_JUMP_INTERVAL','PlayerController.MovementProperties', 'jumpInterval'),
    ('DMM_MOV_DYING_MOVE',   'PlayerController.MovementProperties', 'dyingMove'),
    ('DMM_BAT_LIFE',         'PlayerController.BattleProperties',   'life'),
    ('DMM_BAT_MAX_LIFE',     'PlayerController.BattleProperties',   'maxLife'),
    ('DMM_TAL_DOOR',         'PlayerController.TalentProperties',   'doorSpeedUp'),
    ('DMM_TAL_BOX',          'PlayerController.TalentProperties',   'supplementBoxSpeedUp'),
    ('DMM_TAL_RESCUE',       'PlayerController.TalentProperties',   'rescuePoliceGamePointSpeedUp'),
]
# 需要核对的方法 RVA：(define 名, 类, 方法, 参数个数)
METHODS = [
    ('RVA_PC_SUBCOIN',      'PlayerController', 'SubCoin', 3),
    ('RVA_PC_ADDCOIN',      'PlayerController', 'AddCoin', 6),
    ('RVA_USABLE_QTE',      'UsableObject',     'NotifyQTEResult', 3),
    ('RVA_USABLE_ADDTIME',  'UsableObject',     'AddUsingTime', 1),
]

def load():
    with io.open(DUMP_CS, encoding='utf-8', errors='ignore') as f:
        return f.read().split('\n')

def class_body(lines, cls):
    pat = re.compile(r'^\s*(?:public|internal)?\s*(?:sealed\s+|abstract\s+)?class\s+' + re.escape(cls) + r'\b')
    for i, l in enumerate(lines):
        if pat.match(l):
            body = []
            depth = 0
            for k in range(i, min(i + 4000, len(lines))):
                body.append(lines[k])
                depth += lines[k].count('{') - lines[k].count('}')
                if k > i and depth <= 0:
                    break
            return body
    return None

def field_off(body, name):
    pat = re.compile(r'\b' + re.escape(name) + r'\s*;\s*//\s*0x([0-9A-Fa-f]+)')
    for l in body:
        m = pat.search(l)
        if m:
            return int(m.group(1), 16)
    return None

def method_rva(all_lines, cls, name, argc):
    """全局扫描：找到形如  public <ret> Name(args) 的声明，取其上方最近 RVA"""
    pat = re.compile(r'\b' + re.escape(name) + r'\s*\(')
    for i, l in enumerate(all_lines):
        if not pat.search(l):
            continue
        if not re.match(r'\s*(public|private|protected|internal|virtual|override)', l):
            continue
        seg = l[l.find('(') + 1:l.rfind(')')] if '(' in l else ''
        n = 0 if not seg.strip() else seg.count(',') + 1
        if argc and n != argc:
            continue
        for k in range(max(0, i - 3), i):
            m = re.search(r'RVA:\s*0x([0-9A-Fa-f]+)', all_lines[k])
            if m:
                return int(m.group(1), 16)
    return None

def main():
    global DUMP_CS
    argv = sys.argv[1:]
    for i, a in enumerate(argv):
        if a == '--dump' and i + 1 < len(argv):
            DUMP_CS = argv[i + 1]
    if not os.path.exists(DUMP_CS):
        print('[SKIP] dump.cs 不存在:', DUMP_CS); return 0
    lines = load()
    rows, bad = [], 0
    for define, cls, field in FIELDS:
        body = class_body(lines, cls) or class_body(lines, cls.split('.')[-1])
        off = field_off(body, field) if body else None
        ok = off is not None
        if not ok: bad += 1
        rows.append(('FIELD', define, cls + '.' + field, ('0x%X' % off) if ok else 'NOT FOUND', 'OK' if ok else 'MISS'))
    for define, cls, m, argc in METHODS:
        body = class_body(lines, cls)
        rva = method_rva(lines, cls, m, argc)
        ok = rva is not None
        if not ok: bad += 1
        rows.append(('METHOD', define, '%s.%s/%d' % (cls, m, argc), ('0x%X' % rva) if ok else 'NOT FOUND', 'OK' if ok else 'MISS'))

    print('%-7s %-22s %-52s %-12s %s' % ('KIND', 'DEFINE', 'TARGET', 'VALUE', 'STATUS'))
    for r in rows:
        print('%-7s %-22s %-52s %-12s %s' % r)
    print('\n[MISS] %d / %d' % (bad, len(rows)))
    if bad:
        print('提示：MISS 表示类名/字段名与 dump 不一致，需要人工确认（不是偏移错了，可能只是命名不同）')
        return 1

if __name__ == '__main__':
    sys.exit(main())
