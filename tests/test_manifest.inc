// tests/test_manifest.inc —— Manifest 解析与版本匹配（M4）
// 单独成文件，避免在主测试文件里做多层转义。
static void test_manifest() {
    char path[MAX_PATH] = { 0 };
    GetTempPathA(MAX_PATH, path);
    strcat_s(path, "srdmm_test.manifest");

    FILE* f = nullptr;
    if (fopen_s(&f, path, "w") == 0 && f) {
        fputs("[meta]\n"
              "gameVersion=9.9.9\n"
              "gaSizeOfImage=0x1000\n"
              "gaTimeDateStamp=0xABCD\n"
              "[fields]\n"
              "PlayerController.MovementProperties.speed=0x8:1\n"
              "[methods]\n"
              "UsableObject.NotifyQTEResult/3=0x16B87E0:1\n", f);
        fclose(f);
    }

    manifest::State st = manifest::Load(path);
    CHECK(st == manifest::M_OK);
    CHECK(manifest::FieldCount() == 1);
    CHECK(manifest::MethodCount() == 1);
    CHECK(strcmp(manifest::GameVersion(), "9.9.9") == 0);

    bool ok = false;
    CHECK(manifest::FieldOffset("PlayerController.MovementProperties.speed", &ok) == 0x8 && ok);
    ok = false;
    CHECK(manifest::FieldOffset("nosuch.field", &ok) == 0 && !ok);
    ok = false;
    CHECK(manifest::MethodRva("UsableObject.NotifyQTEResult/3", &ok) == 0x16B87E0 && ok);

    manifest::Identity good = { 0x1000, 0xABCD, 0 };
    CHECK(manifest::Check(good) == manifest::M_OK);

    // 游戏更新后标识变化 -> MISMATCH（运行时据此降为只读）
    manifest::Identity bad = { 0x2000, 0xABCD, 0 };
    CHECK(manifest::Check(bad) == manifest::M_MISMATCH);

    DeleteFileA(path);
    CHECK(manifest::Load(path) == manifest::M_NONE);
}
