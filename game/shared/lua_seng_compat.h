//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: hlsbpp(/gmod)-style globals and class bindings layered on top of
// the CLuaPluginManager runtime. Provides include/includeC/type/print, the
// _R/_E/_GAMEMODE bookkeeping globals, named utility tables (UTIL, engine,
// filesystem, cvar, gEntList, gpGlobals, physenv, random, mathlib), the _E
// enum libraries, and CBaseHandle-backed entity/player/weapon class tables.
//
// This is an independent implementation; it aims to match the historical
// hlsbpp Lua API surface without copying its code.
//
//=============================================================================

#ifndef LUA_SEng_COMPAT_H
#define LUA_SEng_COMPAT_H
#ifdef _WIN32
#pragma once
#endif

struct lua_State;

// Installs all hlsbpp-style bindings into the given plugin-manager Lua state.
// Must be called from the game DLL (client or server) with full game types
// available; guarded by CLIENT_DLL where APIs differ.
void InstallLuaSEngCompat( lua_State *state );

// Pushes the entity (as hlsbpp-style userdata) at entityIndex onto the Lua
// stack; used by the game DLL for scripted weapon/entity `self` invocation.
void SEng_PushEntityByIndex( lua_State *state, int entityIndex, void *ctx );

// Non-throwing check: returns CBaseEntity* if stack slot holds a CBaseEntity userdata.
class CBaseEntity;
CBaseEntity *SEng_TryGetEntityUserdata( lua_State *L, int idx );

#endif // LUA_SEng_COMPAT_H