//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: GMod-style Physics Gun (shared client + server implementation).
//   - LMB: grab/hold props, ragdolls (per-bone), vehicles, and live NPCs
//   - RMB while holding: freeze held physics body in place (with release latch)
//   - R: single-tap unfreeze held/aimed prop; double-tap unfreeze all frozen
//   - E + Mouse/Touch drag: 360-degree view-space rotation (Shift+E snaps)
//   - E + Left/Right: roll spin; E + Forward/Back or Wheel: push/pull distance
//   - Visuals driven by persistent networked physgun_beam entity
//
//=============================================================================//

#include "cbase.h"
#include "basehlcombatweapon_shared.h"
#include "beam_shared.h"
#include "gamerules.h"
#include "vphysics/constraints.h"
#include "physics.h"
#include "in_buttons.h"
#include "soundenvelope.h"
#include "engine/IEngineSound.h"
#include "physics_saverestore.h"

#ifdef CLIENT_DLL
#include "hud.h"
#include "c_baseplayer.h"
#include "c_baseviewmodel.h"
#include "c_baseanimating.h"
#include "ragdoll.h"
#include "iinput.h"
#include "model_types.h"
#else
#include "player.h"
#include "baseviewmodel.h"
#include "player_pickup.h"
#include "physics_prop_ragdoll.h"
#include "props.h"
#include "ai_basenpc.h"
#include "hl2/weapon_physcannon.h"
#include "physgun_beam.h"
#endif

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

#ifndef CLIENT_DLL
ConVar physgun_timeToArrive( "physgun_timeToArrive", "0.05", FCVAR_ARCHIVE | FCVAR_REPLICATED, "Physgun: seconds for held object to reach target" );
ConVar physgun_timeToArriveRagdoll( "physgun_timeToArriveRagdoll", "0.1", FCVAR_ARCHIVE | FCVAR_REPLICATED, "Physgun: seconds for held ragdoll to reach target" );
ConVar physgun_teleportDistance( "physgun_teleportDistance", "0", FCVAR_ARCHIVE | FCVAR_REPLICATED, "Physgun: distance at which held object teleports" );
ConVar physgun_maxSpeed( "physgun_maxSpeed", "5000", FCVAR_ARCHIVE | FCVAR_REPLICATED, "Physgun: maximum linear speed" );
ConVar physgun_maxAngular( "physgun_maxAngular", "5000", FCVAR_ARCHIVE | FCVAR_REPLICATED, "Physgun: maximum angular speed" );
ConVar physgun_maxSpeedDamping( "physgun_maxSpeedDamping", "10000", FCVAR_ARCHIVE | FCVAR_REPLICATED, "Physgun: linear speed damping threshold" );
ConVar physgun_maxAngularDamping( "physgun_maxAngularDamping", "10000", FCVAR_ARCHIVE | FCVAR_REPLICATED, "Physgun: angular speed damping threshold" );
ConVar physgun_DampingFactor( "physgun_DampingFactor", "0.8", FCVAR_ARCHIVE | FCVAR_REPLICATED, "Physgun: movement damping factor" );
#endif

ConVar physgun_rotation_sensitivity( "physgun_rotation_sensitivity", "0.05", FCVAR_ARCHIVE | FCVAR_REPLICATED, "Physgun: E+mouse rotation (degrees per count)" );
ConVar physgun_wheelspeed( "physgun_wheelspeed", "10", FCVAR_ARCHIVE | FCVAR_REPLICATED, "Physgun: wheel push/pull distance per notch" );
ConVar physgun_minrange( "physgun_minrange", "40", FCVAR_ARCHIVE | FCVAR_REPLICATED, "Physgun: minimum hold distance" );
ConVar physgun_maxrange( "physgun_maxrange", "4096", FCVAR_ARCHIVE | FCVAR_REPLICATED, "Physgun: maximum hold distance" );
ConVar phys_spinspeed( "phys_spinspeed", "200", FCVAR_ARCHIVE | FCVAR_REPLICATED, "Physgun: E+A/D roll spin speed (deg/s)" );
ConVar gm_snapangles( "gm_snapangles", "45", FCVAR_ARCHIVE | FCVAR_REPLICATED, "Physgun: Shift+E angle snap grid (degrees, 0 disables)" );
ConVar gm_snapgrid( "gm_snapgrid", "0", FCVAR_ARCHIVE | FCVAR_REPLICATED, "Physgun: world position snap grid (0 disables)" );

static IPhysicsObject *GetPhysObjFromPhysicsBone( CBaseEntity *pEntity, short physicsbone )
{
	if ( pEntity == NULL || physicsbone < 0 )
		return NULL;
	if ( pEntity->IsNPC() )
		return pEntity->VPhysicsGetObject();

	IPhysicsObject *pList[VPHYSICS_MAX_OBJECT_LIST_COUNT];
	int count = pEntity->VPhysicsGetObjectList( pList, ARRAYSIZE( pList ) );
	if ( physicsbone >= count || physicsbone >= ARRAYSIZE( pList ) )
		return NULL;
	return pList[physicsbone];
}

bool Physgun_GetPhysicsBoneMatrix( CBaseEntity *pEntity, int physicsbone, matrix3x4_t &matrix )
{
	if ( pEntity == NULL || physicsbone < 0 || physicsbone > SHRT_MAX )
		return false;

	IPhysicsObject *pObject = GetPhysObjFromPhysicsBone( pEntity, (short)physicsbone );
	if ( pObject != NULL )
	{
		pObject->GetPositionMatrix( &matrix );
		return true;
	}

#ifdef CLIENT_DLL
	MatrixCopy( pEntity->EntityToWorldTransform(), matrix );
	return true;
#else
	return false;
#endif
}

static bool Physgun_IsRagdoll( CBaseEntity *pEntity )
{
	CBaseAnimating *pAnimating = pEntity != NULL ? pEntity->GetBaseAnimating() : NULL;
	return pAnimating != NULL && pAnimating->IsRagdoll();
}

//-----------------------------------------------------------------------------
// Motion controller for held VPhysics objects
//-----------------------------------------------------------------------------
class CPhysGunControllerPoint : public IMotionEvent
{
	DECLARE_SIMPLE_DATADESC();

public:
	CPhysGunControllerPoint( void );
	~CPhysGunControllerPoint( void );

	void AttachEntity( CBasePlayer *pPlayer, CBaseEntity *pEntity, IPhysicsObject *pPhys, short physicsbone, const Vector &vGrabPosition );
	void DetachEntity( void );
	bool UpdateObject( CBasePlayer *pPlayer, CBaseEntity *pEntity );
	void SetTargetPosition( const Vector &target, const QAngle &targetOrientation );
	bool IsAttachedObjectValid( void ) const;

	QAngle TransformAnglesToPlayerSpace( const QAngle &anglesIn, CBasePlayer *pPlayer );
	QAngle TransformAnglesFromPlayerSpace( const QAngle &anglesIn, CBasePlayer *pPlayer );

	IMotionEvent::simresult_e Simulate( IPhysicsMotionController *pController, IPhysicsObject *pObject, float deltaTime, Vector &linear, AngularImpulse &angular );

	Vector		m_localPosition;
	Vector		m_targetPosition;
	Vector		m_worldPosition;
	float		m_saveDamping;
	float		m_saveMass;
	float		m_maxAcceleration;
	Vector		m_maxAngularAcceleration;
	EHANDLE		m_attachedEntity;
	short		m_attachedPhysicsBone;
	QAngle		m_targetRotation;
	float		m_timeToArrive;

	IPhysicsMotionController *m_controller;
	IPhysicsObject *m_pAttachedObject;

private:
	hlshadowcontrol_params_t m_shadow;
};

BEGIN_SIMPLE_DATADESC( CPhysGunControllerPoint )
	DEFINE_FIELD( m_localPosition,			FIELD_VECTOR ),
	DEFINE_FIELD( m_targetPosition,			FIELD_POSITION_VECTOR ),
	DEFINE_FIELD( m_worldPosition,			FIELD_POSITION_VECTOR ),
	DEFINE_FIELD( m_saveDamping,			FIELD_FLOAT ),
	DEFINE_FIELD( m_saveMass,				FIELD_FLOAT ),
	DEFINE_FIELD( m_maxAcceleration,		FIELD_FLOAT ),
	DEFINE_FIELD( m_maxAngularAcceleration,	FIELD_VECTOR ),
	DEFINE_FIELD( m_attachedEntity,			FIELD_EHANDLE ),
	DEFINE_FIELD( m_attachedPhysicsBone,	FIELD_SHORT ),
	DEFINE_FIELD( m_targetRotation,			FIELD_VECTOR ),
	DEFINE_FIELD( m_timeToArrive,			FIELD_FLOAT ),
END_DATADESC()

CPhysGunControllerPoint::CPhysGunControllerPoint( void )
{
	m_shadow.dampFactor = 0.8f;
	m_shadow.teleportDistance = 0.0f;
	m_shadow.maxSpeed = 5000.0f;
	m_shadow.maxAngular = 5000.0f;
	m_shadow.maxDampSpeed = 10000.0f;
	m_shadow.maxDampAngular = 10000.0f;
	m_attachedEntity = NULL;
	m_attachedPhysicsBone = 0;
	m_controller = NULL;
	m_pAttachedObject = NULL;
	m_saveDamping = 0.0f;
	m_saveMass = -1.0f;
	m_maxAcceleration = 0.0f;
	m_maxAngularAcceleration = vec3_origin;
	m_localPosition = vec3_origin;
	m_targetPosition = vec3_origin;
	m_worldPosition = vec3_origin;
	m_targetRotation = vec3_angle;
	m_timeToArrive = 0.05f;
}

CPhysGunControllerPoint::~CPhysGunControllerPoint( void )
{
	DetachEntity();
}

QAngle CPhysGunControllerPoint::TransformAnglesToPlayerSpace( const QAngle &anglesIn, CBasePlayer *pPlayer )
{
	matrix3x4_t test;
	QAngle angleTest = pPlayer->EyeAngles();
	angleTest.x = 0;
	AngleMatrix( angleTest, test );
	return TransformAnglesToLocalSpace( anglesIn, test );
}

QAngle CPhysGunControllerPoint::TransformAnglesFromPlayerSpace( const QAngle &anglesIn, CBasePlayer *pPlayer )
{
	matrix3x4_t test;
	QAngle angleTest = pPlayer->EyeAngles();
	angleTest.x = 0;
	AngleMatrix( angleTest, test );
	return TransformAnglesToWorldSpace( anglesIn, test );
}

bool CPhysGunControllerPoint::IsAttachedObjectValid( void ) const
{
	return m_pAttachedObject != NULL &&
		GetPhysObjFromPhysicsBone( m_attachedEntity, m_attachedPhysicsBone ) == m_pAttachedObject;
}

void CPhysGunControllerPoint::SetTargetPosition( const Vector &target, const QAngle &targetOrientation )
{
	if ( !IsAttachedObjectValid() || !target.IsValid() || !targetOrientation.IsValid() )
		return;

	Vector worldGrab, origin;
	m_pAttachedObject->LocalToWorld( &worldGrab, m_localPosition );
	m_pAttachedObject->GetPosition( &origin, NULL );
	m_targetPosition = target;
	m_shadow.targetPosition = target - ( worldGrab - origin );
	m_shadow.targetRotation = targetOrientation;
	m_pAttachedObject->Wake();
}

void CPhysGunControllerPoint::AttachEntity( CBasePlayer *pPlayer, CBaseEntity *pEntity, IPhysicsObject *pPhys, short physicsbone, const Vector &vGrabPosition )
{
	DetachEntity();
	m_attachedEntity = pEntity;
	m_attachedPhysicsBone = physicsbone;
	m_pAttachedObject = pPhys;
	pPhys->WorldToLocal( &m_localPosition, vGrabPosition );
	m_worldPosition = vGrabPosition;
	m_saveMass = pPhys->GetMass();

	bool bPreserveMass = Physgun_IsRagdoll( pEntity ) || m_saveMass > 45678.0f ||
		FClassnameIs( pEntity, "prop_vehicle_jeep" ) ||
		FClassnameIs( pEntity, "prop_vehicle_apc" ) ||
		FClassnameIs( pEntity, "prop_vehicle_airboat" );
	if ( bPreserveMass )
		m_saveMass = -1.0f;
	else if ( m_saveMass != 45678.0f )
		pPhys->SetMass( 45678.0f );

	pPhys->EnableMotion( true );
	pPhys->Wake();

	m_controller = physenv->CreateMotionController( this );
	m_controller->AttachObject( pPhys, true );
	m_controller->SetPriority( IPhysicsMotionController::HIGH_PRIORITY );

	QAngle angles;
	pPhys->GetPosition( NULL, &angles );
	SetTargetPosition( vGrabPosition, angles );
	m_targetRotation = TransformAnglesToPlayerSpace( angles, pPlayer );
}

void CPhysGunControllerPoint::DetachEntity( void )
{
	if ( IsAttachedObjectValid() )
	{
		m_pAttachedObject->Wake();
		if ( m_saveMass > 0.0f && m_saveMass != 45678.0f )
			m_pAttachedObject->SetMass( m_saveMass );
	}
	if ( physenv != NULL && m_controller != NULL )
		physenv->DestroyMotionController( m_controller );
	m_controller = NULL;
	m_pAttachedObject = NULL;
	m_attachedEntity = NULL;
	m_attachedPhysicsBone = 0;
	m_saveMass = -1.0f;
	m_targetPosition = vec3_origin;
	m_worldPosition = vec3_origin;
}

bool CPhysGunControllerPoint::UpdateObject( CBasePlayer *pPlayer, CBaseEntity *pEntity )
{
	return pEntity != NULL && IsAttachedObjectValid();
}

IMotionEvent::simresult_e CPhysGunControllerPoint::Simulate( IPhysicsMotionController *pController, IPhysicsObject *pObject, float deltaTime, Vector &linear, AngularImpulse &angular )
{
	linear.Init();
	angular.Init();
	if ( !IsAttachedObjectValid() || pObject != m_pAttachedObject ||
		!m_shadow.targetPosition.IsValid() || !m_shadow.targetRotation.IsValid() ||
		!IsFinite( deltaTime ) || deltaTime <= 0.0f )
		return SIM_NOTHING;

	hlshadowcontrol_params_t shadowParams = m_shadow;
#ifndef CLIENT_DLL
	shadowParams.maxSpeed = physgun_maxSpeed.GetFloat();
	shadowParams.maxAngular = physgun_maxAngular.GetFloat();
	shadowParams.maxDampSpeed = physgun_maxSpeedDamping.GetFloat();
	shadowParams.maxDampAngular = physgun_maxAngularDamping.GetFloat();
	shadowParams.teleportDistance = physgun_teleportDistance.GetFloat();
	shadowParams.dampFactor = physgun_DampingFactor.GetFloat();

	if ( FClassnameIs( m_attachedEntity, "prop_vehicle_jeep" ) )
	{
		QAngle currentAngles;
		pObject->GetPosition( NULL, &currentAngles );
		if ( !currentAngles.IsValid() )
			return SIM_NOTHING;

		Vector currentForward, targetForward;
		AngleVectors( currentAngles, &currentForward );
		AngleVectors( shadowParams.targetRotation, &targetForward );
		float overlap = fabsf( currentForward.x * targetForward.x ) +
			fabsf( currentForward.y * targetForward.y ) +
			fabsf( currentForward.z * targetForward.z );
		shadowParams.maxAngular *= ( 1.0f - overlap );
	}

	float flTimeToArrive = Physgun_IsRagdoll( m_attachedEntity )
		? physgun_timeToArriveRagdoll.GetFloat()
		: physgun_timeToArrive.GetFloat();
	m_timeToArrive = pObject->ComputeShadowControl( shadowParams, flTimeToArrive, deltaTime );
#else
	m_timeToArrive = pObject->ComputeShadowControl( shadowParams, ( TICK_INTERVAL * 2 ), deltaTime );
#endif

	linear.Init();
	angular.Init();
	return SIM_LOCAL_ACCELERATION;
}

//-----------------------------------------------------------------------------
// Weapon class (aliased as WeaponGravityGun / weapon_physgun)
//-----------------------------------------------------------------------------
#ifdef CLIENT_DLL
#define CWeaponGravityGun C_WeaponGravityGun
#endif

class CWeaponGravityGun : public CBaseHLCombatWeapon
{
	DECLARE_DATADESC();

public:
	DECLARE_CLASS( CWeaponGravityGun, CBaseHLCombatWeapon );
	DECLARE_NETWORKCLASS();
	DECLARE_PREDICTABLE();

	CWeaponGravityGun();

#ifdef CLIENT_DLL
	int KeyInput( int down, ButtonCode_t keynum, const char *pszCurrentBinding )
	{
		if ( gHUD.m_iKeyBits & IN_ATTACK )
		{
			switch ( keynum )
			{
			case MOUSE_WHEEL_UP:
				gHUD.m_iKeyBits |= IN_WEAPON1;
				return 0;

			case MOUSE_WHEEL_DOWN:
				gHUD.m_iKeyBits |= IN_WEAPON2;
				return 0;
			}
		}

		return BaseClass::KeyInput( down, keynum, pszCurrentBinding );
	}

	bool OwnsBeam( C_BaseEntity *pBeam ) const { return m_hBeam.Get() == pBeam; }
#endif

	void Spawn( void );
	void OnRestore( void );
	void Precache( void );

	virtual void UpdateOnRemove( void );
	void PrimaryAttack( void );
	void SecondaryAttack( void );
	void PlayAttackAnimation( void );
	void ItemPreFrame( void );
	void ItemPostFrame( void );
	virtual bool Deploy( void );
	virtual bool Holster( CBaseCombatWeapon *pSwitchingTo )
	{
		EffectDestroy();
#ifndef CLIENT_DLL
		RemoveBeam();
#endif
		return BaseClass::Holster( pSwitchingTo );
	}

	bool Reload( void );
	void Drop( const Vector &vecVelocity )
	{
		EffectDestroy();
#ifndef CLIENT_DLL
		RemoveBeam();
		UTIL_Remove( this );
#endif
	}

	bool HasAnyAmmo( void ) { return true; }

	void AttachObject( CBaseEntity *pEdict, IPhysicsObject *pPhysics, short physicsbone, const Vector &start, const Vector &end, float distance );
	void UpdateObject( void );
	void DetachObject( void );
	void TraceLine( trace_t *ptr );

	void EffectCreate( void );
#ifndef CLIENT_DLL
	CPhysBeam *EnsureBeam( CBasePlayer *pOwner );
	void RemoveBeam( void );
	void RecordFrozenEntity( CBaseEntity *pEntity, int physicsbone );
	void UnfreezeEntity( CBaseEntity *pEntity );
	void UnfreezeAll( void );
#endif
	void EffectUpdate( void );
	void EffectDestroy( void );

	int ObjectCaps( void )
	{
		int caps = BaseClass::ObjectCaps();
		if ( m_active )
			caps |= FCAP_DIRECTIONAL_USE;
		return caps;
	}

	bool IsHolding( void ) const { return m_hObject != NULL; }
	CBaseEntity *GetHeldEntity( void ) const { return m_hObject; }
	void AdjustDistance( float flDelta )
	{
		m_distance = clamp( m_distance + flDelta,
			physgun_minrange.GetFloat(), physgun_maxrange.GetFloat() );
	}

private:
	CNetworkVar( int, m_active );
	bool m_useDown;
	bool m_bDetaching;
	bool m_bFreezeReleaseLatch;
	CNetworkHandle( CBaseEntity, m_hObject );
	CNetworkVar( int, m_physicsBone );
	float m_distance;
	float m_movementLength;
	Vector m_originalObjectPosition;
	CNetworkVector( m_targetPosition );
	CNetworkVector( m_worldPosition );
	CNetworkVector( m_vecHoldPos );
	CNetworkHandle( CBaseEntity, m_hBeam );

#ifndef CLIENT_DLL
	float m_flLastReloadPress;
	float m_flLastReloadTap;
	bool m_bDraggingNPC;
	QAngle m_heldWorldAngles;
	Vector m_vecGrabOffset;

	struct FrozenEntry_t
	{
		EHANDLE hEntity;
		short iBone;
	};
	CUtlVector< FrozenEntry_t > m_FrozenEntities;
#endif

	CPhysGunControllerPoint m_gravCallback;
};

#ifndef CLIENT_DLL
static bool Physgun_HeldByOtherPlayer( CBaseEntity *pEntity, CBasePlayer *pOwner )
{
	for ( int i = 1; i <= gpGlobals->maxClients; ++i )
	{
		CBasePlayer *pOther = UTIL_PlayerByIndex( i );
		if ( pOther == NULL || pOther == pOwner )
			continue;
		if ( PlayerPickupControllerIsHoldingEntity( pOther->GetUseEntity(), pEntity ) ||
			PhysCannonGetHeldEntity( pOther->GetActiveWeapon() ) == pEntity )
			return true;
		CWeaponGravityGun *pGun = dynamic_cast< CWeaponGravityGun * >( pOther->GetActiveWeapon() );
		if ( pGun != NULL && pGun->GetHeldEntity() == pEntity )
			return true;
	}
	return false;
}
#endif

IMPLEMENT_NETWORKCLASS_ALIASED( WeaponGravityGun, DT_WeaponGravityGun )

BEGIN_NETWORK_TABLE( CWeaponGravityGun, DT_WeaponGravityGun )
#ifdef CLIENT_DLL
	RecvPropEHandle( RECVINFO( m_hObject ) ),
	RecvPropEHandle( RECVINFO( m_hBeam ) ),
	RecvPropInt( RECVINFO( m_physicsBone ) ),
	RecvPropVector( RECVINFO( m_vecHoldPos ) ),
	RecvPropVector( RECVINFO( m_targetPosition ) ),
	RecvPropVector( RECVINFO( m_worldPosition ) ),
	RecvPropInt( RECVINFO( m_active ) ),
#else
	SendPropEHandle( SENDINFO( m_hObject ) ),
	SendPropEHandle( SENDINFO( m_hBeam ) ),
	SendPropInt( SENDINFO( m_physicsBone ) ),
	SendPropVector( SENDINFO( m_vecHoldPos ) ),
	SendPropVector( SENDINFO( m_targetPosition ), -1, SPROP_COORD ),
	SendPropVector( SENDINFO( m_worldPosition ), -1, SPROP_COORD ),
	SendPropInt( SENDINFO( m_active ), 1, SPROP_UNSIGNED ),
#endif
END_NETWORK_TABLE()

#ifdef CLIENT_DLL
BEGIN_PREDICTION_DATA( CWeaponGravityGun )
	DEFINE_PRED_FIELD( m_hObject, FIELD_EHANDLE, FTYPEDESC_INSENDTABLE ),
	DEFINE_PRED_FIELD( m_vecHoldPos, FIELD_VECTOR, FTYPEDESC_INSENDTABLE ),
	DEFINE_PRED_FIELD( m_physicsBone, FIELD_INTEGER, FTYPEDESC_INSENDTABLE ),
	DEFINE_PRED_FIELD( m_active, FIELD_INTEGER, FTYPEDESC_INSENDTABLE ),
	DEFINE_PRED_FIELD( m_bFreezeReleaseLatch, FIELD_BOOLEAN, 0 ),
	DEFINE_PRED_FIELD( m_distance, FIELD_FLOAT, 0 ),
END_PREDICTION_DATA()
#endif

LINK_ENTITY_TO_CLASS( weapon_physgun, CWeaponGravityGun );
PRECACHE_WEAPON_REGISTER( weapon_physgun );

BEGIN_DATADESC( CWeaponGravityGun )
	DEFINE_FIELD( m_active,					FIELD_INTEGER ),
	DEFINE_FIELD( m_useDown,				FIELD_BOOLEAN ),
	DEFINE_FIELD( m_hObject,				FIELD_EHANDLE ),
	DEFINE_FIELD( m_physicsBone,			FIELD_INTEGER ),
	DEFINE_FIELD( m_distance,				FIELD_FLOAT ),
	DEFINE_FIELD( m_movementLength,			FIELD_FLOAT ),
	DEFINE_FIELD( m_originalObjectPosition,	FIELD_POSITION_VECTOR ),
#ifndef CLIENT_DLL
	DEFINE_FIELD( m_hBeam,					FIELD_EHANDLE ),
#endif
	DEFINE_EMBEDDED( m_gravCallback ),
	DEFINE_PHYSPTR( m_gravCallback.m_controller ),
END_DATADESC()

CWeaponGravityGun::CWeaponGravityGun()
{
	m_active = false;
	m_useDown = false;
	m_bDetaching = false;
	m_bFreezeReleaseLatch = false;
	m_bFiresUnderwater = true;
	m_distance = 0.0f;
	m_movementLength = 0.0f;
	m_physicsBone = 0;
	m_originalObjectPosition = vec3_origin;
	m_targetPosition = vec3_origin;
	m_worldPosition = vec3_origin;
	m_vecHoldPos = vec3_origin;
#ifndef CLIENT_DLL
	m_flLastReloadPress = 0.0f;
	m_flLastReloadTap = 0.0f;
	m_bDraggingNPC = false;
	m_heldWorldAngles = vec3_angle;
	m_vecGrabOffset = vec3_origin;
	m_hBeam = NULL;
#endif
}

void CWeaponGravityGun::UpdateOnRemove( void )
{
	EffectDestroy();
#ifndef CLIENT_DLL
	RemoveBeam();
#endif
	BaseClass::UpdateOnRemove();
}

void CWeaponGravityGun::Spawn( void )
{
	BaseClass::Spawn();
#ifndef CLIENT_DLL
	FallInit();
#endif
}

bool CWeaponGravityGun::Deploy( void )
{
	EffectDestroy();
#ifndef CLIENT_DLL
	RemoveBeam();
	if ( CBasePlayer *pOwner = ToBasePlayer( GetOwner() ) )
		EnsureBeam( pOwner );
#endif
	return BaseClass::Deploy();
}

void CWeaponGravityGun::OnRestore( void )
{
	BaseClass::OnRestore();

	if ( m_gravCallback.m_controller )
	{
		m_gravCallback.m_pAttachedObject = GetPhysObjFromPhysicsBone( m_hObject, m_physicsBone );
		if ( m_hObject.Get() != NULL && m_gravCallback.m_pAttachedObject != NULL )
		{
			m_gravCallback.m_controller->SetEventHandler( &m_gravCallback );
		}
		else
		{
			EffectDestroy();
		}
	}
	else if ( m_active && m_hObject.Get() == NULL )
	{
		EffectDestroy();
	}

#ifndef CLIENT_DLL
	if ( CBasePlayer *pOwner = ToBasePlayer( GetOwner() ) )
	{
		if ( pOwner->GetActiveWeapon() == this )
			EnsureBeam( pOwner );
	}
#endif
}

void CWeaponGravityGun::Precache( void )
{
	BaseClass::Precache();
	PrecacheModel( "sprites/physbeam.vmt" );
}

#ifndef CLIENT_DLL
void CWeaponGravityGun::RemoveBeam( void )
{
	if ( m_hBeam != NULL )
	{
		if ( CBaseEntity *pBeamEnt = m_hBeam.Get() )
			UTIL_Remove( pBeamEnt );
		m_hBeam = NULL;
	}
}

CPhysBeam *CWeaponGravityGun::EnsureBeam( CBasePlayer *pOwner )
{
	CPhysBeam *pBeam = dynamic_cast< CPhysBeam * >( m_hBeam.Get() );
	if ( !pBeam )
	{
		pBeam = static_cast< CPhysBeam * >( CreateEntityByName( "physgun_beam" ) );
		if ( !pBeam )
			return NULL;
		pBeam->Spawn();
		m_hBeam = pBeam;
	}
	if ( pBeam->GetMoveParent() != pOwner || pBeam->GetHolder() != pOwner )
	{
		pBeam->TurnOff();
		pBeam->SetHolder( pOwner );
		pBeam->SetLocalOrigin( vec3_origin );
	}
	return pBeam;
}

void CWeaponGravityGun::RecordFrozenEntity( CBaseEntity *pEntity, int physicsbone )
{
	if ( !pEntity )
		return;

	for ( int i = m_FrozenEntities.Count() - 1; i >= 0; --i )
	{
		if ( m_FrozenEntities[i].hEntity.Get() == NULL )
		{
			m_FrozenEntities.FastRemove( i );
		}
		else if ( m_FrozenEntities[i].hEntity.Get() == pEntity && m_FrozenEntities[i].iBone == (short)physicsbone )
		{
			return;
		}
	}

	if ( m_FrozenEntities.Count() >= 256 )
		m_FrozenEntities.Remove( 0 );

	FrozenEntry_t entry;
	entry.hEntity = pEntity;
	entry.iBone = (short)physicsbone;
	m_FrozenEntities.AddToTail( entry );
}

void CWeaponGravityGun::UnfreezeEntity( CBaseEntity *pEntity )
{
	if ( !pEntity )
		return;

	IPhysicsObject *pList[VPHYSICS_MAX_OBJECT_LIST_COUNT];
	int count = pEntity->VPhysicsGetObjectList( pList, ARRAYSIZE( pList ) );
	for ( int i = 0; i < count; ++i )
	{
		if ( pList[i] )
		{
			pList[i]->EnableMotion( true );
			pList[i]->Wake();
		}
	}

	for ( int i = m_FrozenEntities.Count() - 1; i >= 0; --i )
	{
		if ( m_FrozenEntities[i].hEntity.Get() == pEntity || m_FrozenEntities[i].hEntity.Get() == NULL )
			m_FrozenEntities.FastRemove( i );
	}
}

void CWeaponGravityGun::UnfreezeAll( void )
{
	for ( int i = 0; i < m_FrozenEntities.Count(); ++i )
	{
		CBaseEntity *pEnt = m_FrozenEntities[i].hEntity.Get();
		if ( !pEnt )
			continue;

		IPhysicsObject *pList[VPHYSICS_MAX_OBJECT_LIST_COUNT];
		int count = pEnt->VPhysicsGetObjectList( pList, ARRAYSIZE( pList ) );
		for ( int j = 0; j < count; ++j )
		{
			if ( pList[j] )
			{
				pList[j]->EnableMotion( true );
				pList[j]->Wake();
			}
		}
	}
	m_FrozenEntities.RemoveAll();
}
#endif

void CWeaponGravityGun::EffectCreate( void )
{
	m_active = true;
	EffectUpdate();
}

void CWeaponGravityGun::TraceLine( trace_t *ptr )
{
	CBasePlayer *pOwner = ToBasePlayer( GetOwner() );
	if ( !pOwner )
		return;

	Vector start, forward;
	pOwner->EyeVectors( &forward, NULL, NULL );

	start = pOwner->Weapon_ShootPosition();
	Vector end = start + forward * ( 2.0f * physgun_maxrange.GetFloat() );
	UTIL_TraceLine( start, end, MASK_SHOT_HULL | CONTENTS_AUX, pOwner, COLLISION_GROUP_NONE, ptr );
}

static bool Physgun_CanDriveNPC( CBaseEntity *pEntity )
{
	if ( !pEntity )
		return false;
	return pEntity->IsNPC() || pEntity->MyNPCPointer() != NULL;
}

#ifndef CLIENT_DLL
// 6-trace hull sweep gate for live NPCs so dragged NPCs slide along walls/floors
// without clipping into world geometry.
static Vector PhysgunGateTarget( CBaseEntity *pObject, const Vector &vecDest )
{
	static const unsigned int uiGateMask = CONTENTS_SOLID | CONTENTS_WINDOW | CONTENTS_GRATE | CONTENTS_MOVEABLE;
	const Vector vecFrom = pObject->GetAbsOrigin();

	trace_t tr;
	UTIL_TraceEntity( pObject, vecFrom, vecFrom, uiGateMask, &tr );
	if ( tr.fraction < 1.0f || tr.startsolid || tr.allsolid )
	{
		UTIL_TraceEntity( pObject, vecDest, vecDest, uiGateMask, &tr );
		if ( tr.fraction >= 1.0f && !tr.startsolid && !tr.allsolid )
			return vecDest;
	}
	UTIL_TraceEntity( pObject, vecFrom, vecDest, uiGateMask, &tr );
	if ( tr.fraction >= 1.0f && !tr.startsolid && !tr.allsolid )
		return vecDest;

	const Vector delta = vecDest - vecFrom;
	Vector allowed( 0.0f, 0.0f, 0.0f );
	trace_t axisTr;

	UTIL_TraceEntity( pObject, vecFrom, vecFrom + Vector( delta.x, 0.0f, 0.0f ), uiGateMask, &axisTr );
	if ( axisTr.fraction >= 1.0f && !axisTr.startsolid )
		allowed.x = delta.x;

	UTIL_TraceEntity( pObject, vecFrom, vecFrom + Vector( 0.0f, delta.y, 0.0f ), uiGateMask, &axisTr );
	if ( axisTr.fraction >= 1.0f && !axisTr.startsolid )
		allowed.y = delta.y;

	UTIL_TraceEntity( pObject, vecFrom, vecFrom + Vector( 0.0f, 0.0f, delta.z ), uiGateMask, &axisTr );
	if ( axisTr.fraction >= 1.0f && !axisTr.startsolid )
		allowed.z = delta.z;

	Vector vecResult = vecFrom + allowed;
	UTIL_TraceEntity( pObject, vecFrom, vecResult, uiGateMask, &tr );
	if ( !tr.startsolid && tr.fraction < 1.0f )
		vecResult = tr.endpos;

	return vecResult;
}
#endif

void CWeaponGravityGun::EffectUpdate( void )
{
	Vector start, forward, right;
	trace_t tr;

	CBasePlayer *pOwner = ToBasePlayer( GetOwner() );
	if ( !pOwner )
		return;

	pOwner->EyeVectors( &forward, &right, NULL );
	start = pOwner->Weapon_ShootPosition();

	TraceLine( &tr );
	Vector end = tr.endpos;
	float distance = start.DistTo( end );

	if ( m_hObject == NULL && !m_bFreezeReleaseLatch &&
		m_flNextPrimaryAttack <= gpGlobals->curtime && tr.DidHit() &&
		( pOwner->m_afButtonPressed & IN_ATTACK ) )
	{
		PlayAttackAnimation();
	}

	if ( m_hObject == NULL && !m_bFreezeReleaseLatch && tr.DidHitNonWorldEntity() )
	{
		CBaseEntity *pEntity = tr.m_pEnt;
		AttachObject( pEntity, GetPhysObjFromPhysicsBone( pEntity, tr.physicsbone ), tr.physicsbone, start, tr.endpos, distance );
	}

	CBaseEntity *pObject = m_hObject;

#ifndef CLIENT_DLL
	if ( CPhysBeam *pBeam = EnsureBeam( pOwner ) )
	{
		if ( pObject )
			pBeam->SetTarget( pObject, m_physicsBone, m_vecHoldPos );
		else
			pBeam->SetTarget( NULL, 0, vec3_origin );
		pBeam->TurnOn();
	}
#endif

	if ( pObject && ( pOwner->m_afButtonPressed & IN_ATTACK2 ) )
	{
		SecondaryAttack();
		return;
	}

	if ( pObject )
	{
#ifndef CLIENT_DLL
		// Mouse wheel push/pull via IN_WEAPON1 / IN_WEAPON2
		float flWheelStep = fmaxf( fabsf( physgun_wheelspeed.GetFloat() ), 0.1f );
		if ( pOwner->m_nButtons & IN_WEAPON1 )
			AdjustDistance( flWheelStep );
		if ( pOwner->m_nButtons & IN_WEAPON2 )
			AdjustDistance( -flWheelStep );

		// E + Mouse/Touch drag: 360-degree rotation in player view space
		if ( pOwner->m_nButtons & IN_USE )
		{
			int nMouseDx = 0, nMouseDy = 0;
			const CUserCmd *pCmd = pOwner->GetCurrentUserCommand();
			if ( pCmd != NULL )
			{
				nMouseDx = pCmd->mousedx;
				nMouseDy = pCmd->mousedy;
			}

			float flRotSens = clamp( physgun_rotation_sensitivity.GetFloat(), -1000.0f, 1000.0f );
			float flDeltaYaw   = -(float)nMouseDx * flRotSens;
			float flDeltaPitch =  (float)nMouseDy * flRotSens;

			QAngle playerYawAngles( 0.0f, pOwner->EyeAngles().y, 0.0f );
			matrix3x4_t matPlayerYaw;
			AngleMatrix( playerYawAngles, matPlayerYaw );

			QAngle localAngles = TransformAnglesToLocalSpace( m_heldWorldAngles, matPlayerYaw );

			QAngle deltaAngles( flDeltaPitch, flDeltaYaw, 0.0f );
			if ( pOwner->m_nButtons & IN_MOVELEFT )
				deltaAngles.z -= phys_spinspeed.GetFloat() * gpGlobals->frametime;
			else if ( pOwner->m_nButtons & IN_MOVERIGHT )
				deltaAngles.z += phys_spinspeed.GetFloat() * gpGlobals->frametime;

			matrix3x4_t matLocal, matDelta, matNewLocal;
			AngleMatrix( localAngles, matLocal );
			AngleMatrix( deltaAngles, matDelta );
			ConcatTransforms( matDelta, matLocal, matNewLocal );
			MatrixAngles( matNewLocal, localAngles );

			float flSnap = gm_snapangles.GetFloat();
			if ( flSnap > 0.0f && ( pOwner->m_nButtons & IN_SPEED ) )
			{
				localAngles.x = roundf( localAngles.x / flSnap ) * flSnap;
				localAngles.y = roundf( localAngles.y / flSnap ) * flSnap;
				localAngles.z = roundf( localAngles.z / flSnap ) * flSnap;
			}
			m_heldWorldAngles = TransformAnglesToWorldSpace( localAngles, matPlayerYaw );
		}

		// E + Forward/Back: constant 100 u/s push/pull
		if ( ( pOwner->m_nButtons & IN_USE ) && ( pOwner->m_nButtons & IN_FORWARD ) )
		{
			pOwner->SetPhysicsFlag( PFLAG_DIROVERRIDE, true );
			m_distance = Approach( physgun_maxrange.GetFloat(), m_distance, gpGlobals->frametime * 100.0f );
		}
		if ( ( pOwner->m_nButtons & IN_USE ) && ( pOwner->m_nButtons & IN_BACK ) )
		{
			pOwner->SetPhysicsFlag( PFLAG_DIROVERRIDE, true );
			m_distance = Approach( physgun_minrange.GetFloat(), m_distance, gpGlobals->frametime * 100.0f );
		}

		QAngle angles = m_heldWorldAngles;
		if ( Physgun_CanDriveNPC( pObject ) )
		{
			angles.x = 0.0f;
			angles.z = 0.0f;
		}

		if ( m_bDraggingNPC )
		{
			Vector npcTarget = start + forward * m_distance + m_vecGrabOffset;
			npcTarget = PhysgunGateTarget( pObject, npcTarget );
			pObject->SetAbsOrigin( npcTarget );
			pObject->SetAbsAngles( angles );
			pObject->SetAbsVelocity( vec3_origin );
			m_movementLength = ( npcTarget - pObject->GetLocalOrigin() ).Length();
			return;
		}

		IPhysicsObject *pPhys = GetPhysObjFromPhysicsBone( pObject, m_physicsBone );
		if ( pPhys )
		{
			if ( pPhys->IsAsleep() )
				pPhys->Wake();

			Vector newPosition = start + forward * m_distance;
			float flGrid = gm_snapgrid.GetFloat();
			if ( flGrid > 0.0f && ( pOwner->m_nButtons & IN_USE ) && ( pOwner->m_nButtons & IN_SPEED ) )
			{
				newPosition.x = roundf( newPosition.x / flGrid ) * flGrid;
				newPosition.y = roundf( newPosition.y / flGrid ) * flGrid;
				newPosition.z = roundf( newPosition.z / flGrid ) * flGrid;
			}
			m_gravCallback.SetTargetPosition( newPosition, angles );
			m_movementLength = ( newPosition - pObject->GetLocalOrigin() ).Length();
		}
#endif
	}
	else
	{
		m_targetPosition = end;
	}
}

void CWeaponGravityGun::EffectDestroy( void )
{
	m_active = false;
	DetachObject();
}

void CWeaponGravityGun::UpdateObject( void )
{
	CBasePlayer *pPlayer = ToBasePlayer( GetOwner() );
	Assert( pPlayer );

	CBaseEntity *pObject = m_hObject;
	if ( !pObject )
	{
		m_gravCallback.DetachEntity();
		return;
	}

#ifndef CLIENT_DLL
	if ( m_bDraggingNPC )
		return;
#endif

	if ( !m_gravCallback.UpdateObject( pPlayer, pObject ) )
	{
		DetachObject();
		return;
	}
}

void CWeaponGravityGun::DetachObject( void )
{
	if ( m_bDetaching )
		return;
	m_bDetaching = true;

	CBaseEntity *pObject = m_hObject;
#ifndef CLIENT_DLL
	CBasePlayer *pOwner = ToBasePlayer( GetOwner() );
	if ( pObject != NULL )
	{
		Pickup_OnPhysGunDrop( pObject, pOwner, DROPPED_BY_CANNON );
	}
	m_bDraggingNPC = false;
	if ( pOwner != NULL )
		pOwner->SetPhysicsFlag( PFLAG_DIROVERRIDE, false );

	if ( m_hObject.Get() != NULL && !Physgun_HeldByOtherPlayer( m_hObject, pOwner ) )
	{
		if ( m_gravCallback.IsAttachedObjectValid() )
			PhysClearGameFlags( m_gravCallback.m_pAttachedObject, FVPHYSICS_PLAYER_HELD );
	}
#endif
	m_gravCallback.DetachEntity();
	m_hObject = NULL;
	m_physicsBone = 0;
	m_vecHoldPos = vec3_origin;
#ifndef CLIENT_DLL
	CPhysBeam *pBeam = dynamic_cast< CPhysBeam * >( (CBaseEntity *)m_hBeam );
	if ( pBeam != NULL )
		pBeam->TurnOff();
#endif
	m_bDetaching = false;
}

void CWeaponGravityGun::AttachObject( CBaseEntity *pObject, IPhysicsObject *pPhysics, short physicsbone, const Vector &start, const Vector &end, float distance )
{
	CBasePlayer *pOwner = ToBasePlayer( GetOwner() );
	if ( pOwner == NULL || pObject == NULL || m_bDetaching )
		return;

	if ( m_hObject != NULL || m_gravCallback.m_controller != NULL || m_gravCallback.m_pAttachedObject != NULL )
		DetachObject();

	m_physicsBone = 0;
	m_vecHoldPos = vec3_origin;
	m_useDown = false;

#ifndef CLIENT_DLL
	m_bDraggingNPC = false;
	m_heldWorldAngles = vec3_angle;
	m_vecGrabOffset = vec3_origin;

	if ( pObject->IsPlayer() )
		return;

	bool bHasBody = ( pPhysics != NULL && pObject->GetMoveType() == MOVETYPE_VPHYSICS );
	bool bCanDrive = Physgun_CanDriveNPC( pObject );
	if ( !bHasBody && !bCanDrive )
		return;

	m_bDraggingNPC = bCanDrive && !bHasBody;
	m_heldWorldAngles = pObject->GetAbsAngles();

	if ( !m_heldWorldAngles.IsValid() || !end.IsValid() )
	{
		m_bDraggingNPC = false;
		return;
	}

	m_hObject = pObject;
	m_physicsBone = physicsbone;

	if ( m_bDraggingNPC )
	{
		m_vecGrabOffset = pObject->GetAbsOrigin() - end;
		pObject->WorldToEntitySpace( end, &m_vecHoldPos.GetForModify() );
		Pickup_OnPhysGunPickup( pObject, pOwner );
		m_distance = clamp( distance, physgun_minrange.GetFloat(), physgun_maxrange.GetFloat() );
		return;
	}

	if ( bHasBody )
	{
		m_distance = clamp( distance, physgun_minrange.GetFloat(), physgun_maxrange.GetFloat() );

		Vector localHold;
		pPhysics->WorldToLocal( &localHold, end );
		m_worldPosition = localHold;
		m_vecHoldPos = localHold;

		Vector vecOrigin;
		pPhysics->GetPosition( &vecOrigin, &m_heldWorldAngles );
		if ( !vecOrigin.IsValid() || !m_heldWorldAngles.IsValid() || !localHold.IsValid() )
		{
			m_hObject = NULL;
			m_physicsBone = 0;
			m_vecHoldPos = vec3_origin;
			return;
		}

		m_gravCallback.AttachEntity( pOwner, pObject, pPhysics, physicsbone, end );
		m_originalObjectPosition = vecOrigin;
		pPhysics->Wake();
		PhysSetGameFlags( pPhysics, FVPHYSICS_PLAYER_HELD );
		Pickup_OnPhysGunPickup( pObject, pOwner );
	}
	else
	{
		m_hObject = NULL;
		m_physicsBone = 0;
	}
#else
	matrix3x4_t bodyToWorld;
	m_hObject = pObject;
	m_physicsBone = physicsbone;
	m_distance = clamp( distance, physgun_minrange.GetFloat(), physgun_maxrange.GetFloat() );
	if ( pObject->GetMoveType() == MOVETYPE_VPHYSICS &&
		Physgun_GetPhysicsBoneMatrix( pObject, physicsbone, bodyToWorld ) )
	{
		VectorITransform( end, bodyToWorld, m_vecHoldPos.GetForModify() );
		return;
	}
	if ( Physgun_CanDriveNPC( pObject ) )
	{
		pObject->WorldToEntitySpace( end, &m_vecHoldPos.GetForModify() );
		return;
	}
	m_hObject = NULL;
	m_physicsBone = 0;
#endif
}

void CWeaponGravityGun::PrimaryAttack( void )
{
	if ( m_flNextPrimaryAttack > gpGlobals->curtime )
		return;

	if ( !m_active )
		EffectCreate();
	else
		EffectUpdate();
}

void CWeaponGravityGun::PlayAttackAnimation( void )
{
#ifdef CLIENT_DLL
	CBasePlayer *pOwner = ToBasePlayer( GetOwner() );
	if ( pOwner == NULL || pOwner != C_BasePlayer::GetLocalPlayer() )
		return;

	CBaseViewModel *pViewModel = pOwner->GetViewModel( m_nViewModelIndex );
	if ( pViewModel == NULL )
		return;

	const int nSequence = pViewModel->SelectWeightedSequence( ACT_VM_PRIMARYATTACK );
	if ( nSequence != ACTIVITY_NOT_AVAILABLE )
		pViewModel->SendViewModelMatchingSequence( nSequence );
#else
	SendWeaponAnim( ACT_VM_PRIMARYATTACK );
#endif
}

void CWeaponGravityGun::SecondaryAttack( void )
{
	CBasePlayer *pOwner = ToBasePlayer( GetOwner() );
	if ( pOwner == NULL || !m_hObject.Get() || m_flNextSecondaryAttack > gpGlobals->curtime )
		return;

	m_flNextPrimaryAttack = gpGlobals->curtime + 0.5f;
	m_flNextSecondaryAttack = gpGlobals->curtime + 0.5f;

#ifndef CLIENT_DLL
	if ( !m_bDraggingNPC )
	{
		CBaseEntity *pTarget = m_hObject.Get();
		IPhysicsObject *pPhys = GetPhysObjFromPhysicsBone( pTarget, m_physicsBone );
		if ( pPhys )
		{
			// Freeze this physics bone/object in place (GMod RMB freeze)
			Vector zeroVel = vec3_origin;
			AngularImpulse zeroAng = vec3_origin;
			pPhys->SetVelocity( &zeroVel, &zeroAng );
			pPhys->EnableMotion( false );
			pPhys->Sleep();
			RecordFrozenEntity( pTarget, m_physicsBone );
		}
	}
#endif

	PlayAttackAnimation();
	m_bFreezeReleaseLatch = true;
	DetachObject();
}

void CWeaponGravityGun::ItemPreFrame( void )
{
	BaseClass::ItemPreFrame();

#ifndef CLIENT_DLL
	if ( m_active )
		UpdateObject();
#endif
}

void CWeaponGravityGun::ItemPostFrame( void )
{
	CBasePlayer *pOwner = ToBasePlayer( GetOwner() );
	if ( !pOwner )
		return;

#ifndef CLIENT_DLL
	pOwner->SetPhysicsFlag( PFLAG_DIROVERRIDE, m_hObject != NULL && ( pOwner->m_nButtons & IN_USE ) != 0 );
	CPhysBeam *pBeam = dynamic_cast< CPhysBeam * >( m_hBeam.Get() );
	if ( !pBeam || pBeam->GetMoveParent() != pOwner || pBeam->GetHolder() != pOwner )
		EnsureBeam( pOwner );
#endif

	if ( pOwner->m_afButtonPressed & IN_RELOAD )
	{
		Reload();
		return;
	}

	if ( pOwner->m_afButtonPressed & IN_ATTACK2 )
	{
		SecondaryAttack();
		return;
	}

	if ( ( pOwner->m_nButtons & ( IN_ATTACK | IN_ATTACK2 ) ) == IN_ATTACK )
	{
		PrimaryAttack();
	}
	else
	{
		if ( !( pOwner->m_nButtons & IN_ATTACK ) )
			m_bFreezeReleaseLatch = false;

		if ( m_active )
			EffectDestroy();
	}
}

bool CWeaponGravityGun::Reload( void )
{
#ifndef CLIENT_DLL
	CBasePlayer *pOwner = ToBasePlayer( GetOwner() );
	if ( pOwner == NULL )
		return false;

	float flNow = gpGlobals->curtime;
	if ( flNow - m_flLastReloadPress < 0.05f )
		return false;
	m_flLastReloadPress = flNow;

	// Double-tap R within 0.35s unfreezes all props frozen by this physgun.
	if ( flNow - m_flLastReloadTap < 0.35f )
	{
		m_flLastReloadTap = 0.0f;
		UnfreezeAll();
		return true;
	}
	m_flLastReloadTap = flNow;

	// Single-tap R unfreezes held object or aimed object.
	if ( m_hObject.Get() != NULL )
	{
		UnfreezeEntity( m_hObject.Get() );
		return true;
	}

	trace_t tr;
	TraceLine( &tr );
	if ( tr.DidHitNonWorldEntity() && tr.m_pEnt )
	{
		UnfreezeEntity( tr.m_pEnt );
		return true;
	}

	return true;
#else
	return false;
#endif
}

#ifndef CLIENT_DLL
bool Physgun_ServerIsHolding( CBasePlayer *pPlayer )
{
	CBaseCombatWeapon *pWpn = pPlayer ? pPlayer->GetActiveWeapon() : NULL;
	if ( pWpn == NULL || !FClassnameIs( pWpn, "weapon_physgun" ) )
		return false;
	CWeaponGravityGun *pGun = dynamic_cast< CWeaponGravityGun * >( pWpn );
	return pGun != NULL && pGun->IsHolding();
}
#else
bool Physgun_IsActiveBeam( C_BaseCombatWeapon *pWeapon, C_BaseEntity *pBeam )
{
	C_WeaponGravityGun *pGun = dynamic_cast< C_WeaponGravityGun * >( pWeapon );
	return pGun && pGun->OwnsBeam( pBeam );
}

bool Physgun_MouseRotate( void )
{
	C_BasePlayer *pLocal = C_BasePlayer::GetLocalPlayer();
	if ( pLocal == NULL )
		return false;

	C_BaseCombatWeapon *pWpn = pLocal->GetActiveWeapon();
	C_WeaponGravityGun *pGun = dynamic_cast< C_WeaponGravityGun * >( pWpn );
	if ( pGun == NULL || !pGun->IsHolding() )
		return false;

	return ( input->GetButtonBits( 0 ) & IN_USE ) != 0;
}

bool Physgun_IsHolding( void )
{
	C_BasePlayer *pLocal = C_BasePlayer::GetLocalPlayer();
	if ( pLocal == NULL )
		return false;

	C_BaseCombatWeapon *pWpn = pLocal->GetActiveWeapon();
	C_WeaponGravityGun *pGun = dynamic_cast< C_WeaponGravityGun * >( pWpn );
	return pGun != NULL && pGun->IsHolding();
}
#endif
