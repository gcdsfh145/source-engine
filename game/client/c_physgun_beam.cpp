//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: GMod-style client physgun beam renderer (3 quadratic Bezier ribbons
// + pulsing claw/muzzle glow sprites + target-local hold point glow).
// Falls back gracefully to vanilla HL2 sprites (physbeam / blueflare1 / glow01)
// when GMod-specific VMTs are not mounted.
//
//=============================================================================//

#include "cbase.h"
#include "model_types.h"
#include "beamdraw.h"
#include "c_baseplayer.h"
#include "c_basecombatweapon.h"
#include "c_baseviewmodel.h"
#include "view.h"
#include "viewrender.h"
#include "clienteffectprecachesystem.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

CLIENTEFFECT_REGISTER_BEGIN( PrecachePhysgunBeamEffects )
	CLIENTEFFECT_MATERIAL( "sprites/physbeam" )
	CLIENTEFFECT_MATERIAL( "sprites/blueflare1" )
	CLIENTEFFECT_MATERIAL( "sprites/glow01" )
CLIENTEFFECT_REGISTER_END()

ConVar physgun_drawbeams( "physgun_drawbeams", "1", FCVAR_ARCHIVE, "Draw physics gun beam effects" );
ConVar cl_physgun_color( "cl_physgun_color", "0.15 0.75 1.0", FCVAR_ARCHIVE, "Physics gun beam and glow RGB color (0..1)" );

extern bool Physgun_GetPhysicsBoneMatrix( C_BaseEntity *pEntity, int physicsbone, matrix3x4_t &matrix );
extern bool Physgun_IsActiveBeam( C_BaseCombatWeapon *pWeapon, C_BaseEntity *pBeam );
extern ConVar physgun_maxrange;

static IMaterial *FindPhysgunMaterial( const char *pszPrimary, const char *pszFallback )
{
	IMaterial *pMat = materials->FindMaterial( pszPrimary, TEXTURE_GROUP_CLIENT_EFFECTS, false );
	if ( pMat && !pMat->IsErrorMaterial() )
		return pMat;
	return materials->FindMaterial( pszFallback, TEXTURE_GROUP_CLIENT_EFFECTS );
}

static Vector GetPhysgunColor( void )
{
	float r = 0.15f, g = 0.75f, b = 1.0f;
	const char *psz = cl_physgun_color.GetString();
	if ( psz && psz[0] )
		sscanf( psz, "%f %f %f", &r, &g, &b );
	return Vector( clamp( r, 0.0f, 1.0f ), clamp( g, 0.0f, 1.0f ), clamp( b, 0.0f, 1.0f ) );
}

class C_PhysBeam : public C_BaseEntity
{
	DECLARE_CLASS( C_PhysBeam, C_BaseEntity );

public:
	DECLARE_CLIENTCLASS();

	C_PhysBeam( void );

	bool ShouldDraw() override { return !IsEffectActive( EF_NODRAW ); }
	virtual bool	IsTransparent( void ) { return true; }
	virtual bool	ShouldReceiveProjectedTextures( int flags ) { return false; }
	virtual int		DrawModel( int flags );

	virtual const Vector &GetRenderOrigin() override
	{
		C_BaseEntity *pHolder = m_hPlayer.Get();
		return pHolder ? pHolder->GetRenderOrigin() : BaseClass::GetRenderOrigin();
	}

	virtual void	GetRenderBounds( Vector& mins, Vector& maxs )
	{
		mins.Init( -4096.0f, -4096.0f, -4096.0f );
		maxs.Init( 4096.0f, 4096.0f, 4096.0f );
	}

private:
	void EnsureMaterials( void );
	void DrawEffects( C_BasePlayer *pOwner, const Vector &vecMuzzle, const QAngle &angMuzzle );

	EHANDLE			m_hPlayer;
	EHANDLE			m_hTargetEnt;
	Vector			m_HoldPos;
	bool			m_bIsOn;
	int				m_iPhysBone;

	IMaterial		*m_pGlow1;			// end dot (physg_glow1 or blueflare1)
	IMaterial		*m_pGlow2;			// claw sprites (physg_glow2 or glow01)
	IMaterial		*m_pBeamMaterial;	// scan beam (sprites/physbeam)
	IMaterial		*m_pBeamMaterialA;	// held beam (sprites/physbeama or sprites/physbeam)
	bool			m_bMaterialsInit;
};

IMPLEMENT_CLIENTCLASS_DT( C_PhysBeam, DT_PhysBeam, CPhysBeam )
	RecvPropEHandle( RECVINFO( m_hPlayer ) ),
	RecvPropEHandle( RECVINFO( m_hTargetEnt ) ),
	RecvPropVector( RECVINFO( m_HoldPos ) ),
	RecvPropInt( RECVINFO( m_bIsOn ) ),
	RecvPropInt( RECVINFO( m_iPhysBone ) ),
END_RECV_TABLE()

C_PhysBeam::C_PhysBeam( void )
{
	m_hPlayer = NULL;
	m_hTargetEnt = NULL;
	m_HoldPos.Init();
	m_bIsOn = false;
	m_iPhysBone = 0;

	m_pGlow1 = NULL;
	m_pGlow2 = NULL;
	m_pBeamMaterial = NULL;
	m_pBeamMaterialA = NULL;
	m_bMaterialsInit = false;
}

void C_PhysBeam::EnsureMaterials( void )
{
	if ( m_bMaterialsInit )
		return;
	m_bMaterialsInit = true;

	m_pGlow1 = FindPhysgunMaterial( "sprites/physg_glow1", "sprites/blueflare1" );
	m_pGlow2 = FindPhysgunMaterial( "sprites/physg_glow2", "sprites/glow01" );
	m_pBeamMaterial = materials->FindMaterial( "sprites/physbeam", TEXTURE_GROUP_CLIENT_EFFECTS );
	m_pBeamMaterialA = FindPhysgunMaterial( "sprites/physbeama", "sprites/physbeam" );
}

static void DrawPhysgunRibbon( const Vector &start, const Vector &control, const Vector &end, float width, const Vector &color, float scroll )
{
	const int subdivisions = 16;
	const float flSpan = start.DistTo( end );

	CMatRenderContextPtr pRenderContext( materials );
	CBeamSegDraw beamDraw;
	beamDraw.Start( pRenderContext, subdivisions + 1, NULL );

	BeamSeg_t seg;
	seg.m_flAlpha = 1.0f;
	seg.m_flWidth = width;

	float u = fmodf( scroll, 1.0f );
	float dt = 1.0f / (float)subdivisions;
	float t = 0.0f;
	for ( int i = 0; i <= subdivisions; i++, t += dt )
	{
		float omt = ( 1.0f - t );
		seg.m_vPos = omt * omt * start + 2.0f * t * omt * control + t * t * end;
		seg.m_flTexCoord = u - flSpan * t * 0.02f;
		seg.m_vColor = ( i == 0 || i == subdivisions ) ? vec3_origin : color;
		beamDraw.NextSeg( &seg );
	}

	beamDraw.End();
}

static void DrawPhysgunSprites( IMaterial *pMaterial, const Vector &pos, const Vector &fwd, int nCount, float flDrift, byte r, byte g, byte b, float flSizeMin, float flSizeMax, int nAlphaMin, int nAlphaMax )
{
	if ( !pMaterial )
		return;

	CMatRenderContextPtr pRenderContext( materials );
	Vector vecPos = pos;
	for ( int i = 0; i < nCount; i++ )
	{
		float flSize = random->RandomFloat( flSizeMin, flSizeMax );
		color32 clr;
		clr.r = r; clr.g = g; clr.b = b;
		clr.a = (byte)random->RandomInt( nAlphaMin, nAlphaMax );
		pRenderContext->Bind( pMaterial );
		DrawSprite( vecPos, flSize, flSize, clr );
		vecPos += fwd * flDrift;
	}
}

static bool PhysgunAnchorVisible( C_BaseEntity *pEntity )
{
	return pEntity && !pEntity->IsDormant() && pEntity->ShouldDraw() &&
		pEntity->GetRenderMode() != kRenderNone &&
		( pEntity->GetRenderMode() == kRenderNormal || pEntity->GetRenderColor().a != 0 );
}

int C_PhysBeam::DrawModel( int flags )
{
	if ( !( flags & STUDIO_TRANSPARENCY ) || ( flags & STUDIO_SHADOWDEPTHTEXTURE ) )
		return 0;

	C_BasePlayer *pOwner = ToBasePlayer( m_hPlayer );
	if ( !pOwner || pOwner->IsDormant() )
		return 0;

	C_BaseCombatWeapon *pWeapon = pOwner->GetActiveWeapon();
	if ( !Physgun_IsActiveBeam( pWeapon, this ) || pWeapon->GetOwner() != pOwner )
		return 0;

	const bool firstPerson = pWeapon->ShouldDrawUsingViewModel();
	C_BaseAnimating *pAnchor = pWeapon;
	if ( firstPerson )
	{
		C_BaseViewModel *pViewModel = pOwner->GetViewModel( 0 );
		if ( !pOwner->m_Local.m_bDrawViewmodel || !pViewModel || pViewModel->GetOwningWeapon() != pWeapon )
			return 0;
		pAnchor = pViewModel;
	}
	else if ( !PhysgunAnchorVisible( pOwner ) )
	{
		return 0;
	}

	if ( !PhysgunAnchorVisible( pAnchor ) )
		return 0;

	if ( m_bIsOn && !physgun_drawbeams.GetBool() )
		return 0;

	EnsureMaterials();

	Vector vecMuzzle;
	QAngle angMuzzle;
	if ( !pAnchor->GetAttachment( 1, vecMuzzle, angMuzzle ) || !vecMuzzle.IsValid() || !angMuzzle.IsValid() )
		return 0;
	if ( firstPerson && DotProduct( vecMuzzle - CurrentViewOrigin(), CurrentViewForward() ) <= VIEW_NEARZ )
		return 0;

	CMatRenderContextPtr context( materials );
	if ( firstPerson )
		context->DepthRange( 0.0f, 0.01f );
	DrawEffects( pOwner, vecMuzzle, angMuzzle );
	if ( firstPerson )
		context->DepthRange( 0.0f, 1.0f );
	return 1;
}

void C_PhysBeam::DrawEffects( C_BasePlayer *pOwner, const Vector &vecMuzzle, const QAngle &angMuzzle )
{
	Vector vW = GetPhysgunColor();
	byte r = (byte)clamp( vW.x * 255.0f, 0.0f, 255.0f );
	byte g = (byte)clamp( vW.y * 255.0f, 0.0f, 255.0f );
	byte b = (byte)clamp( vW.z * 255.0f, 0.0f, 255.0f );

	// IDLE: 3 pulsing cyan claw sprites riding the viewmodel muzzle.
	if ( !m_bIsOn )
	{
		if ( !m_pGlow2 )
			return;

		CMatRenderContextPtr pRenderContext( materials );
		Vector vecPos = vecMuzzle;
		Vector vecDrift;
		AngleVectors( angMuzzle, &vecDrift );
		for ( int i = 0; i < 3; i++ )
		{
			float flSize = sinf( gpGlobals->curtime * 5.0f + (float)i * 15.0f ) * 4.0f + 16.0f;
			color32 clr;
			clr.r = r; clr.g = g; clr.b = b;
			clr.a = (byte)random->RandomInt( 120, 255 );
			pRenderContext->Bind( m_pGlow2 );
			DrawSprite( vecPos, flSize, flSize, clr );
			vecPos += vecDrift * 3.0f;
		}
		return;
	}

	Vector vecAimDir;
	if ( pOwner->GetVehicle() != NULL )
		AngleVectors( pOwner->GetAbsAngles(), &vecAimDir );
	else
		AngleVectors( pOwner->EyeAngles(), &vecAimDir );

	const bool bHasTarget = ( m_hTargetEnt != NULL );

	C_BaseEntity *pTarget = m_hTargetEnt;
	Vector vecEnd;
	if ( pTarget != NULL )
	{
		if ( pTarget->GetMoveType() == MOVETYPE_VPHYSICS )
		{
			matrix3x4_t bodyToWorld;
			if ( Physgun_GetPhysicsBoneMatrix( pTarget, m_iPhysBone, bodyToWorld ) )
				VectorTransform( m_HoldPos, bodyToWorld, vecEnd );
			else
				pTarget->EntityToWorldSpace( m_HoldPos, &vecEnd );
		}
		else
		{
			pTarget->EntityToWorldSpace( m_HoldPos, &vecEnd );
		}
	}
	else
	{
		trace_t tr;
		Vector start = pOwner->Weapon_ShootPosition();
		UTIL_TraceLine( start, start + vecAimDir * ( physgun_maxrange.GetFloat() * 0.5f ),
			MASK_SHOT_HULL, pOwner, COLLISION_GROUP_NONE, &tr );
		vecEnd = tr.endpos;
	}

	// Active muzzle claw sprites (2 scanning, 7 holding)
	int nClaw = bHasTarget ? 7 : 2;
	if ( m_pGlow2 )
	{
		CMatRenderContextPtr pSpriteContext( materials );
		Vector vecPos = vecMuzzle;
		for ( int i = 0; i < nClaw; i++ )
		{
			float flSize = random->RandomFloat( 8.0f, 28.0f );
			color32 clr;
			clr.r = r; clr.g = g; clr.b = b;
			clr.a = (byte)random->RandomInt( 100, 255 );
			pSpriteContext->Bind( m_pGlow2 );
			DrawSprite( vecPos, flSize, flSize, clr );
			vecPos += vecAimDir * 2.0f;
		}
	}

	// 3 animated 17-point quadratic Bezier ribbons
	Vector vecControl = pTarget != NULL
		? pOwner->Weapon_ShootPosition() + vecAimDir * vecMuzzle.DistTo( vecEnd ) * 0.6f
		: vecEnd;

	IMaterial *pRibbonMat = bHasTarget ? m_pBeamMaterialA : m_pBeamMaterial;
	if ( pRibbonMat )
	{
		CMatRenderContextPtr pRenderContext( materials );
		pRenderContext->Bind( pRibbonMat );
		float flScroll = gpGlobals->curtime * ( bHasTarget ? 10.0f : -2.0f );
		DrawPhysgunRibbon( vecMuzzle, vecControl, vecEnd, 2.0f, vW, flScroll );
		DrawPhysgunRibbon( vecEnd, vecControl, vecMuzzle, random->RandomFloat( 2.0f, 5.0f ), vW, flScroll * 1.1f );
		DrawPhysgunRibbon( vecEnd, vecControl, vecMuzzle, random->RandomFloat( 2.0f, 6.0f ), vW, flScroll * -0.9f );
	}

	// Target endpoint glow sprites
	int nEnd = bHasTarget ? 7 : 2;
	DrawPhysgunSprites( m_pGlow1, vecEnd, vecAimDir, nEnd, 0.0f, r, g, b, 4.0f, 16.0f, 100, 255 );
}
