/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// RmlUi screen DOM builders, option actions, datapad and connection screen (UI-96).

#ifdef DF3_RMLUI
#include <RmlUi/Core.h>
#include <RmlUi/Core/Elements/ElementFormControlSelect.h>
#endif

#include "cl_rml_local.h"
#include "rml_episodes.h"
#include "rml_turbolift.h"
#include "rml_text.h"
#include "client/vmachine.h"
#include "engine/api/datapad.h"
#include "client/cl_binds.h"
#include "core/campaign.h"
#include "core/game_desc.h"

extern qboolean SG_GameAllowedToSaveHere( qboolean inCamera );
extern int SG_GetSaveGameComment( const char *psPathlessBaseName, char *sComment,
	char *sMapName );

#ifdef DF3_RMLUI

// One row, activated.
static void CL_RmlSetDatapadPage( int page );

// The controls screen's waiting row, and the two functions that move it. See
// CL_RmlBuildBinds; they are defined below and used by the activation above.

// Whether the pause is OURS. See the note in CL_RmlFrame.
static void CL_RmlBindWaiting( Rml::ElementDocument *doc, int row, qboolean waiting );

// The setting a row id names, or NULL. "opt_<cvar>" is the row and the same
// name with sw_, less_ or more_ in front of it is a part of it.
const uiOption_t *CL_RmlOptionFor( const char *cvar )
{
	// BOTH LISTS, because a row id says nothing about which screen it came from
	// and the two do not overlap - see the note on uiOptionSet_t. Settings
	// first, so a name that somehow appeared in both would resolve to the one a
	// player can reach.
	for ( int set = 0; set < UI_SET_COUNT; set++ ) {
		for ( int i = 0; i < UI_OptionCount( (uiOptionSet_t)set ); i++ ) {
			const uiOption_t *opt = UI_OptionAt( (uiOptionSet_t)set, i );

			if ( !strcmp( cvar, opt->cvar ) ) {
				return opt;
			}
		}
	}

	return nullptr;
}

// CL_RmlStepRow
void CL_RmlStepRow( const char *id, int direction )
{
	if ( !strncmp( id, "opt_", 4 ) ) {
		const uiOption_t *opt = CL_RmlOptionFor( id + 4 );

		if ( !opt || UI_OptionLocked( opt ) ) {
			return;
		}

		if ( UI_OptionControl( opt ) == UI_CONTROL_RANGE ) {
			const int view = Cvar_VariableIntegerValue( "r_debugView" );

			Cvar_Set( "r_debugView", va( "%i", ( view + ( ( direction > 0 ) ? 1 : 22 ) ) % 23 ) );
			return;
		}

		if ( UI_OptionControl( opt ) == UI_CONTROL_TOGGLE ) {
			UI_OptionCycle( opt );
			return;
		}

		UI_OptionStep( opt, direction );
	}
}

static void CL_RmlBuildDatapad( Rml::ElementDocument *doc );
void CL_RmlBuildDialogue( Rml::ElementDocument *doc );
static void CL_RmlBuildBinds( Rml::ElementDocument *doc );
static void CL_RmlBindWaiting( Rml::ElementDocument *doc, int row, qboolean waiting );
static bool s_dialogNeedsRefresh = false;

bool CL_RmlConsumeDialogRefresh( void )
{
	const bool was = s_dialogNeedsRefresh;
	s_dialogNeedsRefresh = false;
	return was;
}

static void CL_RmlScheduleRebuild( unsigned flag, const char *focusId = nullptr )
{
	rml_menu_dirty |= flag;
	if ( focusId && focusId[0] ) {
		Q_strncpyz( rml_menu_focusAfter, focusId, sizeof( rml_menu_focusAfter ) );
	}
	if ( !rml_inEvent ) {
		CL_RmlFlushDirty();
	}
}

void CL_RmlFlushDirty( void )
{
	if ( !rml_menu_dirty ) {
		return;
	}
	const unsigned dirty = rml_menu_dirty;
	rml_menu_dirty = 0;

	char focusId[MAX_QPATH];
	Q_strncpyz( focusId, rml_menu_focusAfter, sizeof( focusId ) );
	rml_menu_focusAfter[0] = '\0';

	if ( !rml_menu ) {
		return;
	}

	if ( dirty & RML_DIRTY_DATAPAD ) {
		Rml::Element *host = rml_menu->GetElementById( "datapad" );
		if ( host ) {
			host->RemoveAttribute( "page" );
		}
		CL_RmlBuildDatapad( rml_menu );
	}
	if ( dirty & RML_DIRTY_BINDS ) {
		CL_RmlBuildBinds( rml_menu );
		if ( rml_bindWait >= 0 ) {
			CL_RmlBindWaiting( rml_menu, rml_bindWait, qtrue );
		}
	}

	CL_RmlCollectRows( rml_menu );
	if ( focusId[0] ) {
		CL_RmlFocusById( focusId );
	}
}

qboolean CL_RmlActivate( const char *id )
{
	if ( !strncmp( id, "game_", 5 ) && id[5] ) {
		// Defer game switch out of RmlUi's click event stack (avoids UAF on RemoveContext).
		Cbuf_ExecuteText( EXEC_INSERT, va( "game %s\n", id + 5 ) );
		return qtrue;
	}

	if ( !strcmp( id, "back" ) ) {
		CL_RmlBack();
		return qtrue;
	}

	if ( !strcmp( id, "apply" ) ) {
		if ( UI_OptionNeedsRestart() ) {
			UI_OptionClearRestart();
			Cbuf_ExecuteText( EXEC_INSERT, "vid_restart\n" );
		} else {
			Com_Printf( "settings: no changes need vid_restart\n" );
		}
		return qtrue;
	}

	if ( !strncmp( id, "goto_", 5 ) ) {
		// The id names the document, so a screen reaches another screen without
		// anything here knowing the two exist. Adding a screen is then adding a
		// file and a row in another file, which is the whole point of the
		// documents being assets.
		CL_RmlGoto( va( "rml/%s.rml", id + 5 ) );
		return qtrue;
	}

	// A DATAPAD TAB. The id names the page, so adding one is a row in the
	// document and a name in the builder - not a case in this function per
	// screen, which is what the old menu system's scripts were.
	if ( !strncmp( id, "datapad_", 8 ) ) {
		static const char *pages[] = {
			"objectives", "weapons", "inventory", "map", "eps", "research"
		};

		for ( size_t i = 0; i < ARRAY_LEN( pages ); i++ ) {
			if ( !strcmp( id + 8, pages[i] ) ) {
				CL_RmlSetDatapadPage( (int)i );
				return qtrue;
			}
		}
	}

	// Datapad Arsenal / Inventory row click: equip weapon or use inventory item (CAMP-02).
	if ( !strncmp( id, "weapon_", 7 ) || !strncmp( id, "item_", 5 ) ) {
		const bool isWeapon = ( id[0] == 'w' );
		const int idx = atoi( id + ( isWeapon ? 7 : 5 ) );
		if ( idx > 0 && cls.cgameStarted ) {
			datapadState_t dp{};
			dp.version = DATAPAD_VERSION;
			VM_Call( CG_GET_DATAPAD_STATE, (intptr_t)&dp );
			if ( dp.version == DATAPAD_VERSION ) {
				const datapadEntry_t *entries = isWeapon ? dp.weapons : dp.inventory;
				const int count = isWeapon ? dp.weaponCount : dp.inventoryCount;
				for ( int i = 0; i < count; ++i ) {
					if ( entries[i].index == idx && entries[i].key[0] ) {
						rml_menu_depth = 0;
						rml_menu_navigating = qtrue;
						Cvar_Set( "cl_rmlMenu", "" );
						if ( strchr( entries[i].key, ' ' ) != nullptr ) {
							Cbuf_ExecuteText( EXEC_APPEND, va( "use \"%s\"\n", entries[i].key ) );
						} else {
							Cbuf_ExecuteText( EXEC_APPEND, va( "use %s\n", entries[i].key ) );
						}
						break;
					}
				}
			}
		}
		return qtrue;
	}

	// EPS Power Grid interactive allocation & presets (EPS-01).
	if ( !strncmp( id, "eps_minus_", 10 ) || !strncmp( id, "eps_plus_", 9 ) ) {
		const bool isPlus = ( id[4] == 'p' );
		const int ch = atoi( isPlus ? ( id + 9 ) : ( id + 10 ) );
		if ( ch >= 0 && ch < 4 ) {
			Cmd_ExecuteString( va( "eps_alloc delta %d %d", ch, isPlus ? 5 : -5 ) );
			CL_RmlScheduleRebuild( RML_DIRTY_DATAPAD, id );
		}
		return qtrue;
	}
	if ( !strncmp( id, "eps_prof_", 9 ) ) {
		const int prof = atoi( id + 9 );
		if ( prof >= 0 && prof < 4 ) {
			Cmd_ExecuteString( va( "eps_profile %d", prof ) );
			CL_RmlScheduleRebuild( RML_DIRTY_DATAPAD, id );
		}
		return qtrue;
	}

	// Research & Weapon Modules / Officer Perks (PROG-01).
	if ( !strncmp( id, "prog_mod_buy_", 13 ) ) {
		const int idx = atoi( id + 13 );
		if ( idx >= 0 && idx < 8 ) {
			Cmd_ExecuteString( va( "prog_unlock_module %u", (unsigned)( 1u << idx ) ) );
			CL_RmlScheduleRebuild( RML_DIRTY_DATAPAD, id );
		}
		return qtrue;
	}
	if ( !strncmp( id, "prog_mod_eq_", 12 ) ) {
		const int idx = atoi( id + 12 );
		if ( idx >= 0 && idx < 8 ) {
			Cmd_ExecuteString( va( "prog_equip_module %u", (unsigned)( 1u << idx ) ) );
			CL_RmlScheduleRebuild( RML_DIRTY_DATAPAD, id );
		}
		return qtrue;
	}
	if ( !strncmp( id, "prog_perk_buy_", 14 ) ) {
		const int idx = atoi( id + 14 );
		if ( idx >= 0 && idx < 12 ) {
			Cmd_ExecuteString( va( "prog_unlock_perk %u", (unsigned)( 1u << idx ) ) );
			CL_RmlScheduleRebuild( RML_DIRTY_DATAPAD, id );
		}
		return qtrue;
	}

	// Branching NPC Dialogue choice selection (HUB-03).
	if ( !strncmp( id, "dialog_choice_", 14 ) ) {
		const int choice = atoi( id + 14 );
		if ( choice >= 0 && choice < 4 ) {
			Cmd_ExecuteString( va( "dialog_choice %d", choice ) );
			datapadState_t dp{};
			VM_Call( CG_GET_DATAPAD_STATE, (intptr_t)&dp );
			if ( dp.version == DATAPAD_VERSION && dp.dialog.active ) {
				s_dialogNeedsRefresh = true;
			} else {
				rml_menu_depth = 0;
				rml_menu_navigating = qtrue;
				Cvar_Set( "cl_rmlMenu", "" );
			}
		}
		return qtrue;
	}

	// MAP-04: datapad level map toolbar controls (zoom, floor, center).
	if ( !strncmp( id, "lmap_", 5 ) ) {
		CL_RmlMapAction( id + 5 );
		CL_RmlScheduleRebuild( RML_DIRTY_DATAPAD, id );
		return qtrue;
	}

	if ( !strcmp( id, "dv_prev" ) || !strcmp( id, "dv_next" ) ) {
		const int view = Cvar_VariableIntegerValue( "r_debugView" );
		const int step = ( id[3] == 'p' ) ? 22 : 1;

		Cvar_Set( "r_debugView", va( "%i", ( view + step ) % 23 ) );
		return qtrue;
	}

	// INSERT rather than append, for all three of the commands below.
	if ( !strcmp( id, "quit" ) ) {
		const char *ask = CL_RmlDocumentFor( "rml/quit.rml" );

		if ( FS_ReadFile( ask, nullptr ) > 0 ) {
			CL_RmlGoto( "rml/quit.rml" );
		} else {
			Com_Printf( "RmlUi: rml/quit.rml is not there, so Quit does not "
				"ask\n" );
			Cbuf_ExecuteText( EXEC_INSERT, "quit\n" );
		}
		return qtrue;
	}

	if ( !strcmp( id, "quit_now" ) ) {
		Cbuf_ExecuteText( EXEC_INSERT, "quit\n" );
		return qtrue;
	}

	// UI-70 / UI-50: Data-driven New Game action from game.dfscript.
	if ( !strcmp( id, "new_game" ) ) {
		const df3GameDesc_t *desc = DF3_GameDesc();
		if ( desc && desc->loaded && desc->characterCount == 1 ) {
			const df3CharacterDesc_t &ch = desc->characters[0];
			Cvar_Set( "g_char_model", ch.model );
			Cvar_Set( "g_char_skin_head", ch.head[0] ? ch.head : "head_a1" );
			Cvar_Set( "g_char_skin_torso", ch.torso[0] ? ch.torso : "torso_a1" );
			Cvar_Set( "g_char_skin_legs", ch.legs[0] ? ch.legs : "lower_a1" );
			if ( ch.snd[0] ) {
				Cvar_Set( "snd", ch.snd );
			}
		}
		if ( desc && desc->loaded && desc->defaultMap[0] ) {
			const char *mapName = desc->defaultMap;
			char fallback[MAX_QPATH];
			if ( FS_ReadFile( va( "level/%s.dfw", mapName ), nullptr ) <= 0 &&
				 FS_ReadFile( va( "maps/%s.bsp", mapName ), nullptr ) <= 0 ) {
				Com_sprintf( fallback, sizeof( fallback ), "%sb", mapName );
				if ( FS_ReadFile( va( "level/%s.dfw", fallback ), nullptr ) > 0 ) {
					mapName = fallback;
				}
			}
			rml_menu_depth = 0;
			rml_menu_navigating = qtrue;
			Cvar_Set( "cl_rmlMenu", "" );
			// CIN-02: Only play season intro cinematics declared in this game's game.dfscript movies {}.
			const bool hasPrevOn = ( DF3_FindMovieDesc( desc, "cinematics/previously_on" ) != nullptr )
				&& ( FS_ReadFile( "cinematics/previously_on.dfscript", nullptr ) > 0 );
			const bool hasOpenCred = ( DF3_FindMovieDesc( desc, "cinematics/opening_credits" ) != nullptr )
				&& ( FS_ReadFile( "cinematics/opening_credits.dfscript", nullptr ) > 0 );
			if ( hasPrevOn ) {
				Cvar_Set( "nextmap", va( "map %s", mapName ) );
				Cbuf_ExecuteText( EXEC_INSERT, "cinematic previously_on\n" );
			} else if ( hasOpenCred ) {
				Cvar_Set( "nextmap", va( "map %s", mapName ) );
				Cbuf_ExecuteText( EXEC_INSERT, "cinematic opening_credits\n" );
			} else {
				Cbuf_ExecuteText( EXEC_INSERT, va( "map %s\n", mapName ) );
			}
		}
		return qtrue;
	}

	// GEO-02: Seamless ship-hub Turbolift dispatch ("tl_<partIdx>"):
	// warps in-world via stitch_goto_s<N> when already aboard the unified ship hub,
	// or loads "<hubMap>$<spawn>" (falling back to standalone stop map if uncompiled).
	if ( !strncmp( id, "tl_", 3 ) ) {
		const int partIdx = atoi( id + 3 );
		const df3::CampaignConfig *cfg = CL_RmlCampaignConfig();
		if ( cfg && !cfg->turbolift.stops.empty() ) {
			const std::string hubMap = !cfg->turbolift.hubMap.empty() ? cfg->turbolift.hubMap : cfg->hubMap;
			const std::string curMap = DF3_NormalizeEpisodeMapName( Cvar_VariableString( "mapname" ) );
			rml_menu_depth = 0;
			rml_menu_navigating = qtrue;
			Cvar_Set( "cl_rmlMenu", "" );
			if ( curMap == hubMap ) {
				Cbuf_ExecuteText( EXEC_INSERT, va( "script thread stitch_goto_s%d\n", partIdx ) );
			} else if ( !hubMap.empty() && FS_ReadFile( va( "level/%s.dfw", hubMap.c_str() ), nullptr ) > 0 ) {
				std::string spawn = "s" + std::to_string( partIdx ) + "_spawn";
				for ( const auto &stop : cfg->turbolift.stops ) {
					if ( stop.partIndex == partIdx && !stop.spawn.empty() ) {
						spawn = stop.spawn;
						break;
					}
				}
				Cbuf_ExecuteText( EXEC_INSERT, va( "map %s$%s\n", hubMap.c_str(), spawn.c_str() ) );
			} else {
				for ( const auto &stop : cfg->turbolift.stops ) {
					if ( stop.partIndex == partIdx && !stop.mapName.empty() ) {
						Cbuf_ExecuteText( EXEC_INSERT, va( "map %s\n", stop.mapName.c_str() ) );
						break;
					}
				}
			}
		}
		return qtrue;
	}

	// A MAP NAMED BY THE DOCUMENT, which is how a campaign starts.
	if ( !strncmp( id, "map_", 4 ) ) {
		const char *mapName = id + 4;
		char fallback[MAX_QPATH];
		if ( FS_ReadFile( va( "level/%s.dfw", mapName ), nullptr ) <= 0 &&
			 FS_ReadFile( va( "maps/%s.bsp", mapName ), nullptr ) <= 0 ) {
			Com_sprintf( fallback, sizeof( fallback ), "%sb", mapName );
			if ( FS_ReadFile( va( "level/%s.dfw", fallback ), nullptr ) > 0 ) {
				mapName = fallback;
			}
		}

		rml_menu_depth = 0;
		rml_menu_navigating = qtrue;
		Cvar_Set( "cl_rmlMenu", "" );

		Cbuf_ExecuteText( EXEC_INSERT, va( "map %s\n", mapName ) );
		return qtrue;
	}

	if ( !strcmp( id, "disconnect" ) ) {
		// Out of the map and back to the first screen. The menu goes first for
		// the same reason it does on a load: what is behind it is about to be
		// torn down.
		rml_menu_depth = 0;
		rml_menu_navigating = qtrue;
		Cvar_Set( "cl_rmlMenu", "" );

		Cbuf_ExecuteText( EXEC_INSERT, "disconnect\n" );
		return qtrue;
	}

	if ( !strncmp( id, "save_", 5 ) ) {
		char name[MAX_QPATH];

		if ( !strcmp( id + 5, "new" ) ) {
			// The first free numbered slot. Numbered rather than named because
			// naming needs somewhere to type, and a screen that cannot save at
			// all until text entry exists is worse than one that saves into a
			// slot with a date on it - the engine writes the date itself when
			// the description is empty.
			int slot;

			for ( slot = 1; slot < 100; slot++ ) {
				Com_sprintf( name, sizeof( name ), "df3%02i", slot );

				if ( !FS_FileExists( va( "saves/%s.sav", name ) ) ) {
					break;
				}
			}

			if ( slot >= 100 ) {
				Com_Printf( "RmlUi: ninety-nine save slots are in use\n" );
				return qtrue;
			}
		} else {
			Q_strncpyz( name, id + 5, sizeof( name ) );
		}

		rml_menu_depth = 0;
		rml_menu_navigating = qtrue;
		Cvar_Set( "cl_rmlMenu", "" );

		Com_Printf( "RmlUi: saving to %s\n", name );
		Cbuf_ExecuteText( EXEC_INSERT, va( "save %s\n", name ) );
		return qtrue;
	}

	if ( !strncmp( id, "load_", 5 ) ) {
		// The screen goes away first. Loading tears the world down and builds
		// it again, and a menu still standing over that is a menu drawing with
		// handles from the world that just went.
		rml_menu_depth = 0;
		rml_menu_navigating = qtrue;
		Cvar_Set( "cl_rmlMenu", "" );

		Cbuf_ExecuteText( EXEC_INSERT, va( "load %s\n", id + 5 ) );
		return qtrue;
	}

	if ( !strncmp( id, "tab_", 4 ) ) {
		const int tab = atoi( id + 4 );

		if ( tab >= 0 && tab < UI_GroupCount( UI_SET_DEBUG ) ) {
			rml_console_tab = tab;
			rml_console_tabDirty = qtrue;
		}
		return qtrue;
	}

	// A BINDING ROW, which does not change anything when it is activated: it
	// starts waiting, and the next key press is the answer.
	if ( !strncmp( id, "bind_", 5 ) ) {
		const int row = atoi( id + 5 );

		if ( row >= 0 && row < UI_BindCount() ) {
			rml_bindWait = row;
			CL_RmlScheduleRebuild( RML_DIRTY_BINDS, id );

			Com_Printf( "bind: waiting for a key for %s\n",
				UI_BindAt( row )->command );
		}

		return qtrue;
	}

	// A ROW, AN ARROW, OR A SWITCH, and the three are one lookup.
	//
	// "opt_<cvar>" is the row, "less_<cvar>" and "more_<cvar>" are its arrows,
	// "sw_<cvar>" is a toggle's switch. What each does depends on what kind of
	// control the setting has, which is derived rather than declared.
	{
		const char	*cvar = nullptr;
		int			direction = 0;

		if ( !strncmp( id, "sel_", 4 ) ) {
			// Native <select> handles its own dropdown and dispatches "change".
			return qtrue;
		} else if ( !strncmp( id, "opt_", 4 ) ) {
			cvar = id + 4;
		} else if ( !strncmp( id, "sw_", 3 ) ) {
			cvar = id + 3;
		} else if ( !strncmp( id, "less_", 5 ) ) {
			cvar = id + 5;
			direction = -1;
		} else if ( !strncmp( id, "more_", 5 ) ) {
			cvar = id + 5;
			direction = 1;
		}

		if ( cvar ) {
			const uiOption_t *opt = CL_RmlOptionFor( cvar );

			if ( opt ) {
				// A LOCKED ROW IS ANSWERED AND NOT IGNORED. Cvar_Set would
				// refuse a cheat cvar silently and the switch would flip back
				// on its own, which reads as a broken menu rather than as a
				// closed door - so the door is named.
				if ( UI_OptionLocked( opt ) ) {
					Com_Printf( S_COLOR_YELLOW "%s needs cheats: type "
						"devMode 1\n", opt->cvar );	// the switch's real name
					return qtrue;
				}

				if ( direction != 0 ) {
					UI_OptionStep( opt, direction );
					return qtrue;
				}

				// The row itself, or a switch. A TOGGLE FLIPS - with two values
				// there is no extent for a wrap to hide, and a switch that
				// stopped at "off" could never be turned back on by clicking
				// it. Everything else steps FORWARD AND STOPS, which is the
				// same rule its right-hand arrow follows: a row at its last
				// value does nothing, and the dead arrow beside it says why.
				if ( UI_OptionControl( opt ) == UI_CONTROL_TOGGLE ) {
					UI_OptionCycle( opt );
				} else {
					UI_OptionStep( opt, 1 );
				}
				return qtrue;
			}
		}
	}

	return qfalse;
}

// The rows, from the table, into whichever element the document set aside.
//
// Two shapes, and the difference is one argument. The panel is a dozen lines
// read at a glance and headings would make it longer without making it
// clearer; the screen is read one setting at a time and the headings are what
// stop it being a wall. Neither is the table's business, which is why the table
// carries the group name and says nothing about whether it is shown.
void CL_RmlBuildOptions( Rml::ElementDocument *doc, const char *hostId,
	uiOptionSet_t set, qboolean withGroups, int onlyGroup )
{
	Rml::Element *host = doc->GetElementById( hostId );

	if ( !host ) {
		return;
	}

	Rml::String	html;
	const char	*group = nullptr;

	for ( int i = 0; i < UI_OptionCount( set ); i++ ) {
		const uiOption_t *opt = UI_OptionAt( set, i );

		// One tab's worth, when a tab has been asked for. -1 is every row,
		// which is what the settings screen wants and what the panel wanted
		// before it had tabs.
		if ( onlyGroup >= 0 && UI_GroupOf( set, opt ) != onlyGroup ) {
			continue;
		}

		// LOCKED SAYS WHY IT CANNOT MOVE. Most of the debug list is CVAR_CHEAT
		// and Cvar_Set refuses those while sv_cheats is nought, so without the
		// class the panel would be a column of switches that flip back the
		// instant they are pressed. A style sheet can grey it; the click
		// listener refuses it; and the footnote says what to type.
		const Rml::String lock = UI_OptionLocked( opt ) ? " locked" : "";

		if ( withGroups && opt->group &&
				( !group || strcmp( group, opt->group ) != 0 ) ) {
			group = opt->group;
			html += Rml::String( "<div class=\"group\">" ) +
				CL_RmlEsc( UI_GroupLabel( group ) ) + "</div>";
		}

		// WHICH CONTROL, from the values rather than from a column. See the
		// note in cl_options.h: a setting that gains a third value becomes a
		// stepper without anybody remembering to say so.
		const uiControl_t control = UI_OptionControl( opt );
		const Rml::String name = Rml::String( "<span class=\"name\">" ) +
			CL_RmlEsc( UI_OptionLabel( opt ) ) + ( opt->latched ? "*" : "" ) + "</span>";

		if ( control == UI_CONTROL_RANGE ) {
			// The debug view is a range of twenty-three, so it gets a pair of
			// steppers and no list.
			// Given an id like the others, so the keyboard can land on it.
			// Enter does nothing here - there is no list to advance - and a
			// row the keyboard skips silently is worse than a row it reaches
			// and leaves alone: the first reads as a broken keyboard.
			html += Rml::String( "<div class=\"opt range" ) + lock + "\" id=\"opt_" + opt->cvar +
				"\">" + name + "<span class=\"step\" id=\"dv_prev\">&lt;</span>"
				"<span class=\"value\" id=\"val_" + opt->cvar + "\"> 0 </span>"
				"<span class=\"step\" id=\"dv_next\">&gt;</span></div>";
			continue;
		}

		if ( control == UI_CONTROL_TOGGLE ) {
			// A SWITCH, not the word "on". The state is readable without
			// reading, which is the whole argument for the shape - and the
			// value's name is still there beside it, because a switch alone
			// says on and off and some settings mean something else by them.
			//
			// The knob is a child of the track and moves by a class, so what
			// "on" looks like is style rather than markup.
			html += Rml::String( "<div class=\"opt toggle" ) + lock + "\" id=\"opt_" + opt->cvar +
				"\">" + name +
				"<span class=\"track\" id=\"sw_" + opt->cvar + "\">"
				"<span class=\"knob\"></span></span>"
				"<span class=\"value\" id=\"val_" + opt->cvar + "\">?</span></div>";
			continue;
		}

		if ( control == UI_CONTROL_LIST ) {
			const int count = UI_OptionValueCount( opt );
			const int cur = UI_OptionValueIndex( opt );

			html += Rml::String( "<div class=\"opt list" ) + lock + "\" id=\"opt_" + opt->cvar +
				"\">" + name + "<select class=\"list\" id=\"sel_" + opt->cvar + "\">";
			for ( int j = 0; j < count; j++ ) {
				char word[64];
				if ( !UI_OptionValueAt( opt, j, word, sizeof( word ) ) ) {
					continue;
				}
				const char *lbl = UI_OptionValueLabelAt( opt, j );
				html += Rml::String( "<option value=\"" ) + CL_RmlEsc( word ) + "\"" +
					( j == cur ? " selected" : "" ) + ">" + CL_RmlEsc( lbl ) + "</option>";
			}
			html += "</select></div>";
			continue;
		}

		// A STEPPER, and both arrows carry the cvar so a click knows which row
		// and which direction without the listener walking the tree.
		html += Rml::String( "<div class=\"opt stepper" ) + lock + "\" id=\"opt_" + opt->cvar + "\">" +
			name +
			"<span class=\"step\" id=\"less_" + opt->cvar + "\">&lt;</span>"
			"<span class=\"value\" id=\"val_" + opt->cvar + "\">?</span>"
			"<span class=\"step\" id=\"more_" + opt->cvar + "\">&gt;</span></div>";
	}

	host->SetInnerRML( html );
}

// The values, every frame.
//
// Rebuilt rather than bound. RmlUi has a data binding system and a dozen
// numbers do not need it; what they do need is to be right, and a binding that
// silently stops updating looks exactly like a value that stopped changing.
void CL_RmlUpdateOptions( Rml::ElementDocument *doc, uiOptionSet_t set,
	qboolean named )
{
	for ( int i = 0; i < UI_OptionCount( set ); i++ ) {
		const uiOption_t	*opt = UI_OptionAt( set, i );
		const char			*id = va( "val_%s", opt->cvar );
		const uiControl_t	control = UI_OptionControl( opt );

		if ( control == UI_CONTROL_RANGE ) {
			CL_RmlSetText( doc, id,
				va( " %s ", Cvar_VariableString( opt->cvar ) ) );
			continue;
		}

		if ( control == UI_CONTROL_LIST ) {
			Rml::Element *el = doc->GetElementById( va( "sel_%s", opt->cvar ) );
			auto *sel = dynamic_cast<Rml::ElementFormControlSelect *>( el );
			if ( sel ) {
				const int index = UI_OptionValueIndex( opt );
				if ( index >= 0 && sel->GetSelection() != index ) {
					sel->SetSelection( index );
				}
			}
			continue;
		}

		CL_RmlSetText( doc, id, named
			? UI_OptionValueLabel( opt )
			: Cvar_VariableString( opt->cvar ) );

		// THE SHAPE OF THE CONTROL FOLLOWS THE VALUE, and it is set here rather
		// than when the row is built because the value moves and the row does
		// not get rebuilt: a switch drawn once at "off" would stay off-looking
		// for as long as the screen is up.
		if ( control == UI_CONTROL_TOGGLE ) {
			Rml::Element *track = doc->GetElementById( va( "sw_%s", opt->cvar ) );

			if ( track ) {
				track->SetClass( "on", Cvar_VariableIntegerValue( opt->cvar ) != 0 );
			}
			continue;
		}

		// AND A DEAD ARROW WHERE THE LIST STOPS. This is the visible half of
		// clamping: without it a stepper at its last value looks like a control
		// that has stopped responding, which is precisely the complaint a
		// wrapping control produces from the other direction.
		{
			const int index = UI_OptionValueIndex( opt );
			const int count = UI_OptionValueCount( opt );

			Rml::Element *less = doc->GetElementById( va( "less_%s", opt->cvar ) );
			Rml::Element *more = doc->GetElementById( va( "more_%s", opt->cvar ) );

			if ( less ) {
				less->SetClass( "dead", index == 0 );
			}
			if ( more ) {
				more->SetClass( "dead", count > 0 && index == count - 1 );
			}
		}
	}

	Rml::Element *apply = doc->GetElementById( "apply" );
	if ( apply ) {
		apply->SetClass( "dead", !UI_OptionNeedsRestart() );
	}
}


// CL_RmlConnect
qboolean CL_RmlConnect( void )
{
	if ( !CL_RmlEnsureContext() ) {
		return qfalse;
	}

	if ( !rml_connect ) {
		if ( rml_connect_tried ) {
			return qfalse;
		}

		rml_connect_tried = qtrue;
		rml_connect = rml_context->LoadDocument(
			CL_RmlDocumentFor( "rml/connect.rml" ) );

		if ( !rml_connect ) {
			Com_Printf( S_COLOR_YELLOW "RmlUi: rml/connect.rml did not load, so "
				"the connection screen is drawn the old way\n" );
			return qfalse;
		}
		CL_RmlLocaliseTree( rml_connect );

		rml_connect->Show();
		Com_Printf( "RmlUi: showing rml/connect.rml\n" );
	}

	CL_RmlSetText( rml_connect, "connect_progress", CL_ConnectProgress() );
	CL_RmlSetText( rml_connect, "connect_message", CL_ConnectMessage() );

	re.Set2DSpace( 1, 0.0f );
	rml_context->Update();
	rml_context->Render();
	re.Set2DSpace( 0, 0.0f );

	return qtrue;
}

/*
=================
CL_RmlConnectDone

The screen goes when the connection does.
=================
*/
void CL_RmlConnectDone( void )
{
	if ( rml_connect ) {
		rml_connect->Close();
		rml_connect = nullptr;
	}

	rml_connect_tried = qfalse;
}

// UI-101: Client RmlUi level loading screen (replaces cg_info.cpp).
qboolean CL_RmlLoading( void )
{
	if ( !CL_RmlEnsureContext() ) {
		return qfalse;
	}

	if ( !rml_loading ) {
		if ( rml_loading_tried ) {
			return qfalse;
		}

		rml_loading_tried = qtrue;
		rml_loading = rml_context->LoadDocument(
			CL_RmlDocumentFor( "rml/loading.rml" ) );

		if ( !rml_loading ) {
			Com_Printf( S_COLOR_YELLOW "RmlUi: rml/loading.rml did not load\n" );
			return qfalse;
		}
		CL_RmlLocaliseTree( rml_loading );
		rml_loading->Show();
		Com_Printf( "RmlUi: showing rml/loading.rml\n" );
	}

	const std::string &msg = cl_levelState.Get( df3StateSlot::Message, 0 );
	const char *mapTitle = !msg.empty() ? msg.c_str() : "";
	const char *rawMap = Cvar_VariableString( "mapname" );
	if ( !mapTitle[0] ) {
		const std::string &info = cl_levelState.Get( df3StateSlot::ServerInfo, 0 );
		mapTitle = !info.empty() ? Info_ValueForKey( info.c_str(), "mapname" ) : "";
	}
	if ( !mapTitle[0] && rawMap && rawMap[0] ) {
		mapTitle = rawMap;
	}
	const df3::CampaignConfig *cfg = CL_RmlCampaignConfig();
	const df3::CampaignEpisode *ep = DF3_FindEpisodeForMap( cfg, rawMap && rawMap[0] ? rawMap : mapTitle );
	std::string displayMap;
	if ( ep ) {
		displayMap = ep->cardLabel + "  //  " + ep->title;
		CL_RmlSetText( rml_loading, "load_sub", ep->subtitle.c_str() );
	} else if ( mapTitle[0] ) {
		displayMap = mapTitle;
		CL_RmlSetText( rml_loading, "load_sub", "STARFLEET HAZARD TEAM DEPLOYMENT" );
	} else {
		displayMap = "INITIALIZING MISSION";
		CL_RmlSetText( rml_loading, "load_sub", "LCARS TACTICAL BUFFER ACTIVE" );
	}
	CL_RmlSetText( rml_loading, "load_map", displayMap.c_str() );

	int stage = Cvar_VariableIntegerValue( "cl_loadStage" );
	if ( stage < 0 ) stage = 0;
	if ( stage > 9 ) stage = 9;
	const int pct = ( stage > 0 ) ? ( ( stage * 100 ) / 9 ) : 35;
	if ( Rml::Element *fill = rml_loading->GetElementById( "load_fill" ) ) {
		fill->SetProperty( "width", va( "%i%%", pct ) );
	}

	const char *status = Cvar_VariableString( "cl_loadText" );
	if ( !status || !status[0] ) {
		status = "SYNCHRONIZING LEVEL GEOMETRY, SHADERS & LCARS TELEMETRY...";
	}
	CL_RmlSetText( rml_loading, "load_status", status );

	re.Set2DSpace( 1, 0.0f );
	rml_context->Update();
	rml_context->Render();
	re.Set2DSpace( 0, 0.0f );

	return qtrue;
}

void CL_RmlLoadingDone( void )
{
	if ( rml_loading ) {
		rml_loading->Close();
		rml_loading = nullptr;
	}

	rml_loading_tried = qfalse;
}

// CL_RmlBuildBinds
/*
=================
CL_RmlBuildFailure

Why the mission failed, in the player's own language.

The reason is a string-package KEY and it arrives in a cvar: the game module
picks one of sixteen - the player died, Jan died, too many allies died - and
writes "@SP_INGAME_MISSIONFAILED_JAN" into ui_missionfailed_text. Which is an
odd channel for it and the right one to keep: the cvar is what the old screen
read, so a game module that has not been rebuilt still says why.
=================
*/

// CL_RmlBuildError
static void CL_RmlBuildError( Rml::ElementDocument *doc )
{
	Rml::Element *host = doc->GetElementById( "error" );

	if ( !host ) {
		return;
	}

	const char *message = Cvar_VariableString( "com_errorMessage" );

	if ( !message[0] ) {
		return;
	}

	host->SetInnerRML( CL_RmlEsc( message ) );

	// PRINTED BEFORE THE CVAR IS CLEARED, and that order is the whole of a
	// use-after-free this had until the sanitizer said so.
	Com_Printf( "RmlUi: the menu is showing an error: %s\n", message );

	Cvar_Set( "com_errorMessage", "" );
}

static void CL_RmlBuildFailure( Rml::ElementDocument *doc )
{
	Rml::Element *host = doc->GetElementById( "reason" );

	if ( !host ) {
		return;
	}

	const char *key = Cvar_VariableString( "ui_missionfailed_text" );

	// Nothing said is not nothing shown. A screen that came up over a dead
	// player and explained nothing is worse than one that says the least it
	// knows, which is that the mission failed.
	if ( !key[0] ) {
		key = "@SP_INGAME_MISSIONFAILED_UNKNOWN";
	}

	// @KEY names a StripEd string; plain text from HazardServer missionFailedReason renders directly.
	const char *resolved = nullptr;
	if ( key[0] == '@' ) {
		resolved = CL_RmlText( key + 1 );
	} else {
		const char *loc = SE_GetString( key );
		resolved = ( loc && loc[0] ) ? loc : key;
	}
	host->SetInnerRML( CL_RmlEsc( resolved ) );
}

static void CL_RmlBuildBinds( Rml::ElementDocument *doc )
{
	Rml::Element *host = doc->GetElementById( "binds" );

	if ( !host ) {
		return;
	}

	Rml::String	html;
	const char	*group = nullptr;

	for ( int i = 0; i < UI_BindCount(); i++ ) {
		const uiBind_t *bind = UI_BindAt( i );

		if ( bind->group && ( !group || strcmp( group, bind->group ) != 0 ) ) {
			group = bind->group;
			html += Rml::String( "<div class=\"group\">" ) +
				CL_RmlEsc( UI_GroupLabel( group ) ) + "</div>";
		}

		char keys[128];

		UI_BindKeys( bind, keys, sizeof( keys ) );

		// AN EMPTY BINDING IS SAID, not left blank. A row with nothing after it
		// reads as a row that failed to draw, and this screen is mostly rows
		// with nothing after them on a fresh install.
		html += Rml::String( "<div class=\"opt\" id=\"bind_" ) + va( "%i", i ) + "\">"
			"<span class=\"name\">" + CL_RmlEsc( UI_BindLabel( bind ) ) + "</span>"
			"<span class=\"value\" id=\"key_" + va( "%i", i ) + "\">" +
			( keys[0] ? CL_RmlEsc( keys ) : Rml::String( "-" ) ) + "</span></div>";
	}

	host->SetInnerRML( html );
}

/*
=================
CL_RmlBindWaiting

The row that is waiting, marked so the screen can say so.

Set here rather than written into the row when it is built, because the row is
not rebuilt when the waiting starts - and rebuilding it would take the focus off
the row a person just pressed Enter on.
=================
*/
static void CL_RmlBindWaiting( Rml::ElementDocument *doc, int row, qboolean waiting )
{
	if ( !doc || row < 0 ) {
		return;
	}

	Rml::Element *value = doc->GetElementById( va( "key_%i", row ) );

	if ( !value ) {
		return;
	}

	if ( waiting ) {
		value->SetInnerRML( "press a key" );
		value->SetClass( "waiting", true );
		return;
	}

	const uiBind_t	*bind = UI_BindAt( row );
	char			keys[128];

	UI_BindKeys( bind, keys, sizeof( keys ) );

	value->SetInnerRML( keys[0] ? CL_RmlEsc( keys ) : Rml::String( "-" ) );
	value->SetClass( "waiting", false );
}

// CL_RmlBindKey
qboolean CL_RmlBindKey( int key )
{
	const int row = rml_bindWait;

	if ( row < 0 ) {
		return qfalse;
	}

	rml_bindWait = -1;

	const uiBind_t *bind = UI_BindAt( row );

	if ( bind ) {
		if ( key == A_BACKSPACE || key == A_DELETE ) {
			UI_BindClear( bind );
		} else if ( key != A_ESCAPE ) {
			UI_BindSet( bind, key );
		} else {
			Com_Printf( "bind: cancelled\n" );
		}
	}

	// The whole screen, because taking a key from one command changes the row
	// that used to have it as well as the row that now does. Preserve focus
	// across CL_RmlCollectRows (which resets rml_menu_row to -1) (UI-98).
	if ( rml_menu ) {
		const int prevRow = rml_menu_row;
		CL_RmlBuildBinds( rml_menu );
		CL_RmlCollectRows( rml_menu );
		CL_RmlFocusById( va( "bind_%i", row ) );
		if ( rml_menu_row < 0 && prevRow >= 0 ) {
			CL_RmlFocusRow( prevRow );
		}
	}

	return qtrue;
}

static void CL_RmlBuildGames( Rml::ElementDocument *doc )
{
	Rml::Element *host = doc->GetElementById( "games" );
	if ( !host ) {
		return;
	}

	df3DiscoveredGame_t games[16];
	const int count = Com_ListDiscoveredGames( games, 16 );
	Rml::String html;

	if ( count <= 0 ) {
		html = Rml::String( "<div id=\"nogames\">" ) +
			CL_RmlEsc( CL_RmlText( "ENGINE_UI_NO_GAMES" ) ) + "</div>";
	} else {
		for ( int i = 0; i < count; i++ ) {
			const bool active = Com_GameChosen() && Q_stricmp( Com_GameId(), games[i].id ) == 0;
			html += Rml::String( "<div class=\"opt" ) + ( active ? " active" : "" ) +
				"\" id=\"game_" + CL_RmlEsc( games[i].id ) + "\">" +
				CL_RmlEsc( games[i].title ) + "</div>";
		}
	}

	host->SetInnerRML( html );

	if ( !Com_GameChosen() ) {
		Rml::Element *back = doc->GetElementById( "back" );
		if ( back && back->GetParentNode() ) {
			back->GetParentNode()->RemoveChild( back );
		}
	}

	Com_Printf( "games: %i game(s) listed\n", count );
}

static void CL_RmlBuildEpisodes( Rml::ElementDocument *doc )
{
	Rml::Element *host = doc->GetElementById( "episodes" );
	if ( !host ) {
		return;
	}

	const df3::CampaignConfig *cfg = CL_RmlCampaignConfig();
	if ( !cfg || cfg->episodes.empty() ) {
		host->SetInnerRML( "<div id=\"nogames\">No episode catalog for this campaign.</div>" );
		return;
	}

	CL_RmlSetText( doc, "title", cfg->heading.c_str() );
	Rml::String html;
	for ( const df3::CampaignEpisode &ep : cfg->episodes ) {
		html += Rml::String( "<div class=\"opt ep-row" ) + ( ep.isHub ? " hub" : "" ) +
			"\" id=\"map_" + CL_RmlEsc( ep.startMap.c_str() ) + "\">"
			"<span class=\"ep-code\">" + CL_RmlEsc( ep.code.c_str() ) + "</span>"
			"<span class=\"ep-title\">" + CL_RmlEsc( ep.title.c_str() ) + "</span>"
			"<span class=\"ep-sub\">" + CL_RmlEsc( ep.subtitle.c_str() ) + "</span>"
			"</div>";
	}
	host->SetInnerRML( html );
}

static void CL_RmlBuildTurbolift( Rml::ElementDocument *doc )
{
	Rml::Element *host = doc->GetElementById( "turbolift_list" );
	if ( !host ) {
		return;
	}

	const df3::CampaignConfig *cfg = CL_RmlCampaignConfig();
	if ( !cfg || cfg->turbolift.stops.empty() ) {
		host->SetInnerRML( "<div id=\"nogames\">No ship turbolift directory for this campaign.</div>" );
		return;
	}

	CL_RmlSetText( doc, "title", cfg->turbolift.heading.c_str() );
	const std::string curMap = DF3_NormalizeEpisodeMapName( Cvar_VariableString( "mapname" ) );
	Rml::String html;

	// Campaign episode dispatch when configured via hub_cvar.
	if ( !cfg->hubCvar.empty() ) {
		const int epIdx = Cvar_VariableIntegerValue( cfg->hubCvar.c_str() );
		if ( const df3::CampaignEpisode *nextEp = DF3_NextCampaignEpisode( cfg, epIdx > 0 ? epIdx : 1 ) ) {
			html += "<div class=\"tl-section\">MISSION DISPATCH</div>";
			html += Rml::String( "<div class=\"opt tl-row mission\" id=\"map_" ) +
				CL_RmlEsc( nextEp->startMap.c_str() ) + "\">"
				"<span class=\"tl-badge\">" + CL_RmlEsc( nextEp->code.c_str() ) + "</span>"
				"<span class=\"tl-label\">LAUNCH: " + CL_RmlEsc( nextEp->title.c_str() ) + "</span>"
				"</div>";
		}
	}

	html += "<div class=\"tl-section\">SHIP DECKS</div>";
	for ( const df3::CampaignTurboliftStop &s : cfg->turbolift.stops ) {
		if ( s.isHolodeck ) continue;
		const bool isCur = ( curMap == s.mapName );
		html += Rml::String( "<div class=\"opt tl-row" ) + ( isCur ? " current" : "" ) +
			"\" id=\"tl_" + std::to_string( s.partIndex ) + "\">"
			"<span class=\"tl-badge\">" + CL_RmlEsc( s.badge.c_str() ) + "</span>"
			"<span class=\"tl-label\">" + CL_RmlEsc( s.label.c_str() ) + "</span>"
			"</div>";
	}

	html += "<div class=\"tl-section\">HOLODECK SIMULATIONS</div>";
	for ( const df3::CampaignTurboliftStop &s : cfg->turbolift.stops ) {
		if ( !s.isHolodeck ) continue;
		const bool isCur = ( curMap == s.mapName );
		html += Rml::String( "<div class=\"opt tl-row holo" ) + ( isCur ? " current" : "" ) +
			"\" id=\"tl_" + std::to_string( s.partIndex ) + "\">"
			"<span class=\"tl-badge\">" + CL_RmlEsc( s.badge.c_str() ) + "</span>"
			"<span class=\"tl-label\">" + CL_RmlEsc( s.label.c_str() ) + "</span>"
			"</div>";
	}

	host->SetInnerRML( html );
}

// CL_RmlBuildSaves
static void CL_RmlBuildSaves( Rml::ElementDocument *doc )
{
	Rml::Element *host = doc->GetElementById( "saves" );

	if ( !host ) {
		return;
	}

	// What a row on THIS screen means, from the document. The same list of
	// files is a list of games to load on one screen and a list of slots to
	// write over on another, and the difference is one word in the markup
	// rather than a second copy of this function.
	const Rml::String action = host->GetAttribute<Rml::String>( "action", "load" );

	char	list[8192];
	char	comment[iSG_COMMENT_SIZE];
	char	mapName[iSG_MAPCMD_SIZE];

	const int count = FS_GetFileList( "saves", ".sav", list, sizeof( list ) );

	const char *name = list;

	Rml::String	html;
	int			shown = 0;

	for ( int i = 0; i < count; i++ ) {
		const int len = (int)strlen( name );
		char base[MAX_QPATH];

		if ( df3::rml_strip_ext_fits( name, 4, base, sizeof( base ) ) ) {
			if ( Q_stricmp( base, "current" ) != 0 &&
					SG_GetSaveGameComment( base, comment, mapName ) != 0 ) {
				html += Rml::String( "<div class=\"opt\" id=\"" ) +
					CL_RmlEsc( action.c_str() ) + "_" + CL_RmlEsc( base ) + "\">"
					"<span class=\"name\">" + CL_RmlEsc( comment ) + "</span>"
					"<span class=\"value\">" + CL_RmlEsc( mapName ) + "</span></div>";
				shown++;
			}
		}

		name += len + 1;
	}

	if ( !shown ) {
		// Said outright, because an empty list and a list that failed to build
		// look exactly alike on screen.
		html = "<div id=\"nosaves\">no saved games</div>";
	}

	host->SetInnerRML( html );
}

// CL_RmlBuildDatapad
static int	rml_datapadPage;

static void CL_RmlBuildDatapad( Rml::ElementDocument *doc );

/*
=================
CL_RmlSetDatapadPage

A tab, which rebuilds the list and nothing else.

The document is NOT reloaded. Reloading it is the obvious way to change what a
screen shows and it throws away the focus, the scroll position and the pointer's
idea of what it is over - which on a screen whose whole purpose is reading a long
list of objectives is the wrong four things to lose.
=================
*/
static void CL_RmlSetDatapadPage( int page )
{
	if ( page == rml_datapadPage ) {
		return;
	}

	rml_datapadPage = page;

	if ( rml_menu ) {
		CL_RmlScheduleRebuild( RML_DIRTY_DATAPAD );
	}
}


static void CL_RmlEntryLabel( const char *key, const char *locPrefix, char *out, size_t outSize )
{
	if ( !out || outSize == 0 ) {
		return;
	}
	out[0] = '\0';
	if ( !key || !key[0] ) {
		return;
	}
	const char *txt = SE_GetString( key );
	if ( ( !txt || !txt[0] ) && locPrefix && locPrefix[0] ) {
		txt = SE_GetString( va( "%s%s", locPrefix, key ) );
	}
	if ( txt && txt[0] ) {
		Q_strncpyz( out, txt, (int)outSize );
		return;
	}
	size_t dst = 0;
	for ( size_t i = 0; key[i] && dst + 1 < outSize; ++i ) {
		const char c = key[i];
		if ( i > 0 && ( c >= 'A' && c <= 'Z' ) && ( key[i - 1] >= 'a' && key[i - 1] <= 'z' )
			&& dst + 2 < outSize )
		{
			out[dst++] = ' ';
		}
		out[dst++] = c;
	}
	out[dst] = '\0';
}

static Rml::String CL_RmlEntryRows( const char *prefix, const datapadEntry_t *entries,
	int count, qboolean showLevel )
{
	Rml::String html;
	const bool isWeapon = ( prefix && !strcmp( prefix, "weapon" ) );
	const bool isItem = ( prefix && !strcmp( prefix, "item" ) );
	const char *locPrefix = isWeapon ? "Weapon-" : ( isItem ? "Item-" : nullptr );

	for ( int i = 0; i < count; i++ ) {
		const datapadEntry_t *e = &entries[i];
		const bool isActiveWeapon = isWeapon && ( e->level != 0 );

		html += Rml::String( "<div class=\"opt" ) + ( e->enabled ? "" : " disabled" ) +
			( isActiveWeapon ? " done" : "" ) +
			"\" id=\"" + prefix + "_" + va( "%i", e->index ) + "\">";

		if ( e->icon[0] ) {
			html += Rml::String( "<div class=\"icon\" style=\"decorator: image(" ) +
				CL_RmlEsc( e->icon ) + ");\"></div>";
		}

		char labelBuf[128];
		CL_RmlEntryLabel( e->key, locPrefix, labelBuf, sizeof( labelBuf ) );
		html += Rml::String( "<span class=\"name\">" ) + CL_RmlEsc( labelBuf ) + "</span>";

		if ( showLevel ) {
			html += Rml::String( "<span class=\"value\">" ) + va( "%i", e->level ) + "</span>";
		} else if ( e->ammo >= 0 ) {
			html += Rml::String( "<span class=\"value\">" ) + va( "%i", e->ammo ) + "</span>";
		} else if ( !isWeapon && e->level > 1 ) {
			html += Rml::String( "<span class=\"value\">x" ) + va( "%i", e->level ) + "</span>";
		}
		if ( isActiveWeapon ) {
			html += "<span class=\"padd-badge\"> ACTIVE</span>";
		}

		html += "</div>";
	}

	return html;
}

static void CL_RmlBuildDatapad( Rml::ElementDocument *doc )
{
	Rml::Element *host = doc->GetElementById( "datapad" );

	if ( !host ) {
		return;
	}

	// One call, and it is the whole of what the client game has to say. See
	// src/engine/api/datapad.h. The five drawing entry points it replaces are still
	// exported by the game module and nothing calls them any more; their
	// ordinals are held rather than removed, for the same reason cg_public.h's
	// retired traps are.
	static datapadState_t state;

	memset( &state, 0, sizeof( state ) );
	VM_Call( CG_GET_DATAPAD_STATE, (intptr_t)&state );

	if ( state.version != DATAPAD_VERSION ) {
		// Said rather than drawn empty. A mod built against an older contract
		// is a real thing to run into, and a blank datapad would look like a
		// player who owns nothing.
		host->SetInnerRML( Rml::String( "<div id=\"nodatapad\">this game module "
			"answers datapad version " ) + va( "%i", state.version ) +
			", and this engine asks for " + va( "%i", DATAPAD_VERSION ) + "</div>" );
		return;
	}

	const Rml::String page = host->GetAttribute<Rml::String>( "page",
		( rml_datapadPage == 1 ) ? "weapons" :
		( rml_datapadPage == 2 ) ? "inventory" :
		( rml_datapadPage == 3 ) ? "map" :
		( rml_datapadPage == 4 ) ? "eps" :
		( rml_datapadPage == 5 ) ? "research" : "objectives" );

	Rml::String html;

	if ( page == "weapons" ) {
		html = CL_RmlEntryRows( "weapon", state.weapons, state.weaponCount, qfalse );
	} else if ( page == "inventory" ) {
		html = CL_RmlEntryRows( "item", state.inventory, state.inventoryCount, qfalse );
	} else if ( page == "map" ) {
		char mapStatus[96];
		CL_RmlMapStatusText( mapStatus, sizeof( mapStatus ) );
		html = Rml::String(
			"<div id=\"map_controls\">"
			"<span class=\"map-btn\" id=\"lmap_zoom_in\">+</span>"
			"<span class=\"map-btn\" id=\"lmap_zoom_out\">-</span>"
			"<span class=\"map-btn\" id=\"lmap_floor_down\">FL-</span>"
			"<span class=\"map-btn\" id=\"lmap_floor_up\">FL+</span>"
			"<span class=\"map-btn\" id=\"lmap_center\">" ) +
			CL_RmlEsc( CL_RmlText( "ENGINE_UI_MAP_CENTER" ) ) +
			"</span><span id=\"map_meta\">" + CL_RmlEsc( mapStatus ) +
			"</span></div>"
			"<levelmap id=\"datapad_levelmap\"></levelmap>";
	} else if ( page == "eps" ) {
		static const char *const kEpsNames[4] = {
			"FORCEFIELDS", "GRAVITY", "LIGHTING / SENSORS", "TURRETS / MEDBAYS"
		};
		const int usedMW = state.eps.alloc[0] + state.eps.alloc[1] + state.eps.alloc[2] + state.eps.alloc[3];
		html = Rml::String( "<div class=\"prog-hdr\">EPS BUDGET: " ) +
			va( "%d / %d MW", usedMW, state.eps.totalBudgetMW ) +
			( state.eps.blackoutActive ? "  [BLACKOUT]" : "  [ONLINE]" ) +
			"</div>";
		for ( int i = 0; i < 4; ++i ) {
			const int mw = state.eps.alloc[i];
			html += Rml::String( "<div class=\"opt eps-row\" id=\"eps_row_" ) + va( "%d", i ) + "\">"
				"<span class=\"name\">" + kEpsNames[i] + "</span>"
				"<span class=\"value\">" + va( "%d MW", mw ) + "</span>"
				"<span>"
				"<span class=\"padd-btn\" id=\"eps_minus_" + va( "%d", i ) + "\">-5</span>"
				"<span class=\"padd-btn\" id=\"eps_plus_" + va( "%d", i ) + "\">+5</span>"
				"</span></div>";
		}
		html += "<div id=\"eps-profiles\">"
			"<span class=\"padd-btn\" id=\"eps_prof_0\">BALANCED</span>"
			"<span class=\"padd-btn\" id=\"eps_prof_1\">COMBAT</span>"
			"<span class=\"padd-btn\" id=\"eps_prof_2\">LIFE SUPPORT</span>"
			"<span class=\"padd-btn\" id=\"eps_prof_3\">BLACKOUT</span>"
			"</div>";
	} else if ( page == "research" ) {
		static const struct { const char *name; const char *cat; int cost; } kMods[8] = {
			{ "Auto-Remodulator",     "TECH", 3 },
			{ "Cutting Crystal",      "TECH", 3 },
			{ "Wide-Phaser Lens",     "TECH", 2 },
			{ "Cascade Resonator",    "TACT", 4 },
			{ "Piercing Capacitor",   "TACT", 4 },
			{ "Zero-G Gyro",          "TECH", 2 },
			{ "Quantum Warhead",      "TACT", 5 },
			{ "Cryo Heat Sink",       "TECH", 3 },
		};
		static const struct { const char *name; const char *branch; const char *cat; int cost; } kPerks[12] = {
			{ "Combat Reflex",        "TACTICS", "TACT", 2 },
			{ "Adaptive Shielding",   "TACTICS", "TACT", 3 },
			{ "Suppressive Fire",     "TACTICS", "TACT", 3 },
			{ "Tactical Reload",      "TACTICS", "TACT", 4 },
			{ "Thermal Venting",      "ENG",     "TECH", 2 },
			{ "Mag-Boot Efficiency",  "ENG",     "TECH", 2 },
			{ "EPS Overclock",        "ENG",     "TECH", 3 },
			{ "Reinforced Armor",     "ENG",     "TECH", 4 },
			{ "Tachyon Boost",        "SCI",     "BIO",  2 },
			{ "Bio Regeneration",     "SCI",     "BIO",  3 },
			{ "Deep Scan",            "SCI",     "BIO",  2 },
			{ "Stasis Amplifier",     "SCI",     "BIO",  4 },
		};
		html = Rml::String( "<div class=\"prog-hdr\">SCAN DATA -- TECH: " ) +
			va( "%d | BIO: %d | TACT: %d</div>", state.prog.techData, state.prog.bioData, state.prog.tactData );
		html += "<div class=\"group\">WEAPON MODULES</div>";
		for ( int i = 0; i < 8; ++i ) {
			const unsigned int bit = 1u << i;
			const bool unlocked = ( state.prog.unlockedModulesMask & bit ) != 0;
			const bool equipped = ( state.prog.equippedModulesMask & bit ) != 0;
			html += Rml::String( "<div class=\"opt prog-row\" id=\"prog_mod_row_" ) + va( "%d", i ) + "\">"
				"<span class=\"name\">" + kMods[i].name + "</span>";
			if ( unlocked ) {
				html += Rml::String( "<span class=\"padd-btn\" id=\"prog_mod_eq_" ) + va( "%d", i ) + "\">" +
					( equipped ? "EQUIPPED" : "EQUIP" ) + "</span>";
			} else {
				html += Rml::String( "<span class=\"padd-btn\" id=\"prog_mod_buy_" ) + va( "%d", i ) + "\">" +
					va( "RESEARCH (%s %d)", kMods[i].cat, kMods[i].cost ) + "</span>";
			}
			html += "</div>";
		}
		html += "<div class=\"group\">OFFICER PERKS</div>";
		for ( int i = 0; i < 12; ++i ) {
			const unsigned int bit = 1u << i;
			const bool unlocked = ( state.prog.perksMask & bit ) != 0;
			html += Rml::String( "<div class=\"opt prog-row\" id=\"prog_perk_row_" ) + va( "%d", i ) + "\">"
				"<span class=\"name\">[" + kPerks[i].branch + "] " + kPerks[i].name + "</span>";
			if ( unlocked ) {
				html += "<span class=\"padd-badge\">ACTIVE</span>";
			} else {
				html += Rml::String( "<span class=\"padd-btn\" id=\"prog_perk_buy_" ) + va( "%d", i ) + "\">" +
					va( "UNLOCK (%s %d)", kPerks[i].cat, kPerks[i].cost ) + "</span>";
			}
			html += "</div>";
		}
		if ( state.prog.squadPerksMask != 0 ) {
			html += Rml::String( "<div class=\"desc\">SQUAD PERKS MASK: 0x" ) +
				va( "%X</div>", state.prog.squadPerksMask );
		}
	} else {
		for ( int i = 0; i < state.objectiveCount; i++ ) {
			const char *mark =
				( state.objectives[i].status == DATAPAD_OBJ_SUCCEEDED ) ? "done" :
				( state.objectives[i].status == DATAPAD_OBJ_FAILED ) ? "failed" : "open";

			html += Rml::String( "<div class=\"opt " ) + mark + "\" id=\"objective_" +
				va( "%i", i ) + "\"><span class=\"name\">" +
				CL_RmlEsc( state.objectives[i].text ) + "</span></div>";
		}

		// SAID, not dropped. A screen quietly missing the objective the player
		// is looking for is worse than one that admits it cannot show it.
		if ( state.objectivesDropped ) {
			html += Rml::String( "<div id=\"objectives_dropped\">" ) +
				va( "%i", state.objectivesDropped ) + " more not shown</div>";
		}
	}

	if ( html.empty() ) {
		html = "<div id=\"nodatapad\">nothing here</div>";
	}

	host->SetInnerRML( html );

	// The status line, where a document asks for one. Separate from the list
	// because it is true on every page.
	Rml::Element *status = doc->GetElementById( "datapad_status" );

	if ( status ) {
		Rml::String s = Rml::String( "<span class=\"name\">HEALTH</span><span class=\"value\">" ) +
			va( "%i/%i", state.health, state.maxHealth ) + "</span>"
			"<span class=\"name\">SHIELDS</span><span class=\"value\">" +
			va( "%i", state.armor ) + "</span>";
		status->SetInnerRML( s );
	}

	Com_Printf( "RmlUi: datapad %s, %i objective(s), %i weapon(s), %i item(s)\n",
		page.c_str(), state.objectiveCount, state.weaponCount, state.inventoryCount );
}

void CL_RmlBuildDialogue( Rml::ElementDocument *doc )
{
	if ( !doc ) {
		return;
	}
	Rml::Element *host = doc->GetElementById( "dialogue_choices" );
	if ( !host ) {
		return;
	}
	datapadState_t state{};
	if ( cls.cgameStarted ) {
		VM_Call( CG_GET_DATAPAD_STATE, (intptr_t)&state );
	}
	const bool valid = ( state.version == DATAPAD_VERSION && state.dialog.active != 0 );
	CL_RmlSetText( doc, "dlg-speaker", ( valid && state.dialog.speaker[0] ) ? state.dialog.speaker : "CREW" );
	CL_RmlSetText( doc, "dlg-prompt", valid ? state.dialog.prompt : "" );
	Rml::String html;
	if ( valid ) {
		const int count = std::clamp( state.dialog.choiceCount, 0, 4 );
		for ( int i = 0; i < count; ++i ) {
			html += Rml::String( "<div class=\"opt\" id=\"dialog_choice_" ) + va( "%d", i ) + "\">" +
				va( "[%d] ", i + 1 ) + CL_RmlEsc( state.dialog.choices[i] ) + "</div>";
		}
	}
	host->SetInnerRML( html );
}

void CL_RmlRefreshDialogue( Rml::ElementDocument *doc )
{
	if ( !doc ) {
		return;
	}
	CL_RmlBuildDialogue( doc );
	CL_RmlCollectRows( doc );
}

// The document named by cl_rmlMenu, loaded when the name changes and hidden when
// it empties. One at a time: this is a screen standing in for the old one, and
// two screens standing in for one screen is not a thing to make possible by
// accident.
void CL_RmlAssembleMenu( Rml::ElementDocument *doc, qboolean resetForceSpent )
{
	CL_RmlLocaliseTree( doc );
	if ( !Q_stricmp( doc->GetSourceURL().c_str(), "rml/main.rml" ) && Com_GameChosen() ) {
		const char *gameTitle = SE_GetString( "UI_MAIN_TITLE" );
		if ( !gameTitle || !gameTitle[0] ) {
			gameTitle = DF3_GameDesc()->title;
		}
		if ( gameTitle && gameTitle[0] ) {
			CL_RmlSetText( doc, "title", gameTitle );
		}
	}
	rml_menu_failed[0] = '\0';

	// EVERY screen listens, whether or not it has settings on it.
	//
	// This used to be done by the function that builds the settings rows, which
	// meant a screen without settings had no listener and its rows did nothing
	// at all - measured on the first main menu: the click landed on the right
	// element, at the right place, and nothing happened. Clicking is a property
	// of being a screen, not of having a list on it.
	doc->AddEventListener( "click", CL_RmlListener() );
	doc->AddEventListener( "change", CL_RmlListener() );
	doc->AddEventListener( "mouseover", CL_RmlListener() );

	// A screen that declares a host for the settings list gets one.
	CL_RmlPruneDoors( doc );

	CL_RmlBuildSaves( doc );
	CL_RmlBuildDatapad( doc );
	CL_RmlBuildDialogue( doc );
	CL_RmlBuildBinds( doc );
	CL_RmlBuildFailure( doc );
	CL_RmlBuildError( doc );
	CL_RmlBuildGames( doc );
	CL_RmlBuildEpisodes( doc );
	CL_RmlBuildTurbolift( doc );

	(void)resetForceSpent;

	if ( doc->GetElementById( "groups" ) ) {
		CL_RmlBuildOptions( doc, "groups", UI_SET_SETTINGS, qtrue, -1 );
		rml_menu_options = qtrue;
	} else {
		rml_menu_options = qfalse;
	}

	CL_RmlCollectRows( doc );
}

#endif // DF3_RMLUI
