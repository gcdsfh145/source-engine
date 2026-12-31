//========= Half-Life 2 20th Anniversary Workshop (Mod Manager & Mounting) ====//
//
// Purpose: Persists installed Workshop / custom mods, Steam auth & proxy
//          settings, and dynamically mounts/unmounts VPKs and folders into
//          the Source Engine filesystem in user-defined priority order.
//
//=============================================================================

#ifndef GAMEUI_WORKSHOP_MANAGER_H
#define GAMEUI_WORKSHOP_MANAGER_H
#ifdef _WIN32
#pragma once
#endif

#include <stdint.h>
#include <string>
#include <vector>

#include "WorkshopJniBridge.h"
#include "WorkshopSteamClient.h"

struct InstalledWorkshopMod
{
	uint64_t publishedFileId = 0; // 0 for manually dropped local custom VPK/folder
	std::string uniqueKey;        // e.g. "ws_12345678" or "custom_mymod.vpk"
	std::string title;
	std::string author;
	std::string description;
	std::string previewUrl;
	std::string installPath;      // absolute path to mod folder or standalone .vpk
	uint64_t fileSize = 0;
	uint64_t timeUpdated = 0;
	bool enabled = true;
	bool isLocalCustom = false;
};

class CWorkshopManager
{
public:
	static CWorkshopManager &Instance();

	// Called once during CGameUI::Initialize() to load config and mount enabled mods.
	void InitializeAndMount();

	std::string GetModRootDir() const;
	std::string GetWorkshopRootDir() const;
	std::string GetModInstallDir( uint64_t publishedFileId ) const;

	// Config persistence
	void LoadAll();
	void SaveModsConfig() const;
	void SaveAuthAndProxyConfig() const;

	// Scan <mod>/workshop/* and <mod>/custom/* for untracked local mods
	void ScanLocalMods();

	// Mount/unmount enabled mods into g_pFullFileSystem ("GAME" & "MOD")
	int ApplyMountedMods();

	// Mod list operations (index 0 = highest load priority)
	const std::vector<InstalledWorkshopMod> &GetMods() const { return m_Mods; }
	const InstalledWorkshopMod *FindModById( uint64_t publishedFileId ) const;
	int FindModIndexByKey( const std::string &uniqueKey ) const;

	void RegisterDownloadedMod( const WorkshopSteam::WorkshopItem &item, const std::string &installDir );
	bool SetModEnabled( const std::string &uniqueKey, bool enabled );
	bool ToggleModEnabled( const std::string &uniqueKey );
	bool MoveMod( const std::string &uniqueKey, int delta ); // -1 up, +1 down
	bool DeleteMod( const std::string &uniqueKey );

	// Auth & Proxy state
	WorkshopSteam::SteamAuthState &Auth() { return m_Auth; }
	const WorkshopSteam::SteamAuthState &Auth() const { return m_Auth; }
	WorkshopJni::HttpProxyConfig &Proxy() { return m_Proxy; }
	const WorkshopJni::HttpProxyConfig &Proxy() const { return m_Proxy; }

private:
	CWorkshopManager() = default;

	void ResolveModRootDir();
	void CollectMountTargetsForMod( const InstalledWorkshopMod &mod, std::vector<std::string> &outTargets ) const;

	std::string m_ModRootDir;
	std::vector<InstalledWorkshopMod> m_Mods;
	std::vector<std::string> m_CurrentlyMountedPaths;
	WorkshopSteam::SteamAuthState m_Auth;
	WorkshopJni::HttpProxyConfig m_Proxy;
	bool m_Initialized = false;
};

#endif // GAMEUI_WORKSHOP_MANAGER_H
