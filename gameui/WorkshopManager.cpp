//========= Half-Life 2 20th Anniversary Workshop (Mod Manager & Mounting) ====//
//
// Purpose: Manages installed HL2 20th Anniversary Workshop mods, persists
//          load order & Steam session, and mounts VPKs/folders into IFileSystem.
//
//=============================================================================

#include "WorkshopManager.h"

#include "filesystem.h"
#include "KeyValues.h"
#include "tier1/strtools.h"
#include "tier0/dbg.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#include <algorithm>
#include <set>

// Do not include memdbgon.h (uses STL).

namespace
{

static bool IsMultiPartVpkChunk( const std::string &filename )
{
	// Skip data chunk files like "workshop_000.vpk", "pak01_012.vpk"
	// while keeping "workshop_dir.vpk" and standalone "mymod.vpk".
	size_t len = filename.size();
	if ( len < 9 ) return false;
	std::string lower = filename;
	for ( char &c : lower ) c = (char)tolower( (unsigned char)c );
	if ( lower.compare( len - 4, 4, ".vpk" ) != 0 ) return false;
	if ( len >= 8 && lower.compare( len - 8, 8, "_dir.vpk" ) == 0 ) return false;
	if ( lower[len - 8] == '_' &&
		isdigit( (unsigned char)lower[len - 7] ) &&
		isdigit( (unsigned char)lower[len - 6] ) &&
		isdigit( (unsigned char)lower[len - 5] ) )
	{
		return true;
	}
	return false;
}

static bool EndsWithIgnoreCase( const std::string &s, const char *suffix )
{
	size_t slen = strlen( suffix );
	if ( s.size() < slen ) return false;
	for ( size_t i = 0; i < slen; ++i )
	{
		if ( tolower( (unsigned char)s[s.size() - slen + i] ) != tolower( (unsigned char)suffix[i] ) )
			return false;
	}
	return true;
}

static bool PathExists( const std::string &path )
{
	struct stat st;
	return stat( path.c_str(), &st ) == 0;
}

static bool IsDirectory( const std::string &path )
{
	struct stat st;
	return stat( path.c_str(), &st ) == 0 && S_ISDIR( st.st_mode );
}

static uint64_t ComputePathSize( const std::string &path )
{
	struct stat st;
	if ( lstat( path.c_str(), &st ) != 0 ) return 0;
	if ( !S_ISDIR( st.st_mode ) ) return (uint64_t)st.st_size;

	uint64_t total = 0;
	DIR *d = opendir( path.c_str() );
	if ( !d ) return 0;
	struct dirent *ent;
	while ( ( ent = readdir( d ) ) != nullptr )
	{
		if ( strcmp( ent->d_name, "." ) == 0 || strcmp( ent->d_name, ".." ) == 0 )
			continue;
		total += ComputePathSize( path + "/" + ent->d_name );
	}
	closedir( d );
	return total;
}

static bool DeletePathRecursive( const std::string &path )
{
	struct stat st;
	if ( lstat( path.c_str(), &st ) != 0 ) return true;
	if ( !S_ISDIR( st.st_mode ) )
	{
		return unlink( path.c_str() ) == 0;
	}

	DIR *d = opendir( path.c_str() );
	if ( d )
	{
		struct dirent *ent;
		while ( ( ent = readdir( d ) ) != nullptr )
		{
			if ( strcmp( ent->d_name, "." ) == 0 || strcmp( ent->d_name, ".." ) == 0 )
				continue;
			DeletePathRecursive( path + "/" + ent->d_name );
		}
		closedir( d );
	}
	return rmdir( path.c_str() ) == 0;
}

static void EnsureDir( const std::string &path )
{
	if ( path.empty() ) return;
	std::string cur;
	for ( size_t i = 0; i < path.size(); ++i )
	{
		cur.push_back( path[i] );
		if ( path[i] == '/' && cur.size() > 1 )
			mkdir( cur.c_str(), 0755 );
	}
	mkdir( cur.c_str(), 0755 );
}

static bool HasLooseSourceContentDirs( const std::string &dir )
{
	static const char *kContentSubdirs[] = {
		"materials", "models", "sound", "maps", "scripts",
		"resource", "cfg", "particles", "scenes", "expressions"
	};
	for ( const char *sub : kContentSubdirs )
	{
		if ( IsDirectory( dir + "/" + sub ) )
			return true;
	}
	return false;
}

} // anonymous namespace

CWorkshopManager &CWorkshopManager::Instance()
{
	static CWorkshopManager s_Instance;
	return s_Instance;
}

void CWorkshopManager::InitializeAndMount()
{
	if ( m_Initialized )
		return;
	m_Initialized = true;

	WorkshopJni::InitFromCurrentThread();
	ResolveModRootDir();
	LoadAll();
	ScanLocalMods();
	int mounted = ApplyMountedMods();
	Msg( "[Workshop] Initialized (root=%s, mods=%d, mounted_paths=%d)\n",
		m_ModRootDir.c_str(), (int)m_Mods.size(), mounted );
}

void CWorkshopManager::ResolveModRootDir()
{
	m_ModRootDir.clear();
	if ( g_pFullFileSystem )
	{
		const char *pathIds[] = { "DEFAULT_WRITE_PATH", "MOD", "GAME" };
		for ( const char *pid : pathIds )
		{
			char buf[4096];
			buf[0] = '\0';
			int n = g_pFullFileSystem->GetSearchPath( pid, false, buf, sizeof( buf ) );
			if ( n <= 0 || buf[0] == '\0' )
				continue;

			const char *p = buf;
			while ( p && *p )
			{
				const char *semi = strchr( p, ';' );
				std::string entry = semi ? std::string( p, semi - p ) : std::string( p );
				while ( !entry.empty() && ( entry.back() == '/' || entry.back() == '\\' ) )
					entry.pop_back();
				if ( !entry.empty() && !EndsWithIgnoreCase( entry, ".vpk" ) && IsDirectory( entry ) )
				{
					m_ModRootDir = entry;
					break;
				}
				p = semi ? ( semi + 1 ) : nullptr;
			}
			if ( !m_ModRootDir.empty() )
				break;
		}
	}

	if ( m_ModRootDir.empty() )
	{
		const char *envPath = getenv( "VALVE_GAME_PATH" );
		if ( envPath && envPath[0] )
		{
			m_ModRootDir = std::string( envPath ) + "/hl2";
		}
	}
}

std::string CWorkshopManager::GetModRootDir() const
{
	return m_ModRootDir;
}

std::string CWorkshopManager::GetWorkshopRootDir() const
{
	if ( m_ModRootDir.empty() ) return "workshop";
	return m_ModRootDir + "/workshop";
}

std::string CWorkshopManager::GetModInstallDir( uint64_t publishedFileId ) const
{
	return GetWorkshopRootDir() + "/" + std::to_string( publishedFileId );
}

void CWorkshopManager::LoadAll()
{
	m_Mods.clear();
	m_Auth.Clear();
	m_Proxy = WorkshopJni::HttpProxyConfig();

	if ( m_ModRootDir.empty() )
		ResolveModRootDir();

	std::string wsRoot = GetWorkshopRootDir();

	// 1. Load workshop_mods.txt
	{
		std::string cfgPath = wsRoot + "/workshop_mods.txt";
		KeyValues *kv = new KeyValues( "WorkshopMods" );
		if ( g_pFullFileSystem && kv->LoadFromFile( g_pFullFileSystem, cfgPath.c_str(), nullptr ) )
		{
			for ( KeyValues *sub = kv->GetFirstTrueSubKey(); sub != nullptr; sub = sub->GetNextTrueSubKey() )
			{
				InstalledWorkshopMod mod;
				mod.uniqueKey = sub->GetName();
				mod.publishedFileId = strtoull( sub->GetString( "id", "0" ), nullptr, 10 );
				mod.title = sub->GetString( "title", mod.uniqueKey.c_str() );
				mod.author = sub->GetString( "author", "" );
				mod.description = sub->GetString( "description", "" );
				mod.previewUrl = sub->GetString( "preview_url", "" );
				mod.installPath = sub->GetString( "install_path", "" );
				mod.fileSize = strtoull( sub->GetString( "file_size", "0" ), nullptr, 10 );
				mod.timeUpdated = strtoull( sub->GetString( "time_updated", "0" ), nullptr, 10 );
				mod.enabled = sub->GetInt( "enabled", 1 ) != 0;
				mod.isLocalCustom = sub->GetInt( "is_local_custom", 0 ) != 0;

				if ( mod.installPath.empty() && mod.publishedFileId != 0 )
				{
					mod.installPath = GetModInstallDir( mod.publishedFileId );
				}
				if ( !mod.installPath.empty() && PathExists( mod.installPath ) )
				{
					m_Mods.push_back( std::move( mod ) );
				}
			}
		}
		kv->deleteThis();
	}

	// 2. Load steam_auth.cfg (plain line-based key=value so long JWT tokens are never truncated,
	// with fallback to legacy KeyValues format if migrating from older config).
	{
		std::string authPath = wsRoot + "/steam_auth.cfg";
		bool loadedPlain = false;
		if ( FILE *fp = fopen( authPath.c_str(), "rb" ) )
		{
			char line[8192];
			while ( fgets( line, sizeof( line ), fp ) )
			{
				size_t len = strlen( line );
				while ( len > 0 && ( line[len - 1] == '\r' || line[len - 1] == '\n' ) ) line[--len] = '\0';
				char *eq = strchr( line, '=' );
				if ( !eq ) continue;
				*eq = '\0';
				const char *k = line;
				const char *v = eq + 1;
				if ( strcmp( k, "account_name" ) == 0 ) { m_Auth.accountName = v; loadedPlain = true; }
				else if ( strcmp( k, "steamid" ) == 0 ) { m_Auth.steamId = strtoull( v, nullptr, 10 ); loadedPlain = true; }
				else if ( strcmp( k, "refresh_token" ) == 0 ) { m_Auth.refreshToken = v; loadedPlain = true; }
				else if ( strcmp( k, "access_token" ) == 0 ) { m_Auth.accessToken = v; loadedPlain = true; }
				else if ( strcmp( k, "depot_key_220" ) == 0 ) { m_Auth.cachedDepotKey220Hex = v; loadedPlain = true; }
				else if ( strcmp( k, "proxy_host" ) == 0 ) { m_Proxy.host = v; loadedPlain = true; }
				else if ( strcmp( k, "proxy_port" ) == 0 ) { m_Proxy.port = atoi( v ); loadedPlain = true; }
			}
			fclose( fp );
		}

		if ( !loadedPlain )
		{
			KeyValues *kv = new KeyValues( "SteamWorkshopAuth" );
			if ( g_pFullFileSystem && kv->LoadFromFile( g_pFullFileSystem, authPath.c_str(), nullptr ) )
			{
				m_Auth.accountName = kv->GetString( "account_name", "" );
				m_Auth.steamId = strtoull( kv->GetString( "steamid", "0" ), nullptr, 10 );
				m_Auth.refreshToken = kv->GetString( "refresh_token", "" );
				m_Auth.accessToken = kv->GetString( "access_token", "" );
				m_Auth.cachedDepotKey220Hex = kv->GetString( "depot_key_220", "" );
				m_Proxy.host = kv->GetString( "proxy_host", "" );
				m_Proxy.port = kv->GetInt( "proxy_port", 0 );
			}
			kv->deleteThis();
		}
		m_Auth.loggedIn = ( !m_Auth.refreshToken.empty() && m_Auth.steamId != 0 );
	}
}

void CWorkshopManager::SaveModsConfig() const
{
	std::string wsRoot = GetWorkshopRootDir();
	EnsureDir( wsRoot );

	std::string cfgPath = wsRoot + "/workshop_mods.txt";
	KeyValues *kv = new KeyValues( "WorkshopMods" );
	for ( const auto &mod : m_Mods )
	{
		KeyValues *sub = new KeyValues( mod.uniqueKey.c_str() );
		sub->SetString( "id", std::to_string( mod.publishedFileId ).c_str() );
		sub->SetString( "title", mod.title.c_str() );
		sub->SetString( "author", mod.author.c_str() );
		sub->SetString( "description", mod.description.c_str() );
		sub->SetString( "preview_url", mod.previewUrl.c_str() );
		sub->SetString( "install_path", mod.installPath.c_str() );
		sub->SetString( "file_size", std::to_string( mod.fileSize ).c_str() );
		sub->SetString( "time_updated", std::to_string( mod.timeUpdated ).c_str() );
		sub->SetInt( "enabled", mod.enabled ? 1 : 0 );
		sub->SetInt( "is_local_custom", mod.isLocalCustom ? 1 : 0 );
		kv->AddSubKey( sub );
	}
	if ( g_pFullFileSystem )
	{
		kv->SaveToFile( g_pFullFileSystem, cfgPath.c_str(), nullptr );
	}
	kv->deleteThis();
}

void CWorkshopManager::SaveAuthAndProxyConfig() const
{
	std::string wsRoot = GetWorkshopRootDir();
	EnsureDir( wsRoot );

	std::string authPath = wsRoot + "/steam_auth.cfg";
	if ( FILE *fp = fopen( authPath.c_str(), "wb" ) )
	{
		fprintf( fp, "account_name=%s\n", m_Auth.accountName.c_str() );
		fprintf( fp, "steamid=%llu\n", (unsigned long long)m_Auth.steamId );
		fprintf( fp, "refresh_token=%s\n", m_Auth.refreshToken.c_str() );
		fprintf( fp, "access_token=%s\n", m_Auth.accessToken.c_str() );
		fprintf( fp, "depot_key_220=%s\n", m_Auth.cachedDepotKey220Hex.c_str() );
		fprintf( fp, "proxy_host=%s\n", m_Proxy.host.c_str() );
		fprintf( fp, "proxy_port=%d\n", m_Proxy.port );
		fclose( fp );
	}
}

void CWorkshopManager::ScanLocalMods()
{
	if ( m_ModRootDir.empty() )
		ResolveModRootDir();

	std::set<std::string> knownPaths;
	for ( const auto &m : m_Mods )
	{
		knownPaths.insert( m.installPath );
	}

	bool changed = false;

	// 1. Scan <mod>/workshop/<numeric_id>
	std::string wsRoot = GetWorkshopRootDir();
	if ( DIR *d = opendir( wsRoot.c_str() ) )
	{
		struct dirent *ent;
		while ( ( ent = readdir( d ) ) != nullptr )
		{
			if ( ent->d_name[0] == '.' ) continue;
			std::string name = ent->d_name;
			std::string full = wsRoot + "/" + name;
			if ( !IsDirectory( full ) ) continue;
			if ( knownPaths.count( full ) ) continue;

			bool allDigits = !name.empty();
			for ( char c : name ) if ( !isdigit( (unsigned char)c ) ) { allDigits = false; break; }

			InstalledWorkshopMod mod;
			mod.publishedFileId = allDigits ? strtoull( name.c_str(), nullptr, 10 ) : 0;
			mod.uniqueKey = allDigits ? ( "ws_" + name ) : ( "local_" + name );
			mod.title = allDigits ? ( "Workshop #" + name ) : name;
			mod.installPath = full;
			mod.fileSize = ComputePathSize( full );
			mod.enabled = true;
			mod.isLocalCustom = !allDigits;
			m_Mods.push_back( std::move( mod ) );
			knownPaths.insert( full );
			changed = true;
		}
		closedir( d );
	}

	// 2. Also scan <mod>/workshop_disabled or <mod>/custom/*.vpk (optional local VPK discovery)
	std::string customRoot = m_ModRootDir + "/custom";
	if ( !m_ModRootDir.empty() && IsDirectory( customRoot ) )
	{
		if ( DIR *d = opendir( customRoot.c_str() ) )
		{
			struct dirent *ent;
			while ( ( ent = readdir( d ) ) != nullptr )
			{
				if ( ent->d_name[0] == '.' ) continue;
				std::string name = ent->d_name;
				std::string full = customRoot + "/" + name;
				if ( knownPaths.count( full ) ) continue;
				if ( !IsDirectory( full ) && ( !EndsWithIgnoreCase( name, ".vpk" ) || IsMultiPartVpkChunk( name ) ) )
					continue;

				InstalledWorkshopMod mod;
				mod.publishedFileId = 0;
				mod.uniqueKey = "custom_" + name;
				mod.title = "[Custom] " + name;
				mod.installPath = full;
				mod.fileSize = ComputePathSize( full );
				mod.enabled = true;
				mod.isLocalCustom = true;
				m_Mods.push_back( std::move( mod ) );
				knownPaths.insert( full );
				changed = true;
			}
			closedir( d );
		}
	}

	if ( changed )
	{
		SaveModsConfig();
	}
}

void CWorkshopManager::CollectMountTargetsForMod( const InstalledWorkshopMod &mod, std::vector<std::string> &outTargets ) const
{
	if ( mod.installPath.empty() || !PathExists( mod.installPath ) )
		return;

	if ( !IsDirectory( mod.installPath ) )
	{
		if ( EndsWithIgnoreCase( mod.installPath, ".vpk" ) && !IsMultiPartVpkChunk( mod.installPath ) )
		{
			outTargets.push_back( mod.installPath );
		}
		return;
	}

	// Collect top-level VPKs inside the workshop folder (e.g., workshop_dir.vpk or *.vpk)
	std::vector<std::string> vpks;
	std::vector<std::string> subdirs;
	if ( DIR *d = opendir( mod.installPath.c_str() ) )
	{
		struct dirent *ent;
		while ( ( ent = readdir( d ) ) != nullptr )
		{
			if ( ent->d_name[0] == '.' ) continue;
			std::string name = ent->d_name;
			std::string full = mod.installPath + "/" + name;
			if ( IsDirectory( full ) )
			{
				subdirs.push_back( full );
			}
			else if ( EndsWithIgnoreCase( name, ".vpk" ) && !IsMultiPartVpkChunk( name ) )
			{
				vpks.push_back( full );
			}
		}
		closedir( d );
	}

	std::sort( vpks.begin(), vpks.end() );
	for ( const auto &v : vpks )
	{
		outTargets.push_back( v );
	}

	// If loose content folders exist directly inside installPath, mount installPath itself
	if ( HasLooseSourceContentDirs( mod.installPath ) )
	{
		outTargets.push_back( mod.installPath );
	}
	else if ( vpks.empty() )
	{
		// Check one level deeper (some mods pack a single root subfolder containing VPKs or materials/)
		for ( const auto &sub : subdirs )
		{
			if ( HasLooseSourceContentDirs( sub ) )
			{
				outTargets.push_back( sub );
			}
			if ( DIR *sd = opendir( sub.c_str() ) )
			{
				struct dirent *sent;
				while ( ( sent = readdir( sd ) ) != nullptr )
				{
					if ( sent->d_name[0] == '.' ) continue;
					std::string sname = sent->d_name;
					std::string sfull = sub + "/" + sname;
					if ( !IsDirectory( sfull ) && EndsWithIgnoreCase( sname, ".vpk" ) && !IsMultiPartVpkChunk( sname ) )
					{
						outTargets.push_back( sfull );
					}
				}
				closedir( sd );
			}
		}
	}
}

int CWorkshopManager::ApplyMountedMods()
{
	if ( !g_pFullFileSystem )
		return 0;

	// Unmount previously mounted Workshop paths cleanly
	for ( const auto &oldPath : m_CurrentlyMountedPaths )
	{
		g_pFullFileSystem->RemoveSearchPath( oldPath.c_str(), "GAME" );
		g_pFullFileSystem->RemoveSearchPath( oldPath.c_str(), "MOD" );
	}
	m_CurrentlyMountedPaths.clear();

	// Mount enabled mods in reverse priority order with PATH_ADD_TO_HEAD
	// so m_Mods[0] ends up at the very top of the filesystem search path.
	for ( int i = (int)m_Mods.size() - 1; i >= 0; --i )
	{
		const InstalledWorkshopMod &mod = m_Mods[i];
		if ( !mod.enabled )
			continue;

		std::vector<std::string> targets;
		CollectMountTargetsForMod( mod, targets );
		for ( int t = (int)targets.size() - 1; t >= 0; --t )
		{
			const std::string &path = targets[t];
			g_pFullFileSystem->AddSearchPath( path.c_str(), "GAME", PATH_ADD_TO_HEAD );
			g_pFullFileSystem->AddSearchPath( path.c_str(), "MOD", PATH_ADD_TO_HEAD );
			m_CurrentlyMountedPaths.push_back( path );
			Msg( "[Workshop] Mounted: %s\n", path.c_str() );
		}
	}

	return (int)m_CurrentlyMountedPaths.size();
}

const InstalledWorkshopMod *CWorkshopManager::FindModById( uint64_t publishedFileId ) const
{
	if ( publishedFileId == 0 ) return nullptr;
	for ( const auto &m : m_Mods )
	{
		if ( m.publishedFileId == publishedFileId ) return &m;
	}
	return nullptr;
}

int CWorkshopManager::FindModIndexByKey( const std::string &uniqueKey ) const
{
	for ( size_t i = 0; i < m_Mods.size(); ++i )
	{
		if ( m_Mods[i].uniqueKey == uniqueKey ) return (int)i;
	}
	return -1;
}

void CWorkshopManager::RegisterDownloadedMod( const WorkshopSteam::WorkshopItem &item, const std::string &installDir )
{
	std::string key = "ws_" + std::to_string( item.publishedFileId );
	int idx = FindModIndexByKey( key );
	uint64_t actualSize = ComputePathSize( installDir );

	if ( idx >= 0 )
	{
		InstalledWorkshopMod &m = m_Mods[idx];
		if ( !item.title.empty() ) m.title = item.title;
		if ( !item.creator.empty() ) m.author = item.creator;
		if ( !item.description.empty() ) m.description = item.description;
		if ( !item.previewUrl.empty() ) m.previewUrl = item.previewUrl;
		m.installPath = installDir;
		m.fileSize = ( actualSize > 0 ) ? actualSize : item.fileSize;
		m.timeUpdated = item.timeUpdated;
	}
	else
	{
		InstalledWorkshopMod m;
		m.publishedFileId = item.publishedFileId;
		m.uniqueKey = key;
		m.title = item.title.empty() ? ( "Workshop #" + std::to_string( item.publishedFileId ) ) : item.title;
		m.author = item.creator;
		m.description = item.description;
		m.previewUrl = item.previewUrl;
		m.installPath = installDir;
		m.fileSize = ( actualSize > 0 ) ? actualSize : item.fileSize;
		m.timeUpdated = item.timeUpdated;
		m.enabled = true;
		m.isLocalCustom = false;
		m_Mods.insert( m_Mods.begin(), std::move( m ) ); // newest installed at top priority
	}

	SaveModsConfig();
	ApplyMountedMods();
}

bool CWorkshopManager::SetModEnabled( const std::string &uniqueKey, bool enabled )
{
	int idx = FindModIndexByKey( uniqueKey );
	if ( idx < 0 ) return false;
	m_Mods[idx].enabled = enabled;
	SaveModsConfig();
	return true;
}

bool CWorkshopManager::ToggleModEnabled( const std::string &uniqueKey )
{
	int idx = FindModIndexByKey( uniqueKey );
	if ( idx < 0 ) return false;
	m_Mods[idx].enabled = !m_Mods[idx].enabled;
	SaveModsConfig();
	return true;
}

bool CWorkshopManager::MoveMod( const std::string &uniqueKey, int delta )
{
	int idx = FindModIndexByKey( uniqueKey );
	if ( idx < 0 ) return false;
	int target = idx + delta;
	if ( target < 0 || target >= (int)m_Mods.size() ) return false;
	std::swap( m_Mods[idx], m_Mods[target] );
	SaveModsConfig();
	return true;
}

bool CWorkshopManager::DeleteMod( const std::string &uniqueKey )
{
	int idx = FindModIndexByKey( uniqueKey );
	if ( idx < 0 ) return false;

	std::string pathToRemove = m_Mods[idx].installPath;
	m_Mods.erase( m_Mods.begin() + idx );
	SaveModsConfig();
	ApplyMountedMods(); // unmount before removing files on disk

	if ( !pathToRemove.empty() )
	{
		DeletePathRecursive( pathToRemove );
	}
	return true;
}
