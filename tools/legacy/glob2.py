import io
p = "D:/RS_TFS/AA/SR_DMM/src/dll/dm_cheat.cpp"
c = io.open(p, encoding='utf-8').read()
c = c.replace("static PFN_sendto   g_o_sendto = nullptr;",
              "static PFN_send     g_o_send = nullptr;\nstatic PFN_sendto   g_o_sendto = nullptr;")
io.open(p, 'w', encoding='utf-8').write(c)
print("globals restored; g_o_send count:", c.count("static PFN_send     g_o_send"))
