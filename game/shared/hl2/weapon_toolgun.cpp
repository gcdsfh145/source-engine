//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: GMod-style Handheld Tool Gun (weapon_toolgun) — shared client/server.
//   - LMB: Execute active tool mode (Weld, Rope, Axis, Elastic, Thruster,
//          Balloon, Wheel, Dynamite, Remover, Freeze, Duplicate, Color,
//          Material, NoCollide, KeepUpright, Ignite, Explode, Launch)
//   - RMB: Context-sensitive secondary action (Toggle Thrusters, Drive Wheels,
//          Detonate Dynamite, Pop Balloons, Reset Color/Material, Cancel A+B,
//          or Cycle Tool Mode)
//   - Reload (R): Clear constraints on aimed prop, or Undo when aimed at world
//   - Draws a live GMod Tool Mode HUD panel while equipped
//
//=============================================================================//

#include "cbase.h"
#include "basehlcombatweapon_shared.h"
#include "in_buttons.h"
#include "beam_shared.h"

#ifdef CLIENT_DLL
#include "hud.h"
#include "c_baseplayer.h"
#include "vgui/ISurface.h"
#include "vgui_controls/Controls.h"
#include "vgui/IScheme.h"
#else
#include "player.h"
#include "sandbox_tools.h"
#include "IEffects.h"
#endif

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

#ifdef CLIENT_DLL
#define CWeaponToolGun C_WeaponToolGun
#endif

ConVar gmod_toolmode( "gmod_toolmode", "weld", FCVAR_ARCHIVE | FCVAR_REPLICATED,
	"Active GMod Tool Gun mode (weld/rope/axis/elastic/thruster/balloon/wheel/dynamite/remover/freeze/duplicate/color/material/nocollide/upright/ignite/explode/launch)." );

namespace
{
	struct ToolModeInfo_t
	{
		const char    *pszId;
		const wchar_t *pwszTitle;
		const wchar_t *pwszHint;
	};

	static const ToolModeInfo_t s_ToolModes[] = {
		{ "weld",      L"焊接 (Weld)",         L"左键: 选物体A→物体B/墙面 | 右键: 取消 | R: 清约束" },
		{ "rope",      L"绳索 (Rope)",         L"左键: 选点A→点B连接 | 右键: 取消 | R: 清约束" },
		{ "axis",      L"轴承 (Axis)",         L"左键: 选物体A→基座建旋转轴 | 右键: 取消 | R: 清约束" },
		{ "elastic",   L"弹簧 (Elastic)",      L"左键: 选点A→点B连弹簧 | 右键: 取消 | R: 清约束" },
		{ "thruster",  L"推进器 (Thruster)",   L"左键: 表面安装推进器 | 右键: 全部点火/关闭 | R: 撤销" },
		{ "balloon",   L"气球 (Balloon)",      L"左键: 系上浮力气球 | 右键: 扎破全部气球 | R: 撤销" },
		{ "wheel",     L"电动轮子 (Wheel)",    L"左键: 安装轮子 | 右键: 前进/倒车/停止 | R: 清约束" },
		{ "dynamite",  L"遥控炸药 (Dynamite)", L"左键: 粘贴炸药 | 右键: 全部引爆 | R: 撤销" },
		{ "duplicator",L"蓝图复制器 (Dupe)",   L"左键: 粘贴整组蓝图 | 右键: 复制作品 | R: 撤销" },
		{ "remover",   L"移除器 (Remover)",    L"左键: 删除目标物体 | 右键: 切换工具 | R: 撤销" },
		{ "freeze",    L"冻结 (Freeze)",       L"左键: 冻结/解冻物体 | 右键: 切换工具 | R: 撤销" },
		{ "duplicate", L"复制 (Duplicate)",    L"左键: 克隆道具/NPC | 右键: 切换工具 | R: 撤销" },
		{ "color",     L"染色 (Color)",        L"左键: 随机染色 | 右键: 还原原色 | R: 撤销" },
		{ "material",  L"材质 (Material)",     L"左键: 切换玻璃/全息/黄金等 | 右键: 恢复默认" },
		{ "nocollide", L"无碰撞 (NoCollide)",  L"左键: 切换无碰撞 | 右键: 切换工具 | R: 撤销" },
		{ "upright",   L"保持直立 (Upright)",  L"左键: 保持物体直立 | 右键: 切换工具 | R: 清约束" },
		{ "ignite",    L"点燃 (Ignite)",       L"左键: 点燃目标 | 右键: 切换工具 | R: 撤销" },
		{ "explode",   L"爆破 (Explode)",      L"左键: 准星位置引爆 | 右键: 切换工具" },
		{ "launch",    L"物理发射 (Launch)",   L"左键: 高速弹飞物理体 | 右键: 切换工具" },
	};

	static int FindToolModeIndex( const char *pszMode )
	{
		if ( !pszMode || !pszMode[0] )
			return 0;
		for ( int i = 0; i < ARRAYSIZE( s_ToolModes ); ++i )
		{
			if ( !Q_stricmp( s_ToolModes[i].pszId, pszMode ) )
				return i;
		}
		return 0;
	}

	static bool ModeHasDedicatedSecondary( const char *pszMode )
	{
		return !Q_stricmp( pszMode, "weld" ) ||
		       !Q_stricmp( pszMode, "rope" ) ||
		       !Q_stricmp( pszMode, "axis" ) ||
		       !Q_stricmp( pszMode, "elastic" ) ||
		       !Q_stricmp( pszMode, "thruster" ) ||
		       !Q_stricmp( pszMode, "balloon" ) ||
		       !Q_stricmp( pszMode, "wheel" ) ||
		       !Q_stricmp( pszMode, "dynamite" ) ||
		       !Q_stricmp( pszMode, "duplicator" ) ||
		       !Q_stricmp( pszMode, "color" ) ||
		       !Q_stricmp( pszMode, "material" );
	}
}

class CWeaponToolGun : public CBaseHLCombatWeapon
{
public:
	DECLARE_CLASS( CWeaponToolGun, CBaseHLCombatWeapon );
	DECLARE_NETWORKCLASS();
	DECLARE_PREDICTABLE();

	CWeaponToolGun();

	virtual const char *GetViewModel( int viewmodelindex = 0 ) const { return "models/weapons/v_357.mdl"; }
	virtual const char *GetWorldModel( void ) const { return "models/weapons/w_357.mdl"; }
	virtual const char *GetPrintName( void ) const { return "Tool Gun"; }
	virtual int GetSlot( void ) const { return 5; }
	virtual int GetPosition( void ) const { return 1; }
	virtual bool UsesClipsForAmmo1( void ) const { return false; }
	virtual bool UsesClipsForAmmo2( void ) const { return false; }
	virtual bool HasPrimaryAmmo( void ) { return true; }
	virtual bool HasAnyAmmo( void ) { return true; }
	virtual bool CanHolster( void ) { return true; }

	virtual void Precache( void );
	virtual void Spawn( void );
	virtual bool Deploy( void );
	virtual void PrimaryAttack( void );
	virtual void SecondaryAttack( void );
	virtual bool Reload( void );
	virtual void ItemPostFrame( void );

#ifdef CLIENT_DLL
	virtual void DrawCrosshair( void );
#else
	void FireToolBeamAndEffects( CBasePlayer *pOwner, const trace_t &tr, bool bSecondary );
#endif

private:
	CWeaponToolGun( const CWeaponToolGun & );
};

IMPLEMENT_NETWORKCLASS_ALIASED( WeaponToolGun, DT_WeaponToolGun )

BEGIN_NETWORK_TABLE( CWeaponToolGun, DT_WeaponToolGun )
END_NETWORK_TABLE()

#ifdef CLIENT_DLL
BEGIN_PREDICTION_DATA( CWeaponToolGun )
END_PREDICTION_DATA()
#endif

LINK_ENTITY_TO_CLASS( weapon_toolgun, CWeaponToolGun );
PRECACHE_WEAPON_REGISTER( weapon_toolgun );

CWeaponToolGun::CWeaponToolGun()
{
	m_bFiresUnderwater = true;
}

void CWeaponToolGun::Precache( void )
{
	BaseClass::Precache();
	PrecacheModel( "models/weapons/v_357.mdl" );
	PrecacheModel( "models/weapons/w_357.mdl" );
	PrecacheModel( "sprites/physbeam.vmt" );
	PrecacheScriptSound( "Weapon_357.Single" );
	PrecacheSound( "weapons/airboat/airboat_gun_lastshot1.wav" );
}

void CWeaponToolGun::Spawn( void )
{
	BaseClass::Spawn();
	m_iViewModelIndex = PrecacheModel( "models/weapons/v_357.mdl" );
	m_iWorldModelIndex = PrecacheModel( "models/weapons/w_357.mdl" );
	SetModel( "models/weapons/w_357.mdl" );
#ifndef CLIENT_DLL
	FallInit();
#endif
}

bool CWeaponToolGun::Deploy( void )
{
	m_flNextPrimaryAttack = gpGlobals->curtime + 0.15f;
	m_flNextSecondaryAttack = gpGlobals->curtime + 0.15f;
	return DefaultDeploy( (char *)GetViewModel(), (char *)GetWorldModel(), ACT_VM_DRAW, (char *)GetAnimPrefix() );
}

#ifndef CLIENT_DLL
void CWeaponToolGun::FireToolBeamAndEffects( CBasePlayer *pOwner, const trace_t &tr, bool bSecondary )
{
	if ( !pOwner )
		return;

	Vector vForward, vRight, vUp;
	pOwner->EyeVectors( &vForward, &vRight, &vUp );
	Vector vStart = pOwner->Weapon_ShootPosition() + vForward * 18.0f + vRight * 6.0f - vUp * 4.0f;

	CBeam *pBeam = CBeam::BeamCreate( "sprites/physbeam.vmt", 2.8f );
	if ( pBeam )
	{
		pBeam->PointsInit( vStart, tr.endpos );
		if ( bSecondary )
			pBeam->SetColor( 255, 185, 65 );
		else
			pBeam->SetColor( 75, 215, 255 );
		pBeam->SetBrightness( 245 );
		pBeam->SetNoise( 1.2f );
		pBeam->LiveForTime( 0.14f );
	}

	if ( tr.fraction < 1.0f && g_pEffects )
	{
		g_pEffects->Sparks( tr.endpos, 2, 1, &tr.plane.normal );
	}

	EmitSound( "weapons/airboat/airboat_gun_lastshot1.wav" );
}
#endif

void CWeaponToolGun::PrimaryAttack( void )
{
	CBasePlayer *pOwner = ToBasePlayer( GetOwner() );
	if ( !pOwner )
		return;

	m_flNextPrimaryAttack = gpGlobals->curtime + 0.22f;
	SendWeaponAnim( ACT_VM_PRIMARYATTACK );
	pOwner->SetAnimation( PLAYER_ATTACK1 );

#ifndef CLIENT_DLL
	Vector vStart = pOwner->Weapon_ShootPosition();
	Vector vForward;
	pOwner->EyeVectors( &vForward );

	trace_t tr;
	UTIL_TraceLine( vStart, vStart + vForward * 4096.0f, MASK_SHOT_HULL, pOwner, COLLISION_GROUP_NONE, &tr );

	FireToolBeamAndEffects( pOwner, tr, false );
	Sandbox_ExecuteToolMode( pOwner, gmod_toolmode.GetString(), false, tr );
#endif
}

void CWeaponToolGun::SecondaryAttack( void )
{
	CBasePlayer *pOwner = ToBasePlayer( GetOwner() );
	if ( !pOwner )
		return;

	m_flNextSecondaryAttack = gpGlobals->curtime + 0.25f;
	SendWeaponAnim( ACT_VM_PRIMARYATTACK );

#ifndef CLIENT_DLL
	const char *pszMode = gmod_toolmode.GetString();
	Vector vStart = pOwner->Weapon_ShootPosition();
	Vector vForward;
	pOwner->EyeVectors( &vForward );

	trace_t tr;
	UTIL_TraceLine( vStart, vStart + vForward * 4096.0f, MASK_SHOT_HULL, pOwner, COLLISION_GROUP_NONE, &tr );

	if ( ModeHasDedicatedSecondary( pszMode ) )
	{
		FireToolBeamAndEffects( pOwner, tr, true );
		Sandbox_ExecuteToolMode( pOwner, pszMode, true, tr );
	}
	else
	{
		// Cycle to next tool mode
		int nextIdx = ( FindToolModeIndex( pszMode ) + 1 ) % ARRAYSIZE( s_ToolModes );
		gmod_toolmode.SetValue( s_ToolModes[nextIdx].pszId );
		EmitSound( "weapons/airboat/airboat_gun_lastshot1.wav" );
	}
#endif
}

bool CWeaponToolGun::Reload( void )
{
	CBasePlayer *pOwner = ToBasePlayer( GetOwner() );
	if ( !pOwner || m_flNextPrimaryAttack > gpGlobals->curtime )
		return false;

	m_flNextPrimaryAttack = gpGlobals->curtime + 0.28f;

#ifndef CLIENT_DLL
	Vector vStart = pOwner->Weapon_ShootPosition();
	Vector vForward;
	pOwner->EyeVectors( &vForward );

	trace_t tr;
	UTIL_TraceLine( vStart, vStart + vForward * 4096.0f, MASK_SHOT_HULL, pOwner, COLLISION_GROUP_NONE, &tr );
	Sandbox_ToolReload( pOwner, tr );
#endif
	return true;
}

void CWeaponToolGun::ItemPostFrame( void )
{
	CBasePlayer *pOwner = ToBasePlayer( GetOwner() );
	if ( !pOwner )
		return;

	if ( ( pOwner->m_afButtonPressed & IN_RELOAD ) && m_flNextPrimaryAttack <= gpGlobals->curtime )
	{
		Reload();
		return;
	}
	if ( ( pOwner->m_afButtonPressed & IN_ATTACK ) && m_flNextPrimaryAttack <= gpGlobals->curtime )
	{
		PrimaryAttack();
		return;
	}
	if ( ( pOwner->m_afButtonPressed & IN_ATTACK2 ) && m_flNextSecondaryAttack <= gpGlobals->curtime )
	{
		SecondaryAttack();
		return;
	}

	WeaponIdle();
}

#ifdef CLIENT_DLL
void CWeaponToolGun::DrawCrosshair( void )
{
	BaseClass::DrawCrosshair();

	if ( !vgui::surface() || !vgui::scheme() )
		return;

	int sw = ScreenWidth();
	int sh = ScreenHeight();
	if ( sw <= 0 || sh <= 0 )
		return;

	int idx = FindToolModeIndex( gmod_toolmode.GetString() );
	const ToolModeInfo_t &info = s_ToolModes[idx];

	vgui::HScheme hScheme = vgui::scheme()->GetDefaultScheme();
	vgui::HFont hTitleFont = vgui::scheme()->GetIScheme( hScheme )->GetFont( "Default", true );
	vgui::HFont hHintFont  = vgui::scheme()->GetIScheme( hScheme )->GetFont( "DefaultSmall", true );
	if ( !hTitleFont )
		return;
	if ( !hHintFont )
		hHintFont = hTitleFont;

	wchar_t wszHeader[128];
	V_snwprintf( wszHeader, ARRAYSIZE( wszHeader ), L"TOOL GUN  |  %ls", info.pwszTitle );

	int tw = 0, th = 0, hw = 0, hh = 0;
	vgui::surface()->GetTextSize( hTitleFont, wszHeader, tw, th );
	vgui::surface()->GetTextSize( hHintFont, info.pwszHint, hw, hh );

	int boxW = MAX( tw, hw ) + 28;
	int boxH = th + hh + 16;
	int boxX = ( sw - boxW ) / 2;
	int boxY = 18;

	// Dark translucent card + GMod cyan top accent stripe
	vgui::surface()->DrawSetColor( 16, 22, 30, 195 );
	vgui::surface()->DrawFilledRect( boxX, boxY, boxX + boxW, boxY + boxH );
	vgui::surface()->DrawSetColor( 55, 195, 255, 240 );
	vgui::surface()->DrawFilledRect( boxX, boxY, boxX + boxW, boxY + 3 );
	vgui::surface()->DrawSetColor( 70, 140, 185, 160 );
	vgui::surface()->DrawOutlinedRect( boxX, boxY, boxX + boxW, boxY + boxH );

	// Title text
	vgui::surface()->DrawSetTextFont( hTitleFont );
	vgui::surface()->DrawSetTextColor( 125, 225, 255, 255 );
	vgui::surface()->DrawSetTextPos( boxX + ( boxW - tw ) / 2, boxY + 6 );
	vgui::surface()->DrawPrintText( wszHeader, wcslen( wszHeader ) );

	// Hint text
	vgui::surface()->DrawSetTextFont( hHintFont );
	vgui::surface()->DrawSetTextColor( 215, 225, 235, 235 );
	vgui::surface()->DrawSetTextPos( boxX + ( boxW - hw ) / 2, boxY + 8 + th );
	vgui::surface()->DrawPrintText( info.pwszHint, wcslen( info.pwszHint ) );
}
#endif

// Console helper to cycle tool mode from touch buttons / binds
static void CC_GMod_ToolNext( void )
{
	int nextIdx = ( FindToolModeIndex( gmod_toolmode.GetString() ) + 1 ) % ARRAYSIZE( s_ToolModes );
	gmod_toolmode.SetValue( s_ToolModes[nextIdx].pszId );
}
static ConCommand gmod_tool_next( "gmod_tool_next", CC_GMod_ToolNext, "Cycle to the next GMod Tool Gun mode." );
