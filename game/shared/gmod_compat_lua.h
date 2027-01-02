//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: Embedded Garry's Mod Lua Compatibility Layer (shared client/server).
//   Provides FindMetaTable, PhysObj, Entity/Player NW vars & GMod methods,
//   draw.*, lightweight Derma/vgui.*, extended table/string/math/file/util/net,
//   scripted_ents, list, language, spawnmenu, properties, cleanup, duplicator,
//   sound, effects, game, team, cvars, cam, render, and GMod enum constants.
//
//=============================================================================//
#ifndef GMOD_COMPAT_LUA_H
#define GMOD_COMPAT_LUA_H

#ifdef _WIN32
#pragma once
#endif

static const char s_GModCompatLua[] = R"GMOD_LUA(
-- ============================================================================
-- Garry's Mod Compatibility Layer (Client + Server)
-- ============================================================================

-- 1. Core GMod Enum Constants & NULL / bit library
NULL = NULL or setmetatable({
    IsValid = function() return false end,
    EntIndex = function() return -1 end,
    IsPlayer = function() return false end,
    IsNPC = function() return false end,
    IsWeapon = function() return false end,
    IsVehicle = function() return false end,
    IsWorld = function() return false end,
    GetClass = function() return "" end,
    GetPos = function() return Vector and Vector(0,0,0) or {x=0,y=0,z=0} end,
    GetAngles = function() return Angle and Angle(0,0,0) or {p=0,y=0,r=0} end,
    GetVelocity = function() return Vector and Vector(0,0,0) or {x=0,y=0,z=0} end,
    GetTable = function() return {} end,
    GetOwner = function() return NULL end,
    GetActiveWeapon = function() return NULL end,
    GetViewModel = function() return NULL end,
    GetPhysicsObject = function() return NULL end,
}, {
    __index = function() return nil end,
    __tostring = function() return "[NULL Entity]" end
})

if not bit then
    bit = {}
    local function to32(x)
        x = math.floor(tonumber(x) or 0) % 4294967296
        if x < 0 then x = x + 4294967296 end
        return x
    end
    local function bitop(a, b, mode)
        a, b = to32(a), to32(b)
        local res, p = 0, 1
        while a > 0 or b > 0 do
            local ra, rb = a % 2, b % 2
            local bitv = 0
            if mode == 0 then bitv = (ra == 1 and rb == 1) and 1 or 0
            elseif mode == 1 then bitv = (ra == 1 or rb == 1) and 1 or 0
            else bitv = (ra ~= rb) and 1 or 0 end
            if bitv == 1 then res = res + p end
            a = (a - ra) * 0.5; b = (b - rb) * 0.5; p = p * 2
        end
        return res
    end
    function bit.band(a, b, ...)
        local r = bitop(a, b, 0)
        for i = 1, select('#', ...) do r = bitop(r, select(i, ...), 0) end
        return r
    end
    function bit.bor(a, b, ...)
        local r = bitop(a, b, 1)
        for i = 1, select('#', ...) do r = bitop(r, select(i, ...), 1) end
        return r
    end
    function bit.bxor(a, b, ...)
        local r = bitop(a, b, 2)
        for i = 1, select('#', ...) do r = bitop(r, select(i, ...), 2) end
        return r
    end
    function bit.bnot(a) return 4294967295 - to32(a) end
    function bit.lshift(a, n) return to32(to32(a) * (2 ^ (n or 0))) end
    function bit.rshift(a, n) return math.floor(to32(a) / (2 ^ (n or 0))) end
    bit.arshift = bit.rshift
    bit.tobit = to32
end

-- GMod CTakeDamageInfo wrapper constructor for EntityTakeDamage hooks
local _DmgInfoMT = {}
_DmgInfoMT.__index = _DmgInfoMT
function _DmgInfoMT:GetDamage() return self._damage or 0 end
function _DmgInfoMT:SetDamage(v) self._damage = tonumber(v) or 0 end
function _DmgInfoMT:AddDamage(v) self._damage = (self._damage or 0) + (tonumber(v) or 0) end
function _DmgInfoMT:ScaleDamage(s) self._damage = (self._damage or 0) * (tonumber(s) or 1) end
function _DmgInfoMT:GetMaxDamage() return self._maxDamage or self._damage or 0 end
function _DmgInfoMT:SetMaxDamage(v) self._maxDamage = tonumber(v) or 0 end
function _DmgInfoMT:GetDamageType() return self._dmgType or 0 end
function _DmgInfoMT:SetDamageType(t) self._dmgType = tonumber(t) or 0 end
function _DmgInfoMT:IsDamageType(t) return bit.band(self._dmgType or 0, tonumber(t) or 0) ~= 0 end
function _DmgInfoMT:IsExplosionDamage() return self:IsDamageType(DMG_BLAST) end
function _DmgInfoMT:IsBulletDamage() return self:IsDamageType(DMG_BULLET) end
function _DmgInfoMT:IsFallDamage() return self:IsDamageType(DMG_FALL) end
function _DmgInfoMT:GetAttacker() return self._attacker or NULL end
function _DmgInfoMT:SetAttacker(e) self._attacker = e or NULL end
function _DmgInfoMT:GetInflictor() return self._inflictor or NULL end
function _DmgInfoMT:SetInflictor(e) self._inflictor = e or NULL end
function _DmgInfoMT:GetDamageForce() return self._force or Vector(0, 0, 0) end
function _DmgInfoMT:SetDamageForce(v) self._force = v or Vector(0, 0, 0) end
function _DmgInfoMT:GetDamagePosition() return self._pos or Vector(0, 0, 0) end
function _DmgInfoMT:SetDamagePosition(v) self._pos = v or Vector(0, 0, 0) end
function _DmgInfoMT:GetReportedPosition() return self._pos or Vector(0, 0, 0) end
function _DmgInfoMT:SetReportedPosition(v) self._pos = v or Vector(0, 0, 0) end
function _DmgInfoMT:GetAmmoType() return self._ammoType or 0 end
function _DmgInfoMT:SetAmmoType(t) self._ammoType = tonumber(t) or 0 end

function __GModMakeDamageInfo(dmg, dmgType, attackerIdx, inflictorIdx, fx, fy, fz, px, py, pz)
    local function resolveEnt(idx)
        if idx and idx >= 0 and ents and ents.GetByIndex then
            local e = ents.GetByIndex(idx)
            if e ~= nil then return e end
        end
        return NULL
    end
    return setmetatable({
        _damage = dmg or 0,
        _maxDamage = dmg or 0,
        _dmgType = dmgType or 0,
        _attacker = resolveEnt(attackerIdx),
        _inflictor = resolveEnt(inflictorIdx),
        _force = Vector and Vector(fx or 0, fy or 0, fz or 0) or { x=fx or 0, y=fy or 0, z=fz or 0 },
        _pos   = Vector and Vector(px or 0, py or 0, pz or 0) or { x=px or 0, y=py or 0, z=pz or 0 },
        _ammoType = 0,
    }, _DmgInfoMT)
end

function DamageInfo()
    return __GModMakeDamageInfo(0, 0, -1, -1, 0, 0, 0, 0, 0, 0)
end

function tobool(v)
    return v ~= nil and v ~= false and v ~= 0 and v ~= "0" and v ~= "false" and v ~= ""
end

IsFirstTimePredicted = IsFirstTimePredicted or function() return true end

matproxy = matproxy or {}
matproxy.Add = matproxy.Add or function(tbl) end

color_white       = color_white       or (Color and Color(255, 255, 255, 255) or { r=255, g=255, b=255, a=255 })
color_black       = color_black       or (Color and Color(0, 0, 0, 255)       or { r=0,   g=0,   b=0,   a=255 })
color_transparent = color_transparent or (Color and Color(255, 255, 255, 0)   or { r=255, g=255, b=255, a=0   })
vector_origin     = vector_origin     or (Vector and Vector(0, 0, 0) or { x=0, y=0, z=0 })
vector_up         = vector_up         or (Vector and Vector(0, 0, 1) or { x=0, y=0, z=1 })
angle_zero        = angle_zero        or (Angle and Angle(0, 0, 0)   or { p=0, y=0, r=0 })

TEXT_ALIGN_LEFT   = 0
TEXT_ALIGN_CENTER = 1
TEXT_ALIGN_RIGHT  = 2
TEXT_ALIGN_TOP    = 3
TEXT_ALIGN_BOTTOM = 4

NODOCK = 0; FILL = 1; LEFT = 2; RIGHT = 3; TOP = 4; BOTTOM = 5

SOLID_NONE = 0; SOLID_BSP = 1; SOLID_BBOX = 2; SOLID_OBB = 3; SOLID_OBB_YAW = 4; SOLID_CUSTOM = 5; SOLID_VPHYSICS = 6
MOVETYPE_NONE = 0; MOVETYPE_WALK = 2; MOVETYPE_STEP = 3; MOVETYPE_FLY = 4
MOVETYPE_FLYGRAVITY = 5; MOVETYPE_VPHYSICS = 6; MOVETYPE_PUSH = 7; MOVETYPE_NOCLIP = 8; MOVETYPE_OBSERVER = 10
MOVECOLLIDE_DEFAULT = 0; MOVECOLLIDE_FLY_BOUNCE = 1; MOVECOLLIDE_FLY_CUSTOM = 2; MOVECOLLIDE_FLY_SLIDE = 3

COLLISION_GROUP_NONE = 0; COLLISION_GROUP_DEBRIS = 1; COLLISION_GROUP_DEBRIS_TRIGGER = 2
COLLISION_GROUP_INTERACTIVE_DEBRIS = 3; COLLISION_GROUP_INTERACTIVE = 4; COLLISION_GROUP_PLAYER = 5
COLLISION_GROUP_BREAKABLE_GLASS = 6; COLLISION_GROUP_VEHICLE = 7; COLLISION_GROUP_PLAYER_MOVEMENT = 8
COLLISION_GROUP_NPC = 9; COLLISION_GROUP_IN_VEHICLE = 10; COLLISION_GROUP_WEAPON = 11
COLLISION_GROUP_VEHICLE_CLIP = 12; COLLISION_GROUP_PROJECTILE = 13; COLLISION_GROUP_WORLD = 20

MASK_SOLID = 33570827; MASK_PLAYERSOLID = 33636363; MASK_NPCSOLID = 33701899
MASK_OPAQUE = 16513; MASK_VISIBLE = 24705; MASK_SHOT = 1174421507; MASK_SHOT_HULL = 100679691; MASK_ALL = 4294967295
CAP_WEAPON_MELEE_ATTACK1 = 262144; CAP_WEAPON_MELEE_ATTACK2 = 524288
PLAYER_IDLE = 0; PLAYER_WALK = 1; PLAYER_JUMP = 2; PLAYER_SUPERJUMP = 3; PLAYER_DIE = 4; PLAYER_ATTACK1 = 5; PLAYER_RELOAD = 6

RENDERMODE_NORMAL = 0; RENDERMODE_TRANSCOLOR = 1; RENDERMODE_TRANSTEXTURE = 2
RENDERMODE_GLOW = 3; RENDERMODE_TRANSALPHA = 4; RENDERMODE_TRANSADD = 5; RENDERMODE_NONE = 10

FCVAR_NONE = 0; FCVAR_ARCHIVE = 128; FCVAR_NOTIFY = 256; FCVAR_USERINFO = 512
FCVAR_REPLICATED = 8192; FCVAR_CHEAT = 16384; FCVAR_SERVER_CAN_EXECUTE = 268435456

HUD_PRINTNOTIFY = 1; HUD_PRINTCONSOLE = 2; HUD_PRINTTALK = 3; HUD_PRINTCENTER = 4

IN_ATTACK = 1; IN_JUMP = 2; IN_DUCK = 4; IN_FORWARD = 8; IN_BACK = 16; IN_USE = 32
IN_CANCEL = 64; IN_LEFT = 128; IN_RIGHT = 256; IN_MOVELEFT = 512; IN_MOVERIGHT = 1024
IN_ATTACK2 = 2048; IN_RUN = 4096; IN_RELOAD = 8192; IN_ALT1 = 16384; IN_ALT2 = 32768
IN_SPEED = 131072; IN_WALK = 262144; IN_ZOOM = 524288

DMG_GENERIC = 0; DMG_CRUSH = 1; DMG_BULLET = 2; DMG_SLASH = 4; DMG_BURN = 8
DMG_VEHICLE = 16; DMG_FALL = 32; DMG_BLAST = 64; DMG_CLUB = 128; DMG_SHOCK = 256
DMG_SONIC = 512; DMG_ENERGYBEAM = 1024; DMG_DISSOLVE = 67108864; DMG_PHYSGUN = 8388608

CHAN_AUTO = 0; CHAN_WEAPON = 1; CHAN_VOICE = 2; CHAN_ITEM = 3; CHAN_BODY = 4; CHAN_STATIC = 6
SNDLVL_NORM = 75; SNDLVL_GUNFIRE = 140
TEAM_UNASSIGNED = 1001; TEAM_SPECTATOR = 1002

KEY_NONE = 0; KEY_0 = 1; KEY_1 = 2; KEY_2 = 3; KEY_3 = 4; KEY_4 = 5; KEY_5 = 6
KEY_6 = 7; KEY_7 = 8; KEY_8 = 9; KEY_9 = 10; KEY_A = 11; KEY_B = 12; KEY_C = 13
KEY_D = 14; KEY_E = 15; KEY_F = 16; KEY_G = 17; KEY_H = 18; KEY_I = 19; KEY_J = 20
KEY_K = 21; KEY_L = 22; KEY_M = 23; KEY_N = 24; KEY_O = 25; KEY_P = 26; KEY_Q = 27

HITGROUP_GENERIC = 0; HITGROUP_HEAD = 1; HITGROUP_CHEST = 2; HITGROUP_STOMACH = 3
HITGROUP_LEFTARM = 4; HITGROUP_RIGHTARM = 5; HITGROUP_LEFTLEG = 6; HITGROUP_RIGHTLEG = 7; HITGROUP_GEAR = 10

MAT_ANTLION = 65; MAT_BLOODYFLESH = 66; MAT_CONCRETE = 67; MAT_DIRT = 68; MAT_EGGSHELL = 69
MAT_FLESH = 70; MAT_GRATE = 71; MAT_ALIENFLESH = 72; MAT_CLIP = 73; MAT_SNOW = 74; MAT_PLASTIC = 76
MAT_METAL = 77; MAT_SAND = 78; MAT_FOLIAGE = 79; MAT_COMPUTER = 80; MAT_SLOSH = 83; MAT_TILE = 84
MAT_GRASS = 85; MAT_VENT = 86; MAT_WOOD = 87; MAT_DEFAULT = 88; MAT_GLASS = 89; MAT_WARPSHIELD = 90

local _listenedGameEvents = { player_spawn = true, player_death = true, player_hurt = true, player_connect = true, player_disconnect = true }
gameevent = gameevent or {}
gameevent.Listen = function(eventName)
    if type(eventName) == "string" then _listenedGameEvents[eventName] = true end
end
function Player(uid)
    return (LocalPlayer and LocalPlayer()) or (Entity and Entity(1)) or NULL
end
KEY_R = 28; KEY_S = 29; KEY_T = 30; KEY_U = 31; KEY_V = 32; KEY_W = 33; KEY_X = 34
KEY_Y = 35; KEY_Z = 36; KEY_SPACE = 65; KEY_TAB = 67; KEY_ESCAPE = 70
KEY_LSHIFT = 79; KEY_RSHIFT = 80; KEY_LALT = 81; KEY_LCONTROL = 83
MOUSE_LEFT = 107; MOUSE_RIGHT = 108; MOUSE_MIDDLE = 109

ACT_VM_DRAW = ACT_VM_DRAW or 171; ACT_VM_HOLSTER = ACT_VM_HOLSTER or 172; ACT_VM_IDLE = ACT_VM_IDLE or 173
ACT_VM_PULLBACK_HIGH = ACT_VM_PULLBACK_HIGH or 176; ACT_VM_PULLBACK_LOW = ACT_VM_PULLBACK_LOW or 177
ACT_VM_THROW = ACT_VM_THROW or 178; ACT_VM_PRIMARYATTACK = ACT_VM_PRIMARYATTACK or 180
ACT_VM_SECONDARYATTACK = ACT_VM_SECONDARYATTACK or 181; ACT_VM_RELOAD = ACT_VM_RELOAD or 182
ACT_VM_HAULBACK = ACT_VM_HAULBACK or 198

-- 2. Global Helpers
function SinglePlayer() return true end
function IsFirstTimePredicted() return true end
function Sound(path) return tostring(path or "") end
function Model(path) return tostring(path or "") end
function ErrorNoHalt(...)
    local parts = {}
    for i = 1, select('#', ...) do parts[i] = tostring(select(i, ...)) end
    Msg("[Lua Error] " .. table.concat(parts, "\t") .. "\n")
end
ErrorNoHaltWithStack = ErrorNoHalt
function MsgC(...)
    local out = {}
    for i = 1, select('#', ...) do
        local v = select(i, ...)
        if type(v) ~= "table" then out[#out + 1] = tostring(v) end
    end
    Msg(table.concat(out, ""))
end
function ProtectedCall(fn, ...)
    if type(fn) ~= "function" then return false end
    local ok, err = pcall(fn, ...)
    if not ok then ErrorNoHalt(err) end
    return ok
end
function DeriveGamemode(name)
    _GAMEMODE = _GAMEMODE or {}
    _GAMEMODE.__base = name
end
function DEFINE_BASECLASS(name)
    return _G[name] or {}
end
function AccessorFunc(tbl, varname, name, force)
    if type(tbl) ~= "table" then return end
    tbl["Get" .. name] = function(self) return self[varname] end
    tbl["Set" .. name] = function(self, val) self[varname] = val end
end
function Lerp(t, from, to) return from + (to - from) * t end
function LerpVector(t, a, b)
    return Vector(Lerp(t, a.x, b.x), Lerp(t, a.y, b.y), Lerp(t, a.z, b.z))
end
function LerpAngle(t, a, b)
    return Angle(Lerp(t, a.p or a.x or 0, b.p or b.x or 0),
                 Lerp(t, a.y or 0, b.y or 0),
                 Lerp(t, a.r or a.z or 0, b.r or b.z or 0))
end
function SafeRemoveEntity(ent)
    if IsValid(ent) and ent.Remove then ent:Remove() end
end
function SafeRemoveEntityDelayed(ent, delay)
    if timer and timer.Simple then
        timer.Simple(delay or 0, function() SafeRemoveEntity(ent) end)
    else
        SafeRemoveEntity(ent)
    end
end
function PrintTable(t, indent, done)
    done = done or {}
    indent = indent or 0
    if type(t) ~= "table" then MsgN(tostring(t)) return end
    for k, v in pairs(t) do
        local pfx = string.rep("  ", indent)
        if type(v) == "table" and not done[v] then
            done[v] = true
            MsgN(pfx .. tostring(k) .. ":")
            PrintTable(v, indent + 1, done)
        else
            MsgN(pfx .. tostring(k) .. " = " .. tostring(v))
        end
    end
end

-- 3. Extended math.*
math.Clamp = function(v, lo, hi) if v < lo then return lo elseif v > hi then return hi else return v end end
local _orig_math_random = math.random
math.random = function(...)
    local n = select("#", ...)
    if n > 2 then
        local t = { ... }
        return t[_orig_math_random(1, n)]
    end
    return _orig_math_random(...)
end
math.Round = function(v, idp)
    local mult = 10 ^ (idp or 0)
    return math.floor(v * mult + 0.5) / mult
end
math.Rand = function(lo, hi) return lo + (hi - lo) * math.random() end
math.Approach = function(cur, target, inc)
    inc = math.abs(inc)
    if cur < target then return math.min(cur + inc, target)
    elseif cur > target then return math.max(cur - inc, target) end
    return target
end
math.NormalizeAngle = function(a)
    a = (a + 180) % 360
    if a < 0 then a = a + 360 end
    return a - 180
end
math.AngleDifference = function(a, b) return math.NormalizeAngle(a - b) end
math.ApproachAngle = function(cur, target, inc)
    local diff = math.AngleDifference(target, cur)
    return math.Approach(cur, cur + diff, inc)
end
math.Remap = function(val, inMin, inMax, outMin, outMax)
    if inMax == inMin then return outMin end
    return outMin + ((val - inMin) / (inMax - inMin)) * (outMax - outMin)
end
math.Distance = function(x1, y1, x2, y2)
    local dx, dy = x2 - x1, y2 - y1
    return math.sqrt(dx * dx + dy * dy)
end
math.EaseInOut = function(f, eIn, eOut)
    if f == 0 or f == 1 then return f end
    eIn = eIn or 0.5; eOut = eOut or 0.5
    return f * f * (3 - 2 * f)
end

-- 4. Extended table.*
table.Copy = function(t, lookup)
    if type(t) ~= "table" then return t end
    lookup = lookup or {}
    if lookup[t] then return lookup[t] end
    local copy = {}
    lookup[t] = copy
    for k, v in pairs(t) do
        copy[table.Copy(k, lookup)] = table.Copy(v, lookup)
    end
    setmetatable(copy, getmetatable(t))
    return copy
end
table.Merge = function(dest, src)
    if type(dest) ~= "table" or type(src) ~= "table" then return dest end
    for k, v in pairs(src) do
        if type(v) == "table" and type(dest[k]) == "table" then
            table.Merge(dest[k], v)
        else
            dest[k] = v
        end
    end
    return dest
end
table.Count = function(t)
    local n = 0
    if type(t) == "table" then for _ in pairs(t) do n = n + 1 end end
    return n
end
table.IsEmpty = function(t) return type(t) ~= "table" or next(t) == nil end
table.Empty = function(t)
    if type(t) ~= "table" then return end
    for k in pairs(t) do t[k] = nil end
end
table.HasValue = function(t, val)
    if type(t) ~= "table" then return false end
    for _, v in pairs(t) do if v == val then return true end end
    return false
end
table.KeyFromValue = function(t, val)
    if type(t) ~= "table" then return nil end
    for k, v in pairs(t) do if v == val then return k end end
    return nil
end
table.RemoveByValue = function(t, val)
    local k = table.KeyFromValue(t, val)
    if k == nil then return false end
    if type(k) == "number" then table.remove(t, k) else t[k] = nil end
    return k
end
table.GetKeys = function(t)
    local keys = {}
    if type(t) == "table" then for k in pairs(t) do keys[#keys + 1] = k end end
    return keys
end
table.Add = function(dest, src)
    if type(dest) ~= "table" or type(src) ~= "table" then return dest end
    for i = 1, #src do dest[#dest + 1] = src[i] end
    return dest
end
table.Random = function(t)
    local keys = table.GetKeys(t)
    if #keys == 0 then return nil, nil end
    local k = keys[math.random(1, #keys)]
    return t[k], k
end
table.Inherit = function(t, base)
    for k, v in pairs(base or {}) do
        if t[k] == nil then t[k] = v end
    end
    t.BaseClass = base
    return t
end

-- 5. Extended string.*
string.Explode = function(sep, str, withpattern)
    str = tostring(str or "")
    if sep == "" then
        local out = {}
        for i = 1, #str do out[i] = str:sub(i, i) end
        return out
    end
    local ret, pos = {}, 1
    while true do
        local s, e = str:find(sep, pos, not withpattern)
        if not s then ret[#ret + 1] = str:sub(pos); break end
        ret[#ret + 1] = str:sub(pos, s - 1)
        pos = e + 1
    end
    return ret
end
string.Split = function(str, delim) return string.Explode(delim, str, false) end
string.Trim = function(s, ch)
    ch = ch or "%s"
    return tostring(s or ""):match("^" .. ch .. "*(.-)" .. ch .. "*$") or ""
end
string.TrimLeft = function(s, ch)
    ch = ch or "%s"
    return tostring(s or ""):gsub("^" .. ch .. "+", "")
end
string.TrimRight = function(s, ch)
    ch = ch or "%s"
    return tostring(s or ""):gsub(ch .. "+$", "")
end
string.StartWith = function(s, start) return tostring(s or ""):sub(1, #start) == start end
string.EndsWith = function(s, ending)
    s = tostring(s or "")
    return ending == "" or s:sub(-#ending) == ending
end
string.Replace = function(str, tofind, torep)
    local tbl = string.Explode(tofind, str, false)
    return table.concat(tbl, torep)
end
string.ToTable = function(s) return string.Explode("", s) end
string.GetExtensionFromFilename = function(p) return tostring(p or ""):match("%.([^%./\\]+)$") end
string.StripExtension = function(p) return (tostring(p or ""):gsub("%.[^%./\\]+$", "")) end
string.GetFileFromFilename = function(p) return tostring(p or ""):match("[^/\\]+$") or "" end
string.GetPathFromFilename = function(p) return tostring(p or ""):match("^(.*[/\\])") or "" end

-- 6. Hook Compatibility (hook.Run / hook.Call / hook.GetTable)
hook = hook or {}
local _gmod_hook_mirror = {}
local _orig_hook_add = hook.Add
local _orig_hook_remove = hook.Remove
if _orig_hook_add then
    hook.Add = function(eventName, id, fn)
        local wrapped = fn
        if type(fn) == "function" and _listenedGameEvents[eventName] then
            wrapped = function(a1, a2, a3, ...)
                if type(a1) == "table" then
                    return fn(a1, a2, a3, ...)
                end
                local uid = 1
                if type(a1) == "number" then
                    uid = a1
                elseif a1 ~= nil then
                    if type(a1.userid) == "function" then
                        local ok, v = pcall(a1.userid, a1)
                        if ok and type(v) == "number" then uid = v end
                    elseif type(a1.EntIndex) == "function" then
                        local ok, v = pcall(a1.EntIndex, a1)
                        if ok and type(v) == "number" then uid = v end
                    end
                end
                return fn({ userid = uid, attacker = a2, damage = a3 })
            end
        end
        _gmod_hook_mirror[eventName] = _gmod_hook_mirror[eventName] or {}
        _gmod_hook_mirror[eventName][id] = wrapped
        pcall(_orig_hook_add, eventName, id, wrapped)
    end
end
if _orig_hook_remove then
    hook.Remove = function(eventName, id)
        if _gmod_hook_mirror[eventName] then _gmod_hook_mirror[eventName][id] = nil end
        pcall(_orig_hook_remove, eventName, id)
    end
end
hook.GetTable = function() return _gmod_hook_mirror end
hook.Call = function(eventName, gm, ...)
    local list = _gmod_hook_mirror[eventName]
    if list then
        for id, fn in pairs(list) do
            if type(fn) == "function" then
                local ok, a, b, c = pcall(fn, ...)
                if not ok then
                    ErrorNoHalt("Hook '" .. tostring(eventName) .. ":" .. tostring(id) .. "' failed: " .. tostring(a))
                elseif a ~= nil then
                    return a, b, c
                end
            end
        end
    end
    if type(gm) == "table" and type(gm[eventName]) == "function" then
        local ok, a, b, c = pcall(gm[eventName], gm, ...)
        if ok and a ~= nil then return a, b, c end
    end
end
hook.Run = function(eventName, ...)
    return hook.Call(eventName, GM or _GAMEMODE, ...)
end

-- 7. ConVar Compatibility (CreateConVar / CreateClientConVar / GetConVar / cvars.*)
local _gmod_cvars = {}
local function makeConVarObj(name, defaultVal)
    local obj = { _name = name, _default = tostring(defaultVal or "0") }
    function obj:GetName() return self._name end
    function obj:GetDefault() return self._default end
    function obj:GetString()
        if _gmod_cvars[self._name] ~= nil then return tostring(_gmod_cvars[self._name]) end
        local s = GetConVarString and GetConVarString(self._name) or ""
        return s ~= "" and s or self._default
    end
    function obj:GetFloat() return tonumber(self:GetString()) or 0 end
    function obj:GetInt() return math.floor(self:GetFloat()) end
    function obj:GetBool() return self:GetInt() ~= 0 end
    function obj:SetString(v)
        _gmod_cvars[self._name] = tostring(v)
        if RunConsoleCommand then RunConsoleCommand(self._name, tostring(v)) end
    end
    function obj:SetInt(v) self:SetString(tostring(math.floor(tonumber(v) or 0))) end
    function obj:SetFloat(v) self:SetString(tostring(tonumber(v) or 0)) end
    function obj:SetBool(v) self:SetInt(v and 1 or 0) end
    return obj
end
function CreateConVar(name, defaultVal, flags, helptext)
    if _gmod_cvars[name] == nil then _gmod_cvars[name] = tostring(defaultVal or "0") end
    return makeConVarObj(name, defaultVal)
end
function CreateClientConVar(name, defaultVal, shouldSave, userData, helptext)
    return CreateConVar(name, defaultVal, FCVAR_ARCHIVE, helptext)
end
function GetConVar(name) return makeConVarObj(name, _gmod_cvars[name] or "0") end
cvars = cvars or {}
cvars.Number = function(name, def) local v = GetConVar(name):GetFloat(); return v or def or 0 end
cvars.String = function(name, def) local v = GetConVar(name):GetString(); return (v ~= "" and v) or def or "" end
cvars.Bool = function(name, def) return GetConVar(name):GetBool() end
cvars.AddChangeCallback = cvars.AddChangeCallback or function(name, cb, id) end
cvars.RemoveChangeCallback = cvars.RemoveChangeCallback or function(name, id) end

-- 8. PhysObj Metatable (backed by C++ __gmod_phys bridge on server)
local PhysObjMT = {}
PhysObjMT.__index = PhysObjMT
function PhysObjMT:IsValid()
    return self._ent ~= nil and __gmod_phys ~= nil and __gmod_phys.IsValid(self._ent)
end
function PhysObjMT:Wake() if __gmod_phys then __gmod_phys.Wake(self._ent) end end
function PhysObjMT:Sleep() if __gmod_phys then __gmod_phys.Sleep(self._ent) end end
function PhysObjMT:EnableMotion(b) if __gmod_phys then __gmod_phys.EnableMotion(self._ent, b ~= false) end end
function PhysObjMT:IsMotionEnabled() return __gmod_phys and __gmod_phys.IsMotionEnabled(self._ent) or false end
function PhysObjMT:EnableGravity(b) if __gmod_phys then __gmod_phys.EnableGravity(self._ent, b ~= false) end end
function PhysObjMT:SetVelocity(v) if __gmod_phys then __gmod_phys.SetVelocity(self._ent, v) end end
function PhysObjMT:GetVelocity() return (__gmod_phys and __gmod_phys.GetVelocity(self._ent)) or Vector(0,0,0) end
function PhysObjMT:ApplyForceCenter(v) if __gmod_phys then __gmod_phys.ApplyForceCenter(self._ent, v) end end
function PhysObjMT:ApplyForceOffset(v, p) if __gmod_phys then __gmod_phys.ApplyForceOffset(self._ent, v, p) end end
function PhysObjMT:GetMass() return (__gmod_phys and __gmod_phys.GetMass(self._ent)) or 1 end
function PhysObjMT:SetMass(m) if __gmod_phys then __gmod_phys.SetMass(self._ent, m) end end
function PhysObjMT:GetPos() return IsValid(self._ent) and self._ent.GetPos and self._ent:GetPos() or Vector(0,0,0) end
function PhysObjMT:GetAngles() return IsValid(self._ent) and self._ent.GetAngles and self._ent:GetAngles() or Angle(0,0,0) end
function PhysObjMT:EnableDrag(b) end
function PhysObjMT:EnableCollisions(b) end
function PhysObjMT:AddVelocity(v)
    if not __gmod_phys then return end
    local cur = __gmod_phys.GetVelocity(self._ent) or Vector(0,0,0)
    __gmod_phys.SetVelocity(self._ent, Vector((cur.x or cur[1] or 0) + (v.x or v[1] or 0), (cur.y or cur[2] or 0) + (v.y or v[2] or 0), (cur.z or cur[3] or 0) + (v.z or v[3] or 0)))
end
function PhysObjMT:AddAngleVelocity(v) end
function PhysObjMT:SetBuoyancyRatio(r) end
function PhysObjMT:SetDamping(lin, ang) end
function PhysObjMT:SetMaterial(mat) end
function PhysObjMT:GetEnergy() return 0 end
function PhysObjMT:SetPos(p) if IsValid(self._ent) and self._ent.SetPos then self._ent:SetPos(p) end end
function PhysObjMT:SetAngles(a) if IsValid(self._ent) and self._ent.SetAngles then self._ent:SetAngles(a) end end
function PhysObjMT:ComputeShadowControl(params)
    if type(params) == "table" and params.pos and IsValid(self._ent) and self._ent.SetPos then
        self._ent:SetPos(params.pos)
        if params.angle and self._ent.SetAngles then self._ent:SetAngles(params.angle) end
    end
end

-- 9. FindMetaTable & Entity/Player/Weapon GMod Polyfills
local _metaTables = {
    Entity = {},
    Player = {},
    Weapon = {},
    Vector = {},
    Angle  = {},
    PhysObj = PhysObjMT,
    Panel  = {},
    CTakeDamageInfo = {}
}
-- Pull real C++ metatables exposed directly by C++ (debug library is sandboxed)
local _reg = debug and debug.getregistry and debug.getregistry() or nil
if _reg then
    if _reg.CBaseEntity then _metaTables.Entity = _reg.CBaseEntity end
    if _reg.CBasePlayer then _metaTables.Player = _reg.CBasePlayer end
    if _reg.CBaseCombatWeapon then _metaTables.Weapon = _reg.CBaseCombatWeapon end
    if _reg.Vector then _metaTables.Vector = _reg.Vector end
    if _reg.QAngle then _metaTables.Angle = _reg.QAngle end
    if _reg.CTakeDamageInfo then _metaTables.CTakeDamageInfo = _reg.CTakeDamageInfo end
end
if __gmod_mt_seng_ent then _metaTables.Entity = __gmod_mt_seng_ent end
if __gmod_mt_seng_plr then _metaTables.Player = __gmod_mt_seng_plr end
if __gmod_mt_seng_wpn then _metaTables.Weapon = __gmod_mt_seng_wpn end
if __gmod_mt_vec then _metaTables.Vector = __gmod_mt_vec end
if __gmod_mt_ang then _metaTables.Angle = __gmod_mt_ang end
if __gmod_mt_entity and type(_metaTables.Entity) == "table" and next(_metaTables.Entity) == nil then
    _metaTables.Entity = __gmod_mt_entity
end

-- Polyfill LuaVectorMeta (table vectors returned by LuaPushVector) with GMod Vector/Angle methods
if type(__gmod_mt_luavec) == "table" then
    local vm = __gmod_mt_luavec
    vm.__index = vm
    vm.Distance = vm.Distance or function(a, b)
        local dx = (a.x or a[1] or 0) - (b.x or b[1] or 0)
        local dy = (a.y or a[2] or 0) - (b.y or b[2] or 0)
        local dz = (a.z or a[3] or 0) - (b.z or b[3] or 0)
        return math.sqrt(dx * dx + dy * dy + dz * dz)
    end
    vm.DistToSqr = vm.DistToSqr or function(a, b)
        local dx = (a.x or a[1] or 0) - (b.x or b[1] or 0)
        local dy = (a.y or a[2] or 0) - (b.y or b[2] or 0)
        local dz = (a.z or a[3] or 0) - (b.z or b[3] or 0)
        return dx * dx + dy * dy + dz * dz
    end
    vm.Length = vm.Length or function(a)
        local x, y, z = a.x or a[1] or 0, a.y or a[2] or 0, a.z or a[3] or 0
        return math.sqrt(x * x + y * y + z * z)
    end
    vm.LengthSqr = vm.LengthSqr or function(a)
        local x, y, z = a.x or a[1] or 0, a.y or a[2] or 0, a.z or a[3] or 0
        return x * x + y * y + z * z
    end
    vm.Length2D = vm.Length2D or function(a)
        local x, y = a.x or a[1] or 0, a.y or a[2] or 0
        return math.sqrt(x * x + y * y)
    end
    vm.GetNormalized = vm.GetNormalized or function(a)
        local l = vm.Length(a)
        if l < 1e-6 then return Vector(0, 0, 0) end
        return Vector((a.x or a[1] or 0) / l, (a.y or a[2] or 0) / l, (a.z or a[3] or 0) / l)
    end
    vm.GetNormal = vm.GetNormal or vm.GetNormalized
    vm.Normalize = vm.Normalize or function(a)
        local l = vm.Length(a)
        if l >= 1e-6 then
            a.x, a.y, a.z = (a.x or a[1] or 0) / l, (a.y or a[2] or 0) / l, (a.z or a[3] or 0) / l
            a[1], a[2], a[3] = a.x, a.y, a.z
        end
    end
    vm.Dot = vm.Dot or function(a, b)
        return (a.x or a[1] or 0) * (b.x or b[1] or 0) + (a.y or a[2] or 0) * (b.y or b[2] or 0) + (a.z or a[3] or 0) * (b.z or b[3] or 0)
    end
    vm.DotProduct = vm.DotProduct or vm.Dot
    vm.RotateAroundAxis = vm.RotateAroundAxis or function(a, axis, deg)
        if type(a) ~= "table" then return end
        local d = tonumber(deg) or 0
        local ax = (axis and (axis.x or axis[1])) or 0
        local ay = (axis and (axis.y or axis[2])) or 0
        local az = (axis and (axis.z or axis[3])) or 0
        a.p = (a.p or a.x or a[1] or 0) + ay * d
        a.y = (a.y or a[2] or 0) + az * d
        a.r = (a.r or a.z or a[3] or 0) + ax * d
        a.x, a.z = a.p, a.r
        a[1], a[2], a[3] = a.p, a.y, a.r
    end
    vm.ToScreen = vm.ToScreen or function(a)
        local sw = ScrW and ScrW() or 1280
        local sh = ScrH and ScrH() or 720
        return { x = sw * 0.5, y = sh * 0.5, visible = true }
    end
    vm.Cross = vm.Cross or function(a, b)
        local ax, ay, az = a.x or a[1] or 0, a.y or a[2] or 0, a.z or a[3] or 0
        local bx, by, bz = b.x or b[1] or 0, b.y or b[2] or 0, b.z or b[3] or 0
        return Vector(ay * bz - az * by, az * bx - ax * bz, ax * by - ay * bx)
    end
    vm.Add = vm.Add or function(a, b)
        a.x = (a.x or a[1] or 0) + (b.x or b[1] or 0); a[1] = a.x
        a.y = (a.y or a[2] or 0) + (b.y or b[2] or 0); a[2] = a.y
        a.z = (a.z or a[3] or 0) + (b.z or b[3] or 0); a[3] = a.z
    end
    vm.Sub = vm.Sub or function(a, b)
        a.x = (a.x or a[1] or 0) - (b.x or b[1] or 0); a[1] = a.x
        a.y = (a.y or a[2] or 0) - (b.y or b[2] or 0); a[2] = a.y
        a.z = (a.z or a[3] or 0) - (b.z or b[3] or 0); a[3] = a.z
    end
    vm.Mul = vm.Mul or function(a, s)
        a.x = (a.x or a[1] or 0) * s; a[1] = a.x
        a.y = (a.y or a[2] or 0) * s; a[2] = a.y
        a.z = (a.z or a[3] or 0) * s; a[3] = a.z
    end
    vm.Forward = vm.Forward or function(a)
        local p = math.rad(a.p or a.x or a[1] or 0)
        local y = math.rad(a.y or a[2] or 0)
        local cp = math.cos(p)
        return Vector(cp * math.cos(y), cp * math.sin(y), -math.sin(p))
    end
    vm.Right = vm.Right or function(a)
        local y = math.rad((a.y or a[2] or 0) - 90)
        return Vector(math.cos(y), math.sin(y), 0)
    end
    vm.Up = vm.Up or function(a) return Vector(0, 0, 1) end
    vm.Angle = vm.Angle or function(a)
        local x, y, z = a.x or a[1] or 0, a.y or a[2] or 0, a.z or a[3] or 0
        local yaw = math.deg(math.atan2(y, x))
        local pitch = math.deg(math.atan2(-z, math.sqrt(x * x + y * y)))
        return Angle(pitch, yaw, 0)
    end
end
function FindMetaTable(name)
    _metaTables[name] = _metaTables[name] or {}
    return _metaTables[name]
end

-- Per-entity Lua table + Networked Variable (NW) storage
local _entTables = {}
local _entNW = {}
local function getEntKey(ent)
    if ent and ent.EntIndex then return ent:EntIndex() end
    return ent
end

local function installEntityPolyfills(mt)
    if type(mt) ~= "table" then return end
    mt.GetTable = mt.GetTable or function(self)
        local k = getEntKey(self)
        _entTables[k] = _entTables[k] or {}
        return _entTables[k]
    end
    local function nwGet(self, key, def)
        local t = _entNW[getEntKey(self)]
        if t and t[key] ~= nil then return t[key] end
        return def
    end
    local function nwSet(self, key, val)
        local k = getEntKey(self)
        _entNW[k] = _entNW[k] or {}
        _entNW[k][key] = val
    end
    for _, suffix in ipairs({ "Int", "Float", "String", "Bool", "Vector", "Angle", "Entity", "Var" }) do
        mt["GetNW" .. suffix]  = mt["GetNW" .. suffix]  or nwGet
        mt["SetNW" .. suffix]  = mt["SetNW" .. suffix]  or nwSet
        mt["GetNW2" .. suffix] = mt["GetNW2" .. suffix] or nwGet
        mt["SetNW2" .. suffix] = mt["SetNW2" .. suffix] or nwSet
        mt["GetNetworked" .. suffix] = mt["GetNetworked" .. suffix] or nwGet
        mt["SetNetworked" .. suffix] = mt["SetNetworked" .. suffix] or nwSet
    end
    mt.GetPhysicsObject = mt.GetPhysicsObject or function(self)
        return setmetatable({ _ent = self }, PhysObjMT)
    end
    mt.PhysicsInit = mt.PhysicsInit or function(self, solidType)
        if __gmod_phys then __gmod_phys.PhysicsInit(self, solidType or SOLID_VPHYSICS) end
    end
    mt.GetPos = mt.GetPos or mt.GetAbsOrigin
    mt.SetPos = mt.SetPos or mt.SetAbsOrigin
    mt.GetAngles = mt.GetAngles or mt.GetAbsAngles
    mt.SetAngles = mt.SetAngles or mt.SetAbsAngles
    mt.GetClass = mt.GetClass or mt.GetClassname
    mt.IsWorld = mt.IsWorld or function(self) return self.EntIndex and self:EntIndex() == 0 end
    mt.IsVehicle = mt.IsVehicle or function(self)
        local c = self.GetClass and self:GetClass() or ""
        return string.StartWith(c, "prop_vehicle")
    end
    mt.Nick = mt.Nick or mt.GetName or function(self) return "Player" end
    mt.Name = mt.Name or mt.Nick
    mt.Alive = mt.Alive or function(self) return self.Health and self:Health() > 0 or true end
    mt.EyePos = mt.EyePos or mt.EyePosition
    mt.GetShootPos = mt.GetShootPos or mt.EyePos
    mt.GetAimVector = mt.GetAimVector or function(self)
        local ang = self.EyeAngles and self:EyeAngles() or Angle(0,0,0)
        local p = math.rad(ang.p or ang.x or 0)
        local y = math.rad(ang.y or 0)
        local cp = math.cos(p)
        return Vector(cp * math.cos(y), cp * math.sin(y), -math.sin(p))
    end
    mt.GetEyeTrace = mt.GetEyeTrace or function(self)
        if self.EyeTrace then
            local ok, tr = pcall(self.EyeTrace, self, 8192)
            if ok and type(tr) == "table" then return tr end
        end
        local s = self:EyePos()
        local d = self:GetAimVector()
        if util and util.TraceLine then
            return util.TraceLine(s, Vector(s.x + d.x * 4096, s.y + d.y * 4096, s.z + d.z * 4096), self)
        end
        return { Hit = false, HitPos = s, HitNormal = Vector(0,0,1), Fraction = 1 }
    end
    mt.ChatPrint = mt.ChatPrint or function(self, msg) MsgN(tostring(msg)) end
    mt.PrintMessage = mt.PrintMessage or function(self, where, msg) MsgN(tostring(msg)) end
    mt.SelectWeapon = mt.SelectWeapon or function(self, cls)
        if RunConsoleCommand and cls then RunConsoleCommand("use", cls) end
    end
    mt.StripWeapons = mt.StripWeapons or mt.RemoveAllItems or function(self) end
    mt.DrawModel = mt.DrawModel or function(self) end
    mt.SetMaterial = mt.SetMaterial or function(self, mat) end
    mt.GetMaterial = mt.GetMaterial or function(self) return "" end
    mt.SetSubMaterial = mt.SetSubMaterial or function(self, idx, mat) end
    mt.SetSkin = mt.SetSkin or function(self, s) end
    mt.GetSkin = mt.GetSkin or function(self) return 0 end
    mt.SetBodygroup = mt.SetBodygroup or function(self, bg, val) end
    mt.LookupAttachment = mt.LookupAttachment or function(self, name) return 0 end
    mt.GetAttachment = mt.GetAttachment or function(self, id)
        return { Pos = self.GetPos and self:GetPos() or Vector(0,0,0), Ang = self.GetAngles and self:GetAngles() or Angle(0,0,0) }
    end
    mt.LookupBone = mt.LookupBone or function(self, name) return 0 end
    mt.GetBonePosition = mt.GetBonePosition or function(self, id)
        return (self.GetPos and self:GetPos() or Vector(0,0,0)), (self.GetAngles and self:GetAngles() or Angle(0,0,0))
    end
    mt.SetFOV = mt.SetFOV or function(self, fov, time)
        if __gmod_swep and __gmod_swep.SetFOV then __gmod_swep.SetFOV(self, fov or 0, time or 0) end
    end
    mt.GetFOV = mt.GetFOV or function(self)
        return (__gmod_swep and __gmod_swep.GetFOV and __gmod_swep.GetFOV(self)) or 90
    end
    mt.DrawViewModel = mt.DrawViewModel or function(self, bDraw)
        if __gmod_swep and __gmod_swep.DrawViewModel then __gmod_swep.DrawViewModel(self, bDraw ~= false) end
    end
    mt.ConCommand = mt.ConCommand or function(self, cmd)
        if RunConsoleCommand and type(cmd) == "string" and #cmd > 0 then
            local parts = {}
            for tok in string.gmatch(cmd, "%S+") do parts[#parts + 1] = tok end
            if #parts > 0 then pcall(RunConsoleCommand, unpack(parts)) end
        end
    end
    mt.DoReloadEvent = mt.DoReloadEvent or function(self) end
    mt.SetDSP = mt.SetDSP or function(self, id, fast) end
    mt.GetForward = mt.GetForward or function(self)
        local a = (self.EyeAngles and self:EyeAngles()) or (self.GetAngles and self:GetAngles()) or Angle(0,0,0)
        return a.Forward and a:Forward() or self:GetAimVector()
    end
    mt.GetRight = mt.GetRight or function(self)
        local a = (self.EyeAngles and self:EyeAngles()) or (self.GetAngles and self:GetAngles()) or Angle(0,0,0)
        if a.Right then return a:Right() end
        local y = math.rad((a.y or 0) - 90)
        return Vector(math.cos(y), math.sin(y), 0)
    end
    mt.GetUp = mt.GetUp or function(self) return Vector(0, 0, 1) end
    mt.GetEnemy = mt.GetEnemy or function(self) return NULL end
    mt.WaterLevel = mt.WaterLevel or function(self) return 0 end
    mt.SetOwner = mt.SetOwner or mt.SetOwnerEntity or function(self, o) end
    mt.Activate = mt.Activate or function(self) end
    mt.SetMoveCollide = mt.SetMoveCollide or function(self, mc) end
    mt.SetCollisionGroup = mt.SetCollisionGroup or function(self, cg) end
    mt.PhysWake = mt.PhysWake or function(self)
        local p = self:GetPhysicsObject()
        if p and p:IsValid() then p:Wake() end
    end
    mt.Ignite = mt.Ignite or function(self, dur, rad) end
    mt.Extinguish = mt.Extinguish or function(self) end
    mt.SetColor = mt.SetColor or function(self, col) end
    mt.GetColor = mt.GetColor or function(self) return Color(255,255,255,255) end
    mt.SetRenderMode = mt.SetRenderMode or function(self, mode) end
    mt.NextThink = mt.NextThink or function(self, t) end
    mt.StartMotionController = mt.StartMotionController or function(self) end
    mt.GetPhysicsObjectCount = mt.GetPhysicsObjectCount or function(self) return 1 end
    mt.DropToFloor = mt.DropToFloor or function(self) end
    mt.TakeDamage = mt.TakeDamage or function(self, amt, atk, inf) end
    mt.IsNextBot = mt.IsNextBot or function(self) return false end
    mt.Clip1 = mt.Clip1 or function(self)
        return (__gmod_swep and __gmod_swep.Clip1 and __gmod_swep.Clip1(self)) or 0
    end
    mt.SetLocalAngles = mt.SetLocalAngles or mt.SetAngles
    mt.PointAtEntity = mt.PointAtEntity or function(self, target)
        if IsValid(target) and self.GetPos and target.GetPos and self.SetAngles then
            local a = self:GetPos()
            local b = target:GetPos()
            local dx = (b.x or b[1] or 0) - (a.x or a[1] or 0)
            local dy = (b.y or b[2] or 0) - (a.y or a[2] or 0)
            local dz = (b.z or b[3] or 0) - (a.z or a[3] or 0)
            local yaw = math.deg(math.atan2(dy, dx))
            local pitch = math.deg(math.atan2(-dz, math.sqrt(dx * dx + dy * dy)))
            self:SetAngles(Angle(pitch, yaw, 0))
        end
    end
    mt.DispatchTraceAttack = mt.DispatchTraceAttack or function(self, dmgInfo, tr, dir)
        if not IsValid(self) then return end
        local amt = (dmgInfo and dmgInfo.GetDamage and dmgInfo:GetDamage()) or 25
        local atk = (dmgInfo and dmgInfo.GetAttacker and dmgInfo:GetAttacker()) or nil
        local inf = (dmgInfo and dmgInfo.GetInflictor and dmgInfo:GetInflictor()) or atk
        if self.TakeDamage then
            pcall(self.TakeDamage, self, amt, atk, inf)
        end
        if dmgInfo and dmgInfo.GetDamageForce and self.GetPhysicsObject then
            local phys = self:GetPhysicsObject()
            if phys and phys:IsValid() then
                phys:ApplyForceCenter(dmgInfo:GetDamageForce())
            end
        end
    end
    mt.ViewPunch = mt.ViewPunch or function(self, ang)
        if __gmod_swep and __gmod_swep.ViewPunch then __gmod_swep.ViewPunch(self, ang) end
    end
    mt.KeyDown = mt.KeyDown or function(self, btn)
        return __gmod_swep and __gmod_swep.KeyDown and __gmod_swep.KeyDown(self, btn or 0) or false
    end
    mt.KeyReleased = mt.KeyReleased or function(self, btn) return false end
    mt.KeyPressed = mt.KeyPressed or function(self, btn) return false end
    mt.EmitSound = mt.EmitSound or function(self, snd)
        if __gmod_swep and __gmod_swep.EmitSound then __gmod_swep.EmitSound(self, tostring(snd or "")) end
    end
    mt.StopSound = mt.StopSound or function(self, snd) end
    mt.IsNPC = mt.IsNPC or function(self) return false end
    mt.IsPlayer = mt.IsPlayer or function(self) return self.EntIndex and self:EntIndex() == 1 or false end
    mt.MuzzleFlash = mt.MuzzleFlash or function(self) end
    mt.SetAnimation = mt.SetAnimation or function(self, anim) end
    mt.GetAmmoCount = mt.GetAmmoCount or function(self, ammo)
        if not ammo or ammo == "" or string.lower(tostring(ammo)) == "none" then return 0 end
        return 120
    end
    mt.RemoveAmmo = mt.RemoveAmmo or function(self, count, ammo)
        if __gmod_swep and __gmod_swep.RemoveAmmo then
            __gmod_swep.RemoveAmmo(self, count or 1, ammo)
        end
    end
    mt.GetViewModel = mt.GetViewModel or function(self, idx)
        if __gmod_swep and __gmod_swep.GetViewModel then
            local vm = __gmod_swep.GetViewModel(self, idx or 0)
            if vm then return vm end
        end
        return NULL
    end
    mt.LookupSequence = mt.LookupSequence or function(self, name)
        return (__gmod_swep and __gmod_swep.LookupSequence and __gmod_swep.LookupSequence(self, tostring(name or ""))) or -1
    end
    mt.SendViewModelMatchingSequence = mt.SendViewModelMatchingSequence or function(self, seq)
        if __gmod_swep and __gmod_swep.SendViewModelMatchingSequence then
            __gmod_swep.SendViewModelMatchingSequence(self, seq or 0)
        end
    end
    mt.ResetSequence = mt.ResetSequence or mt.SendViewModelMatchingSequence
    mt.ResetSequenceInfo = mt.ResetSequenceInfo or function(self) end
    mt.SequenceDuration = mt.SequenceDuration or function(self, seq)
        return (__gmod_swep and __gmod_swep.SequenceDuration and __gmod_swep.SequenceDuration(self, seq)) or 0.5
    end
    mt.SetPlaybackRate = mt.SetPlaybackRate or function(self, rate)
        if __gmod_swep and __gmod_swep.SetPlaybackRate then __gmod_swep.SetPlaybackRate(self, rate or 1) end
    end
    mt.SetCycle = mt.SetCycle or function(self, c)
        if __gmod_swep and __gmod_swep.SetCycle then __gmod_swep.SetCycle(self, c or 0) end
    end
    mt.GetCycle = mt.GetCycle or function(self) return 0 end
    mt.GetSequence = mt.GetSequence or function(self) return 0 end
    mt.GetSequenceInfo = mt.GetSequenceInfo or function(self, seq)
        local dur = (self.SequenceDuration and self:SequenceDuration(seq)) or 0.5
        return { flags = 1, numframes = math.max(1, math.floor(dur * 30)), fps = 30, label = "", duration = dur, activity = 0, activityname = "" }
    end
    mt.InVehicle = mt.InVehicle or function(self) return false end
    mt.Crouching = mt.Crouching or function(self)
        return self.KeyDown and self:KeyDown(IN_DUCK) or false
    end
    mt.GetRunSpeed = mt.GetRunSpeed or function(self)
        return (self.GetMaxSpeed and self:GetMaxSpeed()) or 400
    end
    mt.GetWalkSpeed = mt.GetWalkSpeed or function(self) return 200 end
    mt.IsRagdoll = mt.IsRagdoll or function(self)
        return self.GetClass and self:GetClass() == "prop_ragdoll" or false
    end
    mt.UserID = mt.UserID or function(self)
        if type(self.userid) == "function" then
            local ok, v = pcall(self.userid, self)
            if ok and type(v) == "number" then return v end
        end
        return (self.EntIndex and self:EntIndex()) or 1
    end
    mt.SetSaveValue = mt.SetSaveValue or function(self, k, v) end
    mt.GetWeaponViewModel = mt.GetWeaponViewModel or function(self) return self.ViewModel or "" end
    mt.SetActiveWeapon = mt.SetActiveWeapon or function(self, w) end
    mt.LagCompensation = mt.LagCompensation or function(self, b) end
    mt.IsPlayerHolding = mt.IsPlayerHolding or function(self) return false end
    mt.PhysicsInitBox = mt.PhysicsInitBox or function(self, mins, maxs)
        if self.SetCollisionBounds and mins and maxs then pcall(self.SetCollisionBounds, self, mins, maxs) end
        self:PhysicsInit(SOLID_BBOX)
    end
    mt.PhysicsInitSphere = mt.PhysicsInitSphere or function(self, radius, mat)
        local r = tonumber(radius) or 8
        if self.SetCollisionBounds then pcall(self.SetCollisionBounds, self, Vector(-r,-r,-r), Vector(r,r,r)) end
        self:PhysicsInit(SOLID_BBOX)
    end
    mt.SetNotSolid = mt.SetNotSolid or function(self, b)
        if self.SetSolid then pcall(self.SetSolid, self, b and SOLID_NONE or SOLID_VPHYSICS) end
    end
    mt.SetTrigger = mt.SetTrigger or function(self, b) end
    mt.DeleteOnRemove = mt.DeleteOnRemove or function(self, other) end
    mt.TakePhysicsDamage = mt.TakePhysicsDamage or function(self, dmg) end
    mt.IsOnFire = mt.IsOnFire or function(self) return false end
    mt.IsUnderWater = mt.IsUnderWater or function(self) return (self.WaterLevel and (self:WaterLevel() or 0) >= 3) or false end
    mt.BoundingRadius = mt.BoundingRadius or function(self) return 16 end
    mt.OBBMins = mt.OBBMins or function(self) return Vector(-16, -16, -16) end
    mt.OBBMaxs = mt.OBBMaxs or function(self) return Vector(16, 16, 16) end
    mt.WorldSpaceAABB = mt.WorldSpaceAABB or function(self)
        local p = (self.GetPos and self:GetPos()) or Vector(0, 0, 0)
        return Vector((p.x or 0) - 16, (p.y or 0) - 16, (p.z or 0) - 16), Vector((p.x or 0) + 16, (p.y or 0) + 16, (p.z or 0) + 16)
    end
    mt.LocalToWorld = mt.LocalToWorld or function(self, v)
        local p = (self.GetPos and self:GetPos()) or Vector(0, 0, 0)
        return Vector((p.x or 0) + (v and (v.x or v[1]) or 0), (p.y or 0) + (v and (v.y or v[2]) or 0), (p.z or 0) + (v and (v.z or v[3]) or 0))
    end
    mt.WorldToLocal = mt.WorldToLocal or function(self, v)
        local p = (self.GetPos and self:GetPos()) or Vector(0, 0, 0)
        return Vector((v and (v.x or v[1]) or 0) - (p.x or 0), (v and (v.y or v[2]) or 0) - (p.y or 0), (v and (v.z or v[3]) or 0) - (p.z or 0))
    end
    mt.NearestPoint = mt.NearestPoint or function(self, v)
        return (self.GetPos and self:GetPos()) or v or Vector(0, 0, 0)
    end
    mt.GetEyeTraceNoCursor = mt.GetEyeTraceNoCursor or mt.GetEyeTrace
    mt.DrawShadow = mt.DrawShadow or function(self, b) end
    mt.AddEntityRelationship = mt.AddEntityRelationship or function(self, ent, disp, prio) end
    mt.KeyValue = mt.KeyValue or mt.SetKeyValue or function(self, k, v) end
    mt.GetBoneCount = mt.GetBoneCount or function(self) return 1 end
    mt.GetBoneName = mt.GetBoneName or function(self, id) return "" end
    mt.GetBoneParent = mt.GetBoneParent or function(self, id) return -1 end
    mt.GetBoneMatrix = mt.GetBoneMatrix or function(self, id) return nil end
    mt.ManipulateBoneAngles = mt.ManipulateBoneAngles or function(self, id, ang) end
    mt.ManipulateBonePosition = mt.ManipulateBonePosition or function(self, id, pos) end
    mt.ManipulateBoneScale = mt.ManipulateBoneScale or function(self, id, scale) end
    mt.GetManipulateBoneAngles = mt.GetManipulateBoneAngles or function(self, id) return Angle(0,0,0) end
    mt.GetManipulateBonePosition = mt.GetManipulateBonePosition or function(self, id) return Vector(0,0,0) end
    mt.GetManipulateBoneScale = mt.GetManipulateBoneScale or function(self, id) return Vector(1,1,1) end
    mt.IsExplosionDamage = mt.IsExplosionDamage or function(self) return false end
    mt.IsFallDamage = mt.IsFallDamage or function(self) return false end
    local _orig_gaw = mt.GetActiveWeapon
    if type(_orig_gaw) == "function" then
        mt.GetActiveWeapon = function(self)
            local w = _orig_gaw(self)
            if w and w.EntIndex then
                local idx = w:EntIndex()
                if _swepInstances and _swepInstances[idx] then
                    return _swepInstances[idx]
                end
            end
            return w
        end
    end
    local _orig_fb = mt.FireBullets
    mt.FireBullets = function(self, tbl, ...)
        if type(tbl) == "table" and __gmod_swep and __gmod_swep.FireBullets then
            __gmod_swep.FireBullets(self, tbl)
            return true
        elseif _orig_fb then
            return _orig_fb(self, tbl, ...)
        end
    end
end
installEntityPolyfills(_metaTables.Entity)
installEntityPolyfills(_metaTables.Player)
installEntityPolyfills(_metaTables.Weapon)
if type(__gmod_mt_entity) == "table" then
    installEntityPolyfills(__gmod_mt_entity)
end
if _reg and _reg["SourceEngine.Entity"] then
    installEntityPolyfills(_reg["SourceEngine.Entity"])
end

concommand = concommand or {}
concommand._cmds = concommand._cmds or {}
concommand.Add = concommand.Add or function(name, cb)
    if name and type(cb) == "function" then concommand._cmds[name] = cb end
end
concommand.Remove = concommand.Remove or function(name)
    if name then concommand._cmds[name] = nil end
end
concommand.GetTable = concommand.GetTable or function() return concommand._cmds end
concommand.Run = concommand.Run or function(ply, cmd, args)
    if concommand._cmds[cmd] then pcall(concommand._cmds[cmd], ply, cmd, args or {}) end
end

if timer then
    if timer.Simple then
        local _raw_simple = timer.Simple
        timer.Simple = function(delay, fn, ...)
            local n = select('#', ...)
            if n == 0 then return _raw_simple(delay, fn) end
            local args = { ... }
            return _raw_simple(delay, function()
                if type(fn) == "function" then fn(unpack(args, 1, n)) end
            end)
        end
    end
    timer.Destroy = timer.Destroy or timer.Remove or function() end
    timer.Stop = timer.Stop or timer.Destroy
    timer.Start = timer.Start or function() return false end
    timer.Pause = timer.Pause or function() return false end
    timer.UnPause = timer.UnPause or function() return false end
    timer.Toggle = timer.Toggle or function() return false end
    timer.TimeLeft = timer.TimeLeft or function() return 0 end
    timer.RepsLeft = timer.RepsLeft or function() return 0 end
    timer.Adjust = timer.Adjust or function(id, delay, reps, fn)
        if timer.Create and fn then timer.Create(id, delay, reps or 0, fn) end
    end
    timer.Exists = timer.Exists or function() return false end
end

-- GMod CreateSound(ent, soundName) -> CSoundPatch object
function CreateSound(ent, snd)
    local patch = { _ent = ent, _snd = tostring(snd or ""), _playing = false }
    function patch:Play()
        self._playing = true
        if self._ent and self._ent.EmitSound then pcall(self._ent.EmitSound, self._ent, self._snd) end
    end
    function patch:PlayEx(vol, pitch) self:Play() end
    function patch:Stop()
        self._playing = false
        if self._ent and self._ent.StopSound then pcall(self._ent.StopSound, self._ent, self._snd) end
    end
    function patch:FadeOut(secs) self:Stop() end
    function patch:ChangePitch(p, d) end
    function patch:ChangeVolume(v, d) end
    function patch:IsPlaying() return self._playing end
    function patch:SetSoundLevel(lvl) end
    return patch
end

-- Wrap ents.Create for case-insensitive engine classnames (e.g. "env_Explosion")
-- and return SENT proxy for scripted Lua entities so custom SENT methods (e.g. ent:DrawRope(), ent:Explode()) work!
local _storedSents = {}
local makeSentProxy
if ents and ents.Create then
    local _orig_ents_create = ents.Create
    ents.Create = function(cls, ...)
        local e = _orig_ents_create(cls, ...)
        if not e and type(cls) == "string" then
            local lower = string.lower(cls)
            if lower ~= cls then e = _orig_ents_create(lower, ...) end
        end
        if e and type(cls) == "string" and _storedSents[cls] and e.EntIndex then
            return makeSentProxy(_storedSents[cls], e:EntIndex())
        end
        return e
    end
end

-- Enhanced GMod SWEP registration wrapper: provides self.Weapon, self.Owner,
-- SWEP.Base lazy inheritance, NetworkVar/SetupDataTables, ViewModel sequences,
-- ShootBullet, CanPrimaryAttack, TakePrimaryAmmo, Clip1/SetClip1, DefaultReload,
-- SetNextPrimaryFire/SecondaryFire, SendWeaponAnim, SequenceDuration, EmitSound
local _rawSweps = {}
__gmod_raw_sweps = _rawSweps
local _swepInstances = {}
local function attachNetworkVarSupport(inst)
    inst._dt = inst._dt or {}
    function inst:NetworkVar(vtype, slot, name)
        if not name then return end
        local defaultVal = 0
        if vtype == "Bool" then defaultVal = false
        elseif vtype == "String" then defaultVal = ""
        elseif vtype == "Vector" then defaultVal = Vector(0, 0, 0)
        elseif vtype == "Angle" then defaultVal = Angle(0, 0, 0)
        elseif vtype == "Entity" then defaultVal = NULL
        end
        if self._dt[name] == nil then self._dt[name] = defaultVal end
        self["Get" .. name] = function(s)
            local v = s._dt[name]
            if v == nil then return defaultVal end
            return v
        end
        self["Set" .. name] = function(s, val)
            s._dt[name] = val
        end
    end
    function inst:DTVar(vtype, slot, name) self:NetworkVar(vtype, slot, name) end
end

local function lookupSwepField(SWEP, k, depth)
    if depth > 8 or type(SWEP) ~= "table" then return nil end
    if k == "BaseClass" then
        local bn = rawget(SWEP, "Base")
        if type(bn) == "string" and bn ~= "" and _rawSweps[bn] and _rawSweps[bn] ~= SWEP then
            return _rawSweps[bn]
        end
        return _rawSweps["weapon_base"] or {}
    end
    local v = rawget(SWEP, k)
    if v ~= nil then return v end
    local baseName = rawget(SWEP, "Base")
    if type(baseName) == "string" and baseName ~= "" then
        local baseTbl = _rawSweps[baseName] or _rawSweps["weapon_base"]
        if baseTbl and baseTbl ~= SWEP then
            return lookupSwepField(baseTbl, k, depth + 1)
        end
    end
    return nil
end

local function lookupSwepSubField(SWEP, tblName, k, depth)
    if depth > 8 or type(SWEP) ~= "table" then return nil end
    local sub = rawget(SWEP, tblName)
    if type(sub) == "table" and rawget(sub, k) ~= nil then
        return rawget(sub, k)
    end
    local baseName = rawget(SWEP, "Base")
    if type(baseName) == "string" and baseName ~= "" then
        local baseTbl = _rawSweps[baseName] or _rawSweps["weapon_base"]
        if baseTbl and baseTbl ~= SWEP then
            return lookupSwepSubField(baseTbl, tblName, k, depth + 1)
        end
    end
    return nil
end

-- Classify a GMod SWEP into 0=Ranged, 1=Melee, 2=Throwable, 3=Launcher/RPG
-- Resolves SWEP.Base inheritance lazily so base classes loaded later always apply!
local function classifySwep(SWEP, name)
    local ln = string.lower(tostring(name or ""))
    local ht = string.lower(tostring(lookupSwepField(SWEP, "HoldType", 0) or ""))
    local ammo1 = string.lower(tostring(lookupSwepSubField(SWEP, "Primary", "Ammo", 0) or ""))
    local clip1 = lookupSwepSubField(SWEP, "Primary", "ClipSize", 0)
    local drawAmmo = lookupSwepField(SWEP, "DrawAmmo", 0)
    local slot = lookupSwepField(SWEP, "Slot", 0)
    local meleeFlag = lookupSwepField(SWEP, "MeleeWeapon", 0)

    if meleeFlag == true or meleeFlag == 1
        or ht == "melee" or ht == "melee2" or ht == "knife" or ht == "fist" or ht == "crowbar"
        or string.find(ln, "knife", 1, true) or string.find(ln, "iceaxe", 1, true)
        or string.find(ln, "crowbar", 1, true) or string.find(ln, "melee", 1, true)
        or string.find(ln, "chainsaw", 1, true) or string.find(ln, "blade", 1, true)
        or string.find(ln, "sword", 1, true) or string.find(ln, "katana", 1, true)
        or string.find(ln, "stunstick", 1, true) or string.find(ln, "baton", 1, true)
        or string.find(ln, "df_", 1, true) == 1 then
        return 1
    end

    if ht == "grenade" or ht == "slam"
        or string.find(ln, "molotov", 1, true) or string.find(ln, "cocktail", 1, true)
        or string.find(ln, "hopwire", 1, true) or string.find(ln, "grenade", 1, true)
        or string.find(ln, "frag", 1, true) or string.find(ln, "slam", 1, true)
        or string.find(ammo1, "molotov", 1, true) or string.find(ammo1, "hopwire", 1, true)
        or string.find(ammo1, "grenade", 1, true) then
        return 2
    end

    if ht == "rpg"
        or string.find(ln, "rlauncher", 1, true) or string.find(ln, "rpg", 1, true)
        or string.find(ln, "rocket", 1, true) or string.find(ln, "launcher", 1, true)
        or string.find(ln, "sticky", 1, true) or string.find(ln, "flare", 1, true)
        or string.find(ln, "flamethrower", 1, true) or string.find(ln, "immolator", 1, true)
        or string.find(ln, "guardgun", 1, true) or string.find(ln, "cannon", 1, true)
        or string.find(ammo1, "rpg", 1, true) or string.find(ammo1, "rocket", 1, true) then
        return 3
    end

    if (clip1 == -1 or clip1 == 0) and (ammo1 == "" or ammo1 == "none") and (drawAmmo == false or slot == 0) then
        return 1
    end

    return 0
end

function __gmod_get_swep_meta(name)
    local SWEP = _rawSweps[name]
    if type(SWEP) ~= "table" then return nil end
    local cat = classifySwep(SWEP, name)
    local ht = tostring(lookupSwepField(SWEP, "HoldType", 0) or "")
    local clip1 = lookupSwepSubField(SWEP, "Primary", "ClipSize", 0)
    local defClip1 = lookupSwepSubField(SWEP, "Primary", "DefaultClip", 0)
    local ammo1 = lookupSwepSubField(SWEP, "Primary", "Ammo", 0)
    local auto1 = lookupSwepSubField(SWEP, "Primary", "Automatic", 0)
    local clip2 = lookupSwepSubField(SWEP, "Secondary", "ClipSize", 0)
    local defClip2 = lookupSwepSubField(SWEP, "Secondary", "DefaultClip", 0)
    local ammo2 = lookupSwepSubField(SWEP, "Secondary", "Ammo", 0)
    local auto2 = lookupSwepSubField(SWEP, "Secondary", "Automatic", 0)
    local drawAmmo = lookupSwepField(SWEP, "DrawAmmo", 0)
    local vmFov = lookupSwepField(SWEP, "ViewModelFOV", 0)
    local weight = lookupSwepField(SWEP, "Weight", 0)
    local autoTo = lookupSwepField(SWEP, "AutoSwitchTo", 0)
    local autoFrom = lookupSwepField(SWEP, "AutoSwitchFrom", 0)
    local spawnable = rawget(SWEP, "Spawnable")
    if spawnable == nil then spawnable = true end
    if string.find(string.lower(name), "_base", 1, true) then spawnable = false end

    if cat == 1 then
        clip1 = -1
        defClip1 = -1
        ammo1 = "none"
        drawAmmo = false
        if auto1 == nil then auto1 = false end
    elseif cat == 2 then
        if clip1 == nil then clip1 = -1 end
        if defClip1 == nil then defClip1 = 5 end
        if not ammo1 or ammo1 == "" then ammo1 = "Grenade" end
        if drawAmmo == nil then drawAmmo = true end
        if auto1 == nil then auto1 = false end
    elseif cat == 3 then
        if clip1 == nil then clip1 = 1 end
        if defClip1 == nil then defClip1 = 6 end
        if not ammo1 or ammo1 == "" then ammo1 = "RPG_Round" end
        if drawAmmo == nil then drawAmmo = true end
        if auto1 == nil then auto1 = false end
    else
        if clip1 == nil then clip1 = 30 end
        if defClip1 == nil then defClip1 = (clip1 > 0 and clip1 or 30) end
        if not ammo1 or ammo1 == "" then ammo1 = "AR2" end
        if drawAmmo == nil then drawAmmo = true end
        if auto1 == nil then auto1 = true end
    end

    if clip2 == nil then clip2 = -1 end
    if defClip2 == nil then defClip2 = -1 end
    if not ammo2 or ammo2 == "" then ammo2 = "none" end
    if auto2 == nil then auto2 = false end

    local slot = lookupSwepField(SWEP, "Slot", 0)
    if slot == nil then
        if cat == 1 then slot = 0
        elseif cat == 2 or cat == 3 then slot = 4
        elseif ht == "pistol" or ht == "revolver" then slot = 1
        elseif ht == "shotgun" then slot = 3
        else slot = 2 end
    end
    local slotPos = lookupSwepField(SWEP, "SlotPos", 0) or 1
    local printName = lookupSwepField(SWEP, "PrintName", 0) or name
    local vm = lookupSwepField(SWEP, "ViewModel", 0) or lookupSwepField(SWEP, "VModel", 0) or SWEP.__viewmodel or ""
    local wm = lookupSwepField(SWEP, "WorldModel", 0) or SWEP.__model or ""

    return {
        name = name,
        category = cat,
        hold_type = ht,
        ammo_type = tostring(ammo1),
        ammo2_type = tostring(ammo2),
        clip_size = tonumber(clip1) or -1,
        default_clip = tonumber(defClip1) or -1,
        clip2_size = tonumber(clip2) or -1,
        default_clip2 = tonumber(defClip2) or -1,
        primary_auto = (auto1 == true or auto1 == 1) and 1 or 0,
        secondary_auto = (auto2 == true or auto2 == 1) and 1 or 0,
        draw_ammo = (drawAmmo ~= false and drawAmmo ~= 0) and 1 or 0,
        view_model_fov = tonumber(vmFov) or 54,
        weight = tonumber(weight) or 5,
        auto_switch_to = (autoTo == true or autoTo == 1) and 1 or 0,
        auto_switch_from = (autoFrom ~= false and autoFrom ~= 0) and 1 or 0,
        spawnable = (spawnable ~= false and spawnable ~= 0) and 1 or 0,
        slot = tonumber(slot) or 2,
        slot_pos = tonumber(slotPos) or 1,
        print_name = tostring(printName),
        view_model = tostring(vm),
        world_model = tostring(wm),
    }
end

function __gmod_list_all_swep_meta()
    local out = {}
    for name, _ in pairs(_rawSweps) do
        local m = __gmod_get_swep_meta(name)
        if m then out[#out + 1] = m end
    end
    return out
end

local function makeSwepProxy(SWEP, entindex)
    local inst = _swepInstances[entindex]
    if inst then
        inst.Owner = (__gmod_swep and __gmod_swep.GetOwner and __gmod_swep.GetOwner(entindex)) or NULL
        if not inst._dtSetupDone then
            local setupFn = inst.SetupDataTables
            if type(setupFn) == "function" then
                inst._dtSetupDone = true
                pcall(setupFn, inst)
            end
        end
        return inst
    end
    inst = { _entindex = entindex }
    inst.Weapon = inst
    inst.Owner = (__gmod_swep and __gmod_swep.GetOwner and __gmod_swep.GetOwner(entindex)) or NULL
    attachNetworkVarSupport(inst)
    function inst:IsValid() return self._entindex ~= nil and self._entindex > 0 end
    function inst:EntIndex() return self._entindex or -1 end
    function inst:GetTable() return self end
    function inst:GetClass() return self.ClassName or rawget(SWEP, "ClassName") or "lua_weapon" end
    function inst:GetOwner()
        self.Owner = (__gmod_swep and __gmod_swep.GetOwner and __gmod_swep.GetOwner(self._entindex)) or NULL
        return self.Owner
    end
    function inst:SetWeaponHoldType(t) self._holdType = t end
    function inst:SetNPCMinBurst(n) self._npcMinBurst = n end
    function inst:SetNPCMaxBurst(n) self._npcMaxBurst = n end
    function inst:SetNPCFireRate(r) self._npcFireRate = r end
    function inst:SetNPCMinRest(r) self._npcMinRest = r end
    function inst:SetNPCMaxRest(r) self._npcMaxRest = r end
    function inst:GetNPCBurstSettings() return self._npcMinBurst or 1, self._npcMaxBurst or 3, self._npcFireRate or 0.1 end
    function inst:GetNPCRestTimes() return self._npcMinRest or 0.3, self._npcMaxRest or 0.6 end
    function inst:GetNPCBulletSpread(prof) return 5 end
    function inst:SetHoldType(t) self._holdType = t end
    function inst:GetHoldType() return self._holdType or lookupSwepField(SWEP, "HoldType", 0) or "normal" end
    function inst:SendWeaponAnim(act)
        if __gmod_swep and __gmod_swep.SendWeaponAnim then __gmod_swep.SendWeaponAnim(self._entindex, act or ACT_VM_PRIMARYATTACK) end
    end
    function inst:SetNextPrimaryFire(t)
        if __gmod_swep and __gmod_swep.SetNextPrimaryFire then __gmod_swep.SetNextPrimaryFire(self._entindex, t or CurTime()) end
    end
    function inst:SetNextSecondaryFire(t)
        if __gmod_swep and __gmod_swep.SetNextSecondaryFire then __gmod_swep.SetNextSecondaryFire(self._entindex, t or CurTime()) end
    end
    function inst:GetNextPrimaryFire()
        return (__gmod_swep and __gmod_swep.GetNextPrimaryFire and __gmod_swep.GetNextPrimaryFire(self._entindex)) or 0
    end
    function inst:GetNextSecondaryFire()
        return (__gmod_swep and __gmod_swep.GetNextSecondaryFire and __gmod_swep.GetNextSecondaryFire(self._entindex)) or 0
    end
    function inst:SequenceDuration(seq)
        local o = self:GetOwner()
        if IsValid(o) and o.GetViewModel then
            local vm = o:GetViewModel()
            if IsValid(vm) and vm.SequenceDuration then return vm:SequenceDuration(seq) end
        end
        return 0.5
    end
    function inst:NextThink(t) end
    function inst:GetMaxClip1()
        local c = lookupSwepSubField(SWEP, "Primary", "ClipSize", 0)
        return tonumber(c) or -1
    end
    function inst:GetMaxClip2()
        local c = lookupSwepSubField(SWEP, "Secondary", "ClipSize", 0)
        return tonumber(c) or -1
    end
    function inst:GetPrimaryAmmoType()
        local a = lookupSwepSubField(SWEP, "Primary", "Ammo", 0)
        if not a or a == "" or string.lower(tostring(a)) == "none" then return -1 end
        return 1
    end
    function inst:GetSecondaryAmmoType()
        local a = lookupSwepSubField(SWEP, "Secondary", "Ammo", 0)
        if not a or a == "" or string.lower(tostring(a)) == "none" then return -1 end
        return 1
    end
    function inst:Clip1()
        if __gmod_swep and __gmod_swep.Clip1 then return __gmod_swep.Clip1(self._entindex) end
        return self:GetMaxClip1()
    end
    function inst:SetClip1(n)
        if __gmod_swep and __gmod_swep.SetClip1 then __gmod_swep.SetClip1(self._entindex, n or 0) end
    end
    function inst:Clip2()
        if __gmod_swep and __gmod_swep.Clip2 then return __gmod_swep.Clip2(self._entindex) end
        return self:GetMaxClip2()
    end
    function inst:SetClip2(n)
        if __gmod_swep and __gmod_swep.SetClip2 then __gmod_swep.SetClip2(self._entindex, n or 0) end
    end
    function inst:Ammo1()
        local a = lookupSwepSubField(SWEP, "Primary", "Ammo", 0)
        if not a or a == "" or string.lower(tostring(a)) == "none" then return 0 end
        local o = self:GetOwner()
        if IsValid(o) and o.GetAmmoCount then return o:GetAmmoCount(a) end
        return 0
    end
    function inst:Ammo2()
        local a = lookupSwepSubField(SWEP, "Secondary", "Ammo", 0)
        if not a or a == "" or string.lower(tostring(a)) == "none" then return 0 end
        local o = self:GetOwner()
        if IsValid(o) and o.GetAmmoCount then return o:GetAmmoCount(a) end
        return 0
    end
    function inst:CanPrimaryAttack()
        if self:GetMaxClip1() <= 0 then return true end
        if self:Clip1() <= 0 then
            self:EmitSound("Weapon_Pistol.Empty")
            self:SetNextPrimaryFire(CurTime() + 0.2)
            self:Reload()
            return false
        end
        return true
    end
    function inst:CanSecondaryAttack()
        if self:GetMaxClip2() <= 0 then return true end
        return self:Clip2() > 0
    end
    function inst:TakePrimaryAmmo(n)
        n = tonumber(n) or 1
        if self:GetMaxClip1() > 0 then
            local c = self:Clip1() - n
            if c < 0 then c = 0 end
            self:SetClip1(c)
        else
            local a = lookupSwepSubField(SWEP, "Primary", "Ammo", 0)
            if a and a ~= "" and string.lower(tostring(a)) ~= "none" then
                local o = self:GetOwner()
                if IsValid(o) and o.RemoveAmmo then o:RemoveAmmo(n, a) end
            end
        end
    end
    function inst:TakeSecondaryAmmo(n)
        n = tonumber(n) or 1
        if self:GetMaxClip2() > 0 then
            local c = self:Clip2() - n
            if c < 0 then c = 0 end
            self:SetClip2(c)
        else
            local a = lookupSwepSubField(SWEP, "Secondary", "Ammo", 0)
            if a and a ~= "" and string.lower(tostring(a)) ~= "none" then
                local o = self:GetOwner()
                if IsValid(o) and o.RemoveAmmo then o:RemoveAmmo(n, a) end
            end
        end
    end
    function inst:DefaultReload(act)
        if self:GetMaxClip1() <= 0 then return false end
        if __gmod_swep and __gmod_swep.DefaultReload then
            return __gmod_swep.DefaultReload(self._entindex, act or ACT_VM_RELOAD)
        end
        return false
    end
    function inst:ShootBullet(damage, numBullets, aimcone)
        if __gmod_swep and __gmod_swep.ShootBullet then
            __gmod_swep.ShootBullet(self._entindex, damage or 10, numBullets or 1, aimcone or 0.02)
        end
    end
    function inst:FireBullets(tbl)
        if type(tbl) == "table" and __gmod_swep and __gmod_swep.FireBullets then
            __gmod_swep.FireBullets(self._entindex, tbl)
        end
    end
    function inst:EmitSound(snd)
        if __gmod_swep and __gmod_swep.EmitSound then __gmod_swep.EmitSound(self._entindex, tostring(snd or "")) end
    end
    function inst:StopSound(snd) end
    function inst:Idle() end
    function inst:StopIdle() end
    function inst:CallOnClient(fn, arg) end
    function inst:WaterLevel() return 0 end
    function inst:GetPos()
        local o = self:GetOwner()
        return (IsValid(o) and o.GetPos and o:GetPos()) or Vector(0, 0, 0)
    end
    function inst:GetAttachment(id)
        local o = self:GetOwner()
        return {
            Pos = (IsValid(o) and o.GetShootPos and o:GetShootPos()) or Vector(0, 0, 0),
            Ang = (IsValid(o) and o.EyeAngles and o:EyeAngles()) or Angle(0, 0, 0),
        }
    end
    function inst:ShootEffects()
        self:SendWeaponAnim(ACT_VM_PRIMARYATTACK)
        local o = self:GetOwner()
        if IsValid(o) then
            if o.MuzzleFlash then o:MuzzleFlash() end
            if o.SetAnimation then o:SetAnimation(PLAYER_ATTACK1) end
        end
    end
    inst._vars = {}
    function inst:SetVar(k, v) self._vars[k] = v end
    function inst:GetVar(k, def) if self._vars[k] ~= nil then return self._vars[k] end return def end
    for _, suffix in ipairs({ "Int", "Float", "String", "Bool", "Vector", "Angle", "Entity", "Var" }) do
        inst["GetNW" .. suffix] = function(self, k, def)
            local t = _entNW[self._entindex]
            if t and t[k] ~= nil then return t[k] end
            return def
        end
        inst["SetNW" .. suffix] = function(self, k, v)
            _entNW[self._entindex] = _entNW[self._entindex] or {}
            _entNW[self._entindex][k] = v
        end
        inst["GetNW2" .. suffix] = inst["GetNW" .. suffix]
        inst["SetNW2" .. suffix] = inst["SetNW" .. suffix]
        inst["GetNetworked" .. suffix] = inst["GetNW" .. suffix]
        inst["SetNetworked" .. suffix] = inst["SetNW" .. suffix]
    end
    setmetatable(inst, {
        __index = function(t, k)
            return lookupSwepField(SWEP, k, 0)
        end
    })
    _swepInstances[entindex] = inst
    local setupFn = inst.SetupDataTables
    if type(setupFn) == "function" then
        inst._dtSetupDone = true
        pcall(setupFn, inst)
    end
    return inst
end

local _storedSweps = {}
weapon = weapon or {}
function weapon.register(SWEP, name)
    if type(SWEP) ~= "table" or not name or name == "" then return false end
    SWEP.ClassName = SWEP.ClassName or name
    _rawSweps[name] = SWEP
    _storedSweps[name] = SWEP
    local function wrapLazy(methodName, fallbackName)
        return function(entindex, ...)
            local proxy = makeSwepProxy(SWEP, entindex)
            local fn = proxy[methodName] or (fallbackName and proxy[fallbackName])
            if type(fn) ~= "function" then return nil end
            local ok, ret = pcall(fn, proxy, ...)
            if not ok then
                ErrorNoHalt("SWEP '" .. tostring(name) .. ":" .. tostring(methodName) .. "': " .. tostring(ret))
                return nil
            end
            return ret
        end
    end
    local meta = __gmod_get_swep_meta(name)
    local def = {
        model      = (meta and meta.world_model ~= "" and meta.world_model) or SWEP.WorldModel or SWEP.__model or "models/weapons/w_irifle.mdl",
        world_model = (meta and meta.world_model ~= "" and meta.world_model) or SWEP.WorldModel or SWEP.__model or "models/weapons/w_irifle.mdl",
        view_model = (meta and meta.view_model ~= "" and meta.view_model) or SWEP.ViewModel or SWEP.__viewmodel or "models/weapons/v_irifle.mdl",
        print_name = (meta and meta.print_name) or SWEP.PrintName or name,
        slot       = (meta and meta.slot) or SWEP.Slot or 2,
        slot_pos   = (meta and meta.slot_pos) or SWEP.SlotPos or 1,
        ammo_type  = (meta and meta.ammo_type) or (SWEP.Primary and SWEP.Primary.Ammo) or "none",
        clip_size  = (meta and meta.clip_size) or (SWEP.Primary and SWEP.Primary.ClipSize) or -1,
        clip1      = (meta and meta.clip_size and meta.clip_size > 0 and meta.clip_size) or -1,
        category   = (meta and meta.category) or 0,
        spawnable  = (meta and meta.spawnable) or 1,
        damage     = (SWEP.Primary and SWEP.Primary.Damage) or SWEP.Damage or 15,
        fire_rate  = (SWEP.Primary and SWEP.Primary.Delay) or 0.15,
        shots      = (SWEP.Primary and SWEP.Primary.NumShots) or 1,
        spread     = (SWEP.Primary and SWEP.Primary.Cone) or 0.02,
        OnSpawn         = wrapLazy("Initialize", "OnSpawn"),
        Tick            = wrapLazy("Tick"),
        Think           = wrapLazy("Think"),
        ItemPostFrame   = wrapLazy("ItemPostFrame"),
        PrimaryAttack   = wrapLazy("PrimaryAttack"),
        SecondaryAttack = wrapLazy("SecondaryAttack"),
        Reload          = wrapLazy("Reload"),
        OnDeploy        = wrapLazy("Deploy"),
        OnHolster       = wrapLazy("Holster"),
        OnRemove        = function(entindex) _swepInstances[entindex] = nil end,
    }
    if weapons and weapons.Register then
        weapons.Register(def, name)
        return true
    end
    return false
end

-- 10. GMod Registry Libraries (scripted_ents / weapons / list / language / spawnmenu / properties / cleanup / duplicator)
-- Enhanced GMod SENT (Scripted Entity) proxy so ENT:Initialize/Think/Touch/PhysicsCollide/Use/OnTakeDamage
-- receive a real entity object (self.Entity = self, delegating all Entity C++ methods + ENT fields)
local _sentInstances = {}
makeSentProxy = function(ENT, entindex)
    local inst = _sentInstances[entindex]
    if inst then
        inst._ent = (Entity and Entity(entindex)) or NULL
        return inst
    end
    local realEnt = (Entity and Entity(entindex)) or NULL
    inst = { _entindex = entindex, _ent = realEnt }
    inst.Entity = inst
    attachNetworkVarSupport(inst)
    setmetatable(inst, {
        __index = function(t, k)
            local v = ENT[k]
            if v ~= nil then return v end
            local re = rawget(t, "_ent")
            if re and re ~= NULL then
                local fn = re[k]
                if type(fn) == "function" then
                    return function(_, ...) return fn(re, ...) end
                end
                if fn ~= nil then return fn end
            end
            return nil
        end
    })
    _sentInstances[entindex] = inst
    return inst
end

entity = entity or {}
function entity.register(ENT, name)
    if type(ENT) ~= "table" or not name or name == "" then return false end
    local function wrap(methodName)
        local fn = ENT[methodName]
        if type(fn) ~= "function" then return nil end
        return function(entindex, ...)
            local proxy = makeSentProxy(ENT, entindex)
            local ok, ret = pcall(fn, proxy, ...)
            if not ok then
                ErrorNoHalt("SENT '" .. tostring(name) .. ":" .. tostring(methodName) .. "': " .. tostring(ret))
                return nil
            end
            return ret
        end
    end
    local isAI = (ENT.Type == "ai" or ENT.Type == "nextbot")
    local def = {
        model     = ENT.Model or ENT.__model or "",
        health    = ENT.Health or ENT.StartHealth or 100,
        native_ai = isAI and 1 or 0,
        OnSpawn   = wrap("Initialize") or wrap("OnSpawn"),
        Think     = wrap("Think"),
        Touch     = (type(ENT.Touch or ENT.StartTouch) == "function") and function(entindex, otherIdx)
            local fn = ENT.Touch or ENT.StartTouch
            local proxy = makeSentProxy(ENT, entindex)
            local hitEnt = (type(otherIdx) == "number" and otherIdx >= 0 and Entity and Entity(otherIdx)) or otherIdx or NULL
            local ok, ret = pcall(fn, proxy, hitEnt)
            if not ok then
                ErrorNoHalt("SENT '" .. tostring(name) .. ":Touch': " .. tostring(ret))
                return nil
            end
            return ret
        end or nil,
        PhysicsCollide = (type(ENT.PhysicsCollide) == "function") and function(entindex, otherIdx)
            local proxy = makeSentProxy(ENT, entindex)
            local hitEnt = (type(otherIdx) == "number" and otherIdx >= 0 and Entity and Entity(otherIdx)) or (Entity and Entity(0)) or NULL
            local pos = (proxy.GetPos and proxy:GetPos()) or Vector(0, 0, 0)
            local vel = (proxy.GetVelocity and proxy:GetVelocity()) or Vector(0, 0, 0)
            local speed = (vel and vel.Length and vel:Length()) or 250
            local data = {
                HitEntity = hitEnt,
                HitPos = pos,
                HitNormal = Vector(0, 0, 1),
                HitSpeed = vel,
                OurOldVelocity = vel,
                TheirOldVelocity = Vector(0, 0, 0),
                Speed = speed,
                DeltaTime = 0.05,
                HitObject = (IsValid(hitEnt) and hitEnt.GetPhysicsObject and hitEnt:GetPhysicsObject()) or nil,
                PhysObject = proxy:GetPhysicsObject(),
            }
            local ok, ret = pcall(ENT.PhysicsCollide, proxy, data, proxy:GetPhysicsObject())
            if not ok then
                ErrorNoHalt("SENT '" .. tostring(name) .. ":PhysicsCollide': " .. tostring(ret))
                return nil
            end
            return ret
        end or nil,
        Use       = wrap("Use"),
        OnTakeDamage = wrap("OnTakeDamage"),
        OnDeath   = wrap("OnDeath") or wrap("OnKilled"),
        OnRemove  = function(entindex)
            local fn = ENT.OnRemove
            if type(fn) == "function" and _sentInstances[entindex] then
                pcall(fn, _sentInstances[entindex])
            end
            _sentInstances[entindex] = nil
        end,
    }
    if npcs and npcs.Register then
        npcs.Register(name, def)
        return true
    end
    return false
end

scripted_ents = scripted_ents or {}
function __gmod_lookup_sent_member(entindex, classname, key)
    local inst = _sentInstances[entindex]
    local clsTbl = _storedSents[classname]
    if not inst and clsTbl then
        inst = makeSentProxy(clsTbl, entindex)
    end
    if not inst then return nil end
    local v = inst[key]
    if type(v) == "function" then
        return function(selfArg, ...)
            return v(inst, ...)
        end
    end
    return v
end
function scripted_ents.Register(tbl, name)
    if type(tbl) ~= "table" or not name then return end
    tbl.ClassName = tbl.ClassName or name
    _storedSents[name] = tbl
    if entity and entity.register then entity.register(tbl, name) end
end
function scripted_ents.Get(name) return table.Copy(_storedSents[name]) end
function scripted_ents.GetStored(name) return _storedSents[name] end
function scripted_ents.GetList() return _storedSents end

weapons = weapons or {}
local _orig_wpn_reg = weapons.Register
function weapons.Register(tbl, name)
    if type(tbl) == "string" and type(name) == "table" then
        tbl, name = name, tbl
    end
    if type(tbl) == "table" and name then
        tbl.ClassName = tbl.ClassName or name
        _storedSweps[name] = tbl
    end
    if _orig_wpn_reg then return _orig_wpn_reg(name, tbl) end
end
function weapons.Get(name)
    local t = _storedSweps[name] or _rawSweps[name]
    if type(t) ~= "table" then return nil end
    local copy = table.Copy(t)
    -- Merge BaseClass fields so weapons.Get(cls).Primary.ClipSize etc. match GMod behavior
    local bn = rawget(t, "Base")
    if type(bn) == "string" and bn ~= "" and bn ~= name then
        local bt = _storedSweps[bn] or _rawSweps[bn]
        if type(bt) == "table" then
            for k, v in pairs(bt) do
                if copy[k] == nil then copy[k] = table.Copy(v)
                elseif type(copy[k]) == "table" and type(v) == "table" then
                    for sk, sv in pairs(v) do
                        if copy[k][sk] == nil then copy[k][sk] = sv end
                    end
                end
            end
        end
    end
    copy.Primary = copy.Primary or { ClipSize = -1, DefaultClip = -1, Automatic = false, Ammo = "none" }
    copy.Secondary = copy.Secondary or { ClipSize = -1, DefaultClip = -1, Automatic = false, Ammo = "none" }
    return copy
end
function weapons.GetStored(name) return _storedSweps[name] or _rawSweps[name] end
function weapons.GetList()
    local out, seen = {}, {}
    for k, v in pairs(_storedSweps) do seen[k] = true; out[#out + 1] = v end
    for k, v in pairs(_rawSweps) do if not seen[k] then out[#out + 1] = v end end
    return out
end

local _lists = {}
list = list or {}
function list.Set(name, key, val)
    _lists[name] = _lists[name] or {}
    _lists[name][key] = val
end
function list.Add(name, val)
    _lists[name] = _lists[name] or {}
    _lists[name][#_lists[name] + 1] = val
end
function list.Get(name) return table.Copy(_lists[name] or {}) end
function list.GetForEdit(name) _lists[name] = _lists[name] or {}; return _lists[name] end
function list.HasEntry(name, key) return _lists[name] ~= nil and _lists[name][key] ~= nil end

local _lang = {}
language = language or {}
function language.Add(k, v) _lang[k] = v end
function language.GetPhrase(k) return _lang[k] or tostring(k) end

spawnmenu = spawnmenu or {}
spawnmenu.AddToolMenuOption = spawnmenu.AddToolMenuOption or function() end
spawnmenu.AddToolTab = spawnmenu.AddToolTab or function() end
spawnmenu.AddCreationTab = spawnmenu.AddCreationTab or function() end
spawnmenu.AddContentType = spawnmenu.AddContentType or function() end
spawnmenu.GetPropTable = spawnmenu.GetPropTable or function() return {} end

properties = properties or {}
properties.Add = properties.Add or function() end

cleanup = cleanup or {}
cleanup.Register = cleanup.Register or function() end
cleanup.Add = cleanup.Add or function(ply, kind, ent)
    if undo and undo.AddEntity and IsValid(ent) then undo.AddEntity(ent) end
end

duplicator = duplicator or {}
duplicator.RegisterEntityClass = duplicator.RegisterEntityClass or function() end
duplicator.RegisterEntityModifier = duplicator.RegisterEntityModifier or function() end
duplicator.RegisterConstraint = duplicator.RegisterConstraint or function() end

sound = sound or {}
sound.Add = sound.Add or function(tbl) end
sound.Play = sound.Play or function(name, pos, lvl, pitch, vol)
    if CLIENT and surface and surface.PlaySound then surface.PlaySound(name) end
end

effects = effects or {}
effects.Register = effects.Register or function() end

game = game or {}
game.AddAmmoType = game.AddAmmoType or function(tbl) end
game.SinglePlayer = game.SinglePlayer or function() return true end
game.MaxPlayers = game.MaxPlayers or function() return 1 end
game.GetWorld = game.GetWorld or function() return Entity and Entity(0) or nil end
game.CleanUpMap = game.CleanUpMap or function()
    if RunConsoleCommand then RunConsoleCommand("gmod_cleanup") end
end

team = team or {}
local _teams = {}
team.SetUp = function(id, name, col) _teams[id] = { name = name, color = col or color_white } end
team.GetName = function(id) return (_teams[id] and _teams[id].name) or "Default" end
team.GetColor = function(id) return (_teams[id] and _teams[id].color) or color_white end
team.NumPlayers = function(id) return 0 end

-- 11. Extended util.* & net.*
util = util or {}
if util.TraceLine then
    local _orig_tl = util.TraceLine
    util.TraceLine = function(a, b, c, d)
        if type(a) == "table" and (a.start or a.startpos) and a.endpos then
            local ok, tr = pcall(_orig_tl, a)
            if ok and type(tr) == "table" then return tr end
            return {
                Hit = false, HitWorld = false, HitNonWorld = false,
                HitSky = false, HitNoDraw = false, StartSolid = false, AllSolid = false,
                StartPos = a.start or a.startpos, HitPos = a.endpos, HitNormal = Vector(0,0,1), Normal = Vector(0,0,0),
                Fraction = 1, FractionLeftSolid = 0, HitGroup = 0, HitBox = 0, PhysicsBone = 0,
                SurfaceProps = 0, MatType = 0, HitTexture = "", Entity = NULL
            }
        end
        return _orig_tl(a, b, c, d)
    end
end
if util.TraceHull then
    local _orig_th = util.TraceHull
    util.TraceHull = function(a, b, c, d, e, f)
        if type(a) == "table" and (a.start or a.startpos) and a.endpos then
            local ok, tr = pcall(_orig_th, a)
            if ok and type(tr) == "table" then return tr end
            return {
                Hit = false, HitWorld = false, HitNonWorld = false,
                HitSky = false, HitNoDraw = false, StartSolid = false, AllSolid = false,
                StartPos = a.start or a.startpos, HitPos = a.endpos, HitNormal = Vector(0,0,1), Normal = Vector(0,0,0),
                Fraction = 1, FractionLeftSolid = 0, HitGroup = 0, HitBox = 0, PhysicsBone = 0,
                SurfaceProps = 0, MatType = 0, HitTexture = "", Entity = NULL
            }
        end
        return _orig_th(a, b, c, d, e, f)
    end
end
util.SharedRandom = util.SharedRandom or function(name, lo, hi, seed)
    lo = lo or 0; hi = hi or 1
    local s = tonumber(seed) or 0
    local h = math.sin(s * 12.9898 + #tostring(name or "") * 78.233) * 43758.5453
    local frac = h - math.floor(h)
    return lo + (hi - lo) * frac
end
util.AddNetworkString = util.AddNetworkString or function(name) return 1 end
util.PrecacheSound = util.PrecacheSound or function(snd) end
util.PrecacheModel = util.PrecacheModel or function(mdl) end
util.BlastDamage = util.BlastDamage or function(inflictor, attacker, origin, radius, damage)
    if not SERVER or not ents or not ents.FindInSphere then return end
    radius = tonumber(radius) or 150
    damage = tonumber(damage) or 100
    if radius <= 0 or damage <= 0 or not origin then return end
    local ox = origin.x or origin[1] or 0
    local oy = origin.y or origin[2] or 0
    local oz = origin.z or origin[3] or 0
    for _, ent in ipairs(ents.FindInSphere(origin, radius) or {}) do
        if IsValid(ent) and ent ~= inflictor then
            local p = ent.GetPos and ent:GetPos()
            if p then
                local dx = (p.x or p[1] or 0) - ox
                local dy = (p.y or p[2] or 0) - oy
                local dz = (p.z or p[3] or 0) - oz
                local dist = math.sqrt(dx * dx + dy * dy + dz * dz)
                local scale = math.max(0.15, 1.0 - dist / radius)
                if ent.TakeDamage then
                    pcall(ent.TakeDamage, ent, damage * scale, attacker, inflictor)
                end
            end
        end
    end
end
undo = undo or {}
undo.Create = undo.Create or function(name) end
undo.AddEntity = undo.AddEntity or function(ent) end
undo.SetPlayer = undo.SetPlayer or function(ply) end
undo.SetCustomUndoText = undo.SetCustomUndoText or function(txt) end
undo.Finish = undo.Finish or function() end

constraint = constraint or {}
constraint.Rope = constraint.Rope or function(...) return NULL, NULL end
constraint.Weld = constraint.Weld or function(...) return NULL end
constraint.Elastic = constraint.Elastic or function(...) return NULL, NULL end
constraint.NoCollide = constraint.NoCollide or function(...) return NULL end
constraint.Axis = constraint.Axis or function(...) return NULL end
constraint.Keepupright = constraint.Keepupright or function(...) return NULL end

util.Decal = util.Decal or function(name, pos1, pos2) end
util.Effect = util.Effect or function(name, data) end
util.GetPlayerTrace = util.GetPlayerTrace or function(ply, dir)
    if not IsValid(ply) then
        return { start = Vector(0,0,0), endpos = Vector(0,0,0), filter = ply }
    end
    local start = (ply.EyePos and ply:EyePos()) or (ply.GetShootPos and ply:GetShootPos()) or ply:GetPos()
    local d = dir or (ply.GetAimVector and ply:GetAimVector()) or Vector(1, 0, 0)
    return {
        start = start,
        endpos = Vector((start.x or start[1] or 0) + (d.x or d[1] or 0) * 32768,
                        (start.y or start[2] or 0) + (d.y or d[2] or 0) * 32768,
                        (start.z or start[3] or 0) + (d.z or d[3] or 0) * 32768),
        filter = ply
    }
end
util.ParticleEffect = util.ParticleEffect or function(name, pos, ang, ent) end
util.IsValidModel = util.IsValidModel or function(m) return type(m) == "string" and #m > 0 end
util.IsValidProp = util.IsValidProp or util.IsValidModel
util.CRC = util.CRC or function(s) return tostring(#tostring(s or "")) end
function EffectData()
    local d = {}
    for _, n in ipairs({"Origin","Start","Normal","Angles","Scale","Magnitude","Radius","Entity","Flags","Color","Attachment","SurfaceProp","DamageType","HitBox"}) do
        d["Set" .. n] = function(self, v) self["_" .. n] = v end
        d["Get" .. n] = function(self) return self["_" .. n] end
    end
    return d
end

net = net or {}
net.Broadcast = net.Broadcast or function()
    if net.Send then pcall(net.Send) end
end
net.SendOmit = net.SendOmit or net.Broadcast
net.SendPAS  = net.SendPAS  or net.Broadcast
net.SendPVS  = net.SendPVS  or net.Broadcast
net.WriteBit = net.WriteBit or function(v) if net.WriteInt then net.WriteInt(v and 1 or 0) end end
net.ReadBit  = net.ReadBit  or function() return net.ReadInt and net.ReadInt() or 0 end
net.WriteBool = net.WriteBool or function(v) if net.WriteInt then net.WriteInt(v and 1 or 0) end end
net.ReadBool  = net.ReadBool  or function() return (net.ReadInt and net.ReadInt() or 0) ~= 0 end
net.WriteFloat = net.WriteFloat or function(v) if net.WriteString then net.WriteString(tostring(v or 0)) end end
net.ReadFloat  = net.ReadFloat  or function() return tonumber(net.ReadString and net.ReadString() or "0") or 0 end
net.WriteDouble = net.WriteDouble or net.WriteFloat
net.ReadDouble  = net.ReadDouble  or net.ReadFloat
net.WriteEntity = net.WriteEntity or function(e) if net.WriteInt then net.WriteInt((e and e.EntIndex and e:EntIndex()) or 0) end end
net.ReadEntity  = net.ReadEntity  or function() return Entity and Entity(net.ReadInt and net.ReadInt() or 0) or NULL end
net.WriteColor = net.WriteColor or function(c) end
net.ReadColor  = net.ReadColor  or function() return Color(255,255,255,255) end
net.WriteTable = net.WriteTable or function(t) end
net.ReadTable  = net.ReadTable  or function() return {} end
net.WriteUInt = net.WriteUInt or function(v, bits) if net.WriteInt then net.WriteInt(v) end end
net.ReadUInt  = net.ReadUInt  or function(bits) return net.ReadInt and net.ReadInt() or 0 end
net.WriteAngle = net.WriteAngle or function(a)
    if net.WriteVector then net.WriteVector(Vector(a.p or 0, a.y or 0, a.r or 0)) end
end
net.ReadAngle = net.ReadAngle or function()
    local v = net.ReadVector and net.ReadVector() or Vector(0,0,0)
    return Angle(v.x, v.y, v.z)
end
net.WriteColor = net.WriteColor or function(c)
    if net.WriteString then net.WriteString(string.format("%d %d %d %d", c.r or 255, c.g or 255, c.b or 255, c.a or 255)) end
end
net.ReadColor = net.ReadColor or function()
    local s = net.ReadString and net.ReadString() or "255 255 255 255"
    local r, g, b, a = s:match("(%d+)%s+(%d+)%s+(%d+)%s+(%d+)")
    return Color(tonumber(r) or 255, tonumber(g) or 255, tonumber(b) or 255, tonumber(a) or 255)
end

-- 12. Material + Client Graphics Libraries (draw.* / cam.* / render.* / Derma vgui.*)
function Material(path, params)
    local texId = (CLIENT and surface and surface.GetTextureID) and surface.GetTextureID(path) or 0
    local m = { _name = tostring(path or ""), _tex = texId, _vals = {} }
    function m:GetName() return self._name end
    function m:GetShader() return "UnlitGeneric" end
    function m:IsError() return false end
    function m:Width() return 64 end
    function m:Height() return 64 end
    function m:GetInt(k) return tonumber(self._vals[k]) or 0 end
    function m:GetFloat(k) return tonumber(self._vals[k]) or 0 end
    function m:GetString(k) return tostring(self._vals[k] or "") end
    function m:GetVector(k) return self._vals[k] or Vector(1, 1, 1) end
    function m:GetTexture(k) return nil end
    function m:SetInt(k, v) self._vals[k] = v end
    function m:SetFloat(k, v) self._vals[k] = v end
    function m:SetString(k, v) self._vals[k] = v end
    function m:SetVector(k, v) self._vals[k] = v end
    function m:SetTexture(k, v) self._vals[k] = v end
    function m:Recompute() end
    return m
end

if CLIENT then

    draw = draw or {}
    function draw.NoTexture()
        if surface and surface.SetTexture then surface.SetTexture(-1) end
    end
    function draw.RoundedBox(radius, x, y, w, h, col)
        if not surface then return end
        col = col or color_black
        surface.SetDrawColor(col.r or 0, col.g or 0, col.b or 0, col.a or 255)
        surface.DrawRect(x, y, w, h)
    end
    function draw.RoundedBoxEx(radius, x, y, w, h, col)
        draw.RoundedBox(radius, x, y, w, h, col)
    end
    function draw.SimpleText(text, font, x, y, col, xalign, yalign)
        if not surface then return 0, 0 end
        text = tostring(text or "")
        surface.SetFont(font or "Default")
        local tw, th = surface.GetTextSize(text)
        x = x or 0; y = y or 0
        if xalign == TEXT_ALIGN_CENTER then x = x - tw * 0.5
        elseif xalign == TEXT_ALIGN_RIGHT then x = x - tw end
        if yalign == TEXT_ALIGN_CENTER then y = y - th * 0.5
        elseif yalign == TEXT_ALIGN_BOTTOM then y = y - th end
        col = col or color_white
        surface.SetTextColor(col.r or 255, col.g or 255, col.b or 255, col.a or 255)
        surface.SetTextPos(math.floor(x), math.floor(y))
        surface.DrawText(text)
        return tw, th
    end
    function draw.SimpleTextOutlined(text, font, x, y, col, xalign, yalign, outlinewidth, outlinecol)
        outlinewidth = outlinewidth or 1
        outlinecol = outlinecol or color_black
        draw.SimpleText(text, font, (x or 0) + outlinewidth, (y or 0) + outlinewidth, outlinecol, xalign, yalign)
        return draw.SimpleText(text, font, x, y, col, xalign, yalign)
    end
    function draw.DrawText(text, font, x, y, col, xalign)
        local lines = string.Explode("\n", tostring(text or ""))
        local cy = y or 0
        for i = 1, #lines do
            local _, th = draw.SimpleText(lines[i], font, x, cy, col, xalign, TEXT_ALIGN_TOP)
            cy = cy + math.max(th, 14)
        end
    end
    function draw.WordBox(bordersize, x, y, text, font, boxcol, textcol)
        surface.SetFont(font or "Default")
        local tw, th = surface.GetTextSize(tostring(text or ""))
        local b = bordersize or 4
        draw.RoundedBox(4, x, y, tw + b * 2, th + b * 2, boxcol or color_black)
        draw.SimpleText(text, font, x + b, y + b, textcol or color_white)
        return tw + b * 2, th + b * 2
    end
    function draw.Text(tab)
        if type(tab) ~= "table" then return end
        draw.SimpleText(tab.text, tab.font, tab.pos and tab.pos[1] or 0, tab.pos and tab.pos[2] or 0,
            tab.color, tab.xalign, tab.yalign)
    end

    cam = cam or {}
    cam.Start2D = cam.Start2D or function() end
    cam.End2D = cam.End2D or function() end
    cam.Start3D = cam.Start3D or function() end
    cam.End3D = cam.End3D or function() end
    cam.Start3D2D = cam.Start3D2D or function() end
    cam.End3D2D = cam.End3D2D or function() end
    cam.IgnoreZ = cam.IgnoreZ or function() end

    render = render or {}
    render.SetMaterial = render.SetMaterial or function() end
    render.DrawSprite = render.DrawSprite or function() end
    render.DrawBeam = render.DrawBeam or function() end
    render.DrawLine = render.DrawLine or function() end
    render.GetLightColor = render.GetLightColor or function() return Vector(1, 1, 1) end

    -- Lightweight Derma / VGUI panel tree (prevents crashes & draws basic addon panels)
    local _vguiClasses = {}
    local _rootPanels = {}
    local PanelMT = _metaTables.Panel
    PanelMT.__index = PanelMT

    function PanelMT:IsValid() return not self._removed end
    function PanelMT:SetPos(x, y) self._x = x or 0; self._y = y or 0 end
    function PanelMT:GetPos() return self._x or 0, self._y or 0 end
    function PanelMT:SetSize(w, h) self._w = w or 100; self._h = h or 30 end
    function PanelMT:GetSize() return self._w or 100, self._h or 30 end
    function PanelMT:SetWide(w) self._w = w or 100 end
    function PanelMT:SetTall(h) self._h = h or 30 end
    function PanelMT:GetWide() return self._w or 100 end
    function PanelMT:GetTall() return self._h or 30 end
    function PanelMT:Center()
        local sw = ScrW and ScrW() or 1280
        local sh = ScrH and ScrH() or 720
        self._x = math.floor((sw - (self._w or 200)) * 0.5)
        self._y = math.floor((sh - (self._h or 150)) * 0.5)
    end
    function PanelMT:SetTitle(t) self._title = tostring(t or "") end
    function PanelMT:SetText(t) self._text = tostring(t or "") end
    function PanelMT:GetText() return self._text or "" end
    function PanelMT:SetFont(f) self._font = f end
    function PanelMT:SetTextColor(c) self._textColor = c end
    function PanelMT:SetColor(c) self._color = c end
    function PanelMT:SetVisible(b) self._visible = (b ~= false) end
    function PanelMT:IsVisible() return self._visible ~= false and not self._removed end
    function PanelMT:MakePopup() self._visible = true end
    function PanelMT:ShowCloseButton(b) self._showClose = b end
    function PanelMT:SetDraggable(b) self._draggable = b end
    function PanelMT:SetSizable(b) self._sizable = b end
    function PanelMT:SetDeleteOnClose(b) self._delOnClose = b end
    function PanelMT:Dock(d) self._dock = d end
    function PanelMT:DockMargin(l, t, r, b) end
    function PanelMT:DockPadding(l, t, r, b) end
    function PanelMT:SizeToContents() end
    function PanelMT:SetValue(v) self._value = v end
    function PanelMT:GetValue() return self._value end
    function PanelMT:SetChecked(b) self._value = b end
    function PanelMT:GetChecked() return self._value == true end
    function PanelMT:SetMin(v) self._min = v end
    function PanelMT:SetMax(v) self._max = v end
    function PanelMT:SetDecimals(v) self._dec = v end
    function PanelMT:SetConVar(cv) self._convar = cv end
    function PanelMT:AddChoice(txt, data) end
    function PanelMT:AddColumn(txt) end
    function PanelMT:AddLine(...) end
    function PanelMT:AddSheet(name, pnl) return { Panel = pnl } end
    function PanelMT:SetParent(p)
        self._parent = p
        if p and p._children then p._children[#p._children + 1] = self end
    end
    function PanelMT:GetParent() return self._parent end
    function PanelMT:Add(cls) return vgui.Create(cls, self) end
    function PanelMT:AddItem(child) if child then child:SetParent(self) end end
    function PanelMT:Close()
        self._visible = false
        if self._delOnClose ~= false then self:Remove() end
    end
    function PanelMT:Remove()
        self._removed = true
        self._visible = false
        table.RemoveByValue(_rootPanels, self)
    end
    function PanelMT:_DrawRecursive(ox, oy)
        if not self:IsVisible() then return end
        local x, y = ox + (self._x or 0), oy + (self._y or 0)
        local w, h = self._w or 100, self._h or 30
        if self.Paint then
            pcall(self.Paint, self, w, h)
        elseif self._class == "DFrame" then
            draw.RoundedBox(4, x, y, w, h, Color(20, 26, 34, 220))
            draw.RoundedBox(4, x, y, w, 24, Color(35, 110, 175, 240))
            draw.SimpleText(self._title or "Window", "Default", x + 8, y + 4, color_white)
        elseif self._class == "DButton" then
            draw.RoundedBox(4, x, y, w, h, Color(45, 58, 74, 230))
            draw.SimpleText(self._text or "Button", "Default", x + w * 0.5, y + h * 0.5, color_white, TEXT_ALIGN_CENTER, TEXT_ALIGN_CENTER)
        elseif self._class == "DLabel" then
            draw.SimpleText(self._text or "", self._font or "Default", x, y, self._textColor or color_white)
        elseif self._class == "DPanel" then
            draw.RoundedBox(2, x, y, w, h, Color(28, 34, 44, 190))
        end
        for _, ch in ipairs(self._children or {}) do
            ch:_DrawRecursive(x, y)
        end
    end

    vgui = vgui or {}
    function vgui.Register(name, tbl, base)
        _vguiClasses[name] = { tbl = tbl, base = base }
        return tbl
    end
    function vgui.Create(cls, parent)
        local p = setmetatable({
            _class = cls or "Panel",
            _x = 0, _y = 0, _w = 200, _h = 120,
            _visible = true, _removed = false,
            _children = {}, _parent = parent
        }, PanelMT)
        if _vguiClasses[cls] and type(_vguiClasses[cls].tbl) == "table" then
            for k, v in pairs(_vguiClasses[cls].tbl) do p[k] = v end
        end
        if parent and parent._children then
            parent._children[#parent._children + 1] = p
        else
            _rootPanels[#_rootPanels + 1] = p
        end
        if p.Init then pcall(p.Init, p) end
        return p
    end

    derma = derma or {}
    derma.DefineControl = function(name, desc, tbl, base) return vgui.Register(name, tbl, base) end
    derma.GetDefaultSkin = function() return {} end

    -- Internal hook to render visible lightweight Derma panels during HUDPaint
    function __GModDrawDermaPanels()
        for i = #_rootPanels, 1, -1 do
            local p = _rootPanels[i]
            if p._removed then
                table.remove(_rootPanels, i)
            elseif p:IsVisible() then
                p:_DrawRecursive(0, 0)
            end
        end
    end
end
)GMOD_LUA";

#endif // GMOD_COMPAT_LUA_H
