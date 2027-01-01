//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: GMod-style server-side physics gun beam entity.
// A model-less, non-solid entity parented to the holding player that carries
// beam state (holder, target, target-local hold point, active flag, physics
// bone) to the client C_PhysBeam renderer (game/client/c_physgun_beam.cpp).
//
//=============================================================================//

#ifndef PHYSGUN_BEAM_H
#define PHYSGUN_BEAM_H
#ifdef _WIN32
#pragma once
#endif

class CPhysBeam : public CBaseEntity
{
	DECLARE_CLASS( CPhysBeam, CBaseEntity );

public:
	DECLARE_SERVERCLASS();

	CPhysBeam( void );
	virtual void Spawn( void );
	virtual int ObjectCaps( void );
	virtual int UpdateTransmitState( void );

	void TurnOn( void ) { m_bIsOn = true; }
	void TurnOff( void );
	void SetHolder( CBasePlayer *pPlayer );
	CBaseEntity *GetHolder( void ) const { return m_hPlayer.Get(); }
	void SetTarget( CBaseEntity *pTarget, int iPhysBone, const Vector &vecHoldPos );

private:
	CNetworkHandle( CBaseEntity, m_hPlayer );
	CNetworkHandle( CBaseEntity, m_hTargetEnt );
	CNetworkVector( m_HoldPos );
	CNetworkVar( bool, m_bIsOn );
	CNetworkVar( int, m_iPhysBone );
};

#endif // PHYSGUN_BEAM_H
