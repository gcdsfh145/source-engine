//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: Server-side GMod Sandbox Contraption & Tool Gun backend API.
//
//=============================================================================//
#ifndef SANDBOX_TOOLS_H
#define SANDBOX_TOOLS_H

#ifdef _WIN32
#pragma once
#endif

class CBaseEntity;
class CBasePlayer;
class IPhysicsConstraint;
struct CGameTrace;
typedef CGameTrace trace_t;

// Execute a Tool Gun mode (primary or secondary) at the given player trace
void Sandbox_ExecuteToolMode( CBasePlayer *pPlayer, const char *pszMode, bool bSecondary, const trace_t &tr );

// Reload action for Tool Gun (clear constraints on aimed prop, or Undo)
void Sandbox_ToolReload( CBasePlayer *pPlayer, const trace_t &tr );

// Undo stack helpers (shared with Lua undo.* & constraint.* APIs)
void Sandbox_PushUndoEntity( CBaseEntity *pEnt, const char *pszLabel );
void Sandbox_PushUndoConstraint( IPhysicsConstraint *pConstraint, CBaseEntity *pVisualEnt, const char *pszLabel );

// Constraint creation helpers (shared with Lua constraint.* API)
IPhysicsConstraint *Sandbox_CreateWeld( CBaseEntity *pEntA, CBaseEntity *pEntB );
IPhysicsConstraint *Sandbox_CreateRope( CBaseEntity *pEntA, CBaseEntity *pEntB, const Vector &worldA, const Vector &worldB );
IPhysicsConstraint *Sandbox_CreateAxis( CBaseEntity *pEntA, CBaseEntity *pEntB, const Vector &worldPos, const Vector &worldAxis );
IPhysicsConstraint *Sandbox_CreateElastic( CBaseEntity *pEntA, CBaseEntity *pEntB, const Vector &worldA, const Vector &worldB, float flConstant, float flDamping );

#endif // SANDBOX_TOOLS_H
