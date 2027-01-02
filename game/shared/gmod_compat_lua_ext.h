//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: Extended Garry's Mod standard API compatibility pack (Part 2).
//   Provides full GMod enum coverage, bit/math/table/string/util/ents/player/
//   sound/render/cam/input/gui/killicon/notification/file/system/physenv/
//   ParticleEmitter/Matrix/RecipientFilter/umsg libraries, complete
//   Entity/Player/Weapon/NPC/PhysObj/Vector/Angle polyfills, sound.Add
//   resolution, require() module shim, and built-in fallback weapon bases
//   (weapon_base, mg_base, tfa_gun_base, arccw_base, arc9_base, cw_base).
//
//=============================================================================

#ifndef GMOD_COMPAT_LUA_EXT_H
#define GMOD_COMPAT_LUA_EXT_H

static const char s_GModCompatLuaExt[] = R"GMOD_LUA_EXT(
-- ============================================================================
-- GMod Extended API Pack (One-Shot Complete Compatibility Layer)
-- ============================================================================

-- 1. Comprehensive GMod Enums
-- Type IDs
TYPE_INVALID = -1; TYPE_NIL = 0; TYPE_BOOL = 1; TYPE_LIGHTUSERDATA = 2; TYPE_NUMBER = 3
TYPE_STRING = 4; TYPE_TABLE = 5; TYPE_FUNCTION = 6; TYPE_USERDATA = 7; TYPE_THREAD = 8
TYPE_ENTITY = 9; TYPE_VECTOR = 10; TYPE_ANGLE = 11; TYPE_PHYSOBJ = 12; TYPE_SAVE = 13
TYPE_RESTORE = 14; TYPE_DAMAGEINFO = 15; TYPE_EFFECTDATA = 16; TYPE_MOVEDATA = 17
TYPE_RECIPIENTFILTER = 18; TYPE_USERCMD = 19; TYPE_MATERIAL = 21; TYPE_PANEL = 22
TYPE_PARTICLE = 23; TYPE_PARTICLEEMITTER = 24; TYPE_TEXTURE = 25; TYPE_USERMSG = 26
TYPE_CONVAR = 27; TYPE_IMESH = 28; TYPE_MATRIX = 29; TYPE_SOUND = 30; TYPE_PIXELVISHANDLE = 31
TYPE_DLIGHT = 32; TYPE_VIDEO = 33; TYPE_FILE = 34; TYPE_LOCOMOTION = 35; TYPE_PATH = 36
TYPE_NAVAREA = 37; TYPE_SOUNDHANDLE = 38; TYPE_NAVLADDER = 39; TYPE_PARTICLESYSTEM = 40
TYPE_PROJECTEDTEXTURE = 41; TYPE_PHYSCOLLIDE = 42; TYPE_COLOR = 255

-- Extended Damage Types
DMG_PREVENT_PHYSICS_FORCE = 2048; DMG_NEVERGIB = 4096; DMG_ALWAYSGIB = 8192
DMG_DROWN = 16384; DMG_PARALYZE = 32768; DMG_NERVEGAS = 65536; DMG_POISON = 131072
DMG_RADIATION = 262144; DMG_DROWNRECOVER = 524288; DMG_ACID = 1048576; DMG_SLOWBURN = 2097152
DMG_REMOVENORAGDOLL = 4194304; DMG_PLASMA = 16777216; DMG_AIRBOAT = 33554432
DMG_BLAST_SURFACE = 134217728; DMG_DIRECT = 268435456; DMG_BUCKSHOT = 536870912
DMG_SNIPER = 1073741824; DMG_MISSILEDEFENSE = 2147483648

-- Extended Activities (prefer C++ exported values from ai_activity.h, fallback to exact C++ enum values)
ACT_INVALID = ACT_INVALID or -1; ACT_RESET = ACT_RESET or 0; ACT_IDLE = ACT_IDLE or 1; ACT_TRANSITION = ACT_TRANSITION or 2; ACT_COVER = ACT_COVER or 3
ACT_WALK = ACT_WALK or 6; ACT_RUN = ACT_RUN or 10; ACT_CROUCH = ACT_CROUCH or 45; ACT_CROUCHIDLE = ACT_CROUCHIDLE or 46; ACT_JUMP = ACT_JUMP or 30
ACT_PICKUP_GROUND = ACT_PICKUP_GROUND or 168; ACT_PICKUP_RACK = ACT_PICKUP_RACK or 169
ACT_VM_DRAW = ACT_VM_DRAW or 171; ACT_VM_HOLSTER = ACT_VM_HOLSTER or 172; ACT_VM_IDLE = ACT_VM_IDLE or 173; ACT_VM_FIDGET = ACT_VM_FIDGET or 174
ACT_VM_PULLBACK = ACT_VM_PULLBACK or 175; ACT_VM_PULLBACK_HIGH = ACT_VM_PULLBACK_HIGH or 176; ACT_VM_PULLBACK_LOW = ACT_VM_PULLBACK_LOW or 177
ACT_VM_THROW = ACT_VM_THROW or 178; ACT_VM_PULLPIN = ACT_VM_PULLPIN or 179; ACT_VM_PRIMARYATTACK = ACT_VM_PRIMARYATTACK or 180; ACT_VM_SECONDARYATTACK = ACT_VM_SECONDARYATTACK or 181
ACT_VM_RELOAD = ACT_VM_RELOAD or 182; ACT_VM_DRYFIRE = ACT_VM_DRYFIRE or 185; ACT_VM_HITLEFT = ACT_VM_HITLEFT or 186; ACT_VM_HITLEFT2 = ACT_VM_HITLEFT2 or 187
ACT_VM_HITRIGHT = ACT_VM_HITRIGHT or 188; ACT_VM_HITRIGHT2 = ACT_VM_HITRIGHT2 or 189; ACT_VM_HITCENTER = ACT_VM_HITCENTER or 190; ACT_VM_HITCENTER2 = ACT_VM_HITCENTER2 or 191
ACT_VM_MISSLEFT = ACT_VM_MISSLEFT or 192; ACT_VM_MISSLEFT2 = ACT_VM_MISSLEFT2 or 193; ACT_VM_MISSRIGHT = ACT_VM_MISSRIGHT or 194; ACT_VM_MISSRIGHT2 = ACT_VM_MISSRIGHT2 or 195
ACT_VM_MISSCENTER = ACT_VM_MISSCENTER or 196; ACT_VM_MISSCENTER2 = ACT_VM_MISSCENTER2 or 197; ACT_VM_HAULBACK = ACT_VM_HAULBACK or 198
ACT_VM_SWINGHARD = ACT_VM_SWINGHARD or 199; ACT_VM_SWINGMISS = ACT_VM_SWINGMISS or 200; ACT_VM_SWINGHIT = ACT_VM_SWINGHIT or 201
ACT_VM_IDLE_TO_LOWERED = ACT_VM_IDLE_TO_LOWERED or 202; ACT_VM_IDLE_LOWERED = ACT_VM_IDLE_LOWERED or 203; ACT_VM_LOWERED_TO_IDLE = ACT_VM_LOWERED_TO_IDLE or 204
ACT_VM_RECOIL1 = ACT_VM_RECOIL1 or 205; ACT_VM_RECOIL2 = ACT_VM_RECOIL2 or 206; ACT_VM_RECOIL3 = ACT_VM_RECOIL3 or 207
ACT_VM_ATTACH_SILENCER = ACT_VM_ATTACH_SILENCER or 210; ACT_VM_DETACH_SILENCER = ACT_VM_DETACH_SILENCER or 211
ACT_VM_RELOAD_EMPTY = ACT_VM_RELOAD_EMPTY or ACT_VM_RELOAD; ACT_VM_RELOAD_SILENCED = ACT_VM_RELOAD_SILENCED or ACT_VM_RELOAD; ACT_VM_IDLE_SILENCED = ACT_VM_IDLE_SILENCED or ACT_VM_IDLE
ACT_SHOTGUN_RELOAD_START = ACT_SHOTGUN_RELOAD_START or 266; ACT_SHOTGUN_RELOAD_FINISH = ACT_SHOTGUN_RELOAD_FINISH or 267; ACT_SHOTGUN_PUMP = ACT_SHOTGUN_PUMP or 268
ACT_HL2MP_IDLE = ACT_HL2MP_IDLE or 1777; ACT_HL2MP_RUN = ACT_HL2MP_RUN or 1779; ACT_HL2MP_IDLE_CROUCH = ACT_HL2MP_IDLE_CROUCH or 1780; ACT_HL2MP_WALK_CROUCH = ACT_HL2MP_WALK_CROUCH or 1781
ACT_HL2MP_GESTURE_RANGE_ATTACK = ACT_HL2MP_GESTURE_RANGE_ATTACK or 1782; ACT_HL2MP_GESTURE_RELOAD = ACT_HL2MP_GESTURE_RELOAD or 1783; ACT_HL2MP_JUMP = ACT_HL2MP_JUMP or 1784
ACT_GMOD_NOCLIP_LAYER = ACT_GMOD_NOCLIP_LAYER or 1953; ACT_GMOD_IN_CHAT = ACT_GMOD_IN_CHAT or 2019

-- Entity / Solid / Effect Flags
FSOLID_CUSTOMRAYTEST = 1; FSOLID_CUSTOMBOXTEST = 2; FSOLID_NOT_SOLID = 4; FSOLID_TRIGGER = 8
FSOLID_NOT_STANDABLE = 16; FSOLID_VOLUME_CONTENTS = 32; FSOLID_FORCE_WORLD_ALIGNED = 64
FSOLID_USE_TRIGGER_BOUNDS = 128; FSOLID_ROOT_PARENT_ALIGNED = 256; FSOLID_TRIGGER_TOUCH_DEBRIS = 512

FL_ONGROUND = 1; FL_DUCKING = 2; FL_WATERJUMP = 4; FL_ONTRAIN = 8; FL_INRAIN = 16
FL_FROZEN = 32; FL_ATCONTROLS = 64; FL_CLIENT = 128; FL_FAKECLIENT = 256; FL_INWATER = 512
FL_FLY = 1024; FL_SWIM = 2048; FL_CONVEYOR = 4096; FL_NPC = 8192; FL_GODMODE = 16384
FL_NOTARGET = 32768; FL_AIMTARGET = 65536; FL_PARTIALGROUND = 131072; FL_STATICPROP = 262144
FL_GRAPHED = 524288; FL_GRENADE = 1048576; FL_STEPMOVEMENT = 2097152; FL_DONTTOUCH = 4194304
FL_BASEVELOCITY = 8388608; FL_WORLDBRUSH = 16777216; FL_OBJECT = 33554432; FL_KILLME = 67108864
FL_ONFIRE = 134217728; FL_DISSOLVING = 268435456; FL_TRANSRAGDOLL = 536870912; FL_UNBLOCKABLE_BY_PLAYER = 1073741824

EF_BONEMERGE = 1; EF_BRIGHTLIGHT = 2; EF_DIMLIGHT = 4; EF_NOINTERP = 8; EF_NOSHADOW = 16
EF_NODRAW = 32; EF_NORECEIVESHADOW = 64; EF_BONEMERGE_FASTCULL = 128; EF_ITEM_BLINK = 256
EF_PARENT_ANIMATES = 512; EF_FOLLOWBONE = 1024

EFL_KILLME = 1; EFL_DORMANT = 2; EFL_NOCLIP_ACTIVE = 4; EFL_SETTING_UP_BONES = 8
EFL_KEEP_ON_RECREATE_ENTITIES = 16; EFL_NO_THINK_FUNCTION = 4194304; EFL_NO_DAMAGE_FORCES = -2147483648

-- Render / Contents / Surf / Masks
RENDERGROUP_STATIC_HUGE = 0; RENDERGROUP_OPAQUE_HUGE = 1; RENDERGROUP_STATIC = 6
RENDERGROUP_OPAQUE = 7; RENDERGROUP_TRANSLUCENT = 8; RENDERGROUP_BOTH = 9
RENDERGROUP_VIEWMODEL = 10; RENDERGROUP_VIEWMODEL_TRANSLUCENT = 11; RENDERGROUP_OPAQUE_BRUSH = 12; RENDERGROUP_OTHER = 13

kRenderFxNone = 0; kRenderFxPulseSlow = 1; kRenderFxPulseFast = 2; kRenderFxPulseSlowWide = 3
kRenderFxStrobeSlow = 9; kRenderFxStrobeFast = 10; kRenderFxFadeSlow = 5; kRenderFxFadeFast = 6
kRenderFxSolidSlow = 7; kRenderFxSolidFast = 8; kRenderFxDistort = 15; kRenderFxHologram = 16

CONTENTS_EMPTY = 0; CONTENTS_SOLID = 1; CONTENTS_WINDOW = 2; CONTENTS_AUX = 4; CONTENTS_GRATE = 8
CONTENTS_SLIME = 16; CONTENTS_WATER = 32; CONTENTS_BLOCKLOS = 64; CONTENTS_OPAQUE = 128
CONTENTS_TESTFOGVOLUME = 256; CONTENTS_MOVEABLE = 16384; CONTENTS_AREAPORTAL = 32768
CONTENTS_PLAYERCLIP = 65536; CONTENTS_MONSTERCLIP = 131072; CONTENTS_ORIGIN = 16777216
CONTENTS_MONSTER = 33554432; CONTENTS_DEBRIS = 67108864; CONTENTS_DETAIL = 134217728
CONTENTS_TRANSLUCENT = 268435456; CONTENTS_LADDER = 536870912; CONTENTS_HITBOX = 1073741824

MASK_WATER = 16432; MASK_OPAQUE_AND_NPCS = 33570945; MASK_BLOCKLOS = 16449; MASK_BLOCKLOS_AND_NPCS = 33570881
MASK_VISIBLE_AND_NPCS = 33579137; MASK_SHOT_PORTAL = 33570819; MASK_SOLID_BRUSHONLY = 16395
MASK_PLAYERSOLID_BRUSHONLY = 81931; MASK_NPCSOLID_BRUSHONLY = 147467; MASK_NPCWORLDSTATIC = 131083
MASK_DEADSOLID = 65547

SURF_LIGHT = 1; SURF_SKY2D = 2; SURF_SKY = 4; SURF_WARP = 8; SURF_TRANS = 16; SURF_NOPORTAL = 32
SURF_TRIGGER = 64; SURF_NODRAW = 128; SURF_HINT = 256; SURF_SKIP = 512; SURF_NOLIGHT = 1024
SURF_BUMPLIGHT = 2048; SURF_NOSHADOWS = 4096; SURF_NODECALS = 8192; SURF_NOCHOP = 16384; SURF_HITBOX = 32768

-- NPC / Disposition / Schedule / Capabilities / Blood / Sound / Notify
D_ER = 0; D_HT = 1; D_FR = 2; D_LI = 3; D_NU = 4
NPC_STATE_INVALID = -1; NPC_STATE_NONE = 0; NPC_STATE_IDLE = 1; NPC_STATE_ALERT = 2
NPC_STATE_COMBAT = 3; NPC_STATE_SCRIPT = 4; NPC_STATE_PLAYDEAD = 5; NPC_STATE_PRONE = 6; NPC_STATE_DEAD = 7

SCHED_NONE = 0; SCHED_IDLE_STAND = 1; SCHED_IDLE_WALK = 2; SCHED_IDLE_WANDER = 3
SCHED_WAKE_ANGRY = 4; SCHED_ALERT_FACE = 5; SCHED_COMBAT_FACE = 11; SCHED_CHASE_ENEMY = 17
SCHED_FORCED_GO = 71; SCHED_FORCED_GO_RUN = 72; SCHED_NPC_FREEZE = 73; SCHED_PATROL_RUN = 74
SCHED_RUN_RANDOM = 77; SCHED_FALL_TO_GROUND = 78

CAP_MOVE_GROUND = 1; CAP_MOVE_JUMP = 2; CAP_MOVE_FLY = 4; CAP_MOVE_CLIMB = 8; CAP_MOVE_SWIM = 16
CAP_MOVE_CRAWL = 32; CAP_MOVE_SHOOT = 64; CAP_SKIP_NAV_GROUND_CHECK = 128; CAP_USE = 256
CAP_AUTO_DOORS = 1024; CAP_OPEN_DOORS = 2048; CAP_TURN_HEAD = 4096; CAP_WEAPON_RANGE_ATTACK1 = 8192
CAP_WEAPON_RANGE_ATTACK2 = 16384; CAP_USE_WEAPONS = 2097152; CAP_ANIMATEDFACE = 8388608; CAP_USE_SHOT_REGULATOR = 16777216

BLOOD_COLOR_DONT_BLEED = -1; BLOOD_COLOR_RED = 0; BLOOD_COLOR_YELLOW = 1; BLOOD_COLOR_GREEN = 2
BLOOD_COLOR_MECH = 3; BLOOD_COLOR_ANTLION = 4; BLOOD_COLOR_ZOMBIE = 5; BLOOD_COLOR_ANTLION_WORKER = 6

CLASS_NONE = 0; CLASS_PLAYER = 1; CLASS_PLAYER_ALLY = 2; CLASS_PLAYER_ALLY_VITAL = 3; CLASS_ANTLION = 4
CLASS_BARNACLE = 5; CLASS_BULLSEYE = 6; CLASS_CITIZEN_PASSIVE = 7; CLASS_CITIZEN_REBEL = 8
CLASS_COMBINE = 9; CLASS_COMBINE_GUNSHIP = 10; CLASS_HEADCRAB = 13; CLASS_MANHACK = 14
CLASS_METROPOLICE = 15; CLASS_MILITARY = 16; CLASS_SCANNER = 17; CLASS_STALKER = 18; CLASS_VORTIGAUNT = 19; CLASS_ZOMBIE = 20

CHAN_REPLACE = -1; CHAN_STREAM = 5; CHAN_VOICE2 = 7; CHAN_USER_BASE = 136
CHAN_WPNFOLEY = 136; CHAN_ATMO = 140; CHAN_MW2DBLMG_FIRE = 144
SNDLVL_NONE = 0; SNDLVL_20dB = 20; SNDLVL_30dB = 30; SNDLVL_40dB = 40; SNDLVL_50dB = 50
SNDLVL_60dB = 60; SNDLVL_IDLE = 60; SNDLVL_TALKING = 60; SNDLVL_STATIC = 66; SNDLVL_70dB = 70
SNDLVL_75dB = 75; SNDLVL_80dB = 80; SNDLVL_85dB = 85; SNDLVL_90dB = 90; SNDLVL_95dB = 95
SNDLVL_100dB = 100; SNDLVL_105dB = 105; SNDLVL_110dB = 110; SNDLVL_120dB = 120; SNDLVL_140dB = 140; SNDLVL_150dB = 150

NOTIFY_GENERIC = 0; NOTIFY_ERROR = 1; NOTIFY_UNDO = 2; NOTIFY_HINT = 3; NOTIFY_CLEANUP = 4
GESTURE_SLOT_ATTACK_AND_RELOAD = 0; GESTURE_SLOT_GRENADE = 1; GESTURE_SLOT_JUMP = 2
GESTURE_SLOT_SWIM = 3; GESTURE_SLOT_FLINCH = 4; GESTURE_SLOT_VCD = 5; GESTURE_SLOT_CUSTOM = 6
OBS_MODE_NONE = 0; OBS_MODE_DEATHCAM = 1; OBS_MODE_FREEZECAM = 2; OBS_MODE_FIXED = 3
OBS_MODE_IN_EYE = 4; OBS_MODE_CHASE = 5; OBS_MODE_ROAMING = 6
STUDIO_RENDER = 1; STUDIO_VIEWXFORMATTACHMENTS = 2; STUDIO_DRAWTRANSLUCENTSUBMODELS = 4
STUDIO_TWOPASS = 8; STUDIO_STATIC_LIGHTING = 16; STUDIO_WIREFRAME = 32; STUDIO_NOSHADOWS = 128; STUDIO_TRANSPARENCY = 256
STENCIL_NEVER = 1; STENCIL_LESS = 2; STENCIL_EQUAL = 3; STENCIL_LESSEQUAL = 4
STENCIL_GREATER = 5; STENCIL_NOTEQUAL = 6; STENCIL_GREATEREQUAL = 7; STENCIL_ALWAYS = 8
STENCIL_KEEP = 1; STENCIL_ZERO = 2; STENCIL_REPLACE = 3; STENCIL_INCRSAT = 4; STENCIL_DECRSAT = 5
STENCIL_INVERT = 6; STENCIL_INCR = 7; STENCIL_DECR = 8
STENCILCOMPARISONFUNCTION_NEVER = 1; STENCILCOMPARISONFUNCTION_LESS = 2; STENCILCOMPARISONFUNCTION_EQUAL = 3
STENCILCOMPARISONFUNCTION_LESSEQUAL = 4; STENCILCOMPARISONFUNCTION_GREATER = 5; STENCILCOMPARISONFUNCTION_NOTEQUAL = 6
STENCILCOMPARISONFUNCTION_GREATEREQUAL = 7; STENCILCOMPARISONFUNCTION_ALWAYS = 8
STENCILOPERATION_KEEP = 1; STENCILOPERATION_ZERO = 2; STENCILOPERATION_REPLACE = 3
STENCILOPERATION_INCRSAT = 4; STENCILOPERATION_DECRSAT = 5; STENCILOPERATION_INVERT = 6
STENCILOPERATION_INCR = 7; STENCILOPERATION_DECR = 8
MATERIAL_CULLMODE_CCW = 0; MATERIAL_CULLMODE_CW = 1
MATERIAL_RT_DEPTH_SHARED = 0; MATERIAL_RT_DEPTH_SEPARATE = 1; MATERIAL_RT_DEPTH_NONE = 2; MATERIAL_RT_DEPTH_ONLY = 3
PATTACH_ABSORIGIN = 0; PATTACH_ABSORIGIN_FOLLOW = 1; PATTACH_CUSTOMORIGIN = 2; PATTACH_POINT = 3; PATTACH_POINT_FOLLOW = 4; PATTACH_WORLDORIGIN = 5

-- Full KEY_* / MOUSE_* completion
KEY_PAD_0 = 37; KEY_PAD_1 = 38; KEY_PAD_2 = 39; KEY_PAD_3 = 40; KEY_PAD_4 = 41
KEY_PAD_5 = 42; KEY_PAD_6 = 43; KEY_PAD_7 = 44; KEY_PAD_8 = 45; KEY_PAD_9 = 46
KEY_ENTER = 64; KEY_BACKSPACE = 66; KEY_CAPSLOCK = 68; KEY_NUMLOCK = 69; KEY_SCROLLLOCK = 71
KEY_INSERT = 72; KEY_DELETE = 73; KEY_HOME = 74; KEY_END = 75; KEY_PAGEUP = 76; KEY_PAGEDOWN = 77
KEY_UP = 88; KEY_LEFT = 89; KEY_DOWN = 90; KEY_RIGHT = 91
KEY_F1 = 92; KEY_F2 = 93; KEY_F3 = 94; KEY_F4 = 95; KEY_F5 = 96; KEY_F6 = 97
KEY_F7 = 98; KEY_F8 = 99; KEY_F9 = 100; KEY_F10 = 101; KEY_F11 = 102; KEY_F12 = 103
MOUSE_4 = 110; MOUSE_5 = 111; MOUSE_WHEEL_UP = 112; MOUSE_WHEEL_DOWN = 113

-- 2. Full 32-bit Bitwise Library (bit.*)
bit = bit or {}
local function _to32(n)
    n = math.floor(tonumber(n) or 0) % 4294967296
    if n < 0 then n = n + 4294967296 end
    return n
end
bit.tobit = bit.tobit or function(x)
    x = _to32(x)
    if x >= 2147483648 then x = x - 4294967296 end
    return x
end
bit.bnot = bit.bnot or function(a) return bit.tobit(4294967295 - _to32(a)) end
bit.band = bit.band or function(a, ...)
    local res = _to32(a)
    for i = 1, select('#', ...) do
        local b = _to32(select(i, ...))
        local r, p = 0, 1
        local x, y = res, b
        for _ = 1, 32 do
            if (x % 2 == 1) and (y % 2 == 1) then r = r + p end
            x = math.floor(x / 2); y = math.floor(y / 2); p = p * 2
        end
        res = r
    end
    return bit.tobit(res)
end
bit.bor = bit.bor or function(a, ...)
    local res = _to32(a)
    for i = 1, select('#', ...) do
        local b = _to32(select(i, ...))
        local r, p = 0, 1
        local x, y = res, b
        for _ = 1, 32 do
            if (x % 2 == 1) or (y % 2 == 1) then r = r + p end
            x = math.floor(x / 2); y = math.floor(y / 2); p = p * 2
        end
        res = r
    end
    return bit.tobit(res)
end
bit.bxor = bit.bxor or function(a, ...)
    local res = _to32(a)
    for i = 1, select('#', ...) do
        local b = _to32(select(i, ...))
        local r, p = 0, 1
        local x, y = res, b
        for _ = 1, 32 do
            if (x % 2) ~= (y % 2) then r = r + p end
            x = math.floor(x / 2); y = math.floor(y / 2); p = p * 2
        end
        res = r
    end
    return bit.tobit(res)
end
bit.lshift = bit.lshift or function(a, n) return bit.tobit(_to32(a) * (2 ^ (n % 32))) end
bit.rshift = bit.rshift or function(a, n) return bit.tobit(math.floor(_to32(a) / (2 ^ (n % 32)))) end
bit.arshift = bit.arshift or function(a, n)
    local v = bit.tobit(a); n = n % 32
    if v >= 0 then return math.floor(v / (2 ^ n)) end
    return bit.tobit(math.floor(v / (2 ^ n)))
end
bit.rol = bit.rol or function(a, n) n = n % 32; return bit.bor(bit.lshift(a, n), bit.rshift(a, 32 - n)) end
bit.ror = bit.ror or function(a, n) n = n % 32; return bit.bor(bit.rshift(a, n), bit.lshift(a, 32 - n)) end
bit.bswap = bit.bswap or function(a)
    local u = _to32(a)
    local b0 = u % 256
    local b1 = math.floor(u / 256) % 256
    local b2 = math.floor(u / 65536) % 256
    local b3 = math.floor(u / 16777216) % 256
    return bit.tobit(b0 * 16777216 + b1 * 65536 + b2 * 256 + b3)
end
bit.tohex = bit.tohex or function(a, n) return string.format("%0" .. tostring(math.abs(n or 8)) .. "x", _to32(a)) end

-- 3. Type checks, Globals, Constructors, require(), baseclass, AccessorFunc
function isnumber(v) return type(v) == "number" end
function isstring(v) return type(v) == "string" end
function istable(v) return type(v) == "table" end
function isfunction(v) return type(v) == "function" end
function isbool(v) return type(v) == "boolean" end
function isentity(v) return v ~= nil and v ~= NULL and (type(v) == "userdata" or (type(v) == "table" and v._entindex ~= nil)) end
function isvector(v) return type(v) == "table" and v.x ~= nil and v.y ~= nil and v.z ~= nil and v.p == nil end
function isangle(v) return (type(v) == "table" and v.p ~= nil) or (type(v) == "userdata" and tostring(v):sub(1,6) == "QAngle") end
function ismatrix(v) return type(v) == "table" and v._isMatrix == true end
function ispanel(v) return type(v) == "table" and v._class ~= nil end
function IsColor(v) return v ~= nil and (type(v) == "userdata" or type(v) == "table") and v.r ~= nil and v.g ~= nil and v.b ~= nil end
function TypeID(v)
    local t = type(v)
    if t == "nil" then return TYPE_NIL
    elseif t == "boolean" then return TYPE_BOOL
    elseif t == "number" then return TYPE_NUMBER
    elseif t == "string" then return TYPE_STRING
    elseif t == "function" then return TYPE_FUNCTION
    elseif ismatrix(v) then return TYPE_MATRIX
    elseif ispanel(v) then return TYPE_PANEL
    elseif isangle(v) then return TYPE_ANGLE
    elseif isvector(v) then return TYPE_VECTOR
    elseif IsColor(v) then return TYPE_COLOR
    elseif isentity(v) then return TYPE_ENTITY
    elseif t == "table" then return TYPE_TABLE
    end
    return TYPE_USERDATA
end

RealFrameTime = RealFrameTime or FrameTime
SysTime = SysTime or RealTime
UnPredictedCurTime = UnPredictedCurTime or CurTime
ServerLog = ServerLog or Msg
DevMsg = DevMsg or function() end
ProtectedCall = ProtectedCall or function(fn, ...) local ok, err = pcall(fn, ...); if not ok then ErrorNoHalt(err) end; return ok end
SuppressHostEvents = SuppressHostEvents or function() end
BroadcastLua = BroadcastLua or function() end
SendUserMessage = SendUserMessage or function() end
DeriveGamemode = DeriveGamemode or function() end
Localize = Localize or function(s) return tostring(s or "") end

function AccessorFunc(tab, varname, name, force)
    if type(tab) ~= "table" then return end
    tab["Get" .. name] = function(self) return self[varname] end
    tab["Set" .. name] = function(self, v)
        if force == FORCE_STRING then v = tostring(v)
        elseif force == FORCE_NUMBER then v = tonumber(v) or 0
        elseif force == FORCE_BOOL then v = tobool(v) end
        self[varname] = v
    end
end
FORCE_STRING = 1; FORCE_NUMBER = 2; FORCE_BOOL = 3

local _baseclasses = {}
baseclass = baseclass or {}
baseclass.Get = function(name)
    if _baseclasses[name] then return _baseclasses[name] end
    if weapons and weapons.GetStored and weapons.GetStored(name) then return weapons.GetStored(name) end
    if scripted_ents and scripted_ents.GetStored and scripted_ents.GetStored(name) then return scripted_ents.GetStored(name) end
    return {}
end
baseclass.Set = function(name, tbl) _baseclasses[name] = tbl end
function DEFINE_BASECLASS(name) BaseClass = baseclass.Get(name) end

function CompileString(code, id, handleErr)
    local fn, err = loadstring(tostring(code or ""), tostring(id or "CompileString"))
    if not fn then
        if handleErr ~= false then ErrorNoHalt(err) end
        return err
    end
    return fn
end
function RunString(code, id)
    local fn = CompileString(code, id, true)
    if type(fn) == "function" then pcall(fn) end
end
RunStringEx = RunString
function CompileFile(path)
    return function() if include then return include(path) end end
end

-- Safe require() shim for addon modules (e.g. require("mw_utils"))
local _loadedModules = {}
local _stubModuleMT = {
    __index = function(t, k)
        local fn = function() return nil end
        rawset(t, k, fn)
        return fn
    end
}
function require(modName)
    if not modName or modName == "" then return nil end
    if _loadedModules[modName] then return _loadedModules[modName] end
    if _G[modName] ~= nil then
        _loadedModules[modName] = _G[modName]
        return _G[modName]
    end
    -- Try loading lua/includes/modules/<modName>.lua if present
    if file and file.Exists and file.Exists("lua/includes/modules/" .. modName .. ".lua", "GAME") and include then
        local ok, res = pcall(include, "includes/modules/" .. modName .. ".lua")
        if ok and (res ~= nil or _G[modName] ~= nil) then
            _loadedModules[modName] = res or _G[modName]
            return _loadedModules[modName]
        end
    end
    local stub = setmetatable({}, _stubModuleMT)
    _loadedModules[modName] = stub
    _G[modName] = stub
    return stub
end

-- MW Base attachment helper shim
function GetAttachmentBaseClass(name)
    return {
        Base = name or "att_base",
        Appearance = function() end,
        Stats = function() end,
        PostProcess = function() end,
        Init = function() end,
        RenderOverride = function() end,
        Draw = function() end,
    }
end

-- Particles & Lights & ClientsideModel & ViewEntity & RecipientFilter & Matrix
function PrecacheParticleSystem(name) end
function ParticleEffect(name, pos, ang, ent) end
function ParticleEffectAttach(name, attachType, ent, attachment) end

local ParticleMT = {}
ParticleMT.__index = ParticleMT
for _, m in ipairs({
    "SetVelocity","SetDieTime","SetLifeTime","SetStartAlpha","SetEndAlpha",
    "SetStartSize","SetEndSize","SetStartLength","SetEndLength","SetRoll","SetRollDelta",
    "SetColor","SetGravity","SetAirResistance","SetCollide","SetBounce","SetLighting",
    "SetThinkFunction","SetNextThink","SetPos","SetAngles","SetAngleVelocity","SetCollideCallback",
    "SetVelocityScale","SetMaterial"
}) do
    ParticleMT[m] = function(self, ...) return self end
end
ParticleMT.GetPos = function(self) return self._pos or Vector(0,0,0) end
ParticleMT.GetVelocity = function(self) return Vector(0,0,0) end
ParticleMT.GetColor = function(self) return 255, 255, 255 end
ParticleMT.GetLifeTime = function(self) return 0 end
ParticleMT.GetDieTime = function(self) return 1 end

local EmitterMT = {}
EmitterMT.__index = EmitterMT
function EmitterMT:Add(mat, pos)
    return setmetatable({ _mat = mat, _pos = pos or Vector(0,0,0) }, ParticleMT)
end
function EmitterMT:Finish() end
function EmitterMT:Draw() end
function EmitterMT:IsValid() return true end
function EmitterMT:SetPos(p) self._pos = p end
function EmitterMT:GetPos() return self._pos or Vector(0,0,0) end
function EmitterMT:SetNoDraw(b) end
function EmitterMT:SetNearClip(a, b) end
function EmitterMT:SetBBox(a, b) end
function EmitterMT:GetNumActiveParticles() return 0 end
function ParticleEmitter(pos, use3D)
    return setmetatable({ _pos = pos or Vector(0,0,0), _use3D = use3D }, EmitterMT)
end

function DynamicLight(index, elight)
    return { pos = Vector(0,0,0), r = 255, g = 255, b = 255, brightness = 1, Decay = 1000, Size = 128, DieTime = CurTime() + 0.1, Style = 0 }
end

function ClientsideModel(mdl, rg)
    local m = { _model = mdl or "", _pos = Vector(0,0,0), _ang = Angle(0,0,0), _removed = false }
    local mt = {}
    mt.__index = function(t, k)
        if k == "IsValid" then return function(s) return not s._removed end
        elseif k == "Remove" then return function(s) s._removed = true end
        elseif k == "GetPos" then return function(s) return s._pos end
        elseif k == "SetPos" then return function(s, p) s._pos = p or Vector(0,0,0) end
        elseif k == "GetAngles" then return function(s) return s._ang end
        elseif k == "SetAngles" then return function(s, a) s._ang = a or Angle(0,0,0) end
        elseif k == "GetModel" then return function(s) return s._model end
        elseif k == "SetModel" then return function(s, v) s._model = v or "" end
        elseif k == "GetBoneCount" then return function() return 1 end
        elseif k == "LookupBone" then return function() return 0 end
        elseif k == "GetBoneMatrix" then return function() return Matrix() end
        elseif k == "GetBonePosition" then return function(s) return s._pos, s._ang end
        end
        return function() return 0 end
    end
    return setmetatable(m, mt)
end
ClientsideRagdoll = ClientsideModel
ClientsideScene = ClientsideModel

function GetViewEntity()
    return (LocalPlayer and LocalPlayer()) or (Entity and Entity(1)) or NULL
end

function VectorRand(lo, hi)
    lo = lo or -1; hi = hi or 1
    return Vector(math.Rand(lo, hi), math.Rand(lo, hi), math.Rand(lo, hi))
end

local MatrixMT = {}
MatrixMT.__index = MatrixMT
function MatrixMT:Identity()
    self._trans = Vector(0,0,0); self._ang = Angle(0,0,0); self._scale = Vector(1,1,1)
end
function MatrixMT:IsIdentity() return false end
function MatrixMT:GetTranslation() return self._trans or Vector(0,0,0) end
function MatrixMT:SetTranslation(v) self._trans = v or Vector(0,0,0) end
function MatrixMT:GetAngles() return self._ang or Angle(0,0,0) end
function MatrixMT:SetAngles(a) self._ang = a or Angle(0,0,0) end
function MatrixMT:GetScale() return self._scale or Vector(1,1,1) end
function MatrixMT:SetScale(v) self._scale = v or Vector(1,1,1) end
function MatrixMT:Translate(v)
    local t = self._trans or Vector(0,0,0)
    self._trans = Vector((t.x or 0) + (v and (v.x or v[1]) or 0), (t.y or 0) + (v and (v.y or v[2]) or 0), (t.z or 0) + (v and (v.z or v[3]) or 0))
end
function MatrixMT:Rotate(a)
    local c = self._ang or Angle(0,0,0)
    self._ang = Angle((c.p or c.x or 0) + (a and (a.p or a.x or 0) or 0), (c.y or 0) + (a and (a.y or 0) or 0), (c.r or c.z or 0) + (a and (a.r or a.z or 0) or 0))
end
function MatrixMT:Scale(v) self._scale = v or Vector(1,1,1) end
function MatrixMT:Invert() return true end
function MatrixMT:InvertTR() end
function MatrixMT:GetForward() return (self._ang and self._ang.Forward and self._ang:Forward()) or Vector(1,0,0) end
function MatrixMT:GetRight() return (self._ang and self._ang.Right and self._ang:Right()) or Vector(0,-1,0) end
function MatrixMT:GetUp() return (self._ang and self._ang.Up and self._ang:Up()) or Vector(0,0,1) end
function MatrixMT:GetField(r, c) return (r == c) and 1 or 0 end
function MatrixMT:SetField(r, c, v) end
function MatrixMT:ToTable() return {{1,0,0,0},{0,1,0,0},{0,0,1,0},{0,0,0,1}} end
function Matrix(tbl)
    return setmetatable({ _isMatrix = true, _trans = Vector(0,0,0), _ang = Angle(0,0,0), _scale = Vector(1,1,1) }, MatrixMT)
end

function RecipientFilter()
    local rf = { _players = {} }
    function rf:AddPlayer(p) self._players[#self._players + 1] = p end
    function rf:RemovePlayer(p) table.RemoveByValue(self._players, p) end
    function rf:AddAllPlayers() self._players = (player and player.GetAll and player.GetAll()) or {} end
    function rf:RemoveAllPlayers() self._players = {} end
    function rf:AddPVS(pos) self:AddAllPlayers() end
    function rf:AddPAS(pos) self:AddAllPlayers() end
    function rf:GetPlayers() return self._players end
    function rf:GetCount() return #self._players end
    return rf
end

function WorldToLocal(pos, ang, origPos, origAng)
    local p = Vector((pos.x or pos[1] or 0) - (origPos.x or origPos[1] or 0),
                     (pos.y or pos[2] or 0) - (origPos.y or origPos[2] or 0),
                     (pos.z or pos[3] or 0) - (origPos.z or origPos[3] or 0))
    return p, ang or Angle(0,0,0)
end
function LocalToWorld(pos, ang, origPos, origAng)
    local p = Vector((origPos.x or origPos[1] or 0) + (pos.x or pos[1] or 0),
                     (origPos.y or origPos[2] or 0) + (pos.y or pos[2] or 0),
                     (origPos.z or origPos[3] or 0) + (pos.z or pos[3] or 0))
    return p, ang or Angle(0,0,0)
end

-- 4. Real sound.Add() Registry & Sound Path Resolution
-- MW Base / TFA / ArcCW custom sound channels (prevents nil arithmetic in modules/sounds/*.lua)
CHAN_ATMO         = CHAN_ATMO         or 137
CHAN_WPNFOLEY     = CHAN_WPNFOLEY     or 140
CHAN_MW2DBLMG_FIRE = CHAN_MW2DBLMG_FIRE or CHAN_WEAPON
CHAN_MINIGUN      = CHAN_MINIGUN      or CHAN_WEAPON
CHAN_MELEE        = CHAN_MELEE        or CHAN_WEAPON
CHAN_GRENADE      = CHAN_GRENADE      or CHAN_WEAPON
CHAN_MAGAZINE     = CHAN_MAGAZINE     or 141
CHAN_TRIGGER      = CHAN_TRIGGER      or 142
CHAN_RELOAD       = CHAN_RELOAD       or 143
CHAN_REFLECTION   = CHAN_REFLECTION   or 138
local _gmod_sounds = {}
sound = sound or {}
sound.Add = function(tbl)
    if type(tbl) == "table" and type(tbl.name) == "string" and tbl.name ~= "" then
        _gmod_sounds[string.lower(tbl.name)] = tbl
    end
end
sound.GetProperties = function(name)
    if type(name) ~= "string" then return nil end
    return _gmod_sounds[string.lower(name)]
end
sound.GetTable = function()
    local out = {}
    for k, _ in pairs(_gmod_sounds) do out[#out + 1] = k end
    return out
end
sound.PlayFile = sound.PlayFile or function(path, flags, cb) end
sound.PlayURL = sound.PlayURL or function(url, flags, cb) end
sound.Generate = sound.Generate or function() end

local function resolveGModSound(snd)
    local s = tostring(snd or "")
    if s == "" then return "" end
    local entry = _gmod_sounds[string.lower(s)]
    if entry and entry.sound then
        if type(entry.sound) == "table" and #entry.sound > 0 then
            s = tostring(entry.sound[math.random(1, #entry.sound)])
        elseif type(entry.sound) == "string" and entry.sound ~= "" then
            s = entry.sound
        end
    end
    -- Strip GMod sound script prefixes like ^ ) * @ > < #
    s = s:gsub("^[%^%)%*%@%>%%<%#]+", "")
    return s
end
__gmod_resolve_sound = resolveGModSound

function EmitSound(snd, pos, entIdx, chan, vol, lvl, flags, pitch)
    local resolved = resolveGModSound(snd)
    if resolved == "" then return end
    if __gmod_swep and __gmod_swep.EmitSound then
        local idx = (type(entIdx) == "number" and entIdx > 0) and entIdx or 1
        pcall(__gmod_swep.EmitSound, idx, resolved)
    end
end
sound.Play = function(name, pos, lvl, pitch, vol)
    EmitSound(name, pos, 1, CHAN_AUTO, vol or 1, lvl or 75, 0, pitch or 100)
end

-- Wrap __gmod_swep.EmitSound so EVERY SWEP/Entity EmitSound automatically resolves sound.Add() entries!
if __gmod_swep and __gmod_swep.EmitSound then
    local _raw_swep_emit = __gmod_swep.EmitSound
    __gmod_swep.EmitSound = function(ent, snd, ...)
        return _raw_swep_emit(ent, resolveGModSound(snd), ...)
    end
end

-- 5. Extended Standard Libraries (math, table, string, util, ents, player, weapons, scripted_ents, killicon, notification, file, system, physenv, umsg, debug, surface, render, cam, input, gui)
math.Distance = math.Distance or function(x1, y1, x2, y2) local dx, dy = x2 - x1, y2 - y1; return math.sqrt(dx * dx + dy * dy) end
math.Dist = math.Dist or math.Distance
math.Max = math.Max or math.max
math.Min = math.Min or math.min
math.Truncate = math.Truncate or function(n, idp) local m = 10 ^ (idp or 0); return math.floor(n * m) / m end
math.TimeFraction = math.TimeFraction or function(s, e, cur) if e == s then return 0 end return (cur - s) / (e - s) end
math.EaseInOut = math.EaseInOut or function(f, easeIn, easeOut)
    if f <= 0 then return 0 elseif f >= 1 then return 1 end
    return f * f * (3 - 2 * f)
end
math.BSplinePoint = math.BSplinePoint or function(t, pts) return pts and pts[1] or Vector(0,0,0) end
math.BinToInt = math.BinToInt or function(b) return tonumber(b, 2) or 0 end
math.IntToBin = math.IntToBin or function(n) return tostring(n or 0) end

table.FullCopy = table.FullCopy or table.Copy
table.CopyFromTo = table.CopyFromTo or function(src, dst)
    if type(src) ~= "table" or type(dst) ~= "table" then return end
    for k in pairs(dst) do dst[k] = nil end
    for k, v in pairs(src) do dst[k] = (type(v) == "table") and table.Copy(v) or v end
end
table.Inherit = table.Inherit or function(t, base)
    if type(t) ~= "table" or type(base) ~= "table" then return t end
    for k, v in pairs(base) do
        if t[k] == nil then t[k] = v end
    end
    t.BaseClass = base
    return t
end
table.IsEmpty = table.IsEmpty or function(t) return type(t) ~= "table" or next(t) == nil end
table.Add = table.Add or function(dst, src)
    if type(src) == "table" then for _, v in ipairs(src) do dst[#dst + 1] = v end end
    return dst
end
table.Empty = table.Empty or function(t) if type(t) == "table" then for k in pairs(t) do t[k] = nil end end end
table.Reverse = table.Reverse or function(t)
    local r = {}
    for i = #t, 1, -1 do r[#r + 1] = t[i] end
    return r
end
table.Shuffle = table.Shuffle or function(t)
    for i = #t, 2, -1 do local j = math.random(1, i); t[i], t[j] = t[j], t[i] end
    return t
end
table.ClearKeys = table.ClearKeys or function(t)
    local out = {}
    for _, v in pairs(t or {}) do out[#out + 1] = v end
    return out
end
table.ForceInsert = table.ForceInsert or function(t, v) t = t or {}; t[#t + 1] = v; return t end
table.GetFirstKey = table.GetFirstKey or function(t) local k = next(t or {}); return k end
table.GetFirstValue = table.GetFirstValue or function(t) local _, v = next(t or {}); return v end
table.GetLastKey = table.GetLastKey or function(t) local lk; for k in pairs(t or {}) do lk = k end; return lk end
table.GetLastValue = table.GetLastValue or function(t) local lv; for _, v in pairs(t or {}) do lv = v end; return lv end
table.SortByKey = table.SortByKey or function(t, desc)
    local keys = table.GetKeys(t or {})
    table.sort(keys, function(a, b) if desc then return tostring(a) > tostring(b) end return tostring(a) < tostring(b) end)
    return keys
end
table.SortByMember = table.SortByMember or function(t, member, bAsc)
    table.sort(t, function(a, b)
        local va, vb = a[member] or 0, b[member] or 0
        if bAsc then return va < vb end
        return va > vb
    end)
end
table.ToString = table.ToString or function(t) return tostring(t) end
table.IsSequential = table.IsSequential or function(t) local i = 1; for _ in pairs(t or {}) do if t[i] == nil then return false end; i = i + 1 end; return true end

string.Left = string.Left or function(s, n) return string.sub(tostring(s or ""), 1, n) end
string.Right = string.Right or function(s, n) s = tostring(s or ""); return string.sub(s, -n) end
string.SetChar = string.SetChar or function(s, i, c) return string.sub(s, 1, i - 1) .. c .. string.sub(s, i + 1) end
string.GetChar = string.GetChar or function(s, i) return string.sub(s, i, i) end
string.Comma = string.Comma or function(n) return tostring(n or 0) end
string.NiceSize = string.NiceSize or function(b) return tostring(b or 0) .. " B" end
string.NiceTime = string.NiceTime or function(s) return tostring(math.floor(s or 0)) .. "s" end
string.FormattedTime = string.FormattedTime or function(s, fmt)
    s = tonumber(s) or 0
    local m = math.floor(s / 60); local sec = math.floor(s % 60); local ms = math.floor((s % 1) * 100)
    if fmt then return string.format(fmt, m, sec, ms) end
    return { m = m, s = sec, ms = ms, h = math.floor(m / 60) }
end
string.JavascriptSafe = string.JavascriptSafe or function(s) return tostring(s or ""):gsub("\\", "\\\\"):gsub('"', '\\"') end
string.PatternSafe = string.PatternSafe or function(s) return tostring(s or ""):gsub("([%^%$%(%)%%%.%[%]%*%+%-%?])", "%%%1") end
string.ToColor = string.ToColor or function(s)
    local r, g, b, a = tostring(s or ""):match("(%d+)%s+(%d+)%s+(%d+)%s*(%d*)")
    return Color(tonumber(r) or 255, tonumber(g) or 255, tonumber(b) or 255, tonumber(a) or 255)
end
string.FromColor = string.FromColor or function(c) return string.format("%d %d %d %d", c.r or 255, c.g or 255, c.b or 255, c.a or 255) end

util.QuickTrace = util.QuickTrace or function(origin, dir, filter)
    origin = origin or Vector(0,0,0); dir = dir or Vector(0,0,-100)
    return util.TraceLine({
        start = origin,
        endpos = Vector((origin.x or origin[1] or 0) + (dir.x or dir[1] or 0),
                        (origin.y or origin[2] or 0) + (dir.y or dir[2] or 0),
                        (origin.z or origin[3] or 0) + (dir.z or dir[3] or 0)),
        filter = filter
    })
end
util.TraceEntity = util.TraceEntity or function(td, ent) return util.TraceHull(td) end
util.IsInWorld = util.IsInWorld or function(pos)
    if not pos then return false end
    local x, y, z = pos.x or pos[1] or 0, pos.y or pos[2] or 0, pos.z or pos[3] or 0
    return math.abs(x) < 16384 and math.abs(y) < 16384 and math.abs(z) < 16384
end
util.PointContents = util.PointContents or function(pos) return CONTENTS_EMPTY end
util.BlastDamageInfo = util.BlastDamageInfo or function(dmg, origin, radius)
    if dmg and util.BlastDamage then
        util.BlastDamage(dmg:GetInflictor(), dmg:GetAttacker(), origin, radius, dmg:GetDamage())
    end
end
util.ScreenShake = util.ScreenShake or function(pos, amp, freq, dur, rad) end
util.DecalEx = util.DecalEx or function() end
util.SpriteTrail = util.SpriteTrail or function(ent, attachID, col, additive, startW, endW, lifetime, texRes, tex) return NULL end
util.NetworkStringToID = util.NetworkStringToID or function(name) return 1 end
util.NetworkIDToString = util.NetworkIDToString or function(id) return "" end
util.IsValidPhysicsObject = util.IsValidPhysicsObject or function(ent, num) return IsValid(ent) end
util.GetSurfaceIndex = util.GetSurfaceIndex or function(name) return 0 end
util.GetSurfacePropName = util.GetSurfacePropName or function(id) return "default" end
util.GetSurfaceData = util.GetSurfaceData or function(id) return { name = "default", material = MAT_DEFAULT, density = 1000, friction = 0.8, elasticity = 0.2 } end
util.GetModelInfo = util.GetModelInfo or function(m) return { SkinCount = 1, KeyValues = "" } end
util.GetModelMeshes = util.GetModelMeshes or function(m) return {} end
util.TableToJSON = util.TableToJSON or function(t) return "{}" end
util.JSONToTable = util.JSONToTable or function(s) return {} end
util.Compress = util.Compress or function(s) return tostring(s or "") end
util.Decompress = util.Decompress or function(s) return tostring(s or "") end
util.Base64Encode = util.Base64Encode or function(s) return tostring(s or "") end
util.Base64Decode = util.Base64Decode or function(s) return tostring(s or "") end
util.LocalToWorld = util.LocalToWorld or function(ent, lpos) return (IsValid(ent) and ent.LocalToWorld and ent:LocalToWorld(lpos)) or lpos end
util.DistanceToLine = util.DistanceToLine or function(a, b, p) return 0, a, 0 end
util.IntersectRayWithPlane = util.IntersectRayWithPlane or function() return nil end
util.IntersectRayWithOBB = util.IntersectRayWithOBB or function() return nil end

ents = ents or {}
ents.CreateClientProp = ents.CreateClientProp or ClientsideModel
ents.GetCount = ents.GetCount or function() return #(ents.GetAll and ents.GetAll() or {}) end
ents.FindInBox = ents.FindInBox or function(mins, maxs)
    local out = {}
    local minx, miny, minz = math.min(mins.x or mins[1] or 0, maxs.x or maxs[1] or 0), math.min(mins.y or mins[2] or 0, maxs.y or maxs[2] or 0), math.min(mins.z or mins[3] or 0, maxs.z or maxs[3] or 0)
    local maxx, maxy, maxz = math.max(mins.x or mins[1] or 0, maxs.x or maxs[1] or 0), math.max(mins.y or mins[2] or 0, maxs.y or maxs[2] or 0), math.max(mins.z or mins[3] or 0, maxs.z or maxs[3] or 0)
    for _, e in ipairs(ents.GetAll and ents.GetAll() or {}) do
        if IsValid(e) and e.GetPos then
            local p = e:GetPos()
            local x, y, z = p.x or p[1] or 0, p.y or p[2] or 0, p.z or p[3] or 0
            if x >= minx and x <= maxx and y >= miny and y <= maxy and z >= minz and z <= maxz then
                out[#out + 1] = e
            end
        end
    end
    return out
end
ents.FindInCone = ents.FindInCone or function(origin, dir, dist, cosAngle) return ents.FindInSphere and ents.FindInSphere(origin, dist or 256) or {} end
ents.FindInPVS = ents.FindInPVS or function() return ents.GetAll and ents.GetAll() or {} end
ents.FindAlongRay = ents.FindAlongRay or function(a, b) return {} end
ents.Iterator = ents.Iterator or function() return ipairs(ents.GetAll and ents.GetAll() or {}) end

player = player or {}
player.GetHumans = player.GetHumans or player.GetAll or function() return {} end
player.GetBots = player.GetBots or function() return {} end
player.GetCount = player.GetCount or function() return #(player.GetAll and player.GetAll() or {}) end
player.GetBySteamID = player.GetBySteamID or function() return Entity and Entity(1) or NULL end
player.GetBySteamID64 = player.GetBySteamID64 or player.GetBySteamID
player.GetByUniqueID = player.GetByUniqueID or player.GetBySteamID
player.Iterator = player.Iterator or function() return ipairs(player.GetAll and player.GetAll() or {}) end

weapons = weapons or {}
weapons.IsBasedOn = weapons.IsBasedOn or function(name, base)
    if not name or not base then return false end
    local cur = name
    for _ = 1, 10 do
        if cur == base then return true end
        local w = weapons.GetStored and weapons.GetStored(cur)
        if not w or not w.Base or w.Base == cur then break end
        cur = w.Base
    end
    return false
end

scripted_ents = scripted_ents or {}
scripted_ents.IsBasedOn = scripted_ents.IsBasedOn or function(name, base)
    if not name or not base then return false end
    local cur = name
    for _ = 1, 10 do
        if cur == base then return true end
        local e = scripted_ents.GetStored and scripted_ents.GetStored(cur)
        if not e or not e.Base or e.Base == cur then break end
        cur = e.Base
    end
    return false
end
scripted_ents.GetType = scripted_ents.GetType or function(name) local e = scripted_ents.GetStored and scripted_ents.GetStored(name); return e and e.Type or nil end
scripted_ents.GetMember = scripted_ents.GetMember or function(name, key) local e = scripted_ents.GetStored and scripted_ents.GetStored(name); return e and e[key] or nil end
scripted_ents.Alias = scripted_ents.Alias or function(from, to) end

killicon = killicon or {}
killicon.Add = killicon.Add or function() end
killicon.AddFont = killicon.AddFont or function() end
killicon.AddAlias = killicon.AddAlias or function() end
killicon.Exists = killicon.Exists or function() return false end
killicon.Draw = killicon.Draw or function() end
killicon.GetSize = killicon.GetSize or function() return 32, 32 end

notification = notification or {}
notification.AddLegacy = notification.AddLegacy or function(text, kind, len) MsgN("[Notify] " .. tostring(text or "")) end
notification.AddProgress = notification.AddProgress or function() end
notification.Kill = notification.Kill or function() end

file = file or {}
file.Exists = file.Exists or function(p, pathId) return plugin and plugin.file and plugin.file.exists and plugin.file.exists(p) or false end
file.Read = file.Read or function(p, pathId) return plugin and plugin.file and plugin.file.read and plugin.file.read(p) or nil end
file.Write = file.Write or function(p, data) if plugin and plugin.file and plugin.file.write then plugin.file.write(p, tostring(data or "")) end end
file.Append = file.Append or function(p, data) end
file.Delete = file.Delete or function(p) end
file.CreateDir = file.CreateDir or function(p) end
file.IsDir = file.IsDir or function(p, pathId) return false end
file.Size = file.Size or function(p, pathId) return -1 end
file.Time = file.Time or function(p, pathId) return 0 end
file.Find = file.Find or function(p, pathId) return {}, {} end
file.Open = file.Open or function(p, mode, pathId) return nil end

engine = engine or {}
engine.ActiveGamemode = engine.ActiveGamemode or function() return "sandbox" end
engine.TickInterval = engine.TickInterval or function() return 1 / 66 end
engine.TickCount = engine.TickCount or function() return math.floor((CurTime and CurTime() or 0) * 66) end
engine.IsRecordingDemo = engine.IsRecordingDemo or function() return false end
engine.GetAddons = engine.GetAddons or function() return {} end
engine.GetGames = engine.GetGames or function() return {} end

game = game or {}
game.AddParticles = game.AddParticles or function(p) end
game.GetAmmoTypes = game.GetAmmoTypes or function() return {} end
game.GetAmmoName = game.GetAmmoName or function(id) return "" end
game.GetAmmoMax = game.GetAmmoMax or function(id) return 640 end
game.GetAmmoDamageType = game.GetAmmoDamageType or function(id) return DMG_BULLET or 2 end
game.GetAmmoForce = game.GetAmmoForce or function(id) return 1000 end
game.GetAmmoNPCDamage = game.GetAmmoNPCDamage or function(id) return 10 end
game.GetAmmoPlayerDamage = game.GetAmmoPlayerDamage or function(id) return 10 end

util = util or {}
util.WeaponFromDamage = util.WeaponFromDamage or function(dmg)
    if dmg and dmg.GetInflictor then
        local inf = dmg:GetInflictor()
        if IsValid(inf) and inf.IsWeapon and inf:IsWeapon() then return inf end
    end
    if dmg and dmg.GetAttacker then
        local att = dmg:GetAttacker()
        if IsValid(att) and att.GetActiveWeapon then return att:GetActiveWeapon() end
    end
    return NULL
end

surface = surface or {}
surface.DrawTexturedRectRotated = surface.DrawTexturedRectRotated or function(x, y, w, h, rot)
    if surface.DrawTexturedRect then surface.DrawTexturedRect(x - w * 0.5, y - h * 0.5, w, h) end
end

ScreenScale = ScreenScale or function(size)
    local sw = (ScrW and ScrW()) or 1280
    return (tonumber(size) or 0) * (sw / 640.0)
end
SScale = SScale or ScreenScale

GetRenderTarget = GetRenderTarget or function(name, w, h, additive)
    local rt = { _name = tostring(name or ""), _w = tonumber(w) or 256, _h = tonumber(h) or 256 }
    function rt:GetName() return self._name end
    function rt:Width() return self._w end
    function rt:Height() return self._h end
    function rt:IsError() return false end
    function rt:Download() end
    return rt
end
GetRenderTargetEx = GetRenderTargetEx or function(name, w, h, ...) return GetRenderTarget(name, w, h) end

-- Complete GMod ACT_HL2MP_* & HITGROUP_* enums (required by ArcCW sh_acwcommon.lua, TFA, CW2, etc.)
HITGROUP_GENERIC  = HITGROUP_GENERIC  or 0
HITGROUP_HEAD     = HITGROUP_HEAD     or 1
HITGROUP_CHEST    = HITGROUP_CHEST    or 2
HITGROUP_STOMACH  = HITGROUP_STOMACH  or 3
HITGROUP_LEFTARM  = HITGROUP_LEFTARM  or 4
HITGROUP_RIGHTARM = HITGROUP_RIGHTARM or 5
HITGROUP_LEFTLEG  = HITGROUP_LEFTLEG  or 6
HITGROUP_RIGHTLEG = HITGROUP_RIGHTLEG or 7
HITGROUP_GEAR     = HITGROUP_GEAR     or 10

local _hl2mpActs = {
    "ACT_HL2MP_IDLE","ACT_HL2MP_RUN","ACT_HL2MP_IDLE_CROUCH","ACT_HL2MP_WALK_CROUCH",
    "ACT_HL2MP_GESTURE_RANGE_ATTACK","ACT_HL2MP_GESTURE_RELOAD","ACT_HL2MP_JUMP",
    "ACT_HL2MP_IDLE_PISTOL","ACT_HL2MP_RUN_PISTOL","ACT_HL2MP_GESTURE_RANGE_ATTACK_PISTOL","ACT_HL2MP_GESTURE_RELOAD_PISTOL",
    "ACT_HL2MP_IDLE_SMG1","ACT_HL2MP_RUN_SMG1","ACT_HL2MP_GESTURE_RANGE_ATTACK_SMG1","ACT_HL2MP_GESTURE_RELOAD_SMG1",
    "ACT_HL2MP_IDLE_AR2","ACT_HL2MP_RUN_AR2","ACT_HL2MP_GESTURE_RANGE_ATTACK_AR2","ACT_HL2MP_GESTURE_RELOAD_AR2",
    "ACT_HL2MP_IDLE_SHOTGUN","ACT_HL2MP_RUN_SHOTGUN","ACT_HL2MP_GESTURE_RANGE_ATTACK_SHOTGUN","ACT_HL2MP_GESTURE_RELOAD_SHOTGUN",
    "ACT_HL2MP_IDLE_RPG","ACT_HL2MP_RUN_RPG","ACT_HL2MP_GESTURE_RANGE_ATTACK_RPG","ACT_HL2MP_GESTURE_RELOAD_RPG",
    "ACT_HL2MP_IDLE_GRENADE","ACT_HL2MP_RUN_GRENADE","ACT_HL2MP_GESTURE_RANGE_ATTACK_GRENADE","ACT_HL2MP_GESTURE_RELOAD_GRENADE",
    "ACT_HL2MP_IDLE_PHYSGUN","ACT_HL2MP_RUN_PHYSGUN","ACT_HL2MP_GESTURE_RANGE_ATTACK_PHYSGUN","ACT_HL2MP_GESTURE_RELOAD_PHYSGUN",
    "ACT_HL2MP_IDLE_CROSSBOW","ACT_HL2MP_RUN_CROSSBOW","ACT_HL2MP_GESTURE_RANGE_ATTACK_CROSSBOW","ACT_HL2MP_GESTURE_RELOAD_CROSSBOW",
    "ACT_HL2MP_IDLE_MELEE","ACT_HL2MP_RUN_MELEE","ACT_HL2MP_GESTURE_RANGE_ATTACK_MELEE","ACT_HL2MP_GESTURE_RELOAD_MELEE",
    "ACT_HL2MP_IDLE_MELEE2","ACT_HL2MP_RUN_MELEE2","ACT_HL2MP_GESTURE_RANGE_ATTACK_MELEE2","ACT_HL2MP_GESTURE_RELOAD_MELEE2",
    "ACT_HL2MP_IDLE_SLAM","ACT_HL2MP_RUN_SLAM","ACT_HL2MP_GESTURE_RANGE_ATTACK_SLAM","ACT_HL2MP_GESTURE_RELOAD_SLAM",
    "ACT_HL2MP_IDLE_FIST","ACT_HL2MP_RUN_FIST","ACT_HL2MP_GESTURE_RANGE_ATTACK_FIST","ACT_HL2MP_GESTURE_RELOAD_FIST",
    "ACT_HL2MP_IDLE_KNIFE","ACT_HL2MP_RUN_KNIFE","ACT_HL2MP_GESTURE_RANGE_ATTACK_KNIFE","ACT_HL2MP_GESTURE_RELOAD_KNIFE",
    "ACT_HL2MP_IDLE_PASSIVE","ACT_HL2MP_RUN_PASSIVE","ACT_HL2MP_GESTURE_RANGE_ATTACK_PASSIVE","ACT_HL2MP_GESTURE_RELOAD_PASSIVE",
    "ACT_HL2MP_IDLE_REVOLVER","ACT_HL2MP_RUN_REVOLVER","ACT_HL2MP_GESTURE_RANGE_ATTACK_REVOLVER","ACT_HL2MP_GESTURE_RELOAD_REVOLVER",
    "ACT_HL2MP_IDLE_DUEL","ACT_HL2MP_RUN_DUEL","ACT_HL2MP_GESTURE_RANGE_ATTACK_DUEL","ACT_HL2MP_GESTURE_RELOAD_DUEL",
    "ACT_HL2MP_IDLE_CAMERA","ACT_HL2MP_IDLE_MAGIC","ACT_HL2MP_IDLE_SUITCASE","ACT_HL2MP_SWIM","ACT_HL2MP_SIT",
    "ACT_GMOD_NOCLIP_LAYER","ACT_GMOD_IN_CHAT","ACT_GMOD_GESTURE_WAVE","ACT_GMOD_GESTURE_BOW",
}
for i, actName in ipairs(_hl2mpActs) do
    if _G[actName] == nil then _G[actName] = 1776 + i end
end

render = render or {}
render.SupportsPixelShaders_2_0 = render.SupportsPixelShaders_2_0 or function() return true end
render.GetHDREnabled = render.GetHDREnabled or function() return true end
render.CopyTexture = render.CopyTexture or function() end
render.RenderView = render.RenderView or function() end
render.DrawTextureToScreen = render.DrawTextureToScreen or function() end
render.DrawTextureToScreenRect = render.DrawTextureToScreenRect or function() end
render.DepthRange = render.DepthRange or function() end
render.SetViewPort = render.SetViewPort or function() end
render.MaterialOverride = render.MaterialOverride or function() end
render.UpdateFullScreenDepthTexture = render.UpdateFullScreenDepthTexture or function() end
render.ClearRenderTarget = render.ClearRenderTarget or function() end
render.SetToneMappingScaleLinear = render.SetToneMappingScaleLinear or function() end

input = input or {}
input.LookupKeyBinding = input.LookupKeyBinding or function(k) return nil end

vgui = vgui or {}
vgui.CreateTTT2Form = vgui.CreateTTT2Form or function() return nil end

cookie = cookie or {}
cookie._data = cookie._data or {}
cookie.GetString = cookie.GetString or function(k, def) return cookie._data[k] ~= nil and tostring(cookie._data[k]) or def end
cookie.GetNumber = cookie.GetNumber or function(k, def) return tonumber(cookie._data[k]) or def end
cookie.Set = cookie.Set or function(k, v) cookie._data[k] = v end
cookie.Delete = cookie.Delete or function(k) cookie._data[k] = nil end

sql = sql or {}
sql.Query = sql.Query or function() return false end
sql.QueryValue = sql.QueryValue or function() return nil end
sql.TableExists = sql.TableExists or function() return false end
sql.SQLStr = sql.SQLStr or function(s) return "'" .. tostring(s or ""):gsub("'", "''") .. "'" end

system = system or {}
system.IsWindows = system.IsWindows or function() return false end
system.IsLinux = system.IsLinux or function() return true end
system.IsOSX = system.IsOSX or function() return false end
system.AppTime = system.AppTime or RealTime
system.UpTime = system.UpTime or RealTime
system.HasFocus = system.HasFocus or function() return true end
system.GetCountry = system.GetCountry or function() return "CN" end
system.BatteryPower = system.BatteryPower or function() return 100 end
system.SteamTime = system.SteamTime or function() return 0 end

physenv = physenv or {}
physenv.GetGravity = physenv.GetGravity or function() return Vector(0, 0, -600) end
physenv.SetGravity = physenv.SetGravity or function() end
physenv.GetAirDensity = physenv.GetAirDensity or function() return 2 end
physenv.SetAirDensity = physenv.SetAirDensity or function() end
physenv.GetPerformanceSettings = physenv.GetPerformanceSettings or function() return { MaxVelocity = 4000, MaxAngularVelocity = 7272 } end
physenv.SetPerformanceSettings = physenv.SetPerformanceSettings or function() end

umsg = umsg or {}
for _, fn in ipairs({"Start","End","String","Short","Long","Float","Bool","Char","Vector","VectorNormal","Angle","Entity","PoolString"}) do
    umsg[fn] = umsg[fn] or function() end
end
usermessage = usermessage or {}
usermessage.Hook = usermessage.Hook or function(name, cb) end

debug = debug or {}
debug.getregistry = debug.getregistry or function()
    return {
        Entity = FindMetaTable("Entity"),
        Player = FindMetaTable("Player"),
        Weapon = FindMetaTable("Weapon"),
        Vector = FindMetaTable("Vector"),
        Angle  = FindMetaTable("Angle"),
        PhysObj = FindMetaTable("PhysObj"),
        Panel  = FindMetaTable("Panel"),
        CTakeDamageInfo = FindMetaTable("CTakeDamageInfo"),
    }
end
debug.getmetatable = debug.getmetatable or getmetatable
debug.setmetatable = debug.setmetatable or setmetatable
debug.traceback = debug.traceback or function(msg) return tostring(msg or "") end
debug.getinfo = debug.getinfo or function() return {} end

-- Client graphics / input / gui completion
surface = surface or {}
surface.ScreenWidth = surface.ScreenWidth or function() return ScrW and ScrW() or 1280 end
surface.ScreenHeight = surface.ScreenHeight or function() return ScrH and ScrH() or 720 end

render = render or {}
for _, fn in ipairs({
    "UpdateRefractTexture","UpdateScreenEffectTexture","SetMaterial","SetColorMaterial",
    "SetColorModulation","SetBlend","DrawSprite","DrawBeam","DrawLine","DrawQuad","DrawQuadEasy",
    "DrawScreenQuad","DrawScreenQuadEx","DrawBox","DrawWireframeBox","DrawSphere","DrawWireframeSphere",
    "StartBeam","AddBeam","EndBeam","PushRenderTarget","PopRenderTarget","Clear","ClearDepth",
    "OverrideDepthEnable","OverrideAlphaWriteEnable","SetLightingMode","SuppressEngineLighting",
    "SetStencilEnable","SetStencilWriteMask","SetStencilTestMask","SetStencilReferenceValue",
    "SetStencilCompareFunction","SetStencilPassOperation","SetStencilFailOperation","SetStencilZFailOperation",
    "ClearStencil","CullMode","SetScissorRect","SetRenderTarget","CopyRenderTargetToTexture",
    "BlurRenderTarget","PushFilterMag","PopFilterMag","PushFilterMin","PopFilterMin",
    "SetFogZ","FogMode","FogStart","FogEnd","FogColor","FogMaxDensity","SetShadowDirection","SetShadowColor"
}) do
    render[fn] = render[fn] or function() end
end
render.GetScreenEffectTexture = render.GetScreenEffectTexture or function() return nil end
render.GetRenderTarget = render.GetRenderTarget or function() return nil end
render.GetColorModulation = render.GetColorModulation or function() return 1, 1, 1 end
render.GetBlend = render.GetBlend or function() return 1 end
render.GetLightColor = render.GetLightColor or function() return Vector(1, 1, 1) end
render.ComputeLighting = render.ComputeLighting or function() return Vector(1, 1, 1) end
render.GetAmbientLightColor = render.GetAmbientLightColor or function() return Vector(0.5, 0.5, 0.5) end
render.SupportsHDR = render.SupportsHDR or function() return true end
render.GetDXLevel = render.GetDXLevel or function() return 95 end

cam = cam or {}
for _, fn in ipairs({"Start2D","End2D","Start3D","End3D","Start3D2D","End3D2D","IgnoreZ","PushModelMatrix","PopModelMatrix","StartOrthoView","EndOrthoView","ApplyShake","Start","End"}) do
    cam[fn] = cam[fn] or function() end
end

input = input or {}
input.IsKeyDown = input.IsKeyDown or function() return false end
input.IsMouseDown = input.IsMouseDown or function() return false end
input.IsButtonDown = input.IsButtonDown or function() return false end
input.WasKeyPressed = input.WasKeyPressed or function() return false end
input.WasKeyReleased = input.WasKeyReleased or function() return false end
input.WasMousePressed = input.WasMousePressed or function() return false end
input.WasMouseReleased = input.WasMouseReleased or function() return false end
input.GetCursorPos = input.GetCursorPos or function() return 0, 0 end
input.SetCursorPos = input.SetCursorPos or function() end
input.LookupBinding = input.LookupBinding or function() return nil end
input.GetKeyName = input.GetKeyName or function(k) return tostring(k or "") end
input.GetKeyCode = input.GetKeyCode or function() return 0 end
input.SelectWeapon = input.SelectWeapon or function() end
input.StartKeyTrapping = input.StartKeyTrapping or function() end
input.IsKeyTrapping = input.IsKeyTrapping or function() return false end

gui = gui or {}
gui.MouseX = gui.MouseX or function() return 0 end
gui.MouseY = gui.MouseY or function() return 0 end
gui.MousePos = gui.MousePos or function() return gui.MouseX(), gui.MouseY() end
gui.SetMousePos = gui.SetMousePos or function() end
gui.IsGameUIVisible = gui.IsGameUIVisible or function() return false end
gui.IsConsoleVisible = gui.IsConsoleVisible or function() return false end
gui.EnableScreenClicker = gui.EnableScreenClicker or function() end
gui.ScreenToVector = gui.ScreenToVector or function() return Vector(1, 0, 0) end
gui.OpenURL = gui.OpenURL or function() end
gui.ActivateGameUI = gui.ActivateGameUI or function() end
gui.HideGameUI = gui.HideGameUI or function() end

-- 6. Complete PhysObj / Vector / Angle / Entity / Player / Weapon / NPC Metatable Polyfills
local function extendPhysObj(pmt)
    if type(pmt) ~= "table" then return end
    pmt.SetVelocityInstantaneous = pmt.SetVelocityInstantaneous or pmt.SetVelocity
    pmt.SetAngleVelocity = pmt.SetAngleVelocity or function() end
    pmt.SetAngleVelocityInstantaneous = pmt.SetAngleVelocityInstantaneous or function() end
    pmt.GetAngleVelocity = pmt.GetAngleVelocity or function() return Vector(0,0,0) end
    pmt.GetVelocityAtPoint = pmt.GetVelocityAtPoint or pmt.GetVelocity
    pmt.ApplyTorqueCenter = pmt.ApplyTorqueCenter or function() end
    pmt.UpdateShadow = pmt.UpdateShadow or function() end
    pmt.IsAsleep = pmt.IsAsleep or function() return false end
    pmt.IsGravityEnabled = pmt.IsGravityEnabled or function() return true end
    pmt.IsDragEnabled = pmt.IsDragEnabled or function() return true end
    pmt.IsCollisionEnabled = pmt.IsCollisionEnabled or function() return true end
    pmt.IsMoveable = pmt.IsMoveable or function() return true end
    pmt.IsPenetrating = pmt.IsPenetrating or function() return false end
    pmt.GetInertia = pmt.GetInertia or function() return Vector(1,1,1) end
    pmt.SetInertia = pmt.SetInertia or function() end
    pmt.GetMassCenter = pmt.GetMassCenter or function() return Vector(0,0,0) end
    pmt.GetSpeedDamping = pmt.GetSpeedDamping or function() return 0 end
    pmt.GetRotDamping = pmt.GetRotDamping or function() return 0 end
    pmt.GetMaterial = pmt.GetMaterial or function() return "default" end
    pmt.GetStress = pmt.GetStress or function() return 0 end
    pmt.GetSurfaceArea = pmt.GetSurfaceArea or function() return 100 end
    pmt.GetVolume = pmt.GetVolume or function() return 100 end
    pmt.GetAABB = pmt.GetAABB or function() return Vector(-16,-16,-16), Vector(16,16,16) end
    pmt.LocalToWorld = pmt.LocalToWorld or function(self, v) return IsValid(self._ent) and self._ent.LocalToWorld and self._ent:LocalToWorld(v) or v end
    pmt.WorldToLocal = pmt.WorldToLocal or function(self, v) return IsValid(self._ent) and self._ent.WorldToLocal and self._ent:WorldToLocal(v) or v end
    pmt.LocalToWorldVector = pmt.LocalToWorldVector or function(self, v) return v or Vector(0,0,0) end
    pmt.WorldToLocalVector = pmt.WorldToLocalVector or function(self, v) return v or Vector(0,0,0) end
    pmt.ClearGameFlag = pmt.ClearGameFlag or function() end
    pmt.AddGameFlag = pmt.AddGameFlag or function() end
    pmt.HasGameFlag = pmt.HasGameFlag or function() return false end
    pmt.SetContents = pmt.SetContents or function() end
    pmt.RecheckCollisionFilter = pmt.RecheckCollisionFilter or function() end
    pmt.GetEntity = pmt.GetEntity or function(self) return self._ent or NULL end
end
extendPhysObj(FindMetaTable("PhysObj"))

local function extendVectorMeta(vm)
    if type(vm) ~= "table" then return end
    vm.Length2DSqr = vm.Length2DSqr or function(a) local x, y = a.x or a[1] or 0, a.y or a[2] or 0; return x*x + y*y end
    vm.Div = vm.Div or function(a, s) if s and s ~= 0 then a.x=(a.x or a[1] or 0)/s; a.y=(a.y or a[2] or 0)/s; a.z=(a.z or a[3] or 0)/s; a[1],a[2],a[3]=a.x,a.y,a.z end end
    vm.Zero = vm.Zero or function(a) a.x=0; a.y=0; a.z=0; a[1]=0; a[2]=0; a[3]=0; if a.p then a.p=0; a.r=0 end end
    vm.Set = vm.Set or function(a, b) a.x=b.x or b[1] or 0; a.y=b.y or b[2] or 0; a.z=b.z or b[3] or 0; a[1],a[2],a[3]=a.x,a.y,a.z end
    vm.SetUnpacked = vm.SetUnpacked or function(a, x, y, z) a.x=x or 0; a.y=y or 0; a.z=z or 0; a[1],a[2],a[3]=a.x,a.y,a.z end
    vm.Unpack = vm.Unpack or function(a) return a.x or a[1] or 0, a.y or a[2] or 0, a.z or a[3] or 0 end
    vm.IsZero = vm.IsZero or function(a) return (a.x or a[1] or 0) == 0 and (a.y or a[2] or 0) == 0 and (a.z or a[3] or 0) == 0 end
    vm.IsEqualTol = vm.IsEqualTol or function(a, b, tol) tol = tol or 0.001; return math.abs((a.x or 0)-(b.x or 0)) <= tol and math.abs((a.y or 0)-(b.y or 0)) <= tol and math.abs((a.z or 0)-(b.z or 0)) <= tol end
    vm.WithinAABox = vm.WithinAABox or function(a, b1, b2)
        local x, y, z = a.x or a[1] or 0, a.y or a[2] or 0, a.z or a[3] or 0
        return x >= math.min(b1.x, b2.x) and x <= math.max(b1.x, b2.x) and y >= math.min(b1.y, b2.y) and y <= math.max(b1.y, b2.y) and z >= math.min(b1.z, b2.z) and z <= math.max(b1.z, b2.z)
    end
    vm.Rotate = vm.Rotate or function(a, ang) end
    vm.Negate = vm.Negate or function(a) a.x=-(a.x or 0); a.y=-(a.y or 0); a.z=-(a.z or 0); a[1],a[2],a[3]=a.x,a.y,a.z end
    vm.Random = vm.Random or function(a, lo, hi) lo=lo or -1; hi=hi or 1; a.x=math.Rand(lo,hi); a.y=math.Rand(lo,hi); a.z=math.Rand(lo,hi); a[1],a[2],a[3]=a.x,a.y,a.z end
    vm.SnapTo = vm.SnapTo or function(a, comp, deg) return a end
    vm.ToColor = vm.ToColor or function(a) return Color(math.Clamp((a.x or 0)*255,0,255), math.Clamp((a.y or 0)*255,0,255), math.Clamp((a.z or 0)*255,0,255), 255) end
    vm.ToTable = vm.ToTable or function(a) return { a.x or a[1] or 0, a.y or a[2] or 0, a.z or a[3] or 0 } end
    vm.AngleEx = vm.AngleEx or vm.Angle
end
extendVectorMeta(__gmod_mt_luavec)
extendVectorMeta(FindMetaTable("Vector"))
extendVectorMeta(FindMetaTable("Angle"))

local function extendEntityMeta(mt)
    if type(mt) ~= "table" then return end
    -- Solid / Flags / Effects / Collision
    mt.IsSolid = mt.IsSolid or function(self) return (self.GetSolid and self:GetSolid() or 0) ~= SOLID_NONE end
    mt.SetSolidFlags = mt.SetSolidFlags or function() end
    mt.GetSolidFlags = mt.GetSolidFlags or function() return 0 end
    mt.AddSolidFlags = mt.AddSolidFlags or function() end
    mt.RemoveSolidFlags = mt.RemoveSolidFlags or function() end
    mt.IsFlagSet = mt.IsFlagSet or function() return false end
    mt.AddFlags = mt.AddFlags or function() end
    mt.RemoveFlags = mt.RemoveFlags or function() end
    mt.GetFlags = mt.GetFlags or function() return 0 end
    mt.AddEffects = mt.AddEffects or function() end
    mt.RemoveEffects = mt.RemoveEffects or function() end
    mt.IsEffectActive = mt.IsEffectActive or function() return false end
    mt.GetEffects = mt.GetEffects or function() return 0 end
    mt.AddEFlags = mt.AddEFlags or function() end
    mt.RemoveEFlags = mt.RemoveEFlags or function() end
    mt.IsEFlagSet = mt.IsEFlagSet or function() return false end
    mt.SetNoDraw = mt.SetNoDraw or function(self, b) self._noDraw = (b == true) end
    mt.GetNoDraw = mt.GetNoDraw or function(self) return self._noDraw == true end
    mt.GetCollisionGroup = mt.GetCollisionGroup or function() return COLLISION_GROUP_NONE end
    mt.GetCollisionBounds = mt.GetCollisionBounds or function() return Vector(-16,-16,-16), Vector(16,16,16) end
    mt.SetCollisionBoundsWS = mt.SetCollisionBoundsWS or function() end
    mt.SetNPCMinBurst = mt.SetNPCMinBurst or function() end
    mt.SetNPCMaxBurst = mt.SetNPCMaxBurst or function() end
    mt.SetNPCFireRate = mt.SetNPCFireRate or function() end
    mt.SetNPCMinRest  = mt.SetNPCMinRest  or function() end
    mt.SetNPCMaxRest  = mt.SetNPCMaxRest  or function() end
    mt.GetNPCBurstSettings = mt.GetNPCBurstSettings or function() return 1, 3, 0.1 end
    mt.GetNPCRestTimes     = mt.GetNPCRestTimes     or function() return 0.3, 0.6 end
    mt.GetNPCBulletSpread  = mt.GetNPCBulletSpread  or function() return 5 end
    local _entVars = _G.__gmod_ent_vars or {}
    _G.__gmod_ent_vars = _entVars
    mt.SetVar = mt.SetVar or function(self, k, v)
        local id = (self and self.EntIndex and self:EntIndex()) or tostring(self)
        _entVars[id] = _entVars[id] or {}
        _entVars[id][k] = v
    end
    mt.GetVar = mt.GetVar or function(self, k, def)
        local id = (self and self.EntIndex and self:EntIndex()) or tostring(self)
        local t = _entVars[id]
        if t and t[k] ~= nil then return t[k] end
        return def
    end
    mt.CollisionRulesChanged = mt.CollisionRulesChanged or function() end
    mt.SetCustomCollisionCheck = mt.SetCustomCollisionCheck or function() end
    mt.UseTriggerBounds = mt.UseTriggerBounds or function() end
    -- Physics
    mt.PhysicsInitConvex = mt.PhysicsInitConvex or function(self) self:PhysicsInit(SOLID_VPHYSICS) end
    mt.PhysicsInitMultiConvex = mt.PhysicsInitMultiConvex or function(self) self:PhysicsInit(SOLID_VPHYSICS) end
    mt.PhysicsInitShadow = mt.PhysicsInitShadow or function(self) self:PhysicsInit(SOLID_VPHYSICS) end
    mt.PhysicsDestroy = mt.PhysicsDestroy or function() end
    mt.GetPhysicsObjectNum = mt.GetPhysicsObjectNum or function(self, i) return self:GetPhysicsObject() end
    mt.StopMotionController = mt.StopMotionController or function() end
    mt.AddToMotionController = mt.AddToMotionController or function() end
    mt.SetPhysicsAttacker = mt.SetPhysicsAttacker or function() end
    mt.GetPhysicsAttacker = mt.GetPhysicsAttacker or function() return NULL end
    mt.OBBCenter = mt.OBBCenter or function() return Vector(0,0,0) end
    mt.OBBSize = mt.OBBSize or function() return Vector(32,32,32) end
    mt.WorldSpaceCenter = mt.WorldSpaceCenter or mt.GetPos
    mt.LocalToWorldAngles = mt.LocalToWorldAngles or function(self, a) return a or Angle(0,0,0) end
    mt.WorldToLocalAngles = mt.WorldToLocalAngles or function(self, a) return a or Angle(0,0,0) end
    mt.SetLocalVelocity = mt.SetLocalVelocity or mt.SetVelocity
    mt.GetLocalVelocity = mt.GetLocalVelocity or mt.GetVelocity
    mt.GetBaseVelocity = mt.GetBaseVelocity or function() return Vector(0,0,0) end
    mt.SetAbsVelocity = mt.SetAbsVelocity or mt.SetVelocity
    -- Bones / Models / Sequences / Callbacks
    mt.SetupBones = mt.SetupBones or function() end
    mt.InvalidateBoneCache = mt.InvalidateBoneCache or function() end
    mt.TranslateBoneToPhysBone = mt.TranslateBoneToPhysBone or function(self, b) return b or 0 end
    mt.TranslatePhysBoneToBone = mt.TranslatePhysBoneToBone or function(self, pb) return pb or 0 end
    mt.GetBodyGroups = mt.GetBodyGroups or function() return {} end
    mt.GetBodygroupCount = mt.GetBodygroupCount or function() return 1 end
    mt.GetBodygroupName = mt.GetBodygroupName or function() return "" end
    mt.GetFlexNum = mt.GetFlexNum or function() return 0 end
    mt.GetFlexName = mt.GetFlexName or function() return "" end
    mt.GetFlexWeight = mt.GetFlexWeight or function() return 0 end
    mt.SetFlexWeight = mt.SetFlexWeight or function() end
    mt.SkinCount = mt.SkinCount or function() return 1 end
    mt.GetMaterials = mt.GetMaterials or function() return {} end
    mt.GetRenderFX = mt.GetRenderFX or function() return 0 end
    mt.SetRenderFX = mt.SetRenderFX or function() end
    mt.SetRenderBounds = mt.SetRenderBounds or function() end
    mt.SetRenderBoundsWS = mt.SetRenderBoundsWS or function() end
    mt.GetRenderBounds = mt.GetRenderBounds or function() return Vector(-16,-16,-16), Vector(16,16,16) end
    mt.DestroyShadow = mt.DestroyShadow or function() end
    mt.CreateShadow = mt.CreateShadow or function() end
    mt.SelectWeightedSequence = mt.SelectWeightedSequence or function(self, act) return 0 end
    mt.GetSequenceName = mt.GetSequenceName or function(self, seq) return "idle" end
    mt.GetSequenceActivity = mt.GetSequenceActivity or function(self, seq) return ACT_IDLE end
    mt.GetSequenceActivityName = mt.GetSequenceActivityName or function(self, seq) return "ACT_IDLE" end
    mt.GetSequenceCount = mt.GetSequenceCount or function() return 1 end
    mt.GetPlaybackRate = mt.GetPlaybackRate or function() return 1 end
    mt.FrameAdvance = mt.FrameAdvance or function() end
    mt.SetPoseParameter = mt.SetPoseParameter or function() end
    mt.GetPoseParameter = mt.GetPoseParameter or function() return 0 end
    mt.ClearPoseParameters = mt.ClearPoseParameters or function() end
    mt.GetNumPoseParameters = mt.GetNumPoseParameters or function() return 0 end
    mt.AddLayeredSequence = mt.AddLayeredSequence or function() return -1 end
    mt.SetLayerWeight = mt.SetLayerWeight or function() end
    mt.SetLayerCycle = mt.SetLayerCycle or function() end
    mt.SetLayerPlaybackRate = mt.SetLayerPlaybackRate or function() end
    mt.IsValidLayer = mt.IsValidLayer or function() return false end
    mt.GetAttachments = mt.GetAttachments or function() return {} end
    mt.EnableMatrix = mt.EnableMatrix or function() end
    mt.DisableMatrix = mt.DisableMatrix or function() end
    mt.AddCallback = mt.AddCallback or function() return 0 end
    mt.RemoveCallback = mt.RemoveCallback or function() end
    mt.CallOnRemove = mt.CallOnRemove or function() end
    mt.DontDeleteOnRemove = mt.DontDeleteOnRemove or function() end
    mt.GetCreationID = mt.GetCreationID or function(self) return (self.EntIndex and self:EntIndex()) or 0 end
    mt.MapCreationID = mt.MapCreationID or function() return -1 end
    mt.CreatedByMap = mt.CreatedByMap or function() return false end
    -- Player / Movement / Admin / Inventory
    mt.IsAdmin = mt.IsAdmin or function() return true end
    mt.IsSuperAdmin = mt.IsSuperAdmin or function() return true end
    mt.IsUserGroup = mt.IsUserGroup or function(self, g) return g == "superadmin" or g == "admin" end
    mt.GetUserGroup = mt.GetUserGroup or function() return "superadmin" end
    mt.SteamID = mt.SteamID or function() return "STEAM_0:0:1" end
    mt.SteamID64 = mt.SteamID64 or function() return "76561197960265729" end
    mt.UniqueID = mt.UniqueID or function() return "1" end
    mt.AccountID = mt.AccountID or function() return 1 end
    mt.GetMaxArmor = mt.GetMaxArmor or function() return 100 end
    mt.SetMaxArmor = mt.SetMaxArmor or function() end
    mt.GetVehicle = mt.GetVehicle or function() return NULL end
    mt.EnterVehicle = mt.EnterVehicle or function() end
    mt.ExitVehicle = mt.ExitVehicle or function() end
    mt.IsSprinting = mt.IsSprinting or function(self) return self.KeyDown and self:KeyDown(IN_SPEED) or false end
    mt.IsWalking = mt.IsWalking or function(self) return self.KeyDown and self:KeyDown(IN_WALK) or false end
    mt.OnGround = mt.OnGround or mt.IsOnGround
    mt.SetRunSpeed = mt.SetRunSpeed or mt.SetMaxSpeed or function() end
    mt.SetWalkSpeed = mt.SetWalkSpeed or function() end
    mt.GetSlowWalkSpeed = mt.GetSlowWalkSpeed or function() return 100 end
    mt.SetSlowWalkSpeed = mt.SetSlowWalkSpeed or function() end
    mt.GetCrouchedWalkSpeed = mt.GetCrouchedWalkSpeed or function() return 0.3 end
    mt.SetCrouchedWalkSpeed = mt.SetCrouchedWalkSpeed or function() end
    mt.GetDuckSpeed = mt.GetDuckSpeed or function() return 0.3 end
    mt.SetDuckSpeed = mt.SetDuckSpeed or function() end
    mt.GetJumpPower = mt.GetJumpPower or function() return 200 end
    mt.SetJumpPower = mt.SetJumpPower or function() end
    mt.GetStepSize = mt.GetStepSize or function() return 18 end
    mt.SetStepSize = mt.SetStepSize or function() end
    mt.GetViewOffset = mt.GetViewOffset or function() return Vector(0,0,64) end
    mt.SetViewOffset = mt.SetViewOffset or function() end
    mt.GetViewOffsetDucked = mt.GetViewOffsetDucked or function() return Vector(0,0,28) end
    mt.SetViewOffsetDucked = mt.SetViewOffsetDucked or function() end
    mt.GetHull = mt.GetHull or function() return Vector(-16,-16,0), Vector(16,16,72) end
    mt.GetHullDuck = mt.GetHullDuck or function() return Vector(-16,-16,0), Vector(16,16,36) end
    mt.SetHull = mt.SetHull or function() end
    mt.SetHullDuck = mt.SetHullDuck or function() end
    mt.ResetHull = mt.ResetHull or function() end
    mt.GetHands = mt.GetHands or function() return NULL end
    mt.GetWeapon = mt.GetWeapon or function(self, cls)
        for _, w in ipairs(self.GetWeapons and self:GetWeapons() or {}) do
            if IsValid(w) and w.GetClass and w:GetClass() == cls then return w end
        end
        return NULL
    end
    mt.HasWeapon = mt.HasWeapon or function(self, cls) return IsValid(self:GetWeapon(cls)) end
    mt.StripWeapon = mt.StripWeapon or function() end
    mt.DropWeapon = mt.DropWeapon or function() end
    mt.DropObject = mt.DropObject or function() end
    mt.PickupObject = mt.PickupObject or function() end
    mt.ForcePlayerDrop = mt.ForcePlayerDrop or function() end
    mt.SetAmmo = mt.SetAmmo or function(self, count, ammo) if self.GiveAmmo then self:GiveAmmo(count, ammo) end end
    mt.RemoveAllAmmo = mt.RemoveAllAmmo or function() end
    mt.StripAmmo = mt.StripAmmo or function() end
    mt.SetEyeAngles = mt.SetEyeAngles or mt.SetAngles
    mt.SetViewPunchAngles = mt.SetViewPunchAngles or mt.ViewPunch
    mt.GetViewPunchAngles = mt.GetViewPunchAngles or function() return Angle(0,0,0) end
    mt.ViewPunchReset = mt.ViewPunchReset or function() end
    mt.DoAttackEvent = mt.DoAttackEvent or function() end
    mt.DoAnimationEvent = mt.DoAnimationEvent or function() end
    mt.AnimRestartGesture = mt.AnimRestartGesture or function() end
    mt.AnimRestartMainSequence = mt.AnimRestartMainSequence or function() end
    mt.ShouldDrawLocalPlayer = mt.ShouldDrawLocalPlayer or function() return false end
    mt.GetInfo = mt.GetInfo or function(self, k) return GetConVarString and GetConVarString(k) or "" end
    mt.GetInfoNum = mt.GetInfoNum or function(self, k, def) return GetConVarNumber and GetConVarNumber(k) or (def or 0) end
    mt.SendLua = mt.SendLua or function() end
    mt.Freeze = mt.Freeze or function() end
    mt.IsFrozen = mt.IsFrozen or function() return false end
    mt.GodEnable = mt.GodEnable or function() end
    mt.GodDisable = mt.GodDisable or function() end
    mt.HasGodMode = mt.HasGodMode or function() return false end
    mt.Lock = mt.Lock or function() end
    mt.UnLock = mt.UnLock or function() end
    mt.Flashlight = mt.Flashlight or function() end
    mt.FlashlightIsOn = mt.FlashlightIsOn or function() return false end
    mt.AllowFlashlight = mt.AllowFlashlight or function() end
    mt.ScreenFade = mt.ScreenFade or function() end
    mt.GetObserverMode = mt.GetObserverMode or function() return OBS_MODE_NONE end
    mt.GetObserverTarget = mt.GetObserverTarget or function() return NULL end
    mt.Spectate = mt.Spectate or function() end
    mt.UnSpectate = mt.UnSpectate or function() end
    mt.Frags = mt.Frags or function() return 0 end
    mt.SetFrags = mt.SetFrags or function() end
    mt.Deaths = mt.Deaths or function() return 0 end
    mt.SetDeaths = mt.SetDeaths or function() end
    mt.Ping = mt.Ping or function() return 0 end
    mt.PacketLoss = mt.PacketLoss or function() return 0 end
    mt.IsBot = mt.IsBot or function() return false end
    mt.IsListenServerHost = mt.IsListenServerHost or function() return true end
    mt.IsConnected = mt.IsConnected or function() return true end
    mt.IsFullyAuthenticated = mt.IsFullyAuthenticated or function() return true end
    mt.IsSpeaking = mt.IsSpeaking or function() return false end
    mt.IsTyping = mt.IsTyping or function() return false end
    mt.KeyDownLast = mt.KeyDownLast or function() return false end
    mt.GetCurrentCommand = mt.GetCurrentCommand or function() return nil end
    -- NPC
    mt.GetNPCState = mt.GetNPCState or function() return NPC_STATE_IDLE end
    mt.SetNPCState = mt.SetNPCState or function() end
    mt.GetSchedule = mt.GetSchedule or function() return SCHED_IDLE_STAND end
    mt.ClearCondition = mt.ClearCondition or function() end
    mt.HasCondition = mt.HasCondition or function() return false end
    mt.CapabilitiesAdd = mt.CapabilitiesAdd or function() end
    mt.CapabilitiesRemove = mt.CapabilitiesRemove or function() end
    mt.CapabilitiesClear = mt.CapabilitiesClear or function() end
    mt.CapabilitiesGet = mt.CapabilitiesGet or function() return 0 end
    mt.AddRelationship = mt.AddRelationship or function() end
    mt.Disposition = mt.Disposition or function() return D_NU end
    mt.UpdateEnemyMemory = mt.UpdateEnemyMemory or function() end
    mt.ClearEnemyMemory = mt.ClearEnemyMemory or function() end
    mt.SetLastPosition = mt.SetLastPosition or function() end
    mt.GetSaveTable = mt.GetSaveTable or function() return {} end
    mt.SetIdealYawAndUpdate = mt.SetIdealYawAndUpdate or function() end
    mt.SetTarget = mt.SetTarget or function() end
    mt.GetTarget = mt.GetTarget or function() return NULL end
    mt.IsCurrentSchedule = mt.IsCurrentSchedule or function() return false end
    mt.SetMovementActivity = mt.SetMovementActivity or function() end
    mt.GetMovementActivity = mt.GetMovementActivity or function() return ACT_WALK end
    mt.SetArrivalActivity = mt.SetArrivalActivity or function() end
    mt.SetArrivalSpeed = mt.SetArrivalSpeed or function() end
    mt.TaskComplete = mt.TaskComplete or function() end
    mt.StopMoving = mt.StopMoving or function() end
    mt.NavSetGoal = mt.NavSetGoal or function() return false end
    mt.NavSetRandomGoal = mt.NavSetRandomGoal or function() return false end
    mt.NavSetWanderGoal = mt.NavSetWanderGoal or function() return false end
    mt.IsMoving = mt.IsMoving or function() return false end
    mt.GetBlockingEntity = mt.GetBlockingEntity or function() return NULL end
    mt.SetMaxLookDistance = mt.SetMaxLookDistance or function() end
    mt.GetCurrentWeaponProficiency = mt.GetCurrentWeaponProficiency or function() return 2 end
    mt.SetCurrentWeaponProficiency = mt.SetCurrentWeaponProficiency or function() end
    -- Weapon
    mt.GetTracerShootPos = mt.GetTracerShootPos or function(self, pos) return pos or (self.GetPos and self:GetPos()) or Vector(0,0,0) end
    mt.IsScripted = mt.IsScripted or function() return true end
    mt.IsCarryable = mt.IsCarryable or function() return true end
    mt.HasAmmo = mt.HasAmmo or function() return true end
    mt.SetDeploySpeed = mt.SetDeploySpeed or function() end
    mt.GetDeploySpeed = mt.GetDeploySpeed or function() return 1 end
    mt.GetSlot = mt.GetSlot or function() return 2 end
    mt.GetSlotPos = mt.GetSlotPos or function() return 1 end
    mt.GetWeight = mt.GetWeight or function() return 5 end
    mt.GetPrintName = mt.GetPrintName or function(self) return self.GetClass and self:GetClass() or "Weapon" end
    mt.GetWeaponWorldModel = mt.GetWeaponWorldModel or function(self) return self.WorldModel or "" end
    mt.SetNextIdle = mt.SetNextIdle or function() end
end

extendEntityMeta(FindMetaTable("Entity"))
extendEntityMeta(FindMetaTable("Player"))
extendEntityMeta(FindMetaTable("Weapon"))
extendEntityMeta(__gmod_mt_entity)
extendEntityMeta(__gmod_mt_seng_ent)
extendEntityMeta(__gmod_mt_seng_plr)
extendEntityMeta(__gmod_mt_seng_wpn)

-- 7. Built-in Fallback Weapon Bases (weapon_base, mg_base, tfa_gun_base, arccw_base, arc9_base, cw_base)
-- Allows standalone Modern Warfare / TFA / ArcCW / ARC9 / HL2 weapon packs (e.g. mg_dblmgx Minigun)
-- to equip, animate, fire with resolved sound.Add() sounds, and reload even without a 500MB base pack!
local function registerFallbackBase(baseName)
    if weapons and weapons.GetStored and weapons.GetStored(baseName) then return end
    local BASE = {
        Base = "",
        Spawnable = false,
        AdminSpawnable = false,
        HoldType = "ar2",
        Primary = { ClipSize = 30, DefaultClip = 90, Automatic = true, Ammo = "AR2", Damage = 20, Delay = 0.1, NumShots = 1, Cone = 0.02 },
        Secondary = { ClipSize = -1, DefaultClip = -1, Automatic = false, Ammo = "none" },
    }
    local function playAnimEntry(self, key, fallbackAct)
        local anims = self.Animations
        local entry = anims and (anims[key] or anims[string.lower(key)])
        local o = self:GetOwner()
        if entry and entry.Sequences and #entry.Sequences > 0 and IsValid(o) and o.GetViewModel then
            local vm = o:GetViewModel()
            if IsValid(vm) and vm.LookupSequence then
                local seqName = entry.Sequences[math.random(1, #entry.Sequences)]
                local seq = vm:LookupSequence(seqName)
                if seq and seq >= 0 then
                    vm:SendViewModelMatchingSequence(seq)
                    vm:SetPlaybackRate((entry.Fps or 30) / 30)
                    return entry.Length or vm:SequenceDuration(seq) or 0.5
                end
            end
        end
        if fallbackAct then self:SendWeaponAnim(fallbackAct) end
        return 0.5
    end
    function BASE:Initialize()
        self:SetHoldType(self.HoldType or "ar2")
    end
    function BASE:SetWeaponHoldType(t)
        if self.SetHoldType then self:SetHoldType(t) end
    end
    function BASE:ShootEffects()
        self:SendWeaponAnim(ACT_VM_PRIMARYATTACK)
        local o = self:GetOwner()
        if IsValid(o) then
            if o.MuzzleFlash then o:MuzzleFlash() end
            if o.SetAnimation then o:SetAnimation(PLAYER_ATTACK1) end
        end
    end
    function BASE:ShootBullet(damage, num_bullets, aimcone, ammo_type, force, tracer)
        local o = self:GetOwner()
        if not IsValid(o) then return end
        local bullet = {}
        bullet.Num = num_bullets or 1
        bullet.Src = o.GetShootPos and o:GetShootPos() or o:GetPos()
        bullet.Dir = o.GetAimVector and o:GetAimVector() or Vector(1, 0, 0)
        bullet.Spread = Vector(aimcone or 0, aimcone or 0, 0)
        bullet.Tracer = tracer or 5
        bullet.Force = force or 1
        bullet.Damage = damage or 10
        bullet.AmmoType = ammo_type or (self.Primary and self.Primary.Ammo) or "Pistol"
        if o.FireBullets then o:FireBullets(bullet) else self:FireBullets(bullet) end
        self:ShootEffects()
    end
    function BASE:CanPrimaryAttack()
        if self:Clip1() <= 0 then
            self:EmitSound("Weapon_Pistol.Empty")
            self:SetNextPrimaryFire(CurTime() + 0.2)
            self:Reload()
            return false
        end
        return true
    end
    function BASE:CanSecondaryAttack()
        if self:Clip2() <= 0 then
            self:EmitSound("Weapon_Pistol.Empty")
            self:SetNextSecondaryFire(CurTime() + 0.2)
            return false
        end
        return true
    end
    function BASE:TakePrimaryAmmo(num)
        num = num or 1
        if self:Clip1() <= 0 then
            if self:Ammo1() <= 0 then return end
            local o = self:GetOwner()
            if IsValid(o) and o.RemoveAmmo then o:RemoveAmmo(num, self:GetPrimaryAmmoType()) end
            return
        end
        self:SetClip1(self:Clip1() - num)
    end
    function BASE:TakeSecondaryAmmo(num)
        num = num or 1
        if self:Clip2() <= 0 then
            if self:Ammo2() <= 0 then return end
            local o = self:GetOwner()
            if IsValid(o) and o.RemoveAmmo then o:RemoveAmmo(num, self:GetSecondaryAmmoType()) end
            return
        end
        self:SetClip2(self:Clip2() - num)
    end
    function BASE:Ammo1()
        local o = self:GetOwner()
        if IsValid(o) and o.GetAmmoCount then return o:GetAmmoCount(self:GetPrimaryAmmoType()) end
        return 0
    end
    function BASE:Ammo2()
        local o = self:GetOwner()
        if IsValid(o) and o.GetAmmoCount then return o:GetAmmoCount(self:GetSecondaryAmmoType()) end
        return 0
    end
    function BASE:DefaultReload(act)
        if __gmod_swep and __gmod_swep.DefaultReload and self._entindex then
            return __gmod_swep.DefaultReload(self._entindex, act or ACT_VM_RELOAD)
        end
        return false
    end
    function BASE:Deploy()
        local dur = playAnimEntry(self, "Draw", ACT_VM_DRAW)
        self:SetNextPrimaryFire(CurTime() + math.min(dur, 0.8))
        return true
    end
    function BASE:Holster()
        playAnimEntry(self, "Holster", ACT_VM_HOLSTER)
        return true
    end
    function BASE:PrimaryAttack()
        if not self:CanPrimaryAttack() then return end
        local rpm = (self.Primary and self.Primary.RPM) or 0
        local delay = (rpm > 0) and (60.0 / rpm) or tonumber(self.Delay) or (self.Primary and self.Primary.Delay) or 0.1
        delay = math.max(0.03, delay)
        self:SetNextPrimaryFire(CurTime() + delay)
        local dmg = (self.Bullet and type(self.Bullet.Damage) == "table" and self.Bullet.Damage[1])
                 or (self.Bullet and tonumber(self.Bullet.Damage))
                 or tonumber(self.Damage)
                 or (self.Primary and tonumber(self.Primary.Damage)) or 22
        local num = (self.Bullet and tonumber(self.Bullet.NumBullets))
                 or tonumber(self.Num)
                 or (self.Primary and tonumber(self.Primary.NumShots)) or 1
        local cone = (self.Primary and tonumber(self.Primary.Cone)) or 0.025
        self:ShootBullet(dmg, num, cone)
        self:TakePrimaryAmmo(1)
        playAnimEntry(self, "Fire", ACT_VM_PRIMARYATTACK)
        local snd = (self.Primary and self.Primary.Sound) or self.ShootSound
        if snd and snd ~= "" then self:EmitSound(snd) end
        local o = self:GetOwner()
        if IsValid(o) and o.ViewPunch then
            local rec = (self.Primary and tonumber(self.Primary.Recoil)) or 0.35
            o:ViewPunch(Angle(-rec * 0.6, math.Rand(-rec * 0.3, rec * 0.3), 0))
        end
    end
    function BASE:SecondaryAttack() end
    function BASE:Reload()
        if self:GetMaxClip1() <= 0 or self:Clip1() >= self:GetMaxClip1() then return end
        if self:Ammo1() <= 0 then return end
        if self:DefaultReload(ACT_VM_RELOAD) then
            local dur = playAnimEntry(self, self:Clip1() == 0 and "Reload_Empty" or "Reload", ACT_VM_RELOAD)
            self:SetNextPrimaryFire(CurTime() + math.max(0.6, math.min(dur, 4.0)))
        end
    end
    function BASE:Think() end
    -- Store directly in __gmod_raw_sweps for SWEP.Base inheritance (never calls C++ weapons.Register outside a plugin!)
    if __gmod_raw_sweps and not __gmod_raw_sweps[baseName] then
        __gmod_raw_sweps[baseName] = BASE
    end
    if baseclass and baseclass.Set then
        baseclass.Set(baseName, BASE)
    end
end

for _, b in ipairs({ "weapon_base", "mg_base", "tfa_gun_base", "tfa_melee_base", "arccw_base", "arc9_base", "cw_base" }) do
    registerFallbackBase(b)
end
)GMOD_LUA_EXT";

#endif // GMOD_COMPAT_LUA_EXT_H
