//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: GMod-style sandbox spawning, Undo stack, Cleanup, and Tool commands
// (Remover, Freeze/Unfreeze, Duplicate, Weld, Rope, Ignite, Explode, NoCollide,
// KeepUpright, Color, Launch) backing the client SpawnMenu.
//
//=============================================================================//

#include "cbase.h"
#include "datacache/imdlcache.h"
#include "player.h"
#include "props.h"
#include "ai_basenpc.h"
#include "beam_shared.h"
#include "explode.h"
#include "phys_controller.h"
#include "physics.h"
#include "vphysics/constraints.h"
#include "ndebugoverlay.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

extern ConVar npc_create_equipment;

namespace
{
	struct SandboxUndoEntry_t
	{
		EHANDLE hEntity;
		IPhysicsConstraint *pConstraint;
		char szLabel[64];
	};

	CUtlVector< SandboxUndoEntry_t > g_SandboxUndoStack;
	EHANDLE g_hWeldFirstEnt;
	Vector g_vecWeldFirstLocal;
	EHANDLE g_hRopeFirstEnt;
	Vector g_vecRopeFirstLocal;

	static void SandboxNotify( CBasePlayer *pPlayer, const char *pszMsg )
	{
		if ( pPlayer && pszMsg && pszMsg[0] )
			ClientPrint( pPlayer, HUD_PRINTCENTER, pszMsg );
	}

	static void PushUndoEntity( CBaseEntity *pEnt, const char *pszLabel )
	{
		if ( !pEnt )
			return;

		// Prune dead entries when stack gets large
		if ( g_SandboxUndoStack.Count() >= 256 )
			g_SandboxUndoStack.Remove( 0 );

		SandboxUndoEntry_t entry;
		entry.hEntity = pEnt;
		entry.pConstraint = NULL;
		Q_strncpy( entry.szLabel, pszLabel ? pszLabel : "Entity", sizeof( entry.szLabel ) );
		g_SandboxUndoStack.AddToTail( entry );
	}

	static void PushUndoConstraint( IPhysicsConstraint *pConstraint, CBaseEntity *pVisualEnt, const char *pszLabel )
	{
		if ( !pConstraint )
			return;

		if ( g_SandboxUndoStack.Count() >= 256 )
			g_SandboxUndoStack.Remove( 0 );

		SandboxUndoEntry_t entry;
		entry.hEntity = pVisualEnt;
		entry.pConstraint = pConstraint;
		Q_strncpy( entry.szLabel, pszLabel ? pszLabel : "Constraint", sizeof( entry.szLabel ) );
		g_SandboxUndoStack.AddToTail( entry );
	}

	static CBaseEntity *TraceAimEntity( CBasePlayer *pPlayer, trace_t *pOutTrace = NULL )
	{
		if ( !pPlayer )
			return NULL;

		Vector start = pPlayer->EyePosition();
		Vector forward;
		pPlayer->EyeVectors( &forward );

		trace_t tr;
		UTIL_TraceLine( start, start + forward * 4096.0f, MASK_SHOT_HULL, pPlayer, COLLISION_GROUP_NONE, &tr );
		if ( pOutTrace )
			*pOutTrace = tr;

		if ( tr.DidHitNonWorldEntity() && tr.m_pEnt && !tr.m_pEnt->IsPlayer() )
			return tr.m_pEnt;
		return NULL;
	}
}

//-----------------------------------------------------------------------------
// Spawn physics prop with Undo tracking
//-----------------------------------------------------------------------------
static void CC_GMod_SpawnProp( const CCommand &args )
{
	CBasePlayer *pPlayer = UTIL_GetCommandClient();
	if ( !pPlayer || args.ArgC() < 2 )
		return;

	char szModel[512];
	if ( Q_strnicmp( args[1], "models/", 7 ) == 0 )
		Q_strncpy( szModel, args[1], sizeof( szModel ) );
	else
		Q_snprintf( szModel, sizeof( szModel ), "models/%s", args[1] );
	Q_DefaultExtension( szModel, ".mdl", sizeof( szModel ) );

	Vector start = pPlayer->EyePosition();
	Vector forward;
	pPlayer->EyeVectors( &forward );

	bool bAllow = CBaseEntity::IsPrecacheAllowed();
	CBaseEntity::SetAllowPrecache( true );
	CPhysicsProp *pProp = CreatePhysicsProp( szModel, start, start + forward * 2048.0f, pPlayer, true );
	CBaseEntity::SetAllowPrecache( bAllow );

	if ( pProp )
	{
		PushUndoEntity( pProp, "Prop" );
	}
	else
	{
		SandboxNotify( pPlayer, "无法生成该道具模型" );
	}
}
static ConCommand gmod_spawn_prop( "gmod_spawn_prop", CC_GMod_SpawnProp, "Spawn a physics prop and record it for Undo." );

//-----------------------------------------------------------------------------
// Spawn NPC with Undo tracking
//-----------------------------------------------------------------------------
static void CC_GMod_SpawnNPC( const CCommand &args )
{
	CBasePlayer *pPlayer = UTIL_GetCommandClient();
	if ( !pPlayer || args.ArgC() < 2 )
		return;

	MDLCACHE_CRITICAL_SECTION();
	bool bAllow = CBaseEntity::IsPrecacheAllowed();
	CBaseEntity::SetAllowPrecache( true );

	CAI_BaseNPC *pNPC = dynamic_cast< CAI_BaseNPC * >( CreateEntityByName( args[1] ) );
	if ( !pNPC )
	{
		CBaseEntity::SetAllowPrecache( bAllow );
		SandboxNotify( pPlayer, "无法创建该 NPC" );
		return;
	}

	if ( args.ArgC() >= 3 && args[2][0] && Q_stricmp( args[2], "default" ) != 0 )
		pNPC->KeyValue( "additionalequipment", args[2] );
	else if ( npc_create_equipment.GetString()[0] )
		pNPC->KeyValue( "additionalequipment", npc_create_equipment.GetString() );

	pNPC->Precache();
	DispatchSpawn( pNPC );

	Vector forward;
	pPlayer->EyeVectors( &forward );
	trace_t tr;
	AI_TraceLine( pPlayer->EyePosition(), pPlayer->EyePosition() + forward * 4096.0f,
		MASK_NPCSOLID, pPlayer, COLLISION_GROUP_NONE, &tr );

	QAngle angFace( 0.0f, pPlayer->EyeAngles().y + 180.0f, 0.0f );
	if ( tr.fraction < 1.0f )
	{
		Vector pos = tr.endpos;
		if ( pNPC->CapabilitiesGet() & bits_CAP_MOVE_FLY )
			pos -= forward * 48.0f;
		else
			pos.z += 16.0f;

		pNPC->Teleport( &pos, &angFace, NULL );
		if ( !( pNPC->CapabilitiesGet() & bits_CAP_MOVE_FLY ) )
			UTIL_DropToFloor( pNPC, MASK_NPCSOLID );
	}
	else
	{
		Vector pos = pPlayer->EyePosition() + forward * 128.0f;
		pNPC->Teleport( &pos, &angFace, NULL );
	}

	pNPC->Activate();
	CBaseEntity::SetAllowPrecache( bAllow );
	PushUndoEntity( pNPC, args[1] );
}
static ConCommand gmod_spawn_npc( "gmod_spawn_npc", CC_GMod_SpawnNPC, "Spawn an NPC with optional weapon and record it for Undo." );

//-----------------------------------------------------------------------------
// Spawn generic entity (healthkit, battery, mine, ammo, charger, etc.)
//-----------------------------------------------------------------------------
static void CC_GMod_SpawnEnt( const CCommand &args )
{
	CBasePlayer *pPlayer = UTIL_GetCommandClient();
	if ( !pPlayer || args.ArgC() < 2 )
		return;

	MDLCACHE_CRITICAL_SECTION();
	bool bAllow = CBaseEntity::IsPrecacheAllowed();
	CBaseEntity::SetAllowPrecache( true );

	CBaseEntity *pEnt = CreateEntityByName( args[1] );
	if ( !pEnt )
	{
		CBaseEntity::SetAllowPrecache( bAllow );
		SandboxNotify( pPlayer, "无法生成该实体" );
		return;
	}

	Vector start = pPlayer->EyePosition();
	Vector forward;
	pPlayer->EyeVectors( &forward );
	trace_t tr;
	UTIL_TraceLine( start, start + forward * 2048.0f, MASK_SOLID, pPlayer, COLLISION_GROUP_NONE, &tr );

	Vector pos = tr.endpos + tr.plane.normal * 16.0f;
	QAngle ang( 0.0f, pPlayer->EyeAngles().y + 180.0f, 0.0f );
	pEnt->SetAbsOrigin( pos );
	pEnt->SetAbsAngles( ang );
	pEnt->Precache();
	DispatchSpawn( pEnt );
	pEnt->Activate();

	CBaseEntity::SetAllowPrecache( bAllow );
	PushUndoEntity( pEnt, args[1] );
}
static ConCommand gmod_spawn_ent( "gmod_spawn_ent", CC_GMod_SpawnEnt, "Spawn an HL2 entity at crosshair and record it for Undo." );

//-----------------------------------------------------------------------------
// Undo last spawned item or constraint (GMod Z key)
//-----------------------------------------------------------------------------
static void CC_GMod_Undo( void )
{
	CBasePlayer *pPlayer = UTIL_GetCommandClient();
	while ( g_SandboxUndoStack.Count() > 0 )
	{
		SandboxUndoEntry_t entry = g_SandboxUndoStack.Tail();
		g_SandboxUndoStack.Remove( g_SandboxUndoStack.Count() - 1 );

		bool bDidUndo = false;
		if ( entry.pConstraint && physenv )
		{
			physenv->DestroyConstraint( entry.pConstraint );
			bDidUndo = true;
		}
		if ( entry.hEntity.Get() != NULL )
		{
			UTIL_Remove( entry.hEntity.Get() );
			bDidUndo = true;
		}

		if ( bDidUndo )
		{
			char msg[128];
			Q_snprintf( msg, sizeof( msg ), "已撤销: %s", entry.szLabel );
			SandboxNotify( pPlayer, msg );
			return;
		}
	}

	SandboxNotify( pPlayer, "没有可撤销的对象" );
}
static ConCommand gmod_undo( "gmod_undo", CC_GMod_Undo, "Undo the last spawned prop/NPC/entity/constraint." );

//-----------------------------------------------------------------------------
// Cleanup all sandbox-spawned objects / NPCs
//-----------------------------------------------------------------------------
static void CC_GMod_Cleanup( void )
{
	CBasePlayer *pPlayer = UTIL_GetCommandClient();
	int nRemoved = 0;
	for ( int i = g_SandboxUndoStack.Count() - 1; i >= 0; --i )
	{
		SandboxUndoEntry_t &entry = g_SandboxUndoStack[i];
		if ( entry.pConstraint && physenv )
			physenv->DestroyConstraint( entry.pConstraint );
		if ( entry.hEntity.Get() != NULL )
		{
			UTIL_Remove( entry.hEntity.Get() );
			++nRemoved;
		}
	}
	g_SandboxUndoStack.RemoveAll();
	g_hWeldFirstEnt = NULL;
	g_hRopeFirstEnt = NULL;

	char msg[128];
	Q_snprintf( msg, sizeof( msg ), "已清理 %d 个生成物体", nRemoved );
	SandboxNotify( pPlayer, msg );
}
static ConCommand gmod_cleanup( "gmod_cleanup", CC_GMod_Cleanup, "Remove all sandbox-spawned props, NPCs, entities, and constraints." );

static void CC_GMod_CleanupNPCs( void )
{
	CBasePlayer *pPlayer = UTIL_GetCommandClient();
	int nRemoved = 0;
	CBaseEntity *pEnt = NULL;
	while ( ( pEnt = gEntList.NextEnt( pEnt ) ) != NULL )
	{
		if ( pEnt->IsNPC() )
		{
			UTIL_Remove( pEnt );
			++nRemoved;
		}
	}
	char msg[128];
	Q_snprintf( msg, sizeof( msg ), "已清理 %d 个 NPC", nRemoved );
	SandboxNotify( pPlayer, msg );
}
static ConCommand gmod_cleanup_npcs( "gmod_cleanup_npcs", CC_GMod_CleanupNPCs, "Remove all NPCs in the map." );

//-----------------------------------------------------------------------------
// Remover tool (delete aimed entity)
//-----------------------------------------------------------------------------
static void CC_GMod_Remove( void )
{
	CBasePlayer *pPlayer = UTIL_GetCommandClient();
	CBaseEntity *pEnt = TraceAimEntity( pPlayer );
	if ( !pEnt )
	{
		SandboxNotify( pPlayer, "请先准星对准物体" );
		return;
	}
	if ( FClassnameIs( pEnt, "worldspawn" ) || FClassnameIs( pEnt, "func_brush" ) )
	{
		SandboxNotify( pPlayer, "无法删除地图世界结构" );
		return;
	}
	UTIL_Remove( pEnt );
	SandboxNotify( pPlayer, "已删除目标" );
}
static ConCommand gmod_remove( "gmod_remove", CC_GMod_Remove, "Remove the entity under the crosshair." );

//-----------------------------------------------------------------------------
// Freeze / Unfreeze tool & Unfreeze All
//-----------------------------------------------------------------------------
static void CC_GMod_ToolFreeze( void )
{
	CBasePlayer *pPlayer = UTIL_GetCommandClient();
	CBaseEntity *pEnt = TraceAimEntity( pPlayer );
	if ( !pEnt )
	{
		SandboxNotify( pPlayer, "请先准星对准物理物体" );
		return;
	}

	IPhysicsObject *pList[VPHYSICS_MAX_OBJECT_LIST_COUNT];
	int count = pEnt->VPhysicsGetObjectList( pList, ARRAYSIZE( pList ) );
	if ( count <= 0 || !pList[0] )
	{
		SandboxNotify( pPlayer, "目标没有物理刚体" );
		return;
	}

	bool bShouldFreeze = pList[0]->IsMoveable();
	for ( int i = 0; i < count; ++i )
	{
		if ( !pList[i] ) continue;
		if ( bShouldFreeze )
		{
			Vector z = vec3_origin;
			pList[i]->SetVelocity( &z, &z );
			pList[i]->EnableMotion( false );
			pList[i]->Sleep();
		}
		else
		{
			pList[i]->EnableMotion( true );
			pList[i]->Wake();
		}
	}
	SandboxNotify( pPlayer, bShouldFreeze ? "已冻结目标" : "已解冻目标" );
}
static ConCommand gmod_tool_freeze( "gmod_tool_freeze", CC_GMod_ToolFreeze, "Toggle freeze on the physics object under crosshair." );

static void CC_GMod_UnfreezeAll( void )
{
	CBasePlayer *pPlayer = UTIL_GetCommandClient();
	int nCount = 0;
	CBaseEntity *pEnt = NULL;
	while ( ( pEnt = gEntList.NextEnt( pEnt ) ) != NULL )
	{
		if ( pEnt->GetMoveType() != MOVETYPE_VPHYSICS )
			continue;
		if ( !FClassnameIs( pEnt, "prop_physics" ) &&
			 !FClassnameIs( pEnt, "prop_physics_multiplayer" ) &&
			 !FClassnameIs( pEnt, "prop_ragdoll" ) )
			continue;

		IPhysicsObject *pList[VPHYSICS_MAX_OBJECT_LIST_COUNT];
		int count = pEnt->VPhysicsGetObjectList( pList, ARRAYSIZE( pList ) );
		bool bUnfroze = false;
		for ( int i = 0; i < count; ++i )
		{
			if ( pList[i] && !pList[i]->IsMoveable() )
			{
				pList[i]->EnableMotion( true );
				pList[i]->Wake();
				bUnfroze = true;
			}
		}
		if ( bUnfroze ) ++nCount;
	}
	char msg[128];
	Q_snprintf( msg, sizeof( msg ), "已解冻 %d 个物体", nCount );
	SandboxNotify( pPlayer, msg );
}
static ConCommand gmod_unfreeze_all( "gmod_unfreeze_all", CC_GMod_UnfreezeAll, "Unfreeze all physics props and ragdolls." );

//-----------------------------------------------------------------------------
// Duplicate tool (clone aimed prop/NPC)
//-----------------------------------------------------------------------------
static void CC_GMod_ToolDuplicate( void )
{
	CBasePlayer *pPlayer = UTIL_GetCommandClient();
	trace_t tr;
	CBaseEntity *pEnt = TraceAimEntity( pPlayer, &tr );
	if ( !pEnt )
	{
		SandboxNotify( pPlayer, "请先准星对准要复制的物体" );
		return;
	}

	const char *pszModel = STRING( pEnt->GetModelName() );
	if ( !pszModel || !pszModel[0] )
		return;

	bool bAllow = CBaseEntity::IsPrecacheAllowed();
	CBaseEntity::SetAllowPrecache( true );

	if ( pEnt->IsNPC() )
	{
		CAI_BaseNPC *pClone = dynamic_cast< CAI_BaseNPC * >( CreateEntityByName( pEnt->GetClassname() ) );
		if ( pClone )
		{
			pClone->Precache();
			DispatchSpawn( pClone );
			Vector pos = pEnt->GetAbsOrigin() + Vector( 40.0f, 0.0f, 8.0f );
			QAngle ang = pEnt->GetAbsAngles();
			pClone->Teleport( &pos, &ang, NULL );
			pClone->Activate();
			PushUndoEntity( pClone, "Dupe NPC" );
			SandboxNotify( pPlayer, "已复制 NPC" );
		}
	}
	else
	{
		Vector start = pPlayer->EyePosition();
		Vector forward;
		pPlayer->EyeVectors( &forward );
		CPhysicsProp *pProp = CreatePhysicsProp( pszModel, start, start + forward * 2048.0f, pPlayer, true );
		if ( pProp )
		{
			pProp->SetRenderColor( pEnt->GetRenderColor().r, pEnt->GetRenderColor().g, pEnt->GetRenderColor().b, pEnt->GetRenderColor().a );
			PushUndoEntity( pProp, "Dupe Prop" );
			SandboxNotify( pPlayer, "已复制道具" );
		}
	}

	CBaseEntity::SetAllowPrecache( bAllow );
}
static ConCommand gmod_tool_duplicate( "gmod_tool_duplicate", CC_GMod_ToolDuplicate, "Duplicate the prop or NPC under crosshair." );

//-----------------------------------------------------------------------------
// Ignite / Explode / NoCollide / KeepUpright / Color / Launch tools
//-----------------------------------------------------------------------------
static void CC_GMod_ToolIgnite( void )
{
	CBasePlayer *pPlayer = UTIL_GetCommandClient();
	CBaseEntity *pEnt = TraceAimEntity( pPlayer );
	CBaseAnimating *pAnim = pEnt ? pEnt->GetBaseAnimating() : NULL;
	if ( !pAnim )
	{
		SandboxNotify( pPlayer, "请先准星对准可点燃物体" );
		return;
	}
	pAnim->Ignite( 20.0f );
	SandboxNotify( pPlayer, "已点燃目标" );
}
static ConCommand gmod_tool_ignite( "gmod_tool_ignite", CC_GMod_ToolIgnite, "Ignite the entity under crosshair." );

static void CC_GMod_ToolExplode( void )
{
	CBasePlayer *pPlayer = UTIL_GetCommandClient();
	trace_t tr;
	TraceAimEntity( pPlayer, &tr );
	if ( !pPlayer )
		return;
	ExplosionCreate( tr.endpos + tr.plane.normal * 8.0f, vec3_angle, pPlayer, 150, 220, true );
	SandboxNotify( pPlayer, "引爆!" );
}
static ConCommand gmod_tool_explode( "gmod_tool_explode", CC_GMod_ToolExplode, "Create an explosion at the crosshair." );

static void CC_GMod_ToolNoCollide( void )
{
	CBasePlayer *pPlayer = UTIL_GetCommandClient();
	CBaseEntity *pEnt = TraceAimEntity( pPlayer );
	if ( !pEnt )
	{
		SandboxNotify( pPlayer, "请先准星对准物体" );
		return;
	}
	if ( pEnt->GetCollisionGroup() == COLLISION_GROUP_DEBRIS )
	{
		pEnt->SetCollisionGroup( COLLISION_GROUP_NONE );
		SandboxNotify( pPlayer, "已恢复碰撞" );
	}
	else
	{
		pEnt->SetCollisionGroup( COLLISION_GROUP_DEBRIS );
		SandboxNotify( pPlayer, "已开启无碰撞 (NoCollide)" );
	}
}
static ConCommand gmod_tool_nocollide( "gmod_tool_nocollide", CC_GMod_ToolNoCollide, "Toggle NoCollide on entity under crosshair." );

static void CC_GMod_ToolUpright( void )
{
	CBasePlayer *pPlayer = UTIL_GetCommandClient();
	CBaseEntity *pEnt = TraceAimEntity( pPlayer );
	if ( !pEnt || !pEnt->VPhysicsGetObject() )
	{
		SandboxNotify( pPlayer, "请先准星对准物理物体" );
		return;
	}
	CBaseEntity *pCtrl = CreateKeepUpright( pEnt->GetAbsOrigin(), vec3_angle, pEnt, 90.0f, true );
	if ( pCtrl )
	{
		PushUndoEntity( pCtrl, "KeepUpright" );
		SandboxNotify( pPlayer, "已开启保持直立" );
	}
}
static ConCommand gmod_tool_upright( "gmod_tool_upright", CC_GMod_ToolUpright, "Keep aimed physics object upright." );

static void CC_GMod_ToolColor( const CCommand &args )
{
	CBasePlayer *pPlayer = UTIL_GetCommandClient();
	CBaseEntity *pEnt = TraceAimEntity( pPlayer );
	if ( !pEnt )
	{
		SandboxNotify( pPlayer, "请先准星对准物体" );
		return;
	}

	if ( args.ArgC() >= 4 )
	{
		int r = clamp( atoi( args[1] ), 0, 255 );
		int g = clamp( atoi( args[2] ), 0, 255 );
		int b = clamp( atoi( args[3] ), 0, 255 );
		int a = ( args.ArgC() >= 5 ) ? clamp( atoi( args[4] ), 0, 255 ) : 255;
		pEnt->SetRenderMode( a < 255 ? kRenderTransColor : kRenderNormal );
		pEnt->SetRenderColor( r, g, b, a );
		SandboxNotify( pPlayer, "已更新物体颜色" );
	}
	else
	{
		pEnt->SetRenderMode( kRenderNormal );
		pEnt->SetRenderColor( random->RandomInt( 40, 255 ), random->RandomInt( 40, 255 ), random->RandomInt( 40, 255 ), 255 );
		SandboxNotify( pPlayer, "已随机染色" );
	}
}
static ConCommand gmod_tool_color( "gmod_tool_color", CC_GMod_ToolColor, "Color entity under crosshair (random or r g b [a])." );

static void CC_GMod_ToolLaunch( void )
{
	CBasePlayer *pPlayer = UTIL_GetCommandClient();
	CBaseEntity *pEnt = TraceAimEntity( pPlayer );
	if ( !pEnt || !pEnt->VPhysicsGetObject() )
	{
		SandboxNotify( pPlayer, "请先准星对准物理物体" );
		return;
	}
	Vector forward;
	pPlayer->EyeVectors( &forward );
	IPhysicsObject *pPhys = pEnt->VPhysicsGetObject();
	pPhys->EnableMotion( true );
	pPhys->Wake();
	Vector vel = forward * 1600.0f + Vector( 0, 0, 250.0f );
	pPhys->AddVelocity( &vel, NULL );
	SandboxNotify( pPlayer, "已发射物体!" );
}
static ConCommand gmod_tool_launch( "gmod_tool_launch", CC_GMod_ToolLaunch, "Apply a strong forward impulse to aimed physics object." );

//-----------------------------------------------------------------------------
// Two-step Weld tool (click once on A, once on B -> fixed constraint)
//-----------------------------------------------------------------------------
static void CC_GMod_ToolWeld( void )
{
	CBasePlayer *pPlayer = UTIL_GetCommandClient();
	trace_t tr;
	CBaseEntity *pEnt = TraceAimEntity( pPlayer, &tr );
	if ( !pEnt || !pEnt->VPhysicsGetObject() )
	{
		g_hWeldFirstEnt = NULL;
		SandboxNotify( pPlayer, "焊接：请对准带物理刚体的物体" );
		return;
	}

	CBaseEntity *pFirst = g_hWeldFirstEnt.Get();
	if ( !pFirst || pFirst == pEnt || !pFirst->VPhysicsGetObject() )
	{
		g_hWeldFirstEnt = pEnt;
		SandboxNotify( pPlayer, "焊接：已选物体 A，请对准物体 B 再点一次焊接" );
		return;
	}

	constraint_fixedparams_t fixed;
	fixed.Defaults();
	fixed.InitWithCurrentObjectState( pFirst->VPhysicsGetObject(), pEnt->VPhysicsGetObject() );
	IPhysicsConstraint *pConstraint = physenv->CreateFixedConstraint( pFirst->VPhysicsGetObject(), pEnt->VPhysicsGetObject(), NULL, fixed );
	g_hWeldFirstEnt = NULL;

	if ( pConstraint )
	{
		PushUndoConstraint( pConstraint, NULL, "Weld" );
		SandboxNotify( pPlayer, "焊接成功!" );
	}
	else
	{
		SandboxNotify( pPlayer, "焊接失败" );
	}
}
static ConCommand gmod_tool_weld( "gmod_tool_weld", CC_GMod_ToolWeld, "Weld two physics objects together (call twice on A then B)." );

//-----------------------------------------------------------------------------
// Two-step Rope tool (click once on A, once on B -> length constraint + rope visual)
//-----------------------------------------------------------------------------
static void CC_GMod_ToolRope( void )
{
	CBasePlayer *pPlayer = UTIL_GetCommandClient();
	trace_t tr;
	CBaseEntity *pEnt = TraceAimEntity( pPlayer, &tr );
	if ( !pEnt || !pEnt->VPhysicsGetObject() )
	{
		g_hRopeFirstEnt = NULL;
		SandboxNotify( pPlayer, "绳索：请对准带物理刚体的物体" );
		return;
	}

	CBaseEntity *pFirst = g_hRopeFirstEnt.Get();
	if ( !pFirst || pFirst == pEnt || !pFirst->VPhysicsGetObject() )
	{
		g_hRopeFirstEnt = pEnt;
		pEnt->VPhysicsGetObject()->WorldToLocal( &g_vecRopeFirstLocal, tr.endpos );
		SandboxNotify( pPlayer, "绳索：已选点 A，请对准物体 B 再点一次连接" );
		return;
	}

	Vector localB;
	pEnt->VPhysicsGetObject()->WorldToLocal( &localB, tr.endpos );
	Vector worldA;
	pFirst->VPhysicsGetObject()->LocalToWorld( &worldA, g_vecRopeFirstLocal );

	constraint_lengthparams_t length;
	length.Defaults();
	length.InitWorldspace( pFirst->VPhysicsGetObject(), pEnt->VPhysicsGetObject(), worldA, tr.endpos );
	length.minLength = 0.0f;
	IPhysicsConstraint *pConstraint = physenv->CreateLengthConstraint( pFirst->VPhysicsGetObject(), pEnt->VPhysicsGetObject(), NULL, length );

	CBeam *pBeam = NULL;
	if ( pConstraint )
	{
		pBeam = CBeam::BeamCreate( "cable/cable.vmt", 2.0f );
		if ( pBeam )
		{
			pBeam->EntsInit( pFirst, pEnt );
			pBeam->SetColor( 220, 220, 220 );
			pBeam->SetBrightness( 255 );
		}
		PushUndoConstraint( pConstraint, pBeam, "Rope" );
		SandboxNotify( pPlayer, "绳索连接成功!" );
	}
	else
	{
		SandboxNotify( pPlayer, "绳索连接失败" );
	}
	g_hRopeFirstEnt = NULL;
}
static ConCommand gmod_tool_rope( "gmod_tool_rope", CC_GMod_ToolRope, "Connect two physics objects with a rope (call twice on A then B)." );
