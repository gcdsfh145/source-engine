//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: GMod-style Q-Menu SpawnMenu for Android & desktop Source Engine.
// Left pane: 6 main tabs (Props / Weapons / NPCs / Vehicles / Entities / Settings)
//            with sub-categories and a touch-friendly 3-column grid.
// Right pane: Persistent GMod Tools & Physgun quick-action sidebar.
//
//=============================================================================//

#include "cbase.h"
#include "vgui_spawnmenu.h"
#include "lua_plugin_system.h"
#include <vgui/IVGui.h>
#include <vgui/ISurface.h>
#include <vgui/IInput.h>
#include <vgui/IScheme.h>
#include <vgui_controls/Controls.h>
#include "ienginevgui.h"
#include "convar.h"
#include "filesystem.h"
#include <string>
#include <vector>

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

CSpawnMenu *g_pSpawnMenu = NULL;

namespace
{
	struct SpawnEntry_t
	{
		const char *label;
		const char *cmd;
	};

	static const char *s_MainTabNames[] = {
		"道具 Props",
		"武器 Weapons",
		"NPC 生物",
		"载具 Vehicles",
		"实体 Entities",
		"设置 & 物理枪"
	};

	// --- Props sub-categories (all paths verified in hl2_misc_dir.vpk) ---
	static const char *s_PropSubNames[] = {
		"经典杂物",
		"家具生活",
		"建筑障碍",
		"工业载具",
		"联合军/实验室"
	};

	static const SpawnEntry_t s_PropsClassic[] = {
		{ "爆炸油桶", "gmod_spawn_prop props_c17/oildrum001_explosive.mdl" },
		{ "普通油桶", "gmod_spawn_prop props_c17/oildrum001.mdl" },
		{ "蓝色塑料桶", "gmod_spawn_prop props_borealis/bluebarrel001.mdl" },
		{ "木箱 (小)", "gmod_spawn_prop props_junk/wood_crate001a.mdl" },
		{ "木箱 (大)", "gmod_spawn_prop props_junk/wood_crate002a.mdl" },
		{ "木托盘", "gmod_spawn_prop props_junk/wood_pallet001a.mdl" },
		{ "电锯圆锯片", "gmod_spawn_prop props_junk/sawblade001a.mdl" },
		{ "西瓜", "gmod_spawn_prop props_junk/watermelon01.mdl" },
		{ "煤气罐", "gmod_spawn_prop props_junk/propane_tank001a.mdl" },
		{ "汽油桶", "gmod_spawn_prop props_junk/gascan001a.mdl" },
		{ "纸板箱", "gmod_spawn_prop props_junk/cardboard_box001a.mdl" },
		{ "塑料筐", "gmod_spawn_prop props_junk/plasticcrate01a.mdl" },
		{ "水泥空心砖", "gmod_spawn_prop props_junk/cinderblock01a.mdl" },
		{ "铁水桶", "gmod_spawn_prop props_junk/metalbucket01a.mdl" },
		{ "花盆", "gmod_spawn_prop props_junk/terracotta01.mdl" },
		{ "洋娃娃", "gmod_spawn_prop props_c17/doll01.mdl" },
		{ "交通锥", "gmod_spawn_prop props_junk/trafficcone001a.mdl" },
		{ "自行车", "gmod_spawn_prop props_junk/bicycle01a.mdl" },
	};

	static const SpawnEntry_t s_PropsFurniture[] = {
		{ "木椅子", "gmod_spawn_prop props_c17/furniturechair001a.mdl" },
		{ "办公椅", "gmod_spawn_prop props_wasteland/controlroom_chair001a.mdl" },
		{ "沙发", "gmod_spawn_prop props_c17/furniturecouch001a.mdl" },
		{ "木桌子", "gmod_spawn_prop props_c17/furnituretable001a.mdl" },
		{ "铁床", "gmod_spawn_prop props_c17/furniturebed001a.mdl" },
		{ "浴缸", "gmod_spawn_prop props_c17/furniturebathtub001a.mdl" },
		{ "马桶", "gmod_spawn_prop props_c17/furnituretoilet001a.mdl" },
		{ "监狱马桶", "gmod_spawn_prop props_wasteland/prison_toilet01.mdl" },
		{ "冰箱", "gmod_spawn_prop props_c17/furniturefridge001a.mdl" },
		{ "厨房大冰箱", "gmod_spawn_prop props_wasteland/kitchen_fridge001a.mdl" },
		{ "洗衣机", "gmod_spawn_prop props_c17/furniturewashingmachine001a.mdl" },
		{ "饮料贩卖机", "gmod_spawn_prop props_interiors/vendingmachinesoda01a.mdl" },
		{ "老式电视", "gmod_spawn_prop props_c17/tv_monitor01.mdl" },
		{ "暖气片", "gmod_spawn_prop props_interiors/radiator01a.mdl" },
		{ "公园长椅", "gmod_spawn_prop props_c17/bench01a.mdl" },
	};

	static const SpawnEntry_t s_PropsBuilding[] = {
		{ "防爆铁门", "gmod_spawn_prop props_lab/blastdoor001c.mdl" },
		{ "混凝土路障", "gmod_spawn_prop props_c17/concrete_barrier001a.mdl" },
		{ "金属栅栏", "gmod_spawn_prop props_c17/fence01a.mdl" },
		{ "大垃圾箱 1", "gmod_spawn_prop props_junk/trashdumpster01a.mdl" },
		{ "大垃圾箱 2", "gmod_spawn_prop props_junk/trashdumpster02.mdl" },
		{ "垃圾箱盖", "gmod_spawn_prop props_junk/trashdumpster02b.mdl" },
		{ "废品场货斗", "gmod_spawn_prop props_lab/scrapyarddumpster.mdl" },
		{ "大集装箱", "gmod_spawn_prop props_wasteland/cargo_container01.mdl" },
	};

	static const SpawnEntry_t s_PropsVehicles[] = {
		{ "掀背轿车壳", "gmod_spawn_prop props_vehicles/car001a_hatchback.mdl" },
		{ "物理轿车 A", "gmod_spawn_prop props_vehicles/car002a_physics.mdl" },
		{ "物理轿车 B", "gmod_spawn_prop props_vehicles/car005a_physics.mdl" },
		{ "汽车轮胎", "gmod_spawn_prop props_vehicles/tire001c_car.mdl" },
		{ "大集装箱", "gmod_spawn_prop props_wasteland/cargo_container01.mdl" },
		{ "爆炸油桶", "gmod_spawn_prop props_c17/oildrum001_explosive.mdl" },
	};

	static const SpawnEntry_t s_PropsCombine[] = {
		{ "联合军矮路障", "gmod_spawn_prop props_combine/combine_barricade_short01a.mdl" },
		{ "联合军中路障", "gmod_spawn_prop props_combine/combine_barricade_med01a.mdl" },
		{ "布林博士雕像", "gmod_spawn_prop props_combine/breenbust.mdl" },
		{ "布林办公椅", "gmod_spawn_prop props_combine/breenchair.mdl" },
		{ "布林地球仪", "gmod_spawn_prop props_combine/breenglobe.mdl" },
		{ "实验室显示器 A", "gmod_spawn_prop props_lab/monitor01a.mdl" },
		{ "实验室显示器 B", "gmod_spawn_prop props_lab/monitor02.mdl" },
	};

	// --- Dynamic GMod Addon SWEP discovery (scans lua/weapons/* across mounted GAME/addons) ---
	struct DynamicSwepEntry_t
	{
		std::string label;
		std::string cmd;
	};
	std::vector< DynamicSwepEntry_t > s_DynamicSweps;
	std::vector< CSpawnMenu::SpawnItem_t > s_DynamicSwepViews;
	std::vector< DynamicSwepEntry_t > s_DynamicSents;
	std::vector< CSpawnMenu::SpawnItem_t > s_DynamicSentViews;
	std::vector< DynamicSwepEntry_t > s_DynamicNpcs;
	std::vector< CSpawnMenu::SpawnItem_t > s_DynamicNpcViews;
	std::vector< DynamicSwepEntry_t > s_DynamicVehicles;
	std::vector< CSpawnMenu::SpawnItem_t > s_DynamicVehicleViews;

	static const char *s_WeaponSubNames[] = {
		"原版武器",
		"GMod 插件武器 (SWEPs)"
	};

	static const char *s_VehicleSubNames[] = {
		"原版载具",
		"GMod 插件载具"
	};

	static const char *s_EntitySubNames[] = {
		"原版实体",
		"GMod 插件实体 (SENTs)"
	};

	static void FormatAddonLabel( const char *rawName, std::string &out )
	{
		const char *disp = rawName;
		if ( Q_strnicmp( disp, "weapon_", 7 ) == 0 ) disp += 7;
		else if ( Q_strnicmp( disp, "sent_", 5 ) == 0 ) disp += 5;
		else if ( Q_strnicmp( disp, "npc_", 4 ) == 0 ) disp += 4;
		out = disp;
		for ( size_t k = 0; k < out.size(); ++k )
		{
			if ( out[k] == '_' ) out[k] = ' ';
			else if ( k == 0 || out[k - 1] == ' ' ) out[k] = (char)toupper( (unsigned char)out[k] );
		}
	}

	static void RefreshDynamicGModSents()
	{
		s_DynamicSents.clear();
		s_DynamicSentViews.clear();
		if ( !filesystem )
			return;
		FileFindHandle_t hFind;
		const char *fn = filesystem->FindFirstEx( "lua/entities/*", "GAME", &hFind );
		while ( fn )
		{
			if ( fn[0] != '.' )
			{
				char name[128];
				Q_strncpy( name, fn, sizeof( name ) );
				char *ext = V_stristr( name, ".lua" );
				if ( ext ) *ext = '\0';
				std::string cmd = std::string( "gmod_spawn_lua_sent " ) + name;
				bool dup = false;
				for ( size_t i = 0; i < s_DynamicSents.size(); ++i )
					if ( Q_stricmp( s_DynamicSents[i].cmd.c_str(), cmd.c_str() ) == 0 ) { dup = true; break; }
				if ( !dup )
				{
					DynamicSwepEntry_t e;
					FormatAddonLabel( name, e.label );
					e.cmd = cmd;
					s_DynamicSents.push_back( e );
				}
			}
			fn = filesystem->FindNext( hFind );
		}
		if ( hFind != FILESYSTEM_INVALID_FIND_HANDLE )
			filesystem->FindClose( hFind );
		for ( size_t i = 0; i < s_DynamicSents.size(); ++i )
		{
			CSpawnMenu::SpawnItem_t v = { s_DynamicSents[i].label.c_str(), s_DynamicSents[i].cmd.c_str() };
			s_DynamicSentViews.push_back( v );
		}
	}

	static void RefreshDynamicGModNpcs()
	{
		s_DynamicNpcs.clear();
		s_DynamicNpcViews.clear();
		CUtlVector< CUtlString > ids, names;
		LuaClientQueryGModList( "NPC", ids, names );
		for ( int i = 0; i < ids.Count(); ++i )
		{
			DynamicSwepEntry_t e;
			e.label = names[i].Get();
			e.cmd   = ids[i].Get();
			s_DynamicNpcs.push_back( e );
		}
		// Also discover custom scripted NPCs in lua/entities/* (npc_* or ENT.Type = "ai"/"nextbot")
		if ( filesystem )
		{
			FileFindHandle_t hFind;
			const char *fn = filesystem->FindFirstEx( "lua/entities/*", "GAME", &hFind );
			while ( fn )
			{
				if ( fn[0] != '.' )
				{
					char name[128];
					Q_strncpy( name, fn, sizeof( name ) );
					char *ext = V_stristr( name, ".lua" );
					if ( ext ) *ext = '\0';
					if ( Q_strnicmp( name, "npc_", 4 ) == 0 || Q_stristr( name, "snpc" ) )
					{
						bool dup = false;
						for ( size_t i = 0; i < s_DynamicNpcs.size(); ++i )
							if ( Q_stricmp( s_DynamicNpcs[i].cmd.c_str(), name ) == 0 ) { dup = true; break; }
						if ( !dup )
						{
							DynamicSwepEntry_t e;
							FormatAddonLabel( name, e.label );
							e.cmd = name;
							s_DynamicNpcs.push_back( e );
						}
					}
				}
				fn = filesystem->FindNext( hFind );
			}
			if ( hFind != FILESYSTEM_INVALID_FIND_HANDLE )
				filesystem->FindClose( hFind );
		}
		for ( size_t i = 0; i < s_DynamicNpcs.size(); ++i )
		{
			CSpawnMenu::SpawnItem_t v = { s_DynamicNpcs[i].label.c_str(), s_DynamicNpcs[i].cmd.c_str() };
			s_DynamicNpcViews.push_back( v );
		}
	}

	static void RefreshDynamicGModVehicles()
	{
		s_DynamicVehicles.clear();
		s_DynamicVehicleViews.clear();
		CUtlVector< CUtlString > ids, names;
		LuaClientQueryGModList( "Vehicles", ids, names );
		for ( int i = 0; i < ids.Count(); ++i )
		{
			DynamicSwepEntry_t e;
			e.label = names[i].Get();
			e.cmd   = std::string( "gmod_spawn_lua_vehicle " ) + ids[i].Get();
			s_DynamicVehicles.push_back( e );
		}
		for ( size_t i = 0; i < s_DynamicVehicles.size(); ++i )
		{
			CSpawnMenu::SpawnItem_t v = { s_DynamicVehicles[i].label.c_str(), s_DynamicVehicles[i].cmd.c_str() };
			s_DynamicVehicleViews.push_back( v );
		}
	}

	static void RefreshDynamicGModSweps()
	{
		s_DynamicSweps.clear();
		s_DynamicSwepViews.clear();
		if ( !filesystem )
			return;

		// Top quick action: grant all registered GMod SWEPs in one click
		{
			DynamicSwepEntry_t allBtn;
			allBtn.label = "★ 一键获取全部插件武器";
			allBtn.cmd   = "gmod_give_all_sweps";
			s_DynamicSweps.push_back( allBtn );
		}

		// Preferred path: query live Lua SWEP metadata (resolves SWEP.Base inheritance,
		// hides non-spawnable base templates like df_knife_base, and groups by category!)
		static const char *s_CatBadges[4] = { "[枪械] ", "[近战] ", "[投掷] ", "[重武器] " };
		static const int s_CatOrder[4] = { 1, 0, 2, 3 }; // Melee, Ranged, Throwable, Launcher/RPG

		CUtlVector< CUtlString > qIds, qNames;
		CUtlVector< int > qCats;
		LuaClientQueryGModSweps( qIds, qNames, qCats );
		if ( qIds.Count() > 0 )
		{
			for ( int pass = 0; pass < 4; ++pass )
			{
				int wantCat = s_CatOrder[pass];
				for ( int i = 0; i < qIds.Count(); ++i )
				{
					int cat = clamp( qCats[i], 0, 3 );
					if ( cat != wantCat )
						continue;
					DynamicSwepEntry_t e;
					e.label = std::string( s_CatBadges[cat] ) + qNames[i].Get();
					e.cmd   = std::string( "gmod_give_swep " ) + qIds[i].Get();
					s_DynamicSweps.push_back( e );
				}
			}
		}
		else
		{
			FileFindHandle_t hFind;
			const char *fn = filesystem->FindFirstEx( "lua/weapons/*", "GAME", &hFind );
			while ( fn )
			{
				if ( fn[0] != '.' && Q_stricmp( fn, "gmod_tool" ) != 0 && !Q_stristr( fn, "_base" ) )
				{
					char name[128];
					Q_strncpy( name, fn, sizeof( name ) );
					char *ext = V_stristr( name, ".lua" );
					if ( ext ) *ext = '\0';

					bool dup = false;
					std::string cmd = std::string( "gmod_give_swep " ) + name;
					for ( size_t i = 0; i < s_DynamicSweps.size(); ++i )
					{
						if ( Q_stricmp( s_DynamicSweps[i].cmd.c_str(), cmd.c_str() ) == 0 ) { dup = true; break; }
					}
					if ( !dup )
					{
						const char *disp = ( Q_strnicmp( name, "weapon_", 7 ) == 0 ) ? ( name + 7 ) : name;
						std::string lbl( disp );
						for ( size_t k = 0; k < lbl.size(); ++k )
						{
							if ( lbl[k] == '_' ) lbl[k] = ' ';
							else if ( k == 0 || lbl[k - 1] == ' ' ) lbl[k] = (char)toupper( (unsigned char)lbl[k] );
						}
						DynamicSwepEntry_t e;
						e.label = lbl;
						e.cmd = cmd;
						s_DynamicSweps.push_back( e );
					}
				}
				fn = filesystem->FindNext( hFind );
			}
			if ( hFind != FILESYSTEM_INVALID_FIND_HANDLE )
				filesystem->FindClose( hFind );
		}

		for ( size_t i = 0; i < s_DynamicSweps.size(); ++i )
		{
			CSpawnMenu::SpawnItem_t view;
			view.label = s_DynamicSweps[i].label.c_str();
			view.cmd   = s_DynamicSweps[i].cmd.c_str();
			s_DynamicSwepViews.push_back( view );
		}
	}

	// --- Weapons ---
	static const SpawnEntry_t s_Weapons[] = {
		{ "★ 物理枪 (Physgun)", "give weapon_physgun; use weapon_physgun" },
		{ "★ 工具枪 (Tool Gun)", "give weapon_toolgun; use weapon_toolgun" },
		{ "重力枪 (Gravity Gun)", "give weapon_physcannon; use weapon_physcannon" },
		{ "获取全武器 + 全补给", "impulse 101" },
		{ "撬棍 (Crowbar)", "give weapon_crowbar; use weapon_crowbar" },
		{ "电击棍 (Stunstick)", "give weapon_stunstick; use weapon_stunstick" },
		{ "9mm 手枪 (Pistol)", "give weapon_pistol; use weapon_pistol" },
		{ ".357 左轮 (Magnum)", "give weapon_357; use weapon_357" },
		{ "冲锋枪 (SMG1)", "give weapon_smg1; use weapon_smg1" },
		{ "脉冲步枪 (AR2)", "give weapon_ar2; use weapon_ar2" },
		{ "霰弹枪 (Shotgun)", "give weapon_shotgun; use weapon_shotgun" },
		{ "十字弩 (Crossbow)", "give weapon_crossbow; use weapon_crossbow" },
		{ "火箭筒 (RPG)", "give weapon_rpg; use weapon_rpg" },
		{ "手榴弹 (Frag)", "give weapon_frag; use weapon_frag" },
		{ "蚁狮诱饵 (Bugbait)", "give weapon_bugbait; use weapon_bugbait" },
		{ "独立 RPG 手枪", "give weapon_rpgpistol; use weapon_rpgpistol" },
		{ "独立 AR3FIRE", "give weapon_ar3fire; use weapon_ar3fire" },
		{ "清空手头弹药补满", "give item_ammo_ar2_large; give item_ammo_smg1_large; give item_box_buckshot; give item_rpg_round" },
	};

	// --- NPCs ---
	static const char *s_NpcSubNames[] = {
		"反抗军/友军",
		"联合军",
		"僵尸/头蟹",
		"蚁狮/生物",
		"GMod 插件 NPC"
	};

	static const char *s_NpcWeaponLabels[] = {
		"NPC武器: 默认",
		"NPC武器: SMG1",
		"NPC武器: AR2",
		"NPC武器: 霰弹枪",
		"NPC武器: RPG",
		"NPC武器: 撬棍"
	};

	static const char *s_NpcWeaponClasses[] = {
		"default",
		"weapon_smg1",
		"weapon_ar2",
		"weapon_shotgun",
		"weapon_rpg",
		"weapon_crowbar"
	};

	static const SpawnEntry_t s_NpcsRebels[] = {
		{ "反抗军市民", "npc_citizen" },
		{ "艾莉克斯 (Alyx)", "npc_alyx" },
		{ "巴尼 (Barney)", "npc_barney" },
		{ "弗地冈人", "npc_vortigaunt" },
		{ "狗狗 (Dog)", "npc_dog" },
		{ "G-Man", "npc_gman" },
		{ "神父 (Grigori)", "npc_monk" },
		{ "克莱纳博士", "npc_kleiner" },
		{ "伊莱博士", "npc_eli" },
		{ "布林博士", "npc_breen" },
	};

	static const SpawnEntry_t s_NpcsCombine[] = {
		{ "国民护卫队 (Metrocop)", "npc_metropolice" },
		{ "联合军士兵 (Combine)", "npc_combine_s" },
		{ "地面机枪炮塔", "npc_turret_floor" },
		{ "滚雷 (Rollermine)", "npc_rollermine" },
		{ "飞锯 (Manhack)", "npc_manhack" },
		{ "侦察无人机", "npc_cscanner" },
		{ "三脚机甲 (Strider)", "npc_strider" },
		{ "联合军武装直升机", "npc_helicopter" },
		{ "联合军炮艇机", "npc_combinegunship" },
	};

	static const SpawnEntry_t s_NpcsZombies[] = {
		{ "普通僵尸", "npc_zombie" },
		{ "敏捷僵尸", "npc_fastzombie" },
		{ "剧毒僵尸", "npc_poisonzombie" },
		{ "普通头蟹", "npc_headcrab" },
		{ "快速头蟹", "npc_headcrab_fast" },
		{ "剧毒头蟹", "npc_headcrab_black" },
	};

	static const SpawnEntry_t s_NpcsCreatures[] = {
		{ "蚁狮 (Antlion)", "npc_antlion" },
		{ "蚁狮守卫 (Boss)", "npc_antlionguard" },
		{ "藤壶怪 (Barnacle)", "npc_barnacle" },
		{ "乌鸦 (Crow)", "npc_crow" },
		{ "鸽子 (Pigeon)", "npc_pigeon" },
		{ "海鸥 (Seagull)", "npc_seagull" },
	};

	// --- Vehicles ---
	static const SpawnEntry_t s_Vehicles[] = {
		{ "沙滩越野车 (Jeep)", "ch_createjeep" },
		{ "气垫船 (Airboat)", "ch_createairboat" },
		{ "物理轿车壳 A", "gmod_spawn_prop props_vehicles/car002a_physics.mdl" },
		{ "物理轿车壳 B", "gmod_spawn_prop props_vehicles/car005a_physics.mdl" },
		{ "掀背轿车壳", "gmod_spawn_prop props_vehicles/car001a_hatchback.mdl" },
		{ "汽车轮胎", "gmod_spawn_prop props_vehicles/tire001c_car.mdl" },
	};

	// --- Entities ---
	static const SpawnEntry_t s_Entities[] = {
		{ "医疗包 (+25 HP)", "gmod_spawn_ent item_healthkit" },
		{ "小血瓶 (+10 HP)", "gmod_spawn_ent item_healthvial" },
		{ "护甲电池 (+15 HEV)", "gmod_spawn_ent item_battery" },
		{ "壁挂医疗站", "gmod_spawn_ent item_healthcharger" },
		{ "壁挂护甲站", "gmod_spawn_ent item_suitcharger" },
		{ "联合军跳雷", "gmod_spawn_ent combine_mine" },
		{ "爆炸油桶", "gmod_spawn_prop props_c17/oildrum001_explosive.mdl" },
		{ "手枪弹药盒", "gmod_spawn_ent item_ammo_pistol_large" },
		{ "左轮弹药盒", "gmod_spawn_ent item_ammo_357_large" },
		{ "SMG 弹药盒", "gmod_spawn_ent item_ammo_smg1_large" },
		{ "SMG 榴弹", "gmod_spawn_ent item_ammo_smg1_grenade" },
		{ "AR2 弹药盒", "gmod_spawn_ent item_ammo_ar2_large" },
		{ "AR2 能量球", "gmod_spawn_ent item_ammo_ar2_altfire" },
		{ "霰弹枪弹药盒", "gmod_spawn_ent item_box_buckshot" },
		{ "十字弩箭矢", "gmod_spawn_ent item_ammo_crossbow" },
		{ "RPG 火箭弹", "gmod_spawn_ent item_rpg_round" },
	};

	// --- Utilities / Settings ---
	static const char *s_UtilSubNames[] = {
		"沙盒开关",
		"重力/时间",
		"物理枪配色",
		"蓝图存档"
	};

	static const SpawnEntry_t s_UtilToggles[] = {
		{ "无敌模式 (God)", "god" },
		{ "穿墙飞行 (Noclip)", "noclip" },
		{ "隐身/不被攻击", "notarget" },
		{ "锁血 1 点 (Buddha)", "buddha" },
		{ "开启无限弹药", "sv_infinite_ammo 1" },
		{ "关闭无限弹药", "sv_infinite_ammo 0" },
		{ "关闭/恢复 AI 思考", "ai_disable" },
		{ "切换 AI 忽略玩家", "toggle ai_ignoreplayers 0 1" },
		{ "开启自动连跳", "sv_autobhop 1" },
		{ "关闭自动连跳", "sv_autobhop 0" },
		{ "开启去除速限", "sv_speedinf 1" },
		{ "关闭去除速限", "sv_speedinf 0" },
		{ "第三人称视角", "thirdperson" },
		{ "第一人称视角", "firstperson" },
		{ "单线程渲染修复", "mat_queue_mode 0" },
		{ "清理全图 NPC", "gmod_cleanup_npcs" },
		{ "清理全部生成物", "gmod_cleanup" },
		{ "解冻全部物体", "gmod_unfreeze_all" },
	};

	static const SpawnEntry_t s_UtilWorld[] = {
		{ "正常重力 (600)", "sv_gravity 600" },
		{ "月球低重力 (150)", "sv_gravity 150" },
		{ "超低失重 (30)", "sv_gravity 30" },
		{ "超重重力 (1500)", "sv_gravity 1500" },
		{ "时间: 极慢 (0.2)", "host_timescale 0.2" },
		{ "时间: 慢动作 (0.4)", "host_timescale 0.4" },
		{ "时间: 正常 (1.0)", "host_timescale 1.0" },
		{ "时间: 加速 (2.0)", "host_timescale 2.0" },
		{ "旋转吸附: 45°", "gm_snapangles 45" },
		{ "旋转吸附: 15°", "gm_snapangles 15" },
		{ "旋转吸附: 90°", "gm_snapangles 90" },
		{ "旋转吸附: 关闭", "gm_snapangles 0" },
		{ "抓距上限: 4096", "physgun_maxrange 4096" },
		{ "抓距上限: 8192", "physgun_maxrange 8192" },
		{ "推拉速度: 10", "physgun_wheelspeed 10" },
		{ "推拉速度: 30", "physgun_wheelspeed 30" },
	};

	static const SpawnEntry_t s_UtilPhysgunColors[] = {
		{ "经典 GMod 蓝", "cl_physgun_color \"0.15 0.75 1.0\"" },
		{ "霓虹青色", "cl_physgun_color \"0.0 1.0 0.9\"" },
		{ "翡翠绿", "cl_physgun_color \"0.15 1.0 0.35\"" },
		{ "烈焰红", "cl_physgun_color \"1.0 0.2 0.15\"" },
		{ "赛博紫", "cl_physgun_color \"0.75 0.25 1.0\"" },
		{ "炫金黄", "cl_physgun_color \"1.0 0.8 0.1\"" },
		{ "樱花粉", "cl_physgun_color \"1.0 0.35 0.75\"" },
		{ "纯白光束", "cl_physgun_color \"1.0 1.0 1.0\"" },
		{ "显示物理枪光束", "physgun_drawbeams 1" },
		{ "隐藏物理枪光束", "physgun_drawbeams 0" },
	};

	static const SpawnEntry_t s_UtilDupes[] = {
		{ "★ 装备蓝图复制器", "gmod_toolmode duplicator; give weapon_toolgun; use weapon_toolgun" },
		{ "复制准星作品", "gmod_dupe_copy" },
		{ "粘贴剪贴板蓝图", "gmod_dupe_paste" },
		{ "保存到 存档槽 1", "gmod_dupe_save slot1" },
		{ "保存到 存档槽 2", "gmod_dupe_save slot2" },
		{ "保存到 存档槽 3", "gmod_dupe_save slot3" },
		{ "读取并生成 槽 1", "gmod_dupe_load slot1" },
		{ "读取并生成 槽 2", "gmod_dupe_load slot2" },
		{ "读取并生成 槽 3", "gmod_dupe_load slot3" },
		{ "◎ 打开工具圆盘", "gmod_wheel_tools" },
		{ "◎ 打开武器圆盘", "gmod_wheel_weapons" },
		{ "圆盘慢动作: 开", "gmod_wheel_slowmo 1" },
		{ "圆盘慢动作: 关", "gmod_wheel_slowmo 0" },
	};
}

CSpawnMenu::CSpawnMenu( vgui::VPANEL parent )
	: BaseClass( NULL, "SpawnMenu" )
	, m_nActiveTab( TAB_PROPS )
	, m_nSubCategory( 0 )
	, m_nNpcWeaponIdx( 0 )
	, m_nPage( 0 )
{
	SetParent( parent );
	SetProportional( false );
	SetSizeable( false );
	SetMoveable( false );
	SetTitleBarVisible( false );
	SetPaintBackgroundEnabled( true );
	SetPaintBorderEnabled( true );
	SetCloseButtonVisible( false );

	LayoutForScreen();
	RebuildUI();
	SetVisible( false );
}

CSpawnMenu::~CSpawnMenu()
{
	ClearDynamicControls();
}

void CSpawnMenu::ApplySchemeSettings( vgui::IScheme *pScheme )
{
	BaseClass::ApplySchemeSettings( pScheme );
	SetBgColor( Color( 18, 22, 30, 232 ) );
	SetBorder( pScheme->GetBorder( "FrameBorder" ) );
}

void CSpawnMenu::PaintBackground( void )
{
	int w, h;
	GetSize( w, h );

	// Outer dark translucent panel
	vgui::surface()->DrawSetColor( 16, 20, 28, 232 );
	vgui::surface()->DrawFilledRect( 0, 0, w, h );

	// Top header strip
	int headerH = MAX( 38, h / 11 );
	vgui::surface()->DrawSetColor( 24, 31, 44, 245 );
	vgui::surface()->DrawFilledRect( 0, 0, w, headerH );

	// Cyan accent divider under header
	vgui::surface()->DrawSetColor( 45, 175, 245, 200 );
	vgui::surface()->DrawFilledRect( 0, headerH - 2, w, headerH );

	// Vertical divider between Spawnlist (72%) and Right Tools panel (28%)
	int splitX = ( w * 72 ) / 100;
	vgui::surface()->DrawSetColor( 55, 68, 92, 220 );
	vgui::surface()->DrawFilledRect( splitX, headerH, splitX + 2, h );

	// Slightly darker right Tools sidebar background
	vgui::surface()->DrawSetColor( 20, 26, 36, 238 );
	vgui::surface()->DrawFilledRect( splitX + 2, headerH, w, h );

	// Outer border
	vgui::surface()->DrawSetColor( 65, 145, 210, 180 );
	vgui::surface()->DrawOutlinedRect( 0, 0, w, h );
}

void CSpawnMenu::LayoutForScreen( void )
{
	int sw = 1280, sh = 720;
	vgui::surface()->GetScreenSize( sw, sh );
	if ( sw < 640 ) sw = 640;
	if ( sh < 400 ) sh = 400;

	int wide = ( sw * 88 ) / 100;
	int tall = ( sh * 86 ) / 100;
	SetSize( wide, tall );
	SetPos( ( sw - wide ) / 2, ( sh - tall ) / 2 );
}

void CSpawnMenu::ClearDynamicControls( void )
{
	for ( int i = 0; i < m_DynamicControls.Count(); ++i )
	{
		if ( m_DynamicControls[i] )
			m_DynamicControls[i]->MarkForDeletion();
	}
	m_DynamicControls.RemoveAll();
}

void CSpawnMenu::StyleButton( vgui::Button *pBtn, bool bActive, bool bAccent, bool bDanger )
{
	if ( !pBtn )
		return;

	pBtn->SetContentAlignment( vgui::Label::a_center );
	if ( bAccent )
	{
		pBtn->SetDefaultColor( Color( 255, 255, 255, 255 ), Color( 20, 125, 195, 245 ) );
		pBtn->SetArmedColor( Color( 255, 255, 255, 255 ), Color( 36, 155, 225, 255 ) );
		pBtn->SetDepressedColor( Color( 255, 255, 255, 255 ), Color( 14, 95, 155, 255 ) );
	}
	else if ( bDanger )
	{
		pBtn->SetDefaultColor( Color( 255, 235, 235, 255 ), Color( 150, 42, 42, 235 ) );
		pBtn->SetArmedColor( Color( 255, 255, 255, 255 ), Color( 190, 56, 56, 255 ) );
		pBtn->SetDepressedColor( Color( 255, 255, 255, 255 ), Color( 120, 30, 30, 255 ) );
	}
	else if ( bActive )
	{
		pBtn->SetDefaultColor( Color( 255, 255, 255, 255 ), Color( 38, 128, 192, 245 ) );
		pBtn->SetArmedColor( Color( 255, 255, 255, 255 ), Color( 52, 148, 215, 255 ) );
		pBtn->SetDepressedColor( Color( 255, 255, 255, 255 ), Color( 28, 102, 156, 255 ) );
	}
	else
	{
		pBtn->SetDefaultColor( Color( 232, 238, 246, 255 ), Color( 36, 44, 58, 235 ) );
		pBtn->SetArmedColor( Color( 255, 255, 255, 255 ), Color( 52, 66, 88, 248 ) );
		pBtn->SetDepressedColor( Color( 255, 255, 255, 255 ), Color( 28, 92, 140, 255 ) );
	}
}

void CSpawnMenu::BuildMainTabBar( int x, int y, int w, int h )
{
	int gap = 6;
	int btnW = ( w - gap * ( TAB_COUNT - 1 ) ) / TAB_COUNT;
	int btnH = h - 8;

	for ( int i = 0; i < TAB_COUNT; ++i )
	{
		vgui::Button *pTab = new vgui::Button( this, "MainTab", s_MainTabNames[i] );
		pTab->SetPos( x + i * ( btnW + gap ), y + 4 );
		pTab->SetSize( btnW, btnH );
		char cmd[32];
		Q_snprintf( cmd, sizeof( cmd ), "_tab:%d", i );
		pTab->SetCommand( cmd );
		StyleButton( pTab, i == m_nActiveTab );
		m_DynamicControls.AddToTail( pTab );
	}
}

void CSpawnMenu::BuildSubCategoryBar( int x, int y, int w, int h )
{
	const char **pNames = NULL;
	int nCount = 0;

	if ( m_nActiveTab == TAB_PROPS )
	{
		pNames = s_PropSubNames;
		nCount = ARRAYSIZE( s_PropSubNames );
	}
	else if ( m_nActiveTab == TAB_WEAPONS )
	{
		pNames = s_WeaponSubNames;
		nCount = ARRAYSIZE( s_WeaponSubNames );
	}
	else if ( m_nActiveTab == TAB_NPCS )
	{
		pNames = s_NpcSubNames;
		nCount = ARRAYSIZE( s_NpcSubNames );
	}
	else if ( m_nActiveTab == TAB_VEHICLES )
	{
		pNames = s_VehicleSubNames;
		nCount = ARRAYSIZE( s_VehicleSubNames );
	}
	else if ( m_nActiveTab == TAB_ENTITIES )
	{
		pNames = s_EntitySubNames;
		nCount = ARRAYSIZE( s_EntitySubNames );
	}
	else if ( m_nActiveTab == TAB_UTILITIES )
	{
		pNames = s_UtilSubNames;
		nCount = ARRAYSIZE( s_UtilSubNames );
	}

	if ( nCount <= 0 )
		return;

	int extraSlots = ( m_nActiveTab == TAB_NPCS ) ? 1 : 0;
	int totalSlots = nCount + extraSlots;
	int gap = 6;
	int btnW = ( w - gap * ( totalSlots - 1 ) ) / totalSlots;

	for ( int i = 0; i < nCount; ++i )
	{
		vgui::Button *pBtn = new vgui::Button( this, "SubTab", pNames[i] );
		pBtn->SetPos( x + i * ( btnW + gap ), y );
		pBtn->SetSize( btnW, h );
		char cmd[32];
		Q_snprintf( cmd, sizeof( cmd ), "_sub:%d", i );
		pBtn->SetCommand( cmd );
		StyleButton( pBtn, i == m_nSubCategory );
		m_DynamicControls.AddToTail( pBtn );
	}

	if ( m_nActiveTab == TAB_NPCS )
	{
		vgui::Button *pWpn = new vgui::Button( this, "NpcWpnBtn", s_NpcWeaponLabels[m_nNpcWeaponIdx] );
		pWpn->SetPos( x + nCount * ( btnW + gap ), y );
		pWpn->SetSize( btnW, h );
		pWpn->SetCommand( "_npcwpn" );
		StyleButton( pWpn, false, true );
		m_DynamicControls.AddToTail( pWpn );
	}
}

const CSpawnMenu::SpawnItem_t *CSpawnMenu::GetCurrentItems( int &outCount ) const
{
	switch ( m_nActiveTab )
	{
	case TAB_PROPS:
		switch ( m_nSubCategory )
		{
		default:
		case 0: outCount = ARRAYSIZE( s_PropsClassic );   return reinterpret_cast< const SpawnItem_t * >( s_PropsClassic );
		case 1: outCount = ARRAYSIZE( s_PropsFurniture ); return reinterpret_cast< const SpawnItem_t * >( s_PropsFurniture );
		case 2: outCount = ARRAYSIZE( s_PropsBuilding );  return reinterpret_cast< const SpawnItem_t * >( s_PropsBuilding );
		case 3: outCount = ARRAYSIZE( s_PropsVehicles );  return reinterpret_cast< const SpawnItem_t * >( s_PropsVehicles );
		case 4: outCount = ARRAYSIZE( s_PropsCombine );   return reinterpret_cast< const SpawnItem_t * >( s_PropsCombine );
		}
	case TAB_WEAPONS:
		if ( m_nSubCategory == 1 )
		{
			RefreshDynamicGModSweps();
			outCount = (int)s_DynamicSwepViews.size();
			return outCount > 0 ? s_DynamicSwepViews.data() : NULL;
		}
		outCount = ARRAYSIZE( s_Weapons );
		return reinterpret_cast< const SpawnItem_t * >( s_Weapons );
	case TAB_NPCS:
		switch ( m_nSubCategory )
		{
		default:
		case 0: outCount = ARRAYSIZE( s_NpcsRebels );    return reinterpret_cast< const SpawnItem_t * >( s_NpcsRebels );
		case 1: outCount = ARRAYSIZE( s_NpcsCombine );   return reinterpret_cast< const SpawnItem_t * >( s_NpcsCombine );
		case 2: outCount = ARRAYSIZE( s_NpcsZombies );   return reinterpret_cast< const SpawnItem_t * >( s_NpcsZombies );
		case 3: outCount = ARRAYSIZE( s_NpcsCreatures ); return reinterpret_cast< const SpawnItem_t * >( s_NpcsCreatures );
		case 4:
			RefreshDynamicGModNpcs();
			outCount = (int)s_DynamicNpcViews.size();
			return outCount > 0 ? s_DynamicNpcViews.data() : NULL;
		}
	case TAB_VEHICLES:
		if ( m_nSubCategory == 1 )
		{
			RefreshDynamicGModVehicles();
			outCount = (int)s_DynamicVehicleViews.size();
			return outCount > 0 ? s_DynamicVehicleViews.data() : NULL;
		}
		outCount = ARRAYSIZE( s_Vehicles );
		return reinterpret_cast< const SpawnItem_t * >( s_Vehicles );
	case TAB_ENTITIES:
		if ( m_nSubCategory == 1 )
		{
			RefreshDynamicGModSents();
			outCount = (int)s_DynamicSentViews.size();
			return outCount > 0 ? s_DynamicSentViews.data() : NULL;
		}
		outCount = ARRAYSIZE( s_Entities );
		return reinterpret_cast< const SpawnItem_t * >( s_Entities );
	case TAB_UTILITIES:
		switch ( m_nSubCategory )
		{
		default:
		case 0: outCount = ARRAYSIZE( s_UtilToggles );       return reinterpret_cast< const SpawnItem_t * >( s_UtilToggles );
		case 1: outCount = ARRAYSIZE( s_UtilWorld );         return reinterpret_cast< const SpawnItem_t * >( s_UtilWorld );
		case 2: outCount = ARRAYSIZE( s_UtilPhysgunColors ); return reinterpret_cast< const SpawnItem_t * >( s_UtilPhysgunColors );
		case 3: outCount = ARRAYSIZE( s_UtilDupes );         return reinterpret_cast< const SpawnItem_t * >( s_UtilDupes );
		}
	default:
		outCount = 0;
		return NULL;
	}
}

void CSpawnMenu::BuildContentGrid( int x, int y, int w, int h )
{
	int itemCount = 0;
	const SpawnItem_t *items = GetCurrentItems( itemCount );
	if ( !items || itemCount <= 0 )
		return;

	const int cols = 3;
	const int gap = 8;
	const int footerH = 38;
	int gridH = h - footerH - gap;
	int targetRowH = clamp( gridH / 6, 36, 56 );
	int rows = MAX( 1, ( gridH + gap ) / ( targetRowH + gap ) );
	int perPage = cols * rows;
	int totalPages = ( itemCount + perPage - 1 ) / perPage;
	if ( m_nPage >= totalPages ) m_nPage = totalPages - 1;
	if ( m_nPage < 0 ) m_nPage = 0;

	int btnW = ( w - gap * ( cols - 1 ) ) / cols;
	int btnH = ( gridH - gap * ( rows - 1 ) ) / rows;

	int startIdx = m_nPage * perPage;
	int endIdx = MIN( itemCount, startIdx + perPage );

	for ( int i = startIdx; i < endIdx; ++i )
	{
		int localIdx = i - startIdx;
		int row = localIdx / cols;
		int col = localIdx % cols;

		vgui::Button *pBtn = new vgui::Button( this, "GridBtn", items[i].label );
		pBtn->SetPos( x + col * ( btnW + gap ), y + row * ( btnH + gap ) );
		pBtn->SetSize( btnW, btnH );

		if ( m_nActiveTab == TAB_NPCS )
		{
			char npcCmd[192];
			const char *spawnCmd = ( m_nSubCategory == 4 ) ? "gmod_spawn_lua_npc" : "gmod_spawn_npc";
			Q_snprintf( npcCmd, sizeof( npcCmd ), "%s %s %s",
				spawnCmd, items[i].cmd, s_NpcWeaponClasses[m_nNpcWeaponIdx] );
			pBtn->SetCommand( npcCmd );
		}
		else
		{
			pBtn->SetCommand( items[i].cmd );
		}

		bool bHighlight = ( m_nActiveTab == TAB_WEAPONS && i == 0 );
		StyleButton( pBtn, false, bHighlight );
		m_DynamicControls.AddToTail( pBtn );
	}

	// Bottom hint / pagination bar
	int footerY = y + h - footerH;
	if ( totalPages > 1 )
	{
		int navW = MIN( 130, w / 4 );
		vgui::Button *pPrev = new vgui::Button( this, "PagePrev", "< 上一页" );
		pPrev->SetPos( x, footerY );
		pPrev->SetSize( navW, footerH - 4 );
		pPrev->SetCommand( "_page:-1" );
		StyleButton( pPrev );
		m_DynamicControls.AddToTail( pPrev );

		char pageBuf[64];
		Q_snprintf( pageBuf, sizeof( pageBuf ), "第 %d / %d 页", m_nPage + 1, totalPages );
		vgui::Label *pLbl = new vgui::Label( this, "PageLbl", pageBuf );
		pLbl->SetPos( x + navW + 8, footerY );
		pLbl->SetSize( w - navW * 2 - 16, footerH - 4 );
		pLbl->SetContentAlignment( vgui::Label::a_center );
		pLbl->SetFgColor( Color( 185, 205, 225, 255 ) );
		m_DynamicControls.AddToTail( pLbl );

		vgui::Button *pNext = new vgui::Button( this, "PageNext", "下一页 >" );
		pNext->SetPos( x + w - navW, footerY );
		pNext->SetSize( navW, footerH - 4 );
		pNext->SetCommand( "_page:1" );
		StyleButton( pNext );
		m_DynamicControls.AddToTail( pNext );
	}
	else
	{
		vgui::Label *pHint = new vgui::Label( this, "HintLbl",
			"物理枪操作: 左键抓 | 右键冻结 | R解冻/双击全解冻 | E+滑屏旋转 | E+前后推拉" );
		pHint->SetPos( x, footerY );
		pHint->SetSize( w, footerH - 4 );
		pHint->SetContentAlignment( vgui::Label::a_west );
		pHint->SetFgColor( Color( 165, 195, 220, 240 ) );
		m_DynamicControls.AddToTail( pHint );
	}
}

void CSpawnMenu::BuildRightToolsPanel( int x, int y, int w, int h )
{
	struct ToolRow_t
	{
		const char *label1;
		const char *cmd1;
		const char *label2;
		const char *cmd2;
		bool accent;
		bool danger;
	};

	static const ToolRow_t s_ToolRows[] = {
		{ "★ 物理枪 (Physgun)", "give weapon_physgun; use weapon_physgun", "★ 工具枪 (Tool Gun)", "give weapon_toolgun; use weapon_toolgun", true, false },
		{ "◎ 工具快捷圆盘", "_close_wheel_tools", "◎ 武器快捷圆盘", "_close_wheel_weapons", true, false },
		{ "蓝图复制器 (Dupe)", "gmod_toolmode duplicator; give weapon_toolgun; use weapon_toolgun", "撤销 (Undo)", "gmod_undo", false, false },
		{ "焊接 (Weld)", "gmod_toolmode weld; give weapon_toolgun; use weapon_toolgun", "绳索 (Rope)", "gmod_toolmode rope; give weapon_toolgun; use weapon_toolgun", false, false },
		{ "轴承 (Axis)", "gmod_toolmode axis; give weapon_toolgun; use weapon_toolgun", "弹簧 (Elastic)", "gmod_toolmode elastic; give weapon_toolgun; use weapon_toolgun", false, false },
		{ "推进器 (Thruster)", "gmod_toolmode thruster; give weapon_toolgun; use weapon_toolgun", "气球 (Balloon)", "gmod_toolmode balloon; give weapon_toolgun; use weapon_toolgun", false, false },
		{ "电动轮 (Wheel)", "gmod_toolmode wheel; give weapon_toolgun; use weapon_toolgun", "遥控炸药 (C4)", "gmod_toolmode dynamite; give weapon_toolgun; use weapon_toolgun", false, false },
		{ "冻结 (Freeze)", "gmod_toolmode freeze; give weapon_toolgun; use weapon_toolgun", "移除器 (Remover)", "gmod_toolmode remover; give weapon_toolgun; use weapon_toolgun", false, false },
		{ "染色 (Color)", "gmod_toolmode color; give weapon_toolgun; use weapon_toolgun", "材质 (Material)", "gmod_toolmode material; give weapon_toolgun; use weapon_toolgun", false, false },
		{ "无碰撞 (NoCollide)", "gmod_toolmode nocollide; give weapon_toolgun; use weapon_toolgun", "保持直立", "gmod_toolmode upright; give weapon_toolgun; use weapon_toolgun", false, false },
		{ "点燃 (Ignite)", "gmod_toolmode ignite; give weapon_toolgun; use weapon_toolgun", "物理发射", "gmod_toolmode launch; give weapon_toolgun; use weapon_toolgun", false, false },
		{ "清理生成物", "gmod_cleanup", "解冻全部", "gmod_unfreeze_all", false, false },
		{ "关闭菜单 (Close)", "_close", NULL, NULL, false, true },
	};

	const int numRows = ARRAYSIZE( s_ToolRows );
	const int gap = 6;
	int btnH = ( h - gap * ( numRows - 1 ) ) / numRows;

	for ( int i = 0; i < numRows; ++i )
	{
		int rowY = y + i * ( btnH + gap );
		if ( s_ToolRows[i].label2 == NULL )
		{
			vgui::Button *pBtn = new vgui::Button( this, "ToolBtn", s_ToolRows[i].label1 );
			pBtn->SetPos( x, rowY );
			pBtn->SetSize( w, btnH );
			pBtn->SetCommand( s_ToolRows[i].cmd1 );
			StyleButton( pBtn, false, s_ToolRows[i].accent, s_ToolRows[i].danger );
			m_DynamicControls.AddToTail( pBtn );
		}
		else
		{
			int halfW = ( w - gap ) / 2;
			vgui::Button *pBtn1 = new vgui::Button( this, "ToolBtnL", s_ToolRows[i].label1 );
			pBtn1->SetPos( x, rowY );
			pBtn1->SetSize( halfW, btnH );
			pBtn1->SetCommand( s_ToolRows[i].cmd1 );
			StyleButton( pBtn1, false, s_ToolRows[i].accent, s_ToolRows[i].danger );
			m_DynamicControls.AddToTail( pBtn1 );

			vgui::Button *pBtn2 = new vgui::Button( this, "ToolBtnR", s_ToolRows[i].label2 );
			pBtn2->SetPos( x + halfW + gap, rowY );
			pBtn2->SetSize( w - halfW - gap, btnH );
			pBtn2->SetCommand( s_ToolRows[i].cmd2 );
			StyleButton( pBtn2, false, s_ToolRows[i].accent, s_ToolRows[i].danger );
			m_DynamicControls.AddToTail( pBtn2 );
		}
	}
}

void CSpawnMenu::RebuildUI( void )
{
	ClearDynamicControls();

	int w, h;
	GetSize( w, h );

	int pad = 10;
	int headerH = MAX( 38, h / 11 );
	int splitX = ( w * 72 ) / 100;

	// Top main tab bar spans the left pane + title on right header
	BuildMainTabBar( pad, 0, splitX - pad * 2, headerH );

	vgui::Label *pToolTitle = new vgui::Label( this, "ToolsTitle", "GMod 快捷工具 (Tools)" );
	pToolTitle->SetPos( splitX + pad, 2 );
	pToolTitle->SetSize( w - splitX - pad * 2, headerH - 4 );
	pToolTitle->SetContentAlignment( vgui::Label::a_center );
	pToolTitle->SetFgColor( Color( 130, 215, 255, 255 ) );
	m_DynamicControls.AddToTail( pToolTitle );

	// Left content area
	int contentX = pad;
	int contentY = headerH + pad;
	int contentW = splitX - pad * 2;
	int contentH = h - contentY - pad;

	bool bHasSubBar = ( m_nActiveTab == TAB_PROPS || m_nActiveTab == TAB_WEAPONS ||
		m_nActiveTab == TAB_NPCS || m_nActiveTab == TAB_VEHICLES ||
		m_nActiveTab == TAB_ENTITIES || m_nActiveTab == TAB_UTILITIES );
	if ( bHasSubBar )
	{
		int subH = clamp( h / 14, 30, 42 );
		BuildSubCategoryBar( contentX, contentY, contentW, subH );
		contentY += subH + 8;
		contentH -= ( subH + 8 );
	}

	BuildContentGrid( contentX, contentY, contentW, contentH );

	// Right persistent Tools sidebar
	BuildRightToolsPanel( splitX + pad, headerH + pad, w - splitX - pad * 2, h - headerH - pad * 2 );

	InvalidateLayout( true );
}

void CSpawnMenu::OpenMenu( void )
{
	LayoutForScreen();
	RebuildUI();
	Activate();
	SetVisible( true );
	vgui::surface()->SetCursor( vgui::dc_arrow );
}

void CSpawnMenu::CloseMenu( void )
{
	SetVisible( false );
	vgui::surface()->SetCursor( vgui::dc_none );
	vgui::input()->SetMouseCapture( NULL );
}

void CSpawnMenu::OnKeyCodePressed( vgui::KeyCode code )
{
	if ( code == KEY_ESCAPE || code == KEY_U )
	{
		CloseMenu();
		return;
	}
	BaseClass::OnKeyCodePressed( code );
}

void CSpawnMenu::OnCommand( const char *command )
{
	if ( !command || !command[0] )
		return;

	if ( Q_stricmp( command, "_close" ) == 0 || Q_stricmp( command, "Close" ) == 0 )
	{
		CloseMenu();
		return;
	}
	if ( Q_stricmp( command, "_close_wheel_tools" ) == 0 )
	{
		CloseMenu();
		engine->ClientCmd_Unrestricted( "gmod_wheel_tools\n" );
		return;
	}
	if ( Q_stricmp( command, "_close_wheel_weapons" ) == 0 )
	{
		CloseMenu();
		engine->ClientCmd_Unrestricted( "gmod_wheel_weapons\n" );
		return;
	}

	if ( Q_strnicmp( command, "_tab:", 5 ) == 0 )
	{
		int tab = atoi( command + 5 );
		if ( tab >= 0 && tab < TAB_COUNT && tab != m_nActiveTab )
		{
			m_nActiveTab = tab;
			m_nSubCategory = 0;
			m_nPage = 0;
			RebuildUI();
		}
		return;
	}

	if ( Q_strnicmp( command, "_sub:", 5 ) == 0 )
	{
		int sub = atoi( command + 5 );
		if ( sub != m_nSubCategory )
		{
			m_nSubCategory = sub;
			m_nPage = 0;
			RebuildUI();
		}
		return;
	}

	if ( Q_stricmp( command, "_npcwpn" ) == 0 )
	{
		m_nNpcWeaponIdx = ( m_nNpcWeaponIdx + 1 ) % ARRAYSIZE( s_NpcWeaponClasses );
		RebuildUI();
		return;
	}

	if ( Q_strnicmp( command, "_page:", 6 ) == 0 )
	{
		m_nPage += atoi( command + 6 );
		RebuildUI();
		return;
	}

	// Execute sandbox command (ensure sv_cheats 1 so spawn/give/god/noclip always work)
	engine->ClientCmd_Unrestricted( "sv_cheats 1\n" );
	engine->ClientCmd_Unrestricted( command );
	engine->ClientCmd_Unrestricted( "\n" );
}

void CC_ToggleSpawnMenu( void )
{
	if ( !g_pSpawnMenu )
		return;

	if ( g_pSpawnMenu->IsVisible() )
		g_pSpawnMenu->CloseMenu();
	else
		g_pSpawnMenu->OpenMenu();
}

static void CC_PlusMenu( void )
{
	if ( g_pSpawnMenu && !g_pSpawnMenu->IsVisible() )
		g_pSpawnMenu->OpenMenu();
}

static void CC_MinusMenu( void )
{
	if ( g_pSpawnMenu && g_pSpawnMenu->IsVisible() )
		g_pSpawnMenu->CloseMenu();
}

static ConCommand toggle_spawnmenu( "toggle_spawnmenu", CC_ToggleSpawnMenu, "显示/隐藏 GMod 风格生成菜单" );
static ConCommand spawnmenu_alias( "spawnmenu", CC_ToggleSpawnMenu, "显示/隐藏 GMod 风格生成菜单" );
static ConCommand plus_menu( "+menu", CC_PlusMenu, "按住打开 GMod 生成菜单" );
static ConCommand minus_menu( "-menu", CC_MinusMenu, "松开关闭 GMod 生成菜单" );

void VGUI_CreateSpawnMenu( vgui::VPANEL parent )
{
	g_pSpawnMenu = new CSpawnMenu( parent );
	if ( engine )
	{
		const char *bound = engine->Key_LookupBinding( "toggle_spawnmenu" );
		if ( !bound || !bound[0] )
			engine->ClientCmd_Unrestricted( "bind u toggle_spawnmenu\n" );
	}
}
