#ifndef VGUI_SPAWNMENU_H
#define VGUI_SPAWNMENU_H

#include <vgui_controls/Frame.h>
#include <vgui_controls/Button.h>
#include <vgui_controls/Label.h>
#include "utlvector.h"

class CSpawnMenu : public vgui::Frame
{
	DECLARE_CLASS_SIMPLE( CSpawnMenu, vgui::Frame );

public:
	CSpawnMenu( vgui::VPANEL parent );
	~CSpawnMenu();

	void OpenMenu( void );
	void CloseMenu( void );

	virtual void ApplySchemeSettings( vgui::IScheme *pScheme ) override;
	virtual void PaintBackground( void ) override;
	virtual void OnCommand( const char *command ) override;
	virtual void OnKeyCodePressed( vgui::KeyCode code ) override;

private:
	enum MainTab_t
	{
		TAB_PROPS = 0,
		TAB_WEAPONS,
		TAB_NPCS,
		TAB_VEHICLES,
		TAB_ENTITIES,
		TAB_UTILITIES,
		TAB_COUNT
	};

	struct SpawnItem_t
	{
		const char *label;
		const char *cmd;
	};

	void LayoutForScreen( void );
	void RebuildUI( void );
	void ClearDynamicControls( void );
	void BuildMainTabBar( int x, int y, int w, int h );
	void BuildSubCategoryBar( int x, int y, int w, int h );
	void BuildContentGrid( int x, int y, int w, int h );
	void BuildRightToolsPanel( int x, int y, int w, int h );
	void StyleButton( vgui::Button *pBtn, bool bActive = false, bool bAccent = false, bool bDanger = false );
	const SpawnItem_t *GetCurrentItems( int &outCount ) const;

	int m_nActiveTab;
	int m_nSubCategory;
	int m_nNpcWeaponIdx;
	int m_nPage;

	CUtlVector< vgui::Panel * > m_DynamicControls;
};

extern void VGUI_CreateSpawnMenu( vgui::VPANEL parent );

#endif // VGUI_SPAWNMENU_H
