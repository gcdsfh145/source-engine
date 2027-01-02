//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: Game DLL integration for the client/server Lua plugin managers.
//
//=============================================================================

#include "cbase.h"
#include "igamesystem.h"
#include "lua/lua_plugin_manager.h"
#include "lua_plugin_system.h"
#include "lua_seng_compat.h"
#include "gmod_compat_lua.h"
#include "gmod_compat_lua_ext.h"
#include "filesystem.h"
#include "tier1/convar.h"
#include "usermessages.h"
#include "gamemovement.h"
#include "basecombatweapon_shared.h"
#include "ammodef.h"
#include "in_buttons.h"

#ifndef CLIENT_DLL
#include "enginecallback.h"
#include "ai_basenpc.h"
#include "recipientfilter.h"
#include "util_shared.h"
#include "util.h"
#include "takedamageinfo.h"
#include "variant_t.h"
#include "props.h"
#include "physics.h"
#include "sandbox_tools.h"
#include "te_effect_dispatch.h"
#include "explode.h"
#endif

extern "C"
{
#include "lua.h"
#include "lauxlib.h"
}

#ifdef CLIENT_DLL
#include "cdll_int.h"
#include "c_ai_basenpc.h"
#include "lua_hud.h"
#include "vgui/ISurface.h"
#include "vgui/IInput.h"
#include "vgui/IScheme.h"
#include "vgui_controls/Controls.h"
#include "ienginevgui.h"
#include <string>
#include <unordered_map>
extern IVEngineClient *engine;
#else
#include "eiface.h"
extern IVEngineServer *engine;
#endif

extern IFileSystem *g_pFullFileSystem;

static void InstallLuaGameBindings( lua_State *state, void *context );
static lua_State *s_pActiveGameLuaState = NULL;
static void LuaPushEntity( lua_State *state, int index );

#ifdef CLIENT_DLL
static CLuaPluginManager *s_LuaClientManager = NULL;

static void LuaNetworkMessageHook( bf_read &message )
{
	char name[128];
	char payload[4096];
	message.ReadString( name, sizeof( name ) );
	message.ReadString( payload, sizeof( payload ) );
	if ( s_LuaClientManager )
		s_LuaClientManager->NetworkMessage( name, payload );
}
#else
static CLuaPluginManager *s_LuaServerManager = NULL;
#endif

static CLuaPluginManager *LuaGamePluginManager()
{
#ifdef CLIENT_DLL
	return s_LuaClientManager;
#else
	return s_LuaServerManager;
#endif
}

void LuaPluginSetupMove( CBasePlayer *player, CMoveData *move )
{
	CLuaPluginManager *manager = LuaGamePluginManager();
	if ( !manager || !player || !move )
		return;
	manager->SetupMove( player->entindex(), move->m_nButtons, move->m_flForwardMove,
		move->m_flSideMove, move->m_flUpMove );
}

#ifdef CLIENT_DLL
#define CLuaWeaponEntity C_LuaWeaponEntity
#endif
enum LuaWeaponCategory_t
{
	LUA_WPN_RANGED    = 0,
	LUA_WPN_MELEE     = 1,
	LUA_WPN_THROWABLE = 2,
	LUA_WPN_LAUNCHER  = 3,
};

static int ResolveGModAmmoType( const char *ammoName, int category = LUA_WPN_RANGED )
{
	if ( category == LUA_WPN_MELEE )
		return -1;
	if ( !ammoName || !ammoName[0] || !Q_stricmp( ammoName, "none" ) || !Q_stricmp( ammoName, "nil" ) )
		return -1;
	int idx = GetAmmoDef()->Index( ammoName );
	if ( idx >= 0 )
		return idx;
	if ( category == LUA_WPN_THROWABLE || Q_stristr( ammoName, "molotov" ) || Q_stristr( ammoName, "cocktail" ) ||
	     Q_stristr( ammoName, "hopwire" ) || Q_stristr( ammoName, "grenade" ) || Q_stristr( ammoName, "frag" ) ||
	     Q_stristr( ammoName, "slam" ) )
	{
		int g = GetAmmoDef()->Index( "Grenade" );
		return g >= 0 ? g : GetAmmoDef()->Index( "RPG_Round" );
	}
	if ( category == LUA_WPN_LAUNCHER || Q_stristr( ammoName, "rpg" ) || Q_stristr( ammoName, "rocket" ) ||
	     Q_stristr( ammoName, "missile" ) || Q_stristr( ammoName, "sticky" ) || Q_stristr( ammoName, "flare" ) )
		return GetAmmoDef()->Index( "RPG_Round" );
	if ( Q_stristr( ammoName, "shotgun" ) || Q_stristr( ammoName, "buck" ) )
		return GetAmmoDef()->Index( "Buckshot" );
	if ( Q_stristr( ammoName, "357" ) || Q_stristr( ammoName, "sniper" ) || Q_stristr( ammoName, "magnum" ) )
		return GetAmmoDef()->Index( "357" );
	if ( Q_stristr( ammoName, "pistol" ) || Q_stristr( ammoName, "alyx" ) || Q_stristr( ammoName, "9mm" ) )
		return GetAmmoDef()->Index( "Pistol" );
	if ( Q_stristr( ammoName, "smg" ) )
		return GetAmmoDef()->Index( "SMG1" );
	if ( Q_stristr( ammoName, "xbow" ) || Q_stristr( ammoName, "bolt" ) || Q_stristr( ammoName, "crossbow" ) )
		return GetAmmoDef()->Index( "XBowBolt" );
	int ar2 = GetAmmoDef()->Index( "AR2" );
	return ar2 >= 0 ? ar2 : 1;
}

class CLuaWeaponEntity : public CBaseCombatWeapon
{
public:
	DECLARE_CLASS( CLuaWeaponEntity, CBaseCombatWeapon );
	DECLARE_NETWORKCLASS();
#ifndef CLIENT_DLL
	DECLARE_DATADESC();
#endif

	CLuaWeaponEntity()
	{
		m_iLuaSlot = 2;
		m_iLuaSlotPos = 1;
		m_iLuaCategory = LUA_WPN_RANGED;
		m_iLuaMaxClip1 = -1;
		m_iLuaMaxClip2 = -1;
		m_iLuaDefaultClip1 = -1;
		m_bLuaDrawAmmo = true;
		m_bLuaPrimaryAuto = true;
		m_bLuaSecondaryAuto = false;
		m_bLuaAutoSwitchTo = false;
		m_bLuaAutoSwitchFrom = true;
		m_iLuaWeight = 5;
		m_flLuaViewModelFOV = 54.0f;
	}

	const char *GetLuaDefinition() const
	{
		return m_luaDefinition.Get();
	}

	int GetLuaWeaponCategory() const { return m_iLuaCategory.Get(); }
	bool IsLuaMeleeWeapon() const { return m_iLuaCategory.Get() == LUA_WPN_MELEE; }
	bool LuaDrawAmmo() const { return m_bLuaDrawAmmo.Get() && !IsLuaMeleeWeapon(); }

	virtual char const *GetName( void ) const
	{
		if ( m_luaDefinition.Get()[0] )
			return m_luaDefinition.Get();
		return BaseClass::GetName();
	}

	virtual const char *GetViewModel( int viewmodelindex = 0 ) const
	{
		(void)viewmodelindex;
		if ( m_szViewModel.Get()[0] )
			return m_szViewModel.Get();
		return "models/weapons/v_irifle.mdl";
	}

	virtual const char *GetWorldModel( void ) const
	{
		if ( m_szWorldModel.Get()[0] )
			return m_szWorldModel.Get();
		return "models/weapons/w_irifle.mdl";
	}

	virtual char const *GetPrintName( void ) const
	{
		if ( m_szPrintName.Get()[0] )
			return m_szPrintName.Get();
		if ( m_luaDefinition.Get()[0] )
			return m_luaDefinition.Get();
		return "GMod SWEP";
	}

	virtual int GetSlot( void ) const
	{
		return clamp( m_iLuaSlot.Get(), 0, MAX_WEAPON_SLOTS - 1 );
	}

	virtual int GetPosition( void ) const
	{
		return clamp( m_iLuaSlotPos.Get(), 0, MAX_WEAPON_POSITIONS - 1 );
	}

	virtual int GetWeight( void ) const
	{
		return m_iLuaWeight.Get();
	}

	virtual bool AllowsAutoSwitchTo( void ) const
	{
		return m_bLuaAutoSwitchTo.Get();
	}

	virtual bool AllowsAutoSwitchFrom( void ) const
	{
		return m_bLuaAutoSwitchFrom.Get();
	}

	virtual bool UsesClipsForAmmo1( void ) const
	{
		if ( IsLuaMeleeWeapon() )
			return false;
		return GetMaxClip1() > 0;
	}

	virtual bool UsesClipsForAmmo2( void ) const
	{
		if ( IsLuaMeleeWeapon() )
			return false;
		return GetMaxClip2() > 0;
	}

	virtual bool HasAnyAmmo( void )
	{
		// Melee, throwables, and GMod SWEPs always stay selectable (GMod parity)
		return true;
	}

	virtual bool HasPrimaryAmmo( void )
	{
		if ( IsLuaMeleeWeapon() || m_iPrimaryAmmoType < 0 )
			return true;
		CBaseCombatCharacter *pOwner = GetOwner();
		if ( UsesClipsForAmmo1() )
			return ( m_iClip1 > 0 ) || ( pOwner && pOwner->GetAmmoCount( m_iPrimaryAmmoType ) > 0 );
		return pOwner ? ( pOwner->GetAmmoCount( m_iPrimaryAmmoType ) > 0 ) : true;
	}

	virtual int GetMaxClip1() const
	{
		if ( IsLuaMeleeWeapon() )
			return WEAPON_NOCLIP;
		int c = m_iLuaMaxClip1.Get();
		return c > 0 ? c : WEAPON_NOCLIP;
	}

	virtual int GetMaxClip2() const
	{
		if ( IsLuaMeleeWeapon() )
			return WEAPON_NOCLIP;
		int c = m_iLuaMaxClip2.Get();
		return c > 0 ? c : WEAPON_NOCLIP;
	}

	virtual int GetDefaultClip1() const
	{
		if ( IsLuaMeleeWeapon() )
			return WEAPON_NOCLIP;
		int c = m_iLuaDefaultClip1.Get();
		if ( c > 0 )
			return c;
		return GetMaxClip1();
	}

	// GMod / hl2box parity: never let CBaseCombatWeapon::WeaponIdle() stomp Lua viewmodel animations
	virtual void WeaponIdle( void ) {}

#ifndef CLIENT_DLL
	void SetLuaDefinition( const char *name )
	{
		const char *safe = name ? name : "";
		Q_strncpy( m_luaDefinition.GetForModify(), safe, 128 );
		// Assign deterministic unique SubType so Weapon_OwnsThisType never conflates two SWEPs
		unsigned int h = 2166136261u;
		for ( const unsigned char *p = (const unsigned char *)safe; *p; ++p )
		{
			h ^= *p;
			h *= 16777619u;
		}
		SetSubType( (int)( h & 0x7FFEu ) + 1 );
	}

	// Parse client-guarded SWEP.Slot / SWEP.SlotPos / SWEP.PrintName directly from the addon's
	// Lua file so server respects the addon author's exact 1..9 weapon bar assignment.
	static void ReadAddonSwepMetadata( const char *def, int &outSlot, int &outSlotPos, char *outPrintName, int printNameSize )
	{
		outSlot = -1;
		outSlotPos = -1;
		if ( outPrintName && printNameSize > 0 )
			outPrintName[0] = '\0';
		if ( !def || !def[0] || !g_pFullFileSystem )
			return;

		const char *candidates[3];
		char p0[256], p1[256], p2[256];
		Q_snprintf( p0, sizeof( p0 ), "lua/weapons/%s/cl_init.lua", def );
		Q_snprintf( p1, sizeof( p1 ), "lua/weapons/%s/shared.lua", def );
		Q_snprintf( p2, sizeof( p2 ), "lua/weapons/%s.lua", def );
		candidates[0] = p0; candidates[1] = p1; candidates[2] = p2;

		for ( int c = 0; c < 3; ++c )
		{
			CUtlBuffer buf;
			if ( !g_pFullFileSystem->ReadFile( candidates[c], "GAME", buf ) || buf.TellPut() <= 0 )
				continue;
			buf.PutChar( '\0' );
			const char *text = (const char *)buf.Base();

			auto parseIntField = [&]( const char *key ) -> int {
				const char *p = text;
				size_t klen = strlen( key );
				while ( ( p = strstr( p, key ) ) != NULL )
				{
					const char *q = p + klen;
					if ( isalnum( (unsigned char)*q ) || *q == '_' ) { p = q; continue; }
					while ( *q == ' ' || *q == '\t' ) ++q;
					if ( *q == '=' )
					{
						++q;
						while ( *q == ' ' || *q == '\t' ) ++q;
						if ( isdigit( (unsigned char)*q ) )
							return atoi( q );
					}
					p = q;
				}
				return -1;
			};

			if ( outSlot < 0 )
				outSlot = parseIntField( "SWEP.Slot" );
			if ( outSlotPos < 0 )
				outSlotPos = parseIntField( "SWEP.SlotPos" );
			if ( outPrintName && printNameSize > 0 && !outPrintName[0] )
			{
				const char *p = strstr( text, "SWEP.PrintName" );
				if ( p )
				{
					p += 14;
					while ( *p == ' ' || *p == '\t' || *p == '=' ) ++p;
					if ( *p == '"' || *p == '\'' )
					{
						char q = *p++;
						int n = 0;
						while ( *p && *p != q && *p != '\n' && n < printNameSize - 1 )
							outPrintName[n++] = *p++;
						outPrintName[n] = '\0';
					}
				}
			}
		}
	}

	void AssignUniqueSlotForPlayer( CBasePlayer *pPlayer )
	{
		const char *def = m_luaDefinition.Get();
		CLuaPluginManager *manager = LuaGamePluginManager();
		int fileSlot = -1, filePos = -1;
		char filePrint[128] = "";
		ReadAddonSwepMetadata( def, fileSlot, filePos, filePrint, sizeof( filePrint ) );
		if ( filePrint[0] )
			Q_strncpy( m_szPrintName.GetForModify(), filePrint, 128 );

		int preferredSlot = fileSlot;
		if ( preferredSlot < 0 && manager )
			preferredSlot = manager->GetCustomDefinitionInt( "weapon", def, "slot", -1 );
		if ( preferredSlot < 0 || preferredSlot >= MAX_WEAPON_SLOTS )
		{
			if ( m_iLuaCategory.Get() == LUA_WPN_MELEE || Q_stristr( def, "iceaxe" ) || Q_stristr( def, "crowbar" ) || Q_stristr( def, "melee" ) || Q_stristr( def, "stun" ) || Q_strnicmp( def, "df_", 3 ) == 0 )
				preferredSlot = 0;
			else if ( m_iLuaCategory.Get() == LUA_WPN_THROWABLE || m_iLuaCategory.Get() == LUA_WPN_LAUNCHER )
				preferredSlot = 4;
			else if ( Q_stristr( def, "pistol" ) || Q_stristr( def, "alyx" ) || Q_stristr( def, "flare" ) || Q_stristr( def, "357" ) )
				preferredSlot = 1;
			else if ( Q_stristr( def, "shotgun" ) || Q_stristr( def, "annabelle" ) )
				preferredSlot = 3;
			else if ( Q_stristr( def, "sniper" ) || Q_stristr( def, "rpg" ) || Q_stristr( def, "launcher" ) ||
			          Q_stristr( def, "sticky" ) || Q_stristr( def, "hopwire" ) || Q_stristr( def, "cocktail" ) )
				preferredSlot = 4;
			else if ( Q_stristr( def, "flame" ) || Q_stristr( def, "immolator" ) || Q_stristr( def, "tau" ) ||
			          Q_stristr( def, "guard" ) || Q_stristr( def, "bino" ) || Q_stristr( def, "radio" ) || Q_stristr( def, "manhack" ) )
				preferredSlot = 5;
			else
				preferredSlot = 2;
		}
		preferredSlot = clamp( preferredSlot, 0, MAX_WEAPON_SLOTS - 1 );
		int preferredPos = ( filePos >= 0 && filePos < MAX_WEAPON_POSITIONS ) ? filePos : 0;

		bool used[ MAX_WEAPON_SLOTS ][ MAX_WEAPON_POSITIONS ];
		memset( used, 0, sizeof( used ) );
		if ( pPlayer )
		{
			for ( int i = 0; i < MAX_WEAPONS; ++i )
			{
				CBaseCombatWeapon *w = pPlayer->GetWeapon( i );
				if ( !w || w == this )
					continue;
				int s = w->GetSlot();
				int p = w->GetPosition();
				if ( s >= 0 && s < MAX_WEAPON_SLOTS && p >= 0 && p < MAX_WEAPON_POSITIONS )
					used[s][p] = true;
			}
		}

		// Try the addon's exact (Slot, SlotPos) first, then next free position in that exact slot
		for ( int offset = 0; offset < MAX_WEAPON_SLOTS; ++offset )
		{
			int s = ( preferredSlot + offset ) % MAX_WEAPON_SLOTS;
			int startPos = ( offset == 0 ) ? preferredPos : 0;
			for ( int k = 0; k < MAX_WEAPON_POSITIONS; ++k )
			{
				int pos = ( startPos + k ) % MAX_WEAPON_POSITIONS;
				if ( !used[s][pos] )
				{
					m_iLuaSlot = s;
					m_iLuaSlotPos = pos;
					return;
				}
			}
		}
		m_iLuaSlot = preferredSlot;
		m_iLuaSlotPos = preferredPos;
	}

	void ResolveModelsFromDefinition()
	{
		CLuaPluginManager *manager = LuaGamePluginManager();
		char vm[256] = "models/weapons/v_irifle.mdl";
		char wm[256] = "models/weapons/w_irifle.mdl";
		char pn[128] = "";
		if ( manager )
		{
			char tmp[256];
			if ( manager->GetCustomDefinitionString( "weapon", m_luaDefinition, "view_model", tmp, sizeof( tmp ) ) && tmp[0] )
			{
				if ( !g_pFullFileSystem || g_pFullFileSystem->FileExists( tmp, "GAME" ) )
					Q_strncpy( vm, tmp, sizeof( vm ) );
			}
			bool hasWM = manager->GetCustomDefinitionString( "weapon", m_luaDefinition, "world_model", tmp, sizeof( tmp ) ) && tmp[0];
			if ( !hasWM )
				hasWM = manager->GetCustomDefinitionString( "weapon", m_luaDefinition, "model", tmp, sizeof( tmp ) ) && tmp[0];
			if ( hasWM && ( !g_pFullFileSystem || g_pFullFileSystem->FileExists( tmp, "GAME" ) ) )
				Q_strncpy( wm, tmp, sizeof( wm ) );
			if ( manager->GetCustomDefinitionString( "weapon", m_luaDefinition, "print_name", pn, sizeof( pn ) ) && pn[0] )
				Q_strncpy( m_szPrintName.GetForModify(), pn, 128 );
			else
				Q_strncpy( m_szPrintName.GetForModify(), m_luaDefinition.Get(), 128 );
		}
		Q_strncpy( m_szViewModel.GetForModify(), vm, 256 );
		Q_strncpy( m_szWorldModel.GetForModify(), wm, 256 );
	}

	virtual void Precache()
	{
		ResolveModelsFromDefinition();
		PrecacheModel( GetViewModel(), true );
		PrecacheModel( GetWorldModel(), true );
		BaseClass::Precache();
	}

	// Query full resolved SWEP config from Lua (including SWEP.Base inheritance)
	void ResolveSwepConfig( char *outAmmo1, int ammo1Size, char *outAmmo2, int ammo2Size )
	{
		if ( outAmmo1 && ammo1Size > 0 ) outAmmo1[0] = '\0';
		if ( outAmmo2 && ammo2Size > 0 ) outAmmo2[0] = '\0';
		if ( !s_pActiveGameLuaState || !m_luaDefinition.Get()[0] )
			return;
		lua_State *L = s_pActiveGameLuaState;
		lua_getglobal( L, "__gmod_get_swep_meta" );
		if ( !lua_isfunction( L, -1 ) ) { lua_pop( L, 1 ); return; }
		lua_pushstring( L, m_luaDefinition.Get() );
		if ( lua_pcall( L, 1, 1, 0 ) != 0 || !lua_istable( L, -1 ) )
		{
			lua_pop( L, 1 );
			return;
		}
		auto getInt = [&]( const char *k, int def ) -> int {
			lua_getfield( L, -1, k );
			int v = lua_isnumber( L, -1 ) ? (int)lua_tointeger( L, -1 ) : def;
			lua_pop( L, 1 );
			return v;
		};
		auto getFloat = [&]( const char *k, float def ) -> float {
			lua_getfield( L, -1, k );
			float v = lua_isnumber( L, -1 ) ? (float)lua_tonumber( L, -1 ) : def;
			lua_pop( L, 1 );
			return v;
		};
		auto getStr = [&]( const char *k, char *buf, int sz ) {
			lua_getfield( L, -1, k );
			if ( lua_isstring( L, -1 ) && buf && sz > 0 )
				Q_strncpy( buf, lua_tostring( L, -1 ), sz );
			lua_pop( L, 1 );
		};

		m_iLuaCategory = clamp( getInt( "category", LUA_WPN_RANGED ), 0, 3 );
		m_iLuaMaxClip1 = getInt( "clip_size", -1 );
		m_iLuaMaxClip2 = getInt( "clip2_size", -1 );
		m_iLuaDefaultClip1 = getInt( "default_clip", m_iLuaMaxClip1.Get() );
		m_bLuaDrawAmmo = ( getInt( "draw_ammo", 1 ) != 0 ) && ( m_iLuaCategory.Get() != LUA_WPN_MELEE );
		m_bLuaPrimaryAuto = getInt( "primary_auto", 1 ) != 0;
		m_bLuaSecondaryAuto = getInt( "secondary_auto", 0 ) != 0;
		m_bLuaAutoSwitchTo = getInt( "auto_switch_to", 0 ) != 0;
		m_bLuaAutoSwitchFrom = getInt( "auto_switch_from", 1 ) != 0;
		m_iLuaWeight = getInt( "weight", 5 );
		m_flLuaViewModelFOV = clamp( getFloat( "view_model_fov", 54.0f ), 30.0f, 110.0f );
		getStr( "ammo_type", outAmmo1, ammo1Size );
		getStr( "ammo2_type", outAmmo2, ammo2Size );

		char tmp[256] = "";
		getStr( "view_model", tmp, sizeof( tmp ) );
		if ( tmp[0] && ( !g_pFullFileSystem || g_pFullFileSystem->FileExists( tmp, "GAME" ) ) )
			Q_strncpy( m_szViewModel.GetForModify(), tmp, 256 );
		tmp[0] = '\0';
		getStr( "world_model", tmp, sizeof( tmp ) );
		if ( tmp[0] && ( !g_pFullFileSystem || g_pFullFileSystem->FileExists( tmp, "GAME" ) ) )
			Q_strncpy( m_szWorldModel.GetForModify(), tmp, 256 );
		tmp[0] = '\0';
		getStr( "print_name", tmp, sizeof( tmp ) );
		if ( tmp[0] )
			Q_strncpy( m_szPrintName.GetForModify(), tmp, 128 );
		lua_pop( L, 1 );
	}

	virtual void Spawn()
	{
		ResolveModelsFromDefinition();
		char ammo1[64] = "", ammo2[64] = "";
		ResolveSwepConfig( ammo1, sizeof( ammo1 ), ammo2, sizeof( ammo2 ) );
		BaseClass::Spawn();
		SetModel( GetWorldModel() );
		m_iViewModelIndex = PrecacheModel( GetViewModel(), true );
		m_iWorldModelIndex = PrecacheModel( GetWorldModel(), true );
		CLuaPluginManager *manager = LuaGamePluginManager();
		if ( manager )
		{
			if ( !ammo1[0] )
				manager->GetCustomDefinitionString( "weapon", m_luaDefinition, "ammo_type", ammo1, sizeof( ammo1 ) );
			int cat = m_iLuaCategory.Get();
			m_iPrimaryAmmoType = ( m_bLuaDrawAmmo.Get() || cat != LUA_WPN_MELEE ) ? ResolveGModAmmoType( ammo1, cat ) : -1;
			m_iSecondaryAmmoType = ResolveGModAmmoType( ammo2, cat );
			m_iClip1 = UsesClipsForAmmo1() ? GetMaxClip1() : WEAPON_NOCLIP;
			m_iClip2 = UsesClipsForAmmo2() ? GetMaxClip2() : WEAPON_NOCLIP;
			manager->CallCustomEntityHook( "weapon", m_luaDefinition, "OnSpawn", entindex() );
		}
		SetThink( &CLuaWeaponEntity::LuaThink );
		SetNextThink( gpGlobals->curtime );
	}

	// Complete GMod / CHL2MPScriptedWeapon-parity ItemPostFrame
	virtual void ItemPostFrame( void )
	{
		CBasePlayer *pOwner = ToBasePlayer( GetOwner() );
		if ( !pOwner )
			return;

		CLuaPluginManager *manager = LuaGamePluginManager();
		if ( manager )
		{
			manager->CallCustomEntityHook( "weapon", m_luaDefinition, "Tick", entindex() );
			manager->CallCustomEntityHook( "weapon", m_luaDefinition, "Think", entindex() );
		}

		if ( !GetOwner() )
			return;

		if ( UsesClipsForAmmo1() && m_bInReload && m_flNextPrimaryAttack <= gpGlobals->curtime )
		{
			FinishReload();
			m_bInReload = false;
		}

		// Allow SWEP:ItemPostFrame() to return false to take full button ownership
		if ( manager )
		{
			bool allowEngineButtons = true;
			if ( manager->CallCustomEntityHook( "weapon", m_luaDefinition, "ItemPostFrame", entindex(), -1.0f, -1, &allowEngineButtons ) && !allowEngineButtons )
				return;
		}

		const float flTime = gpGlobals->curtime;
		const int nButtons = pOwner->m_nButtons;
		const int nPressed = pOwner->m_afButtonPressed;

		// Dispatch GMod KeyPress hook for newly pressed attack/use/reload keys (e.g. stickylauncher IN_ATTACK2 detonate)
		if ( ( nPressed & ( IN_ATTACK | IN_ATTACK2 | IN_RELOAD | IN_USE ) ) != 0 && s_pActiveGameLuaState )
		{
			static const int s_Keys[4] = { IN_ATTACK, IN_ATTACK2, IN_RELOAD, IN_USE };
			lua_State *L = s_pActiveGameLuaState;
			for ( int ki = 0; ki < 4; ++ki )
			{
				if ( ( nPressed & s_Keys[ki] ) == 0 ) continue;
				lua_getglobal( L, "hook" );
				if ( lua_istable( L, -1 ) )
				{
					lua_getfield( L, -1, "Run" );
					if ( lua_isfunction( L, -1 ) )
					{
						lua_pushstring( L, "KeyPress" );
						LuaPushEntity( L, pOwner->entindex() );
						lua_pushinteger( L, s_Keys[ki] );
						if ( lua_pcall( L, 3, 0, 0 ) != 0 ) lua_pop( L, 1 );
					}
					else lua_pop( L, 1 );
				}
				lua_pop( L, 1 );
			}
		}

		// GMod parity: Secondary checked independently before Primary, respecting Automatic flag
		const bool bSecondaryWants = ( nButtons & IN_ATTACK2 ) != 0 &&
		                             ( m_bLuaSecondaryAuto.Get() || ( nPressed & IN_ATTACK2 ) != 0 );
		if ( bSecondaryWants && flTime >= m_flNextSecondaryAttack )
		{
			SecondaryAttack();
		}

		const bool bPrimaryWants = ( pOwner->m_nButtons & IN_ATTACK ) != 0 &&
		                           ( m_bLuaPrimaryAuto.Get() || ( pOwner->m_afButtonPressed & IN_ATTACK ) != 0 );
		if ( bPrimaryWants && flTime >= m_flNextPrimaryAttack )
		{
			PrimaryAttack();
		}

		if ( ( pOwner->m_nButtons & IN_RELOAD ) != 0 && !m_bInReload && flTime >= m_flNextPrimaryAttack )
		{
			Reload();
		}
	}

	virtual void PrimaryAttack()
	{
		CLuaPluginManager *manager = LuaGamePluginManager();
		if ( manager && manager->CallCustomEntityHook( "weapon", m_luaDefinition,
			"PrimaryAttack", entindex() ) )
			return;
		if ( !manager )
		{
			BaseClass::PrimaryAttack();
			return;
		}
		int damage = manager->GetCustomDefinitionInt( "weapon", m_luaDefinition, "damage", 25 );
		if ( damage <= 0 )
			damage = 25;
		CBasePlayer *owner = ToBasePlayer( GetOwner() );
		if ( !owner || !owner->IsAlive() )
			return;

		// Fallback Melee attack (real hull trace + slash damage, never shoots bullets)
		if ( IsLuaMeleeWeapon() )
		{
			Vector fwd;
			AngleVectors( owner->EyeAngles(), &fwd );
			Vector start = owner->Weapon_ShootPosition();
			Vector end = start + fwd * 72.0f;
			trace_t tr;
			UTIL_TraceHull( start, end, Vector( -12, -12, -12 ), Vector( 12, 12, 12 ), MASK_SHOT_HULL, owner, COLLISION_GROUP_NONE, &tr );
			if ( tr.DidHit() )
			{
				if ( tr.m_pEnt )
				{
					ClearMultiDamage();
					CTakeDamageInfo info( this, owner, (float)damage, DMG_SLASH );
					CalculateMeleeDamageForce( &info, fwd, tr.endpos );
					tr.m_pEnt->DispatchTraceAttack( info, fwd, &tr );
					ApplyMultiDamage();
				}
				SendWeaponAnim( ACT_VM_HITCENTER );
				EmitSound( "Weapon_Crowbar.Melee_Hit" );
			}
			else
			{
				SendWeaponAnim( ACT_VM_MISSCENTER );
				EmitSound( "Weapon_Crowbar.Single" );
			}
			owner->SetAnimation( PLAYER_ATTACK1 );
			m_flNextPrimaryAttack = gpGlobals->curtime + MAX( 0.25f,
				manager->GetCustomDefinitionFloat( "weapon", m_luaDefinition, "fire_rate", 0.45f ) );
			return;
		}

		int shots = MAX( 1, manager->GetCustomDefinitionInt( "weapon", m_luaDefinition, "shots", 1 ) );
		if ( UsesClipsForAmmo1() )
		{
			if ( m_iClip1 < shots )
			{
				Reload();
				m_flNextPrimaryAttack = gpGlobals->curtime + 0.4f;
				return;
			}
			m_iClip1 -= shots;
		}
		Vector direction;
		AngleVectors( owner->EyeAngles(), &direction );
		float spread = MAX( 0.0f, manager->GetCustomDefinitionFloat( "weapon", m_luaDefinition,
			"spread", 0.02f ) );
		float distance = MAX( 1.0f, manager->GetCustomDefinitionFloat( "weapon", m_luaDefinition,
			"distance", 8192.0f ) );
		owner->FireBullets( shots, owner->Weapon_ShootPosition(), direction,
			Vector( spread, spread, spread ), distance, m_iPrimaryAmmoType >= 0 ? m_iPrimaryAmmoType : ResolveGModAmmoType( "AR2" ), 4,
			entindex(), -1, damage, owner, false, true );
		SendWeaponAnim( ACT_VM_PRIMARYATTACK );
		owner->DoMuzzleFlash();
		owner->SetAnimation( PLAYER_ATTACK1 );
		m_flNextPrimaryAttack = gpGlobals->curtime + MAX( 0.05f,
			manager->GetCustomDefinitionFloat( "weapon", m_luaDefinition, "fire_rate", 0.15f ) );
	}

	virtual void SecondaryAttack()
	{
		CLuaPluginManager *manager = LuaGamePluginManager();
		if ( !manager || !manager->CallCustomEntityHook( "weapon", m_luaDefinition,
			"SecondaryAttack", entindex() ) )
			m_flNextSecondaryAttack = gpGlobals->curtime + 0.25f;
	}

	virtual bool Reload()
	{
		CLuaPluginManager *manager = LuaGamePluginManager();
		bool handled = false;
		if ( manager && manager->CallCustomEntityHook( "weapon", m_luaDefinition,
			"Reload", entindex(), -1.0f, -1, &handled ) && handled )
			return true;
		// Melee and clip-less throwables/launchers never do a fake reload
		if ( IsLuaMeleeWeapon() || !UsesClipsForAmmo1() )
			return false;
		bool ok = DefaultReload( GetMaxClip1(), GetMaxClip2(), ACT_VM_RELOAD );
		if ( !ok && m_iClip1 < GetMaxClip1() )
		{
			CBaseCombatCharacter *pOwner = GetOwner();
			if ( !pOwner || m_iPrimaryAmmoType < 0 || pOwner->GetAmmoCount( m_iPrimaryAmmoType ) > 0 )
			{
				m_iClip1 = GetMaxClip1();
				SendWeaponAnim( ACT_VM_RELOAD );
				m_flNextPrimaryAttack = gpGlobals->curtime + 1.0f;
				return true;
			}
		}
		return ok;
	}

	virtual bool SendWeaponAnim( int iActivity )
	{
		// GMod / hl2box parity: always force-restart the matching sequence on the viewmodel
		// so consecutive semi-auto shots, melee swings, and throws always replay cleanly.
		CBasePlayer *pOwner = ToBasePlayer( GetOwner() );
		if ( pOwner )
		{
			CBaseViewModel *pVM = pOwner->GetViewModel( m_nViewModelIndex );
			if ( pVM )
			{
				int seq = pVM->SelectWeightedSequence( (Activity)iActivity );
				if ( seq >= 0 )
				{
					pVM->SendViewModelMatchingSequence( seq );
					pVM->SetCycle( 0.0f );
					pVM->SetPlaybackRate( 1.0f );
					SetActivity( (Activity)iActivity );
					return true;
				}
			}
		}
		return BaseClass::SendWeaponAnim( iActivity );
	}

	virtual bool Deploy()
	{
		bool ok = DefaultDeploy( (char *)GetViewModel(), (char *)GetWorldModel(), ACT_VM_DRAW, (char *)GetAnimPrefix() );
		CBasePlayer *pOwner = ToBasePlayer( GetOwner() );
		if ( pOwner )
		{
			// hl2box / GMod parity: let SWEP:Deploy() control fire delay instead of DefaultDeploy locking m_flNextAttack
			pOwner->SetNextAttack( gpGlobals->curtime );
			m_flNextPrimaryAttack = gpGlobals->curtime + 0.1f;
			m_flNextSecondaryAttack = gpGlobals->curtime + 0.1f;
		}
		CLuaPluginManager *manager = LuaGamePluginManager();
		bool allow = true;
		if ( manager && manager->CallCustomEntityHook( "weapon", m_luaDefinition,
			"OnDeploy", entindex(), -1.0f, -1, &allow ) && !allow )
			return false;
		return ok;
	}

	virtual bool Holster( CBaseCombatWeapon *switchingTo = NULL )
	{
		CLuaPluginManager *manager = LuaGamePluginManager();
		if ( manager )
			manager->CallCustomEntityHook( "weapon", m_luaDefinition, "OnHolster", entindex() );
		return BaseClass::Holster( switchingTo );
	}

	void LuaThink()
	{
		SetNextThink( gpGlobals->curtime );
		CLuaPluginManager *manager = LuaGamePluginManager();
		if ( manager )
			manager->CallCustomEntityHook( "weapon", m_luaDefinition, "Think", entindex() );
	}

	virtual void OnRestore()
	{
		BaseClass::OnRestore();
		if ( m_luaDefinition.Get()[0] )
		{
			ResolveModelsFromDefinition();
			char ammo1[64] = "", ammo2[64] = "";
			ResolveSwepConfig( ammo1, sizeof( ammo1 ), ammo2, sizeof( ammo2 ) );
			m_iViewModelIndex = PrecacheModel( GetViewModel(), true );
			m_iWorldModelIndex = PrecacheModel( GetWorldModel(), true );
			int cat = m_iLuaCategory.Get();
			if ( m_iPrimaryAmmoType < 0 && ( m_bLuaDrawAmmo.Get() || cat != LUA_WPN_MELEE ) )
				m_iPrimaryAmmoType = ResolveGModAmmoType( ammo1, cat );
			if ( m_iSecondaryAmmoType < 0 && ammo2[0] )
				m_iSecondaryAmmoType = ResolveGModAmmoType( ammo2, cat );
			SetModel( GetWorldModel() );
			CBasePlayer *pOwner = ToBasePlayer( GetOwner() );
			if ( pOwner && pOwner->GetActiveWeapon() == this )
			{
				CBaseViewModel *pVM = pOwner->GetViewModel( m_nViewModelIndex );
				if ( pVM )
					pVM->SetWeaponModel( GetViewModel(), this );
			}
			SetThink( &CLuaWeaponEntity::LuaThink );
			SetNextThink( gpGlobals->curtime );
			CLuaPluginManager *manager = LuaGamePluginManager();
			if ( manager )
				manager->CallCustomEntityHook( "weapon", m_luaDefinition, "OnRestore", entindex() );
		}
	}

	virtual void UpdateOnRemove()
	{
		CLuaPluginManager *manager = LuaGamePluginManager();
		if ( manager )
			manager->CallCustomEntityHook( "weapon", m_luaDefinition, "OnRemove", entindex() );
		BaseClass::UpdateOnRemove();
	}

#else
	virtual void Spawn()
	{
		BaseClass::Spawn();
	}
#endif

	private:
	CNetworkString( m_luaDefinition, 128 );
	CNetworkString( m_szViewModel, 256 );
	CNetworkString( m_szWorldModel, 256 );
	CNetworkString( m_szPrintName, 128 );
	CNetworkVar( int, m_iLuaSlot );
	CNetworkVar( int, m_iLuaSlotPos );
	CNetworkVar( int, m_iLuaCategory );
	CNetworkVar( int, m_iLuaMaxClip1 );
	CNetworkVar( int, m_iLuaMaxClip2 );
	CNetworkVar( int, m_iLuaDefaultClip1 );
	CNetworkVar( bool, m_bLuaDrawAmmo );
	CNetworkVar( bool, m_bLuaPrimaryAuto );
	CNetworkVar( bool, m_bLuaSecondaryAuto );
	CNetworkVar( bool, m_bLuaAutoSwitchTo );
	CNetworkVar( bool, m_bLuaAutoSwitchFrom );
	CNetworkVar( int, m_iLuaWeight );
	CNetworkVar( float, m_flLuaViewModelFOV );
};

IMPLEMENT_NETWORKCLASS_ALIASED( LuaWeaponEntity, DT_LuaWeaponEntity )
BEGIN_NETWORK_TABLE( CLuaWeaponEntity, DT_LuaWeaponEntity )
#ifdef CLIENT_DLL
	RecvPropString( RECVINFO( m_luaDefinition ) ),
	RecvPropString( RECVINFO( m_szViewModel ) ),
	RecvPropString( RECVINFO( m_szWorldModel ) ),
	RecvPropString( RECVINFO( m_szPrintName ) ),
	RecvPropInt( RECVINFO( m_iLuaSlot ) ),
	RecvPropInt( RECVINFO( m_iLuaSlotPos ) ),
	RecvPropInt( RECVINFO( m_iLuaCategory ) ),
	RecvPropInt( RECVINFO( m_iLuaMaxClip1 ) ),
	RecvPropInt( RECVINFO( m_iLuaMaxClip2 ) ),
	RecvPropInt( RECVINFO( m_iLuaDefaultClip1 ) ),
	RecvPropBool( RECVINFO( m_bLuaDrawAmmo ) ),
	RecvPropBool( RECVINFO( m_bLuaPrimaryAuto ) ),
	RecvPropBool( RECVINFO( m_bLuaSecondaryAuto ) ),
	RecvPropBool( RECVINFO( m_bLuaAutoSwitchTo ) ),
	RecvPropBool( RECVINFO( m_bLuaAutoSwitchFrom ) ),
	RecvPropInt( RECVINFO( m_iLuaWeight ) ),
	RecvPropFloat( RECVINFO( m_flLuaViewModelFOV ) ),
#else
	SendPropString( SENDINFO( m_luaDefinition ) ),
	SendPropString( SENDINFO( m_szViewModel ) ),
	SendPropString( SENDINFO( m_szWorldModel ) ),
	SendPropString( SENDINFO( m_szPrintName ) ),
	SendPropInt( SENDINFO( m_iLuaSlot ), 4, SPROP_UNSIGNED ),
	SendPropInt( SENDINFO( m_iLuaSlotPos ), 6, SPROP_UNSIGNED ),
	SendPropInt( SENDINFO( m_iLuaCategory ), 4, SPROP_UNSIGNED ),
	SendPropInt( SENDINFO( m_iLuaMaxClip1 ), 12 ),
	SendPropInt( SENDINFO( m_iLuaMaxClip2 ), 12 ),
	SendPropInt( SENDINFO( m_iLuaDefaultClip1 ), 12 ),
	SendPropBool( SENDINFO( m_bLuaDrawAmmo ) ),
	SendPropBool( SENDINFO( m_bLuaPrimaryAuto ) ),
	SendPropBool( SENDINFO( m_bLuaSecondaryAuto ) ),
	SendPropBool( SENDINFO( m_bLuaAutoSwitchTo ) ),
	SendPropBool( SENDINFO( m_bLuaAutoSwitchFrom ) ),
	SendPropInt( SENDINFO( m_iLuaWeight ), 10 ),
	SendPropFloat( SENDINFO( m_flLuaViewModelFOV ), 0, SPROP_NOSCALE ),
#endif
END_NETWORK_TABLE()
#ifndef CLIENT_DLL
BEGIN_DATADESC( CLuaWeaponEntity )
	DEFINE_AUTO_ARRAY( m_luaDefinition, FIELD_CHARACTER ),
	DEFINE_AUTO_ARRAY( m_szViewModel, FIELD_CHARACTER ),
	DEFINE_AUTO_ARRAY( m_szWorldModel, FIELD_CHARACTER ),
	DEFINE_AUTO_ARRAY( m_szPrintName, FIELD_CHARACTER ),
	DEFINE_FIELD( m_iLuaSlot, FIELD_INTEGER ),
	DEFINE_FIELD( m_iLuaSlotPos, FIELD_INTEGER ),
	DEFINE_FIELD( m_iLuaCategory, FIELD_INTEGER ),
	DEFINE_FIELD( m_iLuaMaxClip1, FIELD_INTEGER ),
	DEFINE_FIELD( m_iLuaMaxClip2, FIELD_INTEGER ),
	DEFINE_FIELD( m_iLuaDefaultClip1, FIELD_INTEGER ),
	DEFINE_FIELD( m_bLuaDrawAmmo, FIELD_BOOLEAN ),
	DEFINE_FIELD( m_bLuaPrimaryAuto, FIELD_BOOLEAN ),
	DEFINE_FIELD( m_bLuaSecondaryAuto, FIELD_BOOLEAN ),
	DEFINE_FIELD( m_bLuaAutoSwitchTo, FIELD_BOOLEAN ),
	DEFINE_FIELD( m_bLuaAutoSwitchFrom, FIELD_BOOLEAN ),
	DEFINE_FIELD( m_iLuaWeight, FIELD_INTEGER ),
	DEFINE_FIELD( m_flLuaViewModelFOV, FIELD_FLOAT ),
	DEFINE_THINKFUNC( LuaThink ),
END_DATADESC()
#endif
LINK_ENTITY_TO_CLASS( lua_weapon, CLuaWeaponEntity );

#ifdef CLIENT_DLL
#define CLuaNPCEntity C_LuaNPCEntity
#endif
class CLuaNPCEntity : public CBaseAnimating
{
public:
	DECLARE_CLASS( CLuaNPCEntity, CBaseAnimating );
	DECLARE_NETWORKCLASS();
#ifndef CLIENT_DLL
	DECLARE_DATADESC();
#endif

	CLuaNPCEntity()
	{
	}

#ifndef CLIENT_DLL
	void SetLuaDefinition( const char *name )
	{
		Q_strncpy( m_luaDefinition.GetForModify(), name ? name : "", 128 );
	}

	virtual void Precache()
	{
		CLuaPluginManager *manager = LuaGamePluginManager();
		char model[256];
		if ( manager && manager->GetCustomDefinitionString( "npc", m_luaDefinition,
			"model", model, sizeof( model ) ) && model[0] )
			PrecacheModel( model, true );
		BaseClass::Precache();
	}

	virtual void Spawn()
	{
		BaseClass::Spawn();
		// Set defaults BEFORE calling ENT:Initialize() so projectile SENTs that call
		// PhysicsInit(SOLID_VPHYSICS) / SetMoveType(MOVETYPE_VPHYSICS) keep their VPhysics body!
		SetSolid( SOLID_BBOX );
		SetMoveType( MOVETYPE_STEP );
		SetCollisionBounds( Vector( -16, -16, 0 ), Vector( 16, 16, 72 ) );
		CLuaPluginManager *manager = LuaGamePluginManager();
		if ( manager )
		{
			char model[256];
			if ( manager->GetCustomDefinitionString( "npc", m_luaDefinition,
				"model", model, sizeof( model ) ) && model[0] )
			{
				PrecacheModel( model, true );
				SetModel( model );
			}
			int health = manager->GetCustomDefinitionInt( "npc", m_luaDefinition, "health", 100 );
			SetHealth( health > 0 ? health : 1 );
			manager->CallCustomEntityHook( "npc", m_luaDefinition, "OnSpawn", entindex() );
		}
		SetThink( &CLuaNPCEntity::LuaThink );
		SetNextThink( gpGlobals->curtime );
	}

	virtual void VPhysicsCollision( int index, gamevcollisionevent_t *pEvent )
	{
		BaseClass::VPhysicsCollision( index, pEvent );
		CLuaPluginManager *manager = LuaGamePluginManager();
		if ( manager && pEvent )
		{
			CBaseEntity *pOther = pEvent->pEntities[!index];
			int otherIdx = pOther ? pOther->entindex() : 0;
			manager->CallCustomEntityHook( "npc", m_luaDefinition, "PhysicsCollide", entindex(), -1.0f, otherIdx );
			manager->CallCustomEntityHook( "npc", m_luaDefinition, "Touch", entindex(), -1.0f, otherIdx );
		}
	}

	void LuaThink()
	{
		const Vector &pos = GetAbsOrigin();
		if ( pos.z < -15000.0f || pos.z > 15000.0f || fabs( pos.x ) > 15500.0f || fabs( pos.y ) > 15500.0f )
		{
			UTIL_Remove( this );
			return;
		}
		SetNextThink( gpGlobals->curtime );
		CLuaPluginManager *manager = LuaGamePluginManager();
		if ( manager )
			manager->CallCustomEntityHook( "npc", m_luaDefinition, "Think", entindex() );
	}

	virtual int OnTakeDamage( const CTakeDamageInfo &info )
	{
		CLuaPluginManager *manager = LuaGamePluginManager();
		bool allowDamage = true;
		int attackerIndex = info.GetAttacker() ? info.GetAttacker()->entindex() : -1;
		if ( manager && manager->CallCustomEntityHook( "npc", m_luaDefinition,
			"OnTakeDamage", entindex(), info.GetDamage(), attackerIndex, &allowDamage ) && !allowDamage )
			return 0;
		return BaseClass::OnTakeDamage( info );
	}

	virtual void Event_Killed( const CTakeDamageInfo &info )
	{
		CLuaPluginManager *manager = LuaGamePluginManager();
		int attackerIndex = info.GetAttacker() ? info.GetAttacker()->entindex() : -1;
		if ( manager )
			manager->CallCustomEntityHook( "npc", m_luaDefinition, "OnDeath", entindex(), -1.0f,
				attackerIndex );
		BaseClass::Event_Killed( info );
	}

	virtual void UpdateOnRemove()
	{
		CLuaPluginManager *manager = LuaGamePluginManager();
		if ( manager )
			manager->CallCustomEntityHook( "npc", m_luaDefinition, "OnRemove", entindex() );
		BaseClass::UpdateOnRemove();
	}

	virtual void Touch( CBaseEntity *other )
	{
		CLuaPluginManager *manager = LuaGamePluginManager();
		if ( manager )
			manager->CallCustomEntityHook( "npc", m_luaDefinition, "Touch", entindex(),
				-1.0f, other ? other->entindex() : -1 );
		BaseClass::Touch( other );
	}

	virtual void Use( CBaseEntity *activator, CBaseEntity *caller, USE_TYPE useType, float value )
	{
		CLuaPluginManager *manager = LuaGamePluginManager();
		if ( manager )
			manager->CallCustomEntityHook( "npc", m_luaDefinition, "Use", entindex(),
				-1.0f, activator ? activator->entindex() : -1 );
		BaseClass::Use( activator, caller, useType, value );
	}
#endif

private:
	CNetworkString( m_luaDefinition, 128 );
};

IMPLEMENT_NETWORKCLASS_ALIASED( LuaNPCEntity, DT_LuaNPCEntity )
BEGIN_NETWORK_TABLE( CLuaNPCEntity, DT_LuaNPCEntity )
#ifdef CLIENT_DLL
	RecvPropString( RECVINFO( m_luaDefinition ) ),
#else
	SendPropString( SENDINFO( m_luaDefinition ) ),
#endif
END_NETWORK_TABLE()
#ifndef CLIENT_DLL
BEGIN_DATADESC( CLuaNPCEntity )
	DEFINE_AUTO_ARRAY( m_luaDefinition, FIELD_CHARACTER ),
	DEFINE_THINKFUNC( LuaThink ),
END_DATADESC()
#endif
LINK_ENTITY_TO_CLASS( lua_npc, CLuaNPCEntity );

#ifdef CLIENT_DLL
#define CLuaAINPCEntity C_LuaAINPCEntity
#define CAI_BaseNPC C_AI_BaseNPC
#endif
class CLuaAINPCEntity : public CAI_BaseNPC
{
public:
	DECLARE_CLASS( CLuaAINPCEntity, CAI_BaseNPC );
	DECLARE_NETWORKCLASS();

#ifndef CLIENT_DLL
	void SetLuaDefinition( const char *name )
	{
		Q_strncpy( m_luaDefinition.GetForModify(), name ? name : "", 128 );
	}

	virtual void Precache()
	{
		CLuaPluginManager *manager = LuaGamePluginManager();
		char model[256];
		if ( manager && manager->GetCustomDefinitionString( "npc", m_luaDefinition,
			"model", model, sizeof( model ) ) && model[0] )
			PrecacheModel( model, true );
		BaseClass::Precache();
	}

	virtual void Spawn()
	{
		Precache();
		CLuaPluginManager *manager = LuaGamePluginManager();
		char model[256];
		if ( manager && manager->GetCustomDefinitionString( "npc", m_luaDefinition,
			"model", model, sizeof( model ) ) && model[0] )
			SetModel( model );
		SetSolid( SOLID_BBOX );
		SetMoveType( MOVETYPE_STEP );
		SetCollisionBounds( NAI_Hull::Mins( HULL_HUMAN ), NAI_Hull::Maxs( HULL_HUMAN ) );
		CapabilitiesAdd( bits_CAP_MOVE_GROUND | bits_CAP_OPEN_DOORS );
		if ( manager )
			SetHealth( MAX( 1, manager->GetCustomDefinitionInt( "npc", m_luaDefinition, "health", 100 ) ) );
		NPCInit();
		if ( manager )
			manager->CallCustomEntityHook( "npc", m_luaDefinition, "OnSpawn", entindex() );
	}

	virtual void PrescheduleThink()
	{
		BaseClass::PrescheduleThink();
		CLuaPluginManager *manager = LuaGamePluginManager();
		if ( manager )
			manager->CallCustomEntityHook( "npc", m_luaDefinition, "Think", entindex() );
	}

	virtual int OnTakeDamage( const CTakeDamageInfo &info )
	{
		CLuaPluginManager *manager = LuaGamePluginManager();
		bool allowDamage = true;
		int attackerIndex = info.GetAttacker() ? info.GetAttacker()->entindex() : -1;
		if ( manager && manager->CallCustomEntityHook( "npc", m_luaDefinition,
			"OnTakeDamage", entindex(), info.GetDamage(), attackerIndex, &allowDamage ) && !allowDamage )
			return 0;
		return BaseClass::OnTakeDamage( info );
	}

	virtual void Event_Killed( const CTakeDamageInfo &info )
	{
		CLuaPluginManager *manager = LuaGamePluginManager();
		int attackerIndex = info.GetAttacker() ? info.GetAttacker()->entindex() : -1;
		if ( manager )
			manager->CallCustomEntityHook( "npc", m_luaDefinition, "OnDeath", entindex(), -1.0f,
				attackerIndex );
		BaseClass::Event_Killed( info );
	}

	virtual void UpdateOnRemove()
	{
		CLuaPluginManager *manager = LuaGamePluginManager();
		if ( manager )
			manager->CallCustomEntityHook( "npc", m_luaDefinition, "OnRemove", entindex() );
		BaseClass::UpdateOnRemove();
	}

	virtual void Touch( CBaseEntity *other )
	{
		CLuaPluginManager *manager = LuaGamePluginManager();
		if ( manager )
			manager->CallCustomEntityHook( "npc", m_luaDefinition, "Touch", entindex(),
				-1.0f, other ? other->entindex() : -1 );
		BaseClass::Touch( other );
	}

	virtual void Use( CBaseEntity *activator, CBaseEntity *caller, USE_TYPE useType, float value )
	{
		CLuaPluginManager *manager = LuaGamePluginManager();
		if ( manager )
			manager->CallCustomEntityHook( "npc", m_luaDefinition, "Use", entindex(),
				-1.0f, activator ? activator->entindex() : -1 );
		BaseClass::Use( activator, caller, useType, value );
	}
#else
	virtual void Spawn()
	{
		BaseClass::Spawn();
	}
#endif

private:
	CNetworkString( m_luaDefinition, 128 );
};

IMPLEMENT_NETWORKCLASS_ALIASED( LuaAINPCEntity, DT_LuaAINPCEntity )
BEGIN_NETWORK_TABLE( CLuaAINPCEntity, DT_LuaAINPCEntity )
#ifdef CLIENT_DLL
	RecvPropString( RECVINFO( m_luaDefinition ) ),
#else
	SendPropString( SENDINFO( m_luaDefinition ) ),
#endif
END_NETWORK_TABLE()
LINK_ENTITY_TO_CLASS( lua_ai_npc, CLuaAINPCEntity );

static void ExecuteLuaCommand( const char *command, void *context )
{
	(void)context;
	if ( !command || !command[0] || !engine )
		return;

#ifdef CLIENT_DLL
	engine->ClientCmd_Unrestricted( command );
#else
	char commandWithNewline[1024];
	Q_snprintf( commandWithNewline, sizeof( commandWithNewline ), "%s\n", command );
	engine->ServerCommand( commandWithNewline );
#endif
}

static const char s_LuaEntityMeta[] = "SourceEngine.Entity";

static int LuaEntityIndex( lua_State *state, int stackIndex )
{
	if ( lua_isnoneornil( state, stackIndex ) )
		return -1;
	if ( lua_istable( state, stackIndex ) )
	{
		lua_getfield( state, stackIndex, "_entindex" );
		if ( lua_isnumber( state, -1 ) )
		{
			int ei = (int)lua_tointeger( state, -1 );
			lua_pop( state, 1 );
			return ei;
		}
		lua_pop( state, 1 );
		lua_getfield( state, stackIndex, "_ent" );
		if ( lua_isuserdata( state, -1 ) )
		{
			if ( CBaseEntity *sengEnt = SEng_TryGetEntityUserdata( state, -1 ) )
			{
				int ei = sengEnt->entindex();
				lua_pop( state, 1 );
				return ei;
			}
			if ( lua_getmetatable( state, -1 ) )
			{
				luaL_getmetatable( state, s_LuaEntityMeta );
				bool match = lua_rawequal( state, -1, -2 ) != 0;
				lua_pop( state, 2 );
				if ( match )
				{
					int *inner = (int *)lua_touserdata( state, -1 );
					int ei = inner ? *inner : -1;
					lua_pop( state, 1 );
					return ei;
				}
			}
		}
		lua_pop( state, 1 );
		return -1;
	}
	if ( lua_isuserdata( state, stackIndex ) )
	{
		if ( CBaseEntity *sengEnt = SEng_TryGetEntityUserdata( state, stackIndex ) )
			return sengEnt->entindex();
		if ( lua_getmetatable( state, stackIndex ) )
		{
			luaL_getmetatable( state, s_LuaEntityMeta );
			bool match = lua_rawequal( state, -1, -2 ) != 0;
			lua_pop( state, 2 );
			if ( match )
			{
				int *index = (int *)lua_touserdata( state, stackIndex );
				return index ? *index : -1;
			}
		}
	}
	return -1;
}

static CBaseEntity *LuaEntityPointer( lua_State *state, int stackIndex )
{
	int index = LuaEntityIndex( state, stackIndex );
	if ( index < 0 || index >= MAX_EDICTS )
		return NULL;
	return CBaseEntity::Instance( index );
}

static void LuaPushEntity( lua_State *state, int index )
{
	int *value = (int *)lua_newuserdata( state, sizeof( int ) );
	*value = index;
	luaL_getmetatable( state, s_LuaEntityMeta );
	lua_setmetatable( state, -2 );
}

static bool LuaReadVector( lua_State *state, int stackIndex, Vector &value )
{
	if ( lua_isuserdata( state, stackIndex ) )
	{
		// Accept Vector / QAngle userdata from lua_seng_compat (both start with 3 floats)
		const float *v = (const float *)lua_touserdata( state, stackIndex );
		if ( v )
		{
			value.Init( v[0], v[1], v[2] );
			return true;
		}
		return false;
	}
	if ( !lua_istable( state, stackIndex ) )
		return false;

	lua_rawgeti( state, stackIndex, 1 );
	float x = (float)luaL_optnumber( state, -1, 0.0 );
	lua_pop( state, 1 );
	lua_rawgeti( state, stackIndex, 2 );
	float y = (float)luaL_optnumber( state, -1, 0.0 );
	lua_pop( state, 1 );
	lua_rawgeti( state, stackIndex, 3 );
	float z = (float)luaL_optnumber( state, -1, 0.0 );
	lua_pop( state, 1 );

	lua_getfield( state, stackIndex, "x" );
	if ( lua_isnumber( state, -1 ) ) x = (float)lua_tonumber( state, -1 );
	lua_pop( state, 1 );
	lua_getfield( state, stackIndex, "p" );
	if ( lua_isnumber( state, -1 ) ) x = (float)lua_tonumber( state, -1 );
	lua_pop( state, 1 );
	lua_getfield( state, stackIndex, "y" );
	if ( lua_isnumber( state, -1 ) ) y = (float)lua_tonumber( state, -1 );
	lua_pop( state, 1 );
	lua_getfield( state, stackIndex, "z" );
	if ( lua_isnumber( state, -1 ) ) z = (float)lua_tonumber( state, -1 );
	lua_pop( state, 1 );
	lua_getfield( state, stackIndex, "r" );
	if ( lua_isnumber( state, -1 ) ) z = (float)lua_tonumber( state, -1 );
	lua_pop( state, 1 );

	value.Init( x, y, z );
	return true;
}

static bool LuaLooksLikeVector( lua_State *state, int stackIndex )
{
	if ( !lua_istable( state, stackIndex ) )
		return false;
	lua_rawgeti( state, stackIndex, 1 );
	bool numeric = lua_isnumber( state, -1 );
	lua_pop( state, 1 );
	if ( numeric ) return true;
	lua_getfield( state, stackIndex, "x" );
	numeric = lua_isnumber( state, -1 );
	lua_pop( state, 1 );
	return numeric;
}

static int LuaVecMetaForward( lua_State *state )
{
	Vector a;
	Vector fwd( 1, 0, 0 );
	if ( LuaReadVector( state, 1, a ) )
		AngleVectors( QAngle( a.x, a.y, a.z ), &fwd );
	lua_createtable( state, 3, 3 );
	lua_pushnumber( state, fwd.x ); lua_rawseti( state, -2, 1 );
	lua_pushnumber( state, fwd.y ); lua_rawseti( state, -2, 2 );
	lua_pushnumber( state, fwd.z ); lua_rawseti( state, -2, 3 );
	lua_pushnumber( state, fwd.x ); lua_setfield( state, -2, "x" );
	lua_pushnumber( state, fwd.y ); lua_setfield( state, -2, "y" );
	lua_pushnumber( state, fwd.z ); lua_setfield( state, -2, "z" );
	luaL_getmetatable( state, "LuaVectorMeta" );
	if ( lua_istable( state, -1 ) ) lua_setmetatable( state, -2 ); else lua_pop( state, 1 );
	return 1;
}

static int LuaVecMetaRight( lua_State *state )
{
	Vector a;
	Vector right( 0, -1, 0 );
	if ( LuaReadVector( state, 1, a ) )
		AngleVectors( QAngle( a.x, a.y, a.z ), NULL, &right, NULL );
	lua_createtable( state, 3, 3 );
	lua_pushnumber( state, right.x ); lua_rawseti( state, -2, 1 );
	lua_pushnumber( state, right.y ); lua_rawseti( state, -2, 2 );
	lua_pushnumber( state, right.z ); lua_rawseti( state, -2, 3 );
	lua_pushnumber( state, right.x ); lua_setfield( state, -2, "x" );
	lua_pushnumber( state, right.y ); lua_setfield( state, -2, "y" );
	lua_pushnumber( state, right.z ); lua_setfield( state, -2, "z" );
	luaL_getmetatable( state, "LuaVectorMeta" );
	if ( lua_istable( state, -1 ) ) lua_setmetatable( state, -2 ); else lua_pop( state, 1 );
	return 1;
}

static int LuaVecMetaUp( lua_State *state )
{
	Vector a;
	Vector up( 0, 0, 1 );
	if ( LuaReadVector( state, 1, a ) )
		AngleVectors( QAngle( a.x, a.y, a.z ), NULL, NULL, &up );
	lua_createtable( state, 3, 3 );
	lua_pushnumber( state, up.x ); lua_rawseti( state, -2, 1 );
	lua_pushnumber( state, up.y ); lua_rawseti( state, -2, 2 );
	lua_pushnumber( state, up.z ); lua_rawseti( state, -2, 3 );
	lua_pushnumber( state, up.x ); lua_setfield( state, -2, "x" );
	lua_pushnumber( state, up.y ); lua_setfield( state, -2, "y" );
	lua_pushnumber( state, up.z ); lua_setfield( state, -2, "z" );
	luaL_getmetatable( state, "LuaVectorMeta" );
	if ( lua_istable( state, -1 ) ) lua_setmetatable( state, -2 ); else lua_pop( state, 1 );
	return 1;
}

static void LuaSetVectorMetatable( lua_State *state )
{
	luaL_getmetatable( state, "LuaVectorMeta" );
	if ( lua_istable( state, -1 ) )
		lua_setmetatable( state, -2 );
	else
		lua_pop( state, 1 );
}

static void LuaPushVector( lua_State *state, const Vector &value )
{
	lua_createtable( state, 3, 3 );
	lua_pushnumber( state, value.x ); lua_rawseti( state, -2, 1 );
	lua_pushnumber( state, value.y ); lua_rawseti( state, -2, 2 );
	lua_pushnumber( state, value.z ); lua_rawseti( state, -2, 3 );
	lua_pushnumber( state, value.x ); lua_setfield( state, -2, "x" );
	lua_pushnumber( state, value.y ); lua_setfield( state, -2, "y" );
	lua_pushnumber( state, value.z ); lua_setfield( state, -2, "z" );
	LuaSetVectorMetatable( state );
}

static void LuaPushTriple( lua_State *state, const float value[3] )
{
	lua_createtable( state, 3, 5 );
	for ( int i = 0; i < 3; ++i )
	{
		lua_pushnumber( state, value[i] );
		lua_rawseti( state, -2, i + 1 );
	}
	lua_pushnumber( state, value[0] ); lua_setfield( state, -2, "x" );
	lua_pushnumber( state, value[1] ); lua_setfield( state, -2, "y" );
	lua_pushnumber( state, value[2] ); lua_setfield( state, -2, "z" );
	lua_pushnumber( state, value[0] ); lua_setfield( state, -2, "p" );
	lua_pushnumber( state, value[2] ); lua_setfield( state, -2, "r" );
	LuaSetVectorMetatable( state );
}

static int LuaEntityGet( lua_State *state )
{
	int index = (int)luaL_checkinteger( state, 1 );
	if ( index < 0 || index >= MAX_EDICTS || !CBaseEntity::Instance( index ) )
		return 0;
	LuaPushEntity( state, index );
	return 1;
}

static int LuaEntityFind( lua_State *state )
{
	const char *classname = luaL_checkstring( state, 1 );
	lua_newtable( state );
	int resultIndex = 1;
	for ( int index = 0; index < MAX_EDICTS; ++index )
	{
		CBaseEntity *entity = CBaseEntity::Instance( index );
		if ( !entity || Q_stricmp( entity->GetClassname(), classname ) )
			continue;
		LuaPushEntity( state, index );
		lua_rawseti( state, -2, resultIndex++ );
	}
	return 1;
}

static int LuaEntityCreate( lua_State *state )
{
#ifdef CLIENT_DLL
	(void)state;
	return luaL_error( state, "entity.create is server-only" );
#else
	if ( s_LuaServerManager && !s_LuaServerManager->HasPermission( "entity.create" ) )
		return luaL_error( state, "plugin permission denied: entity.create" );
	const char *classname = luaL_checkstring( state, 1 );
	const char *actualClassname = classname;
	Vector spawnOrigin;
	bool hasSpawnOrigin = LuaLooksLikeVector( state, 2 ) && LuaReadVector( state, 2, spawnOrigin );
	int keyValueIndex = hasSpawnOrigin ? 3 : 2;
	bool customWeapon = s_LuaServerManager &&
		s_LuaServerManager->HasCustomDefinition( "weapon", classname );
	bool customNPC = s_LuaServerManager &&
		s_LuaServerManager->HasCustomDefinition( "npc", classname );
	bool nativeNPC = customNPC && s_LuaServerManager->GetCustomDefinitionInt(
		"npc", classname, "native_ai", 0 ) != 0;
	if ( customWeapon || customNPC )
		actualClassname = customWeapon ? "lua_weapon" : ( nativeNPC ? "lua_ai_npc" : "lua_npc" );

	CBaseEntity *entity = CreateEntityByName( actualClassname );
	if ( entity && customWeapon )
	{
		static_cast< CLuaWeaponEntity * >( entity )->SetLuaDefinition( classname );
		entity->SetName( AllocPooledString( classname ) );
	}
	else if ( entity && customNPC )
	{
		if ( nativeNPC )
			static_cast< CLuaAINPCEntity * >( entity )->SetLuaDefinition( classname );
		else
			static_cast< CLuaNPCEntity * >( entity )->SetLuaDefinition( classname );
		entity->SetName( AllocPooledString( classname ) );
	}
	if ( entity && lua_istable( state, keyValueIndex ) )
	{
		lua_pushnil( state );
		while ( lua_next( state, keyValueIndex ) != 0 )
		{
			if ( lua_isstring( state, -2 ) )
			{
				const char *key = lua_tostring( state, -2 );
				char value[256];
				bool validValue = false;
				if ( lua_isstring( state, -1 ) )
				{
					Q_strncpy( value, lua_tostring( state, -1 ), sizeof( value ) );
					validValue = true;
				}
				else if ( lua_isnumber( state, -1 ) )
				{
					Q_snprintf( value, sizeof( value ), "%g", lua_tonumber( state, -1 ) );
					validValue = true;
				}
				else if ( lua_isboolean( state, -1 ) )
				{
					Q_strncpy( value, lua_toboolean( state, -1 ) ? "1" : "0", sizeof( value ) );
					validValue = true;
				}
				if ( validValue )
					entity->KeyValue( key, value );
			}
			lua_pop( state, 1 );
		}
	}
	if ( entity && hasSpawnOrigin )
		entity->SetAbsOrigin( spawnOrigin );
	if ( !entity || DispatchSpawn( entity ) < 0 )
	{
		if ( entity )
			UTIL_Remove( entity );
		return 0;
	}
	if ( s_LuaServerManager )
		s_LuaServerManager->GameEvent( "entity_created", entity->entindex(), 0, 0, classname );
	LuaPushEntity( state, entity->entindex() );
	return 1;
#endif
}

// GMod / hl2box parity ents.Create(classname): creates entity WITHOUT premature DispatchSpawn
// so script can SetPos/SetAngles/SetOwner/SetKeyValue before calling ent:Spawn()!
static int LuaGModEntsCreate( lua_State *state )
{
#ifdef CLIENT_DLL
	(void)state;
	return 0;
#else
	const char *classname = luaL_checkstring( state, 1 );
	const char *actualClassname = classname;
	bool customWeapon = s_LuaServerManager &&
		s_LuaServerManager->HasCustomDefinition( "weapon", classname );
	bool customNPC = s_LuaServerManager &&
		s_LuaServerManager->HasCustomDefinition( "npc", classname );
	bool nativeNPC = customNPC && s_LuaServerManager->GetCustomDefinitionInt(
		"npc", classname, "native_ai", 0 ) != 0;
	if ( customWeapon || customNPC )
		actualClassname = customWeapon ? "lua_weapon" : ( nativeNPC ? "lua_ai_npc" : "lua_npc" );

	CBaseEntity *entity = CreateEntityByName( actualClassname );
	if ( !entity )
		return 0;
	if ( customWeapon )
	{
		static_cast< CLuaWeaponEntity * >( entity )->SetLuaDefinition( classname );
		entity->SetName( AllocPooledString( classname ) );
	}
	else if ( customNPC )
	{
		if ( nativeNPC )
			static_cast< CLuaAINPCEntity * >( entity )->SetLuaDefinition( classname );
		else
			static_cast< CLuaNPCEntity * >( entity )->SetLuaDefinition( classname );
		entity->SetName( AllocPooledString( classname ) );
	}
	LuaPushEntity( state, entity->entindex() );
	return 1;
#endif
}

static int LuaEntityRemove( lua_State *state )
{
#ifdef CLIENT_DLL
	(void)state;
	return luaL_error( state, "entity.remove is server-only" );
#else
	if ( s_LuaServerManager && !s_LuaServerManager->HasPermission( "entity.remove" ) )
		return luaL_error( state, "plugin permission denied: entity.remove" );
	CBaseEntity *entity = LuaEntityPointer( state, 1 );
	if ( !entity )
	{
		lua_pushboolean( state, 0 );
		return 1;
	}
	UTIL_Remove( entity );
	lua_pushboolean( state, 1 );
	return 1;
#endif
}

static int LuaEntityIsValid( lua_State *state )
{
	lua_pushboolean( state, LuaEntityPointer( state, 1 ) ? 1 : 0 );
	return 1;
}

static int LuaEntityIsPlayer( lua_State *state )
{
	CBaseEntity *entity = LuaEntityPointer( state, 1 );
	lua_pushboolean( state, entity && entity->IsPlayer() );
	return 1;
}

static int LuaEntityGetIndex( lua_State *state )
{
	lua_pushinteger( state, LuaEntityIndex( state, 1 ) );
	return 1;
}

static int LuaEntityGetClassname( lua_State *state )
{
	CBaseEntity *entity = LuaEntityPointer( state, 1 );
	if ( !entity ) return 0;
	lua_pushstring( state, entity->GetClassname() );
	return 1;
}

static int LuaEntityGetTargetName( lua_State *state )
{
#ifdef CLIENT_DLL
	(void)state;
	return luaL_error( state, "entity:GetName is server-only" );
#else
	CBaseEntity *entity = LuaEntityPointer( state, 1 );
	if ( !entity ) return 0;
	lua_pushstring( state, STRING( entity->GetEntityName() ) );
	return 1;
#endif
}

static int LuaEntitySetTargetName( lua_State *state )
{
#ifdef CLIENT_DLL
	(void)state;
	return luaL_error( state, "entity:SetName is server-only" );
#else
	CBaseEntity *entity = LuaEntityPointer( state, 1 );
	const char *name = luaL_checkstring( state, 2 );
	if ( !entity )
	{
		lua_pushboolean( state, 0 );
		return 1;
	}
	entity->SetName( AllocPooledString( name ) );
	lua_pushboolean( state, 1 );
	return 1;
#endif
}

static int LuaEntityGetModel( lua_State *state )
{
#ifdef CLIENT_DLL
	(void)state;
	return luaL_error( state, "entity:GetModel is server-only" );
#else
	CBaseEntity *entity = LuaEntityPointer( state, 1 );
	if ( !entity ) return 0;
	lua_pushstring( state, STRING( entity->GetModelName() ) );
	return 1;
#endif
}

static int LuaEntitySetModel( lua_State *state )
{
#ifdef CLIENT_DLL
	(void)state;
	return luaL_error( state, "entity:SetModel is server-only" );
#else
	CBaseEntity *entity = LuaEntityPointer( state, 1 );
	const char *model = luaL_checkstring( state, 2 );
	if ( !entity )
	{
		lua_pushboolean( state, 0 );
		return 1;
	}
	if ( model && model[0] )
	{
		CBaseEntity::PrecacheModel( model, true );
		entity->SetModel( model );
	}
	lua_pushboolean( state, 1 );
	return 1;
#endif
}

static int LuaEntityActivate( lua_State *state )
{
#ifndef CLIENT_DLL
	CBaseEntity *entity = LuaEntityPointer( state, 1 );
	if ( entity )
		entity->Activate();
#else
	(void)state;
#endif
	return 0;
}

static int LuaEntitySetCollisionGroup( lua_State *state )
{
	CBaseEntity *entity = LuaEntityPointer( state, 1 );
	if ( entity )
		entity->SetCollisionGroup( (int)luaL_optinteger( state, 2, COLLISION_GROUP_NONE ) );
	return 0;
}

static int LuaEntitySetMoveCollide( lua_State *state )
{
	CBaseEntity *entity = LuaEntityPointer( state, 1 );
	if ( entity )
		entity->SetMoveCollide( (MoveCollide_t)luaL_optinteger( state, 2, MOVECOLLIDE_DEFAULT ) );
	return 0;
}

static int LuaEntityIgnite( lua_State *state )
{
#ifndef CLIENT_DLL
	CBaseAnimating *anim = dynamic_cast< CBaseAnimating * >( LuaEntityPointer( state, 1 ) );
	float dur = (float)luaL_optnumber( state, 2, 10.0 );
	if ( anim )
		anim->Ignite( dur, false );
#else
	(void)state;
#endif
	return 0;
}

static int LuaEntityExtinguish( lua_State *state )
{
#ifndef CLIENT_DLL
	CBaseAnimating *anim = dynamic_cast< CBaseAnimating * >( LuaEntityPointer( state, 1 ) );
	if ( anim )
		anim->Extinguish();
#else
	(void)state;
#endif
	return 0;
}

static int LuaEntityGetModelScale( lua_State *state )
{
	CBaseAnimating *entity = dynamic_cast< CBaseAnimating * >( LuaEntityPointer( state, 1 ) );
	if ( !entity ) return 0;
	lua_pushnumber( state, entity->GetModelScale() );
	return 1;
}

static int LuaEntitySetModelScale( lua_State *state )
{
	CBaseAnimating *entity = dynamic_cast< CBaseAnimating * >( LuaEntityPointer( state, 1 ) );
	float scale = (float)luaL_checknumber( state, 2 );
	float duration = (float)luaL_optnumber( state, 3, 0.0 );
	if ( !entity )
	{
		lua_pushboolean( state, 0 );
		return 1;
	}
	if ( scale <= 0.0f || scale > 100.0f || duration < 0.0f )
		return luaL_error( state, "entity:SetModelScale expects scale in (0, 100] and a non-negative duration" );
	entity->SetModelScale( scale, duration );
	lua_pushboolean( state, 1 );
	return 1;
}

static int LuaEntityGetSkin( lua_State *state )
{
	CBaseAnimating *entity = dynamic_cast< CBaseAnimating * >( LuaEntityPointer( state, 1 ) );
	if ( !entity ) return 0;
	lua_pushinteger( state, entity->m_nSkin );
	return 1;
}

static int LuaEntitySetSkin( lua_State *state )
{
	CBaseAnimating *entity = dynamic_cast< CBaseAnimating * >( LuaEntityPointer( state, 1 ) );
	int skin = (int)luaL_checkinteger( state, 2 );
	if ( !entity )
	{
		lua_pushboolean( state, 0 );
		return 1;
	}
	if ( skin < 0 )
		return luaL_error( state, "entity:SetSkin expects a non-negative skin index" );
	entity->m_nSkin = skin;
	lua_pushboolean( state, 1 );
	return 1;
}

static int LuaEntityGetBodygroup( lua_State *state )
{
	CBaseAnimating *entity = dynamic_cast< CBaseAnimating * >( LuaEntityPointer( state, 1 ) );
	int group = (int)luaL_checkinteger( state, 2 );
	if ( !entity || group < 0 || group >= entity->GetNumBodyGroups() ) return 0;
	lua_pushinteger( state, entity->GetBodygroup( group ) );
	return 1;
}

static int LuaEntitySetBodygroup( lua_State *state )
{
	CBaseAnimating *entity = dynamic_cast< CBaseAnimating * >( LuaEntityPointer( state, 1 ) );
	int group = (int)luaL_checkinteger( state, 2 );
	int value = (int)luaL_checkinteger( state, 3 );
	if ( !entity || group < 0 || group >= entity->GetNumBodyGroups() || value < 0 )
	{
		lua_pushboolean( state, 0 );
		return 1;
	}
	entity->SetBodygroup( group, value );
	lua_pushboolean( state, 1 );
	return 1;
}

static int LuaEntityGetGravity( lua_State *state )
{
	CBaseEntity *entity = LuaEntityPointer( state, 1 );
	if ( !entity ) return 0;
	lua_pushnumber( state, entity->GetGravity() );
	return 1;
}

static int LuaEntitySetGravity( lua_State *state )
{
	CBaseEntity *entity = LuaEntityPointer( state, 1 );
	float gravity = (float)luaL_checknumber( state, 2 );
	if ( !entity )
	{
		lua_pushboolean( state, 0 );
		return 1;
	}
	entity->SetGravity( gravity );
	lua_pushboolean( state, 1 );
	return 1;
}

static int LuaEntityGetFriction( lua_State *state )
{
#ifdef CLIENT_DLL
	(void)state;
	return luaL_error( state, "entity:GetFriction is server-only" );
#else
	CBaseEntity *entity = LuaEntityPointer( state, 1 );
	if ( !entity ) return 0;
	lua_pushnumber( state, entity->GetFriction() );
	return 1;
#endif
}

static int LuaEntitySetFriction( lua_State *state )
{
	CBaseEntity *entity = LuaEntityPointer( state, 1 );
	float friction = (float)luaL_checknumber( state, 2 );
	if ( !entity )
	{
		lua_pushboolean( state, 0 );
		return 1;
	}
	entity->SetFriction( friction );
	lua_pushboolean( state, 1 );
	return 1;
}

static int LuaEntitySetKeyValue( lua_State *state )
{
#ifdef CLIENT_DLL
	(void)state;
	return luaL_error( state, "entity:SetKeyValue is server-only" );
#else
	CBaseEntity *entity = LuaEntityPointer( state, 1 );
	const char *key = luaL_checkstring( state, 2 );
	const char *value = luaL_checkstring( state, 3 );
	if ( !entity )
	{
		lua_pushboolean( state, 0 );
		return 1;
	}
	lua_pushboolean( state, entity->KeyValue( key, value ) ? 1 : 0 );
	return 1;
#endif
}

static int LuaEntityGetKeyValue( lua_State *state )
{
	CBaseEntity *entity = LuaEntityPointer( state, 1 );
	const char *key = luaL_checkstring( state, 2 );
	char value[256];
	if ( !entity || !entity->GetKeyValue( key, value, sizeof( value ) ) )
	{
		lua_pushnil( state );
		return 1;
	}
	lua_pushstring( state, value );
	return 1;
}

static int LuaEntityFireInput( lua_State *state )
{
#ifdef CLIENT_DLL
	(void)state;
	return luaL_error( state, "entity:Fire is server-only" );
#else
	CBaseEntity *entity = LuaEntityPointer( state, 1 );
	const char *input = luaL_checkstring( state, 2 );
	if ( !entity )
	{
		lua_pushboolean( state, 0 );
		return 1;
	}

	variant_t value;
	if ( lua_isboolean( state, 3 ) )
		value.SetBool( lua_toboolean( state, 3 ) != 0 );
	else if ( lua_isnumber( state, 3 ) )
		value.SetFloat( (float)lua_tonumber( state, 3 ) );
	else if ( lua_isstring( state, 3 ) )
		value.SetString( AllocPooledString( lua_tostring( state, 3 ) ) );

	lua_pushboolean( state, entity->AcceptInput( input, entity, entity, value, 0 ) ? 1 : 0 );
	return 1;
#endif
}

static int LuaEntityGetOrigin( lua_State *state )
{
	CBaseEntity *entity = LuaEntityPointer( state, 1 );
	if ( !entity ) return 0;
	LuaPushVector( state, entity->GetAbsOrigin() );
	return 1;
}

static int LuaEntitySetOrigin( lua_State *state )
{
	CBaseEntity *entity = LuaEntityPointer( state, 1 );
	Vector value;
	if ( !entity || !LuaReadVector( state, 2, value ) )
		return luaL_error( state, "entity:set_origin expects a vector table" );
	entity->SetAbsOrigin( value );
#ifndef CLIENT_DLL
	IPhysicsObject *pPhys = entity->VPhysicsGetObject();
	if ( pPhys && !pPhys->IsStatic() )
		pPhys->SetPosition( value, entity->GetAbsAngles(), true );
#endif
	return 0;
}

static int LuaEntityGetAngles( lua_State *state )
{
	CBaseEntity *entity = LuaEntityPointer( state, 1 );
	if ( !entity ) return 0;
	const QAngle &angles = entity->GetAbsAngles();
	Vector value( angles.x, angles.y, angles.z );
	LuaPushVector( state, value );
	return 1;
}

static int LuaEntitySetAngles( lua_State *state )
{
	CBaseEntity *entity = LuaEntityPointer( state, 1 );
	Vector value;
	if ( !entity || !LuaReadVector( state, 2, value ) )
		return luaL_error( state, "entity:set_angles expects a vector table" );
	entity->SetAbsAngles( QAngle( value.x, value.y, value.z ) );
	return 0;
}

static int LuaEntityGetVelocity( lua_State *state )
{
	CBaseEntity *entity = LuaEntityPointer( state, 1 );
	if ( !entity ) return 0;
	LuaPushVector( state, entity->GetAbsVelocity() );
	return 1;
}

static int LuaEntitySetVelocity( lua_State *state )
{
	CBaseEntity *entity = LuaEntityPointer( state, 1 );
	Vector value;
	if ( !entity || !LuaReadVector( state, 2, value ) )
		return luaL_error( state, "entity:set_velocity expects a vector table" );
	entity->SetAbsVelocity( value );
	return 0;
}

static int LuaEntityGetHealth( lua_State *state )
{
	CBaseEntity *entity = LuaEntityPointer( state, 1 );
	if ( !entity ) return 0;
	lua_pushinteger( state, entity->GetHealth() );
	return 1;
}

static int LuaEntityGetMaxHealth( lua_State *state )
{
	CBaseEntity *entity = LuaEntityPointer( state, 1 );
	if ( !entity ) return 0;
	lua_pushinteger( state, entity->GetMaxHealth() );
	return 1;
}

static int LuaEntitySetMaxHealth( lua_State *state )
{
#ifdef CLIENT_DLL
	(void)state;
	return luaL_error( state, "entity:SetMaxHealth is server-only" );
#else
	CBaseEntity *entity = LuaEntityPointer( state, 1 );
	int maxHealth = (int)luaL_checkinteger( state, 2 );
	if ( !entity || maxHealth <= 0 )
	{
		lua_pushboolean( state, 0 );
		return 1;
	}
	entity->m_iMaxHealth = maxHealth;
	if ( entity->GetHealth() > maxHealth )
		entity->SetHealth( maxHealth );
	lua_pushboolean( state, 1 );
	return 1;
#endif
}

static int LuaEntitySetHealth( lua_State *state )
{
#ifdef CLIENT_DLL
	(void)state;
	return luaL_error( state, "entity:set_health is server-only" );
#else
	CBaseEntity *entity = LuaEntityPointer( state, 1 );
	if ( !entity ) return 0;
	entity->SetHealth( (int)luaL_checkinteger( state, 2 ) );
	return 0;
#endif
}

static int LuaEntityTakeDamage( lua_State *state )
{
#ifdef CLIENT_DLL
	(void)state;
	return luaL_error( state, "entity:TakeDamage is server-only" );
#else
	CBaseEntity *entity = LuaEntityPointer( state, 1 );
	float damage = (float)luaL_checknumber( state, 2 );
	int damageType = (int)luaL_optinteger( state, 5, DMG_GENERIC );
	CBaseEntity *attacker = lua_isuserdata( state, 3 ) ? LuaEntityPointer( state, 3 ) : NULL;
	CBaseEntity *weapon = lua_isuserdata( state, 4 ) ? LuaEntityPointer( state, 4 ) : NULL;
	if ( !entity || damage <= 0.0f )
	{
		lua_pushboolean( state, 0 );
		return 1;
	}

	CBaseEntity *inflictor = weapon ? weapon : ( attacker ? attacker : entity );
	CTakeDamageInfo info( inflictor, attacker, weapon, damage, damageType );
	entity->TakeDamage( info );
	lua_pushboolean( state, 1 );
	return 1;
#endif
}

#ifndef CLIENT_DLL
static CBaseEntity *LuaTryEntityPointer( lua_State *state, int stackIndex )
{
	int absIdx = stackIndex;
	if ( absIdx < 0 && absIdx > LUA_REGISTRYINDEX )
		absIdx = lua_gettop( state ) + absIdx + 1;

	int entIdx = -1;
	if ( lua_isuserdata( state, absIdx ) )
	{
		if ( CBaseEntity *sengEnt = SEng_TryGetEntityUserdata( state, absIdx ) )
			return sengEnt;
		if ( lua_getmetatable( state, absIdx ) )
		{
			luaL_getmetatable( state, s_LuaEntityMeta );
			bool match = lua_rawequal( state, -1, -2 ) != 0;
			lua_pop( state, 2 );
			if ( match )
			{
				int *p = (int *)lua_touserdata( state, absIdx );
				if ( p ) entIdx = *p;
			}
		}
	}
	else if ( lua_istable( state, absIdx ) )
	{
		lua_getfield( state, absIdx, "_entindex" );
		if ( lua_isnumber( state, -1 ) )
		{
			entIdx = (int)lua_tointeger( state, -1 );
			lua_pop( state, 1 );
		}
		else
		{
			lua_pop( state, 1 );
			lua_getfield( state, absIdx, "_ent" );
			if ( lua_isuserdata( state, -1 ) )
			{
				if ( lua_getmetatable( state, -1 ) )
				{
					luaL_getmetatable( state, s_LuaEntityMeta );
					bool match = lua_rawequal( state, -1, -2 ) != 0;
					lua_pop( state, 2 );
					if ( match )
					{
						int *p = (int *)lua_touserdata( state, -1 );
						if ( p ) entIdx = *p;
					}
				}
			}
			lua_pop( state, 1 );
		}
	}
	if ( entIdx < 0 || entIdx >= MAX_EDICTS )
		return NULL;
	return CBaseEntity::Instance( entIdx );
}

// Ported from source-engine-hl2box/game/shared/lua/lutil_shared.cpp (CLuaTraceFilter)
// with proxy-table entity support ({ _entindex = ... } / { _ent = ud }).
class CLuaGameTraceFilter : public ITraceFilter
{
public:
	CLuaGameTraceFilter()
		: m_L( NULL ), m_nRef( LUA_NOREF ), m_nType( LUA_TNIL ),
		  m_pFilterEntity( NULL ), m_nCollisionGroup( COLLISION_GROUP_NONE ),
		  m_bIgnoreWorld( false ), m_bWhitelist( false ) {}
	~CLuaGameTraceFilter() { Release(); }

	void Setup( lua_State *pL, int nIndex, int nCollisionGroup )
	{
		Release();
		m_L = pL;
		m_nCollisionGroup = nCollisionGroup;
		if ( lua_isnoneornil( pL, nIndex ) )
			return;

		int absIdx = nIndex;
		if ( absIdx < 0 && absIdx > LUA_REGISTRYINDEX )
			absIdx = lua_gettop( pL ) + absIdx + 1;

		m_nType = lua_type( pL, absIdx );

		// Check single entity (userdata OR SENT/SWEP proxy table) first!
		if ( CBaseEntity *singleEnt = LuaTryEntityPointer( pL, absIdx ) )
		{
			m_pFilterEntity = singleEnt;
			return;
		}

		if ( m_nType == LUA_TFUNCTION )
		{
			lua_pushvalue( pL, absIdx );
			m_nRef = luaL_ref( pL, LUA_REGISTRYINDEX );
		}
		else if ( m_nType == LUA_TSTRING )
		{
			const char *cls = lua_tostring( pL, absIdx );
			if ( cls && cls[0] )
				m_classList.AddToTail( CUtlString( cls ) );
		}
		else if ( m_nType == LUA_TTABLE )
		{
			// Sequence (or map) of entity userdata, proxy tables, and classnames.
			for ( int i = 1; i <= 512; ++i )
			{
				lua_rawgeti( pL, absIdx, i );
				if ( lua_isnil( pL, -1 ) )
				{
					lua_pop( pL, 1 );
					break;
				}
				if ( lua_type( pL, -1 ) == LUA_TSTRING )
				{
					const char *cls = lua_tostring( pL, -1 );
					if ( cls && cls[0] )
						m_classList.AddToTail( CUtlString( cls ) );
				}
				else if ( CBaseEntity *pVal = LuaTryEntityPointer( pL, -1 ) )
				{
					m_ignoreList.AddToTail( EHANDLE( pVal ) );
				}
				lua_pop( pL, 1 );
			}
		}
	}

	void SetIgnoreWorld( bool b ) { m_bIgnoreWorld = b; }
	void SetWhitelist( bool b ) { m_bWhitelist = b; }

	void Release()
	{
		if ( m_L && m_nRef != LUA_NOREF )
			luaL_unref( m_L, LUA_REGISTRYINDEX, m_nRef );
		m_L = NULL;
		m_nRef = LUA_NOREF;
		m_nType = LUA_TNIL;
		m_pFilterEntity = NULL;
		m_ignoreList.RemoveAll();
		m_classList.RemoveAll();
		m_bIgnoreWorld = false;
		m_bWhitelist = false;
	}

	virtual TraceType_t GetTraceType() const
	{
		return m_bIgnoreWorld ? TRACE_ENTITIES_ONLY : TRACE_EVERYTHING;
	}

	virtual bool ShouldHitEntity( IHandleEntity *pHandleEntity, int contentsMask )
	{
		CBaseEntity *pEntity = EntityFromEntityHandle( pHandleEntity );
		if ( m_bIgnoreWorld && pEntity && pEntity->IsWorld() )
			return false;

		if ( !StandardFilterRules( pHandleEntity, contentsMask ) )
			return false;

		if ( !pEntity )
			return false;

		if ( !pEntity->ShouldCollide( m_nCollisionGroup, contentsMask ) )
			return false;

		if ( g_pGameRules && !g_pGameRules->ShouldCollide( m_nCollisionGroup, pEntity->GetCollisionGroup() ) )
			return false;

		bool listed = ( m_pFilterEntity != NULL && m_pFilterEntity == pHandleEntity );
		for ( int i = 0; !listed && i < m_ignoreList.Count(); ++i )
		{
			if ( m_ignoreList[i].Get() == pEntity )
				listed = true;
		}
		for ( int i = 0; !listed && i < m_classList.Count(); ++i )
		{
			if ( Q_strcmp( m_classList[i].Get(), pEntity->GetClassname() ) == 0 ||
			     Q_strcmp( m_classList[i].Get(), STRING( pEntity->GetEntityName() ) ) == 0 )
				listed = true;
		}
		if ( m_bWhitelist )
			return listed;
		if ( listed )
			return false;

		if ( m_nType == LUA_TFUNCTION && m_L && m_nRef != LUA_NOREF )
		{
			int nTop = lua_gettop( m_L );
			lua_rawgeti( m_L, LUA_REGISTRYINDEX, m_nRef );
			LuaPushEntity( m_L, pEntity->entindex() );
			bool bHit = false;
			if ( lua_pcall( m_L, 1, 1, 0 ) == 0 )
				bHit = lua_toboolean( m_L, -1 ) != 0;
			lua_settop( m_L, nTop );
			return bHit;
		}
		return true;
	}

private:
	lua_State *m_L;
	int m_nRef;
	int m_nType;
	IHandleEntity *m_pFilterEntity;
	int m_nCollisionGroup;
	bool m_bIgnoreWorld;
	bool m_bWhitelist;
	CUtlVector< EHANDLE > m_ignoreList;
	CUtlVector< CUtlString > m_classList;
};

// Ported from source-engine-hl2box/public/lua/lgametrace.cpp (lua_writetraceresult)
static void LuaPushTraceResult( lua_State *state, const trace_t &trace, const Vector &start, const Vector &end, bool reuseOutputTable )
{
	if ( reuseOutputTable && lua_istable( state, 1 ) )
	{
		lua_getfield( state, 1, "output" );
		if ( !lua_istable( state, -1 ) )
		{
			lua_pop( state, 1 );
			lua_newtable( state );
		}
	}
	else
	{
		lua_newtable( state );
	}

	Vector dir = end - start;
	if ( dir.LengthSqr() > 1e-6f )
		VectorNormalize( dir );
	else
		dir.Init( 0.0f, 0.0f, 0.0f );

	int matType = 0;
	if ( physprops )
	{
		if ( const surfacedata_t *sd = physprops->GetSurfaceData( trace.surface.surfaceProps ) )
			matType = sd->game.material;
	}

	LuaPushVector( state, trace.startpos );
	lua_setfield( state, -2, "StartPos" );
	LuaPushVector( state, trace.endpos );
	lua_setfield( state, -2, "HitPos" );
	LuaPushVector( state, trace.plane.normal );
	lua_setfield( state, -2, "HitNormal" );
	LuaPushVector( state, dir );
	lua_setfield( state, -2, "Normal" );
	lua_pushnumber( state, trace.fraction );
	lua_setfield( state, -2, "Fraction" );
	lua_pushnumber( state, trace.fractionleftsolid );
	lua_setfield( state, -2, "FractionLeftSolid" );
	lua_pushboolean( state, trace.DidHit() ? 1 : 0 );
	lua_setfield( state, -2, "Hit" );
	lua_pushboolean( state, trace.DidHitWorld() ? 1 : 0 );
	lua_setfield( state, -2, "HitWorld" );
	lua_pushboolean( state, trace.DidHitNonWorldEntity() ? 1 : 0 );
	lua_setfield( state, -2, "HitNonWorld" );
	lua_pushboolean( state, trace.startsolid ? 1 : 0 );
	lua_setfield( state, -2, "StartSolid" );
	lua_pushboolean( state, trace.allsolid ? 1 : 0 );
	lua_setfield( state, -2, "AllSolid" );
	lua_pushinteger( state, trace.hitbox );
	lua_setfield( state, -2, "HitBox" );
	lua_pushinteger( state, trace.hitbox );
	lua_setfield( state, -2, "HitBoxBone" );
	lua_pushinteger( state, trace.hitgroup );
	lua_setfield( state, -2, "HitGroup" );
	lua_pushinteger( state, trace.physicsbone );
	lua_setfield( state, -2, "PhysicsBone" );
	lua_pushinteger( state, matType );
	lua_setfield( state, -2, "MatType" );
	lua_pushinteger( state, trace.surface.surfaceProps );
	lua_setfield( state, -2, "SurfaceProps" );
	lua_pushboolean( state, ( trace.surface.flags & SURF_SKY ) != 0 ? 1 : 0 );
	lua_setfield( state, -2, "HitSky" );
	lua_pushboolean( state, ( trace.surface.flags & SURF_NODRAW ) != 0 ? 1 : 0 );
	lua_setfield( state, -2, "HitNoDraw" );
	lua_pushstring( state, trace.surface.name ? trace.surface.name : "" );
	lua_setfield( state, -2, "HitTexture" );
	lua_pushinteger( state, trace.surface.flags );
	lua_setfield( state, -2, "SurfaceFlags" );
	lua_pushinteger( state, trace.dispFlags );
	lua_setfield( state, -2, "DispFlags" );
	lua_pushinteger( state, trace.contents );
	lua_setfield( state, -2, "Contents" );

	if ( trace.m_pEnt )
	{
		LuaPushEntity( state, trace.m_pEnt->entindex() );
	}
	else
	{
		lua_getglobal( state, "NULL" );
	}
	lua_setfield( state, -2, "Entity" );
}

static bool LuaReadTraceTableArgs( lua_State *state, Vector &start, Vector &end, Vector *pMins, Vector *pMaxs,
	int &mask, int &collisionGroup, CLuaGameTraceFilter &filter, int defaultMask )
{
	start = vec3_origin;
	end = vec3_origin;
	if ( pMins ) *pMins = vec3_origin;
	if ( pMaxs ) *pMaxs = vec3_origin;
	mask = defaultMask;
	collisionGroup = COLLISION_GROUP_NONE;

	lua_getfield( state, 1, "start" );
	bool hasStart = !lua_isnoneornil( state, -1 ) && LuaReadVector( state, -1, start );
	lua_pop( state, 1 );
	if ( !hasStart )
	{
		lua_getfield( state, 1, "startpos" );
		hasStart = !lua_isnoneornil( state, -1 ) && LuaReadVector( state, -1, start );
		lua_pop( state, 1 );
	}

	lua_getfield( state, 1, "endpos" );
	bool hasEnd = !lua_isnoneornil( state, -1 ) && LuaReadVector( state, -1, end );
	lua_pop( state, 1 );

	if ( pMins )
	{
		lua_getfield( state, 1, "mins" );
		if ( !lua_isnoneornil( state, -1 ) ) LuaReadVector( state, -1, *pMins );
		lua_pop( state, 1 );
	}
	if ( pMaxs )
	{
		lua_getfield( state, 1, "maxs" );
		if ( !lua_isnoneornil( state, -1 ) ) LuaReadVector( state, -1, *pMaxs );
		lua_pop( state, 1 );
	}

	lua_getfield( state, 1, "mask" );
	if ( lua_isnumber( state, -1 ) ) mask = (int)lua_tointeger( state, -1 );
	lua_pop( state, 1 );

	lua_getfield( state, 1, "collisiongroup" );
	if ( lua_isnumber( state, -1 ) ) collisionGroup = (int)lua_tointeger( state, -1 );
	lua_pop( state, 1 );

	bool bIgnoreWorld = false;
	lua_getfield( state, 1, "ignoreworld" );
	if ( !lua_isnoneornil( state, -1 ) ) bIgnoreWorld = lua_toboolean( state, -1 ) != 0;
	lua_pop( state, 1 );

	bool bWhitelist = false;
	lua_getfield( state, 1, "whitelist" );
	if ( !lua_isnoneornil( state, -1 ) ) bWhitelist = lua_toboolean( state, -1 ) != 0;
	lua_pop( state, 1 );

	lua_getfield( state, 1, "filter" );
	filter.Setup( state, -1, collisionGroup );
	filter.SetIgnoreWorld( bIgnoreWorld );
	filter.SetWhitelist( bWhitelist );
	lua_pop( state, 1 );

	return hasStart && hasEnd;
}

static int LuaUtilTraceLine( lua_State *state )
{
	Vector start;
	Vector end;
	int mask = MASK_SOLID;
	int collisionGroup = COLLISION_GROUP_NONE;
	CLuaGameTraceFilter filter;
	bool tableForm = false;

	if ( lua_istable( state, 1 ) )
	{
		lua_getfield( state, 1, "start" );
		bool isTraceTbl = !lua_isnil( state, -1 );
		lua_pop( state, 1 );
		if ( !isTraceTbl )
		{
			lua_getfield( state, 1, "startpos" );
			isTraceTbl = !lua_isnil( state, -1 );
			lua_pop( state, 1 );
		}
		if ( isTraceTbl )
		{
			tableForm = true;
			LuaReadTraceTableArgs( state, start, end, NULL, NULL, mask, collisionGroup, filter, MASK_SOLID );
		}
	}

	if ( !tableForm )
	{
		if ( !LuaReadVector( state, 1, start ) || !LuaReadVector( state, 2, end ) )
			return luaL_error( state, "util.TraceLine expects start and end vectors or trace table" );
		mask = (int)luaL_optinteger( state, 4, MASK_SHOT );
		filter.Setup( state, 3, collisionGroup );
	}

	trace_t trace;
	UTIL_TraceLine( start, end, mask | CONTENTS_HITBOX, &filter, &trace );
	filter.Release();
	LuaPushTraceResult( state, trace, start, end, tableForm );
	return 1;
}

static int LuaUtilTraceHull( lua_State *state )
{
	Vector start;
	Vector end;
	Vector mins;
	Vector maxs;
	int mask = MASK_SOLID;
	int collisionGroup = COLLISION_GROUP_NONE;
	CLuaGameTraceFilter filter;
	bool tableForm = false;

	if ( lua_istable( state, 1 ) )
	{
		lua_getfield( state, 1, "start" );
		bool isTraceTbl = !lua_isnil( state, -1 );
		lua_pop( state, 1 );
		if ( !isTraceTbl )
		{
			lua_getfield( state, 1, "startpos" );
			isTraceTbl = !lua_isnil( state, -1 );
			lua_pop( state, 1 );
		}
		if ( isTraceTbl )
		{
			tableForm = true;
			LuaReadTraceTableArgs( state, start, end, &mins, &maxs, mask, collisionGroup, filter, MASK_SOLID );
		}
	}

	if ( !tableForm )
	{
		if ( !LuaReadVector( state, 1, start ) || !LuaReadVector( state, 2, end ) ||
			!LuaReadVector( state, 3, mins ) || !LuaReadVector( state, 4, maxs ) )
			return luaL_error( state, "util.TraceHull expects start, end, mins and maxs vectors or trace table" );
		mask = (int)luaL_optinteger( state, 6, MASK_SHOT_HULL );
		filter.Setup( state, 5, collisionGroup );
	}

	trace_t trace;
	UTIL_TraceHull( start, end, mins, maxs, mask, &filter, &trace );
	filter.Release();
	LuaPushTraceResult( state, trace, start, end, tableForm );
	return 1;
}

static int LuaUtilScreenShake( lua_State *state )
{
	if ( s_LuaServerManager && !s_LuaServerManager->HasPermission( "world.effect" ) )
		return luaL_error( state, "plugin permission denied: world.effect" );
	Vector origin;
	if ( !LuaReadVector( state, 1, origin ) )
		return luaL_error( state, "util.ScreenShake expects an origin vector" );
	float amplitude = (float)luaL_optnumber( state, 2, 10.0f );
	float frequency = (float)luaL_optnumber( state, 3, 150.0f );
	float duration = (float)luaL_optnumber( state, 4, 1.0f );
	float radius = (float)luaL_optnumber( state, 5, 750.0f );
	bool airShake = lua_toboolean( state, 6 ) != 0;
	if ( amplitude < 0.0f || frequency < 0.0f || duration <= 0.0f || radius <= 0.0f )
		return luaL_error( state, "util.ScreenShake received invalid values" );
	UTIL_ScreenShake( origin, amplitude, frequency, duration, radius, SHAKE_START, airShake );
	return 0;
}

static int LuaUtilRadiusDamage( lua_State *state )
{
	if ( s_LuaServerManager && !s_LuaServerManager->HasPermission( "entity.damage" ) )
		return luaL_error( state, "plugin permission denied: entity.damage" );
	Vector origin;
	if ( !LuaReadVector( state, 1, origin ) )
		return luaL_error( state, "util.RadiusDamage expects an origin vector" );
	float damage = (float)luaL_checknumber( state, 2 );
	float radius = (float)luaL_checknumber( state, 3 );
	CBaseEntity *attacker = lua_isuserdata( state, 4 ) ? LuaEntityPointer( state, 4 ) : NULL;
	int damageType = (int)luaL_optinteger( state, 5, DMG_BLAST );
	CBaseEntity *ignore = lua_isuserdata( state, 6 ) ? LuaEntityPointer( state, 6 ) : NULL;
	if ( damage <= 0.0f || radius <= 0.0f )
		return luaL_error( state, "util.RadiusDamage expects positive damage and radius" );
	if ( !g_pGameRules )
	{
		lua_pushboolean( state, 0 );
		return 1;
	}
	CTakeDamageInfo info( attacker, attacker, damage, damageType );
	g_pGameRules->RadiusDamage( info, origin, radius, CLASS_NONE, ignore );
	lua_pushboolean( state, 1 );
	return 1;
}

static int LuaUtilPrecacheModel( lua_State *state )
{
	if ( s_LuaServerManager && !s_LuaServerManager->HasPermission( "resource.precache" ) )
		return luaL_error( state, "plugin permission denied: resource.precache" );
	const char *model = luaL_checkstring( state, 1 );
	if ( !model[0] )
	{
		lua_pushboolean( state, 0 );
		return 1;
	}
	lua_pushinteger( state, CBaseEntity::PrecacheModel( model, true ) );
	return 1;
}

static bool LuaSafePrecacheSound( const char *sound )
{
	if ( !sound || !sound[0] )
		return false;
	static CUtlSymbolTable s_PrecachedSounds( 0, 128, true );
	static char s_LastMap[128] = "";
	const char *curMap = ( gpGlobals && gpGlobals->mapname != NULL_STRING ) ? STRING( gpGlobals->mapname ) : "";
	if ( Q_stricmp( s_LastMap, curMap ) != 0 )
	{
		s_PrecachedSounds.RemoveAll();
		Q_strncpy( s_LastMap, curMap, sizeof( s_LastMap ) );
	}
	if ( s_PrecachedSounds.Find( sound ).IsValid() )
		return true;
	bool bPrev = CBaseEntity::IsPrecacheAllowed();
	CBaseEntity::SetAllowPrecache( true );
	bool isRawFile = V_stristr( sound, ".wav" ) || V_stristr( sound, ".mp3" ) || V_stristr( sound, ".ogg" );
	bool ok = false;
	if ( !isRawFile )
		ok = ( CBaseEntity::PrecacheScriptSound( sound ) != 0 );
	if ( CBaseEntity::PrecacheSound( sound ) )
		ok = true;
	CBaseEntity::SetAllowPrecache( bPrev );
	s_PrecachedSounds.AddString( sound );
	return ok;
}

static int LuaUtilPrecacheSound( lua_State *state )
{
	if ( s_LuaServerManager && !s_LuaServerManager->HasPermission( "resource.precache" ) )
		return luaL_error( state, "plugin permission denied: resource.precache" );
	const char *sound = luaL_checkstring( state, 1 );
	lua_pushboolean( state, LuaSafePrecacheSound( sound ) ? 1 : 0 );
	return 1;
}

static int LuaUtilEffect( lua_State *state )
{
	const char *name = luaL_optstring( state, 1, "" );
	if ( !name || !name[0] )
		return 0;

	CEffectData data;
	Vector origin = vec3_origin;
	QAngle angles = vec3_angle;
	CBaseEntity *owner = NULL;
	float scale = 1.0f;
	float mag = 1.0f;
	float radius = 0.0f;

	if ( lua_istable( state, 2 ) )
	{
		lua_getfield( state, 2, "_Origin" );     if ( !lua_isnil( state, -1 ) && LuaReadVector( state, -1, origin ) ) data.m_vOrigin = origin; lua_pop( state, 1 );
		lua_getfield( state, 2, "_Start" );      if ( !lua_isnil( state, -1 ) ) LuaReadVector( state, -1, data.m_vStart ); lua_pop( state, 1 );
		lua_getfield( state, 2, "_Normal" );     if ( !lua_isnil( state, -1 ) ) LuaReadVector( state, -1, data.m_vNormal ); lua_pop( state, 1 );
		lua_getfield( state, 2, "_Angles" );     if ( !lua_isnil( state, -1 ) ) { Vector a; if ( LuaReadVector( state, -1, a ) ) { angles.Init( a.x, a.y, a.z ); data.m_vAngles = angles; } } lua_pop( state, 1 );
		lua_getfield( state, 2, "_Scale" );      if ( lua_isnumber( state, -1 ) ) { scale = (float)lua_tonumber( state, -1 ); data.m_flScale = scale; } lua_pop( state, 1 );
		lua_getfield( state, 2, "_Magnitude" );  if ( lua_isnumber( state, -1 ) ) { mag = (float)lua_tonumber( state, -1 ); data.m_flMagnitude = mag; } lua_pop( state, 1 );
		lua_getfield( state, 2, "_Radius" );     if ( lua_isnumber( state, -1 ) ) { radius = (float)lua_tonumber( state, -1 ); data.m_flRadius = radius; } lua_pop( state, 1 );
		lua_getfield( state, 2, "_Flags" );      if ( lua_isnumber( state, -1 ) ) data.m_fFlags = (int)lua_tointeger( state, -1 ); lua_pop( state, 1 );
		lua_getfield( state, 2, "_Color" );      if ( lua_isnumber( state, -1 ) ) data.m_nColor = (unsigned char)lua_tointeger( state, -1 ); lua_pop( state, 1 );
		lua_getfield( state, 2, "_Attachment" ); if ( lua_isnumber( state, -1 ) ) data.m_nAttachmentIndex = (int)lua_tointeger( state, -1 ); lua_pop( state, 1 );
		lua_getfield( state, 2, "_SurfaceProp" );if ( lua_isnumber( state, -1 ) ) data.m_nSurfaceProp = (int)lua_tointeger( state, -1 ); lua_pop( state, 1 );
		lua_getfield( state, 2, "_DamageType" ); if ( lua_isnumber( state, -1 ) ) data.m_nDamageType = (int)lua_tointeger( state, -1 ); lua_pop( state, 1 );
		lua_getfield( state, 2, "_HitBox" );     if ( lua_isnumber( state, -1 ) ) data.m_nHitBox = (short)lua_tointeger( state, -1 ); lua_pop( state, 1 );
		lua_getfield( state, 2, "_Entity" );
		if ( !lua_isnil( state, -1 ) )
		{
			owner = LuaTryEntityPointer( state, -1 );
			if ( owner ) data.m_nEntIndex = owner->entindex();
		}
		lua_pop( state, 1 );
	}

	// Map GMod / M9K / BetaWeapons explosion effects to real Source visual explosions (doDamage=false so Lua BlastDamage is not doubled)
	if ( !Q_stricmp( name, "Explosion" ) || !Q_stricmp( name, "HelicopterMegaBomb" ) ||
	     Q_stristr( name, "explosion" ) || Q_stristr( name, "cinematicboom" ) || Q_stristr( name, "expld" ) )
	{
		int effMag = clamp( (int)( MAX( mag, scale * 50.0f ) ), 40, 200 );
		int effRad = clamp( (int)( radius > 32.0f ? radius : ( scale * 160.0f ) ), 120, 480 );
		ExplosionCreate( origin, angles, owner, effMag, effRad, false );
		DispatchEffect( "Sparks", data );
		return 0;
	}

	DispatchEffect( name, data );
	return 0;
}

static int LuaUtilDecal( lua_State *state )
{
	const char *decalName = luaL_optstring( state, 1, "" );
	Vector p1, p2;
	if ( !decalName || !decalName[0] || !LuaReadVector( state, 2, p1 ) || !LuaReadVector( state, 3, p2 ) )
		return 0;
	trace_t tr;
	UTIL_TraceLine( p1, p2, MASK_SOLID_BRUSHONLY, NULL, COLLISION_GROUP_NONE, &tr );
	if ( tr.DidHit() )
		UTIL_DecalTrace( &tr, decalName );
	return 0;
}

static CBaseCombatWeapon *LuaWeaponPointer( lua_State *state, int stackIndex )
{
	CBaseEntity *entity = LuaEntityPointer( state, stackIndex );
	return entity && entity->IsBaseCombatWeapon() ? entity->MyCombatWeaponPointer() : NULL;
}

static int LuaWeaponIsWeapon( lua_State *state )
{
	lua_pushboolean( state, LuaWeaponPointer( state, 1 ) ? 1 : 0 );
	return 1;
}

static int LuaWeaponGetOwner( lua_State *state )
{
	CBaseCombatWeapon *weapon = LuaWeaponPointer( state, 1 );
	if ( !weapon || !weapon->GetOwner() ) return 0;
	LuaPushEntity( state, weapon->GetOwner()->entindex() );
	return 1;
}

static int LuaWeaponGetClip1( lua_State *state )
{
	CBaseCombatWeapon *weapon = LuaWeaponPointer( state, 1 );
	if ( !weapon ) return 0;
	lua_pushinteger( state, weapon->Clip1() );
	return 1;
}

static int LuaWeaponSetClip1( lua_State *state )
{
	CBaseCombatWeapon *weapon = LuaWeaponPointer( state, 1 );
	if ( !weapon ) return 0;
	weapon->m_iClip1 = MAX( -1, (int)luaL_checkinteger( state, 2 ) );
	return 0;
}

static int LuaWeaponGetClip2( lua_State *state )
{
	CBaseCombatWeapon *weapon = LuaWeaponPointer( state, 1 );
	if ( !weapon ) return 0;
	lua_pushinteger( state, weapon->Clip2() );
	return 1;
}

static int LuaWeaponSetClip2( lua_State *state )
{
	CBaseCombatWeapon *weapon = LuaWeaponPointer( state, 1 );
	if ( !weapon ) return 0;
	weapon->m_iClip2 = MAX( -1, (int)luaL_checkinteger( state, 2 ) );
	return 0;
}

static int LuaWeaponGetMaxClip1( lua_State *state )
{
	CBaseCombatWeapon *weapon = LuaWeaponPointer( state, 1 );
	if ( !weapon ) return 0;
	lua_pushinteger( state, weapon->GetMaxClip1() );
	return 1;
}

static int LuaWeaponGetAmmoType( lua_State *state )
{
	CBaseCombatWeapon *weapon = LuaWeaponPointer( state, 1 );
	if ( !weapon ) return 0;
	lua_pushinteger( state, weapon->GetPrimaryAmmoType() );
	return 1;
}

static int LuaWeaponGetNextPrimaryAttack( lua_State *state )
{
	CBaseCombatWeapon *weapon = LuaWeaponPointer( state, 1 );
	if ( !weapon ) return 0;
	lua_pushnumber( state, weapon->m_flNextPrimaryAttack );
	return 1;
}

static int LuaWeaponGetNextSecondaryAttack( lua_State *state )
{
	CBaseCombatWeapon *weapon = LuaWeaponPointer( state, 1 );
	if ( !weapon ) return 0;
	lua_pushnumber( state, weapon->m_flNextSecondaryAttack );
	return 1;
}

static int LuaWeaponSetNextPrimaryAttack( lua_State *state )
{
	CBaseCombatWeapon *weapon = LuaWeaponPointer( state, 1 );
	if ( !weapon ) return 0;
	float delay = (float)luaL_checknumber( state, 2 );
	weapon->m_flNextPrimaryAttack = gpGlobals->curtime + MAX( 0.0f, delay );
	return 0;
}

static int LuaWeaponSetNextSecondaryAttack( lua_State *state )
{
	CBaseCombatWeapon *weapon = LuaWeaponPointer( state, 1 );
	if ( !weapon ) return 0;
	float delay = (float)luaL_checknumber( state, 2 );
	weapon->m_flNextSecondaryAttack = gpGlobals->curtime + MAX( 0.0f, delay );
	return 0;
}

static int LuaWeaponReload( lua_State *state )
{
	CBaseCombatWeapon *weapon = LuaWeaponPointer( state, 1 );
	if ( !weapon )
	{
		lua_pushboolean( state, 0 );
		return 1;
	}
	lua_pushboolean( state, weapon->Reload() ? 1 : 0 );
	return 1;
}

static int LuaWeaponFireBullets( lua_State *state )
{
	CBaseCombatWeapon *weapon = LuaWeaponPointer( state, 1 );
	CBasePlayer *owner = weapon ? ToBasePlayer( weapon->GetOwner() ) : NULL;
	if ( !weapon || !owner || !owner->IsAlive() )
	{
		lua_pushboolean( state, 0 );
		return 1;
	}

	int damage = (int)luaL_checkinteger( state, 2 );
	float distance = (float)luaL_optnumber( state, 3, 8192.0 );
	int shots = (int)luaL_optinteger( state, 4, 1 );
	float spread = (float)luaL_optnumber( state, 5, 0.0 );
	if ( damage <= 0 || distance <= 0.0f || shots <= 0 || spread < 0.0f )
		return luaL_error( state, "weapon:FireBullets received invalid values" );

	if ( weapon->UsesClipsForAmmo1() )
	{
		if ( weapon->Clip1() < shots )
		{
			lua_pushboolean( state, 0 );
			return 1;
		}
		weapon->m_iClip1 -= shots;
	}
	else if ( weapon->GetPrimaryAmmoType() >= 0 )
	{
		if ( owner->GetAmmoCount( weapon->GetPrimaryAmmoType() ) < shots )
		{
			lua_pushboolean( state, 0 );
			return 1;
		}
		owner->RemoveAmmo( shots, weapon->GetPrimaryAmmoType() );
	}

	Vector direction;
	AngleVectors( owner->EyeAngles(), &direction );
	Vector bulletSpread( spread, spread, spread );
	owner->FireBullets( shots, owner->Weapon_ShootPosition(), direction, bulletSpread,
		distance, weapon->GetPrimaryAmmoType(), 4, weapon->entindex(), -1, damage, owner, false, true );
	lua_pushboolean( state, 1 );
	return 1;
}
#endif

static int LuaEntityGetTeam( lua_State *state )
{
	CBaseEntity *entity = LuaEntityPointer( state, 1 );
	if ( !entity ) return 0;
	lua_pushinteger( state, entity->GetTeamNumber() );
	return 1;
}

static int LuaPlayerGetName( lua_State *state )
{
	CBasePlayer *player = ToBasePlayer( LuaEntityPointer( state, 1 ) );
	if ( !player ) return 0;
	lua_pushstring( state, player->GetPlayerName() );
	return 1;
}

static int LuaPlayerGetNetworkID( lua_State *state )
{
#ifdef CLIENT_DLL
	(void)state;
	return luaL_error( state, "player:network_id is server-only" );
#else
	CBasePlayer *player = ToBasePlayer( LuaEntityPointer( state, 1 ) );
	if ( !player ) return 0;
	lua_pushstring( state, player->GetNetworkIDString() );
	return 1;
#endif
}

static int LuaPlayerIsAlive( lua_State *state )
{
	CBasePlayer *player = ToBasePlayer( LuaEntityPointer( state, 1 ) );
	lua_pushboolean( state, player && player->IsAlive() );
	return 1;
}

static int LuaPlayerSetTeam( lua_State *state )
{
#ifdef CLIENT_DLL
	(void)state;
	return luaL_error( state, "player:set_team is server-only" );
#else
	CBasePlayer *player = ToBasePlayer( LuaEntityPointer( state, 1 ) );
	if ( !player ) return 0;
	player->ChangeTeam( (int)luaL_checkinteger( state, 2 ) );
	return 0;
#endif
}

static int LuaPlayerGive( lua_State *state )
{
#ifdef CLIENT_DLL
	(void)state;
	return luaL_error( state, "player:give is server-only" );
#else
	CBasePlayer *player = ToBasePlayer( LuaEntityPointer( state, 1 ) );
	const char *classname = luaL_checkstring( state, 2 );
	if ( !player ) return 0;
	CBaseEntity *item = NULL;
	if ( s_LuaServerManager && s_LuaServerManager->HasCustomDefinition( "weapon", classname ) )
	{
		item = CreateEntityByName( "lua_weapon" );
		if ( item )
		{
			CLuaWeaponEntity *pLuaItem = static_cast< CLuaWeaponEntity * >( item );
			pLuaItem->SetLuaDefinition( classname );
			item->SetLocalOrigin( player->GetLocalOrigin() );
			item->AddSpawnFlags( SF_NORESPAWN );
			pLuaItem->Precache();
			DispatchSpawn( item );
			if ( !item->IsMarkedForDeletion() )
			{
				pLuaItem->AssignUniqueSlotForPlayer( player );
				player->Weapon_Equip( pLuaItem );
			}
		}
	}
	else
		item = player->GiveNamedItem( classname );
	if ( !item ) return 0;
	LuaPushEntity( state, item->entindex() );
	return 1;
#endif
}

static int LuaPlayerGet( lua_State *state )
{
	int index = (int)luaL_checkinteger( state, 1 );
	if ( index < 1 || !gpGlobals || index > gpGlobals->maxClients || !UTIL_PlayerByIndex( index ) )
		return 0;
	LuaPushEntity( state, index );
	return 1;
}

static int LuaPlayerAll( lua_State *state )
{
	lua_newtable( state );
	int resultIndex = 1;
	for ( int index = 1; gpGlobals && index <= gpGlobals->maxClients; ++index )
	{
		if ( !UTIL_PlayerByIndex( index ) )
			continue;
		LuaPushEntity( state, index );
		lua_rawseti( state, -2, resultIndex++ );
	}
	return 1;
}

static int LuaGameMap( lua_State *state )
{
	lua_pushstring( state, IGameSystem::MapName() ? IGameSystem::MapName() : "" );
	return 1;
}

static int LuaGameTime( lua_State *state )
{
	lua_pushnumber( state, gpGlobals ? gpGlobals->curtime : 0.0f );
	return 1;
}

static int LuaGameFrameTime( lua_State *state )
{
	lua_pushnumber( state, gpGlobals ? gpGlobals->frametime : 0.0f );
	return 1;
}

static int LuaGameTick( lua_State *state )
{
	lua_pushinteger( state, gpGlobals ? gpGlobals->tickcount : 0 );
	return 1;
}

static int LuaGameMaxClients( lua_State *state )
{
	lua_pushinteger( state, gpGlobals ? gpGlobals->maxClients : 0 );
	return 1;
}

static int LuaGameGravity( lua_State *state )
{
	ConVarRef gravity( "sv_gravity", true );
	lua_pushnumber( state, gravity.IsValid() ? gravity.GetFloat() : 600.0f );
	return 1;
}

// Exact hl2box / GMod game.AddAmmoType(tbl): registers custom ammo directly into CAmmoDef!
static int LuaGameAddAmmoType( lua_State *state )
{
	if ( !lua_istable( state, 1 ) )
		return 0;
	lua_getfield( state, 1, "name" );
	const char *pszName = lua_isstring( state, -1 ) ? lua_tostring( state, -1 ) : NULL;
	if ( !pszName || !pszName[0] )
	{
		lua_pop( state, 1 );
		return 0;
	}
	CAmmoDef *pAmmoDef = GetAmmoDef();
	if ( pAmmoDef && pAmmoDef->Index( pszName ) < 0 )
	{
		auto getInt = [&]( const char *k, int def ) -> int {
			lua_getfield( state, 1, k );
			int v = lua_isnumber( state, -1 ) ? (int)lua_tointeger( state, -1 ) : def;
			lua_pop( state, 1 );
			return v;
		};
		auto getFlt = [&]( const char *k, float def ) -> float {
			lua_getfield( state, 1, k );
			float v = lua_isnumber( state, -1 ) ? (float)lua_tonumber( state, -1 ) : def;
			lua_pop( state, 1 );
			return v;
		};
		int dmgType  = getInt( "dmgtype", DMG_BULLET );
		int tracer   = getInt( "tracer", TRACER_LINE );
		int plrDmg   = getInt( "plydmg", 0 );
		int npcDmg   = getInt( "npcdmg", 0 );
		int maxCarry = getInt( "maxcarry", 120 );
		float force  = getFlt( "force", 1000.0f );
		int flags    = getInt( "flags", 0 );
		int minSpl   = getInt( "minsplash", 4 );
		int maxSpl   = getInt( "maxsplash", 8 );
		char *nameCopy = new char[ strlen( pszName ) + 1 ];
		Q_strcpy( nameCopy, pszName );
		pAmmoDef->AddAmmoType( nameCopy, dmgType, tracer, plrDmg, npcDmg, maxCarry, force, flags, minSpl, maxSpl );
	}
	lua_pop( state, 1 );
	return 0;
}

static int LuaEntityGetFlags( lua_State *state )
{
	CBaseEntity *entity = LuaEntityPointer( state, 1 );
	if ( !entity ) return 0;
	lua_pushinteger( state, entity->GetFlags() );
	return 1;
}

static int LuaEntityIsNoDraw( lua_State *state )
{
	CBaseEntity *entity = LuaEntityPointer( state, 1 );
	lua_pushboolean( state, entity && entity->IsEffectActive( EF_NODRAW ) );
	return 1;
}

static int LuaEntitySetNoDraw( lua_State *state )
{
	CBaseEntity *entity = LuaEntityPointer( state, 1 );
	bool hidden = lua_toboolean( state, 2 ) != 0;
	if ( !entity )
	{
		lua_pushboolean( state, 0 );
		return 1;
	}
	if ( hidden )
		entity->AddEffects( EF_NODRAW );
	else
		entity->RemoveEffects( EF_NODRAW );
	lua_pushboolean( state, 1 );
	return 1;
}

static int LuaEntityGetBounds( lua_State *state )
{
	CBaseEntity *entity = LuaEntityPointer( state, 1 );
	if ( !entity ) return 0;
	Vector mins;
	Vector maxs;
	entity->CollisionProp()->WorldSpaceAABB( &mins, &maxs );
	LuaPushVector( state, mins );
	LuaPushVector( state, maxs );
	return 2;
}

static int LuaEntityGetMoveType( lua_State *state )
{
	CBaseEntity *entity = LuaEntityPointer( state, 1 );
	if ( !entity ) return 0;
	lua_pushinteger( state, entity->GetMoveType() );
	return 1;
}

static int LuaEntitySetMoveType( lua_State *state )
{
	CBaseEntity *entity = LuaEntityPointer( state, 1 );
	int moveType = (int)luaL_checkinteger( state, 2 );
	if ( !entity )
	{
		lua_pushboolean( state, 0 );
		return 1;
	}
	if ( moveType < MOVETYPE_NONE || moveType > MOVETYPE_LAST )
		return luaL_error( state, "invalid entity move type" );
	entity->SetMoveType( (MoveType_t)moveType );
	lua_pushboolean( state, 1 );
	return 1;
}

static int LuaEntitySetSolid( lua_State *state )
{
	CBaseEntity *entity = LuaEntityPointer( state, 1 );
	int solid = (int)luaL_checkinteger( state, 2 );
	if ( !entity )
	{
		lua_pushboolean( state, 0 );
		return 1;
	}
	if ( solid < SOLID_NONE || solid >= SOLID_LAST )
		return luaL_error( state, "invalid entity solid type" );
#ifndef CLIENT_DLL
	if ( solid == SOLID_CUSTOM && entity->VPhysicsGetObject() != NULL )
		solid = SOLID_VPHYSICS;
#endif
	entity->SetSolid( (SolidType_t)solid );
	lua_pushboolean( state, 1 );
	return 1;
}

static int LuaEntitySetCollisionBounds( lua_State *state )
{
	CBaseEntity *entity = LuaEntityPointer( state, 1 );
	Vector mins;
	Vector maxs;
	if ( !entity || !LuaReadVector( state, 2, mins ) || !LuaReadVector( state, 3, maxs ) )
		return luaL_error( state, "entity:SetCollisionBounds expects mins and maxs vectors" );
	entity->SetCollisionBounds( mins, maxs );
	lua_pushboolean( state, 1 );
	return 1;
}

static int LuaEntityGetOwner( lua_State *state )
{
	CBaseEntity *entity = LuaEntityPointer( state, 1 );
	CBaseEntity *owner = entity ? entity->GetOwnerEntity() : NULL;
	if ( !owner ) return 0;
	LuaPushEntity( state, owner->entindex() );
	return 1;
}

static int LuaEntitySetOwner( lua_State *state )
{
	CBaseEntity *entity = LuaEntityPointer( state, 1 );
	CBaseEntity *owner = lua_isuserdata( state, 2 ) ? LuaEntityPointer( state, 2 ) : NULL;
	if ( !entity )
	{
		lua_pushboolean( state, 0 );
		return 1;
	}
	entity->SetOwnerEntity( owner );
	lua_pushboolean( state, 1 );
	return 1;
}

static int LuaEntitySetParent( lua_State *state )
{
	CBaseEntity *entity = LuaEntityPointer( state, 1 );
	CBaseEntity *parent = lua_isuserdata( state, 2 ) ? LuaEntityPointer( state, 2 ) : NULL;
	int attachment = (int)luaL_optinteger( state, 3, -1 );
	if ( !entity )
	{
		lua_pushboolean( state, 0 );
		return 1;
	}
	entity->SetParent( parent, attachment );
	lua_pushboolean( state, 1 );
	return 1;
}

static int LuaEntityEmitSound( lua_State *state )
{
	CBaseEntity *entity = LuaEntityPointer( state, 1 );
	const char *sound = luaL_checkstring( state, 2 );
	if ( !entity || !sound || !sound[0] )
	{
		lua_pushboolean( state, 0 );
		return 1;
	}
	char resolvedBuf[256];
	Q_strncpy( resolvedBuf, sound, sizeof( resolvedBuf ) );
	lua_getglobal( state, "__gmod_resolve_sound" );
	if ( lua_isfunction( state, -1 ) )
	{
		lua_pushstring( state, sound );
		if ( lua_pcall( state, 1, 1, 0 ) == 0 && lua_isstring( state, -1 ) && lua_tostring( state, -1 )[0] )
			Q_strncpy( resolvedBuf, lua_tostring( state, -1 ), sizeof( resolvedBuf ) );
		lua_pop( state, 1 );
	}
	else
	{
		lua_pop( state, 1 );
	}
#ifndef CLIENT_DLL
	LuaSafePrecacheSound( resolvedBuf );
#endif
	entity->EmitSound( resolvedBuf );
	lua_pushboolean( state, 1 );
	return 1;
}

static int LuaEntitySetColor( lua_State *state )
{
	CBaseEntity *entity = LuaEntityPointer( state, 1 );
	int red = (int)luaL_checkinteger( state, 2 );
	int green = (int)luaL_checkinteger( state, 3 );
	int blue = (int)luaL_checkinteger( state, 4 );
	int alpha = (int)luaL_optinteger( state, 5, 255 );
	if ( !entity )
	{
		lua_pushboolean( state, 0 );
		return 1;
	}
	entity->SetRenderColor( (byte)clamp( red, 0, 255 ), (byte)clamp( green, 0, 255 ),
		(byte)clamp( blue, 0, 255 ), (byte)clamp( alpha, 0, 255 ) );
	lua_pushboolean( state, 1 );
	return 1;
}

static int LuaEntityGetColor( lua_State *state )
{
	CBaseEntity *entity = LuaEntityPointer( state, 1 );
	if ( !entity ) return 0;
	color32 color = entity->GetRenderColor();
	lua_newtable( state );
	lua_pushinteger( state, color.r ); lua_setfield( state, -2, "r" );
	lua_pushinteger( state, color.g ); lua_setfield( state, -2, "g" );
	lua_pushinteger( state, color.b ); lua_setfield( state, -2, "b" );
	lua_pushinteger( state, color.a ); lua_setfield( state, -2, "a" );
	return 1;
}

static int LuaEntitySetRenderMode( lua_State *state )
{
	CBaseEntity *entity = LuaEntityPointer( state, 1 );
	int mode = (int)luaL_checkinteger( state, 2 );
	if ( !entity )
	{
		lua_pushboolean( state, 0 );
		return 1;
	}
	entity->SetRenderMode( (RenderMode_t)mode );
	lua_pushboolean( state, 1 );
	return 1;
}

static int LuaEntityGetRenderMode( lua_State *state )
{
	CBaseEntity *entity = LuaEntityPointer( state, 1 );
	if ( !entity ) return 0;
	lua_pushinteger( state, entity->GetRenderMode() );
	return 1;
}

static int LuaEntityGetElasticity( lua_State *state )
{
	CBaseEntity *entity = LuaEntityPointer( state, 1 );
	if ( !entity ) return 0;
	lua_pushnumber( state, entity->GetElasticity() );
	return 1;
}

static int LuaEntitySetElasticity( lua_State *state )
{
#ifdef CLIENT_DLL
	(void)state;
	return luaL_error( state, "entity:SetElasticity is server-only" );
#else
	CBaseEntity *entity = LuaEntityPointer( state, 1 );
	float elasticity = (float)luaL_checknumber( state, 2 );
	if ( !entity )
	{
		lua_pushboolean( state, 0 );
		return 1;
	}
	entity->SetElasticity( elasticity );
	lua_pushboolean( state, 1 );
	return 1;
#endif
}

static int LuaEntityGetNumBodyGroups( lua_State *state )
{
	CBaseAnimating *entity = dynamic_cast< CBaseAnimating * >( LuaEntityPointer( state, 1 ) );
	if ( !entity ) return 0;
	lua_pushinteger( state, entity->GetNumBodyGroups() );
	return 1;
}

static int LuaEntityLookupAttachment( lua_State *state )
{
	CBaseAnimating *entity = dynamic_cast< CBaseAnimating * >( LuaEntityPointer( state, 1 ) );
	const char *name = luaL_checkstring( state, 2 );
	if ( !entity ) return 0;
	lua_pushinteger( state, entity->LookupAttachment( name ) );
	return 1;
}

static int LuaEntityGetAttachment( lua_State *state )
{
	CBaseAnimating *entity = dynamic_cast< CBaseAnimating * >( LuaEntityPointer( state, 1 ) );
	int attachment = (int)luaL_checkinteger( state, 2 );
	Vector origin;
	QAngle angles;
	if ( !entity || attachment <= 0 || !entity->GetAttachment( attachment, origin, angles ) )
	{
		lua_pushnil( state );
		return 1;
	}
	LuaPushVector( state, origin );
	Vector angleVector( angles.x, angles.y, angles.z );
	LuaPushVector( state, angleVector );
	return 2;
}

static int LuaEntityGetSequence( lua_State *state )
{
	CBaseAnimating *entity = dynamic_cast< CBaseAnimating * >( LuaEntityPointer( state, 1 ) );
	if ( !entity ) return 0;
	lua_pushinteger( state, entity->GetSequence() );
	return 1;
}

static int LuaEntitySetSequence( lua_State *state )
{
	CBaseAnimating *entity = dynamic_cast< CBaseAnimating * >( LuaEntityPointer( state, 1 ) );
	int sequence = (int)luaL_checkinteger( state, 2 );
	if ( !entity )
	{
		lua_pushboolean( state, 0 );
		return 1;
	}
	entity->ResetSequence( sequence );
	lua_pushboolean( state, 1 );
	return 1;
}

static int LuaEntityLookupSequence( lua_State *state )
{
	CBaseAnimating *entity = dynamic_cast< CBaseAnimating * >( LuaEntityPointer( state, 1 ) );
	const char *name = luaL_checkstring( state, 2 );
	if ( !entity ) return 0;
	lua_pushinteger( state, entity->LookupSequence( name ) );
	return 1;
}

static int LuaEntitySetPlaybackRate( lua_State *state )
{
	CBaseAnimating *entity = dynamic_cast< CBaseAnimating * >( LuaEntityPointer( state, 1 ) );
	float rate = (float)luaL_checknumber( state, 2 );
	if ( !entity )
	{
		lua_pushboolean( state, 0 );
		return 1;
	}
	entity->SetPlaybackRate( rate );
	lua_pushboolean( state, 1 );
	return 1;
}

static int LuaEntitySetGroundSpeed( lua_State *state )
{
#ifdef CLIENT_DLL
	(void)state;
	return luaL_error( state, "entity:SetGroundSpeed is server-only" );
#else
	CBaseAnimating *entity = dynamic_cast< CBaseAnimating * >( LuaEntityPointer( state, 1 ) );
	float speed = (float)luaL_checknumber( state, 2 );
	if ( !entity )
	{
		lua_pushboolean( state, 0 );
		return 1;
	}
	if ( speed < 0.0f || !IsFinite( speed ) )
		return luaL_error( state, "entity:SetGroundSpeed expects a finite non-negative speed" );
	entity->m_flGroundSpeed = clamp( speed, 0.0f, 4096.0f );
	lua_pushboolean( state, 1 );
	return 1;
#endif
}

static int LuaEntityGetGroundSpeed( lua_State *state )
{
#ifdef CLIENT_DLL
	(void)state;
	return luaL_error( state, "entity:GetGroundSpeed is server-only" );
#else
	CBaseAnimating *entity = dynamic_cast< CBaseAnimating * >( LuaEntityPointer( state, 1 ) );
	if ( !entity ) return 0;
	lua_pushnumber( state, entity->m_flGroundSpeed );
	return 1;
#endif
}

#ifndef CLIENT_DLL
static CAI_BaseNPC *LuaNPCPointer( lua_State *state, int stackIndex )
{
	CBaseEntity *entity = LuaEntityPointer( state, stackIndex );
	return entity ? entity->MyNPCPointer() : NULL;
}

static int LuaNPCGetEnemy( lua_State *state )
{
	CAI_BaseNPC *npc = LuaNPCPointer( state, 1 );
	if ( !npc || !npc->GetEnemy() ) return 0;
	LuaPushEntity( state, npc->GetEnemy()->entindex() );
	return 1;
}

static int LuaNPCSetEnemy( lua_State *state )
{
	CAI_BaseNPC *npc = LuaNPCPointer( state, 1 );
	CBaseEntity *enemy = lua_isuserdata( state, 2 ) ? LuaEntityPointer( state, 2 ) : NULL;
	if ( !npc )
	{
		lua_pushboolean( state, 0 );
		return 1;
	}
	npc->SetEnemy( enemy );
	lua_pushboolean( state, 1 );
	return 1;
}

static int LuaNPCSetSchedule( lua_State *state )
{
	CAI_BaseNPC *npc = LuaNPCPointer( state, 1 );
	int schedule = (int)luaL_checkinteger( state, 2 );
	if ( !npc )
	{
		lua_pushboolean( state, 0 );
		return 1;
	}
	lua_pushboolean( state, npc->SetSchedule( schedule ) ? 1 : 0 );
	return 1;
}

static int LuaNPCClearSchedule( lua_State *state )
{
	CAI_BaseNPC *npc = LuaNPCPointer( state, 1 );
	if ( !npc )
	{
		lua_pushboolean( state, 0 );
		return 1;
	}
	npc->ClearSchedule( "lua" );
	lua_pushboolean( state, 1 );
	return 1;
}

static int LuaNPCSetCondition( lua_State *state )
{
	CAI_BaseNPC *npc = LuaNPCPointer( state, 1 );
	int condition = (int)luaL_checkinteger( state, 2 );
	if ( !npc )
	{
		lua_pushboolean( state, 0 );
		return 1;
	}
	npc->SetCondition( condition );
	lua_pushboolean( state, 1 );
	return 1;
}
#endif

static int LuaPlayerGetButtons( lua_State *state )
{
	CBasePlayer *player = ToBasePlayer( LuaEntityPointer( state, 1 ) );
	if ( !player ) return 0;
	lua_pushinteger( state, player->m_nButtons );
	return 1;
}

static int LuaPlayerGetMaxSpeed( lua_State *state )
{
	CBasePlayer *player = ToBasePlayer( LuaEntityPointer( state, 1 ) );
	if ( !player ) return 0;
	lua_pushnumber( state, player->MaxSpeed() );
	return 1;
}

static int LuaPlayerSetMaxSpeed( lua_State *state )
{
#ifdef CLIENT_DLL
	(void)state;
	return luaL_error( state, "player:set_max_speed is server-only" );
#else
	CBasePlayer *player = ToBasePlayer( LuaEntityPointer( state, 1 ) );
	if ( !player ) return 0;
	float speed = (float)luaL_checknumber( state, 2 );
	if ( !IsFinite( speed ) || speed < 0.0f )
		return luaL_error( state, "player:set_max_speed expects a finite non-negative number" );
	player->SetMaxSpeed( clamp( speed, 0.0f, 4096.0f ) );
	return 0;
#endif
}

static int LuaPlayerIsGrounded( lua_State *state )
{
	CBasePlayer *player = ToBasePlayer( LuaEntityPointer( state, 1 ) );
	lua_pushboolean( state, player && player->GetGroundEntity() != NULL );
	return 1;
}

static int LuaPlayerGetGroundEntity( lua_State *state )
{
	CBasePlayer *player = ToBasePlayer( LuaEntityPointer( state, 1 ) );
	if ( !player || !player->GetGroundEntity() )
		return 0;
	LuaPushEntity( state, player->GetGroundEntity()->entindex() );
	return 1;
}

static int LuaPlayerGetVerticalVelocity( lua_State *state )
{
	CBasePlayer *player = ToBasePlayer( LuaEntityPointer( state, 1 ) );
	if ( !player ) return 0;
	lua_pushnumber( state, player->GetAbsVelocity().z );
	return 1;
}

static int LuaPlayerGetFallSpeed( lua_State *state )
{
	CBasePlayer *player = ToBasePlayer( LuaEntityPointer( state, 1 ) );
	if ( !player ) return 0;
	float fallSpeed = player->GetGroundEntity() ? 0.0f : -player->GetAbsVelocity().z;
	lua_pushnumber( state, MAX( 0.0f, fallSpeed ) );
	return 1;
}

static int LuaPlayerGetLaggedMovementValue( lua_State *state )
{
	CBasePlayer *player = ToBasePlayer( LuaEntityPointer( state, 1 ) );
	if ( !player ) return 0;
	lua_pushnumber( state, player->GetLaggedMovementValue() );
	return 1;
}

static int LuaPlayerSetLaggedMovementValue( lua_State *state )
{
#ifdef CLIENT_DLL
	(void)state;
	return luaL_error( state, "player:set_lagged_movement_value is server-only" );
#else
	CBasePlayer *player = ToBasePlayer( LuaEntityPointer( state, 1 ) );
	if ( !player ) return 0;
	float value = (float)luaL_checknumber( state, 2 );
	if ( !IsFinite( value ) || value < 0.0f )
		return luaL_error( state, "player:set_lagged_movement_value expects a finite non-negative number" );
	player->SetLaggedMovementValue( clamp( value, 0.0f, 4.0f ) );
	return 0;
#endif
}

static int LuaPlayerGetWaterLevel( lua_State *state )
{
	CBaseEntity *entity = LuaEntityPointer( state, 1 );
	lua_pushinteger( state, entity ? entity->GetWaterLevel() : 0 );
	return 1;
}

static int LuaPlayerGetEyeAngles( lua_State *state )
{
	CBasePlayer *player = ToBasePlayer( LuaEntityPointer( state, 1 ) );
	if ( !player ) return 0;
	const QAngle &angles = player->EyeAngles();
	float value[3] = { angles.x, angles.y, angles.z };
	LuaPushTriple( state, value );
	return 1;
}

static int LuaPlayerGetEyePos( lua_State *state )
{
	CBasePlayer *player = ToBasePlayer( LuaEntityPointer( state, 1 ) );
	if ( !player ) return 0;
	LuaPushVector( state, player->EyePosition() );
	return 1;
}

static int LuaPlayerEyeTrace( lua_State *state )
{
#ifdef CLIENT_DLL
	(void)state;
	return luaL_error( state, "Player:EyeTrace is server-only" );
#else
	CBasePlayer *player = ToBasePlayer( LuaEntityPointer( state, 1 ) );
	if ( !player ) return 0;
	float distance = (float)luaL_optnumber( state, 2, 8192.0f );
	if ( distance <= 0.0f )
		return luaL_error( state, "Player:EyeTrace distance must be positive" );
	Vector direction;
	AngleVectors( player->EyeAngles(), &direction );
	trace_t trace;
	UTIL_TraceLine( player->EyePosition(), player->EyePosition() + direction * distance,
		MASK_SHOT, player, COLLISION_GROUP_NONE, &trace );
	lua_newtable( state );
	lua_pushboolean( state, trace.DidHit() ? 1 : 0 ); lua_setfield( state, -2, "Hit" );
	lua_pushnumber( state, trace.fraction ); lua_setfield( state, -2, "Fraction" );
	LuaPushVector( state, trace.endpos ); lua_setfield( state, -2, "HitPos" );
	LuaPushVector( state, trace.plane.normal ); lua_setfield( state, -2, "HitNormal" );
	lua_pushinteger( state, trace.hitgroup ); lua_setfield( state, -2, "HitGroup" );
	if ( trace.m_pEnt ) LuaPushEntity( state, trace.m_pEnt->entindex() );
	else lua_pushnil( state );
	lua_setfield( state, -2, "Entity" );
	return 1;
#endif
}

static int LuaPlayerGetUserID( lua_State *state )
{
	CBasePlayer *player = ToBasePlayer( LuaEntityPointer( state, 1 ) );
	if ( !player ) return 0;
#ifdef CLIENT_DLL
	// The client does not own the authoritative userid table.
	lua_pushinteger( state, player->entindex() );
#else
	lua_pushinteger( state, player->GetUserID() );
#endif
	return 1;
}

static int LuaPlayerJump( lua_State *state )
{
#ifdef CLIENT_DLL
	(void)state;
	return luaL_error( state, "player:jump is server-only" );
#else
	CBasePlayer *player = ToBasePlayer( LuaEntityPointer( state, 1 ) );
	if ( !player || !player->IsAlive() || player->GetGroundEntity() == NULL )
	{
		lua_pushboolean( state, 0 );
		return 1;
	}

	ConVarRef gravity( "sv_gravity", true );
	bool hasCustomHeight = !lua_isnoneornil( state, 2 );
	float jumpHeight = (float)luaL_optnumber( state, 2, GAMEMOVEMENT_JUMP_HEIGHT );
	if ( jumpHeight <= 0.0f )
		return luaL_error( state, "player:jump height must be greater than zero" );
	float jumpSpeed = hasCustomHeight ?
		sqrtf( 2.0f * ( gravity.IsValid() ? gravity.GetFloat() : 600.0f ) * jumpHeight ) :
		GetGameMovementJumpImpulse();
	Vector velocity = player->GetAbsVelocity();
	velocity.z = jumpSpeed;
	player->SetGroundEntity( NULL );
	player->SetAbsVelocity( velocity );
	lua_pushboolean( state, 1 );
	return 1;
#endif
}

static int LuaPlayerSpawn( lua_State *state )
{
#ifdef CLIENT_DLL
	CBaseEntity *ent = LuaEntityPointer( state, 1 );
	if ( ent ) ent->Spawn();
	lua_pushboolean( state, ent != NULL );
	return 1;
#else
	CBaseEntity *ent = LuaEntityPointer( state, 1 );
	if ( !ent )
	{
		lua_pushboolean( state, 0 );
		return 1;
	}
	if ( ent->IsPlayer() )
		ent->Spawn();
	else
		DispatchSpawn( ent );
	lua_pushboolean( state, 1 );
	return 1;
#endif
}

static int LuaPlayerKill( lua_State *state )
{
#ifdef CLIENT_DLL
	(void)state;
	return luaL_error( state, "Player:Kill is server-only" );
#else
	CBasePlayer *player = ToBasePlayer( LuaEntityPointer( state, 1 ) );
	if ( !player )
	{
		lua_pushboolean( state, 0 );
		return 1;
	}
	player->CommitSuicide( false, true );
	lua_pushboolean( state, 1 );
	return 1;
#endif
}

static int LuaPlayerChatPrint( lua_State *state )
{
#ifdef CLIENT_DLL
	(void)state;
	return luaL_error( state, "Player:ChatPrint is server-only" );
#else
	CBasePlayer *player = ToBasePlayer( LuaEntityPointer( state, 1 ) );
	const char *message = luaL_checkstring( state, 2 );
	if ( !player )
	{
		lua_pushboolean( state, 0 );
		return 1;
	}
	ClientPrint( player, HUD_PRINTTALK, message );
	lua_pushboolean( state, 1 );
	return 1;
#endif
}

static int LuaChatSend( lua_State *state )
{
#ifdef CLIENT_DLL
	(void)state;
	return luaL_error( state, "chat.send is server-only" );
#else
	CBasePlayer *player = ToBasePlayer( LuaEntityPointer( state, 1 ) );
	const char *message = luaL_checkstring( state, 2 );
	if ( !player )
	{
		lua_pushboolean( state, 0 );
		return 1;
	}
	ClientPrint( player, HUD_PRINTTALK, message );
	lua_pushboolean( state, 1 );
	return 1;
#endif
}

static int LuaChatBroadcast( lua_State *state )
{
#ifdef CLIENT_DLL
	(void)state;
	return luaL_error( state, "chat.broadcast is server-only" );
#else
	if ( s_LuaServerManager && !s_LuaServerManager->HasPermission( "chat.broadcast" ) )
		return luaL_error( state, "plugin permission denied: chat.broadcast" );
	const char *message = luaL_checkstring( state, 1 );
	CBasePlayer *sender = NULL;
	if ( lua_gettop( state ) >= 2 && !lua_isnil( state, 2 ) )
		sender = ToBasePlayer( LuaEntityPointer( state, 2 ) );
	UTIL_SayTextAll( message, sender, true );
	lua_pushboolean( state, 1 );
	return 1;
#endif
}

static int LuaChatSystem( lua_State *state )
{
#ifdef CLIENT_DLL
	(void)state;
	return luaL_error( state, "chat.system is server-only" );
#else
	if ( s_LuaServerManager && !s_LuaServerManager->HasPermission( "chat.broadcast" ) )
		return luaL_error( state, "plugin permission denied: chat.broadcast" );
	UTIL_ClientPrintAll( HUD_PRINTTALK, luaL_checkstring( state, 1 ) );
	return 0;
#endif
}

static int LuaPlayerGetMaxHealth( lua_State *state )
{
	CBasePlayer *player = ToBasePlayer( LuaEntityPointer( state, 1 ) );
	if ( !player ) return 0;
	lua_pushinteger( state, player->GetMaxHealth() );
	return 1;
}

static int LuaPlayerSetMaxHealth( lua_State *state )
{
#ifdef CLIENT_DLL
	(void)state;
	return luaL_error( state, "Player:SetMaxHealth is server-only" );
#else
	CBasePlayer *player = ToBasePlayer( LuaEntityPointer( state, 1 ) );
	int maxHealth = (int)luaL_checkinteger( state, 2 );
	if ( !player || maxHealth <= 0 )
	{
		lua_pushboolean( state, 0 );
		return 1;
	}
	player->m_iMaxHealth = maxHealth;
	if ( player->GetHealth() > maxHealth )
		player->SetHealth( maxHealth );
	lua_pushboolean( state, 1 );
	return 1;
#endif
}

static int LuaPlayerGetArmor( lua_State *state )
{
#ifdef CLIENT_DLL
	(void)state;
	return luaL_error( state, "Player:Armor is server-only" );
#else
	CBasePlayer *player = ToBasePlayer( LuaEntityPointer( state, 1 ) );
	if ( !player ) return 0;
	lua_pushinteger( state, player->ArmorValue() );
	return 1;
#endif
}

static int LuaPlayerSetArmor( lua_State *state )
{
#ifdef CLIENT_DLL
	(void)state;
	return luaL_error( state, "Player:SetArmor is server-only" );
#else
	CBasePlayer *player = ToBasePlayer( LuaEntityPointer( state, 1 ) );
	if ( !player ) return 0;
	player->SetArmorValue( (int)luaL_checkinteger( state, 2 ) );
	return 0;
#endif
}

static int LuaPlayerStripWeapons( lua_State *state )
{
#ifdef CLIENT_DLL
	(void)state;
	return luaL_error( state, "Player:StripWeapons is server-only" );
#else
	CBasePlayer *player = ToBasePlayer( LuaEntityPointer( state, 1 ) );
	if ( !player ) return 0;
	player->RemoveAllItems( true );
	return 0;
#endif
}

static int LuaPlayerGetActiveWeapon( lua_State *state )
{
	CBasePlayer *player = ToBasePlayer( LuaEntityPointer( state, 1 ) );
	CBaseCombatWeapon *weapon = player ? player->GetActiveWeapon() : NULL;
	if ( !weapon ) return 0;
	LuaPushEntity( state, weapon->entindex() );
	return 1;
}

#ifndef CLIENT_DLL
static int LuaPlayerGetWeapons( lua_State *state )
{
	CBasePlayer *player = ToBasePlayer( LuaEntityPointer( state, 1 ) );
	if ( !player ) return 0;
	lua_newtable( state );
	int resultIndex = 1;
	for ( int i = 0; i < player->WeaponCount(); ++i )
	{
		CBaseCombatWeapon *weapon = player->GetWeapon( i );
		if ( !weapon )
			continue;
		LuaPushEntity( state, weapon->entindex() );
		lua_rawseti( state, -2, resultIndex++ );
	}
	return 1;
}

static int LuaPlayerSelectWeapon( lua_State *state )
{
	CBasePlayer *player = ToBasePlayer( LuaEntityPointer( state, 1 ) );
	const char *classname = luaL_checkstring( state, 2 );
	if ( !player )
	{
		lua_pushboolean( state, 0 );
		return 1;
	}
	CBaseCombatWeapon *weapon = player->Weapon_OwnsThisType( classname );
	lua_pushboolean( state, weapon && player->Weapon_Switch( weapon ) );
	return 1;
}

static int LuaPlayerGetAmmo( lua_State *state )
{
	CBasePlayer *player = ToBasePlayer( LuaEntityPointer( state, 1 ) );
	if ( !player )
	{
		lua_pushinteger( state, 0 );
		return 1;
	}
	int ammoType = -1;
	if ( lua_type( state, 2 ) == LUA_TSTRING )
		ammoType = ResolveGModAmmoType( lua_tostring( state, 2 ) );
	else if ( lua_isnumber( state, 2 ) )
		ammoType = (int)lua_tointeger( state, 2 );
	int count = ( ammoType >= 0 ) ? player->GetAmmoCount( ammoType ) : 0;
	lua_pushinteger( state, count );
	return 1;
}

static int LuaPlayerGiveAmmo( lua_State *state )
{
	CBasePlayer *player = ToBasePlayer( LuaEntityPointer( state, 1 ) );
	int amount = (int)luaL_checkinteger( state, 2 );
	if ( !player ) return 0;
	int ammoType = ( lua_type( state, 3 ) == LUA_TSTRING )
		? ResolveGModAmmoType( lua_tostring( state, 3 ) )
		: (int)luaL_optinteger( state, 3, ResolveGModAmmoType( "AR2" ) );
	lua_pushinteger( state, player->GiveAmmo( MAX( 0, amount ), ammoType ) );
	return 1;
}

static int LuaPlayerGetShootPos( lua_State *state )
{
	CBasePlayer *player = ToBasePlayer( LuaEntityPointer( state, 1 ) );
	if ( !player ) return 0;
	LuaPushVector( state, player->Weapon_ShootPosition() );
	return 1;
}
#endif

static void LuaMapPushInfo( lua_State *state, const char *mapName )
{
	char bspPath[160];
	Q_snprintf( bspPath, sizeof( bspPath ), "maps/%s.bsp", mapName ? mapName : "" );
	lua_newtable( state );
	lua_pushstring( state, mapName ? mapName : "" );
	lua_setfield( state, -2, "name" );
	lua_pushstring( state, bspPath );
	lua_setfield( state, -2, "file" );

	const char *preview = NULL;
	char previewPath[192];
	const char *candidates[] =
	{
		"maps/%s.jpg",
		"maps/%s.png",
		"materials/maps/%s/preview.jpg",
		"materials/maps/%s/preview.png"
	};
	for ( int i = 0; i < ARRAYSIZE( candidates ); ++i )
	{
		Q_snprintf( previewPath, sizeof( previewPath ), candidates[i], mapName ? mapName : "" );
		if ( g_pFullFileSystem && g_pFullFileSystem->FileExists( previewPath, "MOD" ) )
		{
			preview = previewPath;
			break;
		}
	}
	if ( preview )
		lua_pushstring( state, preview );
	else
		lua_pushnil( state );
	lua_setfield( state, -2, "preview" );
}

static int LuaMapCurrent( lua_State *state )
{
	const char *levelName = "";
#ifdef CLIENT_DLL
	if ( engine )
		levelName = engine->GetLevelName();
#else
	if ( gpGlobals )
		levelName = STRING( gpGlobals->mapname );
#endif
	char mapName[128];
	Q_FileBase( levelName ? levelName : "", mapName, sizeof( mapName ) );
	LuaMapPushInfo( state, mapName );
	return 1;
}

static int LuaMapList( lua_State *state )
{
	lua_newtable( state );
	if ( !g_pFullFileSystem )
		return 1;

	FileFindHandle_t handle = FILESYSTEM_INVALID_FIND_HANDLE;
	const char *fileName = g_pFullFileSystem->FindFirstEx( "maps/*.bsp", "MOD", &handle );
	int resultIndex = 1;
	while ( fileName && resultIndex <= 256 )
	{
		if ( !g_pFullFileSystem->FindIsDirectory( handle ) )
		{
			char mapName[128];
			Q_FileBase( fileName, mapName, sizeof( mapName ) );
			LuaMapPushInfo( state, mapName );
			lua_rawseti( state, -2, resultIndex++ );
		}
		fileName = g_pFullFileSystem->FindNext( handle );
	}
	if ( handle != FILESYSTEM_INVALID_FIND_HANDLE )
		g_pFullFileSystem->FindClose( handle );
	return 1;
}

static int LuaEntityAll( lua_State *state )
{
	lua_newtable( state );
	int resultIndex = 1;
	for ( int index = 0; index < MAX_EDICTS; ++index )
	{
		if ( !CBaseEntity::Instance( index ) )
			continue;
		LuaPushEntity( state, index );
		lua_rawseti( state, -2, resultIndex++ );
	}
	return 1;
}

static int LuaEntityFindInSphere( lua_State *state )
{
	Vector center;
	if ( !LuaReadVector( state, 1, center ) )
		return luaL_error( state, "ents.FindInSphere expects a vector table" );
	float radius = (float)luaL_checknumber( state, 2 );
	if ( radius < 0.0f )
		return luaL_error( state, "ents.FindInSphere radius cannot be negative" );
	float radiusSqr = radius * radius;
	lua_newtable( state );
	int resultIndex = 1;
	for ( int index = 0; index < MAX_EDICTS; ++index )
	{
		CBaseEntity *entity = CBaseEntity::Instance( index );
		if ( !entity || ( entity->GetAbsOrigin() - center ).LengthSqr() > radiusSqr )
			continue;
		LuaPushEntity( state, index );
		lua_rawseti( state, -2, resultIndex++ );
	}
	return 1;
}

#ifndef CLIENT_DLL
static int LuaEntityFindByName( lua_State *state )
{
	const char *targetName = luaL_checkstring( state, 1 );
	lua_newtable( state );
	int resultIndex = 1;
	for ( int index = 0; index < MAX_EDICTS; ++index )
	{
		CBaseEntity *entity = CBaseEntity::Instance( index );
		if ( !entity || Q_stricmp( STRING( entity->GetEntityName() ), targetName ) )
			continue;
		LuaPushEntity( state, index );
		lua_rawseti( state, -2, resultIndex++ );
	}
	return 1;
}
#endif

static int LuaPlayerGetByID( lua_State *state )
{
	int userID = (int)luaL_checkinteger( state, 1 );
	for ( int index = 1; gpGlobals && index <= gpGlobals->maxClients; ++index )
	{
		CBasePlayer *player = UTIL_PlayerByIndex( index );
		if ( !player )
			continue;
#ifdef CLIENT_DLL
		if ( index == userID )
#else
		if ( player->GetUserID() == userID )
#endif
		{
			LuaPushEntity( state, index );
			return 1;
		}
	}
	return 0;
}

static int LuaHudMessage( lua_State *state )
{
	const char *message = luaL_checkstring( state, 1 );
#ifdef CLIENT_DLL
	char command[1024];
	Q_snprintf( command, sizeof( command ), "echo %s", message );
	if ( engine )
		engine->ClientCmd_Unrestricted( command );
#else
	int destination = (int)luaL_optinteger( state, 2, HUD_PRINTCENTER );
	if ( destination != HUD_PRINTCONSOLE && destination != HUD_PRINTNOTIFY &&
		destination != HUD_PRINTTALK && destination != HUD_PRINTCENTER )
		return luaL_error( state, "invalid HUD destination" );
	UTIL_ClientPrintAll( destination, message );
#endif
	return 0;
}

static int LuaHudShowFps( lua_State *state )
{
#ifdef CLIENT_DLL
	bool enabled = lua_toboolean( state, 1 ) != 0;
	if ( engine )
		engine->ClientCmd_Unrestricted( enabled ? "cl_showfps 1" : "cl_showfps 0" );
	return 0;
#else
	(void)state;
	return luaL_error( state, "hud.show_fps is client-only" );
#endif
}

static int LuaHudColorComponent( lua_State *state, int tableIndex, const char *field, int fallback )
{
	if ( !lua_istable( state, tableIndex ) )
		return fallback;
	lua_getfield( state, tableIndex, field );
	int value = lua_isnumber( state, -1 ) ? (int)lua_tointeger( state, -1 ) : fallback;
	lua_pop( state, 1 );
	return value;
}

static void LuaHudReadColor( lua_State *state, int index, int &r, int &g, int &b, int &a )
{
	r = LuaHudColorComponent( state, index, "r", 255 );
	g = LuaHudColorComponent( state, index, "g", 255 );
	b = LuaHudColorComponent( state, index, "b", 255 );
	a = LuaHudColorComponent( state, index, "a", 255 );
}

static int LuaHudCreateText( lua_State *state )
{
#ifdef CLIENT_DLL
	const char *id = luaL_checkstring( state, 1 );
	int x = (int)luaL_checkinteger( state, 2 );
	int y = (int)luaL_checkinteger( state, 3 );
	const char *text = luaL_optstring( state, 4, "" );
	int size = (int)luaL_optinteger( state, 5, 20 );
	int r, g, b, a;
	LuaHudReadColor( state, 6, r, g, b, a );
	LuaHudCreateText( id, x, y, text, size, r, g, b, a );
	return 0;
#else
	(void)state;
	return luaL_error( state, "hud.create_text is client-only" );
#endif
}

static int LuaHudCreateRect( lua_State *state )
{
#ifdef CLIENT_DLL
	const char *id = luaL_checkstring( state, 1 );
	int x = (int)luaL_checkinteger( state, 2 );
	int y = (int)luaL_checkinteger( state, 3 );
	int wide = (int)luaL_checkinteger( state, 4 );
	int tall = (int)luaL_checkinteger( state, 5 );
	int r, g, b, a;
	LuaHudReadColor( state, 6, r, g, b, a );
	LuaHudCreateRect( id, x, y, wide, tall, r, g, b, a );
	return 0;
#else
	(void)state;
	return luaL_error( state, "hud.create_rect is client-only" );
#endif
}

static int LuaHudCreateImage( lua_State *state )
{
#ifdef CLIENT_DLL
	const char *id = luaL_checkstring( state, 1 );
	int x = (int)luaL_checkinteger( state, 2 );
	int y = (int)luaL_checkinteger( state, 3 );
	int wide = (int)luaL_checkinteger( state, 4 );
	int tall = (int)luaL_checkinteger( state, 5 );
	const char *file = luaL_checkstring( state, 6 );
	int r, g, b, a;
	LuaHudReadColor( state, 7, r, g, b, a );
	LuaHudCreateImage( id, x, y, wide, tall, file, r, g, b, a );
	return 0;
#else
	(void)state;
	return luaL_error( state, "hud.create_image is client-only" );
#endif
}

static int LuaHudSetText( lua_State *state )
{
#ifdef CLIENT_DLL
	LuaHudSetText( luaL_checkstring( state, 1 ), luaL_checkstring( state, 2 ) );
	return 0;
#else
	(void)state;
	return luaL_error( state, "hud.set_text is client-only" );
#endif
}

static int LuaHudSetPosition( lua_State *state )
{
#ifdef CLIENT_DLL
	LuaHudSetPosition( luaL_checkstring( state, 1 ), (int)luaL_checkinteger( state, 2 ),
		(int)luaL_checkinteger( state, 3 ) );
	return 0;
#else
	(void)state;
	return luaL_error( state, "hud.set_pos is client-only" );
#endif
}

static int LuaHudSetColor( lua_State *state )
{
#ifdef CLIENT_DLL
	int r, g, b, a;
	LuaHudReadColor( state, 2, r, g, b, a );
	LuaHudSetColor( luaL_checkstring( state, 1 ), r, g, b, a );
	return 0;
#else
	(void)state;
	return luaL_error( state, "hud.set_color is client-only" );
#endif
}

static int LuaHudSetVisible( lua_State *state )
{
#ifdef CLIENT_DLL
	LuaHudSetVisible( luaL_checkstring( state, 1 ), lua_toboolean( state, 2 ) != 0 );
	return 0;
#else
	(void)state;
	return luaL_error( state, "hud.set_visible is client-only" );
#endif
}

static int LuaHudRemove( lua_State *state )
{
#ifdef CLIENT_DLL
	LuaHudRemove( luaL_checkstring( state, 1 ) );
	return 0;
#else
	(void)state;
	return luaL_error( state, "hud.remove is client-only" );
#endif
}

static int LuaHudClear( lua_State *state )
{
#ifdef CLIENT_DLL
	LuaHudClear();
	return 0;
#else
	(void)state;
	return luaL_error( state, "hud.clear is client-only" );
#endif
}

static int LuaNetSend( lua_State *state )
{
#ifdef CLIENT_DLL
	(void)state;
	return luaL_error( state, "net.send is server-only" );
#else
	if ( s_LuaServerManager && !s_LuaServerManager->HasPermission( "net.send" ) )
		return luaL_error( state, "plugin permission denied: net.send" );
	const char *name = luaL_checkstring( state, 1 );
	const char *payload = luaL_checkstring( state, 2 );
	int targetIndex = (int)luaL_optinteger( state, 3, 0 );
	if ( !name[0] || Q_strlen( name ) >= 120 || Q_strlen( payload ) >= 4000 )
		return luaL_error( state, "network message is too long or empty" );

	if ( targetIndex > 0 )
	{
		CBasePlayer *player = UTIL_PlayerByIndex( targetIndex );
		if ( !player )
		{
			lua_pushboolean( state, 0 );
			return 1;
		}
		CSingleUserRecipientFilter filter( player );
		UserMessageBegin( filter, "LuaNet" );
		WRITE_STRING( name );
		WRITE_STRING( payload );
		MessageEnd();
	}
	else
	{
		CReliableBroadcastRecipientFilter filter;
		UserMessageBegin( filter, "LuaNet" );
		WRITE_STRING( name );
		WRITE_STRING( payload );
		MessageEnd();
	}
	lua_pushboolean( state, 1 );
	return 1;
#endif
}

static int LuaNetReceive( lua_State *state )
{
	CLuaPluginManager *manager = LuaGamePluginManager();
	const char *name = luaL_checkstring( state, 1 );
	luaL_checktype( state, 2, LUA_TFUNCTION );
#ifndef CLIENT_DLL
	if ( s_LuaServerManager && !s_LuaServerManager->HasPermission( "net.receive" ) )
		return luaL_error( state, "plugin permission denied: net.receive" );
#endif
	if ( !manager || !manager->RegisterNetworkReceiver( state, name, 2 ) )
		return luaL_error( state, "net.Receive could not register '%s'", name );
	return 0;
}

static int LuaNetSendInt( lua_State *state )
{
#ifdef CLIENT_DLL
	(void)state;
	return luaL_error( state, "net.send_int is server-only" );
#else
	char payload[64];
	Q_snprintf( payload, sizeof( payload ), "%d", (int)luaL_checkinteger( state, 2 ) );
	lua_pushstring( state, payload );
	lua_replace( state, 2 );
	return LuaNetSend( state );
#endif
}

static int LuaNetSendFloat( lua_State *state )
{
#ifdef CLIENT_DLL
	(void)state;
	return luaL_error( state, "net.send_float is server-only" );
#else
	char payload[64];
	Q_snprintf( payload, sizeof( payload ), "%.9g", luaL_checknumber( state, 2 ) );
	lua_pushstring( state, payload );
	lua_replace( state, 2 );
	return LuaNetSend( state );
#endif
}

static int LuaNetSendVector( lua_State *state )
{
#ifdef CLIENT_DLL
	(void)state;
	return luaL_error( state, "net.send_vector is server-only" );
#else
	Vector value;
	if ( !LuaReadVector( state, 2, value ) )
		return luaL_error( state, "net.send_vector expects a vector table" );
	char payload[128];
	Q_snprintf( payload, sizeof( payload ), "%.9g %.9g %.9g", value.x, value.y, value.z );
	lua_pushstring( state, payload );
	lua_replace( state, 2 );
	return LuaNetSend( state );
#endif
}

static int LuaNetSendEntity( lua_State *state )
{
#ifdef CLIENT_DLL
	(void)state;
	return luaL_error( state, "net.send_entity is server-only" );
#else
	CBaseEntity *entity = LuaEntityPointer( state, 2 );
	if ( !entity )
	{
		lua_pushboolean( state, 0 );
		return 1;
	}
	char payload[32];
	Q_snprintf( payload, sizeof( payload ), "%d", entity->entindex() );
	lua_pushstring( state, payload );
	lua_replace( state, 2 );
	return LuaNetSend( state );
#endif
}

static int LuaNetStart( lua_State *state )
{
#ifdef CLIENT_DLL
	if ( !s_LuaClientManager )
		return luaL_error( state, "net.Start is unavailable" );
	s_LuaClientManager->NetworkStart( luaL_checkstring( state, 1 ) );
	return 0;
#else
	if ( !s_LuaServerManager || !s_LuaServerManager->HasPermission( "net.send" ) )
		return luaL_error( state, "plugin permission denied: net.send" );
	s_LuaServerManager->NetworkStart( luaL_checkstring( state, 1 ) );
	return 0;
#endif
}

static int LuaNetWriteString( lua_State *state )
{
#ifdef CLIENT_DLL
	if ( !s_LuaClientManager->NetworkWriteString( luaL_checkstring( state, 1 ) ) ) return luaL_error( state, "network buffer is full" );
	return 0;
#else
	if ( !s_LuaServerManager->NetworkWriteString( luaL_checkstring( state, 1 ) ) ) return luaL_error( state, "network buffer is full" );
	return 0;
#endif
}

static int LuaNetWriteInt( lua_State *state )
{
#ifdef CLIENT_DLL
	if ( !s_LuaClientManager->NetworkWriteInt( (int)luaL_checkinteger( state, 1 ) ) ) return luaL_error( state, "network buffer is full" );
	return 0;
#else
	if ( !s_LuaServerManager->NetworkWriteInt( (int)luaL_checkinteger( state, 1 ) ) ) return luaL_error( state, "network buffer is full" );
	return 0;
#endif
}

static int LuaNetWriteFloat( lua_State *state )
{
#ifdef CLIENT_DLL
	if ( !s_LuaClientManager->NetworkWriteFloat( (float)luaL_checknumber( state, 1 ) ) ) return luaL_error( state, "network buffer is full" );
	return 0;
#else
	if ( !s_LuaServerManager->NetworkWriteFloat( (float)luaL_checknumber( state, 1 ) ) ) return luaL_error( state, "network buffer is full" );
	return 0;
#endif
}

static int LuaNetWriteBool( lua_State *state )
{
#ifdef CLIENT_DLL
	if ( !s_LuaClientManager->NetworkWriteBool( lua_toboolean( state, 1 ) != 0 ) ) return luaL_error( state, "network buffer is full" );
	return 0;
#else
	if ( !s_LuaServerManager->NetworkWriteBool( lua_toboolean( state, 1 ) != 0 ) ) return luaL_error( state, "network buffer is full" );
	return 0;
#endif
}

static int LuaNetWriteVector( lua_State *state )
{
#ifdef CLIENT_DLL
	Vector value;
	if ( !LuaReadVector( state, 1, value ) ) return luaL_error( state, "net.WriteVector expects a vector table" );
	if ( !s_LuaClientManager->NetworkWriteVector( value.x, value.y, value.z ) ) return luaL_error( state, "network buffer is full" );
	return 0;
#else
	Vector value;
	if ( !LuaReadVector( state, 1, value ) ) return luaL_error( state, "net.WriteVector expects a vector table" );
	if ( !s_LuaServerManager->NetworkWriteVector( value.x, value.y, value.z ) ) return luaL_error( state, "network buffer is full" );
	return 0;
#endif
}

static int LuaNetWriteEntity( lua_State *state )
{
#ifdef CLIENT_DLL
	if ( !s_LuaClientManager->NetworkWriteEntity( LuaEntityIndex( state, 1 ) ) ) return luaL_error( state, "network buffer is full" );
	return 0;
#else
	if ( !s_LuaServerManager->NetworkWriteEntity( LuaEntityIndex( state, 1 ) ) ) return luaL_error( state, "network buffer is full" );
	return 0;
#endif
}

static int LuaNetSendMessage( lua_State *state )
{
#ifdef CLIENT_DLL
	if ( !s_LuaClientManager || !s_LuaClientManager->NetworkWriteName()[0] )
		return luaL_error( state, "net.SendToServer called without net.Start" );
	const char *name = s_LuaClientManager->NetworkWriteName();
	const char *payload = s_LuaClientManager->NetworkWritePayload();
	if ( strchr( name, '"' ) || strchr( name, '\\' ) || strchr( name, '\n' ) ||
		strchr( payload, '"' ) || strchr( payload, '\\' ) || strchr( payload, '\n' ) )
		return luaL_error( state, "net.SendToServer payload contains an unsupported command character" );
	char command[4200];
	Q_snprintf( command, sizeof( command ), "lua_net_client \"%s\" \"%s\"\n", name, payload );
	engine->ServerCmd( command, true );
	lua_pushboolean( state, 1 );
	return 1;
#else
	if ( !s_LuaServerManager || !s_LuaServerManager->NetworkWriteName()[0] )
		return luaL_error( state, "net.Send called without net.Start" );
	int target = 0;
	if ( lua_gettop( state ) >= 1 && !lua_isnil( state, 1 ) )
		target = lua_isnumber( state, 1 ) ? (int)lua_tointeger( state, 1 ) : LuaEntityIndex( state, 1 );
	lua_settop( state, 0 );
	lua_pushstring( state, s_LuaServerManager->NetworkWriteName() );
	lua_pushstring( state, s_LuaServerManager->NetworkWritePayload() );
	lua_pushinteger( state, target );
	return LuaNetSend( state );
#endif
}

static int LuaNetReadString( lua_State *state )
{
#ifdef CLIENT_DLL
	char value[1024];
	if ( !s_LuaClientManager || !s_LuaClientManager->NetworkReadString( value, sizeof( value ) ) ) return 0;
	lua_pushstring( state, value ); return 1;
#else
	(void)state; return luaL_error( state, "net.ReadString is client-only" );
#endif
}

static int LuaNetReadInt( lua_State *state )
{
#ifdef CLIENT_DLL
	int value; if ( !s_LuaClientManager || !s_LuaClientManager->NetworkReadInt( value ) ) return 0; lua_pushinteger( state, value ); return 1;
#else
	(void)state; return luaL_error( state, "net.ReadInt is client-only" );
#endif
}

static int LuaNetReadFloat( lua_State *state )
{
#ifdef CLIENT_DLL
	float value; if ( !s_LuaClientManager || !s_LuaClientManager->NetworkReadFloat( value ) ) return 0; lua_pushnumber( state, value ); return 1;
#else
	(void)state; return luaL_error( state, "net.ReadFloat is client-only" );
#endif
}

static int LuaNetReadBool( lua_State *state )
{
#ifdef CLIENT_DLL
	bool value; if ( !s_LuaClientManager || !s_LuaClientManager->NetworkReadBool( value ) ) return 0; lua_pushboolean( state, value ); return 1;
#else
	(void)state; return luaL_error( state, "net.ReadBool is client-only" );
#endif
}

static int LuaNetReadVector( lua_State *state )
{
#ifdef CLIENT_DLL
	float x, y, z; if ( !s_LuaClientManager || !s_LuaClientManager->NetworkReadVector( x, y, z ) ) return 0; Vector value( x, y, z ); LuaPushVector( state, value ); return 1;
#else
	(void)state; return luaL_error( state, "net.ReadVector is client-only" );
#endif
}

static int LuaNetReadEntity( lua_State *state )
{
#ifdef CLIENT_DLL
	int index; if ( !s_LuaClientManager || !s_LuaClientManager->NetworkReadEntity( index ) ) return 0; if ( !CBaseEntity::Instance( index ) ) return 0; LuaPushEntity( state, index ); return 1;
#else
	(void)state; return luaL_error( state, "net.ReadEntity is client-only" );
#endif
}

#ifndef CLIENT_DLL
static int LuaConstraintWeld( lua_State *state )
{
	CBaseEntity *pA = LuaEntityPointer( state, 1 );
	CBaseEntity *pB = lua_isnoneornil( state, 2 ) ? NULL : LuaEntityPointer( state, 2 );
	IPhysicsConstraint *pC = Sandbox_CreateWeld( pA, pB );
	lua_pushboolean( state, pC != NULL ? 1 : 0 );
	return 1;
}

static int LuaConstraintRope( lua_State *state )
{
	CBaseEntity *pA = LuaTryEntityPointer( state, 1 );
	CBaseEntity *pB = LuaTryEntityPointer( state, 2 );
	Vector posA = pA ? pA->GetAbsOrigin() : vec3_origin;
	Vector posB = pB ? pB->GetAbsOrigin() : vec3_origin;
	// Support both GMod's (Ent1, Ent2, Bone1, Bone2, LPos1, LPos2, ...) and 4-arg (Ent1, Ent2, posA, posB)
	if ( lua_isnumber( state, 3 ) && lua_isnumber( state, 4 ) )
	{
		Vector lA, lB;
		if ( !lua_isnoneornil( state, 5 ) && LuaReadVector( state, 5, lA ) ) posA += lA;
		if ( !lua_isnoneornil( state, 6 ) && LuaReadVector( state, 6, lB ) ) posB += lB;
	}
	else
	{
		if ( !lua_isnoneornil( state, 3 ) ) LuaReadVector( state, 3, posA );
		if ( !lua_isnoneornil( state, 4 ) ) LuaReadVector( state, 4, posB );
	}
	IPhysicsConstraint *pC = ( pA || pB ) ? Sandbox_CreateRope( pA, pB, posA, posB ) : NULL;
	if ( pC && pA )
	{
		LuaPushEntity( state, pA->entindex() );
		LuaPushEntity( state, pA->entindex() );
	}
	else
	{
		lua_getglobal( state, "NULL" );
		lua_getglobal( state, "NULL" );
	}
	return 2;
}

static int LuaConstraintAxis( lua_State *state )
{
	CBaseEntity *pA = LuaTryEntityPointer( state, 1 );
	CBaseEntity *pB = LuaTryEntityPointer( state, 2 );
	Vector pos = pA ? pA->GetAbsOrigin() : vec3_origin;
	Vector axis( 0.0f, 0.0f, 1.0f );
	if ( !lua_isnoneornil( state, 3 ) && !lua_isnumber( state, 3 ) ) LuaReadVector( state, 3, pos );
	if ( !lua_isnoneornil( state, 4 ) && !lua_isnumber( state, 4 ) ) LuaReadVector( state, 4, axis );
	IPhysicsConstraint *pC = ( pA || pB ) ? Sandbox_CreateAxis( pA, pB, pos, axis ) : NULL;
	lua_pushboolean( state, pC != NULL ? 1 : 0 );
	return 1;
}

static int LuaConstraintElastic( lua_State *state )
{
	CBaseEntity *pA = LuaTryEntityPointer( state, 1 );
	CBaseEntity *pB = LuaTryEntityPointer( state, 2 );
	Vector posA = pA ? pA->GetAbsOrigin() : vec3_origin;
	Vector posB = pB ? pB->GetAbsOrigin() : vec3_origin;
	float flConst = 320.0f;
	float flDamp  = 3.0f;
	if ( lua_isnumber( state, 3 ) && lua_isnumber( state, 4 ) )
	{
		Vector lA, lB;
		if ( !lua_isnoneornil( state, 5 ) && LuaReadVector( state, 5, lA ) ) posA += lA;
		if ( !lua_isnoneornil( state, 6 ) && LuaReadVector( state, 6, lB ) ) posB += lB;
		if ( lua_isnumber( state, 7 ) ) flConst = (float)lua_tonumber( state, 7 );
		if ( lua_isnumber( state, 8 ) ) flDamp  = (float)lua_tonumber( state, 8 );
	}
	else
	{
		if ( !lua_isnoneornil( state, 3 ) ) LuaReadVector( state, 3, posA );
		if ( !lua_isnoneornil( state, 4 ) ) LuaReadVector( state, 4, posB );
		if ( lua_isnumber( state, 5 ) ) flConst = (float)lua_tonumber( state, 5 );
		if ( lua_isnumber( state, 6 ) ) flDamp  = (float)lua_tonumber( state, 6 );
	}
	if ( pA || pB )
		Sandbox_CreateElastic( pA, pB, posA, posB, flConst, flDamp );
	if ( pA )
	{
		LuaPushEntity( state, pA->entindex() );
		LuaPushEntity( state, pA->entindex() );
	}
	else
	{
		lua_getglobal( state, "NULL" );
		lua_getglobal( state, "NULL" );
	}
	return 2;
}

static char s_szLuaUndoLabel[64] = "Lua";
static int LuaUndoCreate( lua_State *state )
{
	const char *label = luaL_optstring( state, 1, "Lua" );
	Q_strncpy( s_szLuaUndoLabel, label, sizeof( s_szLuaUndoLabel ) );
	return 0;
}

static int LuaUndoAddEntity( lua_State *state )
{
	CBaseEntity *pEnt = LuaEntityPointer( state, 1 );
	if ( pEnt )
		Sandbox_PushUndoEntity( pEnt, s_szLuaUndoLabel );
	return 0;
}

static int LuaUndoFinish( lua_State *state )
{
	(void)state;
	return 0;
}

static int LuaSandboxSpawnProp( lua_State *state )
{
	const char *pszModel = luaL_checkstring( state, 1 );
	Vector pos( 0.0f, 0.0f, 0.0f );
	bool hasPos = LuaReadVector( state, 2, pos );

	CBasePlayer *pPlr = UTIL_PlayerByIndex( 1 );
	Vector start = hasPos ? pos : ( pPlr ? pPlr->EyePosition() : vec3_origin );
	Vector end = start;
	if ( !hasPos && pPlr )
	{
		Vector fwd;
		pPlr->EyeVectors( &fwd );
		end = start + fwd * 128.0f;
	}

	bool bAllow = CBaseEntity::IsPrecacheAllowed();
	CBaseEntity::SetAllowPrecache( true );
	CPhysicsProp *pProp = CreatePhysicsProp( pszModel, start, end, pPlr, !hasPos );
	CBaseEntity::SetAllowPrecache( bAllow );

	if ( pProp )
	{
		if ( hasPos )
			pProp->Teleport( &pos, NULL, NULL );
		Sandbox_PushUndoEntity( pProp, "Lua Prop" );
		LuaPushEntity( state, pProp->entindex() );
		return 1;
	}
	lua_pushnil( state );
	return 1;
}

static int LuaSandboxSetToolMode( lua_State *state )
{
	const char *pszMode = luaL_checkstring( state, 1 );
	ConVarRef toolmode( "gmod_toolmode" );
	if ( toolmode.IsValid() )
		toolmode.SetValue( pszMode );
	return 0;
}
#endif

static int LuaGModAddCSLuaFile( lua_State *state ) { (void)state; return 0; }
static int LuaGModCurTime( lua_State *state ) { lua_pushnumber( state, gpGlobals ? gpGlobals->curtime : 0.0f ); return 1; }
static int LuaGModFrameTime( lua_State *state ) { lua_pushnumber( state, gpGlobals ? gpGlobals->frametime : 0.0f ); return 1; }
static int LuaGModRealTime( lua_State *state ) { lua_pushnumber( state, gpGlobals ? gpGlobals->realtime : 0.0f ); return 1; }

static int LuaGModRunConsoleCommand( lua_State *state )
{
	int argc = lua_gettop( state );
	if ( argc < 1 ) return 0;
	char cmdBuf[512];
	cmdBuf[0] = '\0';
	for ( int i = 1; i <= argc; ++i )
	{
		const char *part = lua_tostring( state, i );
		if ( !part ) continue;
		if ( i > 1 ) Q_strncat( cmdBuf, " ", sizeof( cmdBuf ), COPY_ALL_CHARACTERS );
		Q_strncat( cmdBuf, part, sizeof( cmdBuf ), COPY_ALL_CHARACTERS );
	}
	Q_strncat( cmdBuf, "\n", sizeof( cmdBuf ), COPY_ALL_CHARACTERS );
#ifdef CLIENT_DLL
	if ( engine ) engine->ClientCmd_Unrestricted( cmdBuf );
#else
	if ( engine ) engine->ServerCommand( cmdBuf );
#endif
	return 0;
}

static int LuaGModGetConVarNumber( lua_State *state )
{
	ConVarRef ref( luaL_checkstring( state, 1 ) );
	lua_pushnumber( state, ref.IsValid() ? ref.GetFloat() : 0.0f );
	return 1;
}

static int LuaGModGetConVarString( lua_State *state )
{
	ConVarRef ref( luaL_checkstring( state, 1 ) );
	lua_pushstring( state, ref.IsValid() ? ref.GetString() : "" );
	return 1;
}

static int LuaGModMsg( lua_State *state )
{
	int n = lua_gettop( state );
	for ( int i = 1; i <= n; ++i )
	{
		const char *s = lua_tostring( state, i );
		if ( s ) Msg( "%s", s );
	}
	return 0;
}

static int LuaGModMsgN( lua_State *state )
{
	LuaGModMsg( state );
	Msg( "\n" );
	return 0;
}

static int LuaGModIsValid( lua_State *state )
{
	if ( lua_isnoneornil( state, 1 ) || lua_isboolean( state, 1 ) )
	{
		lua_pushboolean( state, 0 );
		return 1;
	}
	if ( lua_isuserdata( state, 1 ) || lua_istable( state, 1 ) )
	{
		lua_getfield( state, 1, "IsValid" );
		if ( lua_isfunction( state, -1 ) )
		{
			lua_pushvalue( state, 1 );
			if ( lua_pcall( state, 1, 1, 0 ) == 0 )
				return 1;
			lua_pop( state, 1 );
		}
		else
		{
			lua_pop( state, 1 );
		}
	}
	if ( lua_isuserdata( state, 1 ) )
	{
		lua_pushboolean( state, LuaEntityPointer( state, 1 ) != NULL ? 1 : 0 );
		return 1;
	}
	lua_pushboolean( state, 0 );
	return 1;
}

static int LuaGModEntityByIndex( lua_State *state )
{
	LuaPushEntity( state, (int)luaL_checkinteger( state, 1 ) );
	return 1;
}

// Real C++ GMod file.* library (matching source-engine-hl2box/public/lua/lfilesystem.cpp)
// Works across mounted .gma archives, VPKs, and loose files on BOTH server and client!
static void LuaResolveGModFilePath( const char *inPath, const char *inPathId, char *outPath, int outSize, const char **outFsPathId )
{
	const char *p = inPath ? inPath : "";
	while ( *p == '/' || *p == '\\' ) ++p;
	const char *id = ( inPathId && inPathId[0] ) ? inPathId : "DATA";
	*outFsPathId = "GAME";

	if ( !Q_stricmp( id, "LUA" ) || !Q_stricmp( id, "lsv" ) || !Q_stricmp( id, "lcl" ) )
	{
		if ( Q_strnicmp( p, "lua/", 4 ) == 0 || Q_strnicmp( p, "lua\\", 4 ) == 0 )
			Q_strncpy( outPath, p, outSize );
		else
			Q_snprintf( outPath, outSize, "lua/%s", p );
	}
	else if ( !Q_stricmp( id, "DATA" ) )
	{
		if ( Q_strnicmp( p, "data/", 5 ) == 0 || Q_strnicmp( p, "data\\", 5 ) == 0 )
			Q_strncpy( outPath, p, outSize );
		else
			Q_snprintf( outPath, outSize, "data/%s", p );
		*outFsPathId = "MOD";
	}
	else
	{
		Q_strncpy( outPath, p, outSize );
	}
	Q_FixSlashes( outPath, '/' );
}

static int LuaFileFindCompareAsc( const CUtlString *a, const CUtlString *b )
{
	return Q_stricmp( a->Get(), b->Get() );
}

static int LuaFileFindCompareDesc( const CUtlString *a, const CUtlString *b )
{
	return Q_stricmp( b->Get(), a->Get() );
}

static int LuaGModFileFind( lua_State *L )
{
	const char *pattern = luaL_optstring( L, 1, "" );
	const char *pathId  = luaL_optstring( L, 2, "DATA" );
	const char *sorting = luaL_optstring( L, 3, "nameasc" );

	lua_newtable( L ); // files
	lua_newtable( L ); // dirs
	if ( !g_pFullFileSystem || !pattern || !pattern[0] )
		return 2;

	char resolved[MAX_PATH];
	const char *fsPathId = "GAME";
	LuaResolveGModFilePath( pattern, pathId, resolved, sizeof( resolved ), &fsPathId );

	CUtlVector< CUtlString > files;
	CUtlVector< CUtlString > dirs;
	CUtlSymbolTable seenFiles( 0, 64, true );
	CUtlSymbolTable seenDirs( 0, 32, true );

	FileFindHandle_t hFind = FILESYSTEM_INVALID_FIND_HANDLE;
	const char *fn = g_pFullFileSystem->FindFirstEx( resolved, fsPathId, &hFind );
	while ( fn )
	{
		if ( fn[0] != '.' )
		{
			if ( g_pFullFileSystem->FindIsDirectory( hFind ) )
			{
				if ( !seenDirs.Find( fn ).IsValid() )
				{
					seenDirs.AddString( fn );
					dirs.AddToTail( CUtlString( fn ) );
				}
			}
			else
			{
				if ( !seenFiles.Find( fn ).IsValid() )
				{
					seenFiles.AddString( fn );
					files.AddToTail( CUtlString( fn ) );
				}
			}
		}
		fn = g_pFullFileSystem->FindNext( hFind );
	}
	if ( hFind != FILESYSTEM_INVALID_FIND_HANDLE )
		g_pFullFileSystem->FindClose( hFind );

	if ( sorting && !Q_stricmp( sorting, "namedesc" ) )
	{
		files.Sort( LuaFileFindCompareDesc );
		dirs.Sort( LuaFileFindCompareDesc );
	}
	else
	{
		files.Sort( LuaFileFindCompareAsc );
		dirs.Sort( LuaFileFindCompareAsc );
	}

	for ( int i = 0; i < files.Count(); ++i )
	{
		lua_pushstring( L, files[i].Get() );
		lua_rawseti( L, -3, i + 1 );
	}
	for ( int i = 0; i < dirs.Count(); ++i )
	{
		lua_pushstring( L, dirs[i].Get() );
		lua_rawseti( L, -2, i + 1 );
	}
	return 2;
}

static int LuaGModFileExists( lua_State *L )
{
	const char *p = luaL_optstring( L, 1, "" );
	const char *id = luaL_optstring( L, 2, "DATA" );
	if ( !g_pFullFileSystem || !p[0] ) { lua_pushboolean( L, 0 ); return 1; }
	char resolved[MAX_PATH];
	const char *fsId = "GAME";
	LuaResolveGModFilePath( p, id, resolved, sizeof( resolved ), &fsId );
	bool ok = g_pFullFileSystem->FileExists( resolved, fsId ) || g_pFullFileSystem->IsDirectory( resolved, fsId );
	lua_pushboolean( L, ok ? 1 : 0 );
	return 1;
}

static int LuaGModFileIsDir( lua_State *L )
{
	const char *p = luaL_optstring( L, 1, "" );
	const char *id = luaL_optstring( L, 2, "DATA" );
	if ( !g_pFullFileSystem || !p[0] ) { lua_pushboolean( L, 0 ); return 1; }
	char resolved[MAX_PATH];
	const char *fsId = "GAME";
	LuaResolveGModFilePath( p, id, resolved, sizeof( resolved ), &fsId );
	lua_pushboolean( L, g_pFullFileSystem->IsDirectory( resolved, fsId ) ? 1 : 0 );
	return 1;
}

static int LuaGModFileSize( lua_State *L )
{
	const char *p = luaL_optstring( L, 1, "" );
	const char *id = luaL_optstring( L, 2, "DATA" );
	if ( !g_pFullFileSystem || !p[0] ) { lua_pushinteger( L, -1 ); return 1; }
	char resolved[MAX_PATH];
	const char *fsId = "GAME";
	LuaResolveGModFilePath( p, id, resolved, sizeof( resolved ), &fsId );
	lua_pushinteger( L, g_pFullFileSystem->FileExists( resolved, fsId ) ? (int)g_pFullFileSystem->Size( resolved, fsId ) : -1 );
	return 1;
}

static int LuaGModFileTime( lua_State *L )
{
	const char *p = luaL_optstring( L, 1, "" );
	const char *id = luaL_optstring( L, 2, "DATA" );
	if ( !g_pFullFileSystem || !p[0] ) { lua_pushinteger( L, 0 ); return 1; }
	char resolved[MAX_PATH];
	const char *fsId = "GAME";
	LuaResolveGModFilePath( p, id, resolved, sizeof( resolved ), &fsId );
	lua_pushinteger( L, (int)g_pFullFileSystem->GetFileTime( resolved, fsId ) );
	return 1;
}

static int LuaGModFileRead( lua_State *L )
{
	const char *p = luaL_optstring( L, 1, "" );
	const char *id = luaL_optstring( L, 2, "DATA" );
	if ( !g_pFullFileSystem || !p[0] ) { lua_pushnil( L ); return 1; }
	char resolved[MAX_PATH];
	const char *fsId = "GAME";
	LuaResolveGModFilePath( p, id, resolved, sizeof( resolved ), &fsId );
	CUtlBuffer buf;
	if ( !g_pFullFileSystem->ReadFile( resolved, fsId, buf, 4 * 1024 * 1024 ) )
	{
		lua_pushnil( L );
		return 1;
	}
	lua_pushlstring( L, (const char *)buf.Base(), (size_t)buf.TellPut() );
	return 1;
}

static int LuaGModFileWrite( lua_State *L )
{
	const char *p = luaL_optstring( L, 1, "" );
	size_t len = 0;
	const char *data = luaL_optlstring( L, 2, "", &len );
	if ( !g_pFullFileSystem || !p[0] || strstr( p, ".." ) ) return 0;
	char resolved[MAX_PATH];
	const char *fsId = "MOD";
	LuaResolveGModFilePath( p, "DATA", resolved, sizeof( resolved ), &fsId );
	CUtlBuffer buf;
	buf.Put( data, (int)len );
	g_pFullFileSystem->WriteFile( resolved, "MOD", buf );
	return 0;
}

static int LuaGModFileCreateDir( lua_State *L )
{
	const char *p = luaL_optstring( L, 1, "" );
	if ( !g_pFullFileSystem || !p[0] || strstr( p, ".." ) ) return 0;
	char resolved[MAX_PATH];
	const char *fsId = "MOD";
	LuaResolveGModFilePath( p, "DATA", resolved, sizeof( resolved ), &fsId );
	g_pFullFileSystem->CreateDirHierarchy( resolved, "MOD" );
	return 0;
}

static int LuaGModFileDelete( lua_State *L )
{
	const char *p = luaL_optstring( L, 1, "" );
	if ( !g_pFullFileSystem || !p[0] || strstr( p, ".." ) ) return 0;
	char resolved[MAX_PATH];
	const char *fsId = "MOD";
	LuaResolveGModFilePath( p, "DATA", resolved, sizeof( resolved ), &fsId );
	g_pFullFileSystem->RemoveFile( resolved, "MOD" );
	return 0;
}

static int LuaGModLocalPlayer( lua_State *state )
{
#ifdef CLIENT_DLL
	C_BasePlayer *pPlr = C_BasePlayer::GetLocalPlayer();
	if ( pPlr && pPlr->entindex() > 0 )
		LuaPushEntity( state, pPlr->entindex() );
	else
		lua_getglobal( state, "NULL" );
#else
	CBasePlayer *pPlr = UTIL_PlayerByIndex( 1 );
	if ( pPlr )
		LuaPushEntity( state, pPlr->entindex() );
	else
		lua_getglobal( state, "NULL" );
#endif
	return 1;
}

#ifdef CLIENT_DLL
namespace
{
	std::unordered_map<std::string, vgui::HFont> s_LuaSurfaceFonts;
	vgui::HFont s_hCurrentSurfaceFont = 0;

	static vgui::HFont ResolveLuaFont( const char *pszName )
	{
		if ( !vgui::surface() || !vgui::scheme() )
			return 0;
		if ( pszName && pszName[0] )
		{
			auto it = s_LuaSurfaceFonts.find( pszName );
			if ( it != s_LuaSurfaceFonts.end() )
				return it->second;
			vgui::HScheme hScheme = vgui::scheme()->GetDefaultScheme();
			vgui::HFont f = vgui::scheme()->GetIScheme( hScheme )->GetFont( pszName, true );
			if ( f )
				return f;
		}
		vgui::HScheme hScheme = vgui::scheme()->GetDefaultScheme();
		return vgui::scheme()->GetIScheme( hScheme )->GetFont( "Default", true );
	}

	static void ReadLuaColorArgs( lua_State *L, int idx, int &r, int &g, int &b, int &a )
	{
		if ( lua_istable( L, idx ) )
		{
			lua_getfield( L, idx, "r" ); r = lua_isnumber( L, -1 ) ? (int)lua_tointeger( L, -1 ) : 255; lua_pop( L, 1 );
			lua_getfield( L, idx, "g" ); g = lua_isnumber( L, -1 ) ? (int)lua_tointeger( L, -1 ) : 255; lua_pop( L, 1 );
			lua_getfield( L, idx, "b" ); b = lua_isnumber( L, -1 ) ? (int)lua_tointeger( L, -1 ) : 255; lua_pop( L, 1 );
			lua_getfield( L, idx, "a" ); a = lua_isnumber( L, -1 ) ? (int)lua_tointeger( L, -1 ) : 255; lua_pop( L, 1 );
		}
		else
		{
			r = (int)luaL_optinteger( L, idx, 255 );
			g = (int)luaL_optinteger( L, idx + 1, 255 );
			b = (int)luaL_optinteger( L, idx + 2, 255 );
			a = (int)luaL_optinteger( L, idx + 3, 255 );
		}
		r = clamp( r, 0, 255 ); g = clamp( g, 0, 255 ); b = clamp( b, 0, 255 ); a = clamp( a, 0, 255 );
	}
}

static int LuaScrW( lua_State *L )
{
	int w = 1280, h = 720;
	if ( vgui::surface() ) vgui::surface()->GetScreenSize( w, h );
	lua_pushinteger( L, w );
	return 1;
}

static int LuaScrH( lua_State *L )
{
	int w = 1280, h = 720;
	if ( vgui::surface() ) vgui::surface()->GetScreenSize( w, h );
	lua_pushinteger( L, h );
	return 1;
}

static int LuaSurfaceSetDrawColor( lua_State *L )
{
	if ( !vgui::surface() ) return 0;
	int r, g, b, a;
	ReadLuaColorArgs( L, 1, r, g, b, a );
	vgui::surface()->DrawSetColor( r, g, b, a );
	return 0;
}

static int LuaSurfaceDrawRect( lua_State *L )
{
	if ( !vgui::surface() ) return 0;
	int x = (int)luaL_checknumber( L, 1 );
	int y = (int)luaL_checknumber( L, 2 );
	int w = (int)luaL_checknumber( L, 3 );
	int h = (int)luaL_checknumber( L, 4 );
	vgui::surface()->DrawFilledRect( x, y, x + w, y + h );
	return 0;
}

static int LuaSurfaceDrawOutlinedRect( lua_State *L )
{
	if ( !vgui::surface() ) return 0;
	int x = (int)luaL_checknumber( L, 1 );
	int y = (int)luaL_checknumber( L, 2 );
	int w = (int)luaL_checknumber( L, 3 );
	int h = (int)luaL_checknumber( L, 4 );
	vgui::surface()->DrawOutlinedRect( x, y, x + w, y + h );
	return 0;
}

static int LuaSurfaceDrawLine( lua_State *L )
{
	if ( !vgui::surface() ) return 0;
	vgui::surface()->DrawLine( (int)luaL_checknumber( L, 1 ), (int)luaL_checknumber( L, 2 ),
		(int)luaL_checknumber( L, 3 ), (int)luaL_checknumber( L, 4 ) );
	return 0;
}

static int LuaSurfaceDrawCircle( lua_State *L )
{
	if ( !vgui::surface() ) return 0;
	int x = (int)luaL_checknumber( L, 1 );
	int y = (int)luaL_checknumber( L, 2 );
	int rad = (int)luaL_checknumber( L, 3 );
	if ( lua_gettop( L ) >= 4 )
	{
		int r, g, b, a;
		ReadLuaColorArgs( L, 4, r, g, b, a );
		vgui::surface()->DrawSetColor( r, g, b, a );
	}
	vgui::surface()->DrawOutlinedCircle( x, y, MAX( rad, 1 ), 32 );
	return 0;
}

static int LuaSurfaceCreateFont( lua_State *L )
{
	if ( !vgui::surface() ) return 0;
	const char *name = luaL_checkstring( L, 1 );
	const char *face = "Tahoma";
	int tall = 18;
	int weight = 500;
	bool outline = false;
	bool shadow = false;
	if ( lua_istable( L, 2 ) )
	{
		lua_getfield( L, 2, "font" ); if ( lua_isstring( L, -1 ) ) face = lua_tostring( L, -1 ); lua_pop( L, 1 );
		lua_getfield( L, 2, "size" ); if ( lua_isnumber( L, -1 ) ) tall = clamp( (int)lua_tointeger( L, -1 ), 6, 128 ); lua_pop( L, 1 );
		lua_getfield( L, 2, "weight" ); if ( lua_isnumber( L, -1 ) ) weight = clamp( (int)lua_tointeger( L, -1 ), 100, 1000 ); lua_pop( L, 1 );
		lua_getfield( L, 2, "outline" ); outline = lua_toboolean( L, -1 ) != 0; lua_pop( L, 1 );
		lua_getfield( L, 2, "shadow" ); shadow = lua_toboolean( L, -1 ) != 0; lua_pop( L, 1 );
	}
	int flags = vgui::ISurface::FONTFLAG_ANTIALIAS;
	if ( outline ) flags |= vgui::ISurface::FONTFLAG_OUTLINE;
	if ( shadow )  flags |= vgui::ISurface::FONTFLAG_DROPSHADOW;
	vgui::HFont hFont = vgui::surface()->CreateFont();
	vgui::surface()->SetFontGlyphSet( hFont, face, tall, weight, 0, 0, flags );
	s_LuaSurfaceFonts[name] = hFont;
	return 0;
}

static int LuaSurfaceSetFont( lua_State *L )
{
	if ( !vgui::surface() ) return 0;
	s_hCurrentSurfaceFont = ResolveLuaFont( luaL_optstring( L, 1, "Default" ) );
	if ( s_hCurrentSurfaceFont )
		vgui::surface()->DrawSetTextFont( s_hCurrentSurfaceFont );
	return 0;
}

static int LuaSurfaceSetTextColor( lua_State *L )
{
	if ( !vgui::surface() ) return 0;
	int r, g, b, a;
	ReadLuaColorArgs( L, 1, r, g, b, a );
	vgui::surface()->DrawSetTextColor( r, g, b, a );
	return 0;
}

static int LuaSurfaceSetTextPos( lua_State *L )
{
	if ( !vgui::surface() ) return 0;
	vgui::surface()->DrawSetTextPos( (int)luaL_checknumber( L, 1 ), (int)luaL_checknumber( L, 2 ) );
	return 0;
}

static int LuaSurfaceDrawText( lua_State *L )
{
	if ( !vgui::surface() ) return 0;
	const char *txt = luaL_checkstring( L, 1 );
	if ( !s_hCurrentSurfaceFont )
	{
		s_hCurrentSurfaceFont = ResolveLuaFont( "Default" );
		if ( s_hCurrentSurfaceFont )
			vgui::surface()->DrawSetTextFont( s_hCurrentSurfaceFont );
	}
	wchar_t wbuf[512];
	V_UTF8ToUnicode( txt, wbuf, sizeof( wbuf ) );
	vgui::surface()->DrawPrintText( wbuf, wcslen( wbuf ) );
	return 0;
}

static int LuaSurfaceGetTextSize( lua_State *L )
{
	if ( !vgui::surface() ) { lua_pushinteger( L, 0 ); lua_pushinteger( L, 0 ); return 2; }
	const char *txt = luaL_checkstring( L, 1 );
	if ( !s_hCurrentSurfaceFont ) s_hCurrentSurfaceFont = ResolveLuaFont( "Default" );
	wchar_t wbuf[512];
	V_UTF8ToUnicode( txt, wbuf, sizeof( wbuf ) );
	int w = 0, h = 0;
	if ( s_hCurrentSurfaceFont )
		vgui::surface()->GetTextSize( s_hCurrentSurfaceFont, wbuf, w, h );
	lua_pushinteger( L, w );
	lua_pushinteger( L, h );
	return 2;
}

static int LuaSurfaceGetTextureID( lua_State *L )
{
	if ( !vgui::surface() ) { lua_pushinteger( L, -1 ); return 1; }
	const char *texPath = luaL_checkstring( L, 1 );
	int id = vgui::surface()->DrawGetTextureId( texPath );
	if ( id == -1 )
	{
		id = vgui::surface()->CreateNewTextureID();
		vgui::surface()->DrawSetTextureFile( id, texPath, true, false );
	}
	lua_pushinteger( L, id );
	return 1;
}

static int LuaSurfaceSetTexture( lua_State *L )
{
	if ( !vgui::surface() ) return 0;
	int id = (int)luaL_optinteger( L, 1, -1 );
	if ( id >= 0 ) vgui::surface()->DrawSetTexture( id );
	return 0;
}

static int LuaSurfaceDrawTexturedRect( lua_State *L )
{
	if ( !vgui::surface() ) return 0;
	int x = (int)luaL_checknumber( L, 1 );
	int y = (int)luaL_checknumber( L, 2 );
	int w = (int)luaL_checknumber( L, 3 );
	int h = (int)luaL_checknumber( L, 4 );
	vgui::surface()->DrawTexturedRect( x, y, x + w, y + h );
	return 0;
}

static int LuaSurfacePlaySound( lua_State *L )
{
	if ( vgui::surface() )
		vgui::surface()->PlaySound( luaL_checkstring( L, 1 ) );
	return 0;
}

static int LuaGuiMouseX( lua_State *L )
{
	int x = 0, y = 0;
	if ( vgui::input() ) vgui::input()->GetCursorPos( x, y );
	lua_pushinteger( L, x );
	return 1;
}

static int LuaGuiMouseY( lua_State *L )
{
	int x = 0, y = 0;
	if ( vgui::input() ) vgui::input()->GetCursorPos( x, y );
	lua_pushinteger( L, y );
	return 1;
}

static int LuaGuiIsGameUIVisible( lua_State *L )
{
	lua_pushboolean( L, ( enginevgui && enginevgui->IsGameUIVisible() ) ? 1 : 0 );
	return 1;
}

static int LuaInputIsKeyDown( lua_State *L )
{
	int key = (int)luaL_checkinteger( L, 1 );
	lua_pushboolean( L, ( vgui::input() && vgui::input()->IsKeyDown( (vgui::KeyCode)key ) ) ? 1 : 0 );
	return 1;
}

static int LuaInputIsMouseDown( lua_State *L )
{
	int btn = (int)luaL_checkinteger( L, 1 );
	lua_pushboolean( L, ( vgui::input() && vgui::input()->IsMouseDown( (vgui::MouseCode)btn ) ) ? 1 : 0 );
	return 1;
}

static void LuaClientHudPaintBridge()
{
	if ( !s_pActiveGameLuaState )
		return;
	lua_State *L = s_pActiveGameLuaState;

	// Fire hook.Run("HUDPaintBackground") and hook.Run("HUDPaint")
	lua_getglobal( L, "hook" );
	if ( lua_istable( L, -1 ) )
	{
		lua_getfield( L, -1, "Run" );
		if ( lua_isfunction( L, -1 ) )
		{
			lua_pushvalue( L, -1 );
			lua_pushstring( L, "HUDPaintBackground" );
			if ( lua_pcall( L, 1, 0, 0 ) != 0 ) lua_pop( L, 1 );

			lua_pushstring( L, "HUDPaint" );
			if ( lua_pcall( L, 1, 0, 0 ) != 0 ) lua_pop( L, 1 );
		}
		else
		{
			lua_pop( L, 1 );
		}
	}
	lua_pop( L, 1 );

	// Render lightweight Derma panels if any are visible
	lua_getglobal( L, "__GModDrawDermaPanels" );
	if ( lua_isfunction( L, -1 ) )
	{
		if ( lua_pcall( L, 0, 0, 0 ) != 0 ) lua_pop( L, 1 );
	}
	else
	{
		lua_pop( L, 1 );
	}
}
#else
static IPhysicsObject *LuaGetEntityPhysObj( lua_State *L, int idx )
{
	CBaseEntity *pEnt = LuaEntityPointer( L, idx );
	return pEnt ? pEnt->VPhysicsGetObject() : NULL;
}

static int LuaPhysIsValid( lua_State *L )
{
	lua_pushboolean( L, LuaGetEntityPhysObj( L, 1 ) != NULL ? 1 : 0 );
	return 1;
}

static int LuaPhysWake( lua_State *L )
{
	if ( IPhysicsObject *p = LuaGetEntityPhysObj( L, 1 ) ) p->Wake();
	return 0;
}

static int LuaPhysSleep( lua_State *L )
{
	if ( IPhysicsObject *p = LuaGetEntityPhysObj( L, 1 ) ) p->Sleep();
	return 0;
}

static int LuaPhysEnableMotion( lua_State *L )
{
	if ( IPhysicsObject *p = LuaGetEntityPhysObj( L, 1 ) )
		p->EnableMotion( lua_toboolean( L, 2 ) != 0 );
	return 0;
}

static int LuaPhysIsMotionEnabled( lua_State *L )
{
	IPhysicsObject *p = LuaGetEntityPhysObj( L, 1 );
	lua_pushboolean( L, ( p && p->IsMoveable() ) ? 1 : 0 );
	return 1;
}

static int LuaPhysEnableGravity( lua_State *L )
{
	if ( IPhysicsObject *p = LuaGetEntityPhysObj( L, 1 ) )
		p->EnableGravity( lua_toboolean( L, 2 ) != 0 );
	return 0;
}

static int LuaPhysSetVelocity( lua_State *L )
{
	Vector v;
	if ( IPhysicsObject *p = LuaGetEntityPhysObj( L, 1 ) )
		if ( LuaReadVector( L, 2, v ) ) p->SetVelocity( &v, NULL );
	return 0;
}

static int LuaPhysGetVelocity( lua_State *L )
{
	Vector v = vec3_origin;
	if ( IPhysicsObject *p = LuaGetEntityPhysObj( L, 1 ) )
		p->GetVelocity( &v, NULL );
	LuaPushVector( L, v );
	return 1;
}

static int LuaPhysApplyForceCenter( lua_State *L )
{
	Vector v;
	if ( IPhysicsObject *p = LuaGetEntityPhysObj( L, 1 ) )
		if ( LuaReadVector( L, 2, v ) ) { p->Wake(); p->ApplyForceCenter( v ); }
	return 0;
}

static int LuaPhysApplyForceOffset( lua_State *L )
{
	Vector f, pos;
	if ( IPhysicsObject *p = LuaGetEntityPhysObj( L, 1 ) )
		if ( LuaReadVector( L, 2, f ) && LuaReadVector( L, 3, pos ) ) { p->Wake(); p->ApplyForceOffset( f, pos ); }
	return 0;
}

static int LuaPhysGetMass( lua_State *L )
{
	IPhysicsObject *p = LuaGetEntityPhysObj( L, 1 );
	lua_pushnumber( L, p ? p->GetMass() : 1.0f );
	return 1;
}

static int LuaPhysSetMass( lua_State *L )
{
	if ( IPhysicsObject *p = LuaGetEntityPhysObj( L, 1 ) )
		p->SetMass( clamp( (float)luaL_checknumber( L, 2 ), 0.1f, 50000.0f ) );
	return 0;
}

static int LuaPhysInit( lua_State *L )
{
	CBaseEntity *pEnt = LuaEntityPointer( L, 1 );
	int solid = (int)luaL_optinteger( L, 2, SOLID_VPHYSICS );
	if ( !pEnt )
		return 0;
	if ( pEnt->VPhysicsGetObject() )
	{
		if ( PhysIsInCallback() )
			return 0;
		pEnt->VPhysicsDestroyObject();
	}
	if ( solid == SOLID_NONE )
		return 0;
	if ( !pEnt->VPhysicsInitNormal( (SolidType_t)solid, 0, false ) )
	{
		pEnt->SetCollisionBounds( Vector( -6, -6, -6 ), Vector( 6, 6, 6 ) );
		pEnt->VPhysicsInitNormal( SOLID_BBOX, 0, false );
	}
	return 0;
}
#endif

// =========================================================================
// GMod SWEP C++ Bridge (__gmod_swep) - shared across server & client VMs
// =========================================================================
static CBaseEntity *LuaSwepResolveEntity( lua_State *L, int idx )
{
	if ( lua_isnumber( L, idx ) )
	{
		int entIdx = (int)lua_tointeger( L, idx );
		if ( entIdx >= 0 && entIdx < MAX_EDICTS )
			return CBaseEntity::Instance( entIdx );
		return NULL;
	}
	if ( lua_isuserdata( L, idx ) )
	{
		if ( lua_getmetatable( L, idx ) )
		{
			luaL_getmetatable( L, s_LuaEntityMeta );
			bool match = lua_rawequal( L, -1, -2 ) != 0;
			lua_pop( L, 2 );
			if ( match )
				return LuaEntityPointer( L, idx );
		}
	}
	return NULL;
}

static CBaseCombatWeapon *LuaSwepResolveWeapon( lua_State *L, int idx )
{
	CBaseEntity *pEnt = LuaSwepResolveEntity( L, idx );
	return pEnt ? dynamic_cast< CBaseCombatWeapon * >( pEnt ) : NULL;
}

static int LuaSwepGetOwner( lua_State *L )
{
	CBaseCombatWeapon *pWpn = LuaSwepResolveWeapon( L, 1 );
	CBaseEntity *pOwner = pWpn ? pWpn->GetOwner() : NULL;
	if ( pOwner )
	{
		LuaPushEntity( L, pOwner->entindex() );
		return 1;
	}
	lua_pushnil( L );
	return 1;
}

static int LuaSwepSendWeaponAnim( lua_State *L )
{
	CBaseCombatWeapon *pWpn = LuaSwepResolveWeapon( L, 1 );
	int act = (int)luaL_optinteger( L, 2, ACT_VM_PRIMARYATTACK );
	if ( pWpn )
		pWpn->SendWeaponAnim( (Activity)act );
	return 0;
}

static int LuaSwepSetNextPrimaryFire( lua_State *L )
{
	CBaseCombatWeapon *pWpn = LuaSwepResolveWeapon( L, 1 );
	float t = (float)luaL_optnumber( L, 2, gpGlobals ? gpGlobals->curtime : 0.0 );
	if ( pWpn )
		pWpn->m_flNextPrimaryAttack = t;
	return 0;
}

static int LuaSwepSetNextSecondaryFire( lua_State *L )
{
	CBaseCombatWeapon *pWpn = LuaSwepResolveWeapon( L, 1 );
	float t = (float)luaL_optnumber( L, 2, gpGlobals ? gpGlobals->curtime : 0.0 );
	if ( pWpn )
		pWpn->m_flNextSecondaryAttack = t;
	return 0;
}

static int LuaSwepClip1( lua_State *L )
{
	CBaseCombatWeapon *pWpn = LuaSwepResolveWeapon( L, 1 );
	lua_pushinteger( L, pWpn ? pWpn->m_iClip1 : 0 );
	return 1;
}

static int LuaSwepSetClip1( lua_State *L )
{
	CBaseCombatWeapon *pWpn = LuaSwepResolveWeapon( L, 1 );
	if ( pWpn )
		pWpn->m_iClip1 = (int)luaL_optinteger( L, 2, 0 );
	return 0;
}

static int LuaSwepClip2( lua_State *L )
{
	CBaseCombatWeapon *pWpn = LuaSwepResolveWeapon( L, 1 );
	lua_pushinteger( L, pWpn ? pWpn->m_iClip2 : -1 );
	return 1;
}

static int LuaSwepSetClip2( lua_State *L )
{
	CBaseCombatWeapon *pWpn = LuaSwepResolveWeapon( L, 1 );
	if ( pWpn )
		pWpn->m_iClip2 = (int)luaL_optinteger( L, 2, -1 );
	return 0;
}

static int LuaSwepGetNextPrimaryFire( lua_State *L )
{
	CBaseCombatWeapon *pWpn = LuaSwepResolveWeapon( L, 1 );
	lua_pushnumber( L, pWpn ? pWpn->m_flNextPrimaryAttack : 0.0f );
	return 1;
}

static int LuaSwepGetNextSecondaryFire( lua_State *L )
{
	CBaseCombatWeapon *pWpn = LuaSwepResolveWeapon( L, 1 );
	lua_pushnumber( L, pWpn ? pWpn->m_flNextSecondaryAttack : 0.0f );
	return 1;
}

static int LuaSwepRemoveAmmo( lua_State *L )
{
#ifndef CLIENT_DLL
	CBasePlayer *pPlr = ToBasePlayer( LuaSwepResolveEntity( L, 1 ) );
	int count = (int)luaL_optinteger( L, 2, 1 );
	int ammoType = -1;
	if ( lua_type( L, 3 ) == LUA_TSTRING )
		ammoType = ResolveGModAmmoType( lua_tostring( L, 3 ) );
	else if ( lua_isnumber( L, 3 ) )
		ammoType = (int)lua_tointeger( L, 3 );
	if ( pPlr && ammoType >= 0 && count > 0 )
		pPlr->RemoveAmmo( count, ammoType );
#else
	(void)L;
#endif
	return 0;
}

static int LuaSwepDefaultReload( lua_State *L )
{
#ifndef CLIENT_DLL
	CBaseCombatWeapon *pWpn = LuaSwepResolveWeapon( L, 1 );
	int act = (int)luaL_optinteger( L, 2, ACT_VM_RELOAD );
	if ( pWpn )
	{
		bool ok = pWpn->DefaultReload( pWpn->GetMaxClip1(), pWpn->GetMaxClip2(), (Activity)act );
		if ( !ok && pWpn->m_iClip1 < pWpn->GetMaxClip1() )
		{
			pWpn->m_iClip1 = pWpn->GetMaxClip1();
			pWpn->SendWeaponAnim( (Activity)act );
			pWpn->m_flNextPrimaryAttack = gpGlobals->curtime + 1.0f;
			ok = true;
		}
		lua_pushboolean( L, ok ? 1 : 0 );
		return 1;
	}
#endif
	lua_pushboolean( L, 0 );
	return 1;
}

static int LuaSwepShootBullet( lua_State *L )
{
#ifndef CLIENT_DLL
	CBaseCombatWeapon *pWpn = LuaSwepResolveWeapon( L, 1 );
	CBasePlayer *pOwner = pWpn ? ToBasePlayer( pWpn->GetOwner() ) : NULL;
	if ( !pWpn || !pOwner || !pOwner->IsAlive() )
		return 0;
	int dmg = MAX( 1, (int)luaL_optnumber( L, 2, 12.0 ) );
	int num = clamp( (int)luaL_optinteger( L, 3, 1 ), 1, 32 );
	float cone = clamp( (float)luaL_optnumber( L, 4, 0.02 ), 0.0f, 0.5f );
	Vector dir;
	AngleVectors( pOwner->EyeAngles(), &dir );
	int ammoType = pWpn->GetPrimaryAmmoType();
	if ( ammoType < 0 )
		ammoType = ResolveGModAmmoType( "AR2" );
	pOwner->FireBullets( num, pOwner->Weapon_ShootPosition(), dir,
		Vector( cone, cone, cone ), 8192.0f, ammoType, 1,
		pWpn->entindex(), -1, dmg, pOwner, false, true );
	pWpn->SendWeaponAnim( ACT_VM_PRIMARYATTACK );
	pOwner->DoMuzzleFlash();
	pOwner->SetAnimation( PLAYER_ATTACK1 );
#else
	(void)L;
#endif
	return 0;
}

static int LuaSwepFireBullets( lua_State *L )
{
#ifndef CLIENT_DLL
	CBaseEntity *pEnt = LuaSwepResolveEntity( L, 1 );
	CBasePlayer *pOwner = pEnt ? ToBasePlayer( pEnt ) : NULL;
	CBaseCombatWeapon *pWpn = pEnt ? dynamic_cast< CBaseCombatWeapon * >( pEnt ) : NULL;
	if ( !pOwner && pWpn )
		pOwner = ToBasePlayer( pWpn->GetOwner() );
	if ( !pOwner || !pOwner->IsAlive() )
		return 0;
	Vector src = pOwner->Weapon_ShootPosition();
	Vector dir;
	AngleVectors( pOwner->EyeAngles(), &dir );
	Vector spread( 0.02f, 0.02f, 0.02f );
	int dmg = 12;
	int num = 1;
	int tracer = 1;
	float dist = 8192.0f;
	if ( lua_istable( L, 2 ) )
	{
		lua_getfield( L, 2, "Src" ); if ( !lua_isnil( L, -1 ) ) LuaReadVector( L, -1, src ); lua_pop( L, 1 );
		lua_getfield( L, 2, "Dir" ); if ( !lua_isnil( L, -1 ) ) { Vector d; if ( LuaReadVector( L, -1, d ) && d.LengthSqr() > 1e-6f ) { d.NormalizeInPlace(); dir = d; } } lua_pop( L, 1 );
		lua_getfield( L, 2, "Spread" );
		if ( lua_isnumber( L, -1 ) ) { float c = clamp( (float)lua_tonumber( L, -1 ), 0.0f, 0.5f ); spread.Init( c, c, c ); }
		else if ( lua_istable( L, -1 ) || lua_isuserdata( L, -1 ) ) { Vector s; if ( LuaReadVector( L, -1, s ) ) spread.Init( clamp( s.x, 0.0f, 0.5f ), clamp( s.y, 0.0f, 0.5f ), clamp( s.z, 0.0f, 0.5f ) ); }
		lua_pop( L, 1 );
		lua_getfield( L, 2, "Damage" ); if ( lua_isnumber( L, -1 ) ) dmg = MAX( 1, (int)lua_tonumber( L, -1 ) ); lua_pop( L, 1 );
		lua_getfield( L, 2, "Num" ); if ( lua_isnumber( L, -1 ) ) num = clamp( (int)lua_tointeger( L, -1 ), 1, 64 ); lua_pop( L, 1 );
		lua_getfield( L, 2, "Tracer" ); if ( lua_isnumber( L, -1 ) ) tracer = MAX( 0, (int)lua_tointeger( L, -1 ) ); lua_pop( L, 1 );
		lua_getfield( L, 2, "Distance" ); if ( lua_isnumber( L, -1 ) ) dist = clamp( (float)lua_tonumber( L, -1 ), 16.0f, 56756.0f ); lua_pop( L, 1 );
	}
	else
	{
		dmg = MAX( 1, (int)luaL_optnumber( L, 2, 12.0 ) );
		num = clamp( (int)luaL_optinteger( L, 3, 1 ), 1, 64 );
		float cone = clamp( (float)luaL_optnumber( L, 4, 0.02 ), 0.0f, 0.5f );
		spread.Init( cone, cone, cone );
	}
	CBaseCombatWeapon *pActive = pWpn ? pWpn : pOwner->GetActiveWeapon();
	int ammoType = ( pActive && pActive->GetPrimaryAmmoType() >= 0 ) ? pActive->GetPrimaryAmmoType() : ResolveGModAmmoType( "AR2" );
	pOwner->FireBullets( num, src, dir, spread, dist, ammoType, tracer,
		pActive ? pActive->entindex() : pOwner->entindex(), -1, dmg, pOwner, false, true );
	pOwner->DoMuzzleFlash();
#else
	(void)L;
#endif
	return 0;
}

static int LuaSwepEmitSound( lua_State *L )
{
	const char *snd = luaL_optstring( L, 2, "" );
	if ( !snd || !snd[0] )
		return 0;
#ifndef CLIENT_DLL
	CBaseEntity *pEnt = LuaSwepResolveEntity( L, 1 );
	if ( pEnt )
	{
		LuaSafePrecacheSound( snd );
		pEnt->EmitSound( snd );
	}
#else
	if ( vgui::surface() )
		vgui::surface()->PlaySound( snd );
#endif
	return 0;
}

static int LuaSwepSetFOV( lua_State *L )
{
#ifndef CLIENT_DLL
	CBasePlayer *pPlr = ToBasePlayer( LuaSwepResolveEntity( L, 1 ) );
	int fov = (int)luaL_optnumber( L, 2, 0.0 );
	float rate = (float)luaL_optnumber( L, 3, 0.0 );
	if ( pPlr )
		pPlr->SetFOV( pPlr, fov, rate );
#else
	(void)L;
#endif
	return 0;
}

static int LuaSwepGetFOV( lua_State *L )
{
#ifndef CLIENT_DLL
	CBasePlayer *pPlr = ToBasePlayer( LuaSwepResolveEntity( L, 1 ) );
	lua_pushinteger( L, pPlr ? pPlr->GetFOV() : 90 );
	return 1;
#else
	(void)L;
	lua_pushinteger( L, 90 );
	return 1;
#endif
}

static int LuaSwepDrawViewModel( lua_State *L )
{
#ifndef CLIENT_DLL
	CBasePlayer *pPlr = ToBasePlayer( LuaSwepResolveEntity( L, 1 ) );
	bool bDraw = lua_isnone( L, 2 ) ? true : ( lua_toboolean( L, 2 ) != 0 );
	if ( pPlr )
	{
		CBaseViewModel *pVM = pPlr->GetViewModel();
		if ( pVM )
		{
			if ( bDraw )
				pVM->RemoveEffects( EF_NODRAW );
			else
				pVM->AddEffects( EF_NODRAW );
		}
	}
#else
	(void)L;
#endif
	return 0;
}

static int LuaSwepViewPunch( lua_State *L )
{
#ifndef CLIENT_DLL
	CBasePlayer *pPlr = ToBasePlayer( LuaSwepResolveEntity( L, 1 ) );
	if ( !pPlr )
		return 0;
	QAngle ang( 0, 0, 0 );
	if ( lua_istable( L, 2 ) )
	{
		lua_getfield( L, 2, "p" );
		if ( lua_isnumber( L, -1 ) ) ang.x = (float)lua_tonumber( L, -1 );
		lua_pop( L, 1 );
		lua_getfield( L, 2, "y" );
		if ( lua_isnumber( L, -1 ) ) ang.y = (float)lua_tonumber( L, -1 );
		lua_pop( L, 1 );
		lua_getfield( L, 2, "r" );
		if ( lua_isnumber( L, -1 ) ) ang.z = (float)lua_tonumber( L, -1 );
		lua_pop( L, 1 );
		if ( ang.x == 0 && ang.y == 0 && ang.z == 0 )
		{
			Vector v;
			if ( LuaReadVector( L, 2, v ) )
				ang.Init( v.x, v.y, v.z );
		}
	}
	else if ( lua_isuserdata( L, 2 ) )
	{
		// QAngle userdata from lua_seng_compat stores 3 floats
		const float *q = (const float *)lua_touserdata( L, 2 );
		if ( q )
			ang.Init( q[0], q[1], q[2] );
	}
	pPlr->ViewPunch( ang );
#else
	(void)L;
#endif
	return 0;
}

static int LuaSwepKeyDown( lua_State *L )
{
	CBasePlayer *pPlr = ToBasePlayer( LuaSwepResolveEntity( L, 1 ) );
	int btn = (int)luaL_optinteger( L, 2, 0 );
	lua_pushboolean( L, ( pPlr && ( pPlr->m_nButtons & btn ) != 0 ) ? 1 : 0 );
	return 1;
}

static int LuaSwepGetViewModel( lua_State *L )
{
#ifndef CLIENT_DLL
	CBasePlayer *pPlr = ToBasePlayer( LuaSwepResolveEntity( L, 1 ) );
	int idx = (int)luaL_optinteger( L, 2, 0 );
	CBaseViewModel *pVM = pPlr ? pPlr->GetViewModel( idx ) : NULL;
	if ( pVM )
	{
		LuaPushEntity( L, pVM->entindex() );
		return 1;
	}
#else
	C_BasePlayer *pPlr = ToBasePlayer( LuaSwepResolveEntity( L, 1 ) );
	int idx = (int)luaL_optinteger( L, 2, 0 );
	C_BaseViewModel *pVM = pPlr ? pPlr->GetViewModel( idx ) : NULL;
	if ( pVM )
	{
		LuaPushEntity( L, pVM->entindex() );
		return 1;
	}
#endif
	lua_pushnil( L );
	return 1;
}

static int LuaSwepLookupSequence( lua_State *L )
{
	CBaseAnimating *pAnim = dynamic_cast< CBaseAnimating * >( LuaSwepResolveEntity( L, 1 ) );
	const char *seqName = luaL_optstring( L, 2, "" );
	int seq = ( pAnim && seqName[0] ) ? pAnim->LookupSequence( seqName ) : -1;
	lua_pushinteger( L, seq );
	return 1;
}

static int LuaSwepSendViewModelMatchingSequence( lua_State *L )
{
	CBaseEntity *pEnt = LuaSwepResolveEntity( L, 1 );
	int seq = (int)luaL_optinteger( L, 2, 0 );
	if ( !pEnt || seq < 0 )
		return 0;
#ifndef CLIENT_DLL
	if ( CBaseViewModel *pVM = dynamic_cast< CBaseViewModel * >( pEnt ) )
	{
		pVM->SendViewModelMatchingSequence( seq );
		return 0;
	}
#else
	if ( C_BaseViewModel *pVM = dynamic_cast< C_BaseViewModel * >( pEnt ) )
	{
		pVM->SendViewModelMatchingSequence( seq );
		return 0;
	}
#endif
	if ( CBaseAnimating *pAnim = dynamic_cast< CBaseAnimating * >( pEnt ) )
	{
		pAnim->ResetSequence( seq );
		pAnim->SetCycle( 0.0f );
	}
	return 0;
}

static int LuaSwepSequenceDuration( lua_State *L )
{
	CBaseAnimating *pAnim = dynamic_cast< CBaseAnimating * >( LuaSwepResolveEntity( L, 1 ) );
	float dur = 0.5f;
	if ( pAnim )
	{
		int seq = lua_isnumber( L, 2 ) ? (int)lua_tointeger( L, 2 ) : pAnim->GetSequence();
		if ( seq >= 0 )
			dur = pAnim->SequenceDuration( seq );
	}
	if ( dur <= 0.0f ) dur = 0.5f;
	lua_pushnumber( L, dur );
	return 1;
}

static int LuaSwepSetPlaybackRate( lua_State *L )
{
	CBaseAnimating *pAnim = dynamic_cast< CBaseAnimating * >( LuaSwepResolveEntity( L, 1 ) );
	if ( pAnim )
		pAnim->SetPlaybackRate( (float)luaL_optnumber( L, 2, 1.0 ) );
	return 0;
}

static int LuaSwepSetCycle( lua_State *L )
{
	CBaseAnimating *pAnim = dynamic_cast< CBaseAnimating * >( LuaSwepResolveEntity( L, 1 ) );
	if ( pAnim )
		pAnim->SetCycle( (float)luaL_optnumber( L, 2, 0.0 ) );
	return 0;
}

static void InstallLuaGameBindings( lua_State *state, void *context )
{
	(void)context;
	static const luaL_Reg entityMethods[] =
	{
		{ "is_valid",     &LuaEntityIsValid },
		{ "is_player",    &LuaEntityIsPlayer },
		{ "index",        &LuaEntityGetIndex },
		{ "classname",    &LuaEntityGetClassname },
		{ "IsValid",      &LuaEntityIsValid },
		{ "IsPlayer",     &LuaEntityIsPlayer },
		{ "EntIndex",     &LuaEntityGetIndex },
		{ "GetClass",     &LuaEntityGetClassname },
		{ "flags",        &LuaEntityGetFlags },
		{ "IsNoDraw",     &LuaEntityIsNoDraw },
		{ "SetNoDraw",    &LuaEntitySetNoDraw },
		{ "GetBounds",    &LuaEntityGetBounds },
		{ "move_type",    &LuaEntityGetMoveType },
		{ "origin",       &LuaEntityGetOrigin },
		{ "set_origin",   &LuaEntitySetOrigin },
		{ "angles",       &LuaEntityGetAngles },
		{ "set_angles",   &LuaEntitySetAngles },
		{ "velocity",     &LuaEntityGetVelocity },
		{ "set_velocity", &LuaEntitySetVelocity },
		{ "SetMoveType",  &LuaEntitySetMoveType },
		{ "SetSolid",     &LuaEntitySetSolid },
		{ "SetCollisionBounds", &LuaEntitySetCollisionBounds },
		{ "GetOwnerEntity", &LuaEntityGetOwner },
		{ "SetOwnerEntity", &LuaEntitySetOwner },
		{ "SetOwner",     &LuaEntitySetOwner },
		{ "SetParent",    &LuaEntitySetParent },
		{ "Activate",     &LuaEntityActivate },
		{ "SetCollisionGroup", &LuaEntitySetCollisionGroup },
		{ "SetMoveCollide", &LuaEntitySetMoveCollide },
		{ "Ignite",       &LuaEntityIgnite },
		{ "Extinguish",   &LuaEntityExtinguish },
		{ "EmitSound",    &LuaEntityEmitSound },
		{ "SetColor",     &LuaEntitySetColor },
		{ "GetColor",     &LuaEntityGetColor },
		{ "SetRenderMode", &LuaEntitySetRenderMode },
		{ "GetRenderMode", &LuaEntityGetRenderMode },
		{ "GetElasticity", &LuaEntityGetElasticity },
		{ "SetElasticity", &LuaEntitySetElasticity },
		{ "GetSequence",  &LuaEntityGetSequence },
		{ "SetSequence",  &LuaEntitySetSequence },
		{ "LookupSequence", &LuaEntityLookupSequence },
		{ "SetPlaybackRate", &LuaEntitySetPlaybackRate },
		{ "SetGroundSpeed", &LuaEntitySetGroundSpeed },
		{ "GetGroundSpeed", &LuaEntityGetGroundSpeed },
		{ "GetNumBodyGroups", &LuaEntityGetNumBodyGroups },
		{ "LookupAttachment", &LuaEntityLookupAttachment },
		{ "GetAttachment", &LuaEntityGetAttachment },
		{ "health",       &LuaEntityGetHealth },
		{ "set_health",   &LuaEntitySetHealth },
		{ "max_health",   &LuaEntityGetMaxHealth },
		{ "set_max_health", &LuaEntitySetMaxHealth },
		{ "team",         &LuaEntityGetTeam },
		{ "GetName",      &LuaEntityGetTargetName },
		{ "SetName",      &LuaEntitySetTargetName },
		{ "GetModel",     &LuaEntityGetModel },
		{ "SetModel",     &LuaEntitySetModel },
		{ "GetModelScale", &LuaEntityGetModelScale },
		{ "SetModelScale", &LuaEntitySetModelScale },
		{ "GetSkin",      &LuaEntityGetSkin },
		{ "SetSkin",      &LuaEntitySetSkin },
		{ "GetBodygroup", &LuaEntityGetBodygroup },
		{ "SetBodygroup", &LuaEntitySetBodygroup },
		{ "GetGravity",   &LuaEntityGetGravity },
		{ "SetGravity",   &LuaEntitySetGravity },
		{ "GetFriction",  &LuaEntityGetFriction },
		{ "SetFriction",  &LuaEntitySetFriction },
		{ "GetKeyValue",  &LuaEntityGetKeyValue },
		{ "SetKeyValue",  &LuaEntitySetKeyValue },
		{ "Fire",         &LuaEntityFireInput },
		{ "TakeDamage",   &LuaEntityTakeDamage },
		{ "Remove",       &LuaEntityRemove },
		{ "name",         &LuaPlayerGetName },
		{ "alive",        &LuaPlayerIsAlive },
		{ "Nick",         &LuaPlayerGetName },
		{ "Alive",        &LuaPlayerIsAlive },
		{ "userid",       &LuaPlayerGetUserID },
		{ "network_id",   &LuaPlayerGetNetworkID },
		{ "buttons",      &LuaPlayerGetButtons },
		{ "max_speed",    &LuaPlayerGetMaxSpeed },
		{ "grounded",     &LuaPlayerIsGrounded },
		{ "ground_entity", &LuaPlayerGetGroundEntity },
		{ "vertical_velocity", &LuaPlayerGetVerticalVelocity },
		{ "fall_speed",   &LuaPlayerGetFallSpeed },
		{ "lagged_movement_value", &LuaPlayerGetLaggedMovementValue },
		{ "water_level",  &LuaPlayerGetWaterLevel },
		{ "eye_angles",   &LuaPlayerGetEyeAngles },
		{ "eye_pos",      &LuaPlayerGetEyePos },
		{ "jump",         &LuaPlayerJump },
		{ "GetPos",       &LuaEntityGetOrigin },
		{ "SetPos",       &LuaEntitySetOrigin },
		{ "GetAngles",    &LuaEntityGetAngles },
		{ "SetAngles",    &LuaEntitySetAngles },
		{ "GetVelocity",  &LuaEntityGetVelocity },
		{ "SetVelocity",  &LuaEntitySetVelocity },
		{ "Health",       &LuaEntityGetHealth },
		{ "SetHealth",    &LuaEntitySetHealth },
		{ "Team",         &LuaEntityGetTeam },
		{ "SetTeam",      &LuaPlayerSetTeam },
		{ "Give",         &LuaPlayerGive },
		{ "IsOnGround",   &LuaPlayerIsGrounded },
		{ "GetMaxSpeed",  &LuaPlayerGetMaxSpeed },
		{ "SetMaxSpeed",  &LuaPlayerSetMaxSpeed },
		{ "GetGroundEntity", &LuaPlayerGetGroundEntity },
		{ "GetVerticalVelocity", &LuaPlayerGetVerticalVelocity },
		{ "GetFallSpeed", &LuaPlayerGetFallSpeed },
		{ "GetLaggedMovementValue", &LuaPlayerGetLaggedMovementValue },
		{ "SetLaggedMovementValue", &LuaPlayerSetLaggedMovementValue },
		{ "WaterLevel",   &LuaPlayerGetWaterLevel },
		{ "EyeAngles",    &LuaPlayerGetEyeAngles },
		{ "EyePos",       &LuaPlayerGetEyePos },
		{ "EyeTrace",     &LuaPlayerEyeTrace },
		{ "Jump",         &LuaPlayerJump },
		{ "Spawn",        &LuaPlayerSpawn },
		{ "Kill",         &LuaPlayerKill },
		{ "ChatPrint",    &LuaPlayerChatPrint },
		{ "GetMaxHealth", &LuaEntityGetMaxHealth },
		{ "SetMaxHealth", &LuaEntitySetMaxHealth },
		{ "Armor",        &LuaPlayerGetArmor },
		{ "SetArmor",     &LuaPlayerSetArmor },
		{ "StripWeapons", &LuaPlayerStripWeapons },
		{ "GetActiveWeapon", &LuaPlayerGetActiveWeapon },
		{ "set_team",     &LuaPlayerSetTeam },
		{ "give",         &LuaPlayerGive },
#ifndef CLIENT_DLL
		{ "IsWeapon",     &LuaWeaponIsWeapon },
		{ "GetOwner",     &LuaWeaponGetOwner },
		{ "Clip1",        &LuaWeaponGetClip1 },
		{ "SetClip1",     &LuaWeaponSetClip1 },
		{ "Clip2",        &LuaWeaponGetClip2 },
		{ "SetClip2",     &LuaWeaponSetClip2 },
		{ "GetMaxClip1",  &LuaWeaponGetMaxClip1 },
		{ "GetPrimaryAmmoType", &LuaWeaponGetAmmoType },
		{ "GetNextPrimaryFire", &LuaWeaponGetNextPrimaryAttack },
		{ "SetNextPrimaryFire", &LuaWeaponSetNextPrimaryAttack },
		{ "GetNextSecondaryFire", &LuaWeaponGetNextSecondaryAttack },
		{ "SetNextSecondaryFire", &LuaWeaponSetNextSecondaryAttack },
		{ "Reload",       &LuaWeaponReload },
		{ "FireBullets",  &LuaWeaponFireBullets },
		{ "GetWeapons",   &LuaPlayerGetWeapons },
		{ "SelectWeapon", &LuaPlayerSelectWeapon },
		{ "GetAmmoCount", &LuaPlayerGetAmmo },
		{ "GiveAmmo",     &LuaPlayerGiveAmmo },
		{ "GetShootPos",  &LuaPlayerGetShootPos },
		{ "GetEnemy",     &LuaNPCGetEnemy },
		{ "SetEnemy",     &LuaNPCSetEnemy },
		{ "SetSchedule",  &LuaNPCSetSchedule },
		{ "ClearSchedule", &LuaNPCClearSchedule },
		{ "SetCondition", &LuaNPCSetCondition },
#endif
		{ NULL, NULL }
	};
	luaL_newmetatable( state, s_LuaEntityMeta );
	lua_pushvalue( state, -1 );
	lua_setfield( state, -2, "__index" );
	luaL_register( state, NULL, entityMethods );
	lua_pop( state, 1 );

	static const luaL_Reg entityFunctions[] =
	{
		{ "get",    &LuaEntityGet },
		{ "find",   &LuaEntityFind },
		{ "create", &LuaEntityCreate },
		{ "remove", &LuaEntityRemove },
		{ "GetByIndex", &LuaEntityGet },
		{ "FindByClass", &LuaEntityFind },
		{ "Create", &LuaEntityCreate },
		{ "Remove", &LuaEntityRemove },
		{ "GetAll", &LuaEntityAll },
		{ "FindInSphere", &LuaEntityFindInSphere },
#ifndef CLIENT_DLL
		{ "FindByName", &LuaEntityFindByName },
#endif
		{ NULL, NULL }
	};
	static const luaL_Reg playerFunctions[] =
	{
		{ "get", &LuaPlayerGet },
		{ "all", &LuaPlayerAll },
		{ NULL, NULL }
	};

	lua_getglobal( state, "plugin" );
	lua_newtable( state );
	luaL_register( state, NULL, entityFunctions );
	lua_setfield( state, -2, "entity" );
	lua_newtable( state );
	luaL_register( state, NULL, playerFunctions );
	lua_setfield( state, -2, "player" );
	static const luaL_Reg gmodEntityFunctions[] =
	{
		{ "GetByIndex", &LuaEntityGet },
		{ "FindByClass", &LuaEntityFind },
		{ "Create", &LuaGModEntsCreate },
		{ "Remove", &LuaEntityRemove },
		{ "GetAll", &LuaEntityAll },
		{ "FindInSphere", &LuaEntityFindInSphere },
#ifndef CLIENT_DLL
		{ "FindByName", &LuaEntityFindByName },
#endif
		{ NULL, NULL }
	};
	lua_newtable( state );
	luaL_register( state, NULL, gmodEntityFunctions );
	lua_setglobal( state, "ents" );
	lua_getglobal( state, "weapons" );
	if ( lua_istable( state, -1 ) )
	{
		lua_pushcfunction( state, &LuaEntityCreate );
		lua_setfield( state, -2, "Create" );
	}
	lua_pop( state, 1 );
	lua_getglobal( state, "npcs" );
	if ( lua_istable( state, -1 ) )
	{
		lua_pushcfunction( state, &LuaEntityCreate );
		lua_setfield( state, -2, "Create" );
	}
	lua_pop( state, 1 );
	static const luaL_Reg gmodPlayerFunctions[] =
	{
		{ "GetAll", &LuaPlayerAll },
		{ "GetByID", &LuaPlayerGetByID },
		{ "GetByIndex", &LuaPlayerGet },
		{ NULL, NULL }
	};
	lua_newtable( state );
	luaL_register( state, NULL, gmodPlayerFunctions );
	lua_setglobal( state, "player" );
	static const luaL_Reg gameFunctions[] =
	{
		{ "map",         &LuaGameMap },
		{ "time",        &LuaGameTime },
		{ "frame_time",  &LuaGameFrameTime },
		{ "tick",        &LuaGameTick },
		{ "max_clients", &LuaGameMaxClients },
		{ "GetMap",      &LuaGameMap },
		{ "GetTime",     &LuaGameTime },
		{ "GetFrameTime", &LuaGameFrameTime },
		{ "GetTick",     &LuaGameTick },
		{ "gravity",      &LuaGameGravity },
		{ "GetGravity",   &LuaGameGravity },
		{ "AddAmmoType",  &LuaGameAddAmmoType },
		{ NULL, NULL }
	};
	lua_newtable( state );
	luaL_register( state, NULL, gameFunctions );
	lua_setfield( state, -2, "game" );
	lua_getglobal( state, "game" );
	if ( !lua_istable( state, -1 ) ) { lua_pop( state, 1 ); lua_newtable( state ); }
	luaL_register( state, NULL, gameFunctions );
	lua_setglobal( state, "game" );
	static const luaL_Reg mapFunctions[] =
	{
		{ "current", &LuaMapCurrent },
		{ "list",    &LuaMapList },
		{ NULL, NULL }
	};
	lua_newtable( state );
	luaL_register( state, NULL, mapFunctions );
	lua_setfield( state, -2, "map" );
	static const luaL_Reg hudFunctions[] =
	{
		{ "message",      &LuaHudMessage },
		{ "show_fps",     &LuaHudShowFps },
		{ "create_text",  &LuaHudCreateText },
		{ "create_rect",  &LuaHudCreateRect },
		{ "create_image", &LuaHudCreateImage },
		{ "set_text",     &LuaHudSetText },
		{ "set_pos",      &LuaHudSetPosition },
		{ "set_color",    &LuaHudSetColor },
		{ "set_visible",  &LuaHudSetVisible },
		{ "remove",       &LuaHudRemove },
		{ "clear",        &LuaHudClear },
		{ NULL, NULL }
	};
	lua_newtable( state );
	luaL_register( state, NULL, hudFunctions );
	lua_setfield( state, -2, "hud" );
	static const luaL_Reg chatFunctions[] =
	{
		{ "send",      &LuaChatSend },
		{ "broadcast", &LuaChatBroadcast },
		{ "system",    &LuaChatSystem },
		{ NULL, NULL }
	};
	lua_newtable( state );
	luaL_register( state, NULL, chatFunctions );
	lua_setfield( state, -2, "chat" );
	lua_getfield( state, -1, "chat" );
	lua_setglobal( state, "chat" );
	lua_pop( state, 1 );
	static const luaL_Reg netFunctions[] =
	{
		{ "send", &LuaNetSend },
		{ "send_int", &LuaNetSendInt },
		{ "send_float", &LuaNetSendFloat },
		{ "send_vector", &LuaNetSendVector },
		{ "send_entity", &LuaNetSendEntity },
		{ "Receive", &LuaNetReceive },
		{ "Start", &LuaNetStart },
		{ "WriteString", &LuaNetWriteString },
		{ "WriteInt", &LuaNetWriteInt },
		{ "WriteFloat", &LuaNetWriteFloat },
		{ "WriteBool", &LuaNetWriteBool },
		{ "WriteVector", &LuaNetWriteVector },
		{ "WriteEntity", &LuaNetWriteEntity },
		{ "Send", &LuaNetSendMessage },
		{ "SendToServer", &LuaNetSendMessage },
		{ "ReadString", &LuaNetReadString },
		{ "ReadInt", &LuaNetReadInt },
		{ "ReadFloat", &LuaNetReadFloat },
		{ "ReadBool", &LuaNetReadBool },
		{ "ReadVector", &LuaNetReadVector },
		{ "ReadEntity", &LuaNetReadEntity },
		{ NULL, NULL }
	};
	lua_newtable( state );
	luaL_register( state, NULL, netFunctions );
	lua_setfield( state, -2, "net" );
	lua_getfield( state, -1, "net" );
	lua_setglobal( state, "net" );
	lua_pop( state, 1 );
#ifndef CLIENT_DLL
	static const luaL_Reg utilFunctions[] =
	{
		{ "TraceLine", &LuaUtilTraceLine },
		{ "trace_line", &LuaUtilTraceLine },
		{ "TraceHull", &LuaUtilTraceHull },
		{ "trace_hull", &LuaUtilTraceHull },
		{ "ScreenShake", &LuaUtilScreenShake },
		{ "screen_shake", &LuaUtilScreenShake },
		{ "RadiusDamage", &LuaUtilRadiusDamage },
		{ "radius_damage", &LuaUtilRadiusDamage },
		{ "PrecacheModel", &LuaUtilPrecacheModel },
		{ "PrecacheSound", &LuaUtilPrecacheSound },
		{ "Effect",        &LuaUtilEffect },
		{ "Decal",         &LuaUtilDecal },
		{ NULL, NULL }
	};
	lua_newtable( state );
	luaL_register( state, NULL, utilFunctions );
	lua_setglobal( state, "util" );
#endif

#ifndef CLIENT_DLL
	static const luaL_Reg constraintFunctions[] =
	{
		{ "Weld",    &LuaConstraintWeld },
		{ "Rope",    &LuaConstraintRope },
		{ "Axis",    &LuaConstraintAxis },
		{ "Elastic", &LuaConstraintElastic },
		{ NULL, NULL }
	};
	lua_newtable( state );
	luaL_register( state, NULL, constraintFunctions );
	lua_setglobal( state, "constraint" );

	static const luaL_Reg undoFunctions[] =
	{
		{ "Create",    &LuaUndoCreate },
		{ "AddEntity", &LuaUndoAddEntity },
		{ "Finish",    &LuaUndoFinish },
		{ "SetPlayer", &LuaUndoFinish },
		{ NULL, NULL }
	};
	lua_newtable( state );
	luaL_register( state, NULL, undoFunctions );
	lua_setglobal( state, "undo" );

	static const luaL_Reg sandboxFunctions[] =
	{
		{ "SpawnProp",   &LuaSandboxSpawnProp },
		{ "SetToolMode", &LuaSandboxSetToolMode },
		{ NULL, NULL }
	};
	lua_newtable( state );
	luaL_register( state, NULL, sandboxFunctions );
	lua_setglobal( state, "sandbox" );
#endif

	// Standard GMod top-level globals
	s_pActiveGameLuaState = state;
	lua_pushcfunction( state, &LuaGModAddCSLuaFile );       lua_setglobal( state, "AddCSLuaFile" );
	lua_pushcfunction( state, &LuaGModCurTime );            lua_setglobal( state, "CurTime" );
	lua_pushcfunction( state, &LuaGModFrameTime );          lua_setglobal( state, "FrameTime" );
	lua_pushcfunction( state, &LuaGModRealTime );           lua_setglobal( state, "RealTime" );
	lua_pushcfunction( state, &LuaGModRunConsoleCommand );  lua_setglobal( state, "RunConsoleCommand" );
	lua_pushcfunction( state, &LuaGModGetConVarNumber );    lua_setglobal( state, "GetConVarNumber" );
	lua_pushcfunction( state, &LuaGModGetConVarString );    lua_setglobal( state, "GetConVarString" );
	lua_pushcfunction( state, &LuaGModMsg );                lua_setglobal( state, "Msg" );
	lua_pushcfunction( state, &LuaGModMsgN );               lua_setglobal( state, "MsgN" );
	lua_pushcfunction( state, &LuaGModIsValid );            lua_setglobal( state, "IsValid" );
	lua_pushcfunction( state, &LuaGModEntityByIndex );      lua_setglobal( state, "Entity" );
	lua_pushcfunction( state, &LuaGModLocalPlayer );        lua_setglobal( state, "LocalPlayer" );

	// Real C++ GMod file.* library (works with mounted .gma/.vpk/loose files on server & client)
	static const luaL_Reg gmodFileFunctions[] =
	{
		{ "Find",      &LuaGModFileFind },
		{ "Exists",    &LuaGModFileExists },
		{ "IsDir",     &LuaGModFileIsDir },
		{ "Size",      &LuaGModFileSize },
		{ "Time",      &LuaGModFileTime },
		{ "Read",      &LuaGModFileRead },
		{ "Write",     &LuaGModFileWrite },
		{ "CreateDir", &LuaGModFileCreateDir },
		{ "Delete",    &LuaGModFileDelete },
		{ NULL, NULL }
	};
	lua_newtable( state );
	luaL_register( state, NULL, gmodFileFunctions );
	lua_setglobal( state, "file" );

	// hlsbpp(/gmod)-style globals, named tables and class bindings.
	InstallLuaSEngCompat( state );

	// Alias Angle(...) -> QAngle(...) for standard GMod Lua compatibility
	lua_getglobal( state, "QAngle" );
	if ( !lua_isnil( state, -1 ) )
		lua_setglobal( state, "Angle" );
	else
		lua_pop( state, 1 );

#ifdef CLIENT_DLL
	lua_pushcfunction( state, &LuaScrW ); lua_setglobal( state, "ScrW" );
	lua_pushcfunction( state, &LuaScrH ); lua_setglobal( state, "ScrH" );

	static const luaL_Reg surfaceFunctions[] =
	{
		{ "SetDrawColor",     &LuaSurfaceSetDrawColor },
		{ "DrawRect",         &LuaSurfaceDrawRect },
		{ "DrawOutlinedRect", &LuaSurfaceDrawOutlinedRect },
		{ "DrawLine",         &LuaSurfaceDrawLine },
		{ "DrawCircle",       &LuaSurfaceDrawCircle },
		{ "CreateFont",       &LuaSurfaceCreateFont },
		{ "SetFont",          &LuaSurfaceSetFont },
		{ "SetTextColor",     &LuaSurfaceSetTextColor },
		{ "SetTextPos",       &LuaSurfaceSetTextPos },
		{ "DrawText",         &LuaSurfaceDrawText },
		{ "GetTextSize",      &LuaSurfaceGetTextSize },
		{ "GetTextureID",     &LuaSurfaceGetTextureID },
		{ "SetTexture",       &LuaSurfaceSetTexture },
		{ "DrawTexturedRect", &LuaSurfaceDrawTexturedRect },
		{ "PlaySound",        &LuaSurfacePlaySound },
		{ NULL, NULL }
	};
	lua_newtable( state );
	luaL_register( state, NULL, surfaceFunctions );
	lua_setglobal( state, "surface" );

	static const luaL_Reg guiFunctions[] =
	{
		{ "MouseX",          &LuaGuiMouseX },
		{ "MouseY",          &LuaGuiMouseY },
		{ "IsGameUIVisible", &LuaGuiIsGameUIVisible },
		{ NULL, NULL }
	};
	lua_newtable( state );
	luaL_register( state, NULL, guiFunctions );
	lua_setglobal( state, "gui" );

	static const luaL_Reg inputFunctions[] =
	{
		{ "IsKeyDown",   &LuaInputIsKeyDown },
		{ "IsMouseDown", &LuaInputIsMouseDown },
		{ NULL, NULL }
	};
	lua_newtable( state );
	luaL_register( state, NULL, inputFunctions );
	lua_setglobal( state, "input" );

	LuaHudSetPaintCallback( &LuaClientHudPaintBridge );
#else
	static const luaL_Reg physBridgeFunctions[] =
	{
		{ "IsValid",          &LuaPhysIsValid },
		{ "Wake",             &LuaPhysWake },
		{ "Sleep",            &LuaPhysSleep },
		{ "EnableMotion",     &LuaPhysEnableMotion },
		{ "IsMotionEnabled",  &LuaPhysIsMotionEnabled },
		{ "EnableGravity",    &LuaPhysEnableGravity },
		{ "SetVelocity",      &LuaPhysSetVelocity },
		{ "GetVelocity",      &LuaPhysGetVelocity },
		{ "ApplyForceCenter", &LuaPhysApplyForceCenter },
		{ "ApplyForceOffset", &LuaPhysApplyForceOffset },
		{ "GetMass",          &LuaPhysGetMass },
		{ "SetMass",          &LuaPhysSetMass },
		{ "PhysicsInit",      &LuaPhysInit },
		{ NULL, NULL }
	};
	lua_newtable( state );
	luaL_register( state, NULL, physBridgeFunctions );
	lua_setglobal( state, "__gmod_phys" );
#endif

	static const luaL_Reg swepBridgeFunctions[] =
	{
		{ "GetOwner",             &LuaSwepGetOwner },
		{ "SendWeaponAnim",       &LuaSwepSendWeaponAnim },
		{ "SetNextPrimaryFire",   &LuaSwepSetNextPrimaryFire },
		{ "SetNextSecondaryFire", &LuaSwepSetNextSecondaryFire },
		{ "Clip1",                &LuaSwepClip1 },
		{ "SetClip1",             &LuaSwepSetClip1 },
		{ "Clip2",                &LuaSwepClip2 },
		{ "SetClip2",             &LuaSwepSetClip2 },
		{ "GetNextPrimaryFire",   &LuaSwepGetNextPrimaryFire },
		{ "GetNextSecondaryFire", &LuaSwepGetNextSecondaryFire },
		{ "RemoveAmmo",           &LuaSwepRemoveAmmo },
		{ "DefaultReload",        &LuaSwepDefaultReload },
		{ "ShootBullet",          &LuaSwepShootBullet },
		{ "FireBullets",          &LuaSwepFireBullets },
		{ "EmitSound",            &LuaSwepEmitSound },
		{ "SetFOV",               &LuaSwepSetFOV },
		{ "GetFOV",               &LuaSwepGetFOV },
		{ "DrawViewModel",        &LuaSwepDrawViewModel },
		{ "ViewPunch",                     &LuaSwepViewPunch },
		{ "KeyDown",                       &LuaSwepKeyDown },
		{ "GetViewModel",                  &LuaSwepGetViewModel },
		{ "LookupSequence",                &LuaSwepLookupSequence },
		{ "SendViewModelMatchingSequence", &LuaSwepSendViewModelMatchingSequence },
		{ "SequenceDuration",              &LuaSwepSequenceDuration },
		{ "SetPlaybackRate",               &LuaSwepSetPlaybackRate },
		{ "SetCycle",                      &LuaSwepSetCycle },
		{ NULL, NULL }
	};
	lua_newtable( state );
	luaL_register( state, NULL, swepBridgeFunctions );
	lua_setglobal( state, "__gmod_swep" );

	// Expose real C++ metatables to globals so GMod compatibility layer can attach
	// polyfills (ViewPunch, SetFOV, GetEyeTrace, Vector:Distance, etc.) without luaopen_debug
	auto exposeMeta = [&]( const char *mtName, const char *globalName )
	{
		luaL_getmetatable( state, mtName );
		if ( lua_istable( state, -1 ) )
			lua_setglobal( state, globalName );
		else
			lua_pop( state, 1 );
	};
	exposeMeta( s_LuaEntityMeta,     "__gmod_mt_entity" );
	luaL_getmetatable( state, "LuaVectorMeta" );
	if ( lua_istable( state, -1 ) )
	{
		lua_pushvalue( state, -1 );
		lua_setfield( state, -2, "__index" );
		lua_pushcfunction( state, &LuaVecMetaForward ); lua_setfield( state, -2, "Forward" );
		lua_pushcfunction( state, &LuaVecMetaRight );   lua_setfield( state, -2, "Right" );
		lua_pushcfunction( state, &LuaVecMetaUp );      lua_setfield( state, -2, "Up" );
	}
	lua_pop( state, 1 );
	exposeMeta( "LuaVectorMeta",     "__gmod_mt_luavec" );
	exposeMeta( "CBaseEntity",       "__gmod_mt_seng_ent" );
	exposeMeta( "CBasePlayer",       "__gmod_mt_seng_plr" );
	exposeMeta( "CBaseCombatWeapon", "__gmod_mt_seng_wpn" );
	exposeMeta( "Vector",            "__gmod_mt_vec" );
	exposeMeta( "QAngle",            "__gmod_mt_ang" );

	// Export exact C++ Activity enum values from ai_activity.h (hl2box parity: prevents off-by-one animation bugs!)
#define LUA_EXPORT_ACT( act ) do { lua_pushinteger( state, (int)(act) ); lua_setglobal( state, #act ); } while ( 0 )
	LUA_EXPORT_ACT( ACT_INVALID ); LUA_EXPORT_ACT( ACT_RESET ); LUA_EXPORT_ACT( ACT_IDLE );
	LUA_EXPORT_ACT( ACT_WALK ); LUA_EXPORT_ACT( ACT_RUN ); LUA_EXPORT_ACT( ACT_CROUCH );
	LUA_EXPORT_ACT( ACT_CROUCHIDLE ); LUA_EXPORT_ACT( ACT_JUMP );
	LUA_EXPORT_ACT( ACT_VM_DRAW ); LUA_EXPORT_ACT( ACT_VM_HOLSTER ); LUA_EXPORT_ACT( ACT_VM_IDLE );
	LUA_EXPORT_ACT( ACT_VM_FIDGET ); LUA_EXPORT_ACT( ACT_VM_PULLBACK ); LUA_EXPORT_ACT( ACT_VM_PULLBACK_HIGH );
	LUA_EXPORT_ACT( ACT_VM_PULLBACK_LOW ); LUA_EXPORT_ACT( ACT_VM_THROW ); LUA_EXPORT_ACT( ACT_VM_PULLPIN );
	LUA_EXPORT_ACT( ACT_VM_PRIMARYATTACK ); LUA_EXPORT_ACT( ACT_VM_SECONDARYATTACK ); LUA_EXPORT_ACT( ACT_VM_RELOAD );
	LUA_EXPORT_ACT( ACT_VM_DRYFIRE ); LUA_EXPORT_ACT( ACT_VM_HITLEFT ); LUA_EXPORT_ACT( ACT_VM_HITLEFT2 );
	LUA_EXPORT_ACT( ACT_VM_HITRIGHT ); LUA_EXPORT_ACT( ACT_VM_HITRIGHT2 ); LUA_EXPORT_ACT( ACT_VM_HITCENTER );
	LUA_EXPORT_ACT( ACT_VM_HITCENTER2 ); LUA_EXPORT_ACT( ACT_VM_MISSLEFT ); LUA_EXPORT_ACT( ACT_VM_MISSLEFT2 );
	LUA_EXPORT_ACT( ACT_VM_MISSRIGHT ); LUA_EXPORT_ACT( ACT_VM_MISSRIGHT2 ); LUA_EXPORT_ACT( ACT_VM_MISSCENTER );
	LUA_EXPORT_ACT( ACT_VM_MISSCENTER2 ); LUA_EXPORT_ACT( ACT_VM_HAULBACK ); LUA_EXPORT_ACT( ACT_VM_SWINGHARD );
	LUA_EXPORT_ACT( ACT_VM_SWINGMISS ); LUA_EXPORT_ACT( ACT_VM_SWINGHIT ); LUA_EXPORT_ACT( ACT_VM_IDLE_TO_LOWERED );
	LUA_EXPORT_ACT( ACT_VM_IDLE_LOWERED ); LUA_EXPORT_ACT( ACT_VM_LOWERED_TO_IDLE );
	LUA_EXPORT_ACT( ACT_VM_RECOIL1 ); LUA_EXPORT_ACT( ACT_VM_RECOIL2 ); LUA_EXPORT_ACT( ACT_VM_RECOIL3 );
	LUA_EXPORT_ACT( ACT_VM_ATTACH_SILENCER ); LUA_EXPORT_ACT( ACT_VM_DETACH_SILENCER );
	LUA_EXPORT_ACT( ACT_SHOTGUN_RELOAD_START ); LUA_EXPORT_ACT( ACT_SHOTGUN_RELOAD_FINISH ); LUA_EXPORT_ACT( ACT_SHOTGUN_PUMP );
#undef LUA_EXPORT_ACT

	// Load comprehensive Garry's Mod compatibility layer (FindMetaTable, PhysObj, draw, vgui/derma, table/string/math, etc.)
	if ( luaL_dostring( state, s_GModCompatLua ) != 0 )
	{
		Warning( "[GMod Compat] Lua init error: %s\n", lua_tostring( state, -1 ) );
		lua_pop( state, 1 );
	}
	if ( luaL_dostring( state, s_GModCompatLuaExt ) != 0 )
	{
		Warning( "[GMod Compat Ext] Lua init error: %s\n", lua_tostring( state, -1 ) );
		lua_pop( state, 1 );
	}
}

class CLuaGameEventBridge : public IGameEventListener2
{
public:
	CLuaGameEventBridge() : m_manager( NULL ), m_registered( false )
	{
	}

	void Init( CLuaPluginManager *manager )
	{
		m_manager = manager;
		if ( !gameeventmanager )
			return;

		static const char *eventNames[] =
		{
			"player_spawn", "player_death", "player_hurt", "weapon_fire",
			"player_team", "player_say", "item_pickup", "round_start", "round_end",
			"player_connect", "player_use", "player_footstep", "player_jump", "weapon_reload"
		};
		const int eventCount = sizeof( eventNames ) / sizeof( eventNames[0] );
		for ( int i = 0; i < eventCount; ++i )
		{
#ifdef CLIENT_DLL
			gameeventmanager->AddListener( this, eventNames[i], false );
#else
			gameeventmanager->AddListener( this, eventNames[i], true );
#endif
		}
		m_registered = true;
	}

	void Shutdown()
	{
		if ( m_registered && gameeventmanager )
			gameeventmanager->RemoveListener( this );
		m_registered = false;
		m_manager = NULL;
	}

	virtual void FireGameEvent( IGameEvent *event )
	{
		if ( !m_manager || !event )
			return;

		const char *name = event->GetName();
		if ( !Q_stricmp( name, "player_death" ) )
		{
			m_manager->GameEvent( name, event->GetInt( "userid" ), event->GetInt( "attacker" ),
				0, event->GetString( "weapon" ) );
		}
		else if ( !Q_stricmp( name, "player_hurt" ) )
		{
			m_manager->GameEvent( name, event->GetInt( "userid" ), event->GetInt( "attacker" ),
				event->GetInt( "damageamount", event->GetInt( "dmg_health" ) ) );
		}
		else if ( !Q_stricmp( name, "weapon_fire" ) )
		{
			m_manager->GameEvent( name, event->GetInt( "userid" ), 0, 0, event->GetString( "weapon" ) );
		}
		else if ( !Q_stricmp( name, "item_pickup" ) )
		{
			m_manager->GameEvent( name, event->GetInt( "userid" ), 0, 0, event->GetString( "item" ) );
		}
		else if ( !Q_stricmp( name, "player_say" ) )
		{
			m_manager->GameEvent( name, event->GetInt( "userid" ), 0, 0, event->GetString( "text" ) );
		}
		else if ( !Q_stricmp( name, "player_connect" ) )
		{
			m_manager->GameEvent( name, event->GetInt( "userid" ), 0, 0,
				event->GetString( "name" ), event->GetString( "networkid" ) );
		}
		else if ( !Q_stricmp( name, "player_use" ) )
		{
			m_manager->GameEvent( name, event->GetInt( "userid" ), event->GetInt( "entityid" ) );
		}
		else if ( !Q_stricmp( name, "player_footstep" ) )
		{
			m_manager->GameEvent( name, event->GetInt( "userid" ) );
		}
		else if ( !Q_stricmp( name, "player_jump" ) )
		{
			m_manager->GameEvent( name, event->GetInt( "userid" ) );
		}
		else if ( !Q_stricmp( name, "weapon_reload" ) )
		{
			m_manager->GameEvent( name, event->GetInt( "userid" ), 0, 0,
				event->GetString( "weapon" ) );
		}
		else if ( !Q_stricmp( name, "player_team" ) )
		{
			m_manager->GameEvent( name, event->GetInt( "userid" ), event->GetInt( "team" ) );
		}
		else if ( !Q_stricmp( name, "round_end" ) )
		{
			m_manager->GameEvent( name, event->GetInt( "winner" ), event->GetInt( "reason" ) );
		}
		else if ( !Q_stricmp( name, "round_start" ) )
		{
			m_manager->GameEvent( name );
		}
		else if ( !Q_stricmp( name, "player_spawn" ) )
		{
			m_manager->GameEvent( name, event->GetInt( "userid" ) );
		}
	}

private:
	CLuaPluginManager *m_manager;
	bool m_registered;
};

class CLuaGamePluginSystem : public CAutoGameSystemPerFrame
{
public:
	CLuaGamePluginSystem() : CAutoGameSystemPerFrame( "CLuaGamePluginSystem" )
	{
	}

	virtual bool Init()
	{
#ifdef CLIENT_DLL
		const char *root = "scripts/plugins/client";
		const char *role = "client";
#else
		const char *root = "scripts/plugins/server";
		const char *role = "server";
#endif
		m_manager.SetBindingInstaller( InstallLuaGameBindings, NULL );
		if ( usermessages && usermessages->LookupUserMessage( "LuaNet" ) < 0 )
			usermessages->Register( "LuaNet", -1 );
#ifdef CLIENT_DLL
		usermessages->HookMessage( "LuaNet", LuaNetworkMessageHook );
#endif
		if ( !m_manager.Init( g_pFullFileSystem, "MOD", root, role ) )
			return false;
	#ifdef CLIENT_DLL
		s_LuaClientManager = &m_manager;
	#else
		s_LuaServerManager = &m_manager;
	#endif

		m_manager.SetCommandExecutor( ExecuteLuaCommand, NULL );
		m_eventBridge.Init( &m_manager );
		m_manager.LoadAll();
		return true;
	}

	virtual void Shutdown()
	{
		s_pActiveGameLuaState = NULL;
	#ifdef CLIENT_DLL
		LuaHudSetPaintCallback( NULL );
		s_LuaSurfaceFonts.clear();
		s_hCurrentSurfaceFont = 0;
		s_LuaClientManager = NULL;
	#else
		s_LuaServerManager = NULL;
	#endif
		m_eventBridge.Shutdown();
		m_manager.Shutdown();
	}

	virtual void LevelInitPreEntity()
	{
		m_manager.LevelInit( IGameSystem::MapName() );
	}

	virtual void LevelShutdownPreEntity()
	{
		m_manager.LevelShutdown();
	}

#ifdef CLIENT_DLL
	virtual void Update( float frametime )
	{
		(void)frametime;
		m_manager.Frame( true, gpGlobals ? gpGlobals->curtime : 0.0f );
	}
#else
	virtual void FrameUpdatePostEntityThink()
	{
		m_manager.Frame( true, gpGlobals ? gpGlobals->curtime : 0.0f );
	}
#endif

	void ReloadAll() { m_manager.ReloadAll(); }
	bool Load( const char *name ) { return m_manager.LoadPlugin( name ); }
	bool Unload( const char *name ) { return m_manager.UnloadPlugin( name ); }
	bool Reload( const char *name ) { return m_manager.ReloadPlugin( name ); }
	bool SetPermanent( const char *name, bool enabled )
	{
		if ( !m_manager.SetPersistentPluginEnabled( name, enabled ) )
			return false;
		return enabled ? ( m_manager.IsPluginLoaded( name ) || m_manager.LoadPlugin( name ) ) : true;
	}
	void Print() const { m_manager.PrintPlugins(); }
	void ClientPutInServer( edict_t *entity, const char *playerName )
	{
	#ifndef CLIENT_DLL
		if ( entity )
			m_manager.ClientPutInServer( engine->IndexOfEdict( entity ), playerName );
#else
		(void)entity;
		(void)playerName;
#endif
	}
	void ClientDisconnect( edict_t *entity )
	{
	#ifndef CLIENT_DLL
		if ( entity )
			m_manager.ClientDisconnect( engine->IndexOfEdict( entity ) );
#else
		(void)entity;
#endif
	}

private:
	CLuaPluginManager m_manager;
	CLuaGameEventBridge m_eventBridge;
};

static CLuaGamePluginSystem g_LuaGamePluginSystem;

#ifdef CLIENT_DLL
CON_COMMAND( lua_client_plugins, "List loaded client Lua plugins" )
{
	g_LuaGamePluginSystem.Print();
}

CON_COMMAND( lua_client_reload, "Reload all client Lua plugins" )
{
	g_LuaGamePluginSystem.ReloadAll();
}

CON_COMMAND( lua_client_load, "lua_client_load <plugin.lua>" )
{
	if ( args.ArgC() < 2 )
		Warning( "lua_client_load <plugin.lua>\n" );
	else if ( !g_LuaGamePluginSystem.Load( args[1] ) )
		Warning( "Unable to load client Lua plugin '%s'\n", args[1] );
}

CON_COMMAND( lua_client_unload, "lua_client_unload <plugin>" )
{
	if ( args.ArgC() < 2 )
		Warning( "lua_client_unload <plugin>\n" );
	else if ( !g_LuaGamePluginSystem.Unload( args[1] ) )
		Warning( "Unable to unload client Lua plugin '%s'\n", args[1] );
}

CON_COMMAND( lua_client_permanent_enable, "lua_client_permanent_enable <plugin.lua>" )
{
	if ( args.ArgC() < 2 || !g_LuaGamePluginSystem.SetPermanent( args[1], true ) )
		Warning( "Unable to permanently enable client Lua plugin\n" );
}

CON_COMMAND( lua_client_permanent_disable, "lua_client_permanent_disable <plugin>" )
{
	if ( args.ArgC() < 2 || !g_LuaGamePluginSystem.SetPermanent( args[1], false ) )
		Warning( "Unable to permanently disable client Lua plugin\n" );
}

void LuaClientQueryGModList( const char *listName, CUtlVector< CUtlString > &outIds, CUtlVector< CUtlString > &outNames )
{
	outIds.RemoveAll();
	outNames.RemoveAll();
	if ( !s_pActiveGameLuaState || !listName || !listName[0] )
		return;
	lua_State *L = s_pActiveGameLuaState;
	lua_getglobal( L, "list" );
	if ( lua_istable( L, -1 ) )
	{
		lua_getfield( L, -1, "Get" );
		if ( lua_isfunction( L, -1 ) )
		{
			lua_pushstring( L, listName );
			if ( lua_pcall( L, 1, 1, 0 ) == 0 && lua_istable( L, -1 ) )
			{
				lua_pushnil( L );
				while ( lua_next( L, -2 ) != 0 )
				{
					const char *key = lua_isstring( L, -2 ) ? lua_tostring( L, -2 ) : NULL;
					const char *dispName = key;
					if ( lua_istable( L, -1 ) )
					{
						lua_getfield( L, -1, "Name" );
						if ( lua_isstring( L, -1 ) && lua_tostring( L, -1 )[0] )
							dispName = lua_tostring( L, -1 );
						lua_pop( L, 1 );
					}
					if ( key && key[0] )
					{
						outIds.AddToTail( CUtlString( key ) );
						outNames.AddToTail( CUtlString( dispName ? dispName : key ) );
					}
					lua_pop( L, 1 );
				}
				lua_pop( L, 1 );
			}
			else
			{
				lua_pop( L, 1 );
			}
		}
		else
		{
			lua_pop( L, 1 );
		}
	}
	lua_pop( L, 1 );
}

void LuaClientQueryGModSweps( CUtlVector< CUtlString > &outIds, CUtlVector< CUtlString > &outNames, CUtlVector< int > &outCategories )
{
	outIds.RemoveAll();
	outNames.RemoveAll();
	outCategories.RemoveAll();
	if ( !s_pActiveGameLuaState )
		return;
	lua_State *L = s_pActiveGameLuaState;
	lua_getglobal( L, "__gmod_list_all_swep_meta" );
	if ( lua_isfunction( L, -1 ) && lua_pcall( L, 0, 1, 0 ) == 0 && lua_istable( L, -1 ) )
	{
		int n = (int)lua_objlen( L, -1 );
		for ( int i = 1; i <= n; ++i )
		{
			lua_rawgeti( L, -1, i );
			if ( lua_istable( L, -1 ) )
			{
				lua_getfield( L, -1, "spawnable" );
				int sp = lua_isnumber( L, -1 ) ? (int)lua_tointeger( L, -1 ) : 1;
				lua_pop( L, 1 );
				if ( sp != 0 )
				{
					lua_getfield( L, -1, "name" );
					const char *id = lua_isstring( L, -1 ) ? lua_tostring( L, -1 ) : NULL;
					lua_getfield( L, -2, "print_name" );
					const char *pn = lua_isstring( L, -1 ) ? lua_tostring( L, -1 ) : id;
					lua_getfield( L, -3, "category" );
					int cat = lua_isnumber( L, -1 ) ? (int)lua_tointeger( L, -1 ) : 0;
					if ( id && id[0] )
					{
						outIds.AddToTail( CUtlString( id ) );
						outNames.AddToTail( CUtlString( ( pn && pn[0] ) ? pn : id ) );
						outCategories.AddToTail( cat );
					}
					lua_pop( L, 3 );
				}
			}
			lua_pop( L, 1 );
		}
		lua_pop( L, 1 );
	}
	else
	{
		lua_pop( L, 1 );
	}
}

CON_COMMAND( pp_mat_overlay, "GMod post-process material overlay compat stub (used by SWEP scopes)." )
{
	(void)args;
}

CON_COMMAND( lua_run_cl, "Execute a Lua snippet directly on the client Lua VM." )
{
	if ( !s_pActiveGameLuaState || args.ArgC() < 2 )
	{
		Warning( "Usage: lua_run_cl <lua code>\n" );
		return;
	}
	if ( luaL_dostring( s_pActiveGameLuaState, args.ArgS() ) != 0 )
	{
		Warning( "[Lua CL] %s\n", lua_tostring( s_pActiveGameLuaState, -1 ) );
		lua_pop( s_pActiveGameLuaState, 1 );
	}
}
#else
CON_COMMAND( lua_server_plugins, "List loaded server Lua plugins" )
{
	g_LuaGamePluginSystem.Print();
}

CON_COMMAND( lua_server_reload, "Reload all server Lua plugins" )
{
	g_LuaGamePluginSystem.ReloadAll();
}

CON_COMMAND( lua_server_load, "lua_server_load <plugin.lua>" )
{
	if ( args.ArgC() < 2 )
		Warning( "lua_server_load <plugin.lua>\n" );
	else if ( !g_LuaGamePluginSystem.Load( args[1] ) )
		Warning( "Unable to load server Lua plugin '%s'\n", args[1] );
}

CON_COMMAND( lua_server_unload, "lua_server_unload <plugin>" )
{
	if ( args.ArgC() < 2 )
		Warning( "lua_server_unload <plugin>\n" );
	else if ( !g_LuaGamePluginSystem.Unload( args[1] ) )
		Warning( "Unable to unload server Lua plugin '%s'\n", args[1] );
}

CON_COMMAND( lua_server_permanent_enable, "lua_server_permanent_enable <plugin.lua>" )
{
	if ( args.ArgC() < 2 || !g_LuaGamePluginSystem.SetPermanent( args[1], true ) )
		Warning( "Unable to permanently enable server Lua plugin\n" );
}

CON_COMMAND( lua_server_permanent_disable, "lua_server_permanent_disable <plugin>" )
{
	if ( args.ArgC() < 2 || !g_LuaGamePluginSystem.SetPermanent( args[1], false ) )
		Warning( "Unable to permanently disable server Lua plugin\n" );
}

CON_COMMAND( lua_run, "Execute a Lua snippet directly on the server Lua VM." )
{
	if ( !s_pActiveGameLuaState || args.ArgC() < 2 )
	{
		Warning( "Usage: lua_run <lua code>\n" );
		return;
	}
	if ( luaL_dostring( s_pActiveGameLuaState, args.ArgS() ) != 0 )
	{
		Warning( "[Lua SV] %s\n", lua_tostring( s_pActiveGameLuaState, -1 ) );
		lua_pop( s_pActiveGameLuaState, 1 );
	}
}

CON_COMMAND( gmod_give_swep, "Give and immediately equip a registered GMod Lua SWEP." )
{
	if ( args.ArgC() < 2 )
	{
		Warning( "Usage: gmod_give_swep <weapon_classname>\n" );
		return;
	}
	const char *classname = args[1];
	CBasePlayer *pPlayer = UTIL_GetCommandClient();
	if ( !pPlayer )
		pPlayer = UTIL_PlayerByIndex( 1 );
	if ( !pPlayer || !pPlayer->IsAlive() )
	{
		Warning( "[GMod SWEP] No active alive player.\n" );
		return;
	}

	// If player already carries this SWEP, switch straight to it
	for ( int i = 0; i < MAX_WEAPONS; ++i )
	{
		CBaseCombatWeapon *pExisting = pPlayer->GetWeapon( i );
		CLuaWeaponEntity *pLuaWpn = pExisting ? dynamic_cast< CLuaWeaponEntity * >( pExisting ) : NULL;
		if ( pLuaWpn && !Q_stricmp( pLuaWpn->GetLuaDefinition(), classname ) )
		{
			pPlayer->Weapon_Switch( pLuaWpn );
			Msg( "[GMod SWEP] Switched to %s\n", classname );
			return;
		}
	}

	if ( !s_LuaServerManager || !s_LuaServerManager->HasCustomDefinition( "weapon", classname ) )
	{
		// Fall back to standard engine weapon if not a Lua SWEP
		CBaseEntity *pStd = pPlayer->GiveNamedItem( classname );
		if ( pStd )
		{
			CBaseCombatWeapon *pStdWpn = dynamic_cast< CBaseCombatWeapon * >( pStd );
			if ( pStdWpn )
				pPlayer->Weapon_Switch( pStdWpn );
			return;
		}
		Warning( "[GMod SWEP] Weapon '%s' is not registered. Run 'gmod_list_sweps' to see available SWEPs.\n", classname );
		return;
	}

	// If inventory is at MAX_WEAPONS (48), replace the oldest inactive Lua weapon so SpawnMenu picks always succeed
	{
		int ownedCount = 0;
		CLuaWeaponEntity *pOldestInactive = NULL;
		CBaseCombatWeapon *pActive = pPlayer->GetActiveWeapon();
		for ( int i = 0; i < MAX_WEAPONS; ++i )
		{
			CBaseCombatWeapon *w = pPlayer->GetWeapon( i );
			if ( !w ) continue;
			++ownedCount;
			if ( !pOldestInactive && w != pActive )
				pOldestInactive = dynamic_cast< CLuaWeaponEntity * >( w );
		}
		if ( ownedCount >= MAX_WEAPONS && pOldestInactive )
		{
			pPlayer->Weapon_Detach( pOldestInactive );
			UTIL_Remove( pOldestInactive );
		}
	}

	CBaseEntity *pItem = CreateEntityByName( "lua_weapon" );
	if ( !pItem )
		return;
	CLuaWeaponEntity *pLuaWpn = static_cast< CLuaWeaponEntity * >( pItem );
	pLuaWpn->SetLuaDefinition( classname );
	pLuaWpn->SetLocalOrigin( pPlayer->GetLocalOrigin() );
	pLuaWpn->AddSpawnFlags( SF_NORESPAWN );
	pLuaWpn->Precache();
	DispatchSpawn( pLuaWpn );
	if ( !pLuaWpn->IsMarkedForDeletion() )
	{
		pLuaWpn->AssignUniqueSlotForPlayer( pPlayer );
		if ( !pLuaWpn->IsLuaMeleeWeapon() && pLuaWpn->GetPrimaryAmmoType() >= 0 )
		{
			int ammoIdx = pLuaWpn->GetPrimaryAmmoType();
			int cat = pLuaWpn->GetLuaWeaponCategory();
			int baseClip = MAX( pLuaWpn->GetMaxClip1(), pLuaWpn->GetDefaultClip1() );
			int targetReserve = ( cat == LUA_WPN_THROWABLE ) ? clamp( MAX( baseClip * 3, 6 ), 6, 12 )
			                  : ( cat == LUA_WPN_LAUNCHER )  ? clamp( MAX( baseClip * 3, 8 ), 8, 15 )
			                  : clamp( MAX( baseClip * 2, 120 ), 120, 640 );
			int curAmmo = pPlayer->GetAmmoCount( ammoIdx );
			if ( curAmmo < targetReserve )
				pPlayer->GiveAmmo( targetReserve - curAmmo, ammoIdx, true );
		}
		pPlayer->Weapon_Equip( pLuaWpn );
		pPlayer->Weapon_Switch( pLuaWpn );
		static const char *s_CatNames[4] = { "Ranged", "Melee", "Throwable", "Launcher" };
		Msg( "[GMod SWEP] Equipped '%s' [%s] (slot=%d pos=%d clip=%d ammo=%d vm=%s)\n",
			classname, s_CatNames[clamp( pLuaWpn->GetLuaWeaponCategory(), 0, 3 )],
			pLuaWpn->GetSlot(), pLuaWpn->GetPosition(), pLuaWpn->GetMaxClip1(), pLuaWpn->GetPrimaryAmmoType(), pLuaWpn->GetViewModel() );
	}
}

CON_COMMAND( gmod_give_all_sweps, "Give all registered GMod Lua SWEPs to the player." )
{
	CBasePlayer *pPlayer = UTIL_GetCommandClient();
	if ( !pPlayer )
		pPlayer = UTIL_PlayerByIndex( 1 );
	if ( !pPlayer || !pPlayer->IsAlive() || !s_pActiveGameLuaState || !s_LuaServerManager )
	{
		Warning( "[GMod SWEP] No active alive player or Lua VM.\n" );
		return;
	}

	CUtlVector< CUtlString > swepNames;
	lua_State *L = s_pActiveGameLuaState;
	lua_getglobal( L, "weapons" );
	if ( lua_istable( L, -1 ) )
	{
		lua_getfield( L, -1, "GetList" );
		if ( lua_isfunction( L, -1 ) && lua_pcall( L, 0, 1, 0 ) == 0 && lua_istable( L, -1 ) )
		{
			int n = (int)lua_objlen( L, -1 );
			for ( int i = 1; i <= n; ++i )
			{
				lua_rawgeti( L, -1, i );
				if ( lua_istable( L, -1 ) )
				{
					lua_getfield( L, -1, "ClassName" );
					if ( lua_isstring( L, -1 ) )
					{
						const char *cn = lua_tostring( L, -1 );
						if ( cn && cn[0] )
							swepNames.AddToTail( CUtlString( cn ) );
					}
					lua_pop( L, 1 );
				}
				lua_pop( L, 1 );
			}
			lua_pop( L, 1 );
		}
		else
		{
			lua_pop( L, 1 );
		}
	}
	lua_pop( L, 1 );

	int granted = 0;
	CLuaWeaponEntity *pFirstNew = NULL;
	for ( int i = 0; i < swepNames.Count(); ++i )
	{
		const char *cn = swepNames[i].Get();
		if ( !s_LuaServerManager->HasCustomDefinition( "weapon", cn ) )
			continue;
		if ( Q_stristr( cn, "_base" ) || s_LuaServerManager->GetCustomDefinitionInt( "weapon", cn, "spawnable", 1 ) == 0 )
			continue;

		bool owned = false;
		int ownedCount = 0;
		for ( int w = 0; w < MAX_WEAPONS; ++w )
		{
			CBaseCombatWeapon *pEx = pPlayer->GetWeapon( w );
			if ( !pEx )
				continue;
			++ownedCount;
			CLuaWeaponEntity *pLuaEx = dynamic_cast< CLuaWeaponEntity * >( pEx );
			if ( pLuaEx && !Q_stricmp( pLuaEx->GetLuaDefinition(), cn ) )
				owned = true;
		}
		// Always leave 12 inventory slots free so HL2 vanilla campaign weapons can always be picked up
		if ( owned || ownedCount >= ( MAX_WEAPONS - 12 ) )
			continue;

		CBaseEntity *pItem = CreateEntityByName( "lua_weapon" );
		if ( !pItem )
			continue;
		CLuaWeaponEntity *pLuaWpn = static_cast< CLuaWeaponEntity * >( pItem );
		pLuaWpn->SetLuaDefinition( cn );
		pLuaWpn->SetLocalOrigin( pPlayer->GetLocalOrigin() );
		pLuaWpn->AddSpawnFlags( SF_NORESPAWN );
		pLuaWpn->Precache();
		DispatchSpawn( pLuaWpn );
		if ( !pLuaWpn->IsMarkedForDeletion() )
		{
			pLuaWpn->AssignUniqueSlotForPlayer( pPlayer );
			if ( !pLuaWpn->IsLuaMeleeWeapon() && pLuaWpn->GetPrimaryAmmoType() >= 0 )
			{
				int ammoIdx = pLuaWpn->GetPrimaryAmmoType();
				int cat = pLuaWpn->GetLuaWeaponCategory();
				int baseClip = MAX( pLuaWpn->GetMaxClip1(), pLuaWpn->GetDefaultClip1() );
				int targetReserve = ( cat == LUA_WPN_THROWABLE ) ? clamp( MAX( baseClip * 3, 6 ), 6, 12 )
				                  : ( cat == LUA_WPN_LAUNCHER )  ? clamp( MAX( baseClip * 3, 8 ), 8, 15 )
				                  : clamp( MAX( baseClip * 2, 120 ), 120, 640 );
				int curAmmo = pPlayer->GetAmmoCount( ammoIdx );
				if ( curAmmo < targetReserve )
					pPlayer->GiveAmmo( targetReserve - curAmmo, ammoIdx, true );
			}
			pPlayer->Weapon_Equip( pLuaWpn );
			if ( !pFirstNew )
				pFirstNew = pLuaWpn;
			++granted;
		}
	}
	if ( pFirstNew )
		pPlayer->Weapon_Switch( pFirstNew );
	Msg( "[GMod SWEP] Granted %d GMod weapons (total registered: %d).\n", granted, swepNames.Count() );
}

CON_COMMAND( gmod_spawn_lua_sent, "Spawn a GMod Lua SENT (or entity) where the player is aiming." )
{
	if ( args.ArgC() < 2 )
		return;
	CBasePlayer *pPlayer = UTIL_GetCommandClient();
	if ( !pPlayer ) pPlayer = UTIL_PlayerByIndex( 1 );
	if ( !pPlayer || !pPlayer->IsAlive() )
		return;

	const char *cls = args[1];
	Vector fwd;
	AngleVectors( pPlayer->EyeAngles(), &fwd );
	trace_t tr;
	UTIL_TraceLine( pPlayer->EyePosition(), pPlayer->EyePosition() + fwd * 1024.0f, MASK_SOLID, pPlayer, COLLISION_GROUP_NONE, &tr );
	Vector pos = tr.endpos + tr.plane.normal * 24.0f;

	CBaseEntity *pEnt = NULL;
	if ( s_LuaServerManager && s_LuaServerManager->HasCustomDefinition( "npc", cls ) )
	{
		bool nativeAI = s_LuaServerManager->GetCustomDefinitionInt( "npc", cls, "native_ai", 0 ) != 0;
		pEnt = CreateEntityByName( nativeAI ? "lua_ai_npc" : "lua_npc" );
		if ( pEnt )
		{
			if ( nativeAI ) static_cast< CLuaAINPCEntity * >( pEnt )->SetLuaDefinition( cls );
			else static_cast< CLuaNPCEntity * >( pEnt )->SetLuaDefinition( cls );
			pEnt->SetName( AllocPooledString( cls ) );
		}
	}
	else
	{
		pEnt = CreateEntityByName( cls );
	}
	if ( !pEnt )
	{
		Warning( "[GMod SENT] Unknown entity '%s'\n", cls );
		return;
	}
	pEnt->SetAbsOrigin( pos );
	pEnt->SetAbsAngles( QAngle( 0, pPlayer->EyeAngles().y + 180.0f, 0 ) );
	pEnt->Precache();
	DispatchSpawn( pEnt );
	pEnt->Activate();
	Msg( "[GMod SENT] Spawned '%s'\n", cls );
}

CON_COMMAND( gmod_spawn_lua_npc, "Spawn a GMod list.Set('NPC', ...) or Lua AI NPC where the player is aiming." )
{
	if ( args.ArgC() < 2 )
		return;
	CBasePlayer *pPlayer = UTIL_GetCommandClient();
	if ( !pPlayer ) pPlayer = UTIL_PlayerByIndex( 1 );
	if ( !pPlayer || !pPlayer->IsAlive() )
		return;

	const char *id = args[1];
	const char *overrideWeapon = ( args.ArgC() >= 3 && Q_stricmp( args[2], "default" ) != 0 ) ? args[2] : NULL;

	char npcClass[128]; Q_strncpy( npcClass, id, sizeof( npcClass ) );
	char npcModel[256] = "";
	char npcWeapon[128] = "";
	int npcHealth = 0;
	int npcSkin = 0;
	int npcSpawnFlags = 0;
	CUtlVector< CUtlString > kvKeys, kvVals;

	// Read list.Get("NPC")[id] if registered by an addon
	if ( s_pActiveGameLuaState )
	{
		lua_State *L = s_pActiveGameLuaState;
		lua_getglobal( L, "list" );
		if ( lua_istable( L, -1 ) )
		{
			lua_getfield( L, -1, "Get" );
			if ( lua_isfunction( L, -1 ) )
			{
				lua_pushstring( L, "NPC" );
				if ( lua_pcall( L, 1, 1, 0 ) == 0 && lua_istable( L, -1 ) )
				{
					lua_getfield( L, -1, id );
					if ( lua_istable( L, -1 ) )
					{
						lua_getfield( L, -1, "Class" );
						if ( lua_isstring( L, -1 ) ) Q_strncpy( npcClass, lua_tostring( L, -1 ), sizeof( npcClass ) );
						lua_pop( L, 1 );
						lua_getfield( L, -1, "Model" );
						if ( lua_isstring( L, -1 ) ) Q_strncpy( npcModel, lua_tostring( L, -1 ), sizeof( npcModel ) );
						lua_pop( L, 1 );
						lua_getfield( L, -1, "Health" );
						if ( lua_isnumber( L, -1 ) ) npcHealth = (int)lua_tointeger( L, -1 );
						else if ( lua_isstring( L, -1 ) ) npcHealth = atoi( lua_tostring( L, -1 ) );
						lua_pop( L, 1 );
						lua_getfield( L, -1, "Skin" );
						if ( lua_isnumber( L, -1 ) ) npcSkin = (int)lua_tointeger( L, -1 );
						lua_pop( L, 1 );
						lua_getfield( L, -1, "SpawnFlags" );
						if ( lua_isnumber( L, -1 ) ) npcSpawnFlags = (int)lua_tointeger( L, -1 );
						lua_pop( L, 1 );
						lua_getfield( L, -1, "Weapons" );
						if ( lua_istable( L, -1 ) )
						{
							lua_rawgeti( L, -1, 1 );
							if ( lua_isstring( L, -1 ) ) Q_strncpy( npcWeapon, lua_tostring( L, -1 ), sizeof( npcWeapon ) );
							lua_pop( L, 1 );
						}
						lua_pop( L, 1 );
						lua_getfield( L, -1, "KeyValues" );
						if ( lua_istable( L, -1 ) )
						{
							lua_pushnil( L );
							while ( lua_next( L, -2 ) != 0 )
							{
								if ( lua_isstring( L, -2 ) && ( lua_isstring( L, -1 ) || lua_isnumber( L, -1 ) ) )
								{
									kvKeys.AddToTail( CUtlString( lua_tostring( L, -2 ) ) );
									kvVals.AddToTail( CUtlString( lua_tostring( L, -1 ) ) );
								}
								lua_pop( L, 1 );
							}
						}
						lua_pop( L, 1 );
					}
					lua_pop( L, 2 );
				}
				else lua_pop( L, 1 );
			}
			else lua_pop( L, 1 );
		}
		lua_pop( L, 1 );
	}

	Vector fwd;
	AngleVectors( pPlayer->EyeAngles(), &fwd );
	trace_t tr;
	UTIL_TraceLine( pPlayer->EyePosition(), pPlayer->EyePosition() + fwd * 1024.0f, MASK_SOLID, pPlayer, COLLISION_GROUP_NONE, &tr );
	Vector pos = tr.endpos + tr.plane.normal * 16.0f;

	CBaseEntity *pEnt = NULL;
	if ( s_LuaServerManager && s_LuaServerManager->HasCustomDefinition( "npc", npcClass ) )
	{
		bool nativeAI = s_LuaServerManager->GetCustomDefinitionInt( "npc", npcClass, "native_ai", 0 ) != 0;
		pEnt = CreateEntityByName( nativeAI ? "lua_ai_npc" : "lua_npc" );
		if ( pEnt )
		{
			if ( nativeAI ) static_cast< CLuaAINPCEntity * >( pEnt )->SetLuaDefinition( npcClass );
			else static_cast< CLuaNPCEntity * >( pEnt )->SetLuaDefinition( npcClass );
		}
	}
	else
	{
		pEnt = CreateEntityByName( npcClass );
	}
	if ( !pEnt )
	{
		Warning( "[GMod NPC] Unknown NPC class '%s' (id='%s')\n", npcClass, id );
		return;
	}

	pEnt->SetAbsOrigin( pos );
	pEnt->SetAbsAngles( QAngle( 0, pPlayer->EyeAngles().y + 180.0f, 0 ) );
	if ( npcSpawnFlags )
		pEnt->AddSpawnFlags( npcSpawnFlags );
	if ( npcModel[0] )
	{
		CBaseEntity::PrecacheModel( npcModel, true );
		pEnt->KeyValue( "model", npcModel );
	}
	const char *finalWpn = overrideWeapon ? overrideWeapon : ( npcWeapon[0] ? npcWeapon : NULL );
	if ( finalWpn && finalWpn[0] )
		pEnt->KeyValue( "additionalequipment", finalWpn );
	for ( int i = 0; i < kvKeys.Count(); ++i )
		pEnt->KeyValue( kvKeys[i].Get(), kvVals[i].Get() );

	pEnt->Precache();
	DispatchSpawn( pEnt );
	if ( npcModel[0] )
		pEnt->SetModel( npcModel );
	if ( npcHealth > 0 )
	{
		pEnt->SetMaxHealth( npcHealth );
		pEnt->SetHealth( npcHealth );
	}
	if ( npcSkin > 0 )
	{
		if ( CBaseAnimating *anim = dynamic_cast< CBaseAnimating * >( pEnt ) )
			anim->m_nSkin = npcSkin;
	}
	pEnt->Activate();
	Msg( "[GMod NPC] Spawned '%s' (class=%s model=%s)\n", id, npcClass, npcModel[0] ? npcModel : "default" );
}

CON_COMMAND( gmod_spawn_lua_vehicle, "Spawn a GMod list.Set('Vehicles', ...) vehicle in front of the player." )
{
	if ( args.ArgC() < 2 )
		return;
	CBasePlayer *pPlayer = UTIL_GetCommandClient();
	if ( !pPlayer ) pPlayer = UTIL_PlayerByIndex( 1 );
	if ( !pPlayer || !pPlayer->IsAlive() )
		return;

	const char *id = args[1];
	char vehClass[128] = "prop_vehicle_jeep";
	char vehModel[256] = "models/buggy.mdl";
	char vehScript[256] = "scripts/vehicles/jeep_test.txt";
	CUtlVector< CUtlString > kvKeys, kvVals;

	if ( Q_stristr( id, "airboat" ) )
	{
		Q_strncpy( vehClass, "prop_vehicle_airboat", sizeof( vehClass ) );
		Q_strncpy( vehModel, "models/airboat.mdl", sizeof( vehModel ) );
		Q_strncpy( vehScript, "scripts/vehicles/airboat.txt", sizeof( vehScript ) );
	}
	else if ( Q_stristr( id, "pod" ) || Q_stristr( id, "chair" ) || Q_stristr( id, "seat" ) )
	{
		Q_strncpy( vehClass, "prop_vehicle_prisoner_pod", sizeof( vehClass ) );
		Q_strncpy( vehModel, "models/vehicles/prisoner_pod_inner.mdl", sizeof( vehModel ) );
		Q_strncpy( vehScript, "scripts/vehicles/prisoner_pod.txt", sizeof( vehScript ) );
	}

	if ( s_pActiveGameLuaState )
	{
		lua_State *L = s_pActiveGameLuaState;
		lua_getglobal( L, "list" );
		if ( lua_istable( L, -1 ) )
		{
			lua_getfield( L, -1, "Get" );
			if ( lua_isfunction( L, -1 ) )
			{
				lua_pushstring( L, "Vehicles" );
				if ( lua_pcall( L, 1, 1, 0 ) == 0 && lua_istable( L, -1 ) )
				{
					lua_getfield( L, -1, id );
					if ( lua_istable( L, -1 ) )
					{
						lua_getfield( L, -1, "Class" );
						if ( lua_isstring( L, -1 ) ) Q_strncpy( vehClass, lua_tostring( L, -1 ), sizeof( vehClass ) );
						lua_pop( L, 1 );
						lua_getfield( L, -1, "Model" );
						if ( lua_isstring( L, -1 ) ) Q_strncpy( vehModel, lua_tostring( L, -1 ), sizeof( vehModel ) );
						lua_pop( L, 1 );
						lua_getfield( L, -1, "KeyValues" );
						if ( lua_istable( L, -1 ) )
						{
							lua_pushnil( L );
							while ( lua_next( L, -2 ) != 0 )
							{
								if ( lua_isstring( L, -2 ) && ( lua_isstring( L, -1 ) || lua_isnumber( L, -1 ) ) )
								{
									const char *k = lua_tostring( L, -2 );
									const char *v = lua_tostring( L, -1 );
									if ( !Q_stricmp( k, "vehiclescript" ) )
										Q_strncpy( vehScript, v, sizeof( vehScript ) );
									else
									{
										kvKeys.AddToTail( CUtlString( k ) );
										kvVals.AddToTail( CUtlString( v ) );
									}
								}
								lua_pop( L, 1 );
							}
						}
						lua_pop( L, 1 );
					}
					lua_pop( L, 2 );
				}
				else lua_pop( L, 1 );
			}
			else lua_pop( L, 1 );
		}
		lua_pop( L, 1 );
	}

	// Map GMod jeep_old / prop_vehicle_jeep_old to HL2 prop_vehicle_jeep
	if ( !Q_stricmp( vehClass, "prop_vehicle_jeep_old" ) )
		Q_strncpy( vehClass, "prop_vehicle_jeep", sizeof( vehClass ) );

	CBaseEntity *pVeh = CreateEntityByName( vehClass );
	if ( !pVeh )
		pVeh = CreateEntityByName( "prop_vehicle_jeep" );
	if ( !pVeh )
	{
		Warning( "[GMod Vehicle] Unable to create vehicle '%s'\n", vehClass );
		return;
	}

	Vector fwd;
	AngleVectors( QAngle( 0, pPlayer->EyeAngles().y, 0 ), &fwd );
	Vector pos = pPlayer->GetAbsOrigin() + fwd * 180.0f + Vector( 0, 0, 40.0f );
	pVeh->SetAbsOrigin( pos );
	pVeh->SetAbsAngles( QAngle( 0, pPlayer->EyeAngles().y + 90.0f, 0 ) );

	if ( vehModel[0] )
	{
		CBaseEntity::PrecacheModel( vehModel, true );
		pVeh->KeyValue( "model", vehModel );
	}
	if ( vehScript[0] )
		pVeh->KeyValue( "vehiclescript", vehScript );
	for ( int i = 0; i < kvKeys.Count(); ++i )
		pVeh->KeyValue( kvKeys[i].Get(), kvVals[i].Get() );
	pVeh->KeyValue( "EnableGun", "1" );

	pVeh->Precache();
	DispatchSpawn( pVeh );
	pVeh->Activate();
	Msg( "[GMod Vehicle] Spawned '%s' (class=%s model=%s script=%s)\n", id, vehClass, vehModel, vehScript );
}

CON_COMMAND( gmod_list_sweps, "List all registered GMod Lua SWEPs." )
{
	if ( !s_pActiveGameLuaState )
		return;
	const char *script =
		"local list = weapons and weapons.GetList and weapons.GetList() or {}\n"
		"MsgN('[GMod SWEP] Registered SWEPs (' .. tostring(#list) .. '):')\n"
		"for _, w in ipairs(list) do\n"
		"  MsgN('  ' .. tostring(w.ClassName or '?') .. '  (' .. tostring(w.print_name or w.PrintName or '') .. ')')\n"
		"end\n";
	if ( luaL_dostring( s_pActiveGameLuaState, script ) != 0 )
	{
		Warning( "[GMod SWEP] %s\n", lua_tostring( s_pActiveGameLuaState, -1 ) );
		lua_pop( s_pActiveGameLuaState, 1 );
	}
}

void LuaServerPluginClientPutInServer( edict_t *entity, const char *playerName )
{
	g_LuaGamePluginSystem.ClientPutInServer( entity, playerName );
}

void LuaServerPluginClientDisconnect( edict_t *entity )
{
	g_LuaGamePluginSystem.ClientDisconnect( entity );
}

bool LuaServerPluginPlayerSay( CBaseEntity *player, const char *text )
{
	if ( !s_LuaServerManager || !player )
		return true;
	return s_LuaServerManager->PlayerSay( player->entindex(), text );
}

void LuaServerPluginClientNetworkMessage( CBaseEntity *player, const char *name, const char *payload )
{
	if ( !s_LuaServerManager || !player || !name || !name[0] )
		return;
	s_LuaServerManager->NetworkMessage( name, payload, player->entindex() );
}

bool LuaServerPluginEntityTakeDamage( CBaseEntity *entity, const CTakeDamageInfo &info )
{
	if ( !s_LuaServerManager || !entity )
		return true;
	return s_LuaServerManager->EntityTakeDamage( entity, info );
}
#endif

#ifndef CLIENT_DLL
void LuaServerPluginOnNPCKilled( CBaseEntity *npc, CBaseEntity *attacker, CBaseEntity *inflictor )
{
	if ( !npc || !s_pActiveGameLuaState )
		return;
	lua_State *L = s_pActiveGameLuaState;
	int top = lua_gettop( L );
	lua_getglobal( L, "hook" );
	if ( lua_istable( L, -1 ) )
	{
		lua_getfield( L, -1, "Run" );
		if ( lua_isfunction( L, -1 ) )
		{
			lua_pushstring( L, "OnNPCKilled" );
			SEng_PushEntityByIndex( L, npc->entindex(), NULL );
			if ( attacker ) SEng_PushEntityByIndex( L, attacker->entindex(), NULL ); else lua_getglobal( L, "NULL" );
			if ( inflictor ) SEng_PushEntityByIndex( L, inflictor->entindex(), NULL ); else lua_getglobal( L, "NULL" );
			if ( lua_pcall( L, 4, 0, 0 ) != 0 )
				lua_pop( L, 1 );
		}
	}
	lua_settop( L, top );
}
#endif
