//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: Modern radial Weapon & Tool Gun Quick Wheel overlay for Android
//          touchscreens and desktop mouse/keyboard.
//
//=============================================================================//
#ifndef VGUI_QUICKWHEEL_H
#define VGUI_QUICKWHEEL_H

#ifdef _WIN32
#pragma once
#endif

#include <vgui_controls/Panel.h>

class CQuickWheel : public vgui::Panel
{
	DECLARE_CLASS_SIMPLE( CQuickWheel, vgui::Panel );

public:
	enum WheelMode_t
	{
		WHEEL_TOOLS = 0,
		WHEEL_WEAPONS = 1
	};

	CQuickWheel( vgui::VPANEL parent );
	virtual ~CQuickWheel();

	void OpenWheel( WheelMode_t mode, bool bHoldMode = false );
	void CloseWheel( bool bActivateHovered = false );

	virtual void Paint( void );
	virtual void OnCursorMoved( int x, int y );
	virtual void OnMousePressed( vgui::MouseCode code );
	virtual void OnMouseReleased( vgui::MouseCode code );
	virtual void OnKeyCodePressed( vgui::KeyCode code );

private:
	struct WheelItem_t
	{
		wchar_t wszLabel[48];
		wchar_t wszSub[48];
		char    szCmd[160];
		bool    bActive;
	};

	void RebuildItems( void );
	void EnsureWhiteTexture( void );
	void DrawAnnulusSector( float cx, float cy, float rInner, float rOuter, float a0, float a1, int r, int g, int b, int a );
	void DrawFilledCircle( float cx, float cy, float radius, int r, int g, int b, int a );
	int  HitTestSector( int mx, int my, bool &bInHub, bool &bInHubLower, bool &bOutside );
	void ExecuteItem( int index );

	WheelMode_t m_eMode;
	int         m_nToolPage;
	int         m_nHoveredIdx;
	bool        m_bHubHovered;
	bool        m_bHoldMode;
	bool        m_bSlowMoApplied;
	int         m_nWhiteTexID;

	CUtlVector< WheelItem_t > m_Items;
};

extern CQuickWheel *g_pQuickWheel;
extern void VGUI_CreateQuickWheel( vgui::VPANEL parent );

#endif // VGUI_QUICKWHEEL_H
