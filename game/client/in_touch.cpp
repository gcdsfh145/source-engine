 //========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: Mouse input routines
//
// $Workfile:     $
// $Date:         $
// $NoKeywords: $
//===========================================================================//
#if defined( WIN32 ) && !defined( _X360 )
#define _WIN32_WINNT 0x0502
#include <windows.h>
#endif
#include "cbase.h"
#include "hud.h"
#include "cdll_int.h"
#include "kbutton.h"
#include "basehandle.h"
#include "usercmd.h"
#include "input.h"
#include "iviewrender.h"
#include "iclientmode.h"
#include "tier0/icommandline.h"
#include "vgui/ISurface.h"
#include "vgui_controls/Controls.h"
#include "vgui/Cursor.h"
#include "cdll_client_int.h"
#include "cdll_util.h"
#include "tier1/convar_serverbounded.h"
#include "cam_thirdperson.h"
#include "inputsystem/iinputsystem.h"
#include "touch.h"
#if defined( USE_SDL ) && defined( ANDROID )
#include <SDL3/SDL_init.h>
#include <SDL3/SDL_sensor.h>
#endif

// up / down
#define	PITCH	0
// left / right
#define	YAW		1

extern ConVar cl_sidespeed;
extern ConVar cl_forwardspeed;
extern ConVar sensitivity;
extern ConVar lookstrafe;
extern ConVar thirdperson_platformer;
extern ConVar touch_pitch;
extern ConVar touch_yaw;
extern ConVar default_fov;

#ifdef PORTAL
extern bool g_bUpsideDown;
#endif

ConVar touch_enable_accel( "touch_enable_accel", "0", FCVAR_ARCHIVE );
ConVar touch_accel( "touch_accel", "1.f", FCVAR_ARCHIVE );
ConVar touch_reverse( "touch_reverse", "0", FCVAR_ARCHIVE );
ConVar touch_sensitivity( "touch_sensitivity", "3.0", FCVAR_ARCHIVE, "touch look sensitivity" );

ConVar gyro_enable( "gyro_enable", "0", FCVAR_ARCHIVE, "Enable mobile gyroscope aim assist (Android SDL3 sensor)." );
ConVar gyro_sensitivity( "gyro_sensitivity", "1.2", FCVAR_ARCHIVE, "Gyroscope aim sensitivity scale." );
ConVar gyro_deadzone( "gyro_deadzone", "0.025", FCVAR_ARCHIVE, "Gyroscope angular velocity deadzone (rad/s)." );
ConVar gyro_invert_x( "gyro_invert_x", "0", FCVAR_ARCHIVE, "Invert gyroscope horizontal yaw." );
ConVar gyro_invert_y( "gyro_invert_y", "0", FCVAR_ARCHIVE, "Invert gyroscope vertical pitch." );
ConVar gyro_swap_xy( "gyro_swap_xy", "0", FCVAR_ARCHIVE, "Swap gyroscope X/Y axes for alternate landscape orientation." );

#if defined( USE_SDL ) && defined( ANDROID )
static SDL_Sensor *s_pGyroSensor = NULL;
static bool s_bGyroInitAttempted = false;

static void UpdateAndroidGyroDelta( float &dx, float &dy )
{
	if ( !gyro_enable.GetBool() )
	{
		if ( s_pGyroSensor )
		{
			SDL_CloseSensor( s_pGyroSensor );
			s_pGyroSensor = NULL;
		}
		s_bGyroInitAttempted = false;
		return;
	}

	if ( !s_pGyroSensor && !s_bGyroInitAttempted )
	{
		s_bGyroInitAttempted = true;
		if ( SDL_InitSubSystem( SDL_INIT_SENSOR ) )
		{
			int nCount = 0;
			SDL_SensorID *pIDs = SDL_GetSensors( &nCount );
			if ( pIDs )
			{
				for ( int i = 0; i < nCount; ++i )
				{
					if ( SDL_GetSensorTypeForID( pIDs[i] ) == SDL_SENSOR_GYRO )
					{
						s_pGyroSensor = SDL_OpenSensor( pIDs[i] );
						break;
					}
				}
				SDL_free( pIDs );
			}
		}
	}

	if ( !s_pGyroSensor )
		return;

	SDL_UpdateSensors();
	float data[3] = { 0.0f, 0.0f, 0.0f };
	if ( !SDL_GetSensorData( s_pGyroSensor, data, 3 ) )
		return;

	float flDt = clamp( gpGlobals->frametime, 0.0f, 0.05f );
	if ( flDt <= 0.0f )
		return;

	// Landscape orientation default: data[0]=yaw turn, data[1]=pitch tilt (rad/s)
	float gx = gyro_swap_xy.GetBool() ? data[1] : data[0];
	float gy = gyro_swap_xy.GetBool() ? data[0] : data[1];

	float dz = clamp( gyro_deadzone.GetFloat(), 0.0f, 0.5f );
	if ( fabsf( gx ) < dz ) gx = 0.0f;
	if ( fabsf( gy ) < dz ) gy = 0.0f;

	float flScale = RAD2DEG( flDt ) * clamp( gyro_sensitivity.GetFloat(), 0.1f, 8.0f ) * gHUD.GetFOVSensitivityAdjust();
	float sx = gyro_invert_x.GetBool() ? -1.0f : 1.0f;
	float sy = gyro_invert_y.GetBool() ? -1.0f : 1.0f;

	dx += -gx * flScale * sx;
	dy += -gy * flScale * sy;
}
#endif

void CInput::TouchScale( float &dx, float &dy )
{
	dx *= touch_yaw.GetFloat();
	dy *= touch_pitch.GetFloat();

	float sensitivity = touch_sensitivity.GetFloat() * gHUD.GetFOVSensitivityAdjust() * ( touch_reverse.GetBool() ? -1.f : 1.f );

	if( touch_enable_accel.GetBool() )
	{
		float raw_touch_movement_distance_squared = dx * dx + dy * dy;
		float fExp = MAX(0.0f, (touch_accel.GetFloat() - 1.0f) / 2.0f);
		float accelerated_sensitivity = powf( raw_touch_movement_distance_squared, fExp ) * sensitivity;

		dx *= accelerated_sensitivity;
		dy *= accelerated_sensitivity;
	}
	else
	{
		dx *= sensitivity;
		dy *= sensitivity;
	}
}

void CInput::ApplyTouch( QAngle &viewangles, CUserCmd *cmd, float dx, float dy )
{
	extern bool Physgun_MouseRotate( void );
	if ( Physgun_MouseRotate() )
	{
		// Freeze camera on Android touch drag while holding Use (E) with the
		// physgun, scaling degrees to match physgun_rotation_sensitivity (0.05).
		cmd->mousedx = (short)clamp( dx * 20.0f, -32000.0f, 32000.0f );
		cmd->mousedy = (short)clamp( dy * 20.0f, -32000.0f, 32000.0f );
		return;
	}

	viewangles[YAW] -= dx;
	viewangles[PITCH] += dy;
	cmd->mousedx = dx;
	cmd->mousedy = dy;
}

void CInput::TouchMove( CUserCmd *cmd )
{
	QAngle viewangles;
	float dx,dy,side,forward,pitch,yaw;

	engine->GetViewAngles( viewangles );

	view->StopPitchDrift();

	gTouch.GetTouchAccumulators( &side, &forward, &yaw, &pitch );

	cmd->sidemove -= cl_sidespeed.GetFloat() * side;
	cmd->forwardmove += cl_forwardspeed.GetFloat() * forward;

	gTouch.GetTouchDelta( yaw, pitch, &dx, &dy );

	TouchScale( dx, dy );

#if defined( USE_SDL ) && defined( ANDROID )
	UpdateAndroidGyroDelta( dx, dy );
#endif

	// Let the client mode at the mouse input before it's used
	g_pClientMode->OverrideMouseInput( &dx, &dy );

	// Add mouse X/Y movement to cmd
	ApplyTouch( viewangles, cmd, dx, dy );

	// Store out the new viewangles.
	engine->SetViewAngles( viewangles );
}
