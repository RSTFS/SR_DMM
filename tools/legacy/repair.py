import io
p = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_cheat.cpp"
lines = io.open(p, encoding='utf-8').read().split('\n')
# 第 508 行（索引 507）是完整副本的起点
cut = 507
assert lines[cut].startswith('/ dm_cheat.cpp'), lines[cut][:40]
body = lines[cut:]
body[0] = '// dm_cheat.cpp - 注入件主流程（指针模式，不调用任何 il2cpp API）'
io.open(p, 'w', encoding='utf-8').write('\n'.join(body))
print("repaired lines:", len(body))
