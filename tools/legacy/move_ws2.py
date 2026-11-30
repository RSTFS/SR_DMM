import io
p = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_cheat.cpp"
c = io.open(p, encoding='utf-8').read()

start = c.index("// 真实函数统一从 ws2_32 导出解析")
end = c.index("static PFN_send     g_o_send = nullptr;", start) + len("static PFN_send     g_o_send = nullptr;\n")
block = c[start:end]
c = c[:start] + c[end:]

anchor = "static PFN_WSARecv  g_o_WSARecv = nullptr;"
i = c.index(anchor) + len(anchor)
c = c[:i] + "\n" + block + c[i:]
io.open(p, 'w', encoding='utf-8').write(c)
print("EnsureWs2 relocated")
