/*
===========================================================================
Copyright (C) 2000 - 2013, Raven Software, Inc.
Copyright (C) 2001 - 2013, Activision, Inc.
Copyright (C) 2013 - 2015, OpenJK contributors

This file is part of the OpenJK source code.

OpenJK is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as
published by the Free Software Foundation.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, see <http://www.gnu.org/licenses/>.
===========================================================================
*/

//wp_saberLoad.cpp

// Shared gamecode: this file is compiled into BOTH games, and it is one file
// rather than two copies. See claude/DF3-ARC03-Rule.md.
//
// ARC-86, AND IT IS NOT A PAIR MERGE. This file existed only in Academy; there
// was no Outcast counterpart to reconcile, so nothing here is a choice between
// two forms. It is a PROMOTION: the sabre loader becomes a capability of the
// shared gamecode, and which sabres exist stays where the owner put it - in the
// data. His words on why Outcast takes no dual sabre or staff: "it is not
// justified by the story". So the refusal lives in base_jo, which ships no
// .sab file at all, and in not one line of code.
//
// NOTHING IN OUTCAST CHANGES ON THE SCREEN. WP_SaberLoadParms reads
// ext_data/sabers/*.sab; src/game/jo's data layer has none, so the loader parses
// nothing and every sabre keeps the defaults. That is the whole of it.
//
// What Outcast needed to compile this was three things, and the compiler named
// all three.
//
// ONE. The force-power table FPTable, which parses "forceRestrict" out of a
// .sab and lived in Academy's NPC_stats.cpp. It is now in
// src/game/common/game/nametables.cpp, defined once.
//
// TWO. The animation name table. This file used to say animTableAcademy
// outright; both games already have DF3_ANIM_TABLE in their own anims.h for
// exactly this, so it says that.
//
// THREE, and it is a lock rather than a name. gentity_t::weaponModel was ONE
// handle in Outcast and an array of MAX_INHAND_WEAPONS in Academy, because a
// second sabre is a model in the off hand. The loader indexes it. Wrapping
// that index in a per-game branch would have put back the thing ARC-08 was
// spent taking out, so Outcast's scalar became an array of two: same shape,
// same code, and slot 1 simply never written in a game that ships no second
// sabre. It costs four bytes an entity in the save and one format bump, 12 to
// 13.
//
// Everything else was already shared - saber_styles_t and the SS_ enumerators
// in src/core/q_shared.h, and saber[], dualSabers and saberStylesKnown in
// playerState_t since ARC-08.
//
// AND IT SUPERSEDES SOMETHING OF MINE. ARC-08 gave Outcast
// WP_SaberInitSingleBlade, a dozen lines that set numBlades to 1 so the shared
// methods could see the blade at all. WP_SaberSetDefaults below does that and
// the rest properly, for both games, so the stopgap is gone.
#include "core/q_shared.h"
#include "core/saber_catalog.h"
#include "sim/g_local.h"
#include "sim/wp_saber.h"
#include "cgame/cg_local.h"

extern qboolean G_ParseLiteral( const char **data, const char *string );
extern saber_colors_t TranslateSaberColor( const char *name );
extern qboolean PM_SaberInStart( int move );
extern qboolean PM_SaberInTransition( int move );
extern qboolean PM_SaberInAttack( int move );

extern stringID_table_t FPTable[];

static df3::saber::Catalog s_saberCatalog;

void Saber_SithSwordPrecache( void )
{//*SIGH* special sounds used by the sith sword
	int i;
	for ( i = 1; i < 5; i++ )
	{
		G_SoundIndex( va( "sound/weapons/sword/stab%d.wav", i ) );
	}
	for ( i = 1; i < 5; i++ )
	{
		G_SoundIndex( va( "sound/weapons/sword/swing%d.wav", i ) );
	}
	for ( i = 1; i < 7; i++ )
	{
		G_SoundIndex( va( "sound/weapons/sword/fall%d.wav", i ) );
	}
	/*
	for ( i = 1; i < 4; i++ )
	{
		G_SoundIndex( va( "sound/weapons/sword/spin%d.wav", i ) );
	}
	*/
}

stringID_table_t SaberTable[] =
{
	ENUM2STRING(SABER_NONE),
	ENUM2STRING(SABER_SINGLE),
	ENUM2STRING(SABER_STAFF),
	ENUM2STRING(SABER_BROAD),
	ENUM2STRING(SABER_PRONG),
	ENUM2STRING(SABER_DAGGER),
	ENUM2STRING(SABER_ARC),
	ENUM2STRING(SABER_SAI),
	ENUM2STRING(SABER_CLAW),
	ENUM2STRING(SABER_LANCE),
	ENUM2STRING(SABER_STAR),
	ENUM2STRING(SABER_TRIDENT),
	ENUM2STRING(SABER_SITH_SWORD),
	{ "",	-1 }
};

stringID_table_t SaberMoveTable[] =
{
	ENUM2STRING(LS_NONE),
	// Attacks
	ENUM2STRING(LS_A_TL2BR),
	ENUM2STRING(LS_A_L2R),
	ENUM2STRING(LS_A_BL2TR),
	ENUM2STRING(LS_A_BR2TL),
	ENUM2STRING(LS_A_R2L),
	ENUM2STRING(LS_A_TR2BL),
	ENUM2STRING(LS_A_T2B),
	ENUM2STRING(LS_A_BACKSTAB),
	ENUM2STRING(LS_A_BACK),
	ENUM2STRING(LS_A_BACK_CR),
	ENUM2STRING(LS_ROLL_STAB),
	ENUM2STRING(LS_A_LUNGE),
	ENUM2STRING(LS_A_JUMP_T__B_),
	ENUM2STRING(LS_A_FLIP_STAB),
	ENUM2STRING(LS_A_FLIP_SLASH),
	ENUM2STRING(LS_JUMPATTACK_DUAL),
	ENUM2STRING(LS_JUMPATTACK_ARIAL_LEFT),
	ENUM2STRING(LS_JUMPATTACK_ARIAL_RIGHT),
	ENUM2STRING(LS_JUMPATTACK_CART_LEFT),
	ENUM2STRING(LS_JUMPATTACK_CART_RIGHT),
	ENUM2STRING(LS_JUMPATTACK_STAFF_LEFT),
	ENUM2STRING(LS_JUMPATTACK_STAFF_RIGHT),
	ENUM2STRING(LS_BUTTERFLY_LEFT),
	ENUM2STRING(LS_BUTTERFLY_RIGHT),
	ENUM2STRING(LS_A_BACKFLIP_ATK),
	ENUM2STRING(LS_SPINATTACK_DUAL),
	ENUM2STRING(LS_SPINATTACK),
	ENUM2STRING(LS_LEAP_ATTACK),
	ENUM2STRING(LS_SWOOP_ATTACK_RIGHT),
	ENUM2STRING(LS_SWOOP_ATTACK_LEFT),
	ENUM2STRING(LS_TAUNTAUN_ATTACK_RIGHT),
	ENUM2STRING(LS_TAUNTAUN_ATTACK_LEFT),
	ENUM2STRING(LS_KICK_F),
	ENUM2STRING(LS_KICK_B),
	ENUM2STRING(LS_KICK_R),
	ENUM2STRING(LS_KICK_L),
	ENUM2STRING(LS_KICK_S),
	ENUM2STRING(LS_KICK_BF),
	ENUM2STRING(LS_KICK_RL),
	ENUM2STRING(LS_KICK_F_AIR),
	ENUM2STRING(LS_KICK_B_AIR),
	ENUM2STRING(LS_KICK_R_AIR),
	ENUM2STRING(LS_KICK_L_AIR),
	ENUM2STRING(LS_STABDOWN),
	ENUM2STRING(LS_STABDOWN_STAFF),
	ENUM2STRING(LS_STABDOWN_DUAL),
	ENUM2STRING(LS_DUAL_SPIN_PROTECT),
	ENUM2STRING(LS_STAFF_SOULCAL),
	ENUM2STRING(LS_A1_SPECIAL),
	ENUM2STRING(LS_A2_SPECIAL),
	ENUM2STRING(LS_A3_SPECIAL),
	ENUM2STRING(LS_UPSIDE_DOWN_ATTACK),
	ENUM2STRING(LS_PULL_ATTACK_STAB),
	ENUM2STRING(LS_PULL_ATTACK_SWING),
	ENUM2STRING(LS_SPINATTACK_ALORA),
	ENUM2STRING(LS_DUAL_FB),
	ENUM2STRING(LS_DUAL_LR),
	ENUM2STRING(LS_HILT_BASH),
	{ "",	-1 }
};


saber_styles_t TranslateSaberStyle( const char *name ) {
	if ( !Q_stricmp( name, "fast" ) )		return SS_FAST;
	if ( !Q_stricmp( name, "medium" ) ) 	return SS_MEDIUM;
	if ( !Q_stricmp( name, "strong" ) ) 	return SS_STRONG;
	if ( !Q_stricmp( name, "desann" ) ) 	return SS_DESANN;
	if ( !Q_stricmp( name, "tavion" ) ) 	return SS_TAVION;
	if ( !Q_stricmp( name, "dual" ) )		return SS_DUAL;
	if ( !Q_stricmp( name, "staff" ) )		return SS_STAFF;

	return SS_NONE;
}

void WP_SaberFreeStrings( saberInfo_t &saber ) {
	if ( saber.name && gi.bIsFromZone( saber.name, TAG_G_ALLOC ) ) {
		gi.Free( saber.name );
		saber.name = NULL;
	}
	if ( saber.fullName && gi.bIsFromZone( saber.fullName, TAG_G_ALLOC ) ) {
		gi.Free( saber.fullName );
		saber.fullName = NULL;
	}
	if ( saber.model && gi.bIsFromZone( saber.model, TAG_G_ALLOC ) ) {
		gi.Free( saber.model );
		saber.model = NULL;
	}
	if ( saber.skin && gi.bIsFromZone( saber.skin, TAG_G_ALLOC ) ) {
		gi.Free( saber.skin );
		saber.skin = NULL;
	}
	if ( saber.brokenSaber1 && gi.bIsFromZone( saber.brokenSaber1, TAG_G_ALLOC ) ) {
		gi.Free( saber.brokenSaber1 );
		saber.brokenSaber1 = NULL;
	}
	if ( saber.brokenSaber2 && gi.bIsFromZone( saber.brokenSaber2, TAG_G_ALLOC ) ) {
		gi.Free( saber.brokenSaber2 );
		saber.brokenSaber2 = NULL;
	}
}

qboolean WP_SaberBladeUseSecondBladeStyle( saberInfo_t *saber, int bladeNum ) {
	if ( saber
		&& saber->bladeStyle2Start > 0
		&& bladeNum >= saber->bladeStyle2Start )
		return qtrue;

	return qfalse;
}

qboolean WP_SaberBladeDoTransitionDamage( saberInfo_t *saber, int bladeNum ) {
	//use first blade style for this blade
	if ( !WP_SaberBladeUseSecondBladeStyle( saber, bladeNum ) && (saber->saberFlags2 & SFL2_TRANSITION_DAMAGE) )
		return qtrue;

	//use second blade style for this blade
	else if ( WP_SaberBladeUseSecondBladeStyle( saber, bladeNum ) && (saber->saberFlags2 & SFL2_TRANSITION_DAMAGE2) )
		return qtrue;

	return qfalse;
}

// WHICH STYLES THE SABRE-OFFENCE LADDER ITSELF GRANTS - ARC-88, and it exists
// because the two games answer "how do you come to know a style" differently.
//
// Academy hands styles out as DATA: a .sab file's stylesLearned, the
// g_fighting_style cvar at spawn, the addsaberstyle console command, and a
// fallback of SS_MEDIUM for anyone holding a sabre with no style at all. It
// keeps the answer in playerState_t::saberStylesKnown and reads that.
//
// Outcast never wrote that field. It gated the styles straight off
// forcePowerLevel[FP_SABER_OFFENSE] inside the cycle command, and it could do
// that without saying so because the two enumerations line up exactly:
// FORCE_LEVEL_1 is 1 and SS_FAST is 1, FORCE_LEVEL_5 is 5 and SS_TAVION is 5.
// So its "wrap around at your offence level" was reading a force level as a
// style number.
//
// This turns that gate into a mask, so the shared cycle can ask both games the
// same question. The owner's decision of 15 September; his words on the shape
// of it were that the ladder is where Outcast's answer comes from.
//
// THE LADDER IS REPRODUCED EXACTLY, ODDITIES AND ALL, because the point is that
// nothing changes on screen:
//   level 0 - FAST only. Outcast fell into its "level 3" branch here and wrapped
//             to FORCE_LEVEL_1, so a player with no sabre skill at all got the
//             fast style. Nobody reaches it holding a sabre; it is kept because
//             a rewrite that quietly fixes what it was asked to preserve is not
//             a rewrite anyone can check.
//   level 1 - MEDIUM only, which is what the first branch forced.
//   level 2 - FAST and MEDIUM.
//   level 3 and up - everything from FAST up to the level, which is how the
//             cheat setSaberOffense 5 reaches Desann and Tavion.
int WP_SaberStylesFromSaberOffense( const playerState_t *ps )
{
	const int level = ps->forcePowerLevel[FP_SABER_OFFENSE];

	if ( level <= FORCE_LEVEL_0 )
	{
		return (1<<SS_FAST);
	}
	if ( level == FORCE_LEVEL_1 )
	{
		return (1<<SS_MEDIUM);
	}

	int styles = 0;
	for ( int style = SS_FAST; style <= level && style <= SS_TAVION; style++ )
	{
		styles |= (1<<style);
	}
	return styles;
}

qboolean WP_UseFirstValidSaberStyle( gentity_t *ent, int *saberAnimLevel )
{
	if ( ent && ent->client )
	{
		qboolean styleInvalid = qfalse;
		int	validStyles = 0, styleNum;

		//initially, all styles are valid
		for ( styleNum = SS_NONE+1; styleNum < SS_NUM_SABER_STYLES; styleNum++ )
		{
			validStyles |= (1<<styleNum);
		}

		if ( ent->client->ps.saber[0].Active()
			&& ent->client->ps.saber[0].stylesForbidden )
		{
			if ( (ent->client->ps.saber[0].stylesForbidden&(1<<*saberAnimLevel)) )
			{//not a valid style for first saber!
				styleInvalid = qtrue;
				validStyles &= ~ent->client->ps.saber[0].stylesForbidden;
			}
		}
		if ( ent->client->ps.dualSabers )
		{//check second saber, too
			if ( ent->client->ps.saber[1].Active()
				&& ent->client->ps.saber[1].stylesForbidden )
			{
				if ( (ent->client->ps.saber[1].stylesForbidden&(1<<*saberAnimLevel)) )
				{//not a valid style for second saber!
					styleInvalid = qtrue;
					//only the ones both sabers allow is valid
					validStyles &= ~ent->client->ps.saber[1].stylesForbidden;
				}
			}
			else
			{//can't use dual style if not using 2 sabers
				validStyles &= ~(1<<SS_DUAL);
			}
		}
		else
		{//can't use dual style if not using 2 sabers
			validStyles &= ~(1<<SS_DUAL);
			if( *saberAnimLevel == SS_DUAL )		// saber style switch bug fixed --eez
			{
				styleInvalid = qtrue;
			}
		}
		if ( styleInvalid && validStyles )
		{//using an invalid style and have at least one valid style to use, so switch to it
			for ( styleNum = SS_NONE+1; styleNum < SS_NUM_SABER_STYLES; styleNum++ )
			{
				if ( (validStyles&(1<<styleNum)) )
				{
					*saberAnimLevel = styleNum;
					return qtrue;
				}
			}
		}
	}
	return qfalse;
}

qboolean WP_SaberStyleValidForSaber( gentity_t *ent, int saberAnimLevel )
{
	if ( ent && ent->client )
	{
		if ( ent->client->ps.saber[0].Active()
			&& ent->client->ps.saber[0].stylesForbidden )
		{
			if ( (ent->client->ps.saber[0].stylesForbidden&(1<<saberAnimLevel)) )
			{//not a valid style for first saber!
				return qfalse;
			}
		}
		if ( ent->client->ps.dualSabers )
		{//check second saber, too
			if ( ent->client->ps.saber[1].Active() )
			{
                if ( ent->client->ps.saber[1].stylesForbidden )
				{
					if ( (ent->client->ps.saber[1].stylesForbidden&(1<<saberAnimLevel)) )
					{//not a valid style for second saber!
						return qfalse;
					}
				}

				//now: if using dual sabers, only dual and tavion (if given with this saber) are allowed
				if ( saberAnimLevel != SS_DUAL )
				{//dual is okay
					if ( saberAnimLevel != SS_TAVION )
					{//tavion might be okay, all others are not
						return qfalse;
					}
					else
					{//see if "tavion" style is okay
						if ( ent->client->ps.saber[0].Active()
							&& (ent->client->ps.saber[0].stylesLearned&(1<<SS_TAVION)) )
						{//okay to use tavion style, first saber gave it to us
						}
						else if ( (ent->client->ps.saber[1].stylesLearned&(1<<SS_TAVION)) )
						{//okay to use tavion style, second saber gave it to us
						}
						else
						{//tavion style is not allowed because neither of the sabers we're using gave it to us (I know, doesn't quite make sense, but...)
							return qfalse;
						}
					}
				}
			}
			else if ( saberAnimLevel == SS_DUAL )
			{//can't use dual style if not using dualSabers
				return qfalse;
			}
		}
		else if ( saberAnimLevel == SS_DUAL )
		{//can't use dual style if not using dualSabers
			return qfalse;
		}
	}
	return qtrue;
}

qboolean WP_SaberCanTurnOffSomeBlades( saberInfo_t *saber )
{
	if ( saber->bladeStyle2Start > 0
		&& saber->numBlades > saber->bladeStyle2Start )
	{
		if ( (saber->saberFlags2&SFL2_NO_MANUAL_DEACTIVATE)
			&& (saber->saberFlags2&SFL2_NO_MANUAL_DEACTIVATE2) )
		{//all blades are always on
			return qfalse;
		}
	}
	else
	{
		if ( (saber->saberFlags2&SFL2_NO_MANUAL_DEACTIVATE) )
		{//all blades are always on
			return qfalse;
		}
	}
	//you can turn some off
	return qtrue;
}

// The default argument lives on the DECLARATION in shared wp_saber.h, not here.
// Giving it in both places is an error, and it is the error that made lane a50
// red once - see CG_Chunks.
void WP_SaberSetDefaults( saberInfo_t *saber, qboolean setColors )
{
	//Set defaults so that, if it fails, there's at least something there
	saber->name = NULL;
	saber->fullName = NULL;
	for ( int i = 0; i < MAX_BLADES; i++ )
	{
		if ( setColors )
		{
			saber->blade[i].color = SABER_RED;
		}
		saber->blade[i].radius = SABER_RADIUS_STANDARD;
		saber->blade[i].lengthMax = 32;
	}
	saber->model = "models/weapons2/saber_reborn/saber_w.glm";
	saber->skin = NULL;
	saber->soundOn = G_SoundIndex( "sound/weapons/saber/enemy_saber_on.wav" );
	saber->soundLoop = G_SoundIndex( "sound/weapons/saber/saberhum3.wav" );
	saber->soundOff = G_SoundIndex( "sound/weapons/saber/enemy_saber_off.wav" );
	saber->numBlades = 1;
	saber->type = SABER_SINGLE;
	saber->stylesLearned = 0;
	saber->stylesForbidden = 0;
	saber->maxChain = 0;//0 = use default behavior
	saber->forceRestrictions = 0;
	saber->lockBonus = 0;
	saber->parryBonus = 0;
	saber->breakParryBonus = 0;
	saber->breakParryBonus2 = 0;
	saber->disarmBonus = 0;
	saber->disarmBonus2 = 0;
	saber->singleBladeStyle = SS_NONE;//makes it so that you use a different style if you only have the first blade active
	saber->brokenSaber1 = NULL;//if saber is actually hit by another saber, it can be cut in half/broken and will be replaced with this saber in your right hand
	saber->brokenSaber2 = NULL;//if saber is actually hit by another saber, it can be cut in half/broken and will be replaced with this saber in your left hand
//===NEW========================================================================================
	//these values are global to the saber, like all of the ones above
	saber->saberFlags = 0;					//see all the SFL_ flags
	saber->saberFlags2 = 0;					//see all the SFL2_ flags
	saber->spinSound = 0;					//none - if set, plays this sound as it spins when thrown
	saber->swingSound[0] = 0;				//none - if set, plays one of these 3 sounds when swung during an attack - NOTE: must provide all 3!!!
	saber->swingSound[1] = 0;				//none - if set, plays one of these 3 sounds when swung during an attack - NOTE: must provide all 3!!!
	saber->swingSound[2] = 0;				//none - if set, plays one of these 3 sounds when swung during an attack - NOTE: must provide all 3!!!
	saber->fallSound[0] = 0;				//none - if set, plays one of these 3 sounds when weapon falls to the ground - NOTE: must provide all 3!!!
	saber->fallSound[1] = 0;				//none - if set, plays one of these 3 sounds when weapon falls to the ground - NOTE: must provide all 3!!!
	saber->fallSound[2] = 0;				//none - if set, plays one of these 3 sounds when weapon falls to the ground - NOTE: must provide all 3!!!

	//done in game (server-side code)
	saber->moveSpeedScale = 1.0f;				//1.0 - you move faster/slower when using this saber
	saber->animSpeedScale = 1.0f;				//1.0 - plays normal attack animations faster/slower

	saber->kataMove = LS_INVALID;				//LS_INVALID - if set, player will execute this move when they press both attack buttons at the same time
	saber->lungeAtkMove = LS_INVALID;			//LS_INVALID - if set, player will execute this move when they crouch+fwd+attack
	saber->jumpAtkUpMove = LS_INVALID;			//LS_INVALID - if set, player will execute this move when they jump+attack
	saber->jumpAtkFwdMove = LS_INVALID;			//LS_INVALID - if set, player will execute this move when they jump+fwd+attack
	saber->jumpAtkBackMove = LS_INVALID;		//LS_INVALID - if set, player will execute this move when they jump+back+attack
	saber->jumpAtkRightMove = LS_INVALID;		//LS_INVALID - if set, player will execute this move when they jump+rightattack
	saber->jumpAtkLeftMove = LS_INVALID;		//LS_INVALID - if set, player will execute this move when they jump+left+attack
	saber->readyAnim = -1;						//-1 - anim to use when standing idle
	saber->drawAnim = -1;						//-1 - anim to use when drawing weapon
	saber->putawayAnim = -1;					//-1 - anim to use when putting weapon away
	saber->tauntAnim = -1;						//-1 - anim to use when hit "taunt"
	saber->bowAnim = -1;						//-1 - anim to use when hit "bow"
	saber->meditateAnim = -1;					//-1 - anim to use when hit "meditate"
	saber->flourishAnim = -1;					//-1 - anim to use when hit "flourish"
	saber->gloatAnim = -1;						//-1 - anim to use when hit "gloat"

	//***NOTE: you can only have a maximum of 2 "styles" of blades, so this next value, "bladeStyle2Start" is the number of the first blade to use these value on... all blades before this use the normal values above, all blades at and after this number use the secondary values below***
	saber->bladeStyle2Start = 0;			//0 - if set, blades from this number and higher use the following values (otherwise, they use the normal values already set)

	//***The following can be different for the extra blades - not setting them individually defaults them to the value for the whole saber (and first blade)***

	//===PRIMARY BLADES=====================
	//done in cgame (client-side code)
	saber->trailStyle = 0;					//0 - default (0) is normal, 1 is a motion blur and 2 is no trail at all (good for real-sword type mods)
	saber->g2MarksShader[0]=0;				//none - if set, the game will use this shader for marks on enemies instead of the default "gfx/damage/saberglowmark"
	saber->g2WeaponMarkShader[0]=0;			//none - if set, the game will ry to project this shader onto the weapon when it damages a person (good for a blood splatter on the weapon)
	//saber->bladeShader = 0;				//none - if set, overrides the shader used for the saber blade?
	//saber->trailShader = 0;				//none - if set, overrides the shader used for the saber trail?
	saber->hitSound[0] = 0;					//none - if set, plays one of these 3 sounds when saber hits a person - NOTE: must provide all 3!!!
	saber->hitSound[1] = 0;					//none - if set, plays one of these 3 sounds when saber hits a person - NOTE: must provide all 3!!!
	saber->hitSound[2] = 0;					//none - if set, plays one of these 3 sounds when saber hits a person - NOTE: must provide all 3!!!
	saber->blockSound[0] = 0;				//none - if set, plays one of these 3 sounds when saber/sword hits another saber/sword - NOTE: must provide all 3!!!
	saber->blockSound[1] = 0;				//none - if set, plays one of these 3 sounds when saber/sword hits another saber/sword - NOTE: must provide all 3!!!
	saber->blockSound[2] = 0;				//none - if set, plays one of these 3 sounds when saber/sword hits another saber/sword - NOTE: must provide all 3!!!
	saber->bounceSound[0] = 0;				//none - if set, plays one of these 3 sounds when saber/sword hits a wall and bounces off (must set bounceOnWall to 1 to use these sounds) - NOTE: must provide all 3!!!
	saber->bounceSound[1] = 0;				//none - if set, plays one of these 3 sounds when saber/sword hits a wall and bounces off (must set bounceOnWall to 1 to use these sounds) - NOTE: must provide all 3!!!
	saber->bounceSound[2] = 0;				//none - if set, plays one of these 3 sounds when saber/sword hits a wall and bounces off (must set bounceOnWall to 1 to use these sounds) - NOTE: must provide all 3!!!
	saber->blockEffect = 0;					//none - if set, plays this effect when the saber/sword hits another saber/sword (instead of "saber/saber_block.efx")
	saber->hitPersonEffect = 0;				//none - if set, plays this effect when the saber/sword hits a person (instead of "saber/blood_sparks_mp.efx")
	saber->hitOtherEffect = 0;				//none - if set, plays this effect when the saber/sword hits something else damagable (instead of "saber/saber_cut.efx")
	saber->bladeEffect = 0;					//none - if set, plays this effect at the blade tag

	//done in game (server-side code)
	saber->knockbackScale = 0;				//0 - if non-zero, uses damage done to calculate an appropriate amount of knockback
	saber->damageScale = 1.0f;				//1 - scale up or down the damage done by the saber
	saber->splashRadius = 0.0f;				//0 - radius of splashDamage
	saber->splashDamage = 0;				//0 - amount of splashDamage, 100% at a distance of 0, 0% at a distance = splashRadius
	saber->splashKnockback = 0.0f;			//0 - amount of splashKnockback, 100% at a distance of 0, 0% at a distance = splashRadius

	//===SECONDARY BLADES===================
	//done in cgame (client-side code)
	saber->trailStyle2 = 0;					//0 - default (0) is normal, 1 is a motion blur and 2 is no trail at all (good for real-sword type mods)
	saber->g2MarksShader2[0]=0;				//none - if set, the game will use this shader for marks on enemies instead of the default "gfx/damage/saberglowmark"
	saber->g2WeaponMarkShader2[0]=0;		//none - if set, the game will ry to project this shader onto the weapon when it damages a person (good for a blood splatter on the weapon)
	//saber->bladeShader = 0;				//none - if set, overrides the shader used for the saber blade?
	//saber->trailShader = 0;				//none - if set, overrides the shader used for the saber trail?
	saber->hit2Sound[0] = 0;					//none - if set, plays one of these 3 sounds when saber hits a person - NOTE: must provide all 3!!!
	saber->hit2Sound[1] = 0;					//none - if set, plays one of these 3 sounds when saber hits a person - NOTE: must provide all 3!!!
	saber->hit2Sound[2] = 0;					//none - if set, plays one of these 3 sounds when saber hits a person - NOTE: must provide all 3!!!
	saber->block2Sound[0] = 0;				//none - if set, plays one of these 3 sounds when saber/sword hits another saber/sword - NOTE: must provide all 3!!!
	saber->block2Sound[1] = 0;				//none - if set, plays one of these 3 sounds when saber/sword hits another saber/sword - NOTE: must provide all 3!!!
	saber->block2Sound[2] = 0;				//none - if set, plays one of these 3 sounds when saber/sword hits another saber/sword - NOTE: must provide all 3!!!
	saber->bounce2Sound[0] = 0;				//none - if set, plays one of these 3 sounds when saber/sword hits a wall and bounces off (must set bounceOnWall to 1 to use these sounds) - NOTE: must provide all 3!!!
	saber->bounce2Sound[1] = 0;				//none - if set, plays one of these 3 sounds when saber/sword hits a wall and bounces off (must set bounceOnWall to 1 to use these sounds) - NOTE: must provide all 3!!!
	saber->bounce2Sound[2] = 0;				//none - if set, plays one of these 3 sounds when saber/sword hits a wall and bounces off (must set bounceOnWall to 1 to use these sounds) - NOTE: must provide all 3!!!
	saber->blockEffect2 = 0;					//none - if set, plays this effect when the saber/sword hits another saber/sword (instead of "saber/saber_block.efx")
	saber->hitPersonEffect2 = 0;				//none - if set, plays this effect when the saber/sword hits a person (instead of "saber/blood_sparks_mp.efx")
	saber->hitOtherEffect2 = 0;				//none - if set, plays this effect when the saber/sword hits something else damagable (instead of "saber/saber_cut.efx")
	saber->bladeEffect2 = 0;				//none - if set, plays this effect at the blade tag

	//done in game (server-side code)
	saber->knockbackScale2 = 0;				//0 - if non-zero, uses damage done to calculate an appropriate amount of knockback
	saber->damageScale2 = 1.0f;				//1 - scale up or down the damage done by the saber
	saber->splashRadius2 = 0.0f;				//0 - radius of splashDamage
	saber->splashDamage2 = 0;				//0 - amount of splashDamage, 100% at a distance of 0, 0% at a distance = splashRadius
	saber->splashKnockback2 = 0.0f;			//0 - amount of splashKnockback, 100% at a distance of 0, 0% at a distance = splashRadius
//=========================================================================================================================================
}

void WP_ResetSaberLoadState( void ) {
	s_saberCatalog.Clear();
}

static void Saber_ApplyStyleList( saberInfo_t *saber, const std::string &list, bool isAllowed ) {
	if ( list.empty() ) {
		return;
	}
	const char *p = list.c_str();
	std::vector<int> styles;
	while ( *p ) {
		while ( *p == ' ' || *p == '\t' || *p == ',' ) ++p;
		if ( !*p ) break;
		const char *start = p;
		while ( *p && *p != ' ' && *p != '\t' && *p != ',' ) ++p;
		std::string tok( start, (size_t)( p - start ) );
		const int st = TranslateSaberStyle( tok.c_str() );
		if ( st > SS_NONE && st < SS_NUM_SABER_STYLES ) {
			styles.push_back( st );
		}
	}
	if ( styles.empty() ) {
		return;
	}
	if ( isAllowed ) {
		if ( styles.size() == 1 ) {
			// Single style in styles_allowed matches legacy saberStyle semantics:
			// learn this style and forbid all others.
			const int st = styles[0];
			saber->stylesLearned = ( 1 << st );
			saber->stylesForbidden = 0;
			for ( int sn = SS_NONE + 1; sn < SS_NUM_SABER_STYLES; ++sn ) {
				if ( sn != st ) {
					saber->stylesForbidden |= ( 1 << sn );
				}
			}
		} else {
			for ( int st : styles ) {
				saber->stylesLearned |= ( 1 << st );
			}
		}
	} else {
		for ( int st : styles ) {
			saber->stylesForbidden |= ( 1 << st );
		}
	}
}

qboolean WP_SaberParseParms( const char *SaberName, saberInfo_t *saber, qboolean setColors )
{
	if ( !saber ) {
		return qfalse;
	}

	WP_SaberSetDefaults( saber, setColors );

	if ( !VALIDSTRING( SaberName ) ) {
		return qfalse;
	}

	const df3::saber::SaberDef *def = s_saberCatalog.Find( SaberName );
	if ( !def ) {
		return qfalse;
	}

	saber->name = G_NewString( def->id.c_str() );
	if ( !def->name.empty() ) {
		saber->fullName = G_NewString( def->name.c_str() );
	}
	if ( !def->type.empty() ) {
		const int st = df3::saber::ParseSaberTypeId( def->type.c_str() );
		if ( st >= SABER_SINGLE && st < NUM_SABERS ) {
			saber->type = (saberType_t)st;
		}
	}
	if ( !def->model.empty() && Q_stricmp( def->model.c_str(), "none" ) != 0 ) {
		saber->model = G_NewString( def->model.c_str() );
	}
	if ( !def->customSkin.empty() ) {
		saber->skin = G_NewString( def->customSkin.c_str() );
	}
	if ( !def->soundOn.empty() ) {
		saber->soundOn = G_SoundIndex( def->soundOn.c_str() );
	}
	if ( !def->soundLoop.empty() ) {
		saber->soundLoop = G_SoundIndex( def->soundLoop.c_str() );
	}
	if ( !def->soundOff.empty() ) {
		saber->soundOff = G_SoundIndex( def->soundOff.c_str() );
	}

	saber->numBlades = Com_Clampi( 1, MAX_BLADES, def->numBlades );
	for ( int i = 0; i < MAX_BLADES; ++i ) {
		saber->blade[i].lengthMax = def->bladeLength[i];
		saber->blade[i].radius = def->bladeRadius[i];
		if ( setColors && !def->bladeColor[i].empty() ) {
			saber->blade[i].color = TranslateSaberColor( def->bladeColor[i].c_str() );
		}
	}
	if ( !def->bladeShown[0] ) {
		saber->saberFlags2 |= SFL2_NO_BLADE;
	}
	for ( int i = 1; i < MAX_BLADES; ++i ) {
		if ( !def->bladeShown[i] ) {
			saber->saberFlags2 |= SFL2_NO_BLADE2;
			break;
		}
	}

	Saber_ApplyStyleList( saber, def->stylesAllowed, true );
	Saber_ApplyStyleList( saber, def->stylesForbidden, false );
	if ( !def->singleBladeStyle.empty() ) {
		saber->singleBladeStyle = TranslateSaberStyle( def->singleBladeStyle.c_str() );
	}
	if ( !def->brokenSaber1.empty() && Q_stricmp( def->brokenSaber1.c_str(), "none" ) != 0 ) {
		saber->brokenSaber1 = G_NewString( def->brokenSaber1.c_str() );
	}
	if ( !def->brokenSaber2.empty() && Q_stricmp( def->brokenSaber2.c_str(), "none" ) != 0 ) {
		saber->brokenSaber2 = G_NewString( def->brokenSaber2.c_str() );
	}

	saber->maxChain = def->maxChain;
	saber->lockBonus = def->lockBonus;
	saber->parryBonus = def->parryBonus;
	saber->breakParryBonus = def->breakParryBonus;
	saber->disarmBonus = def->disarmBonus;
	saber->damageScale = def->damageScale;
	saber->knockbackScale = def->knockbackScale;

	if ( def->hasLockable && !def->lockable ) saber->saberFlags |= SFL_NOT_LOCKABLE;
	if ( def->hasThrowable && !def->throwable ) saber->saberFlags |= SFL_NOT_THROWABLE;
	if ( def->hasDisarmable && !def->disarmable ) saber->saberFlags |= SFL_NOT_DISARMABLE;
	if ( def->hasBlocking && !def->blocking ) saber->saberFlags |= SFL_NOT_ACTIVE_BLOCKING;
	if ( def->hasTwoHanded && def->twoHanded ) saber->saberFlags |= SFL_TWO_HANDED;
	if ( def->hasSingleBladeThrowable && def->singleBladeThrowable ) {
		saber->saberFlags |= SFL_SINGLE_BLADE_THROWABLE;
	}

	if ( saber->type == SABER_SITH_SWORD ) {
		Saber_SithSwordPrecache();
	}
	return qtrue;
}

//SABER INITIALIZATION======================================================================

// ARC-86, AND THIS PAIR IS A PAIR MERGE even though the file around it is not.
// Both games had these two functions in their own wp_saber.cpp. Academy's form
// wins, for the usual reason: it is the same function with the two things that
// were hardcoded in Outcast turned into arguments - WHICH BOLT and WHICH SLOT -
// and a game that only ever passes the right hand and slot 0 loses nothing by
// saying so out loud. They live here rather than in wp_saber.cpp because the
// sabre's models are what the .sab file names, and WP_SetSaber below calls
// straight into them.
//
// THREE REAL DIFFERENCES WERE DECIDED RATHER THAN NOTICED:
//
// ONE, Academy refuses a boltNum of -1 and a weaponNum outside the array.
// Outcast had neither guard because it had neither argument. Kept: with the
// arguments there, the guards are what makes them safe.
//
// TWO, Academy asks G_ModelIndex FIRST and does nothing if the model is not
// there; Outcast registered whatever came back. Kept Academy's, because index
// 0 is a valid handle and attaching it puts SOME model in the hand.
//
// THREE, and this one goes the OTHER way. Outcast matched ".md3", "_w" and
// "noweap" with Q_stristr, case-insensitively; Academy used strstr. Outcast's
// is kept for BOTH, and it is the one place here where Academy does not win.
// The reason is FIX-54: this tree has already been bitten by a name whose case
// was not what the code expected, and a case-sensitive match here does not
// fail loudly - it silently skips appending "_w" and ".glm" and then looks for
// a model nobody will ever ship. Matching more spellings cannot be wrong in a
// search for a known suffix.
void G_CreateG2AttachedWeaponModel( gentity_t *ent, const char *psWeaponModel, int boltNum, int weaponNum )
{
	if (!psWeaponModel)
	{
		assert (psWeaponModel);
		return;
	}
	if ( ent->playerModel == -1 )
	{
		return;
	}
	if ( boltNum == -1 )
	{
		return;
	}

	if ( ent && ent->client && ent->client->NPC_class == CLASS_GALAKMECH )
	{//hack for galakmech, no weaponmodel
		ent->weaponModel[0] = ent->weaponModel[1] = -1;
		return;
	}
	if ( weaponNum < 0 || weaponNum >= MAX_INHAND_WEAPONS )
	{
		return;
	}
	char weaponModel[MAX_QPATH];

	Q_strncpyz(weaponModel, psWeaponModel, sizeof(weaponModel));
	if (char *spot = (char *)Q_stristr(weaponModel, ".md3") ) {
		*spot = 0;
		spot = (char *)Q_stristr(weaponModel, "_w");//i'm using the in view weapon array instead of scanning the item list, so put the _w back on
		if (!spot&&!Q_stristr(weaponModel, "noweap"))
		{
			Q_strcat(weaponModel, sizeof(weaponModel), "_w");
		}
		Q_strcat(weaponModel, sizeof(weaponModel), ".glm");	//and change to ghoul2
	}

	// give us a saber model
	int wModelIndex = G_ModelIndex( weaponModel );
	if ( wModelIndex )
	{
		ent->weaponModel[weaponNum] = gi.G2API_InitGhoul2Model(ent->ghoul2, weaponModel, wModelIndex, NULL_HANDLE, NULL_HANDLE, 0, 0 );
		if ( ent->weaponModel[weaponNum] != -1 )
		{
			// attach it to the hand
			gi.G2API_AttachG2Model(&ent->ghoul2[ent->weaponModel[weaponNum]], &ent->ghoul2[ent->playerModel],
						boltNum, ent->playerModel);
			// set up a bolt on the end so we can get where the sabre muzzle is - we can assume this is always bolt 0
			gi.G2API_AddBolt(&ent->ghoul2[ent->weaponModel[weaponNum]], "*flash");
	  		//gi.G2API_SetLodBias( &ent->ghoul2[ent->weaponModel[weaponNum]], 0 );
		}
	}

}

// The other half of the pair above: both games take the hand-held models off
// an entity through this, the vehicle code among them.
void G_RemoveWeaponModels( gentity_t *ent )
{
	if ( ent->ghoul2.size() )
	{
		if ( ent->weaponModel[0] > 0 )
		{
			gi.G2API_RemoveGhoul2Model( ent->ghoul2, ent->weaponModel[0] );
			ent->weaponModel[0] = -1;
		}
		if ( ent->weaponModel[1] > 0 )
		{
			gi.G2API_RemoveGhoul2Model( ent->ghoul2, ent->weaponModel[1] );
			ent->weaponModel[1] = -1;
		}
	}
}

// ARC-86, and it is a PROMOTION like the file around it. Only Academy had this
// function; Outcast does the same work inline in WP_SaberInitBladeData and only
// ONCE, when the sabre entity is first spawned. Academy's is the same code able
// to run AGAIN - when a sabre is swapped or a sith sword breaks - which is why
// it checks whether the model actually changed before rebuilding anything.
// WP_BreakSaber below calls it, and WP_BreakSaber is shared, so it is shared.
//
// WP_SetSaberModel, which it calls, stays PER GAME: both define it, the shared
// declaration in wp_saber.h is what makes one call reach either. Whether those
// two bodies agree is not asked here and is not this commit's business.
void WP_SetSaberEntModelSkin( gentity_t *ent, gentity_t *saberent )
{
	int	saberModel = 0;
	qboolean	newModel = qfalse;
	//FIXME: get saberModel from NPCs.cfg
	if ( !ent->client->ps.saber[0].model )
	{
		saberModel = WP_SetSaberModel( ent->client, ent->client->NPC_class );
	}
	else
	{
		//got saberModel from NPCs.cfg
		saberModel = G_ModelIndex( ent->client->ps.saber[0].model );
	}
	if ( saberModel && saberent->s.modelindex != saberModel )
	{
		if ( saberent->playerModel >= 0 )
		{//remove the old one, if there is one
			gi.G2API_RemoveGhoul2Model( saberent->ghoul2, saberent->playerModel );
		}
		//add the new one
		saberent->playerModel = gi.G2API_InitGhoul2Model( saberent->ghoul2, ent->client->ps.saber[0].model, saberModel, NULL_HANDLE, NULL_HANDLE, 0, 0);
		saberent->s.modelindex = saberModel;
		newModel = qtrue;
	}
	// The model may not have loaded, and both of the branches below index the
	// list unconditionally. saberent->playerModel is the answer to exactly that
	// question and was stored three lines ago; it just was not read.
	//
	// Today the list always has an entry to index, because G2API_InitGhoul2Model
	// grows it before it discovers the model is missing - so this reads a member
	// marked invalid rather than reading past the end. That is luck, not design:
	// G2API_RemoveGhoul2Model can empty the list, and single-player upstream's
	// InitGhoul2Model does not grow it on failure at all. See the note there.
	if ( saberent->playerModel < 0 || !saberent->ghoul2.size() )
	{
		return;
	}

	//set skin, too
	if ( ent->client->ps.saber[0].skin == NULL )
	{
		gi.G2API_SetSkin( &saberent->ghoul2[0], -1, 0 );
	}
	else
	{//if this saber has a customSkin, use it
		// lets see if it's out there
		int saberSkin = gi.RE_RegisterSkin( ent->client->ps.saber[0].skin );
		if ( saberSkin && (newModel || saberent->s.modelindex2 != saberSkin) )
		{
			// put it in the config strings
			// and set the ghoul2 model to use it
			gi.G2API_SetSkin( &saberent->ghoul2[0], G_SkinIndex( ent->client->ps.saber[0].skin ), saberSkin );
			saberent->s.modelindex2 = saberSkin;
		}
	}
}

// Whether the owner is riding a vehicle decides whether a second sabre goes
// in the off hand. Until ARC-10 Outcast had no vehicles and answered through
// a per-game macro; both games ask G_IsRidingVehicle now.
void WP_SaberAddG2SaberModels( gentity_t *ent, int specificSaberNum )
{
	int saberNum = 0, maxSaber = 1;
	if ( specificSaberNum != -1 && specificSaberNum <= maxSaber )
	{
		saberNum = maxSaber = specificSaberNum;
	}
	for ( ; saberNum <= maxSaber; saberNum++ )
	{
		if ( ent->weaponModel[saberNum] > 0 )
		{//we already have a weapon model in this slot
			//remove it
			gi.G2API_SetSkin( &ent->ghoul2[ent->weaponModel[saberNum]], -1, 0 );
			gi.G2API_RemoveGhoul2Model( ent->ghoul2, ent->weaponModel[saberNum] );
			ent->weaponModel[saberNum] = -1;
		}
		if ( saberNum > 0 )
		{//second saber
			if ( !ent->client->ps.dualSabers
				|| G_IsRidingVehicle( ent ) )
			{//only have one saber or riding a vehicle and can only use one saber
				return;
			}
		}
		else if ( saberNum == 0 )
		{//first saber
			if ( ent->client->ps.saberInFlight )
			{//it's still out there somewhere, don't add it
				//FIXME: call it back?
				continue;
			}
		}
		int handBolt = ((saberNum == 0) ? ent->handRBolt : ent->handLBolt);
		if ( (ent->client->ps.saber[saberNum].saberFlags&SFL_BOLT_TO_WRIST) )
		{//special case, bolt to forearm
			if ( saberNum == 0 )
			{
				handBolt = gi.G2API_AddBolt( &ent->ghoul2[ent->playerModel], "*r_hand_cap_r_arm" );
			}
			else
			{
				handBolt = gi.G2API_AddBolt( &ent->ghoul2[ent->playerModel], "*l_hand_cap_l_arm" );
			}
		}
		G_CreateG2AttachedWeaponModel( ent, ent->client->ps.saber[saberNum].model, handBolt, saberNum );

		if ( ent->client->ps.saber[saberNum].skin != NULL )
		{//if this saber has a customSkin, use it
			// lets see if it's out there
			int saberSkin = gi.RE_RegisterSkin( ent->client->ps.saber[saberNum].skin );
			if ( saberSkin && ent->weaponModel[saberNum] >= 0 && ent->weaponModel[saberNum] < ent->ghoul2.size() )
			{
				// put it in the config strings
				// and set the ghoul2 model to use it
				gi.G2API_SetSkin( &ent->ghoul2[ent->weaponModel[saberNum]], G_SkinIndex( ent->client->ps.saber[saberNum].skin ), saberSkin );
			}
		}
	}
}

void WP_RemoveSaber( gentity_t *ent, int saberNum )
{
	if ( !ent || !ent->client )
	{
		return;
	}
	//reset everything for this saber just in case
	WP_SaberSetDefaults( &ent->client->ps.saber[saberNum] );

	ent->client->ps.dualSabers = qfalse;
	ent->client->ps.saber[saberNum].Deactivate();
	ent->client->ps.saber[saberNum].SetLength( 0.0f );
	if ( ent->weaponModel[saberNum] > 0 )
	{
		gi.G2API_SetSkin( &ent->ghoul2[ent->weaponModel[saberNum]], -1, 0 );
		gi.G2API_RemoveGhoul2Model( ent->ghoul2, ent->weaponModel[saberNum] );
		ent->weaponModel[saberNum] = -1;
	}
	if ( ent->client->ps.saberAnimLevel == SS_DUAL
		|| ent->client->ps.saberAnimLevel == SS_STAFF )
	{//change to the style to the default
		for ( int i = SS_NONE+1; i < SS_NUM_SABER_STYLES; i++ )
		{
			if ( (ent->client->ps.saberStylesKnown&(1<<i)) )
			{
				ent->client->ps.saberAnimLevel = i;
				if ( ent->s.number < MAX_CLIENTS )
				{
					cg.saberAnimLevelPending = ent->client->ps.saberAnimLevel;
				}
				break;
			}
		}
	}
}

void WP_SetSaber( gentity_t *ent, int saberNum, const char *saberName )
{
	if ( !ent || !ent->client )
	{
		return;
	}
	if ( Q_stricmp( "none", saberName ) == 0 || Q_stricmp( "remove", saberName ) == 0 )
	{
		WP_RemoveSaber( ent, saberNum );
		return;
	}
	if ( ent->weaponModel[saberNum] > 0 )
	{
		gi.G2API_RemoveGhoul2Model(ent->ghoul2, ent->weaponModel[saberNum]);
		ent->weaponModel[saberNum] = -1;
	}
	WP_SaberParseParms( saberName, &ent->client->ps.saber[saberNum] );//get saber info
	if ( ent->client->ps.saber[saberNum].stylesLearned )
	{
		ent->client->ps.saberStylesKnown |= ent->client->ps.saber[saberNum].stylesLearned;
	}
	if ( ent->client->ps.saber[saberNum].singleBladeStyle )
	{
		ent->client->ps.saberStylesKnown |= ent->client->ps.saber[saberNum].singleBladeStyle;
	}
	if ( saberNum == 1 && (ent->client->ps.saber[1].saberFlags&SFL_TWO_HANDED) )
	{//not allowed to use a 2-handed saber as second saber
		WP_RemoveSaber( ent, saberNum );
		return;
	}
	G_ModelIndex( ent->client->ps.saber[saberNum].model );
	WP_SaberInitBladeData( ent );
	if ( saberNum == 1 )
	{//now have 2 sabers
		ent->client->ps.dualSabers = qtrue;
	}
	/*
	else if ( saberNum == 0 )
	{
		if ( ent->weaponModel[1] == -1 )
		{//don't have 2 sabers
			ent->client->ps.dualSabers = qfalse;
		}
	}
	*/
	WP_SaberAddG2SaberModels( ent, saberNum );
	ent->client->ps.saber[saberNum].SetLength( 0.0f );
	ent->client->ps.saber[saberNum].Activate();

	if ( ent->client->ps.saber[saberNum].stylesLearned )
	{//change to the style we're supposed to be using
		ent->client->ps.saberStylesKnown |= ent->client->ps.saber[saberNum].stylesLearned;
	}
	if ( ent->client->ps.saber[saberNum].singleBladeStyle )
	{
		ent->client->ps.saberStylesKnown |= ent->client->ps.saber[saberNum].singleBladeStyle;
	}
	WP_UseFirstValidSaberStyle( ent, &ent->client->ps.saberAnimLevel );
	if ( ent->s.number < MAX_CLIENTS )
	{
		cg.saberAnimLevelPending = ent->client->ps.saberAnimLevel;
	}
}

void WP_SaberSetColor( gentity_t *ent, int saberNum, int bladeNum, char *colorName )
{
	if ( !ent || !ent->client )
	{
		return;
	}
	ent->client->ps.saber[saberNum].blade[bladeNum].color = TranslateSaberColor( colorName );
}

qboolean WP_BreakSaber( gentity_t *ent, const char *surfName, saberType_t saberType )
{//Make sure there *is* one specified and not using dualSabers
	if ( ent == NULL || ent->client == NULL )
	{//invalid ent or client
		return qfalse;
	}

	if ( ent->s.number < MAX_CLIENTS )
	{//player
		//if ( g_spskill->integer < 3 )
		{//only on the hardest level?
			//FIXME: add a cvar?
			return qfalse;
		}
	}

	if ( ent->health <= 0 )
	{//not if they're dead
		return qfalse;
	}

	if ( ent->client->ps.weapon != WP_SABER )
	{//not holding saber
		return qfalse;
	}

	if ( ent->client->ps.dualSabers )
	{//FIXME: handle this?
		return qfalse;
	}

	if ( !ent->client->ps.saber[0].brokenSaber1 )
	{//not breakable into another type of saber
		return qfalse;
	}

	if ( PM_SaberInStart( ent->client->ps.saberMove ) //in a start
		|| PM_SaberInTransition( ent->client->ps.saberMove ) //in a transition
		|| PM_SaberInAttack( ent->client->ps.saberMove ) )//in an attack
	{//don't break when in the middle of an attack
		return qfalse;
	}

	if ( Q_stricmpn( "w_", surfName, 2 )
		&& Q_stricmpn( "saber", surfName, 5 ) //hack because using mod-community made saber
		&& Q_stricmp( "cylinder01", surfName ) )//hack because using mod-community made saber
	{//didn't hit my weapon
		return qfalse;
	}

	//Sith Sword should ALWAYS do this
	if ( saberType != SABER_SITH_SWORD && Q_irand( 0, 50 ) )//&& Q_irand( 0, 10 ) )
	{//10% chance - FIXME: extern this, too?
		return qfalse;
	}

	//break it
	char	*replacementSaber1 = G_NewString( ent->client->ps.saber[0].brokenSaber1 );
	char	*replacementSaber2 = G_NewString( ent->client->ps.saber[0].brokenSaber2 );
	int		i, originalNumBlades = ent->client->ps.saber[0].numBlades;
	qboolean	broken = qfalse;
	saber_colors_t	colors[MAX_BLADES];

	//store the colors
	for ( i = 0; i < MAX_BLADES; i++ )
	{
		colors[i] = ent->client->ps.saber[0].blade[i].color;
	}

	//FIXME: chance of dropping the right-hand one?  Based on damage, or...?
	//FIXME: sound & effect when this happens, and send them into a broken parry?

	//remove saber[0], replace with replacementSaber1
	if ( replacementSaber1 )
	{
		WP_RemoveSaber( ent, 0 );
		WP_SetSaber( ent, 0, replacementSaber1 );
		for ( i = 0; i < ent->client->ps.saber[0].numBlades; i++ )
		{
			ent->client->ps.saber[0].blade[i].color = colors[i];
		}
		broken = qtrue;
		//change my saberent's model and skin to match my new right-hand saber
		WP_SetSaberEntModelSkin( ent, &g_entities[ent->client->ps.saberEntityNum] );
	}

	if ( originalNumBlades <= 1 )
	{//nothing to split off
		//FIXME: handle this?
	}
	else
	{
		//remove saber[1], replace with replacementSaber2
		if ( replacementSaber2 )
		{//FIXME: 25% chance that it just breaks - just spawn the second saber piece and toss it away immediately, can't be picked up.
			//shouldn't be one in this hand, but just in case, remove it
			WP_RemoveSaber( ent, 1 );
			WP_SetSaber( ent, 1, replacementSaber2 );

			//put the remainder of the original saber's blade colors onto this saber's blade(s)
			for ( i = ent->client->ps.saber[0].numBlades; i < MAX_BLADES; i++ )
			{
				ent->client->ps.saber[1].blade[i-ent->client->ps.saber[0].numBlades].color = colors[i];
			}
			broken = qtrue;
		}
	}
	return broken;
}

const char *saberColorStringForColor[SABER_PURPLE+1] =
{
	"red",//SABER_RED
	"orange",//SABER_ORANGE
	"yellow",//SABER_YELLOW
	"green",//SABER_GREEN
	"blue",//SABER_BLUE
	"purple"//SABER_PURPLE
};

static void WP_SaberLoadOneFile( const char *vfsPath )
{
	char *buffer = NULL;
	const int len = gi.FS_ReadFile( vfsPath, (void **)&buffer );
	if ( len <= 0 || !buffer ) {
		if ( buffer ) gi.FS_FreeFile( buffer );
		return;
	}
	std::string err;
	if ( !s_saberCatalog.LoadFromText( buffer, (size_t)len, vfsPath, err ) ) {
		gi.FS_FreeFile( buffer );
		G_Error( "WP_SaberLoadParms: invalid .dfscript %s: %s", vfsPath, err.c_str() );
	}
	gi.FS_FreeFile( buffer );
}

void WP_SaberLoadParms( void )
{
	s_saberCatalog.Clear();

	char listBuf[4096];
	const int fileCnt = gi.FS_GetFileList( "template/sabers", ".dfscript", listBuf, sizeof( listBuf ) );
	const char *holdChar = listBuf;
	for ( int i = 0; i < fileCnt; ++i ) {
		const size_t fnLen = strlen( holdChar );
		WP_SaberLoadOneFile( va( "template/sabers/%s", holdChar ) );
		holdChar += fnLen + 1;
	}
	WP_SaberLoadOneFile( "sabers.dfscript" );
}
