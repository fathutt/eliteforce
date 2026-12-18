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
#include "rml_text.h"
#include "client/vmachine.h"
#include "engine/api/datapad.h"
#include "client/cl_binds.h"
#include "client/cl_players.h"
#include "client/cl_loadout.h"
#include "core/campaign.h"
#include "core/game_desc.h"
#include "core/rpg_rules.h"
#include "client/cl_moves.h"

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

// The character screen (UI-64: fixed presets from game.dfscript + saber hilt & blade).
static const char *rml_charCvars[UI_PART_COUNT] = {
	"g_char_skin_head",
	"g_char_skin_torso",
	"g_char_skin_legs"
};

static bool CL_RmlHasCharacterPresets( void )
{
	const df3GameDesc_t *desc = DF3_GameDesc();
	return desc && desc->loaded && desc->characterCount > 0;
}

static int CL_RmlCharacterPresetIndex( void )
{
	const df3GameDesc_t *desc = DF3_GameDesc();
	if ( !desc || !desc->loaded || desc->characterCount <= 0 ) {
		return -1;
	}
	const char *model = Cvar_VariableString( "g_char_model" );
	for ( int i = 0; i < desc->characterCount; i++ ) {
		if ( !Q_stricmp( desc->characters[i].model, model ) ) {
			return i;
		}
	}
	return 0;
}

static const char *CL_RmlPresetLabel( int index, int part )
{
	(void)part;
	const df3GameDesc_t *desc = DF3_GameDesc();
	if ( !desc || index < 0 || index >= desc->characterCount ) {
		return "";
	}
	return desc->characters[index].label;
}

// Fallback when game.dfscript declares no presets (minimal fixtures).
static int CL_RmlCharacterSpecies( void )
{
	const int index = UI_SpeciesIndex( Cvar_VariableString( "g_char_model" ) );

	if ( index >= 0 ) {
		return index;
	}

	return ( UI_SpeciesCount() > 0 ) ? 0 : -1;
}

static int CL_RmlCharacterSkin( int species, uiPlayerPart_t part )
{
	const char *name = Cvar_VariableString( rml_charCvars[part] );

	for ( int i = 0; i < UI_SpeciesSkinCount( species, part ); i++ ) {
		if ( !Q_stricmp( UI_SpeciesSkin( species, part, i ), name ) ) {
			return i;
		}
	}

	return ( UI_SpeciesSkinCount( species, part ) > 0 ) ? 0 : -1;
}

static void CL_RmlFillColumn( Rml::ElementDocument *doc, const char *host,
	const char *prefix, int count, int chosen,
	const char *( *nameOf )( int index, int part ),
	const char *( *iconOf )( int index, int part ), int part )
{
	Rml::Element *element = doc->GetElementById( host );

	if ( !element ) {
		return;
	}

	// A COPY OF THE PREFIX, because va() hands out one of four rotating buffers
	// and this loop spends three of them on every row. The caller built the
	// prefix with va() too, so by the second row the string it points at is the
	// row number of the first. It cost a screen whose second row had no id -
	// and a first row that worked, which is the worst way for this to fail.
	char rowPrefix[64];

	Q_strncpyz( rowPrefix, prefix, sizeof( rowPrefix ) );

	// The heading stays and the rows are rebuilt under it, so the document
	// keeps saying what the column is for even while the client owns its
	// contents.
	Rml::String html = Rml::String( "<div class=\"heading\">" ) +
		( element->GetFirstChild() ? element->GetFirstChild()->GetInnerRML() : "" ) +
		"</div>";

	for ( int i = 0; i < count; i++ ) {
		// THE PICTURE FIRST AND THE NAME AFTER IT.
		const char *icon = iconOf ? iconOf( i, part ) : "";

		html += Rml::String( "<div class=\"opt" ) + ( i == chosen ? " on" : "" ) +
			"\" id=\"" + rowPrefix + va( "%i", i ) + "\">";

		// A SQUARE OF THE COLOUR ITSELF, where the row IS a colour.
		if ( icon && icon[0] == '#' ) {
			html += Rml::String( "<div class=\"swatch\" style=\"background-color: " )
				+ icon + ";\"/>";
			icon = "";
		}

		// A LEADING SLASH, and it is the whole reason this works.
		if ( icon[0] ) {
			html += Rml::String( "<img src=\"/" ) + CL_RmlEsc( icon ) + "\"/>";
		}

		// The name has an id of its own, so that something can ask what a row
		// SAYS. A row is a picture and a word now, and asking the row itself
		// gets the markup of both.
		html += Rml::String( "<span class=\"name\" id=\"" ) + CL_RmlEsc( rowPrefix ) +
			va( "%i", i ) + "_name\">" + CL_RmlEsc( nameOf( i, part ) ) + "</span></div>";
	}

	element->SetInnerRML( html );
}

static const char *CL_RmlSpeciesName( int index, int part )
{
	(void)part;

	return UI_SpeciesName( index );
}

static int rml_charSpecies = -1;

// An element's attribute, or a default. RmlUi's own is a template on the
// element; this reads better at the call sites below.
static Rml::String GetAttributeOr( Rml::Element *element, const char *name,
	const char *fallback )
{
	return element->GetAttribute< Rml::String >( name, fallback );
}

static const char *CL_RmlNoName( int index, int part )
{
	(void)index;
	(void)part;

	return "";
}

static const char *CL_RmlHiltName( int index, int part )
{
	(void)part;

	const char *saber = CL_SaberName( index );
	const char *proper = CL_SaberProperName( saber );

	// The file names a STRING KEY, with the game's at-sign on the front. The
	// sign is not part of the key - a screen that printed it would show
	// "@MENUS_SINGLE_1", which the string reader does deliberately and which
	// looks right enough to ship.
	if ( proper[0] == '@' ) {
		return CL_RmlText( proper + 1 );
	}

	return proper[0] ? proper : saber;
}

// The six blade colours as squares. No word beside them: a colour is what it
// looks like, and "purple" in six languages is six strings for something a
// person can see.
static const char *CL_RmlBladeSwatch( int index, int part )
{
	(void)part;

	static const char *swatches[] = {
		"#ff3333", "#ff8811", "#ffff33", "#33ff33", "#3366ff", "#e633ff"
	};

	if ( index < 0 || (size_t)index >= ARRAY_LEN( swatches ) ) {
		return "#3366ff";
	}

	return swatches[index];
}

// The Force screen, whose rows are answered in the activation function above
// its own definition. Three is the retail ceiling for every power.
#define UI_FORCE_MAX_LEVEL	3
static void CL_RmlBuildForce( Rml::ElementDocument *doc );

// And the moves screen, for the same reason: its rows are answered above its
// own definition. Its two numbers are the screen's cursor and not a setting -
// see the note by the builder.
static void CL_RmlBuildMoves( Rml::ElementDocument *doc );
static int	rml_moveGroup;
static int	rml_move;

// UI-55: per-visit undo stack of Force powers upgraded with act-end points.
static int	rml_force_undo[64];
static int	rml_force_undo_count = 0;

// CL_RmlBuildCharacter
static void CL_RmlBuildCharacter( Rml::ElementDocument *doc )
{
	// ANY of the hosts. A document with none of them is not one of these
	// screens and is left alone.
	if ( !doc->GetElementById( "species" ) && !doc->GetElementById( "hilts" )
			&& !doc->GetElementById( "blades" ) ) {
		return;
	}

	const bool usePresets = CL_RmlHasCharacterPresets();
	const int presetIdx = usePresets ? CL_RmlCharacterPresetIndex() : -1;
	rml_charSpecies = usePresets ? -1 : CL_RmlCharacterSpecies();

	if ( usePresets ) {
		const df3GameDesc_t *desc = DF3_GameDesc();
		if ( desc->characterCount == 1 ) {
			// Single fixed protagonist preset (female Jaden in JA): keep cvars
			// synced so stale configs with removed presets cannot leak through.
			const df3CharacterDesc_t &ch = desc->characters[0];
			if ( Q_stricmp( Cvar_VariableString( "g_char_model" ), ch.model ) != 0 ) {
				Cvar_Set( "g_char_model", ch.model );
			}
			Cvar_Set( "g_char_skin_head", ch.head[0] ? ch.head : "head_a1" );
			Cvar_Set( "g_char_skin_torso", ch.torso[0] ? ch.torso : "torso_a1" );
			Cvar_Set( "g_char_skin_legs", ch.legs[0] ? ch.legs : "lower_a1" );
			if ( ch.snd[0] ) {
				Cvar_Set( "snd", ch.snd );
			}
		} else {
			CL_RmlFillColumn( doc, "species", "char_model_", desc->characterCount,
				presetIdx, CL_RmlPresetLabel, nullptr, 0 );
		}
	} else {
		CL_RmlFillColumn( doc, "species", "char_model_", UI_SpeciesCount(),
			rml_charSpecies, CL_RmlSpeciesName, nullptr, 0 );
	}

	const int hiltIdx = CL_SaberIndex( Cvar_VariableString( "g_saber" ) );
	const int chosenHilt = ( hiltIdx >= 0 ) ? hiltIdx : ( CL_SaberCount() > 0 ? 0 : -1 );

	CL_RmlFillColumn( doc, "hilts", "char_hilt_", CL_SaberCount(),
		chosenHilt, CL_RmlHiltName, nullptr, 0 );

	CL_RmlFillColumn( doc, "blades", "blade_", (int)SABER_PURPLE + 1,
		(int)CL_SaberColor( Cvar_VariableString( "g_saber_color" ) ),
		CL_RmlNoName, CL_RmlBladeSwatch, 0 );

	Rml::Element *preview = doc->GetElementById( "preview" );

	if ( !preview ) {
		return;
	}

	preview->SetAttribute( "blade", Cvar_VariableString( "g_saber_color" ) );

	// Update hilt on preview whenever a valid catalog hilt is chosen (including JO appearance).
	if ( doc->GetElementById( "hilts" ) && chosenHilt >= 0 ) {
		preview->SetAttribute( "saber", CL_SaberName( chosenHilt ) );
	}

	if ( GetAttributeOr( preview, "fixed", "" ) == "1" ) {
		return;
	}

	if ( usePresets && presetIdx >= 0 ) {
		const df3CharacterDesc_t &ch = DF3_GameDesc()->characters[presetIdx];
		const char *head = ch.head[0] ? ch.head : "head_a1";
		const char *torso = ch.torso[0] ? ch.torso : "torso_a1";
		const char *legs = ch.legs[0] ? ch.legs : "lower_a1";
		Rml::String skin = Rml::String( "models/players/" ) + ch.model + "/|"
			+ head + "|" + torso + "|" + legs;

		preview->SetAttribute( "model",
			Rml::String( "models/players/" ) + ch.model + "/model.glm" );
		preview->SetAttribute( "skin", skin );
		preview->SetAttribute( "saber",
			chosenHilt >= 0 ? CL_SaberName( chosenHilt ) : Cvar_VariableString( "g_saber" ) );
		return;
	}

	if ( rml_charSpecies < 0 ) {
		return;
	}

	const char *species = UI_SpeciesName( rml_charSpecies );
	Rml::String skin = Rml::String( "models/players/" ) + species + "/";

	for ( int part = 0; part < UI_PART_COUNT; part++ ) {
		skin += Rml::String( "|" ) +
			UI_SpeciesSkin( rml_charSpecies, (uiPlayerPart_t)part,
				CL_RmlCharacterSkin( rml_charSpecies, (uiPlayerPart_t)part ) );
	}

	preview->SetAttribute( "model",
		Rml::String( "models/players/" ) + species + "/model.glm" );
	preview->SetAttribute( "skin", skin );
	preview->SetAttribute( "saber", Cvar_VariableString( "g_saber" ) );
}

static void CL_RmlBuildForce( Rml::ElementDocument *doc );
static void CL_RmlBuildMoves( Rml::ElementDocument *doc );
static void CL_RmlBuildDatapad( Rml::ElementDocument *doc );
static void CL_RmlBuildBinds( Rml::ElementDocument *doc );
static void CL_RmlBindWaiting( Rml::ElementDocument *doc, int row, qboolean waiting );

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

	if ( dirty & RML_DIRTY_CHARACTER ) {
		CL_RmlBuildCharacter( rml_menu );
	}
	if ( dirty & RML_DIRTY_FORCE ) {
		CL_RmlBuildForce( rml_menu );
	}
	if ( dirty & RML_DIRTY_MOVES ) {
		CL_RmlBuildMoves( rml_menu );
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
	// A BLADE COLOUR, written as the word the cvar holds.
	//
	// Straight to the cvar the game watches, so the blade in the player's hand
	// out in the world turns at the same moment as the one in the preview. A
	// screen that wrote somewhere of its own and applied it on the way out
	// would be a screen where you cannot see what you are choosing.
	if ( !strncmp( id, "blade_", 6 ) ) {
		const int which = atoi( id + 6 );

		if ( which >= 0 && which <= (int)SABER_PURPLE ) {
			Cvar_Set( "g_saber_color", CL_SaberColorName( (saber_colors_t)which ) );

			// Said by the CLIENT, and that is not a duplicate of the game
			// module's line. The game says "the blade turned" when it repaints
			// a blade in somebody's hand out in the world, which only happens
			// while a game is running; this screen is reachable from the front
			// menu, where there is no game and nothing to repaint. Two
			// different claims, so two different sentences.
			Com_Printf( "character: blade is %s\n",
				CL_SaberColorName( (saber_colors_t)which ) );

			// Rebuilt at once, because what changed is on the screen: the
			// chosen row moves and the blade in the preview turns colour in
			// the same frame the row is clicked.
			CL_RmlScheduleRebuild( RML_DIRTY_CHARACTER, id );
		}

		return qtrue;
	}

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

	// UI-55: raise a Force power by spending 1 point from ui_force_points (earned at act end).
	if ( !strncmp( id, "force_", 6 ) && isdigit( (unsigned char)id[6] ) ) {
		const int	power = atoi( id + 6 );
		loadout_t	loadout;

		if ( power < 0 || power >= NUM_FORCE_POWERS ) {
			return qtrue;
		}

		if ( !CL_LoadoutGet( &loadout ) ) {
			Com_Printf( "force: no game is running\n" );
			return qtrue;
		}

		if ( loadout.inCombat ) {
			Com_Printf( "force: cannot change powers while in combat\n" );
			return qtrue;
		}

		if ( !( loadout.powersAllowed & ( 1 << power ) ) ) {
			Com_Printf( "force: power %i is not available in this game\n", power );
			return qtrue;
		}

		const int avail = Cvar_VariableIntegerValue( "ui_force_points" );
		if ( avail <= 0 ) {
			Com_Printf( "force: no points available\n" );
			return qtrue;
		}

		const int prevLevel = loadout.powerLevel[power];
		if ( prevLevel >= UI_FORCE_MAX_LEVEL ) {
			Com_Printf( "force: power %i is already at %i\n", power,
				UI_FORCE_MAX_LEVEL );
			return qtrue;
		}

		loadout.powerLevel[power]++;
		loadout.powersKnown |= ( 1 << power );
		CL_LoadoutSet( &loadout );

		// Read back from game so disallowed powers (e.g. dark side in JO) do not consume a point.
		if ( !CL_LoadoutGet( &loadout ) || loadout.powerLevel[power] <= prevLevel ) {
			Com_Printf( "force: power %i is not available in this game\n", power );
			CL_RmlScheduleRebuild( RML_DIRTY_FORCE, id );
			return qtrue;
		}

		Cvar_Set( "ui_force_points", va( "%i", avail - 1 ) );
		if ( rml_force_undo_count < (int)( sizeof( rml_force_undo ) / sizeof( rml_force_undo[0] ) ) ) {
			rml_force_undo[rml_force_undo_count++] = power;
		}

		Com_Printf( "force: power %i is level %i\n", power,
			loadout.powerLevel[power] );

		CL_RmlScheduleRebuild( RML_DIRTY_FORCE, id );
		return qtrue;
	}

	// Undo the last Force point spent during this menu visit and refund it to ui_force_points.
	if ( !strcmp( id, "force_undo" ) ) {
		if ( rml_force_undo_count <= 0 ) {
			return qtrue;
		}
		const int	power = rml_force_undo[rml_force_undo_count - 1];
		loadout_t	loadout;

		if ( power < 0 || power >= NUM_FORCE_POWERS ) {
			rml_force_undo_count--;
			return qtrue;
		}

		if ( !CL_LoadoutGet( &loadout ) ) {
			return qtrue;
		}

		if ( loadout.powerLevel[power] > 0 ) {
			loadout.powerLevel[power]--;
		}

		if ( loadout.powerLevel[power] == 0 ) {
			loadout.powersKnown &= ~( 1 << power );
		}

		CL_LoadoutSet( &loadout );
		rml_force_undo_count--;

		const int avail = Cvar_VariableIntegerValue( "ui_force_points" );
		Cvar_Set( "ui_force_points", va( "%i", ( avail > 0 ? avail : 0 ) + 1 ) );

		Com_Printf( "force: power %i given back, level %i\n", power,
			loadout.powerLevel[power] );

		CL_RmlScheduleRebuild( RML_DIRTY_FORCE, id );
		return qtrue;
	}

	// A MOVE GROUP, or a move inside it. Both rebuild the screen, because both
	// change what the preview is doing.
	if ( !strncmp( id, "movegroup_", 10 ) ) {
		const int group = atoi( id + 10 );

		if ( group >= 0 && group < CL_MoveGroupCount() ) {
			rml_moveGroup = group;

			// Back to the first move, because move three of the group you just
			// left is not move three of this one.
			rml_move = 0;

			CL_RmlScheduleRebuild( RML_DIRTY_MOVES, id );
		}
		return qtrue;
	}

	if ( !strncmp( id, "move_", 5 ) && isdigit( (unsigned char)id[5] ) ) {
		const int move = atoi( id + 5 );

		if ( move >= 0 && move < CL_MoveCount( rml_moveGroup ) ) {
			rml_move = move;

			CL_RmlScheduleRebuild( RML_DIRTY_MOVES, id );

			// AND ITS SOUND (UI-52): the jump, the roll or one of the sabre's
			// six, as the old screen played them - on the click, not on the
			// rebuild, so a group change is silent the way it always was.
			// Said in the log, because the bench runs with no sound device and
			// the line is what it can check.
			const char *sound = CL_MoveSound( rml_moveGroup, move );
			if ( sound[0] ) {
				Com_Printf( "moves: sound %s\n", sound );
				S_StartLocalSound( S_RegisterSound( sound ), CHAN_LOCAL );
			}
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
			"objectives", "weapons", "force", "inventory", "map",
			"skills", "perks", "workbench"
		};

		for ( size_t i = 0; i < ARRAY_LEN( pages ); i++ ) {
			if ( !strcmp( id + 8, pages[i] ) ) {
				CL_RmlSetDatapadPage( (int)i );
				return qtrue;
			}
		}
	}

	// FRC-10: Skills tab Force/Lightsaber power upgrade.
	if ( !strncmp( id, "rpg_force_", 10 ) && isdigit( (unsigned char)id[10] ) ) {
		const int power = atoi( id + 10 );
		loadout_t loadout;
		if ( power >= 0 && power < NUM_FORCE_POWERS && CL_LoadoutGet( &loadout ) ) {
			const bool isSaberPower = ( power == FP_SABER_OFFENSE || power == FP_SABER_DEFENSE || power == FP_SABERTHROW );
			if ( loadout.inCombat ) {
				Com_Printf( "rpg: locked in combat\n" );
			} else if ( isSaberPower && !loadout.saberBranchUnlocked ) {
				Com_Printf( "rpg: lightsaber branch not unlocked yet\n" );
			} else if ( !( loadout.powersAllowed & ( 1 << power ) ) ) {
				Com_Printf( "rpg: power %i not allowed in this game\n", power );
			} else if ( loadout.rpg.spAvail > 0 && loadout.powerLevel[power] < UI_FORCE_MAX_LEVEL ) {
				loadout.powerLevel[power]++;
				loadout.powersKnown |= ( 1 << power );
				loadout.rpg.spAvail--;
				loadout.rpg.spSpent++;
				CL_LoadoutSet( &loadout );
			}
			CL_RmlScheduleRebuild( RML_DIRTY_DATAPAD, id );
		}
		return qtrue;
	}

	// FRC-10: Skills tab passive node purchase.
	if ( !strncmp( id, "rpg_node_", 9 ) && isdigit( (unsigned char)id[9] ) ) {
		const int nodeId = atoi( id + 9 );
		loadout_t loadout;
		if ( CL_LoadoutGet( &loadout ) ) {
			if ( DF3_RpgBuyNode( &loadout.rpg, nodeId, loadout.inCombat != qfalse,
					loadout.saberBranchUnlocked != qfalse ) ) {
				CL_LoadoutSet( &loadout );
				Com_Printf( "rpg: unlocked skill node %i (%s)\n", nodeId, DF3_SKILL_NODES[nodeId].name );
			}
			CL_RmlScheduleRebuild( RML_DIRTY_DATAPAD, id );
		}
		return qtrue;
	}

	// FRC-10: Reset passive skill nodes and refund SP (blocked in combat).
	if ( !strcmp( id, "rpg_reset_nodes" ) ) {
		loadout_t loadout;
		if ( CL_LoadoutGet( &loadout ) ) {
			const int refunded = DF3_RpgResetNodes( &loadout.rpg, loadout.inCombat != qfalse );
			if ( refunded > 0 ) {
				CL_LoadoutSet( &loadout );
				Com_Printf( "rpg: refunded %i SP from passive nodes\n", refunded );
			}
			CL_RmlScheduleRebuild( RML_DIRTY_DATAPAD, id );
		}
		return qtrue;
	}

	// FRC-11: Perks tab toggle (3->4 slots, blocked in combat).
	if ( !strncmp( id, "rpg_perk_", 9 ) && isdigit( (unsigned char)id[9] ) ) {
		const int perkId = atoi( id + 9 );
		loadout_t loadout;
		if ( CL_LoadoutGet( &loadout ) ) {
			if ( DF3_RpgTogglePerk( &loadout.rpg, perkId, loadout.inCombat != qfalse ) ) {
				CL_LoadoutSet( &loadout );
				Com_Printf( "rpg: toggled perk %i (%s)\n", perkId, DF3_PERK_DEFS[perkId].name );
			}
			CL_RmlScheduleRebuild( RML_DIRTY_DATAPAD, id );
		}
		return qtrue;
	}

	// FRC-11: NG+ modifier toggle (Pure Blade / Dark Reflection).
	if ( !strncmp( id, "rpg_ng_", 7 ) && isdigit( (unsigned char)id[7] ) ) {
		const int bit = atoi( id + 7 );
		loadout_t loadout;
		if ( bit >= 0 && bit <= 1 && CL_LoadoutGet( &loadout ) ) {
			const uint8_t flag = static_cast<uint8_t>( 1u << bit );
			if ( DF3_RpgToggleNgModifier( &loadout.rpg, flag, loadout.inCombat != qfalse,
					loadout.ngPlusUnlocked != qfalse ) ) {
				CL_LoadoutSet( &loadout );
				Com_Printf( "rpg: toggled NG+ modifier bit %i (flags=0x%x)\n", bit, loadout.rpg.ngFlags );
			}
			CL_RmlScheduleRebuild( RML_DIRTY_DATAPAD, id );
		}
		return qtrue;
	}

	// FRC-11: Workbench tab hilt and blade colour selection (blocked in combat).
	if ( !strncmp( id, "wb_hilt_", 8 ) && isdigit( (unsigned char)id[8] ) ) {
		loadout_t loadout;
		if ( CL_LoadoutGet( &loadout ) && !loadout.inCombat && loadout.saberBranchUnlocked ) {
			const char *name = CL_SaberName( atoi( id + 8 ) );
			if ( name[0] ) {
				Cvar_Set( "g_saber", name );
				Com_Printf( "workbench: hilt set to %s\n", name );
			}
			CL_RmlScheduleRebuild( RML_DIRTY_DATAPAD, id );
		}
		return qtrue;
	}

	if ( !strncmp( id, "wb_blade_", 9 ) && isdigit( (unsigned char)id[9] ) ) {
		static const char *bladeColors[] = { "red", "orange", "yellow", "green", "blue", "purple" };
		const int idx = atoi( id + 9 );
		loadout_t loadout;
		if ( idx >= 0 && (size_t)idx < ARRAY_LEN( bladeColors )
			&& CL_LoadoutGet( &loadout ) && !loadout.inCombat && loadout.saberBranchUnlocked ) {
			Cvar_Set( "g_saber_color", bladeColors[idx] );
			Com_Printf( "workbench: blade colour set to %s\n", bladeColors[idx] );
			CL_RmlScheduleRebuild( RML_DIRTY_DATAPAD, id );
		}
		return qtrue;
	}

	// MAP-04: datapad level map toolbar controls (zoom, floor, center).
	if ( !strncmp( id, "lmap_", 5 ) ) {
		CL_RmlMapAction( id + 5 );
		CL_RmlScheduleRebuild( RML_DIRTY_DATAPAD, id );
		return qtrue;
	}

	// UI-64: Fixed character preset selection, syncing model and snd.
	if ( !strncmp( id, "char_model_", 11 ) ) {
		const int idx = atoi( id + 11 );
		if ( CL_RmlHasCharacterPresets() ) {
			const df3GameDesc_t *desc = DF3_GameDesc();
			if ( idx >= 0 && idx < desc->characterCount ) {
				const df3CharacterDesc_t &ch = desc->characters[idx];
				Cvar_Set( "g_char_model", ch.model );
				Cvar_Set( "g_char_skin_head", ch.head[0] ? ch.head : "head_a1" );
				Cvar_Set( "g_char_skin_torso", ch.torso[0] ? ch.torso : "torso_a1" );
				Cvar_Set( "g_char_skin_legs", ch.legs[0] ? ch.legs : "lower_a1" );
				Cvar_Set( "snd", ch.snd );
				Com_Printf( "character: model is %s (snd=%s)\n",
					ch.model, ch.snd );
				CL_RmlScheduleRebuild( RML_DIRTY_CHARACTER, id );
			}
		} else {
			const char *name = UI_SpeciesName( idx );
			if ( name[0] ) {
				Cvar_Set( "g_char_model", name );
				Com_Printf( "character: model is %s\n", name );
				for ( int part = 0; part < UI_PART_COUNT; part++ ) {
					Cvar_Set( rml_charCvars[part], "" );
				}
				CL_RmlScheduleRebuild( RML_DIRTY_CHARACTER, id );
			}
		}
		return qtrue;
	}

	// A HILT, and the preview picks it up in the same frame.
	if ( !strncmp( id, "char_hilt_", 10 ) ) {
		const char *name = CL_SaberName( atoi( id + 10 ) );

		if ( name[0] ) {
			Cvar_Set( "g_saber", name );
			Com_Printf( "character: hilt is %s\n", name );

			CL_RmlScheduleRebuild( RML_DIRTY_CHARACTER, id );
		}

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
		if ( desc && desc->loaded && desc->customCharacter ) {
			const char *charDoc = CL_RmlDocumentFor( "rml/character.rml" );
			if ( FS_ReadFile( charDoc, nullptr ) > 0 ) {
				CL_RmlGoto( "rml/character.rml" );
				return qtrue;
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
			Cbuf_ExecuteText( EXEC_INSERT, va( "map %s\n", mapName ) );
		}
		return qtrue;
	}

	// UI-50: Start campaign from character.rml using game.dfscript default_map.
	if ( !strcmp( id, "start_game" ) ) {
		const df3GameDesc_t *desc = DF3_GameDesc();
		if ( desc && desc->loaded && desc->characterCount == 1 ) {
			const df3CharacterDesc_t &ch = desc->characters[0];
			Cvar_Set( "g_char_model", ch.model );
			Cvar_Set( "g_char_skin_head", ch.head[0] ? ch.head : "head_a1" );
			Cvar_Set( "g_char_skin_torso", ch.torso[0] ? ch.torso : "torso_a1" );
			Cvar_Set( "g_char_skin_legs", ch.legs[0] ? ch.legs : "lower_a1" );
			if ( ch.snd[0] ) Cvar_Set( "snd", ch.snd );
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
			Cbuf_ExecuteText( EXEC_INSERT, va( "map %s\n", mapName ) );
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
	if ( !rml_active || !CL_RmlSpace() ) {
		return qfalse;
	}

	if ( !rml_context ) {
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
	if ( !rml_active || !CL_RmlSpace() || !rml_context ) {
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
	if ( !mapTitle[0] ) {
		const std::string &info = cl_levelState.Get( df3StateSlot::ServerInfo, 0 );
		mapTitle = !info.empty() ? Info_ValueForKey( info.c_str(), "mapname" ) : "";
	}
	CL_RmlSetText( rml_loading, "load_map", mapTitle );

	int stage = Cvar_VariableIntegerValue( "cl_loadStage" );
	if ( stage < 0 ) stage = 0;
	if ( stage > 9 ) stage = 9;
	const int pct = ( stage * 100 ) / 9;
	if ( Rml::Element *fill = rml_loading->GetElementById( "load_fill" ) ) {
		fill->SetProperty( "width", va( "%i%%", pct ) );
	}

	const char *status = Cvar_VariableString( "cl_loadText" );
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

	// THE AT-SIGN IS THE GAME'S WAY OF SAYING "this is a key", and it is not
	// part of the key. Left on, every lookup misses and every failed mission
	// explains itself as "@SP_INGAME_MISSIONFAILED_PLAYER" - which the string
	// reader does deliberately, so the screen would have LOOKED right enough to
	// ship.
	host->SetInnerRML( CL_RmlEsc( CL_RmlText( ( key[0] == '@' ) ? key + 1 : key ) ) );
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

// CL_RmlBuildForce
static void CL_RmlBuildForce( Rml::ElementDocument *doc )
{
	Rml::Element *host = doc->GetElementById( "force" );

	if ( !host ) {
		return;
	}

	loadout_t loadout;

	if ( !CL_LoadoutGet( &loadout ) ) {
		// Said on the screen rather than left blank. This screen is reachable
		// from the front end, where there is no player at all, and a list of
		// powers all at nought would be a lie about a character who does not
		// exist yet.
		host->SetInnerRML( "<div id=\"noforce\">there is no game running</div>" );
		return;
	}

	const int avail = Cvar_VariableIntegerValue( "ui_force_points" );
	const int points = ( avail > 0 ) ? avail : 0;
	CL_RmlSetText( doc, "force_points_val", va( "%i", points ) );

	for ( int power = 0; power < NUM_FORCE_POWERS; power++ ) {
		Rml::Element *row = doc->GetElementById( va( "force_%i", power ) );

		if ( !row ) {
			continue;
		}

		// FRC-03: Remove powers disallowed by this game's loadout_t so keyboard
		// navigation and layout reflect only available powers.
		if ( !( loadout.powersAllowed & ( 1 << power ) ) ) {
			Rml::Element *parent = row->GetParentNode();
			if ( parent ) {
				parent->RemoveChild( row );
			}
			continue;
		}

		const int level = loadout.powerLevel[power];
		bool takenHere = false;
		for ( int u = 0; u < rml_force_undo_count; ++u ) {
			if ( rml_force_undo[u] == power ) {
				takenHere = true;
				break;
			}
		}

		CL_RmlSetText( doc, va( "force_%i_level", power ),
			va( "%i", level ) );

		row->SetClass( "maxed", level >= UI_FORCE_MAX_LEVEL );
		row->SetClass( "spent", points <= 0 && !takenHere );
		row->SetClass( "taken", takenHere );
	}

	// FRC-03: Remove any column whose powers were all filtered out (e.g. Dark in JO).
	Rml::ElementList cols;
	host->GetElementsByClassName( cols, "col" );
	for ( Rml::Element *col : cols ) {
		Rml::ElementList opts;
		col->GetElementsByClassName( opts, "opt" );
		if ( opts.empty() ) {
			Rml::Element *parent = col->GetParentNode();
			if ( parent ) {
				parent->RemoveChild( col );
			}
		}
	}

	// Undo row is shown whenever points were spent during this visit.
	Rml::Element *undo = doc->GetElementById( "force_undo" );

	if ( undo ) {
		undo->SetClass( "empty", rml_force_undo_count <= 0 );
	}
}

// CL_RmlBuildMissions
/*
=================
The campaign file, which carries only what the disk cannot say.

    ext_data/df3_tiers.txt

    tier 1 { next hoth2  required 4 }
    mission t1_sour { title "Corellia" }

THREE FACTS AND NO MORE. Which story map follows a tier, how many of the tier's
missions unlock it, and a readable name for a map. Everything else the screen
needs - which missions exist, which are finished - is already answerable from
the install and from the save, and a second copy of an answer is a second thing
that can be wrong.

ABSENT IS A VALID ANSWER. Without the file the hub lists what is installed under
the maps' own names and offers no way onward, which is exactly right for a mod
that added missions and did not describe them.

Read once and kept. It is four lines of a file; re-reading it per screen would
be a disk touch per keypress on a screen that has a list in it.

The parsing itself is in src/core/campaign.cpp, with no engine in it, so
that tests/campaign_test.cpp can hand it a file that stops in the middle of a
block. Everything this screen asks of the campaign is a decision about strings,
and every one of them has a way of being wrong that looks like a working screen.
=================
*/
static qboolean			rml_campaign_logged;

static const df3Campaign_t *CL_RmlCampaign( void )
{
	const df3Campaign_t *campaign = &DF3_GameDesc()->campaign;

	if ( !rml_campaign_logged ) {
		rml_campaign_logged = qtrue;
		if ( campaign->tierCount > 0 || campaign->nameCount > 0 ) {
			Com_Printf( "missions: campaign file read, %i tier(s), %i name(s)\n",
				campaign->tierCount, campaign->nameCount );
		} else {
			Com_Printf( "missions: no campaign section in game.dfscript, so the hub shows "
				"map names and no way onward\n" );
		}
	}

	return campaign;
}

static int CL_RmlCurrentTier( void )
{
	const df3Campaign_t *campaign = CL_RmlCampaign();
	int tier = DF3_CampaignTierFromStory(
		campaign, Cvar_VariableIntegerValue( "tier_storyinfo" ) );

	if ( !tier ) {
		char done[2048];

		Cvar_VariableStringBuffer( "tiers_complete", done, sizeof( done ) );
		tier = DF3_CampaignHighestTier( campaign, done );
	}

	return tier ? tier : 1;
}

// How many of a tier's missions open the way onward. "The file did not say" has
// to be UNREACHABLE rather than "always": a hub that offered the next story map
// before a single mission was played would let a player walk past the tier
// without noticing it existed.
static int CL_RmlTierRequired( int tier )
{
	const df3Campaign_t *campaign = CL_RmlCampaign();

	if ( tier <= 0 || tier >= DF3_CAMPAIGN_TIERS ||
			campaign->required[tier] <= 0 ) {
		return 0x7fffffff;
	}

	return campaign->required[tier];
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

static void CL_RmlBuildMissions( Rml::ElementDocument *doc )
{
	Rml::Element *host = doc->GetElementById( "missions" );

	if ( !host ) {
		return;
	}

	const int	tier = CL_RmlCurrentTier();
	char		completed[2048];
	char		list[8192];

	Cvar_VariableStringBuffer( "tiers_complete", completed, sizeof( completed ) );

	int count = FS_GetFileList( "level", ".dfw", list, sizeof( list ) );
	if ( count <= 0 ) {
		count = FS_GetFileList( "maps", ".bsp", list, sizeof( list ) );
	}

	Rml::String	html;
	const char	*name = list;
	int			shown = 0, done = 0;

	for ( int i = 0; i < count; i++ ) {
		const int len = (int)strlen( name );
		char base[MAX_QPATH];

		if ( df3::rml_strip_ext_fits( name, 4, base, sizeof( base ) ) ) {
			if ( DF3_CampaignTierOf( CL_RmlCampaign(), base ) == tier ) {
				const qboolean finished = DF3_TierDone( completed, base ) ? qtrue : qfalse;

				html += Rml::String( "<div class=\"opt" ) +
					( finished ? " done" : "" ) + "\" id=\"map_" + CL_RmlEsc( base ) + "\">"
					"<span class=\"name\">" +
					CL_RmlEsc( CL_RmlText( DF3_CampaignName( CL_RmlCampaign(), base ) ) ) +
					"</span>"
					"<span class=\"value\">" +
					( finished ? "done" : "" ) + "</span></div>";
				shown++;

				if ( finished ) {
					done++;
				}
			}
		}

		name += len + 1;
	}

	if ( !shown ) {
		// Said outright. An empty tier and a tier whose maps are not installed
		// look the same on screen, and one of them is a broken install.
		html = "<div id=\"nomissions\">no missions for this tier are installed</div>";
	}

	host->SetInnerRML( html );

	CL_RmlSetText( doc, "tier_name", va( "Tier %i", tier ) );
	CL_RmlSetText( doc, "tier_progress", va( "%i of %i finished", done, shown ) );

	// The way on, where the campaign file says there is one and enough of the
	// tier is behind you.
	Rml::Element *onward = doc->GetElementById( "tier_next" );

	if ( onward ) {
		const char	*next = CL_RmlCampaign()->next[
			( tier > 0 && tier < DF3_CAMPAIGN_TIERS ) ? tier : 0];
		const int	needed = CL_RmlTierRequired( tier );
		const qboolean	open = ( next[0] && done >= needed ) ? qtrue : qfalse;

		onward->SetClass( "empty", !open );

		if ( open ) {
			onward->SetId( va( "map_%s", next ) );

			// AND NAMED, but only where the file gave it a name.
			const char *title = DF3_CampaignName( CL_RmlCampaign(), next );

			if ( strcmp( title, next ) != 0 ) {
				onward->SetInnerRML( CL_RmlEsc( CL_RmlText( title ) ) );
			}
		}
	}

	Com_Printf( "missions: tier %i, %i mission(s), %i finished\n",
		tier, shown, done );
}

// CL_RmlBuildMoves
static void CL_RmlBuildMoves( Rml::ElementDocument *doc )
{
	Rml::Element *groups = doc->GetElementById( "movegroups" );

	if ( !groups ) {
		return;
	}

	// The groups.
	Rml::String html;

	for ( int i = 0; i < CL_MoveGroupCount(); i++ ) {
		html += Rml::String( "<div class=\"opt" ) +
			( i == rml_moveGroup ? " current" : "" ) +
			"\" id=\"movegroup_" + std::to_string( i ) + "\">" +
			CL_RmlEsc( CL_RmlText( CL_MoveGroupTitle( i ) ) ) + "</div>";
	}

	groups->SetInnerRML( html );

	// And the moves in the one that is current.
	Rml::Element *host = doc->GetElementById( "moves" );

	if ( host ) {
		const int count = CL_MoveCount( rml_moveGroup );

		html.clear();

		for ( int i = 0; i < count; i++ ) {
			html += Rml::String( "<div class=\"opt" ) +
				( i == rml_move ? " current" : "" ) +
				"\" id=\"move_" + std::to_string( i ) + "\">" +
				CL_RmlEsc( CL_RmlText( CL_MoveTitle( rml_moveGroup, i ) ) ) + "</div>";
		}

		if ( !count ) {
			// A group with nothing in it. Said, because an empty list and a
			// list that failed to build look the same.
			html = "<div id=\"nomoves\">no moves in this group</div>";
		}

		host->SetInnerRML( html );
	}

	CL_RmlSetText( doc, "move_desc",
		CL_RmlText( CL_MoveDesc( rml_moveGroup, rml_move ) ) );

	// THE PREVIEW, told what to wear and what to do.
	//
	// The character is the player's own - the same four settings the character
	// screen writes - because the whole point of the screen is seeing YOUR
	// character do it. The animation is the move's, or the group's stance when
	// there is no move.
	Rml::Element *preview = doc->GetElementById( "preview" );

	if ( preview ) {
		const char *model = Cvar_VariableString( "g_char_model" );

		preview->SetAttribute( "model",
			va( "models/players/%s/model.glm", model ) );
		preview->SetAttribute( "skin",
			va( "models/players/%s/|%s|%s|%s", model,
				Cvar_VariableString( "g_char_skin_head" ),
				Cvar_VariableString( "g_char_skin_torso" ),
				Cvar_VariableString( "g_char_skin_legs" ) ) );

		const char *anim = CL_MoveAnim( rml_moveGroup, rml_move );

		preview->SetAttribute( "anim",
			anim[0] ? anim : CL_MoveGroupAnim( rml_moveGroup ) );
	}

	Com_Printf( "moves: group %i \"%s\", %i move(s), showing %i\n",
		rml_moveGroup, CL_MoveGroupTitle( rml_moveGroup ),
		CL_MoveCount( rml_moveGroup ), rml_move );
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
static void CL_RmlBuildCharacter( Rml::ElementDocument *doc );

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


static Rml::String CL_RmlEntryRows( const char *prefix, const datapadEntry_t *entries,
	int count, qboolean showLevel )
{
	Rml::String html;

	for ( int i = 0; i < count; i++ ) {
		const datapadEntry_t *e = &entries[i];

		html += Rml::String( "<div class=\"opt" ) + ( e->enabled ? "" : " disabled" ) +
			"\" id=\"" + prefix + "_" + va( "%i", e->index ) + "\">";

		if ( e->icon[0] ) {
			html += Rml::String( "<div class=\"icon\" style=\"decorator: image(" ) +
				CL_RmlEsc( e->icon ) + ");\"></div>";
		}

		html += Rml::String( "<span class=\"name\">" ) + CL_RmlEsc( CL_RmlText( e->key ) ) + "</span>";

		if ( showLevel ) {
			html += Rml::String( "<span class=\"value\">" ) + va( "%i", e->level ) + "</span>";
		} else if ( e->ammo >= 0 ) {
			html += Rml::String( "<span class=\"value\">" ) + va( "%i", e->ammo ) + "</span>";
		} else if ( e->level > 1 ) {
			html += Rml::String( "<span class=\"value\">" ) + va( "%i", e->level ) + "</span>";
		}

		if ( e->keyLevel[0] ) {
			html += Rml::String( "<div class=\"desc\">" ) + CL_RmlEsc( CL_RmlText( e->keyLevel ) ) + "</div>";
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
		( rml_datapadPage == 2 ) ? "force" :
		( rml_datapadPage == 3 ) ? "inventory" :
		( rml_datapadPage == 4 ) ? "map" :
		( rml_datapadPage == 5 ) ? "skills" :
		( rml_datapadPage == 6 ) ? "perks" :
		( rml_datapadPage == 7 ) ? "workbench" : "objectives" );

	Rml::String html;

	if ( page == "weapons" ) {
		html = CL_RmlEntryRows( "weapon", state.weapons, state.weaponCount, qfalse );
	} else if ( page == "force" ) {
		html = CL_RmlEntryRows( "force", state.force_powers, state.forceCount, qtrue );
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
	} else if ( page == "skills" ) {
		loadout_t loadout;
		const qboolean haveLoadout = CL_LoadoutGet( &loadout );

		if ( state.inCombat ) {
			html += Rml::String( "<div class=\"rpg-combat\">" ) +
				CL_RmlEsc( CL_RmlText( "ENGINE_UI_IN_COMBAT" ) ) + "</div>";
		}
		html += Rml::String( "<div class=\"rpg-banner\">SP: <span class=\"value\">" ) +
			va( "%u", static_cast<unsigned>( state.rpg.spAvail ) ) + "</span>  XP: <span class=\"value\">" +
			va( "%u (%i/%i)", state.rpg.xpTotal, state.xpCurLevel, state.xpNextLevel ) +
			"</span>  Secrets: <span class=\"value\">" +
			va( "%i/%i", state.secretsFound, state.totalSecrets ) + "</span></div>";

		// Branch 1: Lightsaber
		html += Rml::String( "<div class=\"rpg-sec\">" ) +
			CL_RmlEsc( CL_RmlText( "ENGINE_UI_RPG_BRANCH_SABER" ) ) + "</div>";
		static const struct { int power; const char *key; } saberPowers[] = {
			{ FP_SABER_OFFENSE, "ENGINE_UI_FORCE_SABRE_OFFENCE" },
			{ FP_SABER_DEFENSE, "ENGINE_UI_FORCE_SABRE_DEFENCE" },
			{ FP_SABERTHROW,    "ENGINE_UI_FORCE_SABRE_THROW" }
		};
		for ( size_t i = 0; i < ARRAY_LEN( saberPowers ); i++ ) {
			const int p = saberPowers[i].power;
			const int lvl = haveLoadout ? loadout.powerLevel[p] : 0;
			const bool canUp = haveLoadout && !state.inCombat && state.saberBranchUnlocked
				&& ( loadout.powersAllowed & ( 1 << p ) ) && state.rpg.spAvail > 0 && lvl < UI_FORCE_MAX_LEVEL;
			html += Rml::String( "<div class=\"opt" ) + ( canUp ? "" : " disabled" ) +
				"\" id=\"rpg_force_" + va( "%i", p ) + "\"><span class=\"name\">" +
				CL_RmlEsc( CL_RmlText( saberPowers[i].key ) ) + "</span><span class=\"value\">" +
				va( "%i/%i", lvl, UI_FORCE_MAX_LEVEL ) + "</span></div>";
		}
		for ( int n = 0; n < DF3_NODE_COUNT; n++ ) {
			if ( DF3_SKILL_NODES[n].branch != DF3_BRANCH_SABER ) {
				continue;
			}
			const bool owned = DF3_RpgHasNode( &state.rpg, n );
			const bool canBuy = DF3_RpgCanBuyNode( &state.rpg, n, state.inCombat != qfalse,
				state.saberBranchUnlocked != qfalse );
			html += Rml::String( "<div class=\"opt" ) + ( owned ? " rpg-active" : ( canBuy ? "" : " disabled" ) ) +
				"\" id=\"rpg_node_" + va( "%i", n ) + "\"><span class=\"name\">" +
				CL_RmlEsc( DF3_SKILL_NODES[n].name ) + "</span><span class=\"value\">" +
				( owned ? "ACTIVE" : "1 SP" ) + "</span><div class=\"desc\">" +
				CL_RmlEsc( DF3_SKILL_NODES[n].desc ) + "</div></div>";
		}

		// Branch 2: The Force
		html += Rml::String( "<div class=\"rpg-sec\">" ) +
			CL_RmlEsc( CL_RmlText( "ENGINE_UI_RPG_BRANCH_FORCE" ) ) + "</div>";
		static const struct { int power; const char *key; } forcePowers[] = {
			{ FP_LEVITATION, "ENGINE_UI_FORCE_JUMP" },
			{ FP_SPEED,      "ENGINE_UI_FORCE_SPEED" },
			{ FP_PUSH,       "ENGINE_UI_FORCE_PUSH" },
			{ FP_PULL,       "ENGINE_UI_FORCE_PULL" },
			{ FP_SEE,        "ENGINE_UI_FORCE_SENSE" },
			{ FP_HEAL,       "ENGINE_UI_FORCE_HEAL" },
			{ FP_TELEPATHY,  "ENGINE_UI_FORCE_MIND_TRICK" },
			{ FP_PROTECT,    "ENGINE_UI_FORCE_PROTECT" },
			{ FP_ABSORB,     "ENGINE_UI_FORCE_ABSORB" },
			{ FP_GRIP,       "ENGINE_UI_FORCE_GRIP" },
			{ FP_LIGHTNING,  "ENGINE_UI_FORCE_LIGHTNING" },
			{ FP_DRAIN,      "ENGINE_UI_FORCE_DRAIN" },
			{ FP_RAGE,       "ENGINE_UI_FORCE_RAGE" }
		};
		for ( size_t i = 0; i < ARRAY_LEN( forcePowers ); i++ ) {
			const int p = forcePowers[i].power;
			if ( haveLoadout && !( loadout.powersAllowed & ( 1 << p ) ) ) {
				continue;
			}
			const int lvl = haveLoadout ? loadout.powerLevel[p] : 0;
			const bool canUp = haveLoadout && !state.inCombat && state.rpg.spAvail > 0 && lvl < UI_FORCE_MAX_LEVEL;
			html += Rml::String( "<div class=\"opt" ) + ( canUp ? "" : " disabled" ) +
				"\" id=\"rpg_force_" + va( "%i", p ) + "\"><span class=\"name\">" +
				CL_RmlEsc( CL_RmlText( forcePowers[i].key ) ) + "</span><span class=\"value\">" +
				va( "%i/%i", lvl, UI_FORCE_MAX_LEVEL ) + "</span></div>";
		}

		// Branch 3: Survival & Combat Focus
		html += Rml::String( "<div class=\"rpg-sec\">" ) +
			CL_RmlEsc( CL_RmlText( "ENGINE_UI_RPG_BRANCH_SURVIVAL" ) ) + "</div>";
		for ( int n = 0; n < DF3_NODE_COUNT; n++ ) {
			if ( DF3_SKILL_NODES[n].branch != DF3_BRANCH_SURVIVAL ) {
				continue;
			}
			const bool owned = DF3_RpgHasNode( &state.rpg, n );
			const bool canBuy = DF3_RpgCanBuyNode( &state.rpg, n, state.inCombat != qfalse,
				state.saberBranchUnlocked != qfalse );
			html += Rml::String( "<div class=\"opt" ) + ( owned ? " rpg-active" : ( canBuy ? "" : " disabled" ) ) +
				"\" id=\"rpg_node_" + va( "%i", n ) + "\"><span class=\"name\">" +
				CL_RmlEsc( DF3_SKILL_NODES[n].name ) + "</span><span class=\"value\">" +
				( owned ? "ACTIVE" : "1 SP" ) + "</span><div class=\"desc\">" +
				CL_RmlEsc( DF3_SKILL_NODES[n].desc ) + "</div></div>";
		}

		if ( state.rpg.skillNodes != 0ULL && !state.inCombat ) {
			html += Rml::String( "<div class=\"opt\" id=\"rpg_reset_nodes\"><span class=\"name\">" ) +
				CL_RmlEsc( CL_RmlText( "ENGINE_UI_RPG_RESET" ) ) + "</span></div>";
		}
	} else if ( page == "perks" ) {
		if ( state.inCombat ) {
			html += Rml::String( "<div class=\"rpg-combat\">" ) +
				CL_RmlEsc( CL_RmlText( "ENGINE_UI_IN_COMBAT" ) ) + "</div>";
		}
		const int used = DF3_RpgEquippedPerkCount( &state.rpg );
		html += Rml::String( "<div class=\"rpg-banner\">Active Perks: <span class=\"value\">" ) +
			va( "%i/%u", used, static_cast<unsigned>( state.rpg.perkSlotsMax ) ) + "</span>" +
			( state.rpg.perkSlotsMax < DF3_RPG_MAX_PERK_SLOTS
				? "  (4th slot unlocks at midpoint or 5 secrets)" : "" ) + "</div>";

		for ( int p = 1; p < DF3_PERK_COUNT; p++ ) {
			const bool active = DF3_RpgHasPerk( &state.rpg, p );
			const bool full = !active && ( used >= static_cast<int>( state.rpg.perkSlotsMax ) );
			html += Rml::String( "<div class=\"opt" ) +
				( active ? " rpg-active" : ( ( state.inCombat || full ) ? " disabled" : "" ) ) +
				"\" id=\"rpg_perk_" + va( "%i", p ) + "\"><span class=\"name\">" +
				CL_RmlEsc( DF3_PERK_DEFS[p].name ) + "</span><span class=\"value\">" +
				( active ? "EQUIPPED" : ( full ? "SLOTS FULL" : "EQUIP" ) ) +
				"</span><div class=\"desc\">+ " + CL_RmlEsc( DF3_PERK_DEFS[p].pros ) +
				"  <span class=\"rpg-cons\">- " + CL_RmlEsc( DF3_PERK_DEFS[p].cons ) + "</span></div></div>";
		}

		html += Rml::String( "<div class=\"rpg-sec\">" ) +
			CL_RmlEsc( CL_RmlText( "ENGINE_UI_RPG_NG_TITLE" ) ) + "</div>";
		const bool pureOn = ( state.rpg.ngFlags & DF3_NG_PURE_BLADE ) != 0;
		const bool darkOn = ( state.rpg.ngFlags & DF3_NG_DARK_REFLECTION ) != 0;
		html += Rml::String( "<div class=\"opt" ) +
			( pureOn ? " rpg-active" : ( ( !state.ngPlusUnlocked || state.inCombat ) ? " disabled" : "" ) ) +
			"\" id=\"rpg_ng_0\"><span class=\"name\">Pure Blade</span><span class=\"value\">" +
			( !state.ngPlusUnlocked ? "LOCKED" : ( pureOn ? "ON" : "OFF" ) ) +
			"</span><div class=\"desc\">Lethal mutual lightsaber combat and dismemberment without damage capping.</div></div>";
		html += Rml::String( "<div class=\"opt" ) +
			( darkOn ? " rpg-active" : ( ( !state.ngPlusUnlocked || state.inCombat ) ? " disabled" : "" ) ) +
			"\" id=\"rpg_ng_1\"><span class=\"name\">Dark Reflection</span><span class=\"value\">" +
			( !state.ngPlusUnlocked ? "LOCKED" : ( darkOn ? "ON" : "OFF" ) ) +
			"</span><div class=\"desc\">Shifts blade crystal crimson when Force alignment leans dark.</div></div>";
	} else if ( page == "workbench" ) {
		if ( !state.workbenchUnlocked ) {
			html = Rml::String( "<div class=\"rpg-banner\">" ) +
				CL_RmlEsc( CL_RmlText( "ENGINE_UI_RPG_WORKBENCH_LOCKED" ) ) + "</div>";
		} else {
			if ( state.inCombat ) {
				html += Rml::String( "<div class=\"rpg-combat\">" ) +
					CL_RmlEsc( CL_RmlText( "ENGINE_UI_IN_COMBAT" ) ) + "</div>";
			}
			const char *curHilt = Cvar_VariableString( "g_saber" );
			const char *curColor = Cvar_VariableString( "g_saber_color" );

			html += Rml::String( "<div class=\"rpg-sec\">" ) +
				CL_RmlEsc( CL_RmlText( "ENGINE_UI_HILT" ) ) + "</div>";
			const int hiltCount = CL_SaberCount();
			for ( int i = 0; i < hiltCount; i++ ) {
				const char *name = CL_SaberName( i );
				const bool active = ( Q_stricmp( curHilt, name ) == 0 );
				html += Rml::String( "<div class=\"opt" ) +
					( active ? " rpg-active" : ( state.inCombat ? " disabled" : "" ) ) +
					"\" id=\"wb_hilt_" + va( "%i", i ) + "\"><span class=\"name\">" +
					CL_RmlEsc( CL_SaberProperName( name ) ) + "</span><span class=\"value\">" +
					( active ? "ACTIVE" : "" ) + "</span></div>";
			}

			html += Rml::String( "<div class=\"rpg-sec\">" ) +
				CL_RmlEsc( CL_RmlText( "ENGINE_UI_BLADE" ) ) + "</div>";
			static const char *bladeNames[] = { "Red", "Orange", "Yellow", "Green", "Blue", "Purple" };
			static const char *bladeIds[]   = { "red", "orange", "yellow", "green", "blue", "purple" };
			for ( size_t i = 0; i < ARRAY_LEN( bladeIds ); i++ ) {
				const bool active = ( Q_stricmp( curColor, bladeIds[i] ) == 0 );
				html += Rml::String( "<div class=\"opt" ) +
					( active ? " rpg-active" : ( state.inCombat ? " disabled" : "" ) ) +
					"\" id=\"wb_blade_" + va( "%i", (int)i ) + "\"><span class=\"name\">" +
					bladeNames[i] + "</span><span class=\"value\">" +
					( active ? "ACTIVE" : "" ) + "</span></div>";
			}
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
		status->SetInnerRML( Rml::String(
			"<span class=\"name\">health</span><span class=\"value\">" ) +
			va( "%i/%i", state.health, state.maxHealth ) + "</span>"
			"<span class=\"name\">armour</span><span class=\"value\">" +
			va( "%i", state.armor ) + "</span>"
			"<span class=\"name\">force</span><span class=\"value\">" +
			va( "%i/%i", state.force, state.maxForce ) + "</span>" );
	}

	Com_Printf( "RmlUi: datapad %s, %i objective(s), %i weapon(s), %i power(s), %i item(s)\n",
		page.c_str(), state.objectiveCount, state.weaponCount,
		state.forceCount, state.inventoryCount );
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

	// A screen that declares a host for the settings list gets one.
	CL_RmlPruneDoors( doc );

	CL_RmlBuildSaves( doc );
	CL_RmlBuildDatapad( doc );
	CL_RmlBuildBinds( doc );
	CL_RmlBuildCharacter( doc );
	CL_RmlBuildFailure( doc );
	CL_RmlBuildError( doc );
	CL_RmlBuildGames( doc );

	// A VISIT STARTS HERE. The point is one point per opening of the screen,
	// so the memory of where it went is cleared when the screen opens and not
	// when the engine starts - otherwise walking out and back in would be a
	// screen that refuses to spend anything for the rest of the run.
	if ( resetForceSpent ) {
		rml_force_undo_count = 0;
	}
	CL_RmlBuildForce( doc );
	CL_RmlBuildMissions( doc );
	CL_RmlBuildMoves( doc );

	if ( doc->GetElementById( "groups" ) ) {
		CL_RmlBuildOptions( doc, "groups", UI_SET_SETTINGS, qtrue, -1 );
		rml_menu_options = qtrue;
	} else {
		rml_menu_options = qfalse;
	}

	CL_RmlCollectRows( doc );
}

#endif // DF3_RMLUI
