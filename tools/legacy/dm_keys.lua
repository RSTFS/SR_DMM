-- dm_keys.lua - dmmdzz EncFloat / EncInt / EncBool 读写（Cheat Engine）
-- 依据: analysis/深度分析_v2.md §4（EncFloat.Dec RVA 0x2F011C0）
-- 用法: 在 CE 的 Lua 引擎里执行本文件，然后
--   dm.SetPlayerObj(0x12345678)        -- 玩家对象地址（F3 ESP 或指针扫描得到）
--   print(dm.ReadLife())               -- 打印血量
--   dm.WriteSpeed(12.0)                -- 写移动速度
-- 硬编码槽位：GameAssembly + 0x60BBE90 = KeyFactory 的 Il2CppClass*

dm = {}

local base = getAddress("GameAssembly.dll")
local SLOT_KEYFACTORY = 0x60BBE90      -- RVA: mov eax,[0x160bbe90] 里的槽位
local CLASS_STATIC   = 0x5C
local ARR_LENGTH     = 0x0C
local ARR_DATA       = 0x10

local function buildKeys()
  local klass = readInteger(base + SLOT_KEYFACTORY)
  if klass == nil or klass == 0 then return false end
  local sf = readInteger(klass + CLASS_STATIC)
  if sf == nil or sf == 0 then return false end
  local maxIdx = readByte(sf)
  local arr = readInteger(sf + 0x0C)
  if arr == nil or arr == 0 then return false end
  dm.maxIndex = maxIdx
  dm.keysPtr  = readInteger(arr + ARR_DATA)
  dm.keyCount = readInteger(arr + ARR_LENGTH)
  dm.staticFields = sf
  return true
end

if not buildKeys() then print("[dm] KeyFactory 未就绪（游戏还没初始化加密模块？）") end

function dm.reload() return buildKeys() end

local function bitsToFloat(raw)
  local bytes = {}
  for i = 0, 3 do bytes[i + 1] = (raw >> (i * 8)) & 0xFF end
  return byteTableToFloat(bytes)
end

local function floatToBits(f)
  local b = floatToByteTable(f)
  local raw = 0
  for i = 1, 4 do raw = raw | (b[i] << ((i - 1) * 8)) end
  return raw
end

-- EncFloat { uint32 raw; byte keyIndex; }
function dm.DecFloat(addr)
  local raw = readInteger(addr)
  local idx = readByte(addr + 4)
  if raw == 0 and idx == 0 then return 0.0 end
  local key = readInteger(dm.keysPtr + idx * 4)
  return bitsToFloat(raw ~ key)
end

function dm.EncFloat(addr, value)
  local idx = (readByte(addr + 4) + 1) % dm.maxIndex
  local key = readInteger(dm.keysPtr + idx * 4)
  writeInteger(addr, floatToBits(value) ~ key)
  writeByte(addr + 4, idx)
end

-- EncInt { int32 raw; byte keyIndex; }
function dm.DecInt(addr)
  local raw = readInteger(addr)
  local idx = readByte(addr + 4)
  return raw ~ readInteger(dm.keysPtr + idx * 4)
end

function dm.EncInt(addr, value)
  local idx = (readByte(addr + 4) + 1) % dm.maxIndex
  writeInteger(addr, value ~ readInteger(dm.keysPtr + idx * 4))
  writeByte(addr + 4, idx)
end

-- EncBool { byte raw; byte encKey }
function dm.DecBool(addr)
  return (readByte(addr) ~ readByte(addr + 1)) == 0x80
end

-- ---------------------------------------------------------------------------
-- 玩家对象上的便捷入口（偏移见 dm_enc.h / 分析文档 §5）
-- ---------------------------------------------------------------------------
local PC_BATTLE = 0xA4
local PC_MOVE   = 0x9C
local PC_VIEW   = 0xA0
local BAT_LIFE  = 0x10
local BAT_MAX   = 0x18
local MOV_SPEED = 0x08
local VIEW_FOG  = 0x10

function dm.SetPlayerObj(addr) dm.player = addr end

local function deref(addr, off)
  local p = readInteger(addr + off)
  return (p and p ~= 0) and p or nil
end

function dm.ReadLife()
  local bp = deref(dm.player, PC_BATTLE); if not bp then return nil end
  return dm.DecFloat(bp + BAT_LIFE)
end

function dm.WriteLife(v)
  local bp = deref(dm.player, PC_BATTLE); if not bp then return nil end
  dm.EncFloat(bp + BAT_LIFE, v)
end

function dm.ReadSpeed()
  local mp = deref(dm.player, PC_MOVE); if not mp then return nil end
  return dm.DecFloat(mp + MOV_SPEED)
end

function dm.WriteSpeed(v)
  local mp = deref(dm.player, PC_MOVE); if not mp then return nil end
  dm.EncFloat(mp + MOV_SPEED, v)
end

function dm.ReadFog()
  local vp = deref(dm.player, PC_VIEW); if not vp then return nil end
  return dm.DecFloat(vp + VIEW_FOG)
end

function dm.WriteFog(v)
  local vp = deref(dm.player, PC_VIEW); if not vp then return nil end
  dm.EncFloat(vp + VIEW_FOG, v)
end

print(string.format("[dm] maxIndex=%s keyCount=%s keys=%X", tostring(dm.maxIndex), tostring(dm.keyCount), dm.keysPtr or 0))
