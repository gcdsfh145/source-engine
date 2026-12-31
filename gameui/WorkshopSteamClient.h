//========= Half-Life 2 20th Anniversary Workshop (Steam Protocol Client) ====//
//
// Purpose: Implements Steam IAuthenticationService (QR + Password/Guard),
//          IPublishedFileService / ISteamRemoteStorage Workshop browsing,
//          subscriptions, and Steam CM WebSocket + SteamPipe UGC downloader.
//
//=============================================================================

#ifndef GAMEUI_WORKSHOP_STEAM_CLIENT_H
#define GAMEUI_WORKSHOP_STEAM_CLIENT_H
#ifdef _WIN32
#pragma once
#endif

#include <stdint.h>
#include <string>
#include <vector>
#include <functional>
#include <atomic>

#include "WorkshopJniBridge.h"

namespace WorkshopSteam
{

static const uint32_t kHL2AppId = 220;

enum EWorkshopSort
{
	kSortPopular = 0,
	kSortMostSubscribed = 1,
	kSortRecent = 2,
	kSortSubscribed = 3,
};

enum EGuardType
{
	kGuardNone = 0,
	kGuardEmailCode = 2,
	kGuardDeviceCode = 3,
	kGuardDeviceConfirm = 4,
};

struct SteamAuthState
{
	bool loggedIn = false;
	uint64_t steamId = 0;
	std::string accountName;
	std::string refreshToken;
	std::string accessToken;
	std::string cachedDepotKey220Hex; // 64 hex chars for HL2 AppID 220 depot AES key

	void Clear()
	{
		loggedIn = false;
		steamId = 0;
		accountName.clear();
		refreshToken.clear();
		accessToken.clear();
	}
};

struct AuthSession
{
	bool active = false;
	bool isQr = false;
	bool hadRemoteInteraction = false;
	uint64_t clientId = 0;
	uint64_t steamId = 0;
	std::string requestIdBase64;
	std::string challengeUrl;
	std::string accountName;
	EGuardType requiredGuard = kGuardNone;
	int pollIntervalSec = 5;
};

struct WorkshopItem
{
	uint64_t publishedFileId = 0;
	uint32_t appId = kHL2AppId;
	uint64_t hcontentFile = 0;
	uint64_t fileSize = 0;
	uint64_t timeUpdated = 0;
	uint32_t subscriptions = 0;
	std::string title;
	std::string description;
	std::string creator;
	std::string previewUrl;
	std::string fileUrl;
	std::string filename;
};

struct DownloadProgress
{
	std::string stage;
	uint64_t bytesDone = 0;
	uint64_t bytesTotal = 0;
	int chunksDone = 0;
	int chunksTotal = 0;
};

using DownloadProgressFn = std::function<void( const DownloadProgress & )>;

// --- Authentication ---------------------------------------------------------
bool BeginQrLogin(
	const WorkshopJni::HttpProxyConfig &proxy,
	AuthSession &outSession,
	std::string &outError );

bool BeginPasswordLogin(
	const std::string &username,
	const std::string &password,
	const WorkshopJni::HttpProxyConfig &proxy,
	AuthSession &outSession,
	std::string &outError );

bool SubmitSteamGuardCode(
	const AuthSession &session,
	const std::string &code,
	EGuardType codeType,
	const WorkshopJni::HttpProxyConfig &proxy,
	std::string &outError );

// Polls an active QR or credential auth session.
// Returns true if HTTP succeeded; check outAuth.loggedIn vs outStillPending.
bool PollAuthSession(
	AuthSession &ioSession,
	const WorkshopJni::HttpProxyConfig &proxy,
	SteamAuthState &outAuth,
	bool &outStillPending,
	std::string &outError );

bool RefreshAccessToken(
	SteamAuthState &ioAuth,
	const WorkshopJni::HttpProxyConfig &proxy,
	std::string &outError );

// --- Workshop Catalog & Subscriptions ---------------------------------------
bool QueryWorkshop(
	const SteamAuthState &auth,
	EWorkshopSort sortMode,
	const std::string &searchText,
	int page,
	int perPage,
	const WorkshopJni::HttpProxyConfig &proxy,
	std::vector<WorkshopItem> &outItems,
	int &outTotal,
	std::string &outError );

bool GetPublishedFileDetails(
	const std::vector<uint64_t> &ids,
	const WorkshopJni::HttpProxyConfig &proxy,
	std::vector<WorkshopItem> &outItems,
	std::string &outError );

bool SetItemSubscribed(
	const SteamAuthState &auth,
	uint64_t publishedFileId,
	bool subscribe,
	const WorkshopJni::HttpProxyConfig &proxy,
	std::string &outError );

bool DownloadPreviewImage(
	const std::string &url,
	const WorkshopJni::HttpProxyConfig &proxy,
	std::vector<uint8_t> &outRgba,
	int &outWidth,
	int &outHeight,
	std::string &outError );

// --- SteamPipe & Legacy UGC Downloader --------------------------------------
// Downloads all files of `item` into `destDir` (e.g. "<mod>/workshop/<id>").
// Updates `ioAuth` with refreshed access_token / cached Depot 220 key on success.
// Returns true on success and populates outWrittenFiles with relative paths.
bool DownloadWorkshopItem(
	SteamAuthState &ioAuth,
	const WorkshopItem &item,
	const std::string &destDir,
	const WorkshopJni::HttpProxyConfig &proxy,
	std::atomic<bool> &cancelFlag,
	DownloadProgressFn progressCb,
	std::vector<std::string> &outWrittenFiles,
	std::string &outError );

} // namespace WorkshopSteam

#endif // GAMEUI_WORKSHOP_STEAM_CLIENT_H
