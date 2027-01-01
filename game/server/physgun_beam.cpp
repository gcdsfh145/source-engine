//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: GMod-style server-side physics gun beam entity.
// Carries holder, target, physics bone, target-local hold point, and active
// state to the client renderer (game/client/c_physgun_beam.cpp).
//
//=============================================================================//

#include "cbase.h"
#include "physgun_beam.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

LINK_ENTITY_TO_CLASS( physgun_beam, CPhysBeam );

IMPLEMENT_SERVERCLASS_ST( CPhysBeam, DT_PhysBeam )
	SendPropEHandle( SENDINFO( m_hPlayer ) ),
	SendPropEHandle( SENDINFO( m_hTargetEnt ) ),
	SendPropVector( SENDINFO( m_HoldPos ), -1, SPROP_COORD ),
	SendPropInt( SENDINFO( m_bIsOn ), 1, SPROP_UNSIGNED ),
	SendPropInt( SENDINFO( m_iPhysBone ) ),
END_SEND_TABLE()

CPhysBeam::CPhysBeam( void )
{
	m_hPlayer = NULL;
	m_hTargetEnt = NULL;
	m_HoldPos = vec3_origin;
	m_bIsOn = false;
	m_iPhysBone = 0;
}

void CPhysBeam::Spawn( void )
{
	BaseClass::Spawn();

	SetSolid( SOLID_NONE );
	SetMoveType( MOVETYPE_NONE );
	SetCollisionGroup( COLLISION_GROUP_NONE );
	SetSize( Vector( -60, -60, -60 ), Vector( 60, 60, 60 ) );
	SetRenderMode( kRenderNormal );
}

int CPhysBeam::ObjectCaps( void )
{
	return ( BaseClass::ObjectCaps() & ~FCAP_ACROSS_TRANSITION ) | FCAP_DONT_SAVE;
}

int CPhysBeam::UpdateTransmitState( void )
{
	return SetTransmitState( FL_EDICT_ALWAYS );
}

void CPhysBeam::TurnOff( void )
{
	m_bIsOn = false;
	m_hTargetEnt = NULL;
	m_iPhysBone = 0;
	m_HoldPos = vec3_origin;
}

void CPhysBeam::SetHolder( CBasePlayer *pPlayer )
{
	m_hPlayer = pPlayer;
	if ( pPlayer != NULL && GetMoveParent() != pPlayer )
	{
		SetOwnerEntity( pPlayer );
		SetParent( pPlayer, -1 );
	}
}

void CPhysBeam::SetTarget( CBaseEntity *pTarget, int iPhysBone, const Vector &vecHoldPos )
{
	m_hTargetEnt = pTarget;
	m_iPhysBone = iPhysBone;
	m_HoldPos = vecHoldPos;
}
