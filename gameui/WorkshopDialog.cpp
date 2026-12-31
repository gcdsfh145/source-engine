//========= Half-Life 2 20th Anniversary Workshop (GameUI VGUI Dialog) =======//
//
// Purpose: Implements the in-game HL2 20th Anniversary Workshop VGUI dialog
//          with dynamic resize/zoom, Chinese/English UI switching, built-in
//          Steam login (QR + password/guard), Workshop browsing, SteamPipe
//          downloads, preview textures, and Mod management.
//
//=============================================================================

#include "WorkshopDialog.h"
#include "WorkshopManager.h"
#include "WorkshopSteamClient.h"
#include "WorkshopJniBridge.h"
#include "EngineInterface.h"

#include <bitmap/imageformat.h>
#include <vgui/ISurface.h>
#include <vgui/KeyCode.h>
#include <vgui/MouseCode.h>
#include <vgui_controls/Button.h>
#include <vgui_controls/ComboBox.h>
#include <vgui_controls/Label.h>
#include <vgui_controls/ListPanel.h>
#include <vgui_controls/ProgressBar.h>
#include <vgui_controls/RichText.h>
#include <vgui_controls/TextEntry.h>
#include <KeyValues.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <mutex>
#include <thread>

// Do not include memdbgon.h (uses std::thread / STL).

using namespace vgui;

// ============================================================================
// Helper: VGUI RGBA Texture Panel (used for QR codes & Workshop thumbnails)
// ============================================================================

static int NextPowerOfTwo( int v )
{
	int p = 1;
	while ( p < v && p < 2048 )
	{
		p <<= 1;
	}
	return p;
}

class CWorkshopRgbaPanel : public Panel
{
	DECLARE_CLASS_SIMPLE( CWorkshopRgbaPanel, Panel );

public:
	CWorkshopRgbaPanel( Panel *parent, const char *name )
		: BaseClass( parent, name ),
		  m_iTextureId( -1 ),
		  m_ImgW( 0 ),
		  m_ImgH( 0 ),
		  m_TexPotW( 0 ),
		  m_TexPotH( 0 ),
		  m_bHasTexture( false ),
		  m_bDrawBorder( true ),
		  m_pClickTarget( nullptr )
	{
		SetPaintBackgroundEnabled( false );
		SetBgColor( Color( 0, 0, 0, 255 ) );
	}

	virtual ~CWorkshopRgbaPanel()
	{
		DestroyTexture();
	}

	void SetClickAction( Panel *target, const char *command )
	{
		m_pClickTarget = target;
		m_ClickCommand = command ? command : "";
	}

	void SetDrawBorder( bool drawBorder )
	{
		m_bDrawBorder = drawBorder;
	}

	bool HasImage() const
	{
		return m_bHasTexture && !m_RawRgba.empty() && m_ImgW > 0 && m_ImgH > 0;
	}

	const std::vector<uint8_t> &GetRawRgba() const { return m_RawRgba; }
	int GetImageWidth() const { return m_ImgW; }
	int GetImageHeight() const { return m_ImgH; }

	void SetRgbaImage( const uint8_t *rgba, int w, int h, bool linearFilter )
	{
		(void)linearFilter;
		if ( !rgba || w <= 0 || h <= 0 || !surface() )
		{
			ClearImage();
			return;
		}

		// Always destroy the previous GPU texture so old images can never stack
		// or leave uninitialized POT padding / purple checkerboards behind.
		DestroyTexture();

		const size_t rawBytes = (size_t)w * (size_t)h * 4;
		m_RawRgba.assign( rgba, rgba + rawBytes );

		const int potW = NextPowerOfTwo( w );
		const int potH = NextPowerOfTwo( h );
		std::vector<uint8_t> potBuf( (size_t)potW * (size_t)potH * 4, 0 );
		// Fill full POT texture with opaque pure black (0, 0, 0, 255)
		for ( size_t i = 3; i < potBuf.size(); i += 4 )
		{
			potBuf[i] = 255;
		}

		const size_t rowBytes = (size_t)w * 4;
		for ( int y = 0; y < h; ++y )
		{
			uint8_t *dst = potBuf.data() + (size_t)y * (size_t)potW * 4;
			const uint8_t *src = rgba + (size_t)y * rowBytes;
			memcpy( dst, src, rowBytes );
			// Replicate last column by 1px to avoid bilinear black seam at right edge
			if ( w < potW )
			{
				memcpy( dst + rowBytes, src + (size_t)( w - 1 ) * 4, 4 );
			}
		}
		// Replicate last row by 1px to avoid bilinear black seam at bottom edge
		if ( h < potH )
		{
			uint8_t *dst = potBuf.data() + (size_t)h * (size_t)potW * 4;
			const uint8_t *src = potBuf.data() + (size_t)( h - 1 ) * (size_t)potW * 4;
			memcpy( dst, src, (size_t)std::min( w + 1, potW ) * 4 );
		}

		m_iTextureId = surface()->CreateNewTextureID( true );
		surface()->DrawSetTextureRGBAEx( m_iTextureId, potBuf.data(), potW, potH, IMAGE_FORMAT_RGBA8888 );

		m_ImgW = w;
		m_ImgH = h;
		m_TexPotW = potW;
		m_TexPotH = potH;
		m_bHasTexture = true;
		Repaint();
	}

	void ClearImage()
	{
		DestroyTexture();
		m_ImgW = 0;
		m_ImgH = 0;
		m_RawRgba.clear();
		Repaint();
	}

	virtual void OnMousePressed( MouseCode code ) OVERRIDE
	{
		if ( code == MOUSE_LEFT && m_pClickTarget && !m_ClickCommand.empty() && m_bHasTexture )
		{
			PostMessage( m_pClickTarget, new KeyValues( "Command", "command", m_ClickCommand.c_str() ) );
			return;
		}
		BaseClass::OnMousePressed( code );
	}

	virtual void Paint() OVERRIDE
	{
		int pw = 0, ph = 0;
		GetSize( pw, ph );

		// Pure solid black background
		surface()->DrawSetColor( 0, 0, 0, 255 );
		surface()->DrawFilledRect( 0, 0, pw, ph );

		if ( m_bHasTexture && m_iTextureId != -1 && m_ImgW > 0 && m_ImgH > 0 && m_TexPotW > 0 && m_TexPotH > 0 )
		{
			int pad = m_bDrawBorder ? 1 : 0;
			int availW = std::max( 1, pw - pad * 2 );
			int availH = std::max( 1, ph - pad * 2 );
			float scaleX = (float)availW / (float)m_ImgW;
			float scaleY = (float)availH / (float)m_ImgH;
			float scale = ( scaleX < scaleY ) ? scaleX : scaleY;
			int dw = std::max( 1, (int)( m_ImgW * scale + 0.5f ) );
			int dh = std::max( 1, (int)( m_ImgH * scale + 0.5f ) );
			int ox = pad + ( availW - dw ) / 2;
			int oy = pad + ( availH - dh ) / 2;

			float u1 = (float)m_ImgW / (float)m_TexPotW;
			float v1 = (float)m_ImgH / (float)m_TexPotH;

			surface()->DrawSetColor( 255, 255, 255, 255 );
			surface()->DrawSetTexture( m_iTextureId );
			surface()->DrawTexturedSubRect( ox, oy, ox + dw, oy + dh, 0.0f, 0.0f, u1, v1 );
		}

		if ( m_bDrawBorder )
		{
			surface()->DrawSetColor( 60, 60, 60, 255 );
			surface()->DrawOutlinedRect( 0, 0, pw, ph );
		}
	}

private:
	void DestroyTexture()
	{
		if ( m_iTextureId != -1 && surface() )
		{
			surface()->DestroyTextureID( m_iTextureId );
			m_iTextureId = -1;
		}
		m_bHasTexture = false;
		m_TexPotW = 0;
		m_TexPotH = 0;
	}

	int m_iTextureId;
	int m_ImgW;
	int m_ImgH;
	int m_TexPotW;
	int m_TexPotH;
	bool m_bHasTexture;
	bool m_bDrawBorder;
	std::vector<uint8_t> m_RawRgba;
	Panel *m_pClickTarget;
	std::string m_ClickCommand;
};

// ============================================================================
// Helper: Full-dialog Pure-Black Lightbox Viewer for Enlarged Mod Previews
// ============================================================================

class CWorkshopLightboxPanel : public Panel
{
	DECLARE_CLASS_SIMPLE( CWorkshopLightboxPanel, Panel );

public:
	CWorkshopLightboxPanel( Panel *parent, Panel *cmdTarget )
		: BaseClass( parent, "WorkshopLightbox" ),
		  m_pCmdTarget( cmdTarget )
	{
		SetPaintBackgroundEnabled( false );
		SetZPos( 200 );
		SetVisible( false );

		m_pTitleLabel = new Label( this, "LightboxTitle", "" );
		m_pCloseBtn = new Button( this, "LightboxClose", "Close", cmdTarget, "CloseLightbox" );
		m_pImagePanel = new CWorkshopRgbaPanel( this, "LightboxImage" );
		m_pImagePanel->SetDrawBorder( false );
		m_pImagePanel->SetClickAction( cmdTarget, "CloseLightbox" );
	}

	void ShowImage( const std::vector<uint8_t> &rgba, int w, int h, const wchar_t *title, const wchar_t *closeText )
	{
		m_pTitleLabel->SetText( title ? title : L"" );
		m_pCloseBtn->SetText( closeText ? closeText : L"Close" );
		m_pImagePanel->SetRgbaImage( rgba.data(), w, h, true );
		SetVisible( true );
		MoveToFront();
		InvalidateLayout( true );
		Repaint();
	}

	void HideImage()
	{
		m_pImagePanel->ClearImage();
		SetVisible( false );
	}

	virtual void PerformLayout() OVERRIDE
	{
		BaseClass::PerformLayout();
		int pw = 0, ph = 0;
		GetSize( pw, ph );
		if ( pw < 100 || ph < 100 ) return;

		const int pad = 10;
		const int topH = 28;
		const int closeW = 100;
		m_pTitleLabel->SetBounds( pad, pad, std::max( 80, pw - closeW - pad * 3 ), topH );
		m_pCloseBtn->SetBounds( pw - closeW - pad, pad, closeW, topH );
		m_pImagePanel->SetBounds( pad, pad + topH + 6, std::max( 60, pw - pad * 2 ), std::max( 60, ph - topH - pad * 2 - 6 ) );
	}

	virtual void OnMousePressed( MouseCode code ) OVERRIDE
	{
		if ( code == MOUSE_LEFT && m_pCmdTarget )
		{
			PostMessage( m_pCmdTarget, new KeyValues( "Command", "command", "CloseLightbox" ) );
			return;
		}
		BaseClass::OnMousePressed( code );
	}

	virtual void Paint() OVERRIDE
	{
		int pw = 0, ph = 0;
		GetSize( pw, ph );
		// Pure solid black overlay
		surface()->DrawSetColor( 0, 0, 0, 255 );
		surface()->DrawFilledRect( 0, 0, pw, ph );
		surface()->DrawSetColor( 85, 85, 85, 255 );
		surface()->DrawOutlinedRect( 0, 0, pw, ph );
	}

private:
	Panel *m_pCmdTarget;
	Label *m_pTitleLabel;
	Button *m_pCloseBtn;
	CWorkshopRgbaPanel *m_pImagePanel;
};

// ============================================================================
// UTF-8 <-> Wide & Formatting Helpers
// ============================================================================

namespace
{

static const float kZoomScales[] = { 0.72f, 0.85f, 1.00f, 1.15f, 1.30f, 1.48f };
static const int kZoomCount = (int)( sizeof( kZoomScales ) / sizeof( kZoomScales[0] ) );
static const int kDefaultZoomIndex = 2; // 1.00x
static const int kBaseWidth = 760;
static const int kBaseHeight = 470;

static std::wstring Utf8ToWide( const std::string &s )
{
	std::wstring out;
	out.reserve( s.size() );
	size_t i = 0;
	const size_t n = s.size();
	while ( i < n )
	{
		unsigned char c = (unsigned char)s[i];
		uint32_t cp = 0;
		if ( c < 0x80 )
		{
			cp = c;
			++i;
		}
		else if ( ( c & 0xE0 ) == 0xC0 && i + 1 < n )
		{
			cp = ( (uint32_t)( c & 0x1F ) << 6 ) | (uint32_t)( (unsigned char)s[i + 1] & 0x3F );
			i += 2;
		}
		else if ( ( c & 0xF0 ) == 0xE0 && i + 2 < n )
		{
			cp = ( (uint32_t)( c & 0x0F ) << 12 )
				| ( (uint32_t)( (unsigned char)s[i + 1] & 0x3F ) << 6 )
				| (uint32_t)( (unsigned char)s[i + 2] & 0x3F );
			i += 3;
		}
		else if ( ( c & 0xF8 ) == 0xF0 && i + 3 < n )
		{
			cp = ( (uint32_t)( c & 0x07 ) << 18 )
				| ( (uint32_t)( (unsigned char)s[i + 1] & 0x3F ) << 12 )
				| ( (uint32_t)( (unsigned char)s[i + 2] & 0x3F ) << 6 )
				| (uint32_t)( (unsigned char)s[i + 3] & 0x3F );
			i += 4;
		}
		else
		{
			cp = '?';
			++i;
		}

		if ( sizeof( wchar_t ) == 2 && cp > 0xFFFF )
		{
			cp -= 0x10000;
			out.push_back( (wchar_t)( 0xD800 + ( cp >> 10 ) ) );
			out.push_back( (wchar_t)( 0xDC00 + ( cp & 0x3FF ) ) );
		}
		else
		{
			out.push_back( (wchar_t)cp );
		}
	}
	return out;
}

static bool DetectSystemChineseLocale()
{
	const char *lang = getenv( "LANG" );
	if ( lang && ( V_stristr( lang, "zh" ) || V_stristr( lang, "chinese" ) ) )
		return true;
	if ( engine )
	{
		char uiLang[64];
		uiLang[0] = '\0';
		engine->GetUILanguage( uiLang, sizeof( uiLang ) );
		if ( V_stristr( uiLang, "chinese" ) || V_stristr( uiLang, "zh" ) )
			return true;
	}
	return false;
}

static std::string FormatByteSize( uint64_t bytes )
{
	char buf[64];
	if ( bytes >= 1024ull * 1024ull * 1024ull )
		snprintf( buf, sizeof( buf ), "%.2f GB", (double)bytes / ( 1024.0 * 1024.0 * 1024.0 ) );
	else if ( bytes >= 1024ull * 1024ull )
		snprintf( buf, sizeof( buf ), "%.1f MB", (double)bytes / ( 1024.0 * 1024.0 ) );
	else if ( bytes >= 1024ull )
		snprintf( buf, sizeof( buf ), "%.1f KB", (double)bytes / 1024.0 );
	else
		snprintf( buf, sizeof( buf ), "%llu B", (unsigned long long)bytes );
	return buf;
}

static uint64_t ParseWorkshopIdFromInput( const std::string &raw )
{
	size_t idPos = raw.find( "id=" );
	size_t start = ( idPos != std::string::npos ) ? ( idPos + 3 ) : 0;
	while ( start < raw.size() && !isdigit( (unsigned char)raw[start] ) ) ++start;
	size_t end = start;
	while ( end < raw.size() && isdigit( (unsigned char)raw[end] ) ) ++end;
	if ( end <= start ) return 0;
	return strtoull( raw.substr( start, end - start ).c_str(), nullptr, 10 );
}

static std::string GetTextEntryString( TextEntry *entry )
{
	if ( !entry ) return "";
	char buf[512];
	buf[0] = '\0';
	entry->GetText( buf, sizeof( buf ) );
	std::string s( buf );
	while ( !s.empty() && isspace( (unsigned char)s.back() ) ) s.pop_back();
	size_t lead = 0;
	while ( lead < s.size() && isspace( (unsigned char)s[lead] ) ) ++lead;
	return s.substr( lead );
}

static void SetColHeaderWide( ListPanel *list, int col, const wchar_t *text )
{
	if ( !list || !text ) return;
	std::wstring copy( text );
	list->SetColumnHeaderText( col, &copy[0] );
}

} // anonymous namespace

// ============================================================================
// Thread-safe Shared Async State (survives dialog close safely)
// ============================================================================

struct CWorkshopDialog::AsyncState
{
	std::mutex mtx;
	std::atomic<bool> cancelDownload{ false };
	std::atomic<bool> cancelAuthPoll{ false };
	std::atomic<bool> downloadActive{ false };
	std::atomic<bool> queryActive{ false };

	bool statusDirty = false;
	std::string statusText;

	bool progressDirty = false;
	float progressFrac = 0.0f;

	bool browseDirty = false;
	std::vector<WorkshopSteam::WorkshopItem> browseItems;
	int browseTotal = 0;

	bool installedDirty = false;
	bool completedDownloadPending = false;
	WorkshopSteam::WorkshopItem downloadedItem;
	std::string downloadedDir;

	bool accountDirty = false;
	WorkshopSteam::AuthSession activeAuthSession;
	bool qrDirty = false;
	std::vector<uint8_t> qrRgba;
	int qrW = 0;
	int qrH = 0;
	std::string qrHint;

	std::atomic<uint64_t> browsePreviewGen{ 0 };
	std::atomic<uint64_t> installedPreviewGen{ 0 };

	bool browsePreviewDirty = false;
	uint64_t browsePreviewResultGen = 0;
	std::vector<uint8_t> browsePreviewRgba;
	int browsePreviewW = 0;
	int browsePreviewH = 0;

	bool installedPreviewDirty = false;
	uint64_t installedPreviewResultGen = 0;
	std::vector<uint8_t> installedPreviewRgba;
	int installedPreviewW = 0;
	int installedPreviewH = 0;

	bool authSuccessPending = false;
	WorkshopSteam::SteamAuthState pendingAuth;

	bool authPatchPending = false;
	std::string patchedAccessToken;
	std::string patchedDepotKey220Hex;
};

// ============================================================================
// CWorkshopDialog Implementation
// ============================================================================

CWorkshopDialog::CWorkshopDialog( Panel *parent )
	: BaseClass( parent, "WorkshopDialog" ),
	  m_ActiveTab( kTabInstalled ),
	  m_bChinese( DetectSystemChineseLocale() ),
	  m_ZoomIndex( kDefaultZoomIndex ),
	  m_bMaximized( false ),
	  m_bUpdatingSortCombo( false ),
	  m_Async( std::make_shared<AsyncState>() ),
	  m_pTabInstalledBtn( nullptr ),
	  m_pTabBrowseBtn( nullptr ),
	  m_pTabAccountBtn( nullptr ),
	  m_pZoomOutBtn( nullptr ),
	  m_pZoomInBtn( nullptr ),
	  m_pMaxBtn( nullptr ),
	  m_pLangBtn( nullptr ),
	  m_pProgressBar( nullptr ),
	  m_pStatusLabel( nullptr ),
	  m_pInstalledPage( nullptr ),
	  m_pBrowsePage( nullptr ),
	  m_pAccountPage( nullptr ),
	  m_pInstalledList( nullptr ),
	  m_pInstalledPreview( nullptr ),
	  m_pInstalledZoomBtn( nullptr ),
	  m_pInstalledDesc( nullptr ),
	  m_pToggleBtn( nullptr ),
	  m_pMoveUpBtn( nullptr ),
	  m_pMoveDownBtn( nullptr ),
	  m_pApplyBtn( nullptr ),
	  m_pCheckUpdateBtn( nullptr ),
	  m_pDeleteBtn( nullptr ),
	  m_pScanBtn( nullptr ),
	  m_pSortCombo( nullptr ),
	  m_pSearchEntry( nullptr ),
	  m_pSearchBtn( nullptr ),
	  m_pPrevPageBtn( nullptr ),
	  m_pNextPageBtn( nullptr ),
	  m_pPageLabel( nullptr ),
	  m_pDirectIdLabel( nullptr ),
	  m_pDirectIdEntry( nullptr ),
	  m_pDownloadIdBtn( nullptr ),
	  m_pBrowseList( nullptr ),
	  m_pBrowsePreview( nullptr ),
	  m_pBrowseZoomBtn( nullptr ),
	  m_pBrowseDesc( nullptr ),
	  m_pDownloadBtn( nullptr ),
	  m_pSubscribeBtn( nullptr ),
	  m_pUnsubscribeBtn( nullptr ),
	  m_pCancelDownloadBtn( nullptr ),
	  m_pAccountStatusLabel( nullptr ),
	  m_pRefreshTokenBtn( nullptr ),
	  m_pLogoutBtn( nullptr ),
	  m_pUserLabel( nullptr ),
	  m_pUserEntry( nullptr ),
	  m_pPassLabel( nullptr ),
	  m_pPassEntry( nullptr ),
	  m_pPassLoginBtn( nullptr ),
	  m_pGuardLabel( nullptr ),
	  m_pGuardEntry( nullptr ),
	  m_pSubmitGuardBtn( nullptr ),
	  m_pQrLoginBtn( nullptr ),
	  m_pQrPanel( nullptr ),
	  m_pQrHintLabel( nullptr ),
	  m_pProxyLabel( nullptr ),
	  m_pProxyHostEntry( nullptr ),
	  m_pProxyPortEntry( nullptr ),
	  m_pSaveProxyBtn( nullptr ),
	  m_pClearProxyBtn( nullptr ),
	  m_pLightbox( nullptr ),
	  m_CurrentBrowsePage( 1 )
{
	SetDeleteSelfOnClose( true );
	SetSizeable( true );
	SetMinimumSize( 500, 340 );
	SetSize( kBaseWidth, kBaseHeight );

	// Header tab buttons + Zoom/Maximize/Language controls
	m_pTabInstalledBtn = new Button( this, "TabInstalled", "", this, "TabInstalled" );
	m_pTabBrowseBtn = new Button( this, "TabBrowse", "", this, "TabBrowse" );
	m_pTabAccountBtn = new Button( this, "TabAccount", "", this, "TabAccount" );
	m_pZoomOutBtn = new Button( this, "ZoomOut", "A-", this, "ZoomOut" );
	m_pZoomInBtn = new Button( this, "ZoomIn", "A+", this, "ZoomIn" );
	m_pMaxBtn = new Button( this, "Maximize", "", this, "ToggleMax" );
	m_pLangBtn = new Button( this, "ToggleLang", "", this, "ToggleLang" );

	// Page containers (transparent over pure-black dialog background)
	m_pInstalledPage = new Panel( this, "InstalledPage" );
	m_pInstalledPage->SetPaintBackgroundEnabled( false );
	m_pBrowsePage = new Panel( this, "BrowsePage" );
	m_pBrowsePage->SetPaintBackgroundEnabled( false );
	m_pAccountPage = new Panel( this, "AccountPage" );
	m_pAccountPage->SetPaintBackgroundEnabled( false );

	BuildInstalledTab();
	BuildBrowseTab();
	BuildAccountTab();

	// Global footer progress & status bar
	m_pProgressBar = new ProgressBar( this, "DownloadProgress" );
	m_pProgressBar->SetProgress( 0.0f );

	m_pStatusLabel = new Label( this, "StatusLabel", "" );

	// Full-dialog pure-black image lightbox overlay
	m_pLightbox = new CWorkshopLightboxPanel( this, this );

	ApplyLanguageTexts();
	SwitchTab( kTabInstalled );
	InvalidateLayout( true );
}

CWorkshopDialog::~CWorkshopDialog()
{
	m_Async->cancelAuthPoll.store( true );
	m_Async->cancelDownload.store( true );
}

void CWorkshopDialog::ApplySchemeSettings( IScheme *pScheme )
{
	BaseClass::ApplySchemeSettings( pScheme );
	if ( m_pInstalledPage ) m_pInstalledPage->SetPaintBackgroundEnabled( false );
	if ( m_pBrowsePage ) m_pBrowsePage->SetPaintBackgroundEnabled( false );
	if ( m_pAccountPage ) m_pAccountPage->SetPaintBackgroundEnabled( false );
}

void CWorkshopDialog::OnKeyCodeTyped( KeyCode code )
{
	if ( code == KEY_ESCAPE && m_pLightbox && m_pLightbox->IsVisible() )
	{
		ClosePreviewLightbox();
		return;
	}
	BaseClass::OnKeyCodeTyped( code );
}

void CWorkshopDialog::OpenPreviewLightbox( CWorkshopRgbaPanel *sourcePanel, const std::string &titleUtf8 )
{
	if ( !m_pLightbox || !sourcePanel || !sourcePanel->HasImage() )
	{
		SetStatusTextWide( Tr( L"当前没有可放大的预览图。", L"No preview image loaded to zoom." ) );
		return;
	}
	std::string caption = titleUtf8.empty()
		? ( m_bChinese ? "Mod 预览大图（点击图片或按关闭返回）" : "Mod Preview (click image or Close to return)" )
		: ( titleUtf8 + ( m_bChinese ? "  —  点击图片返回" : "  —  Click image to close" ) );
	m_pLightbox->ShowImage(
		sourcePanel->GetRawRgba(),
		sourcePanel->GetImageWidth(),
		sourcePanel->GetImageHeight(),
		Utf8ToWide( caption ).c_str(),
		Tr( L"关闭大图", L"Close" ) );
}

void CWorkshopDialog::ClosePreviewLightbox()
{
	if ( m_pLightbox )
	{
		m_pLightbox->HideImage();
	}
}

const wchar_t *CWorkshopDialog::Tr( const wchar_t *zh, const wchar_t *en ) const
{
	return m_bChinese ? zh : en;
}

std::wstring CWorkshopDialog::TrUtf8( const std::string &zhUtf8, const std::string &enUtf8 ) const
{
	return Utf8ToWide( m_bChinese ? zhUtf8 : enUtf8 );
}

void CWorkshopDialog::BuildInstalledTab()
{
	m_pInstalledList = new ListPanel( m_pInstalledPage, "InstalledList" );
	m_pInstalledList->AddColumnHeader( 0, "Order", "#", 34 );
	m_pInstalledList->AddColumnHeader( 1, "State", "State", 58 );
	m_pInstalledList->AddColumnHeader( 2, "Title", "Mod Title", 220 );
	m_pInstalledList->AddColumnHeader( 3, "ID", "Workshop ID", 95 );
	m_pInstalledList->AddColumnHeader( 4, "Size", "Size", 70 );
	m_pInstalledList->AddActionSignalTarget( this );

	m_pInstalledPreview = new CWorkshopRgbaPanel( m_pInstalledPage, "InstalledPreview" );
	m_pInstalledPreview->SetClickAction( this, "ZoomInstalledPreview" );
	m_pInstalledZoomBtn = new Button( m_pInstalledPage, "InstalledZoomBtn", "", this, "ZoomInstalledPreview" );
	m_pInstalledDesc = new RichText( m_pInstalledPage, "InstalledDesc" );

	m_pToggleBtn = new Button( m_pInstalledPage, "ToggleBtn", "", this, "ToggleMod" );
	m_pMoveUpBtn = new Button( m_pInstalledPage, "MoveUpBtn", "", this, "MoveUp" );
	m_pMoveDownBtn = new Button( m_pInstalledPage, "MoveDownBtn", "", this, "MoveDown" );
	m_pApplyBtn = new Button( m_pInstalledPage, "ApplyBtn", "", this, "ApplyMounts" );
	m_pCheckUpdateBtn = new Button( m_pInstalledPage, "UpdateBtn", "", this, "UpdateMod" );
	m_pDeleteBtn = new Button( m_pInstalledPage, "DeleteBtn", "", this, "DeleteMod" );
	m_pScanBtn = new Button( m_pInstalledPage, "ScanBtn", "", this, "ScanLocal" );
}

void CWorkshopDialog::BuildBrowseTab()
{
	m_pSortCombo = new ComboBox( m_pBrowsePage, "SortCombo", 4, false );
	m_pSortCombo->AddActionSignalTarget( this );

	m_pSearchEntry = new TextEntry( m_pBrowsePage, "SearchEntry" );
	m_pSearchBtn = new Button( m_pBrowsePage, "SearchBtn", "", this, "SearchWorkshop" );
	m_pPrevPageBtn = new Button( m_pBrowsePage, "PrevPage", "", this, "PrevPage" );
	m_pPageLabel = new Label( m_pBrowsePage, "PageLabel", "P1" );
	m_pPageLabel->SetContentAlignment( Label::a_center );
	m_pNextPageBtn = new Button( m_pBrowsePage, "NextPage", "", this, "NextPage" );

	m_pDirectIdLabel = new Label( m_pBrowsePage, "DirectIdLbl", "" );
	m_pDirectIdEntry = new TextEntry( m_pBrowsePage, "DirectIdEntry" );
	m_pDownloadIdBtn = new Button( m_pBrowsePage, "DownloadIdBtn", "", this, "DownloadById" );

	m_pBrowseList = new ListPanel( m_pBrowsePage, "BrowseList" );
	m_pBrowseList->AddColumnHeader( 0, "Title", "Workshop Item", 250 );
	m_pBrowseList->AddColumnHeader( 1, "ID", "ID", 95 );
	m_pBrowseList->AddColumnHeader( 2, "Size", "Size", 70 );
	m_pBrowseList->AddColumnHeader( 3, "Status", "Local", 65 );
	m_pBrowseList->AddActionSignalTarget( this );

	m_pBrowsePreview = new CWorkshopRgbaPanel( m_pBrowsePage, "BrowsePreview" );
	m_pBrowsePreview->SetClickAction( this, "ZoomBrowsePreview" );
	m_pBrowseZoomBtn = new Button( m_pBrowsePage, "BrowseZoomBtn", "", this, "ZoomBrowsePreview" );
	m_pBrowseDesc = new RichText( m_pBrowsePage, "BrowseDesc" );

	m_pDownloadBtn = new Button( m_pBrowsePage, "DownloadBtn", "", this, "DownloadSelected" );
	m_pSubscribeBtn = new Button( m_pBrowsePage, "SubBtn", "", this, "SubscribeSelected" );
	m_pUnsubscribeBtn = new Button( m_pBrowsePage, "UnsubBtn", "", this, "UnsubscribeSelected" );
	m_pCancelDownloadBtn = new Button( m_pBrowsePage, "CancelDlBtn", "", this, "CancelDownload" );
}

void CWorkshopDialog::BuildAccountTab()
{
	m_pAccountStatusLabel = new Label( m_pAccountPage, "AcctStatus", "" );
	m_pRefreshTokenBtn = new Button( m_pAccountPage, "RefreshTokenBtn", "", this, "RefreshToken" );
	m_pLogoutBtn = new Button( m_pAccountPage, "LogoutBtn", "", this, "SteamLogout" );

	m_pUserLabel = new Label( m_pAccountPage, "UserLbl", "" );
	m_pUserEntry = new TextEntry( m_pAccountPage, "UserEntry" );
	m_pPassLabel = new Label( m_pAccountPage, "PassLbl", "" );
	m_pPassEntry = new TextEntry( m_pAccountPage, "PassEntry" );
	m_pPassEntry->SetTextHidden( true );
	m_pPassLoginBtn = new Button( m_pAccountPage, "PassLoginBtn", "", this, "PasswordLogin" );

	m_pGuardLabel = new Label( m_pAccountPage, "GuardLbl", "" );
	m_pGuardEntry = new TextEntry( m_pAccountPage, "GuardEntry" );
	m_pSubmitGuardBtn = new Button( m_pAccountPage, "SubmitGuardBtn", "", this, "SubmitGuard" );

	m_pQrLoginBtn = new Button( m_pAccountPage, "QrLoginBtn", "", this, "QrLogin" );
	m_pQrPanel = new CWorkshopRgbaPanel( m_pAccountPage, "QrPanel" );
	m_pQrHintLabel = new Label( m_pAccountPage, "QrHint", "" );
	m_pQrHintLabel->SetContentAlignment( Label::a_center );

	m_pProxyLabel = new Label( m_pAccountPage, "ProxyLbl", "" );
	m_pProxyHostEntry = new TextEntry( m_pAccountPage, "ProxyHost" );
	m_pProxyPortEntry = new TextEntry( m_pAccountPage, "ProxyPort" );
	m_pSaveProxyBtn = new Button( m_pAccountPage, "SaveProxyBtn", "", this, "SaveProxy" );
	m_pClearProxyBtn = new Button( m_pAccountPage, "ClearProxyBtn", "", this, "ClearProxy" );
}

void CWorkshopDialog::ApplyLanguageTexts()
{
	SetTitle( Tr( L"半条命2 创意工坊与 Mod 管理器", L"Half-Life 2 Workshop & Mod Manager" ), true );

	m_pTabInstalledBtn->SetText( Tr( L"1. 已安装 Mod", L"1. Installed Mods" ) );
	m_pTabBrowseBtn->SetText( Tr( L"2. 浏览创意工坊", L"2. Browse Workshop" ) );
	m_pTabAccountBtn->SetText( Tr( L"3. Steam 账号", L"3. Steam Account" ) );
	m_pZoomOutBtn->SetText( Tr( L"缩小", L"-" ) );
	m_pZoomInBtn->SetText( Tr( L"放大", L"+" ) );
	m_pMaxBtn->SetText( m_bMaximized ? Tr( L"还原", L"1:1" ) : Tr( L"全屏", L"Max" ) );
	m_pLangBtn->SetText( m_bChinese ? L"EN" : L"中文" );

	// Tab 1 texts
	SetColHeaderWide( m_pInstalledList, 0, L"#" );
	SetColHeaderWide( m_pInstalledList, 1, Tr( L"状态", L"State" ) );
	SetColHeaderWide( m_pInstalledList, 2, Tr( L"Mod 名称", L"Mod Title" ) );
	SetColHeaderWide( m_pInstalledList, 3, Tr( L"工坊 ID", L"Workshop ID" ) );
	SetColHeaderWide( m_pInstalledList, 4, Tr( L"大小", L"Size" ) );

	m_pToggleBtn->SetText( Tr( L"启用 / 禁用", L"Enable / Disable" ) );
	m_pMoveUpBtn->SetText( Tr( L"上移", L"Up" ) );
	m_pMoveDownBtn->SetText( Tr( L"下移", L"Down" ) );
	m_pApplyBtn->SetText( Tr( L"应用挂载", L"Apply Mounts" ) );
	m_pCheckUpdateBtn->SetText( Tr( L"更新 Mod", L"Update Mod" ) );
	m_pDeleteBtn->SetText( Tr( L"删除", L"Delete" ) );
	m_pScanBtn->SetText( Tr( L"扫描本地", L"Scan Local" ) );
	m_pInstalledZoomBtn->SetText( Tr( L"查看大图（点击预览图也可放大）", L"Zoom Preview (or click image)" ) );

	// Tab 2 texts
	int prevSort = m_pSortCombo->GetActiveItem();
	if ( prevSort < 0 || prevSort > 3 ) prevSort = 0;
	m_bUpdatingSortCombo = true;
	m_pSortCombo->RemoveAll();
	m_pSortCombo->AddItem( Tr( L"热门推荐", L"Popular" ), nullptr );
	m_pSortCombo->AddItem( Tr( L"最多订阅", L"Most Subscribed" ), nullptr );
	m_pSortCombo->AddItem( Tr( L"最新发布", L"Recent" ), nullptr );
	m_pSortCombo->AddItem( Tr( L"我的已订阅", L"My Subscribed" ), nullptr );
	m_pSortCombo->ActivateItem( prevSort );
	m_bUpdatingSortCombo = false;

	m_pSearchBtn->SetText( Tr( L"搜索 / 刷新", L"Search / Refresh" ) );
	m_pPrevPageBtn->SetText( Tr( L"< 上页", L"< Prev" ) );
	m_pNextPageBtn->SetText( Tr( L"下页 >", L"Next >" ) );
	m_pDirectIdLabel->SetText( Tr( L"工坊 ID 或链接:", L"Workshop ID / URL:" ) );
	m_pDownloadIdBtn->SetText( Tr( L"按 ID 下载", L"Download ID" ) );

	SetColHeaderWide( m_pBrowseList, 0, Tr( L"创意工坊条目", L"Workshop Item" ) );
	SetColHeaderWide( m_pBrowseList, 1, L"ID" );
	SetColHeaderWide( m_pBrowseList, 2, Tr( L"大小", L"Size" ) );
	SetColHeaderWide( m_pBrowseList, 3, Tr( L"已安装", L"Local" ) );

	m_pDownloadBtn->SetText( Tr( L"下载 / 更新", L"Download / Update" ) );
	m_pSubscribeBtn->SetText( Tr( L"订阅", L"Subscribe" ) );
	m_pUnsubscribeBtn->SetText( Tr( L"取消订阅", L"Unsubscribe" ) );
	m_pCancelDownloadBtn->SetText( Tr( L"取消下载", L"Cancel Download" ) );
	m_pBrowseZoomBtn->SetText( Tr( L"查看大图（点击预览图也可放大）", L"Zoom Preview (or click image)" ) );

	// Tab 3 texts
	m_pRefreshTokenBtn->SetText( Tr( L"刷新登录态", L"Refresh Session" ) );
	m_pLogoutBtn->SetText( Tr( L"退出登录", L"Logout" ) );
	m_pUserLabel->SetText( Tr( L"Steam 用户名:", L"Steam Username:" ) );
	m_pPassLabel->SetText( Tr( L"密码:", L"Password:" ) );
	m_pPassLoginBtn->SetText( Tr( L"账号密码登录", L"Login with Password" ) );
	m_pGuardLabel->SetText( Tr( L"Steam 令牌验证码 (手机 / 邮箱):", L"Steam Guard Code (Mobile / Email):" ) );
	m_pSubmitGuardBtn->SetText( Tr( L"提交验证码", L"Submit Code" ) );
	m_pQrLoginBtn->SetText( Tr( L"生成 Steam 扫码登录二维码", L"Generate Steam QR Login" ) );
	m_pQrHintLabel->SetText( Tr( L"使用手机 Steam App 扫码确认登录", L"Scan QR code using the Steam Mobile App." ) );
	m_pProxyLabel->SetText( Tr( L"可选 HTTP 代理 (主机 / 端口，例如 127.0.0.1 : 7890):", L"Optional HTTP Proxy (Host / Port, e.g. 127.0.0.1 : 7890):" ) );
	m_pSaveProxyBtn->SetText( Tr( L"保存代理", L"Save Proxy" ) );
	m_pClearProxyBtn->SetText( Tr( L"清除代理", L"Clear Proxy" ) );

	SetStatusTextWide( Tr(
		L"就绪。拖拽窗口边缘或点右上角 放大/缩小/全屏 可调整界面大小，列表越靠上优先级越高。",
		L"Ready. Drag borders or use +/-/Max to resize. Top mod has highest priority." ) );

	RefreshAccountStatusUi();
	RefreshInstalledList();
	RefreshBrowseList();
}

void CWorkshopDialog::ApplyDialogSize( int targetW, int targetH )
{
	int sw = 0, sh = 0;
	surface()->GetScreenSize( sw, sh );
	if ( sw > 0 ) targetW = std::min( targetW, std::max( 480, sw - 8 ) );
	if ( sh > 0 ) targetH = std::min( targetH, std::max( 320, sh - 8 ) );
	targetW = std::max( 500, targetW );
	targetH = std::max( 340, targetH );

	SetSize( targetW, targetH );
	MoveToCenterOfScreen();
	InvalidateLayout( true );
}

void CWorkshopDialog::ApplyZoomStep( int delta )
{
	m_bMaximized = false;
	m_ZoomIndex = std::max( 0, std::min( kZoomCount - 1, m_ZoomIndex + delta ) );
	float scale = kZoomScales[m_ZoomIndex];
	ApplyDialogSize( (int)( kBaseWidth * scale ), (int)( kBaseHeight * scale ) );
	m_pMaxBtn->SetText( Tr( L"全屏", L"Max" ) );

	char pct[32];
	snprintf( pct, sizeof( pct ), "%d%%", (int)( scale * 100.0f + 0.5f ) );
	SetStatusTextWide( TrUtf8(
		std::string( "界面缩放已调整为 " ) + pct,
		std::string( "Window scale set to " ) + pct ) );
}

void CWorkshopDialog::ToggleMaximize()
{
	m_bMaximized = !m_bMaximized;
	if ( m_bMaximized )
	{
		int sw = 0, sh = 0;
		surface()->GetScreenSize( sw, sh );
		if ( sw > 0 && sh > 0 )
		{
			ApplyDialogSize( sw - 12, sh - 12 );
		}
		else
		{
			ApplyDialogSize( 1080, 660 );
		}
	}
	else
	{
		float scale = kZoomScales[m_ZoomIndex];
		ApplyDialogSize( (int)( kBaseWidth * scale ), (int)( kBaseHeight * scale ) );
	}
	m_pMaxBtn->SetText( m_bMaximized ? Tr( L"还原", L"1:1" ) : Tr( L"全屏", L"Max" ) );
}

void CWorkshopDialog::PerformLayout()
{
	BaseClass::PerformLayout();

	int dw = 0, dh = 0;
	GetSize( dw, dh );
	if ( dw < 420 || dh < 300 ) return;

	const int pad = 10;
	const int gap = 6;
	const int topY = 30;
	const int hdrH = std::max( 24, std::min( 36, dh / 16 ) );
	const int footerH = 22;
	const int footerY = dh - footerH - pad;
	const int innerW = dw - pad * 2;

	// Header row: 3 tabs on left + [-][+][Max][Lang] on right
	const int toolBtnW = std::max( 38, std::min( 52, innerW / 15 ) );
	const int toolsTotalW = toolBtnW * 4 + gap * 3;
	const int tabsAvailW = std::max( 240, innerW - toolsTotalW - gap * 2 );
	const int tabW = ( tabsAvailW - gap * 2 ) / 3;

	m_pTabInstalledBtn->SetBounds( pad, topY, tabW, hdrH );
	m_pTabBrowseBtn->SetBounds( pad + ( tabW + gap ), topY, tabW, hdrH );
	m_pTabAccountBtn->SetBounds( pad + ( tabW + gap ) * 2, topY, tabW, hdrH );

	int tx = dw - pad - toolsTotalW;
	m_pZoomOutBtn->SetBounds( tx, topY, toolBtnW, hdrH );
	m_pZoomInBtn->SetBounds( tx + ( toolBtnW + gap ), topY, toolBtnW, hdrH );
	m_pMaxBtn->SetBounds( tx + ( toolBtnW + gap ) * 2, topY, toolBtnW, hdrH );
	m_pLangBtn->SetBounds( tx + ( toolBtnW + gap ) * 3, topY, toolBtnW, hdrH );

	// Footer row
	int progW = std::max( 130, std::min( 260, innerW / 3 ) );
	m_pProgressBar->SetBounds( pad, footerY + 2, progW, footerH - 4 );
	m_pStatusLabel->SetBounds( pad + progW + 10, footerY, innerW - progW - 10, footerH );

	// Page container
	const int pageY = topY + hdrH + gap;
	const int pageH = std::max( 180, footerY - pageY - gap );
	const int pageW = innerW;
	m_pInstalledPage->SetBounds( pad, pageY, pageW, pageH );
	m_pBrowsePage->SetBounds( pad, pageY, pageW, pageH );
	m_pAccountPage->SetBounds( pad, pageY, pageW, pageH );

	const int btnH = std::max( 26, std::min( 36, pageH / 11 ) );
	const int rowH = std::max( 24, std::min( 30, pageH / 13 ) );

	// ---- Tab 1: Installed Mods dynamic layout ----
	{
		int rightW = std::max( 210, std::min( 420, pageW * 38 / 100 ) );
		int leftW = pageW - rightW - gap;
		int listH = pageH - btnH - gap;
		int zoomBtnH = 22;

		m_pInstalledList->SetBounds( 0, 0, leftW, listH );
		int prevH = std::max( 116, std::min( 260, listH * 54 / 100 ) );
		m_pInstalledPreview->SetBounds( leftW + gap, 0, rightW, prevH );
		m_pInstalledZoomBtn->SetBounds( leftW + gap, prevH + 2, rightW, zoomBtnH );
		m_pInstalledDesc->SetBounds( leftW + gap, prevH + zoomBtnH + 5, rightW, std::max( 50, listH - prevH - zoomBtnH - 5 ) );

		// 7 bottom action buttons evenly distributed
		Button *btns[7] = { m_pToggleBtn, m_pMoveUpBtn, m_pMoveDownBtn, m_pApplyBtn, m_pCheckUpdateBtn, m_pDeleteBtn, m_pScanBtn };
		const int weights[7] = { 16, 10, 10, 15, 14, 11, 14 };
		int totalWeight = 90;
		int avail = pageW - gap * 6;
		int bx = 0;
		for ( int i = 0; i < 7; ++i )
		{
			int bw = ( i == 6 ) ? ( pageW - bx ) : ( avail * weights[i] / totalWeight );
			btns[i]->SetBounds( bx, pageH - btnH, bw, btnH );
			bx += bw + gap;
		}
	}

	// ---- Tab 2: Browse & Download dynamic layout ----
	{
		int y0 = 0;
		int sortW = std::max( 110, std::min( 165, pageW * 20 / 100 ) );
		int navBtnW = std::max( 52, std::min( 72, pageW * 9 / 100 ) );
		int pageLblW = 44;
		int searchBtnW = std::max( 88, std::min( 130, pageW * 16 / 100 ) );
		int searchEntryW = std::max( 80, pageW - sortW - searchBtnW - navBtnW * 2 - pageLblW - gap * 5 );

		int x = 0;
		m_pSortCombo->SetBounds( x, y0, sortW, rowH ); x += sortW + gap;
		m_pSearchEntry->SetBounds( x, y0, searchEntryW, rowH ); x += searchEntryW + gap;
		m_pSearchBtn->SetBounds( x, y0, searchBtnW, rowH ); x += searchBtnW + gap;
		m_pPrevPageBtn->SetBounds( x, y0, navBtnW, rowH ); x += navBtnW + gap;
		m_pPageLabel->SetBounds( x, y0 + 2, pageLblW, rowH - 4 ); x += pageLblW + gap;
		m_pNextPageBtn->SetBounds( x, y0, pageW - x, rowH );

		int y1 = rowH + gap;
		int idLblW = std::max( 110, std::min( 165, pageW * 22 / 100 ) );
		int idBtnW = std::max( 100, std::min( 170, pageW * 22 / 100 ) );
		int idEntryW = std::max( 100, pageW - idLblW - idBtnW - gap * 2 );
		m_pDirectIdLabel->SetBounds( 0, y1 + 2, idLblW, rowH - 4 );
		m_pDirectIdEntry->SetBounds( idLblW + gap, y1, idEntryW, rowH );
		m_pDownloadIdBtn->SetBounds( idLblW + gap + idEntryW + gap, y1, pageW - ( idLblW + gap + idEntryW + gap ), rowH );

		int contentY = y1 + rowH + gap;
		int contentH = std::max( 100, pageH - contentY - btnH - gap );
		int rightW = std::max( 210, std::min( 420, pageW * 38 / 100 ) );
		int leftW = pageW - rightW - gap;
		int zoomBtnH = 22;

		m_pBrowseList->SetBounds( 0, contentY, leftW, contentH );
		int prevH = std::max( 106, std::min( 250, contentH * 56 / 100 ) );
		m_pBrowsePreview->SetBounds( leftW + gap, contentY, rightW, prevH );
		m_pBrowseZoomBtn->SetBounds( leftW + gap, contentY + prevH + 2, rightW, zoomBtnH );
		m_pBrowseDesc->SetBounds( leftW + gap, contentY + prevH + zoomBtnH + 5, rightW, std::max( 46, contentH - prevH - zoomBtnH - 5 ) );

		// 4 bottom buttons
		int bAvail = pageW - gap * 3;
		int b0 = bAvail * 30 / 100;
		int b1 = bAvail * 20 / 100;
		int b2 = bAvail * 22 / 100;
		int b3 = pageW - b0 - b1 - b2 - gap * 3;
		m_pDownloadBtn->SetBounds( 0, pageH - btnH, b0, btnH );
		m_pSubscribeBtn->SetBounds( b0 + gap, pageH - btnH, b1, btnH );
		m_pUnsubscribeBtn->SetBounds( b0 + b1 + gap * 2, pageH - btnH, b2, btnH );
		m_pCancelDownloadBtn->SetBounds( b0 + b1 + b2 + gap * 3, pageH - btnH, b3, btnH );
	}

	// ---- Tab 3: Steam Account & Proxy dynamic layout ----
	{
		int topBtnW = std::max( 96, std::min( 140, pageW * 18 / 100 ) );
		int statusW = pageW - topBtnW * 2 - gap * 2;
		m_pAccountStatusLabel->SetBounds( 0, 0, statusW, rowH );
		m_pRefreshTokenBtn->SetBounds( statusW + gap, 0, topBtnW, rowH );
		m_pLogoutBtn->SetBounds( statusW + topBtnW + gap * 2, 0, pageW - ( statusW + topBtnW + gap * 2 ), rowH );

		int proxyBlockH = 20 + gap + btnH;
		int proxyY = pageH - proxyBlockH;

		int midY = rowH + 10;
		int midH = std::max( 140, proxyY - midY - 10 );
		int colGap = 18;
		int leftColW = ( pageW - colGap ) / 2;
		int rightColX = leftColW + colGap;
		int rightColW = pageW - rightColX;

		// Left column: password + guard
		int ly = midY;
		int lblH = 18;
		m_pUserLabel->SetBounds( 0, ly, leftColW, lblH ); ly += lblH + 2;
		m_pUserEntry->SetBounds( 0, ly, leftColW, rowH ); ly += rowH + 6;
		m_pPassLabel->SetBounds( 0, ly, leftColW, lblH ); ly += lblH + 2;
		m_pPassEntry->SetBounds( 0, ly, leftColW, rowH ); ly += rowH + 8;
		m_pPassLoginBtn->SetBounds( 0, ly, leftColW, btnH ); ly += btnH + 10;
		m_pGuardLabel->SetBounds( 0, ly, leftColW, lblH ); ly += lblH + 2;
		int submitW = std::max( 96, leftColW * 40 / 100 );
		m_pGuardEntry->SetBounds( 0, ly, leftColW - submitW - gap, rowH );
		m_pSubmitGuardBtn->SetBounds( leftColW - submitW, ly, submitW, rowH );

		// Right column: QR code login (scales up with window!)
		m_pQrLoginBtn->SetBounds( rightColX, midY, rightColW, btnH );
		int qrAvailH = std::max( 90, midH - btnH - 28 );
		int qrSide = std::min( rightColW - 12, qrAvailH );
		int qrX = rightColX + ( rightColW - qrSide ) / 2;
		int qrY = midY + btnH + 6;
		m_pQrPanel->SetBounds( qrX, qrY, qrSide, qrSide );
		m_pQrHintLabel->SetBounds( rightColX, qrY + qrSide + 4, rightColW, 20 );

		// Bottom proxy row
		m_pProxyLabel->SetBounds( 0, proxyY, pageW, 18 );
		int py = proxyY + 20 + 2;
		int portW = std::max( 72, std::min( 110, pageW * 14 / 100 ) );
		int pBtnW = std::max( 90, std::min( 146, pageW * 19 / 100 ) );
		int hostW = pageW - portW - pBtnW * 2 - gap * 3;
		m_pProxyHostEntry->SetBounds( 0, py, hostW, btnH );
		m_pProxyPortEntry->SetBounds( hostW + gap, py, portW, btnH );
		m_pSaveProxyBtn->SetBounds( hostW + portW + gap * 2, py, pBtnW, btnH );
		m_pClearProxyBtn->SetBounds( hostW + portW + pBtnW + gap * 3, py, pageW - ( hostW + portW + pBtnW + gap * 3 ), btnH );
	}

	if ( m_pLightbox )
	{
		m_pLightbox->SetBounds( 0, 0, dw, dh );
	}
}

void CWorkshopDialog::SwitchTab( ETab tab )
{
	m_ActiveTab = tab;
	m_pInstalledPage->SetVisible( tab == kTabInstalled );
	m_pBrowsePage->SetVisible( tab == kTabBrowse );
	m_pAccountPage->SetVisible( tab == kTabAccount );

	m_pTabInstalledBtn->SetSelected( tab == kTabInstalled );
	m_pTabBrowseBtn->SetSelected( tab == kTabBrowse );
	m_pTabAccountBtn->SetSelected( tab == kTabAccount );

	if ( tab == kTabInstalled )
	{
		RefreshInstalledList();
	}
	else if ( tab == kTabAccount )
	{
		RefreshAccountStatusUi();
	}
}

void CWorkshopDialog::Activate()
{
	CWorkshopManager::Instance().InitializeAndMount();
	CWorkshopManager::Instance().ScanLocalMods();

	const auto &proxy = CWorkshopManager::Instance().Proxy();
	m_pProxyHostEntry->SetText( proxy.host.c_str() );
	if ( proxy.port > 0 )
		m_pProxyPortEntry->SetText( std::to_string( proxy.port ).c_str() );
	else
		m_pProxyPortEntry->SetText( "" );

	RefreshInstalledList();
	RefreshAccountStatusUi();

	if ( m_bMaximized )
	{
		int sw = 0, sh = 0;
		surface()->GetScreenSize( sw, sh );
		if ( sw > 0 && sh > 0 ) ApplyDialogSize( sw - 12, sh - 12 );
	}
	else
	{
		float scale = kZoomScales[m_ZoomIndex];
		ApplyDialogSize( (int)( kBaseWidth * scale ), (int)( kBaseHeight * scale ) );
	}

	BaseClass::Activate();
}

void CWorkshopDialog::SetStatusTextUtf8( const std::string &utf8Msg )
{
	SetStatusTextWide( Utf8ToWide( utf8Msg ) );
}

void CWorkshopDialog::SetStatusTextWide( const std::wstring &wideMsg )
{
	if ( m_pStatusLabel )
	{
		m_pStatusLabel->SetText( wideMsg.c_str() );
	}
}

void CWorkshopDialog::RefreshInstalledList()
{
	if ( !m_pInstalledList ) return;
	m_pInstalledList->DeleteAllItems();

	const auto &mods = CWorkshopManager::Instance().GetMods();
	for ( size_t i = 0; i < mods.size(); ++i )
	{
		const auto &m = mods[i];
		KeyValues *kv = new KeyValues( "ModItem" );
		kv->SetString( "Order", std::to_string( i + 1 ).c_str() );
		kv->SetWString( "State", m.enabled ? Tr( L"[启用]", L"[ON]" ) : Tr( L"[禁用]", L"[OFF]" ) );
		kv->SetWString( "Title", Utf8ToWide( m.title ).c_str() );
		kv->SetWString( "ID", m.publishedFileId ? Utf8ToWide( std::to_string( m.publishedFileId ) ).c_str() : Tr( L"本地", L"Local" ) );
		kv->SetString( "Size", FormatByteSize( m.fileSize ).c_str() );
		kv->SetString( "UniqueKey", m.uniqueKey.c_str() );
		m_pInstalledList->AddItem( kv, (unsigned int)i, false, false );
		kv->deleteThis();
	}

	if ( !mods.empty() )
	{
		m_pInstalledList->SetSingleSelectedItem( m_pInstalledList->GetItemIDFromRow( 0 ) );
	}
	UpdateInstalledSelectionDetails();
}

void CWorkshopDialog::RefreshBrowseList()
{
	if ( !m_pBrowseList ) return;
	m_pBrowseList->DeleteAllItems();

	std::vector<WorkshopSteam::WorkshopItem> items;
	{
		std::lock_guard<std::mutex> lock( m_Async->mtx );
		items = m_Async->browseItems;
	}

	for ( size_t i = 0; i < items.size(); ++i )
	{
		const auto &it = items[i];
		bool installed = ( CWorkshopManager::Instance().FindModById( it.publishedFileId ) != nullptr );
		std::string titleStr = it.title.empty() ? ( "Workshop #" + std::to_string( it.publishedFileId ) ) : it.title;
		KeyValues *kv = new KeyValues( "BrowseItem" );
		kv->SetWString( "Title", Utf8ToWide( titleStr ).c_str() );
		kv->SetString( "ID", std::to_string( it.publishedFileId ).c_str() );
		kv->SetString( "Size", FormatByteSize( it.fileSize ).c_str() );
		kv->SetWString( "Status", installed ? Tr( L"已装", L"Yes" ) : L"-" );
		m_pBrowseList->AddItem( kv, (unsigned int)i, false, false );
		kv->deleteThis();
	}

	char pageBuf[32];
	snprintf( pageBuf, sizeof( pageBuf ), m_bChinese ? "第%d页" : "P%d", m_CurrentBrowsePage );
	m_pPageLabel->SetText( Utf8ToWide( pageBuf ).c_str() );

	if ( !items.empty() )
	{
		m_pBrowseList->SetSingleSelectedItem( m_pBrowseList->GetItemIDFromRow( 0 ) );
	}
	UpdateBrowseSelectionDetails();
}

void CWorkshopDialog::RefreshAccountStatusUi()
{
	const auto &auth = CWorkshopManager::Instance().Auth();
	if ( auth.loggedIn )
	{
		std::string name = auth.accountName.empty() ? ( m_bChinese ? "Steam 用户" : "Steam User" ) : auth.accountName;
		std::string zh = "Steam 状态: 已登录 " + name + "  [" + std::to_string( auth.steamId ) + "]";
		std::string en = "Steam Status: Logged in as " + name + "  [" + std::to_string( auth.steamId ) + "]";
		m_pAccountStatusLabel->SetText( TrUtf8( zh, en ).c_str() );
	}
	else
	{
		m_pAccountStatusLabel->SetText( Tr(
			L"Steam 状态: 未登录（游客 / 匿名模式）",
			L"Steam Status: Not logged in (Guest / Anonymous)" ) );
	}
}

void CWorkshopDialog::UpdateInstalledSelectionDetails()
{
	if ( !m_pInstalledList || m_pInstalledList->GetSelectedItemsCount() <= 0 )
	{
		m_SelectedInstalledTitle.clear();
		m_LastInstalledPreviewUrl.clear();
		m_Async->installedPreviewGen.fetch_add( 1 );
		m_pInstalledDesc->SetText( Tr(
			L"当前未选中 Mod。请在“浏览创意工坊”页下载，或将 VPK 放入 hl2/custom/ 后点扫描本地。",
			L"No mod selected. Download from Browse tab or drop VPKs into hl2/custom/." ) );
		m_pInstalledPreview->ClearImage();
		return;
	}

	int itemId = m_pInstalledList->GetSelectedItem( 0 );
	KeyValues *kv = m_pInstalledList->GetItem( itemId );
	if ( !kv ) return;
	std::string key = kv->GetString( "UniqueKey", "" );
	int idx = CWorkshopManager::Instance().FindModIndexByKey( key );
	if ( idx < 0 ) return;

	const auto &m = CWorkshopManager::Instance().GetMods()[idx];
	m_SelectedInstalledTitle = m.title;
	std::string info = m.title + "\n";
	if ( m_bChinese )
	{
		info += "状态: " + std::string( m.enabled ? "已启用" : "已禁用" ) + " | 优先级 #" + std::to_string( idx + 1 ) + "\n";
		if ( m.publishedFileId != 0 )
			info += "工坊 ID: " + std::to_string( m.publishedFileId ) + "\n";
		info += "路径: " + m.installPath + "\n\n";
	}
	else
	{
		info += "Status: " + std::string( m.enabled ? "Enabled" : "Disabled" ) + " | Priority #" + std::to_string( idx + 1 ) + "\n";
		if ( m.publishedFileId != 0 )
			info += "Workshop ID: " + std::to_string( m.publishedFileId ) + "\n";
		info += "Path: " + m.installPath + "\n\n";
	}
	info += m.description;
	m_pInstalledDesc->SetText( Utf8ToWide( info ).c_str() );

	if ( !m.previewUrl.empty() && m.previewUrl != m_LastInstalledPreviewUrl )
	{
		m_LastInstalledPreviewUrl = m.previewUrl;
		m_pInstalledPreview->ClearImage();
		StartPreviewFetch( m.previewUrl, false );
	}
	else if ( m.previewUrl.empty() )
	{
		m_LastInstalledPreviewUrl.clear();
		m_Async->installedPreviewGen.fetch_add( 1 );
		m_pInstalledPreview->ClearImage();
	}
}

void CWorkshopDialog::UpdateBrowseSelectionDetails()
{
	if ( !m_pBrowseList || m_pBrowseList->GetSelectedItemsCount() <= 0 )
	{
		m_SelectedBrowseTitle.clear();
		m_LastPreviewUrl.clear();
		m_Async->browsePreviewGen.fetch_add( 1 );
		m_pBrowsePreview->ClearImage();
		m_pBrowseDesc->SetText( Tr(
			L"点击“搜索 / 刷新”浏览半条命 2 创意工坊 (AppID 220)，或在上方直接输入工坊 ID 下载。",
			L"Click Search / Refresh to browse HL2 Workshop (AppID 220), or enter a Workshop ID above." ) );
		return;
	}

	int itemId = m_pBrowseList->GetSelectedItem( 0 );
	unsigned int idx = m_pBrowseList->GetItemUserData( itemId );

	WorkshopSteam::WorkshopItem chosen;
	bool valid = false;
	{
		std::lock_guard<std::mutex> lock( m_Async->mtx );
		if ( idx < m_Async->browseItems.size() )
		{
			chosen = m_Async->browseItems[idx];
			valid = true;
		}
	}
	if ( !valid ) return;

	m_SelectedBrowseTitle = chosen.title;
	std::string text = chosen.title + "\n";
	if ( m_bChinese )
	{
		text += "工坊 ID: " + std::to_string( chosen.publishedFileId )
			+ " | 大小: " + FormatByteSize( chosen.fileSize ) + "\n\n";
	}
	else
	{
		text += "ID: " + std::to_string( chosen.publishedFileId )
			+ " | Size: " + FormatByteSize( chosen.fileSize ) + "\n\n";
	}
	text += chosen.description;
	m_pBrowseDesc->SetText( Utf8ToWide( text ).c_str() );

	if ( !chosen.previewUrl.empty() && chosen.previewUrl != m_LastPreviewUrl )
	{
		m_LastPreviewUrl = chosen.previewUrl;
		m_pBrowsePreview->ClearImage();
		StartPreviewFetch( chosen.previewUrl, true );
	}
	else if ( chosen.previewUrl.empty() )
	{
		m_LastPreviewUrl.clear();
		m_Async->browsePreviewGen.fetch_add( 1 );
		m_pBrowsePreview->ClearImage();
	}
}

void CWorkshopDialog::OnThink()
{
	BaseClass::OnThink();

	bool doRefreshBrowse = false;
	bool doRefreshInstalled = false;
	bool doRefreshAccount = false;
	bool doApplyDownload = false;
	WorkshopSteam::WorkshopItem dlItem;
	std::string dlDir;

	{
		std::lock_guard<std::mutex> lock( m_Async->mtx );

		if ( m_Async->statusDirty )
		{
			m_Async->statusDirty = false;
			SetStatusTextUtf8( m_Async->statusText );
		}
		if ( m_Async->progressDirty )
		{
			m_Async->progressDirty = false;
			m_pProgressBar->SetProgress( m_Async->progressFrac );
		}
		if ( m_Async->browseDirty )
		{
			m_Async->browseDirty = false;
			doRefreshBrowse = true;
		}
		if ( m_Async->completedDownloadPending )
		{
			m_Async->completedDownloadPending = false;
			doApplyDownload = true;
			dlItem = m_Async->downloadedItem;
			dlDir = m_Async->downloadedDir;
		}
		if ( m_Async->installedDirty )
		{
			m_Async->installedDirty = false;
			doRefreshInstalled = true;
		}
		if ( m_Async->authSuccessPending )
		{
			m_Async->authSuccessPending = false;
			std::string prevDepotKey = CWorkshopManager::Instance().Auth().cachedDepotKey220Hex;
			CWorkshopManager::Instance().Auth() = m_Async->pendingAuth;
			if ( CWorkshopManager::Instance().Auth().cachedDepotKey220Hex.empty() && !prevDepotKey.empty() )
			{
				CWorkshopManager::Instance().Auth().cachedDepotKey220Hex = prevDepotKey;
			}
			CWorkshopManager::Instance().SaveAuthAndProxyConfig();
			doRefreshAccount = true;
		}
		if ( m_Async->authPatchPending )
		{
			m_Async->authPatchPending = false;
			auto &curAuth = CWorkshopManager::Instance().Auth();
			if ( !m_Async->patchedAccessToken.empty() && curAuth.loggedIn )
			{
				curAuth.accessToken = m_Async->patchedAccessToken;
			}
			if ( !m_Async->patchedDepotKey220Hex.empty() )
			{
				curAuth.cachedDepotKey220Hex = m_Async->patchedDepotKey220Hex;
			}
			CWorkshopManager::Instance().SaveAuthAndProxyConfig();
		}
		if ( m_Async->accountDirty )
		{
			m_Async->accountDirty = false;
			doRefreshAccount = true;
		}
		if ( m_Async->qrDirty )
		{
			m_Async->qrDirty = false;
			if ( !m_Async->qrRgba.empty() && m_Async->qrW > 0 && m_Async->qrH > 0 )
			{
				m_pQrPanel->SetRgbaImage( m_Async->qrRgba.data(), m_Async->qrW, m_Async->qrH, false );
			}
			m_pQrHintLabel->SetText( Utf8ToWide( m_Async->qrHint ).c_str() );
		}
		if ( m_Async->browsePreviewDirty )
		{
			m_Async->browsePreviewDirty = false;
			if ( m_Async->browsePreviewResultGen == m_Async->browsePreviewGen.load() &&
				 !m_Async->browsePreviewRgba.empty() )
			{
				m_pBrowsePreview->SetRgbaImage( m_Async->browsePreviewRgba.data(),
					m_Async->browsePreviewW, m_Async->browsePreviewH, true );
			}
		}
		if ( m_Async->installedPreviewDirty )
		{
			m_Async->installedPreviewDirty = false;
			if ( m_Async->installedPreviewResultGen == m_Async->installedPreviewGen.load() &&
				 !m_Async->installedPreviewRgba.empty() )
			{
				m_pInstalledPreview->SetRgbaImage( m_Async->installedPreviewRgba.data(),
					m_Async->installedPreviewW, m_Async->installedPreviewH, true );
			}
		}
	}

	if ( doApplyDownload )
	{
		CWorkshopManager::Instance().RegisterDownloadedMod( dlItem, dlDir );
		doRefreshInstalled = true;
		doRefreshBrowse = true;
	}
	if ( doRefreshInstalled )
	{
		RefreshInstalledList();
	}
	if ( doRefreshBrowse )
	{
		RefreshBrowseList();
	}
	if ( doRefreshAccount )
	{
		RefreshAccountStatusUi();
	}
}

void CWorkshopDialog::OnItemSelected( KeyValues *data )
{
	if ( m_ActiveTab == kTabInstalled )
	{
		UpdateInstalledSelectionDetails();
	}
	else if ( m_ActiveTab == kTabBrowse )
	{
		UpdateBrowseSelectionDetails();
	}
}

void CWorkshopDialog::OnTextChanged( KeyValues *data )
{
	if ( m_bUpdatingSortCombo )
		return;
	Panel *src = reinterpret_cast<Panel *>( data ? data->GetPtr( "panel" ) : nullptr );
	if ( src == m_pSortCombo )
	{
		m_CurrentBrowsePage = 1;
		StartQueryWorkshop( 1 );
	}
}

void CWorkshopDialog::OnCommand( const char *command )
{
	if ( !Q_stricmp( command, "CloseLightbox" ) ) { ClosePreviewLightbox(); return; }
	if ( !Q_stricmp( command, "ZoomInstalledPreview" ) ) { OpenPreviewLightbox( m_pInstalledPreview, m_SelectedInstalledTitle ); return; }
	if ( !Q_stricmp( command, "ZoomBrowsePreview" ) ) { OpenPreviewLightbox( m_pBrowsePreview, m_SelectedBrowseTitle ); return; }
	if ( !Q_stricmp( command, "TabInstalled" ) ) { SwitchTab( kTabInstalled ); return; }
	if ( !Q_stricmp( command, "TabBrowse" ) ) { SwitchTab( kTabBrowse ); return; }
	if ( !Q_stricmp( command, "TabAccount" ) ) { SwitchTab( kTabAccount ); return; }
	if ( !Q_stricmp( command, "ZoomOut" ) ) { ApplyZoomStep( -1 ); return; }
	if ( !Q_stricmp( command, "ZoomIn" ) ) { ApplyZoomStep( +1 ); return; }
	if ( !Q_stricmp( command, "ToggleMax" ) ) { ToggleMaximize(); return; }
	if ( !Q_stricmp( command, "ToggleLang" ) )
	{
		m_bChinese = !m_bChinese;
		ApplyLanguageTexts();
		return;
	}

	// --- Tab 1 commands ---
	if ( !Q_stricmp( command, "ToggleMod" ) || !Q_stricmp( command, "MoveUp" ) ||
		 !Q_stricmp( command, "MoveDown" ) || !Q_stricmp( command, "DeleteMod" ) )
	{
		if ( m_pInstalledList->GetSelectedItemsCount() <= 0 )
		{
			SetStatusTextWide( Tr( L"请先在列表中选中一个 Mod。", L"Select a mod first." ) );
			return;
		}
		int itemId = m_pInstalledList->GetSelectedItem( 0 );
		KeyValues *kv = m_pInstalledList->GetItem( itemId );
		std::string key = kv ? kv->GetString( "UniqueKey", "" ) : "";
		if ( key.empty() ) return;

		if ( !Q_stricmp( command, "ToggleMod" ) )
		{
			CWorkshopManager::Instance().ToggleModEnabled( key );
			SetStatusTextWide( Tr( L"已切换启用状态，点击“应用挂载”生效。", L"Toggled mod state. Click Apply Mounts to activate." ) );
		}
		else if ( !Q_stricmp( command, "MoveUp" ) )
		{
			CWorkshopManager::Instance().MoveMod( key, -1 );
			SetStatusTextWide( Tr( L"已上移（提高加载优先级）。", L"Moved mod up (higher priority)." ) );
		}
		else if ( !Q_stricmp( command, "MoveDown" ) )
		{
			CWorkshopManager::Instance().MoveMod( key, +1 );
			SetStatusTextWide( Tr( L"已下移（降低加载优先级）。", L"Moved mod down (lower priority)." ) );
		}
		else if ( !Q_stricmp( command, "DeleteMod" ) )
		{
			CWorkshopManager::Instance().DeleteMod( key );
			SetStatusTextWide( Tr( L"已卸载并从磁盘删除该 Mod。", L"Deleted mod from disk and unmounted." ) );
		}
		RefreshInstalledList();
		return;
	}

	if ( !Q_stricmp( command, "ApplyMounts" ) )
	{
		int count = CWorkshopManager::Instance().ApplyMountedMods();
		if ( engine )
		{
			engine->ClientCmd_Unrestricted( "mat_reloadallmaterials; snd_restart\n" );
		}
		SetStatusTextWide( TrUtf8(
			"已挂载 " + std::to_string( count ) + " 个有效路径。模型/地图类 Mod 请重新载入地图生效。",
			"Mounted " + std::to_string( count ) + " active mod path(s). Reload map for models/maps." ) );
		return;
	}

	if ( !Q_stricmp( command, "ScanLocal" ) )
	{
		CWorkshopManager::Instance().ScanLocalMods();
		RefreshInstalledList();
		SetStatusTextWide( Tr( L"已扫描 hl2/workshop/ 与 hl2/custom/ 目录。", L"Scanned hl2/workshop/ and hl2/custom/." ) );
		return;
	}

	if ( !Q_stricmp( command, "UpdateMod" ) )
	{
		StartCheckSelectedModUpdate();
		return;
	}

	// --- Tab 2 commands ---
	if ( !Q_stricmp( command, "SearchWorkshop" ) )
	{
		m_CurrentBrowsePage = 1;
		StartQueryWorkshop( 1 );
		return;
	}
	if ( !Q_stricmp( command, "PrevPage" ) )
	{
		if ( m_CurrentBrowsePage > 1 )
		{
			m_CurrentBrowsePage--;
			StartQueryWorkshop( m_CurrentBrowsePage );
		}
		return;
	}
	if ( !Q_stricmp( command, "NextPage" ) )
	{
		m_CurrentBrowsePage++;
		StartQueryWorkshop( m_CurrentBrowsePage );
		return;
	}
	if ( !Q_stricmp( command, "DownloadById" ) )
	{
		uint64_t id = ParseWorkshopIdFromInput( GetTextEntryString( m_pDirectIdEntry ) );
		if ( id == 0 )
		{
			SetStatusTextWide( Tr( L"请输入有效的数字工坊 ID 或 Steam 工坊链接。", L"Enter a valid numeric Workshop ID or Steam Workshop URL." ) );
			return;
		}
		StartDownloadByItem( "Workshop #" + std::to_string( id ), id );
		return;
	}
	if ( !Q_stricmp( command, "DownloadSelected" ) )
	{
		if ( m_pBrowseList->GetSelectedItemsCount() <= 0 )
		{
			SetStatusTextWide( Tr( L"请先选中一个创意工坊条目。", L"Select a Workshop item first." ) );
			return;
		}
		unsigned int idx = m_pBrowseList->GetItemUserData( m_pBrowseList->GetSelectedItem( 0 ) );
		WorkshopSteam::WorkshopItem chosen;
		{
			std::lock_guard<std::mutex> lock( m_Async->mtx );
			if ( idx >= m_Async->browseItems.size() ) return;
			chosen = m_Async->browseItems[idx];
		}
		StartDownloadByItem( chosen.title, chosen.publishedFileId );
		return;
	}
	if ( !Q_stricmp( command, "SubscribeSelected" ) ) { StartSubscribeToggle( true ); return; }
	if ( !Q_stricmp( command, "UnsubscribeSelected" ) ) { StartSubscribeToggle( false ); return; }
	if ( !Q_stricmp( command, "CancelDownload" ) )
	{
		m_Async->cancelDownload.store( true );
		SetStatusTextWide( Tr( L"正在取消下载...", L"Cancelling download..." ) );
		return;
	}

	// --- Tab 3 commands ---
	if ( !Q_stricmp( command, "QrLogin" ) ) { StartQrLogin(); return; }
	if ( !Q_stricmp( command, "PasswordLogin" ) ) { StartPasswordLogin(); return; }
	if ( !Q_stricmp( command, "SubmitGuard" ) ) { StartSubmitGuardCode(); return; }
	if ( !Q_stricmp( command, "RefreshToken" ) ) { StartRefreshToken(); return; }
	if ( !Q_stricmp( command, "SteamLogout" ) )
	{
		m_Async->cancelAuthPoll.store( true );
		CWorkshopManager::Instance().Auth().Clear();
		CWorkshopManager::Instance().SaveAuthAndProxyConfig();
		m_pQrPanel->ClearImage();
		RefreshAccountStatusUi();
		SetStatusTextWide( Tr( L"已退出 Steam 登录。", L"Logged out of Steam." ) );
		return;
	}
	if ( !Q_stricmp( command, "SaveProxy" ) ) { SaveProxyFromInputs(); return; }
	if ( !Q_stricmp( command, "ClearProxy" ) )
	{
		m_pProxyHostEntry->SetText( "" );
		m_pProxyPortEntry->SetText( "" );
		CWorkshopManager::Instance().Proxy() = WorkshopJni::HttpProxyConfig();
		CWorkshopManager::Instance().SaveAuthAndProxyConfig();
		SetStatusTextWide( Tr( L"已清除代理（直连模式）。", L"Proxy cleared (direct connection)." ) );
		return;
	}

	BaseClass::OnCommand( command );
}

// ============================================================================
// Background Worker Operations
// ============================================================================

void CWorkshopDialog::StartQueryWorkshop( int page )
{
	if ( m_Async->queryActive.exchange( true ) )
	{
		SetStatusTextWide( Tr( L"正在查询工坊，请稍候...", L"Workshop query already in progress..." ) );
		return;
	}

	int sortIdx = m_pSortCombo ? m_pSortCombo->GetActiveItem() : 0;
	WorkshopSteam::EWorkshopSort sortMode = (WorkshopSteam::EWorkshopSort)sortIdx;
	std::string searchText = GetTextEntryString( m_pSearchEntry );
	WorkshopSteam::SteamAuthState authCopy = CWorkshopManager::Instance().Auth();
	WorkshopJni::HttpProxyConfig proxyCopy = CWorkshopManager::Instance().Proxy();
	bool zh = m_bChinese;
	auto state = m_Async;

	SetStatusTextWide( Tr( L"正在查询 Steam 创意工坊 (AppID 220)...", L"Querying Steam Workshop (AppID 220)..." ) );

	std::thread( [state, authCopy, sortMode, searchText, page, proxyCopy, zh]()
	{
		std::vector<WorkshopSteam::WorkshopItem> items;
		int total = 0;
		std::string err;
		bool ok = WorkshopSteam::QueryWorkshop( authCopy, sortMode, searchText, page, 15, proxyCopy, items, total, err );

		std::lock_guard<std::mutex> lock( state->mtx );
		if ( ok )
		{
			state->browseItems = std::move( items );
			state->browseTotal = total;
			state->browseDirty = true;
			state->statusText = zh
				? ( "已加载 " + std::to_string( state->browseItems.size() ) + " 个工坊条目（第 " + std::to_string( page ) + " 页）" )
				: ( "Loaded " + std::to_string( state->browseItems.size() ) + " Workshop item(s) (page " + std::to_string( page ) + ")." );
		}
		else
		{
			state->statusText = ( zh ? "查询失败: " : "Query failed: " ) + err;
		}
		state->statusDirty = true;
		state->queryActive.store( false );
	} ).detach();
}

void CWorkshopDialog::StartDownloadByItem( const std::string &titleHint, uint64_t id )
{
	if ( id == 0 ) return;
	if ( m_Async->downloadActive.exchange( true ) )
	{
		SetStatusTextWide( Tr( L"已有下载任务进行中，请等待完成或先取消。", L"Another download is already running." ) );
		return;
	}

	m_Async->cancelDownload.store( false );
	WorkshopSteam::SteamAuthState authCopy = CWorkshopManager::Instance().Auth();
	WorkshopJni::HttpProxyConfig proxyCopy = CWorkshopManager::Instance().Proxy();
	std::string destDir = CWorkshopManager::Instance().GetModInstallDir( id );
	bool zh = m_bChinese;

	WorkshopSteam::WorkshopItem item;
	item.publishedFileId = id;
	item.title = titleHint;
	{
		std::lock_guard<std::mutex> lock( m_Async->mtx );
		for ( const auto &b : m_Async->browseItems )
		{
			if ( b.publishedFileId == id ) { item = b; break; }
		}
	}

	auto state = m_Async;
	SetStatusTextWide( TrUtf8( "开始下载: " + item.title + "...", "Starting download for " + item.title + "..." ) );
	m_pProgressBar->SetProgress( 0.02f );

	std::thread( [state, authCopy, item, destDir, proxyCopy, zh]() mutable
	{
		const std::string origAccessToken = authCopy.accessToken;
		const std::string origDepotKey = authCopy.cachedDepotKey220Hex;
		std::string err;
		if ( item.hcontentFile == 0 && item.fileUrl.empty() )
		{
			std::vector<WorkshopSteam::WorkshopItem> details;
			if ( WorkshopSteam::GetPublishedFileDetails( { item.publishedFileId }, proxyCopy, details, err ) && !details.empty() )
			{
				item = details[0];
			}
		}

		std::vector<std::string> written;
		auto progCb = [&]( const WorkshopSteam::DownloadProgress &p )
		{
			std::lock_guard<std::mutex> lock( state->mtx );
			float frac = 0.05f;
			if ( p.bytesTotal > 0 )
				frac = (float)( (double)p.bytesDone / (double)p.bytesTotal );
			else if ( p.chunksTotal > 0 )
				frac = (float)p.chunksDone / (float)p.chunksTotal;
			if ( frac < 0.0f ) frac = 0.0f;
			if ( frac > 1.0f ) frac = 1.0f;
			state->progressFrac = frac;
			state->progressDirty = true;

			std::string msg = p.stage;
			if ( p.bytesTotal > 0 )
			{
				msg += " (" + FormatByteSize( p.bytesDone ) + " / " + FormatByteSize( p.bytesTotal ) + ")";
			}
			state->statusText = msg;
			state->statusDirty = true;
		};

		bool ok = WorkshopSteam::DownloadWorkshopItem(
			authCopy, item, destDir, proxyCopy, state->cancelDownload, progCb, written, err );

		std::lock_guard<std::mutex> lock( state->mtx );
		if ( authCopy.accessToken != origAccessToken || authCopy.cachedDepotKey220Hex != origDepotKey )
		{
			state->patchedAccessToken = authCopy.accessToken;
			state->patchedDepotKey220Hex = authCopy.cachedDepotKey220Hex;
			state->authPatchPending = true;
		}
		if ( ok )
		{
			state->downloadedItem = item;
			state->downloadedDir = destDir;
			state->completedDownloadPending = true;
			state->progressFrac = 1.0f;
			state->progressDirty = true;
			state->statusText = zh
				? ( "安装并挂载完成: " + item.title + "（共 " + std::to_string( written.size() ) + " 个文件）" )
				: ( "Installed & mounted: " + item.title + " (" + std::to_string( written.size() ) + " file(s))" );
		}
		else
		{
			state->progressFrac = 0.0f;
			state->progressDirty = true;
			state->statusText = ( zh ? "下载失败: " : "Download failed: " ) + err;
		}
		state->statusDirty = true;
		state->downloadActive.store( false );
	} ).detach();
}

void CWorkshopDialog::StartCheckSelectedModUpdate()
{
	if ( m_pInstalledList->GetSelectedItemsCount() <= 0 )
	{
		SetStatusTextWide( Tr( L"请先选中一个已安装的工坊 Mod。", L"Select an installed Workshop mod first." ) );
		return;
	}
	int itemId = m_pInstalledList->GetSelectedItem( 0 );
	KeyValues *kv = m_pInstalledList->GetItem( itemId );
	std::string key = kv ? kv->GetString( "UniqueKey", "" ) : "";
	int idx = CWorkshopManager::Instance().FindModIndexByKey( key );
	if ( idx < 0 ) return;
	const auto &mod = CWorkshopManager::Instance().GetMods()[idx];
	if ( mod.publishedFileId == 0 )
	{
		SetStatusTextWide( Tr( L"本地自定义 VPK 无法从 Steam 工坊更新。", L"Local custom VPKs cannot be updated from Steam Workshop." ) );
		return;
	}
	StartDownloadByItem( mod.title, mod.publishedFileId );
}

void CWorkshopDialog::StartPreviewFetch( const std::string &url, bool forBrowseTab )
{
	auto state = m_Async;
	WorkshopJni::HttpProxyConfig proxyCopy = CWorkshopManager::Instance().Proxy();
	uint64_t gen = forBrowseTab
		? ( state->browsePreviewGen.fetch_add( 1 ) + 1 )
		: ( state->installedPreviewGen.fetch_add( 1 ) + 1 );

	std::thread( [state, url, proxyCopy, forBrowseTab, gen]()
	{
		std::vector<uint8_t> rgba;
		int w = 0, h = 0;
		std::string err;
		if ( !WorkshopSteam::DownloadPreviewImage( url, proxyCopy, rgba, w, h, err ) )
			return;

		std::lock_guard<std::mutex> lock( state->mtx );
		if ( forBrowseTab )
		{
			if ( gen != state->browsePreviewGen.load() ) return;
			state->browsePreviewRgba = std::move( rgba );
			state->browsePreviewW = w;
			state->browsePreviewH = h;
			state->browsePreviewResultGen = gen;
			state->browsePreviewDirty = true;
		}
		else
		{
			if ( gen != state->installedPreviewGen.load() ) return;
			state->installedPreviewRgba = std::move( rgba );
			state->installedPreviewW = w;
			state->installedPreviewH = h;
			state->installedPreviewResultGen = gen;
			state->installedPreviewDirty = true;
		}
	} ).detach();
}

void CWorkshopDialog::StartQrLogin()
{
	m_Async->cancelAuthPoll.store( true );
	std::this_thread::sleep_for( std::chrono::milliseconds( 50 ) );
	m_Async->cancelAuthPoll.store( false );

	auto state = m_Async;
	bool zh = m_bChinese;
	WorkshopJni::HttpProxyConfig proxyCopy = CWorkshopManager::Instance().Proxy();
	SetStatusTextWide( Tr( L"正在向 Steam 申请扫码登录二维码...", L"Requesting Steam QR login session..." ) );

	std::thread( [state, proxyCopy, zh]()
	{
		WorkshopSteam::AuthSession sess;
		std::string err;
		if ( !WorkshopSteam::BeginQrLogin( proxyCopy, sess, err ) )
		{
			std::lock_guard<std::mutex> lock( state->mtx );
			state->statusText = ( zh ? "二维码获取失败: " : "QR login error: " ) + err;
			state->statusDirty = true;
			return;
		}

		auto UpdateQrBitmap = [&]( const std::string &url, const std::string &hint )
		{
			std::vector<uint8_t> rgba;
			int w = 0, h = 0;
			if ( WorkshopJni::GenerateQrCodeRGBA( url, 5, 2, rgba, w, h ) )
			{
				std::lock_guard<std::mutex> lock( state->mtx );
				state->qrRgba = std::move( rgba );
				state->qrW = w;
				state->qrH = h;
				state->qrHint = hint;
				state->qrDirty = true;
			}
		};

		UpdateQrBitmap( sess.challengeUrl, zh ? "请使用手机 Steam App 扫码确认..." : "Scan with Steam Mobile App..." );
		{
			std::lock_guard<std::mutex> lock( state->mtx );
			state->activeAuthSession = sess;
			state->statusText = zh
				? "二维码已生成，请打开手机 Steam App 扫码并确认登录。"
				: "QR code ready. Scan using Steam Mobile App and approve login.";
			state->statusDirty = true;
		}

		std::string lastUrl = sess.challengeUrl;
		bool notifiedInteraction = false;
		int consecutiveErrors = 0;
		for ( int i = 0; i < 120 && !state->cancelAuthPoll.load(); ++i )
		{
			int waitSec = ( sess.pollIntervalSec >= 2 && sess.pollIntervalSec <= 5 ) ? sess.pollIntervalSec : 2;
			for ( int s = 0; s < waitSec * 5 && !state->cancelAuthPoll.load(); ++s )
			{
				std::this_thread::sleep_for( std::chrono::milliseconds( 200 ) );
			}
			if ( state->cancelAuthPoll.load() ) break;

			WorkshopSteam::SteamAuthState auth;
			bool pending = true;
			if ( !WorkshopSteam::PollAuthSession( sess, proxyCopy, auth, pending, err ) )
			{
				// Tolerate transient network hiccups when user switches to Steam Mobile App on Android
				consecutiveErrors++;
				if ( consecutiveErrors >= 12 )
				{
					std::lock_guard<std::mutex> lock( state->mtx );
					state->statusText = ( zh ? "扫码轮询出错: " : "QR poll error: " ) + err;
					state->statusDirty = true;
					break;
				}
				continue;
			}
			consecutiveErrors = 0;

			if ( sess.challengeUrl != lastUrl && !sess.challengeUrl.empty() )
			{
				lastUrl = sess.challengeUrl;
				UpdateQrBitmap( lastUrl, zh ? "二维码已刷新，请扫码确认..." : "QR refreshed - scan with Steam App..." );
			}
			if ( sess.hadRemoteInteraction && !notifiedInteraction )
			{
				notifiedInteraction = true;
				std::lock_guard<std::mutex> lock( state->mtx );
				state->qrHint = zh ? "已扫码，请在手机 Steam App 中点击同意..." : "Scanned! Tap Approve in Steam Mobile App...";
				state->qrDirty = true;
				state->statusText = zh ? "检测到手机扫码，正在等待确认获取令牌..." : "Scan detected, waiting for approval token...";
				state->statusDirty = true;
			}
			if ( !pending && auth.loggedIn )
			{
				std::lock_guard<std::mutex> lock( state->mtx );
				state->pendingAuth = auth;
				state->authSuccessPending = true;
				state->qrHint = zh ? "登录已确认！" : "Login approved!";
				state->qrDirty = true;
				state->statusText = ( zh ? "Steam 登录成功: " : "Steam login successful: " ) + auth.accountName;
				state->statusDirty = true;
				return;
			}
		}
	} ).detach();
}

void CWorkshopDialog::StartPasswordLogin()
{
	std::string user = GetTextEntryString( m_pUserEntry );
	std::string pass = GetTextEntryString( m_pPassEntry );
	if ( user.empty() || pass.empty() )
	{
		SetStatusTextWide( Tr( L"请输入 Steam 用户名和密码。", L"Enter both Steam username and password." ) );
		return;
	}

	m_Async->cancelAuthPoll.store( true );
	std::this_thread::sleep_for( std::chrono::milliseconds( 50 ) );
	m_Async->cancelAuthPoll.store( false );

	auto state = m_Async;
	bool zh = m_bChinese;
	WorkshopJni::HttpProxyConfig proxyCopy = CWorkshopManager::Instance().Proxy();
	SetStatusTextWide( Tr( L"正在登录 Steam...", L"Signing in to Steam..." ) );

	std::thread( [state, user, pass, proxyCopy, zh]()
	{
		WorkshopSteam::AuthSession sess;
		std::string err;
		if ( !WorkshopSteam::BeginPasswordLogin( user, pass, proxyCopy, sess, err ) )
		{
			std::lock_guard<std::mutex> lock( state->mtx );
			state->statusText = ( zh ? "登录失败: " : "Login failed: " ) + err;
			state->statusDirty = true;
			return;
		}

		{
			std::lock_guard<std::mutex> lock( state->mtx );
			state->activeAuthSession = sess;
			if ( sess.requiredGuard == WorkshopSteam::kGuardDeviceConfirm )
				state->statusText = zh ? "请在手机 Steam App 中点击「同意登录」（也可输入 5 位令牌码提交）..." : "Approve sign-in in Steam Mobile App (or enter 5-char Guard code)...";
			else if ( sess.requiredGuard == WorkshopSteam::kGuardDeviceCode )
				state->statusText = zh ? "请输入手机 Steam 令牌 5 位验证码后点击“提交验证码”。" : "Enter Steam Mobile Guard 5-char code and click Submit Code.";
			else if ( sess.requiredGuard == WorkshopSteam::kGuardEmailCode )
				state->statusText = zh ? "请输入邮箱 Steam 令牌验证码后点击“提交验证码”。" : "Enter Steam Guard Email code and click Submit Code.";
			else
				state->statusText = zh ? "正在完成 Steam 登录..." : "Completing Steam login...";
			state->statusDirty = true;
		}

		int consecutiveErrors = 0;
		for ( int i = 0; i < 120 && !state->cancelAuthPoll.load(); ++i )
		{
			WorkshopSteam::SteamAuthState auth;
			bool pending = true;
			std::string pollErr;
			if ( WorkshopSteam::PollAuthSession( sess, proxyCopy, auth, pending, pollErr ) )
			{
				consecutiveErrors = 0;
				if ( !pending && auth.loggedIn )
				{
					std::lock_guard<std::mutex> lock( state->mtx );
					state->pendingAuth = auth;
					state->authSuccessPending = true;
					state->statusText = ( zh ? "Steam 登录成功: " : "Steam login successful: " ) + auth.accountName;
					state->statusDirty = true;
					return;
				}
			}
			else
			{
				consecutiveErrors++;
				if ( consecutiveErrors >= 12 )
				{
					std::lock_guard<std::mutex> lock( state->mtx );
					state->statusText = ( zh ? "等待登录确认出错: " : "Auth poll error: " ) + pollErr;
					state->statusDirty = true;
					return;
				}
			}
			for ( int s = 0; s < 10 && !state->cancelAuthPoll.load(); ++s )
			{
				std::this_thread::sleep_for( std::chrono::milliseconds( 200 ) );
			}
		}
	} ).detach();
}

void CWorkshopDialog::StartSubmitGuardCode()
{
	std::string code = GetTextEntryString( m_pGuardEntry );
	if ( code.empty() )
	{
		SetStatusTextWide( Tr( L"请先输入 Steam 令牌验证码。", L"Enter the Steam Guard code first." ) );
		return;
	}

	WorkshopSteam::AuthSession sessCopy;
	{
		std::lock_guard<std::mutex> lock( m_Async->mtx );
		sessCopy = m_Async->activeAuthSession;
	}
	if ( !sessCopy.active )
	{
		SetStatusTextWide( Tr( L"请先点击“账号密码登录”。", L"Click Login with Password first." ) );
		return;
	}

	auto state = m_Async;
	bool zh = m_bChinese;
	WorkshopJni::HttpProxyConfig proxyCopy = CWorkshopManager::Instance().Proxy();
	SetStatusTextWide( Tr( L"正在提交 Steam 令牌验证码...", L"Submitting Steam Guard code..." ) );

	std::thread( [state, sessCopy, code, proxyCopy, zh]()
	{
		std::string err;
		WorkshopSteam::EGuardType gt = ( sessCopy.requiredGuard == WorkshopSteam::kGuardEmailCode )
			? WorkshopSteam::kGuardEmailCode
			: WorkshopSteam::kGuardDeviceCode;
		bool ok = WorkshopSteam::SubmitSteamGuardCode( sessCopy, code, gt, proxyCopy, err );
		std::lock_guard<std::mutex> lock( state->mtx );
		state->statusText = ok
			? ( zh ? "验证码已提交，正在等待获取登录令牌..." : "Guard code accepted, waiting for session token..." )
			: ( ( zh ? "验证码提交失败: " : "Guard code error: " ) + err );
		state->statusDirty = true;
	} ).detach();
}

void CWorkshopDialog::StartRefreshToken()
{
	auto authCopy = CWorkshopManager::Instance().Auth();
	if ( authCopy.refreshToken.empty() )
	{
		SetStatusTextWide( Tr( L"当前没有可刷新的已保存登录态。", L"No saved Steam login to refresh." ) );
		return;
	}
	auto state = m_Async;
	bool zh = m_bChinese;
	auto proxyCopy = CWorkshopManager::Instance().Proxy();
	SetStatusTextWide( Tr( L"正在刷新 Steam 访问令牌...", L"Refreshing Steam access token..." ) );

	std::thread( [state, authCopy, proxyCopy, zh]() mutable
	{
		std::string err;
		bool ok = WorkshopSteam::RefreshAccessToken( authCopy, proxyCopy, err );
		std::lock_guard<std::mutex> lock( state->mtx );
		if ( ok )
		{
			state->pendingAuth = authCopy;
			state->authSuccessPending = true;
			state->statusText = zh ? "Steam 登录会话已刷新。" : "Steam session refreshed.";
		}
		else
		{
			state->statusText = ( zh ? "刷新失败: " : "Refresh failed: " ) + err;
		}
		state->statusDirty = true;
	} ).detach();
}

void CWorkshopDialog::StartSubscribeToggle( bool subscribe )
{
	if ( m_pBrowseList->GetSelectedItemsCount() <= 0 )
	{
		SetStatusTextWide( Tr( L"请先选中一个工坊条目。", L"Select a Workshop item first." ) );
		return;
	}
	unsigned int idx = m_pBrowseList->GetItemUserData( m_pBrowseList->GetSelectedItem( 0 ) );
	uint64_t id = 0;
	{
		std::lock_guard<std::mutex> lock( m_Async->mtx );
		if ( idx < m_Async->browseItems.size() ) id = m_Async->browseItems[idx].publishedFileId;
	}
	if ( id == 0 ) return;

	auto state = m_Async;
	bool zh = m_bChinese;
	auto authCopy = CWorkshopManager::Instance().Auth();
	auto proxyCopy = CWorkshopManager::Instance().Proxy();
	SetStatusTextWide( subscribe ? Tr( L"正在 Steam 订阅...", L"Subscribing on Steam..." )
		: Tr( L"正在取消订阅...", L"Unsubscribing on Steam..." ) );

	std::thread( [state, authCopy, id, subscribe, proxyCopy, zh]()
	{
		std::string err;
		bool ok = WorkshopSteam::SetItemSubscribed( authCopy, id, subscribe, proxyCopy, err );
		std::lock_guard<std::mutex> lock( state->mtx );
		if ( ok )
		{
			state->statusText = subscribe
				? ( zh ? "已在 Steam 订阅！" : "Subscribed on Steam!" )
				: ( zh ? "已取消 Steam 订阅。" : "Unsubscribed on Steam." );
		}
		else
		{
			state->statusText = ( zh ? "操作失败: " : "Action failed: " ) + err;
		}
		state->statusDirty = true;
	} ).detach();
}

void CWorkshopDialog::SaveProxyFromInputs()
{
	std::string host = GetTextEntryString( m_pProxyHostEntry );
	std::string portStr = GetTextEntryString( m_pProxyPortEntry );
	int port = atoi( portStr.c_str() );

	CWorkshopManager::Instance().Proxy().host = host;
	CWorkshopManager::Instance().Proxy().port = ( port > 0 && port <= 65535 ) ? port : 0;
	CWorkshopManager::Instance().SaveAuthAndProxyConfig();

	if ( CWorkshopManager::Instance().Proxy().IsEnabled() )
	{
		SetStatusTextWide( TrUtf8(
			"已保存 HTTP 代理: " + host + ":" + std::to_string( port ),
			"Saved HTTP proxy: " + host + ":" + std::to_string( port ) ) );
	}
	else
	{
		SetStatusTextWide( Tr( L"已保存代理设置（当前直连）。", L"Saved proxy settings (disabled / direct)." ) );
	}
}
