//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: Modern Radial Weapon & Tool Gun Quick Wheel for Android & Desktop.
//   - Tool Wheel (2 pages covering all 19 Tool Gun modes incl. Duplicator)
//   - Weapon Wheel (dynamically reflects all owned player weapons)
//   - Tap/drag wedges to switch instantly; tap center hub to switch mode/page
//   - Optional slow-motion while open (gmod_wheel_slowmo 1)
//
//=============================================================================//

#include "cbase.h"
#include "vgui_quickwheel.h"
#include "c_baseplayer.h"
#include "basecombatweapon_shared.h"
#include <vgui/ISurface.h>
#include <vgui/IInput.h>
#include <vgui/IScheme.h>
#include <vgui_controls/Controls.h>
#include "convar.h"
#include <math.h>

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

CQuickWheel *g_pQuickWheel = NULL;

static ConVar gmod_wheel_slowmo( "gmod_wheel_slowmo", "0", FCVAR_ARCHIVE, "Enable subtle slow-motion (0.35x) while Quick Wheel is open in singleplayer." );

namespace
{
	struct StaticToolDef_t
	{
		const char    *pszId;
		const wchar_t *pwszShort;
		const wchar_t *pwszFull;
	};

	static const StaticToolDef_t s_WheelToolsPage0[] = {
		{ "weld",       L"焊接",     L"焊接 (Weld)" },
		{ "rope",       L"绳索",     L"绳索 (Rope)" },
		{ "thruster",   L"推进器",   L"推进器 (Thruster)" },
		{ "balloon",    L"气球",     L"浮力气球 (Balloon)" },
		{ "wheel",      L"电动轮",   L"电动轮子 (Wheel)" },
		{ "dynamite",   L"遥控C4",   L"遥控炸药 (Dynamite)" },
		{ "duplicator", L"蓝图复制", L"蓝图复制器 (Duplicator)" },
		{ "remover",    L"移除器",   L"移除器 (Remover)" },
		{ "freeze",     L"冻结",     L"冻结/解冻 (Freeze)" },
		{ "axis",       L"轴承",     L"旋转轴承 (Axis)" },
	};

	static const StaticToolDef_t s_WheelToolsPage1[] = {
		{ "elastic",   L"弹簧",   L"弹性弹簧 (Elastic)" },
		{ "duplicate", L"单件克隆", L"克隆道具/NPC" },
		{ "color",     L"染色",   L"随机染色 (Color)" },
		{ "material",  L"材质",   L"材质外观 (Material)" },
		{ "nocollide", L"无碰撞", L"切换无碰撞 (NoCollide)" },
		{ "upright",   L"直立",   L"保持直立 (Upright)" },
		{ "ignite",    L"点燃",   L"点燃目标 (Ignite)" },
		{ "explode",   L"爆破",   L"准星引爆 (Explode)" },
		{ "launch",    L"发射",   L"物理发射 (Launch)" },
	};

	static const wchar_t *GetFriendlyWeaponName( const char *pszClass )
	{
		if ( !pszClass ) return L"武器";
		if ( !Q_stricmp( pszClass, "weapon_physgun" ) )     return L"物理枪";
		if ( !Q_stricmp( pszClass, "weapon_toolgun" ) )     return L"工具枪";
		if ( !Q_stricmp( pszClass, "weapon_physcannon" ) )  return L"重力枪";
		if ( !Q_stricmp( pszClass, "weapon_crowbar" ) )     return L"撬棍";
		if ( !Q_stricmp( pszClass, "weapon_stunstick" ) )   return L"电击棍";
		if ( !Q_stricmp( pszClass, "weapon_pistol" ) )      return L"手枪";
		if ( !Q_stricmp( pszClass, "weapon_357" ) )         return L"左轮";
		if ( !Q_stricmp( pszClass, "weapon_smg1" ) )        return L"冲锋枪";
		if ( !Q_stricmp( pszClass, "weapon_ar2" ) )         return L"脉冲步枪";
		if ( !Q_stricmp( pszClass, "weapon_shotgun" ) )     return L"霰弹枪";
		if ( !Q_stricmp( pszClass, "weapon_crossbow" ) )    return L"十字弩";
		if ( !Q_stricmp( pszClass, "weapon_rpg" ) )         return L"火箭筒";
		if ( !Q_stricmp( pszClass, "weapon_frag" ) )        return L"手雷";
		if ( !Q_stricmp( pszClass, "weapon_bugbait" ) )     return L"信息素";
		if ( !Q_stricmp( pszClass, "weapon_slam" ) )        return L"地雷";
		return NULL;
	}
}

CQuickWheel::CQuickWheel( vgui::VPANEL parent )
	: BaseClass( NULL, "QuickWheelPanel" )
{
	SetParent( parent );
	SetPaintBackgroundEnabled( false );
	SetPaintBorderEnabled( false );
	SetMouseInputEnabled( true );
	SetKeyBoardInputEnabled( true );
	SetProportional( false );
	SetVisible( false );

	m_eMode = WHEEL_TOOLS;
	m_nToolPage = 0;
	m_nHoveredIdx = -1;
	m_bHubHovered = false;
	m_bHoldMode = false;
	m_bSlowMoApplied = false;
	m_nWhiteTexID = -1;
}

CQuickWheel::~CQuickWheel()
{
	if ( g_pQuickWheel == this )
		g_pQuickWheel = NULL;
}

void CQuickWheel::EnsureWhiteTexture( void )
{
	if ( m_nWhiteTexID >= 0 )
		return;
	m_nWhiteTexID = vgui::surface()->CreateNewTextureID( true );
	unsigned char white[4] = { 255, 255, 255, 255 };
	vgui::surface()->DrawSetTextureRGBA( m_nWhiteTexID, white, 1, 1, 0, false );
}

void CQuickWheel::RebuildItems( void )
{
	m_Items.RemoveAll();
	m_nHoveredIdx = -1;

	if ( m_eMode == WHEEL_TOOLS )
	{
		ConVarRef toolmode( "gmod_toolmode" );
		const char *curMode = toolmode.IsValid() ? toolmode.GetString() : "weld";
		const StaticToolDef_t *defs = ( m_nToolPage == 0 ) ? s_WheelToolsPage0 : s_WheelToolsPage1;
		int count = ( m_nToolPage == 0 ) ? ARRAYSIZE( s_WheelToolsPage0 ) : ARRAYSIZE( s_WheelToolsPage1 );

		for ( int i = 0; i < count; ++i )
		{
			WheelItem_t item;
			V_wcsncpy( item.wszLabel, defs[i].pwszShort, sizeof( item.wszLabel ) );
			V_wcsncpy( item.wszSub, defs[i].pwszFull, sizeof( item.wszSub ) );
			Q_snprintf( item.szCmd, sizeof( item.szCmd ), "gmod_toolmode %s; give weapon_toolgun; use weapon_toolgun", defs[i].pszId );
			item.bActive = !Q_stricmp( curMode, defs[i].pszId );
			m_Items.AddToTail( item );
		}
		return;
	}

	// Weapon Wheel: dynamically gather owned player weapons
	C_BasePlayer *pPlr = C_BasePlayer::GetLocalPlayer();
	C_BaseCombatWeapon *pActive = pPlr ? pPlr->GetActiveWeapon() : NULL;
	if ( pPlr )
	{
		for ( int i = 0; i < MAX_WEAPONS && m_Items.Count() < 12; ++i )
		{
			C_BaseCombatWeapon *pWpn = pPlr->GetWeapon( i );
			if ( !pWpn )
				continue;
			const char *cls = pWpn->GetClassname();
			const char *wpnName = pWpn->GetName();
			if ( ( !cls || !cls[0] ) && ( !wpnName || !wpnName[0] ) )
				continue;

			bool bIsLuaSwep = ( wpnName && wpnName[0] && ( !cls || Q_stricmp( cls, wpnName ) != 0 ) );
			WheelItem_t item;
			if ( bIsLuaSwep )
			{
				const char *printName = pWpn->GetPrintName();
				const char *disp = ( printName && printName[0] ) ? printName : wpnName;
				if ( Q_strnicmp( disp, "weapon_", 7 ) == 0 )
					disp += 7;
				V_UTF8ToUnicode( disp, item.wszLabel, sizeof( item.wszLabel ) );
				V_UTF8ToUnicode( wpnName, item.wszSub, sizeof( item.wszSub ) );
				Q_snprintf( item.szCmd, sizeof( item.szCmd ), "gmod_give_swep %s", wpnName );
			}
			else
			{
				const wchar_t *friendly = GetFriendlyWeaponName( cls );
				if ( friendly )
				{
					V_wcsncpy( item.wszLabel, friendly, sizeof( item.wszLabel ) );
				}
				else
				{
					const char *shortName = ( Q_strnicmp( cls, "weapon_", 7 ) == 0 ) ? ( cls + 7 ) : cls;
					V_UTF8ToUnicode( shortName, item.wszLabel, sizeof( item.wszLabel ) );
				}
				V_UTF8ToUnicode( cls, item.wszSub, sizeof( item.wszSub ) );
				Q_snprintf( item.szCmd, sizeof( item.szCmd ), "use %s", cls );
			}
			item.bActive = ( pWpn == pActive );
			m_Items.AddToTail( item );
		}
	}

	// Fallback quick-equip sandbox weapons if player has none yet
	if ( m_Items.Count() == 0 )
	{
		WheelItem_t phys;
		V_wcsncpy( phys.wszLabel, L"物理枪", sizeof( phys.wszLabel ) );
		V_wcsncpy( phys.wszSub, L"获取并装备物理枪", sizeof( phys.wszSub ) );
		Q_strncpy( phys.szCmd, "sv_cheats 1; give weapon_physgun; use weapon_physgun", sizeof( phys.szCmd ) );
		phys.bActive = false;
		m_Items.AddToTail( phys );

		WheelItem_t tool;
		V_wcsncpy( tool.wszLabel, L"工具枪", sizeof( tool.wszLabel ) );
		V_wcsncpy( tool.wszSub, L"获取并装备工具枪", sizeof( tool.wszSub ) );
		Q_strncpy( tool.szCmd, "sv_cheats 1; give weapon_toolgun; use weapon_toolgun", sizeof( tool.szCmd ) );
		tool.bActive = false;
		m_Items.AddToTail( tool );
	}
}

void CQuickWheel::OpenWheel( WheelMode_t mode, bool bHoldMode )
{
	m_eMode = mode;
	m_bHoldMode = bHoldMode;
	RebuildItems();

	int sw = ScreenWidth();
	int sh = ScreenHeight();
	SetBounds( 0, 0, sw, sh );
	SetVisible( true );
	MakePopup( false );
	MoveToFront();
	RequestFocus();
	vgui::surface()->SetCursor( vgui::dc_arrow );

	if ( gmod_wheel_slowmo.GetBool() && gpGlobals && gpGlobals->maxClients <= 1 && !m_bSlowMoApplied )
	{
		engine->ClientCmd_Unrestricted( "sv_cheats 1; host_timescale 0.35\n" );
		m_bSlowMoApplied = true;
	}
}

void CQuickWheel::CloseWheel( bool bActivateHovered )
{
	if ( bActivateHovered && m_nHoveredIdx >= 0 && m_nHoveredIdx < m_Items.Count() )
	{
		ExecuteItem( m_nHoveredIdx );
	}

	if ( m_bSlowMoApplied )
	{
		engine->ClientCmd_Unrestricted( "host_timescale 1.0\n" );
		m_bSlowMoApplied = false;
	}

	SetVisible( false );
	vgui::surface()->SetCursor( vgui::dc_none );
	vgui::input()->SetMouseCapture( NULL );
}

void CQuickWheel::ExecuteItem( int index )
{
	if ( index < 0 || index >= m_Items.Count() )
		return;
	char cmd[200];
	Q_snprintf( cmd, sizeof( cmd ), "sv_cheats 1; %s\n", m_Items[index].szCmd );
	engine->ClientCmd_Unrestricted( cmd );
}

int CQuickWheel::HitTestSector( int mx, int my, bool &bInHub, bool &bInHubLower, bool &bOutside )
{
	bInHub = false;
	bInHubLower = false;
	bOutside = false;

	int w = GetWide();
	int h = GetTall();
	float cx = w * 0.5f;
	float cy = h * 0.5f;
	float outerR = MIN( w, h ) * 0.40f;
	float innerR = outerR * 0.36f;

	float dx = (float)mx - cx;
	float dy = (float)my - cy;
	float dist = sqrtf( dx * dx + dy * dy );

	if ( dist < innerR )
	{
		bInHub = true;
		bInHubLower = ( dy > innerR * 0.15f );
		return -1;
	}
	if ( dist > outerR * 1.18f || m_Items.Count() <= 0 )
	{
		bOutside = true;
		return -1;
	}

	// Angle measured clockwise starting from top (-PI/2)
	float ang = atan2f( dy, dx ) + (float)M_PI * 0.5f;
	if ( ang < 0.0f )
		ang += 2.0f * (float)M_PI;

	float sectorSpan = ( 2.0f * (float)M_PI ) / (float)m_Items.Count();
	int idx = (int)( ang / sectorSpan );
	return clamp( idx, 0, m_Items.Count() - 1 );
}

void CQuickWheel::OnCursorMoved( int x, int y )
{
	bool bHub = false, bLower = false, bOut = false;
	m_nHoveredIdx = HitTestSector( x, y, bHub, bLower, bOut );
	m_bHubHovered = bHub;
}

void CQuickWheel::OnMousePressed( vgui::MouseCode code )
{
	if ( code == MOUSE_RIGHT )
	{
		// Right-click flips Tool <-> Weapon mode
		m_eMode = ( m_eMode == WHEEL_TOOLS ) ? WHEEL_WEAPONS : WHEEL_TOOLS;
		RebuildItems();
		return;
	}
	if ( code != MOUSE_LEFT )
		return;

	int mx = 0, my = 0;
	vgui::input()->GetCursorPos( mx, my );
	ScreenToLocal( mx, my );

	bool bHub = false, bLower = false, bOut = false;
	int idx = HitTestSector( mx, my, bHub, bLower, bOut );

	if ( bHub )
	{
		if ( m_eMode == WHEEL_TOOLS && bLower )
		{
			m_nToolPage = 1 - m_nToolPage;
		}
		else
		{
			m_eMode = ( m_eMode == WHEEL_TOOLS ) ? WHEEL_WEAPONS : WHEEL_TOOLS;
		}
		RebuildItems();
		return;
	}

	if ( idx >= 0 )
	{
		ExecuteItem( idx );
		CloseWheel( false );
		return;
	}

	if ( bOut )
	{
		CloseWheel( false );
	}
}

void CQuickWheel::OnMouseReleased( vgui::MouseCode code )
{
	if ( m_bHoldMode && code == MOUSE_LEFT )
	{
		CloseWheel( true );
	}
}

void CQuickWheel::OnKeyCodePressed( vgui::KeyCode code )
{
	if ( code == KEY_ESCAPE )
	{
		CloseWheel( false );
		return;
	}
	if ( code == KEY_TAB )
	{
		m_eMode = ( m_eMode == WHEEL_TOOLS ) ? WHEEL_WEAPONS : WHEEL_TOOLS;
		RebuildItems();
		return;
	}
	BaseClass::OnKeyCodePressed( code );
}

void CQuickWheel::DrawAnnulusSector( float cx, float cy, float rInner, float rOuter, float a0, float a1, int r, int g, int b, int a )
{
	EnsureWhiteTexture();
	vgui::surface()->DrawSetTexture( m_nWhiteTexID );
	vgui::surface()->DrawSetColor( r, g, b, a );

	const int steps = 8;
	float da = ( a1 - a0 ) / (float)steps;
	for ( int s = 0; s < steps; ++s )
	{
		float t0 = a0 + da * s;
		float t1 = t0 + da;
		float c0 = cosf( t0 ), s0 = sinf( t0 );
		float c1 = cosf( t1 ), s1 = sinf( t1 );

		vgui::Vertex_t quad[4];
		quad[0].Init( Vector2D( cx + c0 * rInner, cy + s0 * rInner ), Vector2D( 0, 0 ) );
		quad[1].Init( Vector2D( cx + c0 * rOuter, cy + s0 * rOuter ), Vector2D( 1, 0 ) );
		quad[2].Init( Vector2D( cx + c1 * rOuter, cy + s1 * rOuter ), Vector2D( 1, 1 ) );
		quad[3].Init( Vector2D( cx + c1 * rInner, cy + s1 * rInner ), Vector2D( 0, 1 ) );
		vgui::surface()->DrawTexturedPolygon( 4, quad );
	}
}

void CQuickWheel::DrawFilledCircle( float cx, float cy, float radius, int r, int g, int b, int a )
{
	EnsureWhiteTexture();
	vgui::surface()->DrawSetTexture( m_nWhiteTexID );
	vgui::surface()->DrawSetColor( r, g, b, a );

	const int segs = 32;
	vgui::Vertex_t verts[segs];
	for ( int i = 0; i < segs; ++i )
	{
		float ang = ( 2.0f * (float)M_PI * (float)i ) / (float)segs;
		verts[i].Init( Vector2D( cx + cosf( ang ) * radius, cy + sinf( ang ) * radius ), Vector2D( 0.5f, 0.5f ) );
	}
	vgui::surface()->DrawTexturedPolygon( segs, verts );
}

void CQuickWheel::Paint( void )
{
	int w = GetWide();
	int h = GetTall();
	if ( w <= 0 || h <= 0 )
		return;

	// Subtle full-screen dark vignette backdrop
	vgui::surface()->DrawSetColor( 8, 12, 18, 110 );
	vgui::surface()->DrawFilledRect( 0, 0, w, h );

	float cx = w * 0.5f;
	float cy = h * 0.5f;
	float outerR = MIN( w, h ) * 0.40f;
	float innerR = outerR * 0.36f;

	int count = m_Items.Count();
	if ( count <= 0 )
		return;

	vgui::HScheme hScheme = vgui::scheme()->GetDefaultScheme();
	vgui::HFont hFont = vgui::scheme()->GetIScheme( hScheme )->GetFont( "Default", true );
	vgui::HFont hSmallFont = vgui::scheme()->GetIScheme( hScheme )->GetFont( "DefaultSmall", true );
	if ( !hSmallFont ) hSmallFont = hFont;

	float sectorSpan = ( 2.0f * (float)M_PI ) / (float)count;
	float gapAng = 0.028f;

	for ( int i = 0; i < count; ++i )
	{
		float a0 = -(float)M_PI * 0.5f + sectorSpan * i + gapAng * 0.5f;
		float a1 = -(float)M_PI * 0.5f + sectorSpan * ( i + 1 ) - gapAng * 0.5f;

		bool bHover = ( i == m_nHoveredIdx );
		bool bActive = m_Items[i].bActive;

		if ( bHover )
		{
			DrawAnnulusSector( cx, cy, innerR + 3.0f, outerR + 8.0f, a0, a1, 35, 165, 235, 230 );
			DrawAnnulusSector( cx, cy, outerR + 4.0f, outerR + 9.0f, a0, a1, 130, 230, 255, 255 );
		}
		else if ( bActive )
		{
			DrawAnnulusSector( cx, cy, innerR + 3.0f, outerR, a0, a1, 30, 95, 145, 215 );
			DrawAnnulusSector( cx, cy, outerR - 4.0f, outerR, a0, a1, 90, 200, 255, 240 );
		}
		else
		{
			DrawAnnulusSector( cx, cy, innerR + 3.0f, outerR, a0, a1, 20, 26, 36, 205 );
		}

		// Centered wedge label
		float midA = ( a0 + a1 ) * 0.5f;
		float labelR = ( innerR + outerR ) * 0.52f;
		float lx = cx + cosf( midA ) * labelR;
		float ly = cy + sinf( midA ) * labelR;

		if ( hFont )
		{
			int tw = 0, th = 0;
			vgui::surface()->GetTextSize( hFont, m_Items[i].wszLabel, tw, th );
			vgui::surface()->DrawSetTextFont( hFont );
			vgui::surface()->DrawSetTextColor( bHover ? Color( 255, 255, 255, 255 ) : Color( 220, 232, 245, 245 ) );
			vgui::surface()->DrawSetTextPos( (int)( lx - tw * 0.5f ), (int)( ly - th * 0.5f ) );
			vgui::surface()->DrawPrintText( m_Items[i].wszLabel, wcslen( m_Items[i].wszLabel ) );
		}
	}

	// Center Hub circle (displays hovered item + click to switch Weapons/Tools or Page)
	DrawFilledCircle( cx, cy, innerR - 2.0f, m_bHubHovered ? 32 : 16, m_bHubHovered ? 50 : 22, m_bHubHovered ? 68 : 32, 235 );

	if ( hFont )
	{
		const wchar_t *pwszHubTitle = ( m_nHoveredIdx >= 0 && m_nHoveredIdx < count )
			? m_Items[m_nHoveredIdx].wszLabel
			: ( ( m_eMode == WHEEL_TOOLS ) ? L"工具圆盘" : L"武器圆盘" );

		int tw = 0, th = 0;
		vgui::surface()->GetTextSize( hFont, pwszHubTitle, tw, th );
		vgui::surface()->DrawSetTextFont( hFont );
		vgui::surface()->DrawSetTextColor( 110, 220, 255, 255 );
		vgui::surface()->DrawSetTextPos( (int)( cx - tw * 0.5f ), (int)( cy - th - 4 ) );
		vgui::surface()->DrawPrintText( pwszHubTitle, wcslen( pwszHubTitle ) );

		const wchar_t *pwszHint1 = ( m_eMode == WHEEL_TOOLS ) ? L"点上半: 切武器" : L"点中心: 切工具";
		const wchar_t *pwszHint2 = ( m_eMode == WHEEL_TOOLS )
			? ( m_nToolPage == 0 ? L"点下半: 第2页" : L"点下半: 第1页" )
			: L"点外部: 关闭";

		int h1w = 0, h1h = 0, h2w = 0, h2h = 0;
		vgui::surface()->GetTextSize( hSmallFont, pwszHint1, h1w, h1h );
		vgui::surface()->GetTextSize( hSmallFont, pwszHint2, h2w, h2h );
		vgui::surface()->DrawSetTextFont( hSmallFont );
		vgui::surface()->DrawSetTextColor( 200, 212, 225, 230 );
		vgui::surface()->DrawSetTextPos( (int)( cx - h1w * 0.5f ), (int)( cy + 2 ) );
		vgui::surface()->DrawPrintText( pwszHint1, wcslen( pwszHint1 ) );
		vgui::surface()->DrawSetTextColor( 145, 200, 235, 225 );
		vgui::surface()->DrawSetTextPos( (int)( cx - h2w * 0.5f ), (int)( cy + h1h + 5 ) );
		vgui::surface()->DrawPrintText( pwszHint2, wcslen( pwszHint2 ) );
	}
}

//-----------------------------------------------------------------------------
// Console Commands
//-----------------------------------------------------------------------------
static CQuickWheel::WheelMode_t AutoDetectWheelMode()
{
	C_BasePlayer *pPlr = C_BasePlayer::GetLocalPlayer();
	C_BaseCombatWeapon *pWpn = pPlr ? pPlr->GetActiveWeapon() : NULL;
	if ( pWpn && FClassnameIs( pWpn, "weapon_toolgun" ) )
		return CQuickWheel::WHEEL_TOOLS;
	return CQuickWheel::WHEEL_WEAPONS;
}

static void CC_GMod_QuickWheel( void )
{
	if ( !g_pQuickWheel )
		return;
	if ( g_pQuickWheel->IsVisible() )
		g_pQuickWheel->CloseWheel( false );
	else
		g_pQuickWheel->OpenWheel( AutoDetectWheelMode(), false );
}

static void CC_GMod_WheelTools( void )
{
	if ( !g_pQuickWheel )
		return;
	if ( g_pQuickWheel->IsVisible() )
		g_pQuickWheel->CloseWheel( false );
	else
		g_pQuickWheel->OpenWheel( CQuickWheel::WHEEL_TOOLS, false );
}

static void CC_GMod_WheelWeapons( void )
{
	if ( !g_pQuickWheel )
		return;
	if ( g_pQuickWheel->IsVisible() )
		g_pQuickWheel->CloseWheel( false );
	else
		g_pQuickWheel->OpenWheel( CQuickWheel::WHEEL_WEAPONS, false );
}

static void CC_PlusQuickWheel( void )
{
	if ( g_pQuickWheel && !g_pQuickWheel->IsVisible() )
		g_pQuickWheel->OpenWheel( AutoDetectWheelMode(), true );
}

static void CC_MinusQuickWheel( void )
{
	if ( g_pQuickWheel && g_pQuickWheel->IsVisible() )
		g_pQuickWheel->CloseWheel( true );
}

static ConCommand gmod_quickwheel( "gmod_quickwheel", CC_GMod_QuickWheel, "Toggle the modern radial Weapon / Tool Quick Wheel." );
static ConCommand gmod_wheel_toggle( "gmod_wheel_toggle", CC_GMod_QuickWheel, "Toggle the modern radial Weapon / Tool Quick Wheel." );
static ConCommand gmod_wheel_tools( "gmod_wheel_tools", CC_GMod_WheelTools, "Open the radial Tool Gun Quick Wheel." );
static ConCommand gmod_wheel_weapons( "gmod_wheel_weapons", CC_GMod_WheelWeapons, "Open the radial Weapon Quick Wheel." );
static ConCommand plus_quickwheel( "+quickwheel", CC_PlusQuickWheel, "Hold to open the radial Quick Wheel; release to select." );
static ConCommand minus_quickwheel( "-quickwheel", CC_MinusQuickWheel, "Release to confirm selection and close Quick Wheel." );

void VGUI_CreateQuickWheel( vgui::VPANEL parent )
{
	g_pQuickWheel = new CQuickWheel( parent );
}
