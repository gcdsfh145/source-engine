//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: 
//
//=============================================================================

#include "cbase.h"
#include "shareddefs.h"
#include "materialsystem/imesh.h"
#include "materialsystem/imaterial.h"
#include "view.h"
#include "iviewrender.h"
#include "view_shared.h"
#include "texture_group_names.h"
#include "tier0/icommandline.h"
#include "igamesystem.h"
#include "materialsystem/MaterialSystemUtil.h"
#include "materialsystem/itexture.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

static int s_nActiveMapProjectedTextures = 0;

static ConVar mat_slopescaledepthbias_shadowmap( "mat_slopescaledepthbias_shadowmap", "16", FCVAR_CHEAT );
static ConVar mat_depthbias_shadowmap(	"mat_depthbias_shadowmap", "0.0005", FCVAR_CHEAT  );

//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
class C_EnvProjectedTexture : public C_BaseEntity
{
	DECLARE_CLASS( C_EnvProjectedTexture, C_BaseEntity );
public:
	DECLARE_CLIENTCLASS();

	virtual void OnDataChanged( DataUpdateType_t updateType );
	void	ShutDownLightHandle( void );

	virtual void Simulate();

	void	UpdateLight( bool bForceUpdate );

	C_EnvProjectedTexture();
	~C_EnvProjectedTexture();

private:

	ClientShadowHandle_t m_LightHandle;

	EHANDLE	m_hTargetEntity;

	bool	m_bState;
	float	m_flLightFOV;
	bool	m_bEnableShadows;
	bool	m_bLightOnlyTarget;
	bool	m_bLightWorld;
	bool	m_bCameraSpace;
	Vector	m_LinearFloatLightColor;
	float	m_flAmbient;
	float	m_flNearZ;
	float	m_flFarZ;
	char	m_SpotlightTextureName[ MAX_PATH ];
	int		m_nSpotlightTextureFrame;
	int		m_nShadowQuality;
};

IMPLEMENT_CLIENTCLASS_DT( C_EnvProjectedTexture, DT_EnvProjectedTexture, CEnvProjectedTexture )
	RecvPropEHandle( RECVINFO( m_hTargetEntity )	),
	RecvPropBool(	 RECVINFO( m_bState )			),
	RecvPropFloat(	 RECVINFO( m_flLightFOV )		),
	RecvPropBool(	 RECVINFO( m_bEnableShadows )	),
	RecvPropBool(	 RECVINFO( m_bLightOnlyTarget ) ),
	RecvPropBool(	 RECVINFO( m_bLightWorld )		),
	RecvPropBool(	 RECVINFO( m_bCameraSpace )		),
	RecvPropVector(	 RECVINFO( m_LinearFloatLightColor )		),
	RecvPropFloat(	 RECVINFO( m_flAmbient )		),
	RecvPropString(  RECVINFO( m_SpotlightTextureName ) ),
	RecvPropInt(	 RECVINFO( m_nSpotlightTextureFrame ) ),
	RecvPropFloat(	 RECVINFO( m_flNearZ )	),
	RecvPropFloat(	 RECVINFO( m_flFarZ )	),
	RecvPropInt(	 RECVINFO( m_nShadowQuality )	),
END_RECV_TABLE()

C_EnvProjectedTexture::C_EnvProjectedTexture( void )
{
	m_LightHandle = CLIENTSHADOW_INVALID_HANDLE;
}

C_EnvProjectedTexture::~C_EnvProjectedTexture( void )
{
	ShutDownLightHandle();
}

void C_EnvProjectedTexture::ShutDownLightHandle( void )
{
	// Clear out the light
	if( m_LightHandle != CLIENTSHADOW_INVALID_HANDLE )
	{
		g_pClientShadowMgr->DestroyFlashlight( m_LightHandle );
		m_LightHandle = CLIENTSHADOW_INVALID_HANDLE;
		if ( s_nActiveMapProjectedTextures > 0 )
		{
			--s_nActiveMapProjectedTextures;
		}
	}
}

//-----------------------------------------------------------------------------
// Purpose: 
// Input  : updateType - 
//-----------------------------------------------------------------------------
void C_EnvProjectedTexture::OnDataChanged( DataUpdateType_t updateType )
{
	UpdateLight( true );
	BaseClass::OnDataChanged( updateType );
}

void C_EnvProjectedTexture::UpdateLight( bool bForceUpdate )
{
	if ( m_bState == false )
	{
		if ( m_LightHandle != CLIENTSHADOW_INVALID_HANDLE )
		{
			ShutDownLightHandle();
		}

		return;
	}

	Vector vForward, vRight, vUp, vPos = GetAbsOrigin();
	FlashlightState_t state;

	if ( m_hTargetEntity != NULL )
	{
		if ( m_bCameraSpace )
		{
			const QAngle &angles = GetLocalAngles();

			C_BasePlayer *pPlayer = C_BasePlayer::GetLocalPlayer();
			if( pPlayer )
			{
				const QAngle playerAngles = pPlayer->GetAbsAngles();
				
				Vector vPlayerForward, vPlayerRight, vPlayerUp;
				AngleVectors( playerAngles, &vPlayerForward, &vPlayerRight, &vPlayerUp );

            	matrix3x4_t	mRotMatrix;
				AngleMatrix( angles, mRotMatrix );

				VectorITransform( vPlayerForward, mRotMatrix, vForward );
				VectorITransform( vPlayerRight, mRotMatrix, vRight );
				VectorITransform( vPlayerUp, mRotMatrix, vUp );

				float dist = (m_hTargetEntity->GetAbsOrigin() - GetAbsOrigin()).Length();
				vPos = m_hTargetEntity->GetAbsOrigin() - vForward*dist;

				VectorNormalize( vForward );
				VectorNormalize( vRight );
				VectorNormalize( vUp );
			}
		}
		else
		{
			vForward = m_hTargetEntity->GetAbsOrigin() - GetAbsOrigin();
			VectorNormalize( vForward );

			// JasonM - unimplemented
			Assert (0);

			//Quaternion q = DirectionToOrientation( dir );


			//
			// JasonM - set up vRight, vUp
			//

//			VectorNormalize( vRight );
//			VectorNormalize( vUp );
		}
	}
	else
	{
		AngleVectors( GetAbsAngles(), &vForward, &vRight, &vUp );
	}

	state.m_fHorizontalFOVDegrees = m_flLightFOV;
	state.m_fVerticalFOVDegrees = m_flLightFOV;

	state.m_vecLightOrigin = vPos;
	BasisToQuaternion( vForward, vRight, vUp, state.m_quatOrientation );

	state.m_fQuadraticAtten = 0.0;
	state.m_fLinearAtten = 100;
	state.m_fConstantAtten = 0.0f;
	state.m_Color[0] = m_LinearFloatLightColor.x;
	state.m_Color[1] = m_LinearFloatLightColor.y;
	state.m_Color[2] = m_LinearFloatLightColor.z;
	state.m_Color[3] = 0.0f; // fixme: need to make ambient work m_flAmbient;
	state.m_NearZ = m_flNearZ;
	state.m_FarZ = m_flFarZ;
	state.m_flShadowSlopeScaleDepthBias = mat_slopescaledepthbias_shadowmap.GetFloat();
	state.m_flShadowDepthBias = mat_depthbias_shadowmap.GetFloat();
	state.m_bEnableShadows = m_bEnableShadows;
	state.m_pSpotlightTexture = materials->FindTexture( m_SpotlightTextureName, TEXTURE_GROUP_OTHER, false );
	state.m_nSpotlightTextureFrame = m_nSpotlightTextureFrame;

	state.m_nShadowQuality = m_nShadowQuality; // Allow entity to affect shadow quality

	if( m_LightHandle == CLIENTSHADOW_INVALID_HANDLE )
	{
		m_LightHandle = g_pClientShadowMgr->CreateFlashlight( state );
		if ( m_LightHandle != CLIENTSHADOW_INVALID_HANDLE )
		{
			++s_nActiveMapProjectedTextures;
		}
	}
	else
	{
		if ( m_hTargetEntity != NULL || bForceUpdate == true )
		{
			g_pClientShadowMgr->UpdateFlashlightState( m_LightHandle, state );
		}
	}

	if( m_bLightOnlyTarget )
	{
		g_pClientShadowMgr->SetFlashlightTarget( m_LightHandle, m_hTargetEntity );
	}
	else
	{
		g_pClientShadowMgr->SetFlashlightTarget( m_LightHandle, NULL );
	}

	g_pClientShadowMgr->SetFlashlightLightWorld( m_LightHandle, m_bLightWorld );

	if ( bForceUpdate == false )
	{
		g_pClientShadowMgr->UpdateProjectedTexture( m_LightHandle, true );
	}
}

void C_EnvProjectedTexture::Simulate( void )
{
	UpdateLight( false );

	BaseClass::Simulate();
}

//-----------------------------------------------------------------------------
// Global Real-Time Dynamic Sun Shadow System
// Reads the map's light_environment entity from the BSP entity lump and drives
// a texel-snapped hardware shadow-depth projected sun light around the player.
// Automatically yields whenever the player flashlight or a map-owned
// env_projectedtexture is active so the single shadow depth texture slot is
// never exceeded.
//-----------------------------------------------------------------------------
static ConVar r_sunshadow_enable( "r_sunshadow_enable", "1", FCVAR_ARCHIVE, "Enable global real-time dynamic sun shadows from map light_environment." );
static ConVar r_sunshadow_intensity( "r_sunshadow_intensity", "1.2", FCVAR_ARCHIVE, "Intensity scale for dynamic sun lighting (0.0 - 4.0)." );
static ConVar r_sunshadow_dist( "r_sunshadow_dist", "1800", FCVAR_ARCHIVE, "Virtual sun shadow camera pullback distance." );
static ConVar r_sunshadow_fov( "r_sunshadow_fov", "40", FCVAR_ARCHIVE, "Dynamic sun shadow frustum FOV in degrees." );
static ConVar r_sunshadow_bias( "r_sunshadow_bias", "0.00025", FCVAR_ARCHIVE, "Dynamic sun shadow depth bias." );
static ConVar r_sunshadow_slopebias( "r_sunshadow_slopebias", "3.5", FCVAR_ARCHIVE, "Dynamic sun shadow slope-scaled depth bias." );
static ConVar r_sunshadow_filter( "r_sunshadow_filter", "2.0", FCVAR_ARCHIVE, "Dynamic sun shadow PCF filter size." );
static ConVar r_sunshadow_indoor_fade( "r_sunshadow_indoor_fade", "1", FCVAR_ARCHIVE, "Smoothly fade out dynamic sun shadows when deep indoors without sky visibility." );
static ConVar r_sunshadow_debug( "r_sunshadow_debug", "0", FCVAR_NONE, "Draw dynamic sun shadow frustum and print parsed light_environment info." );

static bool ParseEntityQuotedToken( const char *&pCursor, char *pOut, int nOutSize )
{
	while ( *pCursor && ( *pCursor == ' ' || *pCursor == '\t' || *pCursor == '\r' || *pCursor == '\n' ) )
		++pCursor;

	if ( *pCursor != '\"' )
		return false;

	++pCursor; // skip opening quote
	int nLen = 0;
	while ( *pCursor && *pCursor != '\"' )
	{
		if ( nLen < nOutSize - 1 )
			pOut[nLen++] = *pCursor;
		++pCursor;
	}
	pOut[nLen] = '\0';

	if ( *pCursor == '\"' )
		++pCursor;
	return true;
}

class CClientSunShadowSystem : public CAutoGameSystemPerFrame
{
public:
	CClientSunShadowSystem() : CAutoGameSystemPerFrame( "CClientSunShadowSystem" )
	{
		m_LightHandle = CLIENTSHADOW_INVALID_HANDLE;
		m_bMapParsed = false;
		m_bMapHasSun = false;
		m_vecSunDir.Init( 0.0f, 0.0f, -1.0f );
		m_vecSunRight.Init( 1.0f, 0.0f, 0.0f );
		m_vecSunUp.Init( 0.0f, 1.0f, 0.0f );
		m_vecSunColor.Init( 1.0f, 0.96f, 0.90f );
		m_flMapBrightnessScale = 1.0f;
		m_flSkyVisSmoothed = 1.0f;
	}

	virtual void Shutdown()
	{
		DestroySunLight();
		m_SunTexture.Shutdown();
	}

	virtual void LevelInitPostEntity()
	{
		DestroySunLight();
		m_bMapParsed = false;
		m_bMapHasSun = false;
		m_flSkyVisSmoothed = 1.0f;
		ParseMapLightEnvironment();
	}

	virtual void LevelShutdownPreEntity()
	{
		DestroySunLight();
		m_bMapParsed = false;
		m_bMapHasSun = false;
		m_flSkyVisSmoothed = 1.0f;
	}

	virtual void Update( float frametime )
	{
		if ( !r_sunshadow_enable.GetBool() || !engine || !engine->IsInGame() || engine->IsDrawingLoadingImage() )
		{
			DestroySunLight();
			return;
		}

		if ( !m_bMapParsed )
		{
			ParseMapLightEnvironment();
		}

		if ( !m_bMapHasSun )
		{
			DestroySunLight();
			return;
		}

		static ConVarRef r_flashlightdepthtexture( "r_flashlightdepthtexture" );
		static ConVarRef r_shadows( "r_shadows" );
		static ConVarRef r_flashlightdepthres( "r_flashlightdepthres" );

		if ( !materials || !materials->SupportsShadowDepthTextures() ||
			( r_flashlightdepthtexture.IsValid() && !r_flashlightdepthtexture.GetBool() ) ||
			( r_shadows.IsValid() && !r_shadows.GetBool() ) )
		{
			DestroySunLight();
			return;
		}

		// Leave room for up to 3 map-owned env_projectedtexture lights + player flashlight (cache has 4 depth slots).
		if ( s_nActiveMapProjectedTextures >= 3 )
		{
			DestroySunLight();
			return;
		}

		C_BasePlayer *pPlayer = C_BasePlayer::GetLocalPlayer();
		if ( !pPlayer )
		{
			DestroySunLight();
			return;
		}

		Vector vEyePos = pPlayer->EyePosition();
		Vector vCamFwd;
		pPlayer->EyeVectors( &vCamFwd );

		// Smooth sky-visibility attenuation when deep indoors without any sky sightline.
		float flDt = clamp( frametime, 0.0f, 0.1f );
		if ( r_sunshadow_indoor_fade.GetBool() )
		{
			float flTargetVis = ComputeSkyVisibility( pPlayer, vEyePos, vCamFwd );
			float flRate = ( flTargetVis > m_flSkyVisSmoothed ) ? 5.0f : 2.2f;
			m_flSkyVisSmoothed = Approach( flTargetVis, m_flSkyVisSmoothed, flDt * flRate );
		}
		else
		{
			m_flSkyVisSmoothed = 1.0f;
		}

		// Compensate for SetFlashLightColorFromState's HDR (0.25x) vs SDR (2.0x) and sRGB-blend (2.5x) multipliers
		// so sun highlight & shadow contrast look vivid and consistent on both HDR (Lost Coast/EP1/EP2) and SDR maps.
		float flShaderScale = 2.0f;
		if ( g_pMaterialSystemHardwareConfig && g_pMaterialSystemHardwareConfig->GetHDREnabled() )
		{
			flShaderScale = 0.25f;
		}
		if ( g_pMaterialSystemHardwareConfig && g_pMaterialSystemHardwareConfig->UsesSRGBCorrectBlending() )
		{
			flShaderScale *= 2.5f;
		}
		float flHDRCompensation = 1.0f / Max( flShaderScale, 0.1f );

		float flIntensity = clamp( r_sunshadow_intensity.GetFloat(), 0.0f, 4.0f ) * flHDRCompensation * m_flMapBrightnessScale * m_flSkyVisSmoothed;
		if ( flIntensity < 0.01f )
		{
			DestroySunLight();
			return;
		}

		if ( !m_SunTexture.IsValid() )
		{
			if ( g_pMaterialSystemHardwareConfig && g_pMaterialSystemHardwareConfig->SupportsBorderColor() )
			{
				m_SunTexture.Init( "effects/flashlight_border", TEXTURE_GROUP_OTHER, true );
			}
			if ( !m_SunTexture.IsValid() || m_SunTexture->IsError() )
			{
				m_SunTexture.Init( "effects/flashlight001", TEXTURE_GROUP_OTHER, true );
			}
		}
		if ( !m_SunTexture.IsValid() || m_SunTexture->IsError() )
		{
			DestroySunLight();
			return;
		}

		// Bias coverage center slightly forward along the player's view direction on the XY plane.
		Vector vCamFwdFlat( vCamFwd.x, vCamFwd.y, 0.0f );
		if ( vCamFwdFlat.LengthSqr() > 0.001f )
		{
			VectorNormalize( vCamFwdFlat );
		}
		else
		{
			vCamFwdFlat.Zero();
		}

		float flDist = clamp( r_sunshadow_dist.GetFloat(), 800.0f, 6000.0f );
		float flFOV = clamp( r_sunshadow_fov.GetFloat(), 12.0f, 65.0f );
		float flDepthRes = ( r_flashlightdepthres.IsValid() && r_flashlightdepthres.GetInt() >= 256 )
			? (float)r_flashlightdepthres.GetInt()
			: 1024.0f;

		Vector vTargetCenter = vEyePos + vCamFwdFlat * 220.0f;

		// Snap target center to shadow-map texel grid in sun light space to eliminate edge shimmering.
		float flWorldSpan = 2.0f * flDist * tanf( DEG2RAD( flFOV * 0.5f ) );
		float flTexelWorldSize = flWorldSpan / flDepthRes;
		if ( flTexelWorldSize > 0.001f )
		{
			float flRightCoord = DotProduct( vTargetCenter, m_vecSunRight );
			float flUpCoord = DotProduct( vTargetCenter, m_vecSunUp );
			float flFwdCoord = DotProduct( vTargetCenter, m_vecSunDir );

			flRightCoord = floorf( flRightCoord / flTexelWorldSize + 0.5f ) * flTexelWorldSize;
			flUpCoord = floorf( flUpCoord / flTexelWorldSize + 0.5f ) * flTexelWorldSize;

			vTargetCenter = m_vecSunRight * flRightCoord + m_vecSunUp * flUpCoord + m_vecSunDir * flFwdCoord;
		}

		Vector vLightOrigin = vTargetCenter - m_vecSunDir * flDist;

		FlashlightState_t state;
		state.m_vecLightOrigin = vLightOrigin;
		BasisToQuaternion( m_vecSunDir, m_vecSunRight, m_vecSunUp, state.m_quatOrientation );

		state.m_fHorizontalFOVDegrees = flFOV;
		state.m_fVerticalFOVDegrees = flFOV;

		// Constant attenuation so sunlight strength stays uniform across the coverage cone.
		state.m_fConstantAtten = 1.0f;
		state.m_fLinearAtten = 0.0f;
		state.m_fQuadraticAtten = 0.0f;

		state.m_Color[0] = m_vecSunColor.x * flIntensity;
		state.m_Color[1] = m_vecSunColor.y * flIntensity;
		state.m_Color[2] = m_vecSunColor.z * flIntensity;
		state.m_Color[3] = 0.0f;

		// Tight NearZ/FarZ frustum for high 16/24-bit depth precision; 0.6 * FarZ > flDist keeps
		// endFalloffFactor at 1.0 around the player while smoothly fading deeper geometry.
		state.m_NearZ = Max( 128.0f, flDist - 1400.0f );
		state.m_FarZ = flDist + 1800.0f;

		state.m_bEnableShadows = true;
		state.m_bDrawShadowFrustum = r_sunshadow_debug.GetBool();
		state.m_flShadowMapResolution = flDepthRes;
		state.m_flShadowFilterSize = clamp( r_sunshadow_filter.GetFloat(), 0.5f, 8.0f );
		state.m_flShadowSlopeScaleDepthBias = r_sunshadow_slopebias.GetFloat();
		state.m_flShadowDepthBias = r_sunshadow_bias.GetFloat();
		state.m_flShadowAtten = 0.0f;
		state.m_nShadowQuality = 1;

		state.m_pSpotlightTexture = m_SunTexture;
		state.m_nSpotlightTextureFrame = 0;

		if ( m_LightHandle == CLIENTSHADOW_INVALID_HANDLE )
		{
			m_LightHandle = g_pClientShadowMgr->CreateFlashlight( state );
			if ( m_LightHandle != CLIENTSHADOW_INVALID_HANDLE )
			{
				g_pClientShadowMgr->SetFlashlightTarget( m_LightHandle, NULL );
				g_pClientShadowMgr->SetFlashlightLightWorld( m_LightHandle, true );
			}
		}
		else
		{
			g_pClientShadowMgr->UpdateFlashlightState( m_LightHandle, state );
		}

		if ( m_LightHandle != CLIENTSHADOW_INVALID_HANDLE )
		{
			g_pClientShadowMgr->UpdateProjectedTexture( m_LightHandle, true );
		}
	}

	bool GetSunPostFXInfo( Vector &vOutToSunDir, Vector &vOutSunColor, float &flOutSunStrength )
	{
		if ( !engine || !engine->IsInGame() )
			return false;
		if ( !m_bMapParsed )
			ParseMapLightEnvironment();
		if ( !m_bMapHasSun )
			return false;

		vOutToSunDir = -m_vecSunDir;
		vOutSunColor = m_vecSunColor;
		flOutSunStrength = m_flMapBrightnessScale * m_flSkyVisSmoothed;
		return true;
	}

private:
	void DestroySunLight()
	{
		if ( m_LightHandle != CLIENTSHADOW_INVALID_HANDLE )
		{
			g_pClientShadowMgr->DestroyFlashlight( m_LightHandle );
			m_LightHandle = CLIENTSHADOW_INVALID_HANDLE;
		}
	}

	bool TraceHitsSky( const Vector &vStart, const Vector &vDir, C_BasePlayer *pPlayer ) const
	{
		trace_t tr;
		UTIL_TraceLine( vStart, vStart + vDir * 4096.0f, MASK_OPAQUE, pPlayer, COLLISION_GROUP_NONE, &tr );
		if ( tr.startsolid )
			return false;
		if ( !tr.DidHit() )
			return true;
		return ( ( tr.surface.flags & ( SURF_SKY | SURF_SKY2D ) ) != 0 );
	}

	float ComputeSkyVisibility( C_BasePlayer *pPlayer, const Vector &vEyePos, const Vector &vCamFwd ) const
	{
		Vector vToSun = -m_vecSunDir;
		Vector vUp( 0.0f, 0.0f, 1.0f );

		// Direct check from player eye toward sun and straight up.
		if ( TraceHitsSky( vEyePos + Vector( 0, 0, 8 ), vToSun, pPlayer ) )
			return 1.0f;
		if ( TraceHitsSky( vEyePos + Vector( 0, 0, 8 ), vUp, pPlayer ) )
			return 1.0f;

		// Check reachable look-ahead points so standing inside a room looking out a window
		// or doorway still receives real-time sunlight streaming inside.
		Vector vFwdFlat( vCamFwd.x, vCamFwd.y, 0.0f );
		if ( vFwdFlat.LengthSqr() > 0.001f )
		{
			VectorNormalize( vFwdFlat );
			trace_t trReach;
			UTIL_TraceLine( vEyePos, vEyePos + vFwdFlat * 420.0f, MASK_OPAQUE, pPlayer, COLLISION_GROUP_NONE, &trReach );
			float flReachDist = trReach.fraction * 420.0f;
			if ( flReachDist > 48.0f )
			{
				Vector vProbe1 = vEyePos + vFwdFlat * Min( flReachDist - 16.0f, 180.0f ) + Vector( 0, 0, 16 );
				if ( TraceHitsSky( vProbe1, vToSun, pPlayer ) )
					return 1.0f;

				if ( flReachDist > 200.0f )
				{
					Vector vProbe2 = vEyePos + vFwdFlat * ( flReachDist - 16.0f ) + Vector( 0, 0, 16 );
					if ( TraceHitsSky( vProbe2, vToSun, pPlayer ) )
						return 1.0f;
				}
			}
		}

		// Cardinal probes around the player (clamped by reachable geometry).
		static const Vector s_Offsets[4] = {
			Vector( 160.0f, 0.0f, 0.0f ),
			Vector( -160.0f, 0.0f, 0.0f ),
			Vector( 0.0f, 160.0f, 0.0f ),
			Vector( 0.0f, -160.0f, 0.0f )
		};
		for ( int i = 0; i < 4; ++i )
		{
			trace_t trSide;
			UTIL_TraceLine( vEyePos, vEyePos + s_Offsets[i], MASK_OPAQUE, pPlayer, COLLISION_GROUP_NONE, &trSide );
			if ( trSide.fraction > 0.25f )
			{
				Vector vProbe = vEyePos + s_Offsets[i] * ( trSide.fraction * 0.9f ) + Vector( 0, 0, 12 );
				if ( TraceHitsSky( vProbe, vToSun, pPlayer ) )
					return 1.0f;
			}
		}

		return 0.0f;
	}

	void ParseMapLightEnvironment()
	{
		m_bMapParsed = true;
		m_bMapHasSun = false;

		if ( !engine )
			return;

		const char *pEnts = engine->GetMapEntitiesString();
		if ( !pEnts || !pEnts[0] )
			return;

		const char *pCursor = pEnts;
		while ( *pCursor )
		{
			while ( *pCursor && *pCursor != '{' )
				++pCursor;
			if ( !*pCursor )
				break;
			++pCursor; // skip '{'

			bool bIsLightEnv = false;
			QAngle angles( 0.0f, 0.0f, 0.0f );
			float flAngle = 0.0f;
			bool bHasAngle = false;
			float flPitch = 0.0f;
			bool bHasPitch = false;

			float lightRGB[4] = { 255.0f, 255.0f, 255.0f, 200.0f };
			bool bHasLight = false;
			float lightHDR[4] = { -1.0f, -1.0f, -1.0f, 1.0f };
			bool bHasLightHDR = false;
			float flLightScaleHDR = 1.0f;

			char szKey[128];
			char szVal[256];

			while ( *pCursor )
			{
				while ( *pCursor && ( *pCursor == ' ' || *pCursor == '\t' || *pCursor == '\r' || *pCursor == '\n' ) )
					++pCursor;
				if ( !*pCursor || *pCursor == '}' )
				{
					if ( *pCursor == '}' )
						++pCursor;
					break;
				}

				if ( !ParseEntityQuotedToken( pCursor, szKey, sizeof( szKey ) ) )
				{
					++pCursor;
					continue;
				}
				if ( !ParseEntityQuotedToken( pCursor, szVal, sizeof( szVal ) ) )
					break;

				if ( !Q_stricmp( szKey, "classname" ) )
				{
					if ( !Q_stricmp( szVal, "light_environment" ) )
						bIsLightEnv = true;
				}
				else if ( !Q_stricmp( szKey, "angles" ) )
				{
					sscanf( szVal, "%f %f %f", &angles.x, &angles.y, &angles.z );
				}
				else if ( !Q_stricmp( szKey, "angle" ) )
				{
					flAngle = (float)atof( szVal );
					bHasAngle = true;
				}
				else if ( !Q_stricmp( szKey, "pitch" ) )
				{
					flPitch = (float)atof( szVal );
					bHasPitch = true;
				}
				else if ( !Q_stricmp( szKey, "_light" ) )
				{
					int nRead = sscanf( szVal, "%f %f %f %f", &lightRGB[0], &lightRGB[1], &lightRGB[2], &lightRGB[3] );
					if ( nRead == 3 )
						lightRGB[3] = 200.0f;
					if ( nRead >= 3 )
						bHasLight = true;
				}
				else if ( !Q_stricmp( szKey, "_lightHDR" ) )
				{
					int nRead = sscanf( szVal, "%f %f %f %f", &lightHDR[0], &lightHDR[1], &lightHDR[2], &lightHDR[3] );
					if ( nRead == 3 )
						lightHDR[3] = 200.0f;
					if ( nRead >= 3 && lightHDR[0] >= 0.0f && lightHDR[1] >= 0.0f && lightHDR[2] >= 0.0f )
						bHasLightHDR = true;
				}
				else if ( !Q_stricmp( szKey, "_lightscaleHDR" ) )
				{
					flLightScaleHDR = clamp( (float)atof( szVal ), 0.0f, 4.0f );
				}
			}

			if ( !bIsLightEnv )
				continue;

			// Compute sunlight direction matching VRAD's SetupLightNormalFromProps.
			Vector vDir;
			if ( bHasAngle && flAngle == -2.0f )
			{
				vDir.Init( 0.0f, 0.0f, -1.0f );
			}
			else if ( bHasAngle && flAngle == -1.0f )
			{
				vDir.Init( 0.0f, 0.0f, -1.0f );
			}
			else
			{
				float flYaw = ( bHasAngle && flAngle != 0.0f ) ? flAngle : angles.y;
				float flEffPitch = bHasPitch ? flPitch : angles.x;

				float flYawRad = DEG2RAD( flYaw );
				float flPitchRad = DEG2RAD( flEffPitch );
				float flCosPitch = cosf( flPitchRad );

				vDir.x = cosf( flYawRad ) * flCosPitch;
				vDir.y = sinf( flYawRad ) * flCosPitch;
				vDir.z = sinf( flPitchRad );
			}

			if ( vDir.LengthSqr() < 0.0001f )
			{
				vDir.Init( 0.35f, 0.35f, -0.87f );
			}
			VectorNormalize( vDir );

			// Ensure rays always come from above the horizon to avoid extreme grazing shadow artifacts.
			if ( vDir.z > -0.18f )
			{
				vDir.z = -0.18f;
				VectorNormalize( vDir );
			}

			bool bHDR = ( g_pMaterialSystemHardwareConfig && g_pMaterialSystemHardwareConfig->GetHDREnabled() );
			const float *pColorSrc = ( bHDR && bHasLightHDR ) ? lightHDR : ( bHasLight ? lightRGB : NULL );
			float flBrightness = 200.0f;
			float flEffectiveSun = 200.0f;
			Vector vColor( 1.0f, 0.96f, 0.90f );

			if ( pColorSrc )
			{
				flBrightness = pColorSrc[3];
				float flMaxC = Max( pColorSrc[0], Max( pColorSrc[1], pColorSrc[2] ) );
				if ( flMaxC > 1.0f && flBrightness > 0.0f )
				{
					vColor.Init( pColorSrc[0] / flMaxC, pColorSrc[1] / flMaxC, pColorSrc[2] / flMaxC );
					// Match VRAD direct skylight intensity: RGB peak (0..1) * brightness * HDR scale.
					// Preserves dimmed RGB on night/dusk maps (e.g. "50 70 110 150").
					flEffectiveSun = flBrightness * ( flMaxC / 255.0f ) * ( bHDR ? flLightScaleHDR : 1.0f );
				}
				else
				{
					flEffectiveSun = 0.0f;
				}
			}

			// Pitch-black night or disabled light_environment: turn off sun shadows automatically.
			if ( flEffectiveSun < 12.0f )
			{
				m_bMapHasSun = false;
				Msg( "[SunShadow] Disabled on dark/night map (effSun=%.1f)\n", flEffectiveSun );
				return;
			}

			// Smooth day / dusk / moonlight brightness curve:
			//   ~450+ (sunny day)  -> 1.00
			//   ~200-300 (evening) -> 0.50 - 0.71
			//   ~30-80 (moonlight) -> 0.10 - 0.23
			float flNormSun = clamp( flEffectiveSun / 450.0f, 0.0f, 1.0f );
			m_flMapBrightnessScale = clamp( powf( flNormSun, 0.85f ), 0.05f, 1.0f );
			m_vecSunColor = vColor;
			m_vecSunDir = vDir;

			QAngle sunAngles;
			VectorAngles( m_vecSunDir, sunAngles );
			AngleVectors( sunAngles, &m_vecSunDir, &m_vecSunRight, &m_vecSunUp );
			VectorNormalize( m_vecSunDir );
			VectorNormalize( m_vecSunRight );
			VectorNormalize( m_vecSunUp );

			m_bMapHasSun = true;

			const char *pszTimeLabel = ( flEffectiveSun >= 320.0f ) ? "day" : ( ( flEffectiveSun >= 110.0f ) ? "dusk" : "night" );
			Msg( "[SunShadow] Active (%s): dir=(%.2f, %.2f, %.2f) color=(%.2f, %.2f, %.2f) effSun=%.1f scale=%.2f hdr=%d\n",
				pszTimeLabel,
				m_vecSunDir.x, m_vecSunDir.y, m_vecSunDir.z,
				m_vecSunColor.x, m_vecSunColor.y, m_vecSunColor.z,
				flEffectiveSun, m_flMapBrightnessScale, bHDR ? 1 : 0 );
			return;
		}
	}

	ClientShadowHandle_t m_LightHandle;
	CTextureReference m_SunTexture;
	bool m_bMapParsed;
	bool m_bMapHasSun;
	Vector m_vecSunDir;
	Vector m_vecSunRight;
	Vector m_vecSunUp;
	Vector m_vecSunColor;
	float m_flMapBrightnessScale;
	float m_flSkyVisSmoothed;
};

static CClientSunShadowSystem g_ClientSunShadowSystem;

bool GetClientSunPostFXInfo( Vector &vOutToSunDir, Vector &vOutSunColor, float &flOutSunStrength )
{
	return g_ClientSunShadowSystem.GetSunPostFXInfo( vOutToSunDir, vOutSunColor, flOutSunStrength );
}

