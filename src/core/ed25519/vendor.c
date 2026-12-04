// vendor.c - 把 orlp/ed25519 的源码作为单个翻译单元编译。
// 目的：第三方 C 代码在 /W3 /WX 下会产生大量告警，这里统一降级为 /W0 边界。
#pragma warning(push, 0)
#include "add_scalar.c"
#include "fe.c"
#include "ge.c"
#include "key_exchange.c"
#include "keypair.c"
#include "sc.c"
#include "seed.c"
#include "sha512.c"
#include "sign.c"
#include "verify.c"
#pragma warning(pop)
