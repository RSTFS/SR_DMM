import io
p = "D:/RS_TFS/AA/SR_DMM/src/gui/SR_DMM.cpp"
g = io.open(p, encoding='utf-8').read()
g = g.replace('''    wchar_t dll[MAX_PATH] = { 0 };
    _snwprintf_s(dll, _countof(dll) - 1, L"%s\\\\%s", RunDirW(), L"SR_DMM.dll");''',
'''    char dll[MAX_PATH] = { 0 };
    _snprintf_s(dll, sizeof(dll), _TRUNCATE, "%s\\\\SR_DMM.dll", RunDir());''')
io.open(p, 'w', encoding='utf-8').write(g)
print("dll path fixed")
