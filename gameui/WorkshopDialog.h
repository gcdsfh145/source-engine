//========= Half-Life 2 20th Anniversary Workshop (GameUI VGUI Dialog) =======//
//
// Purpose: In-game VGUI dialog with dynamic resizing/zooming and Chinese/English
//          localization providing:
//   Tab 1: Installed Mods (enable/disable, priority reorder, mount, delete)
//   Tab 2: Browse Workshop (search, sort, subscriptions, ID download, progress)
//   Tab 3: Steam Account (QR login, password + Steam Guard, HTTP proxy)
//
//=============================================================================

#ifndef GAMEUI_WORKSHOP_DIALOG_H
#define GAMEUI_WORKSHOP_DIALOG_H
#ifdef _WIN32
#pragma once
#endif

#include <vgui_controls/Frame.h>

#include <memory>
#include <string>
#include <vector>

namespace vgui
{
	class Button;
	class ComboBox;
	class Label;
	class ListPanel;
	class Panel;
	class ProgressBar;
	class RichText;
	class TextEntry;
}

class CWorkshopRgbaPanel;
class CWorkshopLightboxPanel;

class CWorkshopDialog : public vgui::Frame
{
	DECLARE_CLASS_SIMPLE( CWorkshopDialog, vgui::Frame );

public:
	explicit CWorkshopDialog( vgui::Panel *parent );
	virtual ~CWorkshopDialog();

	virtual void Activate() OVERRIDE;
	virtual void ApplySchemeSettings( vgui::IScheme *pScheme ) OVERRIDE;
	virtual void PerformLayout() OVERRIDE;
	virtual void OnThink() OVERRIDE;
	virtual void OnCommand( const char *command ) OVERRIDE;
	virtual void OnKeyCodeTyped( vgui::KeyCode code ) OVERRIDE;

	MESSAGE_FUNC_PARAMS( OnItemSelected, "ItemSelected", data );
	MESSAGE_FUNC_PARAMS( OnTextChanged, "TextChanged", data );

private:
	struct AsyncState;

	enum ETab
	{
		kTabInstalled = 0,
		kTabBrowse = 1,
		kTabAccount = 2,
	};

	void BuildInstalledTab();
	void BuildBrowseTab();
	void BuildAccountTab();
	void SwitchTab( ETab tab );

	void ApplyLanguageTexts();
	void ApplyZoomStep( int delta );
	void ToggleMaximize();
	void ApplyDialogSize( int targetW, int targetH );
	const wchar_t *Tr( const wchar_t *zh, const wchar_t *en ) const;
	std::wstring TrUtf8( const std::string &zhUtf8, const std::string &enUtf8 ) const;

	void RefreshInstalledList();
	void RefreshBrowseList();
	void RefreshAccountStatusUi();
	void UpdateInstalledSelectionDetails();
	void UpdateBrowseSelectionDetails();

	void StartQueryWorkshop( int page );
	void StartDownloadByItem( const std::string &titleHint, uint64_t id );
	void StartPreviewFetch( const std::string &url, bool forBrowseTab );
	void StartQrLogin();
	void StartPasswordLogin();
	void StartSubmitGuardCode();
	void StartRefreshToken();
	void StartSubscribeToggle( bool subscribe );
	void StartCheckSelectedModUpdate();
	void SaveProxyFromInputs();

	void SetStatusTextUtf8( const std::string &utf8Msg );
	void SetStatusTextWide( const std::wstring &wideMsg );
	void OpenPreviewLightbox( CWorkshopRgbaPanel *sourcePanel, const std::string &titleUtf8 );
	void ClosePreviewLightbox();

	ETab m_ActiveTab;
	bool m_bChinese;
	int m_ZoomIndex;
	bool m_bMaximized;
	bool m_bUpdatingSortCombo;
	std::shared_ptr<AsyncState> m_Async;

	// Header tab & zoom/language buttons
	vgui::Button *m_pTabInstalledBtn;
	vgui::Button *m_pTabBrowseBtn;
	vgui::Button *m_pTabAccountBtn;
	vgui::Button *m_pZoomOutBtn;
	vgui::Button *m_pZoomInBtn;
	vgui::Button *m_pMaxBtn;
	vgui::Button *m_pLangBtn;

	// Global footer progress & status
	vgui::ProgressBar *m_pProgressBar;
	vgui::Label *m_pStatusLabel;

	// Tab container panels
	vgui::Panel *m_pInstalledPage;
	vgui::Panel *m_pBrowsePage;
	vgui::Panel *m_pAccountPage;

	// --- Tab 1: Installed Mods ---
	vgui::ListPanel *m_pInstalledList;
	CWorkshopRgbaPanel *m_pInstalledPreview;
	vgui::Button *m_pInstalledZoomBtn;
	vgui::RichText *m_pInstalledDesc;
	vgui::Button *m_pToggleBtn;
	vgui::Button *m_pMoveUpBtn;
	vgui::Button *m_pMoveDownBtn;
	vgui::Button *m_pApplyBtn;
	vgui::Button *m_pCheckUpdateBtn;
	vgui::Button *m_pDeleteBtn;
	vgui::Button *m_pScanBtn;

	// --- Tab 2: Browse & Download ---
	vgui::ComboBox *m_pSortCombo;
	vgui::TextEntry *m_pSearchEntry;
	vgui::Button *m_pSearchBtn;
	vgui::Button *m_pPrevPageBtn;
	vgui::Button *m_pNextPageBtn;
	vgui::Label *m_pPageLabel;
	vgui::Label *m_pDirectIdLabel;
	vgui::TextEntry *m_pDirectIdEntry;
	vgui::Button *m_pDownloadIdBtn;
	vgui::ListPanel *m_pBrowseList;
	CWorkshopRgbaPanel *m_pBrowsePreview;
	vgui::Button *m_pBrowseZoomBtn;
	vgui::RichText *m_pBrowseDesc;
	vgui::Button *m_pDownloadBtn;
	vgui::Button *m_pSubscribeBtn;
	vgui::Button *m_pUnsubscribeBtn;
	vgui::Button *m_pCancelDownloadBtn;

	// --- Tab 3: Steam Account & Proxy ---
	vgui::Label *m_pAccountStatusLabel;
	vgui::Button *m_pRefreshTokenBtn;
	vgui::Button *m_pLogoutBtn;
	vgui::Label *m_pUserLabel;
	vgui::TextEntry *m_pUserEntry;
	vgui::Label *m_pPassLabel;
	vgui::TextEntry *m_pPassEntry;
	vgui::Button *m_pPassLoginBtn;
	vgui::Label *m_pGuardLabel;
	vgui::TextEntry *m_pGuardEntry;
	vgui::Button *m_pSubmitGuardBtn;
	vgui::Button *m_pQrLoginBtn;
	CWorkshopRgbaPanel *m_pQrPanel;
	vgui::Label *m_pQrHintLabel;
	vgui::Label *m_pProxyLabel;
	vgui::TextEntry *m_pProxyHostEntry;
	vgui::TextEntry *m_pProxyPortEntry;
	vgui::Button *m_pSaveProxyBtn;
	vgui::Button *m_pClearProxyBtn;

	// Full-dialog pure-black image zoom viewer
	CWorkshopLightboxPanel *m_pLightbox;

	int m_CurrentBrowsePage;
	std::string m_LastPreviewUrl;
	std::string m_LastInstalledPreviewUrl;
	std::string m_SelectedBrowseTitle;
	std::string m_SelectedInstalledTitle;
};

#endif // GAMEUI_WORKSHOP_DIALOG_H
