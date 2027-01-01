//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: Full GMod-style Sandbox Contraption & Tool Gun backend:
//   - Prop/NPC/Entity spawning with 256-step Undo & Cleanup
//   - Contraption entities: Thruster, Balloon, Motorized Wheel, Dynamite
//   - Constraints: Weld, Rope, Axis (Hinge), Elastic (Spring), Clear Constraints
//   - Utility tools: Remover, Freeze/Unfreeze, Duplicate, Color, Material,
//     NoCollide, KeepUpright, Ignite, Explode, Launch
//   - Unified dispatcher backing weapon_toolgun and Lua sandbox/constraint/undo APIs
//
//=============================================================================//

#include "cbase.h"
#include "sandbox_tools.h"
#include "datacache/imdlcache.h"
#include "player.h"
#include "props.h"
#include "ai_basenpc.h"
#include "beam_shared.h"
#include "explode.h"
#include "phys_controller.h"
#include "physics.h"
#include "vphysics/constraints.h"
#include "IEffects.h"
#include "ndebugoverlay.h"
#include "filesystem.h"
#include "KeyValues.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

extern ConVar npc_create_equipment;

ConVar gmod_thruster_force( "gmod_thruster_force", "2400", FCVAR_ARCHIVE, "Thruster push force magnitude." );
ConVar gmod_balloon_force( "gmod_balloon_force", "720", FCVAR_ARCHIVE, "Balloon upward buoyancy lift force." );
ConVar gmod_wheel_torque( "gmod_wheel_torque", "1800", FCVAR_ARCHIVE, "Motorized wheel spin torque." );

namespace
{
	enum SandboxConstraintType_t
	{
		SCONST_NONE = 0,
		SCONST_WELD,
		SCONST_ROPE,
		SCONST_AXIS,
		SCONST_ELASTIC,
		SCONST_WHEEL_HINGE,
	};

	struct SandboxUndoEntry_t
	{
		EHANDLE hEntity;
		EHANDLE hOwnerA;
		EHANDLE hOwnerB;
		IPhysicsConstraint *pConstraint;
		IPhysicsSpring *pSpring;
		int    nConstraintType;
		Vector vecLocalPosA;
		Vector vecLocalPosB;
		Vector vecLocalAxisA;
		float  flParam1;
		float  flParam2;
		char   szLabel[64];
	};

	// Blueprint data structures for Contraption Duplicator (.dupe KeyValues)
	struct DupeEntity_t
	{
		char   szClass[64];
		char   szModel[256];
		Vector relPos;
		QAngle relAng;
		int    r, g, b, a;
		int    renderMode;
		int    renderFX;
		int    collisionGroup;
		bool   bFrozen;
		Vector localAxle; // for sandbox_wheel
	};

	struct DupeConstraint_t
	{
		int    nType;
		int    idxA;
		int    idxB;
		Vector localPosA;
		Vector localPosB;
		Vector localAxisA;
		float  flParam1;
		float  flParam2;
	};

	struct DupeBlueprint_t
	{
		CUtlVector< DupeEntity_t >     entities;
		CUtlVector< DupeConstraint_t > constraints;
		void Clear() { entities.RemoveAll(); constraints.RemoveAll(); }
		bool IsValid() const { return entities.Count() > 0; }
	};

	DupeBlueprint_t g_ClipboardDupe;

	CUtlVector< SandboxUndoEntry_t > g_SandboxUndoStack;

	// Two-step tool pending selections
	EHANDLE g_hWeldFirstEnt;
	EHANDLE g_hRopeFirstEnt;
	Vector  g_vecRopeFirstLocal;
	EHANDLE g_hAxisFirstEnt;
	Vector  g_vecAxisFirstWorld;
	Vector  g_vecAxisFirstNormal;
	EHANDLE g_hElasticFirstEnt;
	Vector  g_vecElasticFirstLocal;

	// Global live states for contraptions
	bool g_bThrustersActive = true;
	int  g_nWheelsDriveDir  = 0; // 0=coast, 1=forward, -1=reverse

	static void SandboxNotify( CBasePlayer *pPlayer, const char *pszMsg )
	{
		if ( pPlayer && pszMsg && pszMsg[0] )
			ClientPrint( pPlayer, HUD_PRINTCENTER, pszMsg );
	}

	static IPhysicsObject *GetPhysicsOrWorld( CBaseEntity *pEnt )
	{
		if ( pEnt && pEnt->VPhysicsGetObject() )
			return pEnt->VPhysicsGetObject();
		return g_PhysWorldObject;
	}

	static void PushUndoRecord( CBaseEntity *pEnt, IPhysicsConstraint *pConstraint, IPhysicsSpring *pSpring,
		CBaseEntity *pOwnerA, CBaseEntity *pOwnerB, const char *pszLabel,
		int nConstraintType = SCONST_NONE,
		const Vector *pLocalPosA = NULL, const Vector *pLocalPosB = NULL, const Vector *pLocalAxisA = NULL,
		float flParam1 = 0.0f, float flParam2 = 0.0f )
	{
		if ( !pEnt && !pConstraint && !pSpring )
			return;

		if ( g_SandboxUndoStack.Count() >= 256 )
			g_SandboxUndoStack.Remove( 0 );

		SandboxUndoEntry_t entry;
		entry.hEntity = pEnt;
		entry.hOwnerA = pOwnerA;
		entry.hOwnerB = pOwnerB;
		entry.pConstraint = pConstraint;
		entry.pSpring = pSpring;
		entry.nConstraintType = nConstraintType;
		entry.vecLocalPosA = pLocalPosA ? *pLocalPosA : vec3_origin;
		entry.vecLocalPosB = pLocalPosB ? *pLocalPosB : vec3_origin;
		entry.vecLocalAxisA = pLocalAxisA ? *pLocalAxisA : Vector( 0, 0, 1 );
		entry.flParam1 = flParam1;
		entry.flParam2 = flParam2;
		Q_strncpy( entry.szLabel, pszLabel ? pszLabel : "Object", sizeof( entry.szLabel ) );
		g_SandboxUndoStack.AddToTail( entry );
	}

	static void DestroyUndoEntry( SandboxUndoEntry_t &entry )
	{
		if ( entry.pConstraint && physenv )
		{
			physenv->DestroyConstraint( entry.pConstraint );
			entry.pConstraint = NULL;
		}
		if ( entry.pSpring && physenv )
		{
			physenv->DestroySpring( entry.pSpring );
			entry.pSpring = NULL;
		}
		if ( entry.hEntity.Get() != NULL )
		{
			UTIL_Remove( entry.hEntity.Get() );
			entry.hEntity = NULL;
		}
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

	static void SafePrecacheAndSetModel( CBaseAnimating *pEnt, const char *pszPrimary, const char *pszFallback )
	{
		bool bAllow = CBaseEntity::IsPrecacheAllowed();
		CBaseEntity::SetAllowPrecache( true );
		int idx = CBaseEntity::PrecacheModel( pszPrimary );
		if ( idx >= 0 )
		{
			pEnt->SetModel( pszPrimary );
		}
		else if ( pszFallback )
		{
			CBaseEntity::PrecacheModel( pszFallback );
			pEnt->SetModel( pszFallback );
		}
		CBaseEntity::SetAllowPrecache( bAllow );
	}
}

//=============================================================================
// Contraption Entity 1: CSandboxThruster (live rocket/jet thruster)
//=============================================================================
class CSandboxThruster : public CBaseAnimating
{
	DECLARE_CLASS( CSandboxThruster, CBaseAnimating );
public:
	EHANDLE m_hTarget;
	float   m_flForce;
	float   m_flNextEffectTime;

	void Spawn()
	{
		SafePrecacheAndSetModel( this, "models/props_c17/lampShade001a.mdl", "models/props_junk/propane_tank001a.mdl" );
		SetSolid( SOLID_VPHYSICS );
		SetMoveType( MOVETYPE_VPHYSICS );
		SetRenderColor( 80, 190, 255, 255 );
		m_flForce = gmod_thruster_force.GetFloat();
		m_flNextEffectTime = 0.0f;

		VPhysicsInitNormal( SOLID_VPHYSICS, 0, false );
		if ( VPhysicsGetObject() )
		{
			VPhysicsGetObject()->SetMass( 15.0f );
			VPhysicsGetObject()->Wake();
		}

		SetThink( &CSandboxThruster::ThrusterThink );
		SetNextThink( gpGlobals->curtime + 0.05f );
	}

	void ThrusterThink()
	{
		if ( g_bThrustersActive )
		{
			Vector vForward;
			AngleVectors( GetAbsAngles(), &vForward );
			// Nozzle faces +vForward (outward from surface), so thrust pushes INTO the attached object (-vForward)
			Vector vThrustDir = -vForward;
			float flForce = MAX( gmod_thruster_force.GetFloat(), 100.0f );

			IPhysicsObject *pPhys = VPhysicsGetObject();
			if ( pPhys && pPhys->IsMoveable() )
			{
				pPhys->Wake();
				pPhys->ApplyForceCenter( vThrustDir * flForce * 0.65f );
			}

			CBaseEntity *pTarget = m_hTarget.Get();
			if ( pTarget && pTarget->VPhysicsGetObject() && pTarget->VPhysicsGetObject()->IsMoveable() )
			{
				IPhysicsObject *pTPhys = pTarget->VPhysicsGetObject();
				pTPhys->Wake();
				pTPhys->ApplyForceOffset( vThrustDir * flForce, GetAbsOrigin() );
			}

			if ( gpGlobals->curtime >= m_flNextEffectTime )
			{
				m_flNextEffectTime = gpGlobals->curtime + 0.12f;
				if ( g_pEffects )
				{
					g_pEffects->Sparks( GetAbsOrigin() + vForward * 10.0f, 1, 1, &vForward );
				}
			}
		}

		SetNextThink( gpGlobals->curtime + 0.05f );
	}
};
LINK_ENTITY_TO_CLASS( sandbox_thruster, CSandboxThruster );

//=============================================================================
// Contraption Entity 2: CSandboxBalloon (buoyant poppable balloon)
//=============================================================================
class CSandboxBalloon : public CBaseAnimating
{
	DECLARE_CLASS( CSandboxBalloon, CBaseAnimating );
public:
	float m_flLift;
	bool  m_bPopped;

	void Spawn()
	{
		SafePrecacheAndSetModel( this, "models/props_junk/watermelon01.mdl", "models/Combine_Helicopter/helicopter_bomb01.mdl" );
		SetSolid( SOLID_VPHYSICS );
		SetMoveType( MOVETYPE_VPHYSICS );
		m_takedamage = DAMAGE_YES;
		m_iHealth = 5;
		m_flLift = gmod_balloon_force.GetFloat();
		m_bPopped = false;

		static const int s_Colors[][3] = {
			{ 255,  70,  70 },
			{  70, 210, 255 },
			{ 255, 220,  60 },
			{ 110, 255, 110 },
			{ 255, 110, 230 },
			{ 255, 150,  50 },
		};
		int c = random->RandomInt( 0, ARRAYSIZE( s_Colors ) - 1 );
		SetRenderColor( s_Colors[c][0], s_Colors[c][1], s_Colors[c][2], 255 );

		VPhysicsInitNormal( SOLID_VPHYSICS, 0, false );
		if ( VPhysicsGetObject() )
		{
			VPhysicsGetObject()->SetMass( 6.0f );
			VPhysicsGetObject()->EnableGravity( false );
			VPhysicsGetObject()->Wake();
		}

		SetThink( &CSandboxBalloon::BalloonThink );
		SetNextThink( gpGlobals->curtime + 0.05f );
	}

	void BalloonThink()
	{
		IPhysicsObject *pPhys = VPhysicsGetObject();
		if ( pPhys && pPhys->IsMoveable() )
		{
			pPhys->Wake();
			float lift = MAX( gmod_balloon_force.GetFloat(), 100.0f );
			pPhys->ApplyForceCenter( Vector( 0.0f, 0.0f, lift ) );
		}
		SetNextThink( gpGlobals->curtime + 0.05f );
	}

	int OnTakeDamage( const CTakeDamageInfo &info )
	{
		Pop();
		return 1;
	}

	void Pop()
	{
		if ( m_bPopped )
			return;
		m_bPopped = true;
		m_takedamage = DAMAGE_NO;

		if ( g_pEffects )
		{
			Vector up( 0, 0, 1 );
			g_pEffects->Sparks( GetAbsOrigin(), 2, 2, &up );
		}
		EmitSound( "Weapon_Bugbait.Splat" );
		UTIL_Remove( this );
	}
};
LINK_ENTITY_TO_CLASS( sandbox_balloon, CSandboxBalloon );

//=============================================================================
// Contraption Entity 3: CSandboxWheel (motorized hinge-mounted wheel)
//=============================================================================
class CSandboxWheel : public CBaseAnimating
{
	DECLARE_CLASS( CSandboxWheel, CBaseAnimating );
public:
	Vector m_vecLocalAxle;

	void Spawn()
	{
		SafePrecacheAndSetModel( this, "models/props_vehicles/carparts_wheel01a.mdl", "models/props_wasteland/wheel01.mdl" );
		SetSolid( SOLID_VPHYSICS );
		SetMoveType( MOVETYPE_VPHYSICS );
		m_vecLocalAxle.Init( 0.0f, 1.0f, 0.0f );

		VPhysicsInitNormal( SOLID_VPHYSICS, 0, false );
		if ( VPhysicsGetObject() )
		{
			VPhysicsGetObject()->SetMass( 30.0f );
			VPhysicsGetObject()->Wake();
		}

		SetThink( &CSandboxWheel::WheelThink );
		SetNextThink( gpGlobals->curtime + 0.05f );
	}

	void WheelThink()
	{
		if ( g_nWheelsDriveDir != 0 )
		{
			IPhysicsObject *pPhys = VPhysicsGetObject();
			if ( pPhys && pPhys->IsMoveable() )
			{
				pPhys->Wake();
				Vector worldAxle;
				pPhys->LocalToWorldVector( &worldAxle, m_vecLocalAxle );
				VectorNormalize( worldAxle );
				float torque = MAX( gmod_wheel_torque.GetFloat(), 200.0f ) * (float)g_nWheelsDriveDir;
				Vector angImpulse = worldAxle * torque;
				pPhys->ApplyTorqueCenter( angImpulse );
			}
		}
		SetNextThink( gpGlobals->curtime + 0.05f );
	}
};
LINK_ENTITY_TO_CLASS( sandbox_wheel, CSandboxWheel );

//=============================================================================
// Contraption Entity 4: CSandboxDynamite (sticky remote explosive)
//=============================================================================
class CSandboxDynamite : public CBaseAnimating
{
	DECLARE_CLASS( CSandboxDynamite, CBaseAnimating );
public:
	EHANDLE m_hOwnerPlayer;
	bool    m_bDetonated;

	void Spawn()
	{
		SafePrecacheAndSetModel( this, "models/weapons/w_slam.mdl", "models/props_junk/PopCan01a.mdl" );
		SetSolid( SOLID_VPHYSICS );
		SetMoveType( MOVETYPE_VPHYSICS );
		SetRenderColor( 255, 65, 65, 255 );
		m_takedamage = DAMAGE_YES;
		m_iHealth = 10;
		m_bDetonated = false;

		VPhysicsInitNormal( SOLID_VPHYSICS, 0, false );
		if ( VPhysicsGetObject() )
		{
			VPhysicsGetObject()->SetMass( 5.0f );
		}
	}

	int OnTakeDamage( const CTakeDamageInfo &info )
	{
		Detonate();
		return 1;
	}

	void Detonate()
	{
		if ( m_bDetonated )
			return;
		m_bDetonated = true;
		m_takedamage = DAMAGE_NO;

		Vector pos = GetAbsOrigin();
		CBaseEntity *pOwner = m_hOwnerPlayer.Get();
		UTIL_Remove( this );
		ExplosionCreate( pos, vec3_angle, pOwner, 180, 260, true );
	}
};
LINK_ENTITY_TO_CLASS( sandbox_dynamite, CSandboxDynamite );

//=============================================================================
// Public C++ Undo & Constraint helpers (used by Tool Gun + Lua runtime)
//=============================================================================
void Sandbox_PushUndoEntity( CBaseEntity *pEnt, const char *pszLabel )
{
	PushUndoRecord( pEnt, NULL, NULL, pEnt, NULL, pszLabel );
}

void Sandbox_PushUndoConstraint( IPhysicsConstraint *pConstraint, CBaseEntity *pVisualEnt, const char *pszLabel )
{
	PushUndoRecord( pVisualEnt, pConstraint, NULL, NULL, NULL, pszLabel );
}

IPhysicsConstraint *Sandbox_CreateWeld( CBaseEntity *pEntA, CBaseEntity *pEntB )
{
	if ( !physenv || !pEntA || !pEntA->VPhysicsGetObject() )
		return NULL;
	IPhysicsObject *pPhysA = pEntA->VPhysicsGetObject();
	IPhysicsObject *pPhysB = GetPhysicsOrWorld( pEntB );
	if ( !pPhysB || pPhysA == pPhysB )
		return NULL;

	constraint_fixedparams_t fixed;
	fixed.Defaults();
	fixed.InitWithCurrentObjectState( pPhysA, pPhysB );
	IPhysicsConstraint *pConstraint = physenv->CreateFixedConstraint( pPhysA, pPhysB, NULL, fixed );
	if ( pConstraint )
	{
		PushUndoRecord( NULL, pConstraint, NULL, pEntA, pEntB, "Weld", SCONST_WELD );
	}
	return pConstraint;
}

IPhysicsConstraint *Sandbox_CreateRope( CBaseEntity *pEntA, CBaseEntity *pEntB, const Vector &worldA, const Vector &worldB )
{
	if ( !physenv || !pEntA || !pEntA->VPhysicsGetObject() )
		return NULL;
	IPhysicsObject *pPhysA = pEntA->VPhysicsGetObject();
	IPhysicsObject *pPhysB = GetPhysicsOrWorld( pEntB );
	if ( !pPhysB || pPhysA == pPhysB )
		return NULL;

	constraint_lengthparams_t length;
	length.Defaults();
	length.InitWorldspace( pPhysA, pPhysB, worldA, worldB );
	length.minLength = 0.0f;
	IPhysicsConstraint *pConstraint = physenv->CreateLengthConstraint( pPhysA, pPhysB, NULL, length );
	if ( pConstraint )
	{
		CBeam *pBeam = CBeam::BeamCreate( "cable/cable.vmt", 2.0f );
		if ( pBeam )
		{
			if ( pEntB && pEntB->VPhysicsGetObject() )
				pBeam->EntsInit( pEntA, pEntB );
			else
				pBeam->PointEntInit( worldB, pEntA );
			pBeam->SetColor( 220, 220, 220 );
			pBeam->SetBrightness( 255 );
		}
		Vector locA = vec3_origin, locB = vec3_origin;
		pPhysA->WorldToLocal( &locA, worldA );
		if ( pEntB && pEntB->VPhysicsGetObject() )
			pEntB->VPhysicsGetObject()->WorldToLocal( &locB, worldB );
		PushUndoRecord( pBeam, pConstraint, NULL, pEntA, pEntB, "Rope", SCONST_ROPE, &locA, &locB );
	}
	return pConstraint;
}

IPhysicsConstraint *Sandbox_CreateAxis( CBaseEntity *pEntA, CBaseEntity *pEntB, const Vector &worldPos, const Vector &worldAxis )
{
	if ( !physenv || !pEntA || !pEntA->VPhysicsGetObject() )
		return NULL;
	IPhysicsObject *pPhysA = pEntA->VPhysicsGetObject();
	IPhysicsObject *pPhysB = GetPhysicsOrWorld( pEntB );
	if ( !pPhysB || pPhysA == pPhysB )
		return NULL;

	Vector axis = worldAxis;
	if ( axis.LengthSqr() < 0.001f )
		axis.Init( 0.0f, 0.0f, 1.0f );
	VectorNormalize( axis );

	constraint_hingeparams_t hinge;
	hinge.Defaults();
	hinge.worldPosition = worldPos;
	hinge.worldAxisDirection = axis;
	IPhysicsConstraint *pConstraint = physenv->CreateHingeConstraint( pPhysB, pPhysA, NULL, hinge );
	if ( pConstraint )
	{
		Vector locPos = vec3_origin, locAxis( 0, 0, 1 );
		pPhysA->WorldToLocal( &locPos, worldPos );
		pPhysA->WorldToLocalVector( &locAxis, axis );
		PushUndoRecord( NULL, pConstraint, NULL, pEntA, pEntB, "Axis", SCONST_AXIS, &locPos, NULL, &locAxis );
	}
	return pConstraint;
}

IPhysicsConstraint *Sandbox_CreateElastic( CBaseEntity *pEntA, CBaseEntity *pEntB, const Vector &worldA, const Vector &worldB, float flConstant, float flDamping )
{
	if ( !physenv || !pEntA || !pEntA->VPhysicsGetObject() )
		return NULL;
	IPhysicsObject *pPhysA = pEntA->VPhysicsGetObject();
	IPhysicsObject *pPhysB = GetPhysicsOrWorld( pEntB );
	if ( !pPhysB || pPhysA == pPhysB )
		return NULL;

	springparams_t spring;
	spring.constant = clamp( flConstant, 10.0f, 5000.0f );
	spring.naturalLength = MAX( ( worldA - worldB ).Length() * 0.75f, 8.0f );
	spring.damping = clamp( flDamping, 0.1f, 50.0f );
	spring.relativeDamping = 0.25f;
	spring.startPosition = worldA;
	spring.endPosition = worldB;
	spring.useLocalPositions = false;
	spring.onlyStretch = false;

	IPhysicsSpring *pSpring = physenv->CreateSpring( pPhysA, pPhysB, &spring );
	if ( pSpring )
	{
		CBeam *pBeam = CBeam::BeamCreate( "cable/cable.vmt", 2.5f );
		if ( pBeam )
		{
			if ( pEntB && pEntB->VPhysicsGetObject() )
				pBeam->EntsInit( pEntA, pEntB );
			else
				pBeam->PointEntInit( worldB, pEntA );
			pBeam->SetColor( 80, 240, 255 );
			pBeam->SetBrightness( 255 );
		}
		Vector locA = vec3_origin, locB = vec3_origin;
		pPhysA->WorldToLocal( &locA, worldA );
		if ( pEntB && pEntB->VPhysicsGetObject() )
			pEntB->VPhysicsGetObject()->WorldToLocal( &locB, worldB );
		PushUndoRecord( pBeam, NULL, pSpring, pEntA, pEntB, "Elastic", SCONST_ELASTIC, &locA, &locB, NULL, spring.constant, spring.damping );
	}
	return NULL;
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
		Sandbox_PushUndoEntity( pProp, "Prop" );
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
	Sandbox_PushUndoEntity( pNPC, args[1] );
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
	Sandbox_PushUndoEntity( pEnt, args[1] );
}
static ConCommand gmod_spawn_ent( "gmod_spawn_ent", CC_GMod_SpawnEnt, "Spawn an HL2 entity at crosshair and record it for Undo." );

//-----------------------------------------------------------------------------
// Undo & Cleanup
//-----------------------------------------------------------------------------
static void DoSandboxUndo( CBasePlayer *pPlayer )
{
	while ( g_SandboxUndoStack.Count() > 0 )
	{
		SandboxUndoEntry_t entry = g_SandboxUndoStack.Tail();
		g_SandboxUndoStack.Remove( g_SandboxUndoStack.Count() - 1 );

		bool bDidUndo = ( entry.pConstraint != NULL ) || ( entry.pSpring != NULL ) || ( entry.hEntity.Get() != NULL );
		DestroyUndoEntry( entry );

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

static void CC_GMod_Undo( void )
{
	DoSandboxUndo( UTIL_GetCommandClient() );
}
static ConCommand gmod_undo( "gmod_undo", CC_GMod_Undo, "Undo the last spawned prop/NPC/entity/constraint." );

static void CC_GMod_Cleanup( void )
{
	CBasePlayer *pPlayer = UTIL_GetCommandClient();
	int nRemoved = 0;
	for ( int i = g_SandboxUndoStack.Count() - 1; i >= 0; --i )
	{
		if ( g_SandboxUndoStack[i].hEntity.Get() != NULL )
			++nRemoved;
		DestroyUndoEntry( g_SandboxUndoStack[i] );
	}
	g_SandboxUndoStack.RemoveAll();
	g_hWeldFirstEnt = NULL;
	g_hRopeFirstEnt = NULL;
	g_hAxisFirstEnt = NULL;
	g_hElasticFirstEnt = NULL;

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
// Tool Implementations (callable from both ConCommands and weapon_toolgun)
//-----------------------------------------------------------------------------
static void DoToolRemove( CBasePlayer *pPlayer, CBaseEntity *pEnt )
{
	if ( !pEnt || pEnt->IsPlayer() )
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

static void DoToolFreeze( CBasePlayer *pPlayer, CBaseEntity *pEnt )
{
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

static void DoToolDuplicate( CBasePlayer *pPlayer, CBaseEntity *pEnt )
{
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
			Sandbox_PushUndoEntity( pClone, "Dupe NPC" );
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
			Sandbox_PushUndoEntity( pProp, "Dupe Prop" );
			SandboxNotify( pPlayer, "已复制道具" );
		}
	}
	CBaseEntity::SetAllowPrecache( bAllow );
}

static void DoToolWeld( CBasePlayer *pPlayer, CBaseEntity *pEnt, bool bCancel )
{
	if ( bCancel )
	{
		g_hWeldFirstEnt = NULL;
		SandboxNotify( pPlayer, "焊接：已取消选择" );
		return;
	}
	CBaseEntity *pFirst = g_hWeldFirstEnt.Get();
	if ( !pFirst || !pFirst->VPhysicsGetObject() )
	{
		if ( !pEnt || !pEnt->VPhysicsGetObject() )
		{
			SandboxNotify( pPlayer, "焊接：请对准带物理刚体的物体 A" );
			return;
		}
		g_hWeldFirstEnt = pEnt;
		SandboxNotify( pPlayer, "焊接：已选物体 A，请左键物体 B（或墙壁/地面）完成焊接" );
		return;
	}
	if ( pFirst == pEnt )
	{
		g_hWeldFirstEnt = NULL;
		SandboxNotify( pPlayer, "焊接：不能与自身焊接，已重置" );
		return;
	}
	IPhysicsConstraint *pC = Sandbox_CreateWeld( pFirst, pEnt );
	g_hWeldFirstEnt = NULL;
	SandboxNotify( pPlayer, pC ? "焊接成功!" : "焊接失败" );
}

static void DoToolRope( CBasePlayer *pPlayer, const trace_t &tr, bool bCancel )
{
	if ( bCancel )
	{
		g_hRopeFirstEnt = NULL;
		SandboxNotify( pPlayer, "绳索：已取消选择" );
		return;
	}
	CBaseEntity *pEnt = ( tr.DidHitNonWorldEntity() && tr.m_pEnt && !tr.m_pEnt->IsPlayer() ) ? tr.m_pEnt : NULL;
	CBaseEntity *pFirst = g_hRopeFirstEnt.Get();
	if ( !pFirst || !pFirst->VPhysicsGetObject() )
	{
		if ( !pEnt || !pEnt->VPhysicsGetObject() )
		{
			SandboxNotify( pPlayer, "绳索：请先对准物理物体 A" );
			return;
		}
		g_hRopeFirstEnt = pEnt;
		pEnt->VPhysicsGetObject()->WorldToLocal( &g_vecRopeFirstLocal, tr.endpos );
		SandboxNotify( pPlayer, "绳索：已选点 A，请再左键物体 B 或墙面连接" );
		return;
	}
	if ( pFirst == pEnt )
	{
		g_hRopeFirstEnt = NULL;
		SandboxNotify( pPlayer, "绳索：已重置" );
		return;
	}
	Vector worldA;
	pFirst->VPhysicsGetObject()->LocalToWorld( &worldA, g_vecRopeFirstLocal );
	IPhysicsConstraint *pC = Sandbox_CreateRope( pFirst, pEnt, worldA, tr.endpos );
	g_hRopeFirstEnt = NULL;
	SandboxNotify( pPlayer, pC ? "绳索连接成功!" : "绳索连接失败" );
}

static void DoToolAxis( CBasePlayer *pPlayer, const trace_t &tr, bool bCancel )
{
	if ( bCancel )
	{
		g_hAxisFirstEnt = NULL;
		SandboxNotify( pPlayer, "轴承：已取消选择" );
		return;
	}
	CBaseEntity *pEnt = ( tr.DidHitNonWorldEntity() && tr.m_pEnt && !tr.m_pEnt->IsPlayer() ) ? tr.m_pEnt : NULL;
	CBaseEntity *pFirst = g_hAxisFirstEnt.Get();
	if ( !pFirst || !pFirst->VPhysicsGetObject() )
	{
		if ( !pEnt || !pEnt->VPhysicsGetObject() )
		{
			SandboxNotify( pPlayer, "轴承：请先对准可旋转物理物体 A" );
			return;
		}
		g_hAxisFirstEnt = pEnt;
		g_vecAxisFirstWorld = tr.endpos;
		g_vecAxisFirstNormal = tr.plane.normal;
		SandboxNotify( pPlayer, "轴承：已选物体 A，请左键基座 B（或世界墙面）创建旋转轴" );
		return;
	}
	if ( pFirst == pEnt )
	{
		g_hAxisFirstEnt = NULL;
		SandboxNotify( pPlayer, "轴承：已重置" );
		return;
	}
	IPhysicsConstraint *pC = Sandbox_CreateAxis( pFirst, pEnt, tr.endpos, tr.plane.normal );
	g_hAxisFirstEnt = NULL;
	SandboxNotify( pPlayer, pC ? "轴承 (Axis) 创建成功!" : "轴承创建失败" );
}

static void DoToolElastic( CBasePlayer *pPlayer, const trace_t &tr, bool bCancel )
{
	if ( bCancel )
	{
		g_hElasticFirstEnt = NULL;
		SandboxNotify( pPlayer, "弹簧：已取消选择" );
		return;
	}
	CBaseEntity *pEnt = ( tr.DidHitNonWorldEntity() && tr.m_pEnt && !tr.m_pEnt->IsPlayer() ) ? tr.m_pEnt : NULL;
	CBaseEntity *pFirst = g_hElasticFirstEnt.Get();
	if ( !pFirst || !pFirst->VPhysicsGetObject() )
	{
		if ( !pEnt || !pEnt->VPhysicsGetObject() )
		{
			SandboxNotify( pPlayer, "弹簧：请先对准物理物体 A" );
			return;
		}
		g_hElasticFirstEnt = pEnt;
		pEnt->VPhysicsGetObject()->WorldToLocal( &g_vecElasticFirstLocal, tr.endpos );
		SandboxNotify( pPlayer, "弹簧：已选点 A，请再左键物体 B 或墙面连接" );
		return;
	}
	if ( pFirst == pEnt )
	{
		g_hElasticFirstEnt = NULL;
		SandboxNotify( pPlayer, "弹簧：已重置" );
		return;
	}
	Vector worldA;
	pFirst->VPhysicsGetObject()->LocalToWorld( &worldA, g_vecElasticFirstLocal );
	Sandbox_CreateElastic( pFirst, pEnt, worldA, tr.endpos, 320.0f, 3.0f );
	g_hElasticFirstEnt = NULL;
	SandboxNotify( pPlayer, "弹簧 (Elastic) 连接成功!" );
}

static void DoToolThruster( CBasePlayer *pPlayer, const trace_t &tr, bool bToggleAll )
{
	if ( bToggleAll )
	{
		g_bThrustersActive = !g_bThrustersActive;
		SandboxNotify( pPlayer, g_bThrustersActive ? "推进器：全部点火启动!" : "推进器：已全部关闭" );
		return;
	}
	if ( tr.fraction >= 1.0f )
		return;

	CBaseEntity *pHitEnt = ( tr.DidHitNonWorldEntity() && tr.m_pEnt && !tr.m_pEnt->IsPlayer() ) ? tr.m_pEnt : NULL;
	CSandboxThruster *pThruster = static_cast< CSandboxThruster * >( CreateEntityByName( "sandbox_thruster" ) );
	if ( !pThruster )
		return;

	QAngle ang;
	VectorAngles( tr.plane.normal, ang );
	Vector pos = tr.endpos + tr.plane.normal * 8.0f;
	pThruster->SetAbsOrigin( pos );
	pThruster->SetAbsAngles( ang );
	pThruster->m_hTarget = pHitEnt;
	DispatchSpawn( pThruster );
	pThruster->Activate();

	if ( pHitEnt && pHitEnt->VPhysicsGetObject() && pThruster->VPhysicsGetObject() )
	{
		constraint_fixedparams_t fixed;
		fixed.Defaults();
		fixed.InitWithCurrentObjectState( pThruster->VPhysicsGetObject(), pHitEnt->VPhysicsGetObject() );
		IPhysicsConstraint *pWeld = physenv->CreateFixedConstraint( pThruster->VPhysicsGetObject(), pHitEnt->VPhysicsGetObject(), NULL, fixed );
		PushUndoRecord( pThruster, pWeld, NULL, pThruster, pHitEnt, "Thruster", SCONST_WELD );
	}
	else
	{
		Sandbox_PushUndoEntity( pThruster, "Thruster" );
	}

	SandboxNotify( pPlayer, g_bThrustersActive ? "已安装推进器 (右键启停)" : "已安装推进器 (当前关闭，右键点火)" );
}

static void DoToolBalloon( CBasePlayer *pPlayer, const trace_t &tr, bool bPopAll )
{
	if ( bPopAll )
	{
		int popped = 0;
		CBaseEntity *pEnt = NULL;
		while ( ( pEnt = gEntList.FindEntityByClassname( pEnt, "sandbox_balloon" ) ) != NULL )
		{
			static_cast< CSandboxBalloon * >( pEnt )->Pop();
			++popped;
		}
		char msg[96];
		Q_snprintf( msg, sizeof( msg ), "已扎破 %d 个气球", popped );
		SandboxNotify( pPlayer, msg );
		return;
	}
	if ( tr.fraction >= 1.0f )
		return;

	CBaseEntity *pHitEnt = ( tr.DidHitNonWorldEntity() && tr.m_pEnt && !tr.m_pEnt->IsPlayer() ) ? tr.m_pEnt : NULL;
	CSandboxBalloon *pBalloon = static_cast< CSandboxBalloon * >( CreateEntityByName( "sandbox_balloon" ) );
	if ( !pBalloon )
		return;

	Vector balloonPos = tr.endpos + tr.plane.normal * 10.0f + Vector( 0.0f, 0.0f, 52.0f );
	pBalloon->SetAbsOrigin( balloonPos );
	pBalloon->SetAbsAngles( vec3_angle );
	DispatchSpawn( pBalloon );
	pBalloon->Activate();

	IPhysicsObject *pPhysBalloon = pBalloon->VPhysicsGetObject();
	IPhysicsObject *pPhysTarget = GetPhysicsOrWorld( pHitEnt );
	IPhysicsConstraint *pRope = NULL;
	CBeam *pBeam = NULL;

	if ( pPhysBalloon && pPhysTarget && pPhysBalloon != pPhysTarget )
	{
		constraint_lengthparams_t len;
		len.Defaults();
		len.InitWorldspace( pPhysBalloon, pPhysTarget, balloonPos, tr.endpos );
		len.minLength = 0.0f;
		pRope = physenv->CreateLengthConstraint( pPhysBalloon, pPhysTarget, NULL, len );

		pBeam = CBeam::BeamCreate( "cable/cable.vmt", 1.5f );
		if ( pBeam )
		{
			if ( pHitEnt && pHitEnt->VPhysicsGetObject() )
				pBeam->EntsInit( pBalloon, pHitEnt );
			else
				pBeam->PointEntInit( tr.endpos, pBalloon );
			pBeam->SetColor( 240, 240, 240 );
			pBeam->SetBrightness( 220 );
		}
	}

	Vector locBalloonA = vec3_origin, locBalloonB = vec3_origin;
	if ( pHitEnt && pHitEnt->VPhysicsGetObject() )
		pHitEnt->VPhysicsGetObject()->WorldToLocal( &locBalloonB, tr.endpos );
	if ( pBeam )
		PushUndoRecord( pBeam, pRope, NULL, pBalloon, pHitEnt, "Balloon Rope", SCONST_ROPE, &locBalloonA, &locBalloonB );
	else if ( pRope )
		PushUndoRecord( NULL, pRope, NULL, pBalloon, pHitEnt, "Balloon Rope", SCONST_ROPE, &locBalloonA, &locBalloonB );
	Sandbox_PushUndoEntity( pBalloon, "Balloon" );
	SandboxNotify( pPlayer, "已放置气球 (右键全部扎破)" );
}

static void DoToolWheel( CBasePlayer *pPlayer, const trace_t &tr, bool bCycleDrive )
{
	if ( bCycleDrive )
	{
		if ( g_nWheelsDriveDir == 0 )      g_nWheelsDriveDir = 1;
		else if ( g_nWheelsDriveDir == 1 ) g_nWheelsDriveDir = -1;
		else                               g_nWheelsDriveDir = 0;

		const char *pszState = ( g_nWheelsDriveDir == 1 ) ? "轮子驱动：前进!" :
		                       ( g_nWheelsDriveDir == -1 ) ? "轮子驱动：倒车!" : "轮子驱动：空挡停止";
		SandboxNotify( pPlayer, pszState );
		return;
	}
	if ( tr.fraction >= 1.0f )
		return;

	CBaseEntity *pHitEnt = ( tr.DidHitNonWorldEntity() && tr.m_pEnt && !tr.m_pEnt->IsPlayer() ) ? tr.m_pEnt : NULL;
	CSandboxWheel *pWheel = static_cast< CSandboxWheel * >( CreateEntityByName( "sandbox_wheel" ) );
	if ( !pWheel )
		return;

	// Orient wheel so its rolling axle aligns cleanly with the hit surface normal
	QAngle ang;
	VectorAngles( tr.plane.normal, ang );
	ang.y += 90.0f;
	Vector wheelPos = tr.endpos + tr.plane.normal * 12.0f;

	pWheel->SetAbsOrigin( wheelPos );
	pWheel->SetAbsAngles( ang );
	DispatchSpawn( pWheel );
	pWheel->Activate();

	IPhysicsObject *pPhysWheel = pWheel->VPhysicsGetObject();
	IPhysicsObject *pPhysTarget = GetPhysicsOrWorld( pHitEnt );
	if ( pPhysWheel )
	{
		pPhysWheel->WorldToLocalVector( &pWheel->m_vecLocalAxle, tr.plane.normal );
		VectorNormalize( pWheel->m_vecLocalAxle );
	}

	IPhysicsConstraint *pHinge = NULL;
	if ( pPhysWheel && pPhysTarget && pPhysWheel != pPhysTarget )
	{
		constraint_hingeparams_t hinge;
		hinge.Defaults();
		hinge.worldPosition = wheelPos;
		hinge.worldAxisDirection = tr.plane.normal;
		pHinge = physenv->CreateHingeConstraint( pPhysTarget, pPhysWheel, NULL, hinge );
	}

	Vector locWheelOrigin = vec3_origin;
	PushUndoRecord( pWheel, pHinge, NULL, pWheel, pHitEnt, "Wheel", SCONST_WHEEL_HINGE, &locWheelOrigin, NULL, &pWheel->m_vecLocalAxle );
	SandboxNotify( pPlayer, "已安装轮子 (右键切换 前进/倒车/停止)" );
}

static void DoToolDynamite( CBasePlayer *pPlayer, const trace_t &tr, bool bDetonateAll )
{
	if ( bDetonateAll )
	{
		CUtlVector< EHANDLE > bombs;
		CBaseEntity *pEnt = NULL;
		while ( ( pEnt = gEntList.FindEntityByClassname( pEnt, "sandbox_dynamite" ) ) != NULL )
		{
			bombs.AddToTail( pEnt );
		}
		for ( int i = 0; i < bombs.Count(); ++i )
		{
			if ( bombs[i].Get() )
				static_cast< CSandboxDynamite * >( bombs[i].Get() )->Detonate();
		}
		if ( bombs.Count() > 0 )
			SandboxNotify( pPlayer, "遥控炸药已引爆!" );
		else
			SandboxNotify( pPlayer, "当前没有已放置的炸药" );
		return;
	}
	if ( tr.fraction >= 1.0f )
		return;

	CBaseEntity *pHitEnt = ( tr.DidHitNonWorldEntity() && tr.m_pEnt && !tr.m_pEnt->IsPlayer() ) ? tr.m_pEnt : NULL;
	CSandboxDynamite *pBomb = static_cast< CSandboxDynamite * >( CreateEntityByName( "sandbox_dynamite" ) );
	if ( !pBomb )
		return;

	QAngle ang;
	VectorAngles( tr.plane.normal, ang );
	pBomb->SetAbsOrigin( tr.endpos + tr.plane.normal * 4.0f );
	pBomb->SetAbsAngles( ang );
	pBomb->m_hOwnerPlayer = pPlayer;
	DispatchSpawn( pBomb );
	pBomb->Activate();

	IPhysicsConstraint *pWeld = NULL;
	if ( pBomb->VPhysicsGetObject() )
	{
		IPhysicsObject *pTargetPhys = GetPhysicsOrWorld( pHitEnt );
		if ( pTargetPhys && pTargetPhys != pBomb->VPhysicsGetObject() )
		{
			constraint_fixedparams_t fixed;
			fixed.Defaults();
			fixed.InitWithCurrentObjectState( pBomb->VPhysicsGetObject(), pTargetPhys );
			pWeld = physenv->CreateFixedConstraint( pBomb->VPhysicsGetObject(), pTargetPhys, NULL, fixed );
		}
	}

	PushUndoRecord( pBomb, pWeld, NULL, pBomb, pHitEnt, "Dynamite", pWeld ? SCONST_WELD : SCONST_NONE );
	SandboxNotify( pPlayer, "已粘贴遥控炸药 (右键一键引爆)" );
}

static void DoToolMaterial( CBasePlayer *pPlayer, CBaseEntity *pEnt, bool bReset )
{
	if ( !pEnt || pEnt->IsPlayer() )
	{
		SandboxNotify( pPlayer, "请先准星对准物体" );
		return;
	}
	if ( bReset )
	{
		pEnt->SetRenderMode( kRenderNormal );
		pEnt->m_nRenderFX = kRenderFxNone;
		pEnt->SetRenderColor( 255, 255, 255, 255 );
		SandboxNotify( pPlayer, "材质外观已恢复默认" );
		return;
	}

	static int s_nMatPreset = 0;
	s_nMatPreset = ( s_nMatPreset + 1 ) % 7;
	switch ( s_nMatPreset )
	{
	case 0:
		pEnt->SetRenderMode( kRenderNormal );
		pEnt->m_nRenderFX = kRenderFxNone;
		pEnt->SetRenderColor( 255, 255, 255, 255 );
		SandboxNotify( pPlayer, "材质: 默认原版" );
		break;
	case 1:
		pEnt->SetRenderMode( kRenderTransAlpha );
		pEnt->m_nRenderFX = kRenderFxNone;
		pEnt->SetRenderColor( 165, 225, 255, 130 );
		SandboxNotify( pPlayer, "材质: 半透明玻璃" );
		break;
	case 2:
		pEnt->SetRenderMode( kRenderTransAdd );
		pEnt->m_nRenderFX = kRenderFxHologram;
		pEnt->SetRenderColor( 80, 210, 255, 220 );
		SandboxNotify( pPlayer, "材质: 联合军全息投影" );
		break;
	case 3:
		pEnt->SetRenderMode( kRenderNormal );
		pEnt->m_nRenderFX = kRenderFxPulseFast;
		pEnt->SetRenderColor( 255, 210, 70, 255 );
		SandboxNotify( pPlayer, "材质: 黄金脉冲" );
		break;
	case 4:
		pEnt->SetRenderMode( kRenderTransColor );
		pEnt->m_nRenderFX = kRenderFxDistort;
		pEnt->SetRenderColor( 180, 90, 255, 175 );
		SandboxNotify( pPlayer, "材质: 能量扭曲场" );
		break;
	case 5:
		pEnt->SetRenderMode( kRenderNormal );
		pEnt->m_nRenderFX = kRenderFxNone;
		pEnt->SetRenderColor( 40, 44, 52, 255 );
		SandboxNotify( pPlayer, "材质: 暗黑碳钢" );
		break;
	case 6:
		pEnt->SetRenderMode( kRenderTransAlpha );
		pEnt->m_nRenderFX = kRenderFxNone;
		pEnt->SetRenderColor( 255, 255, 255, 28 );
		SandboxNotify( pPlayer, "材质: 光学隐形" );
		break;
	}
}

static void DoToolClearConstraints( CBasePlayer *pPlayer, CBaseEntity *pEnt )
{
	if ( !pEnt )
	{
		DoSandboxUndo( pPlayer );
		return;
	}
	int nCleared = 0;
	for ( int i = g_SandboxUndoStack.Count() - 1; i >= 0; --i )
	{
		SandboxUndoEntry_t &e = g_SandboxUndoStack[i];
		if ( ( e.pConstraint || e.pSpring ) && ( e.hOwnerA.Get() == pEnt || e.hOwnerB.Get() == pEnt ) )
		{
			DestroyUndoEntry( e );
			g_SandboxUndoStack.Remove( i );
			++nCleared;
		}
	}
	if ( nCleared > 0 )
	{
		char msg[96];
		Q_snprintf( msg, sizeof( msg ), "已移除该物体的 %d 个约束", nCleared );
		SandboxNotify( pPlayer, msg );
	}
	else
	{
		SandboxNotify( pPlayer, "该物体没有附加约束" );
	}
}

//=============================================================================
// Contraption Duplicator (BFS graph capture, .dupe KeyValues save/load, paste)
//=============================================================================
static void RotateVectorByYaw( const Vector &in, float flYawDeg, Vector &out )
{
	float rad = DEG2RAD( flYawDeg );
	float c = cosf( rad );
	float s = sinf( rad );
	out.x = in.x * c - in.y * s;
	out.y = in.x * s + in.y * c;
	out.z = in.z;
}

static bool CaptureContraptionFromEntity( CBaseEntity *pRoot, DupeBlueprint_t &outBP )
{
	outBP.Clear();
	if ( !pRoot || pRoot->IsPlayer() || FClassnameIs( pRoot, "worldspawn" ) )
		return false;

	// BFS connected-component traversal across all sandbox constraints
	CUtlVector< CBaseEntity * > queue;
	queue.AddToTail( pRoot );
	const int MAX_DUPE_ENTS = 64;

	for ( int q = 0; q < queue.Count() && queue.Count() < MAX_DUPE_ENTS; ++q )
	{
		CBaseEntity *pCur = queue[q];
		for ( int i = 0; i < g_SandboxUndoStack.Count(); ++i )
		{
			const SandboxUndoEntry_t &e = g_SandboxUndoStack[i];
			if ( e.nConstraintType == SCONST_NONE )
				continue;
			CBaseEntity *pA = e.hOwnerA.Get();
			CBaseEntity *pB = e.hOwnerB.Get();
			CBaseEntity *pOther = NULL;
			if ( pA == pCur && pB && !pB->IsPlayer() )
				pOther = pB;
			else if ( pB == pCur && pA && !pA->IsPlayer() )
				pOther = pA;

			if ( pOther && queue.Find( pOther ) == -1 && queue.Count() < MAX_DUPE_ENTS )
			{
				queue.AddToTail( pOther );
			}
		}
	}

	if ( queue.Count() == 0 )
		return false;

	// Compute base origin (average X/Y, lowest Z so pasted contraption rests on the floor)
	Vector baseOrigin( 0, 0, 0 );
	float minZ = queue[0]->GetAbsOrigin().z;
	for ( int i = 0; i < queue.Count(); ++i )
	{
		Vector pos = queue[i]->GetAbsOrigin();
		baseOrigin.x += pos.x;
		baseOrigin.y += pos.y;
		if ( pos.z < minZ ) minZ = pos.z;
	}
	baseOrigin.x /= (float)queue.Count();
	baseOrigin.y /= (float)queue.Count();
	baseOrigin.z = minZ;

	float baseYaw = pRoot->GetAbsAngles().y;

	for ( int i = 0; i < queue.Count(); ++i )
	{
		CBaseEntity *pE = queue[i];
		DupeEntity_t de;
		Q_strncpy( de.szClass, pE->GetClassname(), sizeof( de.szClass ) );
		Q_strncpy( de.szModel, STRING( pE->GetModelName() ), sizeof( de.szModel ) );

		Vector delta = pE->GetAbsOrigin() - baseOrigin;
		RotateVectorByYaw( delta, -baseYaw, de.relPos );

		QAngle ang = pE->GetAbsAngles();
		de.relAng.Init( ang.x, anglemod( ang.y - baseYaw ), ang.z );

		color32 col = pE->GetRenderColor();
		de.r = col.r; de.g = col.g; de.b = col.b; de.a = col.a;
		de.renderMode = pE->GetRenderMode();
		de.renderFX = pE->m_nRenderFX;
		de.collisionGroup = pE->GetCollisionGroup();
		de.bFrozen = ( pE->VPhysicsGetObject() != NULL && !pE->VPhysicsGetObject()->IsMoveable() );
		de.localAxle.Init( 0.0f, 1.0f, 0.0f );
		if ( FClassnameIs( pE, "sandbox_wheel" ) )
		{
			de.localAxle = static_cast< CSandboxWheel * >( pE )->m_vecLocalAxle;
		}
		outBP.entities.AddToTail( de );
	}

	// Record every internal constraint connecting two entities in the captured group
	for ( int i = 0; i < g_SandboxUndoStack.Count(); ++i )
	{
		const SandboxUndoEntry_t &e = g_SandboxUndoStack[i];
		if ( e.nConstraintType == SCONST_NONE )
			continue;
		int idxA = queue.Find( e.hOwnerA.Get() );
		int idxB = queue.Find( e.hOwnerB.Get() );
		if ( idxA >= 0 && idxB >= 0 && idxA != idxB )
		{
			DupeConstraint_t dc;
			dc.nType = e.nConstraintType;
			dc.idxA = idxA;
			dc.idxB = idxB;
			dc.localPosA = e.vecLocalPosA;
			dc.localPosB = e.vecLocalPosB;
			dc.localAxisA = e.vecLocalAxisA;
			dc.flParam1 = e.flParam1;
			dc.flParam2 = e.flParam2;
			outBP.constraints.AddToTail( dc );
		}
	}

	return outBP.IsValid();
}

static void SanitizeSlotName( const char *pszIn, char *pszOut, int nOutSize )
{
	const char *src = ( pszIn && pszIn[0] ) ? pszIn : "slot1";
	int j = 0;
	for ( int i = 0; src[i] && j < nOutSize - 1; ++i )
	{
		char c = src[i];
		if ( ( c >= 'a' && c <= 'z' ) || ( c >= 'A' && c <= 'Z' ) || ( c >= '0' && c <= '9' ) || c == '_' || c == '-' )
			pszOut[j++] = c;
	}
	if ( j == 0 )
		Q_strncpy( pszOut, "slot1", nOutSize );
	else
		pszOut[j] = '\0';
}

static bool SaveBlueprintToFile( const DupeBlueprint_t &bp, const char *pszSlotName )
{
	if ( !bp.IsValid() || !filesystem )
		return false;

	char safeName[64];
	SanitizeSlotName( pszSlotName, safeName, sizeof( safeName ) );
	filesystem->CreateDirHierarchy( "dupes", "MOD" );

	KeyValues *pRoot = new KeyValues( "SandboxDupe" );
	pRoot->SetInt( "version", 1 );

	KeyValues *pEnts = pRoot->FindKey( "entities", true );
	for ( int i = 0; i < bp.entities.Count(); ++i )
	{
		const DupeEntity_t &de = bp.entities[i];
		char keyName[16];
		Q_snprintf( keyName, sizeof( keyName ), "e%d", i );
		KeyValues *pE = pEnts->FindKey( keyName, true );
		pE->SetString( "class", de.szClass );
		pE->SetString( "model", de.szModel );
		char buf[96];
		Q_snprintf( buf, sizeof( buf ), "%.3f %.3f %.3f", de.relPos.x, de.relPos.y, de.relPos.z );
		pE->SetString( "pos", buf );
		Q_snprintf( buf, sizeof( buf ), "%.3f %.3f %.3f", de.relAng.x, de.relAng.y, de.relAng.z );
		pE->SetString( "ang", buf );
		Q_snprintf( buf, sizeof( buf ), "%d %d %d %d", de.r, de.g, de.b, de.a );
		pE->SetString( "color", buf );
		pE->SetInt( "rmode", de.renderMode );
		pE->SetInt( "rfx", de.renderFX );
		pE->SetInt( "cgroup", de.collisionGroup );
		pE->SetInt( "frozen", de.bFrozen ? 1 : 0 );
		Q_snprintf( buf, sizeof( buf ), "%.4f %.4f %.4f", de.localAxle.x, de.localAxle.y, de.localAxle.z );
		pE->SetString( "axle", buf );
	}

	KeyValues *pConsts = pRoot->FindKey( "constraints", true );
	for ( int i = 0; i < bp.constraints.Count(); ++i )
	{
		const DupeConstraint_t &dc = bp.constraints[i];
		char keyName[16];
		Q_snprintf( keyName, sizeof( keyName ), "c%d", i );
		KeyValues *pC = pConsts->FindKey( keyName, true );
		pC->SetInt( "type", dc.nType );
		pC->SetInt( "a", dc.idxA );
		pC->SetInt( "b", dc.idxB );
		char buf[96];
		Q_snprintf( buf, sizeof( buf ), "%.3f %.3f %.3f", dc.localPosA.x, dc.localPosA.y, dc.localPosA.z );
		pC->SetString( "posA", buf );
		Q_snprintf( buf, sizeof( buf ), "%.3f %.3f %.3f", dc.localPosB.x, dc.localPosB.y, dc.localPosB.z );
		pC->SetString( "posB", buf );
		Q_snprintf( buf, sizeof( buf ), "%.4f %.4f %.4f", dc.localAxisA.x, dc.localAxisA.y, dc.localAxisA.z );
		pC->SetString( "axisA", buf );
		pC->SetFloat( "p1", dc.flParam1 );
		pC->SetFloat( "p2", dc.flParam2 );
	}

	char path[128];
	Q_snprintf( path, sizeof( path ), "dupes/%s.dupe", safeName );
	bool bOk = pRoot->SaveToFile( filesystem, path, "MOD" );
	pRoot->deleteThis();
	return bOk;
}

static bool LoadBlueprintFromFile( const char *pszSlotName, DupeBlueprint_t &outBP )
{
	outBP.Clear();
	if ( !filesystem )
		return false;

	char safeName[64];
	SanitizeSlotName( pszSlotName, safeName, sizeof( safeName ) );
	char path[128];
	Q_snprintf( path, sizeof( path ), "dupes/%s.dupe", safeName );

	KeyValues *pRoot = new KeyValues( "SandboxDupe" );
	if ( !pRoot->LoadFromFile( filesystem, path, "MOD" ) )
	{
		pRoot->deleteThis();
		return false;
	}

	if ( KeyValues *pEnts = pRoot->FindKey( "entities" ) )
	{
		for ( KeyValues *pE = pEnts->GetFirstTrueSubKey(); pE; pE = pE->GetNextTrueSubKey() )
		{
			DupeEntity_t de;
			memset( &de, 0, sizeof( de ) );
			Q_strncpy( de.szClass, pE->GetString( "class", "prop_physics" ), sizeof( de.szClass ) );
			Q_strncpy( de.szModel, pE->GetString( "model", "" ), sizeof( de.szModel ) );
			sscanf( pE->GetString( "pos", "0 0 0" ), "%f %f %f", &de.relPos.x, &de.relPos.y, &de.relPos.z );
			sscanf( pE->GetString( "ang", "0 0 0" ), "%f %f %f", &de.relAng.x, &de.relAng.y, &de.relAng.z );
			de.r = 255; de.g = 255; de.b = 255; de.a = 255;
			sscanf( pE->GetString( "color", "255 255 255 255" ), "%d %d %d %d", &de.r, &de.g, &de.b, &de.a );
			de.renderMode = pE->GetInt( "rmode", kRenderNormal );
			de.renderFX = pE->GetInt( "rfx", kRenderFxNone );
			de.collisionGroup = pE->GetInt( "cgroup", COLLISION_GROUP_NONE );
			de.bFrozen = ( pE->GetInt( "frozen", 0 ) != 0 );
			de.localAxle.Init( 0.0f, 1.0f, 0.0f );
			sscanf( pE->GetString( "axle", "0 1 0" ), "%f %f %f", &de.localAxle.x, &de.localAxle.y, &de.localAxle.z );
			outBP.entities.AddToTail( de );
		}
	}

	if ( KeyValues *pConsts = pRoot->FindKey( "constraints" ) )
	{
		for ( KeyValues *pC = pConsts->GetFirstTrueSubKey(); pC; pC = pC->GetNextTrueSubKey() )
		{
			DupeConstraint_t dc;
			dc.nType = pC->GetInt( "type", SCONST_NONE );
			dc.idxA = pC->GetInt( "a", -1 );
			dc.idxB = pC->GetInt( "b", -1 );
			dc.localPosA.Init(); dc.localPosB.Init(); dc.localAxisA.Init( 0, 0, 1 );
			sscanf( pC->GetString( "posA", "0 0 0" ), "%f %f %f", &dc.localPosA.x, &dc.localPosA.y, &dc.localPosA.z );
			sscanf( pC->GetString( "posB", "0 0 0" ), "%f %f %f", &dc.localPosB.x, &dc.localPosB.y, &dc.localPosB.z );
			sscanf( pC->GetString( "axisA", "0 0 1" ), "%f %f %f", &dc.localAxisA.x, &dc.localAxisA.y, &dc.localAxisA.z );
			dc.flParam1 = pC->GetFloat( "p1", 320.0f );
			dc.flParam2 = pC->GetFloat( "p2", 3.0f );
			outBP.constraints.AddToTail( dc );
		}
	}

	pRoot->deleteThis();
	return outBP.IsValid();
}

static bool PasteBlueprintAt( CBasePlayer *pPlayer, const DupeBlueprint_t &bp, const Vector &targetOrigin, float flTargetYaw )
{
	if ( !bp.IsValid() )
		return false;

	MDLCACHE_CRITICAL_SECTION();
	bool bAllow = CBaseEntity::IsPrecacheAllowed();
	CBaseEntity::SetAllowPrecache( true );

	CUtlVector< CBaseEntity * > spawned;
	spawned.SetCount( bp.entities.Count() );
	for ( int i = 0; i < spawned.Count(); ++i )
		spawned[i] = NULL;

	for ( int i = 0; i < bp.entities.Count(); ++i )
	{
		const DupeEntity_t &de = bp.entities[i];
		Vector rotatedOffset;
		RotateVectorByYaw( de.relPos, flTargetYaw, rotatedOffset );
		Vector worldPos = targetOrigin + rotatedOffset;
		QAngle worldAng( de.relAng.x, anglemod( de.relAng.y + flTargetYaw ), de.relAng.z );

		CBaseEntity *pNew = NULL;
		if ( !Q_stricmp( de.szClass, "sandbox_thruster" ) ||
		     !Q_stricmp( de.szClass, "sandbox_balloon" ) ||
		     !Q_stricmp( de.szClass, "sandbox_wheel" ) ||
		     !Q_stricmp( de.szClass, "sandbox_dynamite" ) )
		{
			pNew = CreateEntityByName( de.szClass );
			if ( pNew )
			{
				pNew->SetAbsOrigin( worldPos );
				pNew->SetAbsAngles( worldAng );
				if ( !Q_stricmp( de.szClass, "sandbox_dynamite" ) )
					static_cast< CSandboxDynamite * >( pNew )->m_hOwnerPlayer = pPlayer;
				DispatchSpawn( pNew );
				pNew->Activate();
				if ( !Q_stricmp( de.szClass, "sandbox_wheel" ) )
					static_cast< CSandboxWheel * >( pNew )->m_vecLocalAxle = de.localAxle;
			}
		}
		else if ( Q_strnicmp( de.szClass, "npc_", 4 ) == 0 )
		{
			pNew = CreateEntityByName( de.szClass );
			if ( pNew )
			{
				pNew->Precache();
				pNew->SetAbsOrigin( worldPos );
				pNew->SetAbsAngles( worldAng );
				DispatchSpawn( pNew );
				pNew->Activate();
			}
		}
		else if ( de.szModel[0] )
		{
			CBaseEntity::PrecacheModel( de.szModel );
			pNew = CreateEntityByName( "prop_physics_override" );
			if ( pNew )
			{
				pNew->SetModel( de.szModel );
				pNew->SetAbsOrigin( worldPos );
				pNew->SetAbsAngles( worldAng );
				DispatchSpawn( pNew );
				pNew->Activate();
			}
		}

		if ( pNew )
		{
			pNew->SetRenderMode( (RenderMode_t)de.renderMode );
			pNew->m_nRenderFX = (unsigned char)de.renderFX;
			pNew->SetRenderColor( de.r, de.g, de.b, de.a );
			pNew->SetCollisionGroup( de.collisionGroup );
			if ( de.bFrozen && pNew->VPhysicsGetObject() )
			{
				pNew->VPhysicsGetObject()->EnableMotion( false );
				pNew->VPhysicsGetObject()->Sleep();
			}
			Sandbox_PushUndoEntity( pNew, "Dupe Part" );
		}
		spawned[i] = pNew;
	}

	// Reconstruct all saved constraints between spawned blueprint parts
	for ( int i = 0; i < bp.constraints.Count(); ++i )
	{
		const DupeConstraint_t &dc = bp.constraints[i];
		if ( dc.idxA < 0 || dc.idxA >= spawned.Count() || dc.idxB < 0 || dc.idxB >= spawned.Count() )
			continue;
		CBaseEntity *pA = spawned[dc.idxA];
		CBaseEntity *pB = spawned[dc.idxB];
		if ( !pA || !pB || !pA->VPhysicsGetObject() || !pB->VPhysicsGetObject() )
			continue;

		Vector worldA, worldB, worldAxis;
		pA->VPhysicsGetObject()->LocalToWorld( &worldA, dc.localPosA );
		pB->VPhysicsGetObject()->LocalToWorld( &worldB, dc.localPosB );
		pA->VPhysicsGetObject()->LocalToWorldVector( &worldAxis, dc.localAxisA );

		if ( dc.nType == SCONST_WELD )
		{
			Sandbox_CreateWeld( pA, pB );
			if ( FClassnameIs( pA, "sandbox_thruster" ) )
				static_cast< CSandboxThruster * >( pA )->m_hTarget = pB;
			else if ( FClassnameIs( pB, "sandbox_thruster" ) )
				static_cast< CSandboxThruster * >( pB )->m_hTarget = pA;
		}
		else if ( dc.nType == SCONST_ROPE )
		{
			Sandbox_CreateRope( pA, pB, worldA, worldB );
		}
		else if ( dc.nType == SCONST_AXIS || dc.nType == SCONST_WHEEL_HINGE )
		{
			Sandbox_CreateAxis( pA, pB, worldA, worldAxis );
		}
		else if ( dc.nType == SCONST_ELASTIC )
		{
			Sandbox_CreateElastic( pA, pB, worldA, worldB, dc.flParam1, dc.flParam2 );
		}
	}

	CBaseEntity::SetAllowPrecache( bAllow );
	return true;
}

static void DoToolDuplicator( CBasePlayer *pPlayer, const trace_t &tr, bool bCopy )
{
	if ( bCopy )
	{
		CBaseEntity *pHit = ( tr.DidHitNonWorldEntity() && tr.m_pEnt && !tr.m_pEnt->IsPlayer() ) ? tr.m_pEnt : NULL;
		if ( !pHit )
		{
			SandboxNotify( pPlayer, "蓝图复制器：请右键对准要复制的作品" );
			return;
		}
		if ( CaptureContraptionFromEntity( pHit, g_ClipboardDupe ) )
		{
			char msg[128];
			Q_snprintf( msg, sizeof( msg ), "已复制蓝图：%d 个零件, %d 条约束 (左键粘贴)",
				g_ClipboardDupe.entities.Count(), g_ClipboardDupe.constraints.Count() );
			SandboxNotify( pPlayer, msg );
		}
		else
		{
			SandboxNotify( pPlayer, "蓝图复制失败" );
		}
		return;
	}

	if ( !g_ClipboardDupe.IsValid() )
	{
		SandboxNotify( pPlayer, "剪贴板为空！请先右键复制一个作品，或从 Q 菜单加载存档" );
		return;
	}
	if ( tr.fraction >= 1.0f )
		return;

	Vector spawnOrigin = tr.endpos + Vector( 0.0f, 0.0f, 12.0f );
	float spawnYaw = pPlayer ? pPlayer->EyeAngles().y : 0.0f;
	if ( PasteBlueprintAt( pPlayer, g_ClipboardDupe, spawnOrigin, spawnYaw ) )
	{
		char msg[128];
		Q_snprintf( msg, sizeof( msg ), "已粘贴蓝图：%d 个零件, %d 条约束!",
			g_ClipboardDupe.entities.Count(), g_ClipboardDupe.constraints.Count() );
		SandboxNotify( pPlayer, msg );
	}
}

//=============================================================================
// Unified Tool Gun Dispatcher (called from weapon_toolgun.cpp)
//=============================================================================
void Sandbox_ExecuteToolMode( CBasePlayer *pPlayer, const char *pszMode, bool bSecondary, const trace_t &tr )
{
	if ( !pPlayer || !pszMode || !pszMode[0] )
		return;

	CBaseEntity *pHitEnt = ( tr.DidHitNonWorldEntity() && tr.m_pEnt && !tr.m_pEnt->IsPlayer() ) ? tr.m_pEnt : NULL;

	if ( !Q_stricmp( pszMode, "weld" ) )
		DoToolWeld( pPlayer, pHitEnt, bSecondary );
	else if ( !Q_stricmp( pszMode, "duplicator" ) )
		DoToolDuplicator( pPlayer, tr, bSecondary );
	else if ( !Q_stricmp( pszMode, "rope" ) )
		DoToolRope( pPlayer, tr, bSecondary );
	else if ( !Q_stricmp( pszMode, "axis" ) )
		DoToolAxis( pPlayer, tr, bSecondary );
	else if ( !Q_stricmp( pszMode, "elastic" ) )
		DoToolElastic( pPlayer, tr, bSecondary );
	else if ( !Q_stricmp( pszMode, "thruster" ) )
		DoToolThruster( pPlayer, tr, bSecondary );
	else if ( !Q_stricmp( pszMode, "balloon" ) )
		DoToolBalloon( pPlayer, tr, bSecondary );
	else if ( !Q_stricmp( pszMode, "wheel" ) )
		DoToolWheel( pPlayer, tr, bSecondary );
	else if ( !Q_stricmp( pszMode, "dynamite" ) )
		DoToolDynamite( pPlayer, tr, bSecondary );
	else if ( !Q_stricmp( pszMode, "remover" ) )
		DoToolRemove( pPlayer, pHitEnt );
	else if ( !Q_stricmp( pszMode, "freeze" ) )
		DoToolFreeze( pPlayer, pHitEnt );
	else if ( !Q_stricmp( pszMode, "duplicate" ) )
		DoToolDuplicate( pPlayer, pHitEnt );
	else if ( !Q_stricmp( pszMode, "material" ) )
		DoToolMaterial( pPlayer, pHitEnt, bSecondary );
	else if ( !Q_stricmp( pszMode, "color" ) )
	{
		if ( !pHitEnt )
		{
			SandboxNotify( pPlayer, "请先准星对准物体" );
		}
		else if ( bSecondary )
		{
			pHitEnt->SetRenderMode( kRenderNormal );
			pHitEnt->SetRenderColor( 255, 255, 255, 255 );
			SandboxNotify( pPlayer, "已还原物体原色" );
		}
		else
		{
			pHitEnt->SetRenderMode( kRenderNormal );
			pHitEnt->SetRenderColor( random->RandomInt( 40, 255 ), random->RandomInt( 40, 255 ), random->RandomInt( 40, 255 ), 255 );
			SandboxNotify( pPlayer, "已随机染色 (右键还原)" );
		}
	}
	else if ( !Q_stricmp( pszMode, "nocollide" ) )
	{
		if ( !pHitEnt )
		{
			SandboxNotify( pPlayer, "请先准星对准物体" );
		}
		else if ( pHitEnt->GetCollisionGroup() == COLLISION_GROUP_DEBRIS )
		{
			pHitEnt->SetCollisionGroup( COLLISION_GROUP_NONE );
			SandboxNotify( pPlayer, "已恢复碰撞" );
		}
		else
		{
			pHitEnt->SetCollisionGroup( COLLISION_GROUP_DEBRIS );
			SandboxNotify( pPlayer, "已开启无碰撞 (NoCollide)" );
		}
	}
	else if ( !Q_stricmp( pszMode, "upright" ) )
	{
		if ( !pHitEnt || !pHitEnt->VPhysicsGetObject() )
		{
			SandboxNotify( pPlayer, "请先准星对准物理物体" );
		}
		else
		{
			CBaseEntity *pCtrl = CreateKeepUpright( pHitEnt->GetAbsOrigin(), vec3_angle, pHitEnt, 90.0f, true );
			if ( pCtrl )
			{
				Sandbox_PushUndoEntity( pCtrl, "KeepUpright" );
				SandboxNotify( pPlayer, "已开启保持直立" );
			}
		}
	}
	else if ( !Q_stricmp( pszMode, "ignite" ) )
	{
		CBaseAnimating *pAnim = pHitEnt ? pHitEnt->GetBaseAnimating() : NULL;
		if ( pAnim )
		{
			pAnim->Ignite( 20.0f );
			SandboxNotify( pPlayer, "已点燃目标" );
		}
		else
		{
			SandboxNotify( pPlayer, "请先准星对准可点燃物体" );
		}
	}
	else if ( !Q_stricmp( pszMode, "explode" ) )
	{
		ExplosionCreate( tr.endpos + tr.plane.normal * 8.0f, vec3_angle, pPlayer, 150, 220, true );
		SandboxNotify( pPlayer, "引爆!" );
	}
	else if ( !Q_stricmp( pszMode, "launch" ) )
	{
		if ( pHitEnt && pHitEnt->VPhysicsGetObject() )
		{
			Vector forward;
			pPlayer->EyeVectors( &forward );
			IPhysicsObject *pPhys = pHitEnt->VPhysicsGetObject();
			pPhys->EnableMotion( true );
			pPhys->Wake();
			Vector vel = forward * 1600.0f + Vector( 0, 0, 250.0f );
			pPhys->AddVelocity( &vel, NULL );
			SandboxNotify( pPlayer, "已发射物体!" );
		}
		else
		{
			SandboxNotify( pPlayer, "请先准星对准物理物体" );
		}
	}
}

void Sandbox_ToolReload( CBasePlayer *pPlayer, const trace_t &tr )
{
	CBaseEntity *pHitEnt = ( tr.DidHitNonWorldEntity() && tr.m_pEnt && !tr.m_pEnt->IsPlayer() ) ? tr.m_pEnt : NULL;
	DoToolClearConstraints( pPlayer, pHitEnt );
}

//=============================================================================
// Console Command Wrappers (preserve full compatibility with Q-Menu & scripts)
//=============================================================================
static void CC_GMod_Remove( void )        { CBasePlayer *p = UTIL_GetCommandClient(); DoToolRemove( p, TraceAimEntity( p ) ); }
static void CC_GMod_ToolFreeze( void )    { CBasePlayer *p = UTIL_GetCommandClient(); DoToolFreeze( p, TraceAimEntity( p ) ); }
static void CC_GMod_ToolDuplicate( void ) { CBasePlayer *p = UTIL_GetCommandClient(); DoToolDuplicate( p, TraceAimEntity( p ) ); }
static void CC_GMod_ToolWeld( void )      { CBasePlayer *p = UTIL_GetCommandClient(); DoToolWeld( p, TraceAimEntity( p ), false ); }
static void CC_GMod_ToolRope( void )      { CBasePlayer *p = UTIL_GetCommandClient(); trace_t tr; TraceAimEntity( p, &tr ); DoToolRope( p, tr, false ); }
static void CC_GMod_ToolAxis( void )      { CBasePlayer *p = UTIL_GetCommandClient(); trace_t tr; TraceAimEntity( p, &tr ); DoToolAxis( p, tr, false ); }
static void CC_GMod_ToolElastic( void )   { CBasePlayer *p = UTIL_GetCommandClient(); trace_t tr; TraceAimEntity( p, &tr ); DoToolElastic( p, tr, false ); }
static void CC_GMod_ToolThruster( void )  { CBasePlayer *p = UTIL_GetCommandClient(); trace_t tr; TraceAimEntity( p, &tr ); DoToolThruster( p, tr, false ); }
static void CC_GMod_ThrustersToggle( void ){ CBasePlayer *p = UTIL_GetCommandClient(); trace_t tr; DoToolThruster( p, tr, true ); }
static void CC_GMod_ToolBalloon( void )   { CBasePlayer *p = UTIL_GetCommandClient(); trace_t tr; TraceAimEntity( p, &tr ); DoToolBalloon( p, tr, false ); }
static void CC_GMod_BalloonsPop( void )   { CBasePlayer *p = UTIL_GetCommandClient(); trace_t tr; DoToolBalloon( p, tr, true ); }
static void CC_GMod_ToolWheel( void )     { CBasePlayer *p = UTIL_GetCommandClient(); trace_t tr; TraceAimEntity( p, &tr ); DoToolWheel( p, tr, false ); }
static void CC_GMod_WheelsDrive( void )   { CBasePlayer *p = UTIL_GetCommandClient(); trace_t tr; DoToolWheel( p, tr, true ); }
static void CC_GMod_ToolDynamite( void )  { CBasePlayer *p = UTIL_GetCommandClient(); trace_t tr; TraceAimEntity( p, &tr ); DoToolDynamite( p, tr, false ); }
static void CC_GMod_DynamiteDet( void )   { CBasePlayer *p = UTIL_GetCommandClient(); trace_t tr; DoToolDynamite( p, tr, true ); }
static void CC_GMod_ToolMaterial( void )  { CBasePlayer *p = UTIL_GetCommandClient(); DoToolMaterial( p, TraceAimEntity( p ), false ); }
static void CC_GMod_ToolClearConst( void ){ CBasePlayer *p = UTIL_GetCommandClient(); DoToolClearConstraints( p, TraceAimEntity( p ) ); }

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

static void CC_GMod_ToolIgnite( void )
{
	CBasePlayer *p = UTIL_GetCommandClient();
	trace_t tr; TraceAimEntity( p, &tr );
	Sandbox_ExecuteToolMode( p, "ignite", false, tr );
}

static void CC_GMod_ToolExplode( void )
{
	CBasePlayer *p = UTIL_GetCommandClient();
	trace_t tr; TraceAimEntity( p, &tr );
	Sandbox_ExecuteToolMode( p, "explode", false, tr );
}

static void CC_GMod_ToolNoCollide( void )
{
	CBasePlayer *p = UTIL_GetCommandClient();
	trace_t tr; TraceAimEntity( p, &tr );
	Sandbox_ExecuteToolMode( p, "nocollide", false, tr );
}

static void CC_GMod_ToolUpright( void )
{
	CBasePlayer *p = UTIL_GetCommandClient();
	trace_t tr; TraceAimEntity( p, &tr );
	Sandbox_ExecuteToolMode( p, "upright", false, tr );
}

static void CC_GMod_ToolLaunch( void )
{
	CBasePlayer *p = UTIL_GetCommandClient();
	trace_t tr; TraceAimEntity( p, &tr );
	Sandbox_ExecuteToolMode( p, "launch", false, tr );
}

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

static ConCommand gmod_remove( "gmod_remove", CC_GMod_Remove, "Remove the entity under the crosshair." );
static ConCommand gmod_tool_freeze( "gmod_tool_freeze", CC_GMod_ToolFreeze, "Toggle freeze on the physics object under crosshair." );
static ConCommand gmod_unfreeze_all( "gmod_unfreeze_all", CC_GMod_UnfreezeAll, "Unfreeze all physics props and ragdolls." );
static ConCommand gmod_tool_duplicate( "gmod_tool_duplicate", CC_GMod_ToolDuplicate, "Duplicate the prop or NPC under crosshair." );
static ConCommand gmod_tool_weld( "gmod_tool_weld", CC_GMod_ToolWeld, "Weld two physics objects together (A then B/world)." );
static ConCommand gmod_tool_rope( "gmod_tool_rope", CC_GMod_ToolRope, "Connect two physics objects with a rope." );
static ConCommand gmod_tool_axis( "gmod_tool_axis", CC_GMod_ToolAxis, "Create a rotational hinge axis between A and B/world." );
static ConCommand gmod_tool_elastic( "gmod_tool_elastic", CC_GMod_ToolElastic, "Connect two objects with an elastic spring." );
static ConCommand gmod_tool_thruster( "gmod_tool_thruster", CC_GMod_ToolThruster, "Attach a live rocket thruster at crosshair." );
static ConCommand gmod_thrusters_toggle( "gmod_thrusters_toggle", CC_GMod_ThrustersToggle, "Toggle all sandbox thrusters ON/OFF." );
static ConCommand gmod_tool_balloon( "gmod_tool_balloon", CC_GMod_ToolBalloon, "Attach a buoyant balloon at crosshair." );
static ConCommand gmod_balloons_pop( "gmod_balloons_pop", CC_GMod_BalloonsPop, "Pop all sandbox balloons." );
static ConCommand gmod_tool_wheel( "gmod_tool_wheel", CC_GMod_ToolWheel, "Attach a motorized wheel at crosshair." );
static ConCommand gmod_wheels_drive( "gmod_wheels_drive", CC_GMod_WheelsDrive, "Cycle motorized wheel drive (Forward/Reverse/Stop)." );
static ConCommand gmod_tool_dynamite( "gmod_tool_dynamite", CC_GMod_ToolDynamite, "Place sticky remote dynamite at crosshair." );
static ConCommand gmod_dynamite_detonate( "gmod_dynamite_detonate", CC_GMod_DynamiteDet, "Detonate all placed sandbox dynamite." );
static ConCommand gmod_tool_material( "gmod_tool_material", CC_GMod_ToolMaterial, "Cycle visual material/renderFX preset on aimed entity." );
static ConCommand gmod_tool_clear_constraints( "gmod_tool_clear_constraints", CC_GMod_ToolClearConst, "Clear constraints attached to aimed entity." );
static ConCommand gmod_tool_ignite( "gmod_tool_ignite", CC_GMod_ToolIgnite, "Ignite the entity under crosshair." );
static ConCommand gmod_tool_explode( "gmod_tool_explode", CC_GMod_ToolExplode, "Create an explosion at the crosshair." );
static ConCommand gmod_tool_nocollide( "gmod_tool_nocollide", CC_GMod_ToolNoCollide, "Toggle NoCollide on entity under crosshair." );
static ConCommand gmod_tool_upright( "gmod_tool_upright", CC_GMod_ToolUpright, "Keep aimed physics object upright." );
static ConCommand gmod_tool_color( "gmod_tool_color", CC_GMod_ToolColor, "Color entity under crosshair (random or r g b [a])." );
static void CC_GMod_DupeCopy( void )
{
	CBasePlayer *p = UTIL_GetCommandClient();
	trace_t tr; TraceAimEntity( p, &tr );
	DoToolDuplicator( p, tr, true );
}

static void CC_GMod_DupePaste( void )
{
	CBasePlayer *p = UTIL_GetCommandClient();
	trace_t tr; TraceAimEntity( p, &tr );
	DoToolDuplicator( p, tr, false );
}

static void CC_GMod_DupeSave( const CCommand &args )
{
	CBasePlayer *p = UTIL_GetCommandClient();
	const char *slot = ( args.ArgC() >= 2 ) ? args[1] : "slot1";
	trace_t tr;
	CBaseEntity *pHit = TraceAimEntity( p, &tr );
	if ( pHit )
		CaptureContraptionFromEntity( pHit, g_ClipboardDupe );

	if ( !g_ClipboardDupe.IsValid() )
	{
		SandboxNotify( p, "请先准星对准作品再保存蓝图" );
		return;
	}
	if ( SaveBlueprintToFile( g_ClipboardDupe, slot ) )
	{
		char msg[128];
		Q_snprintf( msg, sizeof( msg ), "已保存蓝图 [%s]: %d 零件 / %d 约束",
			slot, g_ClipboardDupe.entities.Count(), g_ClipboardDupe.constraints.Count() );
		SandboxNotify( p, msg );
	}
	else
	{
		SandboxNotify( p, "保存蓝图文件失败" );
	}
}

static void CC_GMod_DupeLoad( const CCommand &args )
{
	CBasePlayer *p = UTIL_GetCommandClient();
	const char *slot = ( args.ArgC() >= 2 ) ? args[1] : "slot1";
	if ( !LoadBlueprintFromFile( slot, g_ClipboardDupe ) )
	{
		char msg[128];
		Q_snprintf( msg, sizeof( msg ), "未找到蓝图存档 [%s]", slot );
		SandboxNotify( p, msg );
		return;
	}
	trace_t tr;
	TraceAimEntity( p, &tr );
	if ( tr.fraction < 1.0f )
	{
		PasteBlueprintAt( p, g_ClipboardDupe, tr.endpos + Vector( 0, 0, 12.0f ), p ? p->EyeAngles().y : 0.0f );
		char msg[128];
		Q_snprintf( msg, sizeof( msg ), "已加载并生成蓝图 [%s] (%d 零件)", slot, g_ClipboardDupe.entities.Count() );
		SandboxNotify( p, msg );
	}
	else
	{
		char msg[128];
		Q_snprintf( msg, sizeof( msg ), "已载入蓝图 [%s] 到剪贴板，用工具枪左键粘贴", slot );
		SandboxNotify( p, msg );
	}
}

static void CC_GMod_DupeList( void )
{
	if ( !filesystem )
		return;
	FileFindHandle_t h;
	const char *fn = filesystem->FindFirstEx( "dupes/*.dupe", "MOD", &h );
	int n = 0;
	Msg( "=== Saved Sandbox Blueprints (dupes/) ===\n" );
	while ( fn )
	{
		Msg( "  - %s\n", fn );
		++n;
		fn = filesystem->FindNext( h );
	}
	if ( h != FILESYSTEM_INVALID_FIND_HANDLE )
		filesystem->FindClose( h );
	Msg( "Total: %d blueprint(s)\n", n );
}

static ConCommand gmod_dupe_copy( "gmod_dupe_copy", CC_GMod_DupeCopy, "Copy aimed contraption (with all constraints) to Duplicator clipboard." );
static ConCommand gmod_dupe_paste( "gmod_dupe_paste", CC_GMod_DupePaste, "Paste Duplicator clipboard contraption at crosshair." );
static ConCommand gmod_dupe_save( "gmod_dupe_save", CC_GMod_DupeSave, "Save aimed/copied contraption to dupes/<name>.dupe." );
static ConCommand gmod_dupe_load( "gmod_dupe_load", CC_GMod_DupeLoad, "Load and paste dupes/<name>.dupe at crosshair." );
static ConCommand gmod_dupe_list( "gmod_dupe_list", CC_GMod_DupeList, "List all saved contraption blueprints in dupes/." );
static ConCommand gmod_tool_launch( "gmod_tool_launch", CC_GMod_ToolLaunch, "Apply a strong forward impulse to aimed physics object." );
