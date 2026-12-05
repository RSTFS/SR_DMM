import io
p = 'D:/RS_TFS/AA/SR_DMM/src/dll/dm_feature_io.cpp'
lines = io.open(p, encoding='utf-8').read().split('\n')

# 1) 取出 helper 块
a = next(i for i, l in enumerate(lines) if '// \u5b50\u5bf9\u8c61\u5408\u6cd5\u6027' in l)
b = a
while not lines[b].startswith('}'):
    b += 1
block = lines[a:b+1]
del lines[a:b+1]

# 2) 插到最后一个 #include 之后
inc = max(i for i, l in enumerate(lines) if l.startswith('#include'))
lines = lines[:inc+1] + ['#include "dm_ptr_internal.h"', ''] + block + [''] + lines[inc+1:]
io.open(p, 'w', encoding='utf-8').write('\n'.join(lines))
print('moved, inc at', inc)
