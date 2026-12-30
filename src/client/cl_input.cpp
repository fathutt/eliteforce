/*
===========================================================================
Copyright (C) 1999 - 2005, Id Software, Inc.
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

// cl.input.c  -- builds an intended movement command to send to the server

#include "../server/exe_headers.h"

#include "client.h"
#include "client/vmachine.h"
#include "core/game_desc.h"
#include "core/local_link.h"
#include "engine/api/hud.h"
#include "ui/rml/cl_rml.h"
#include "client_ui.h"

#include <algorithm>
#include <cmath>

int64_t		frame_usec;
int64_t		old_com_frameTime;
static int64_t prev_com_frameTime;
float cl_mPitchOverride = 0.0f;
float cl_mYawOverride = 0.0f;

// KEY BUTTONS


kbutton_t	in_left, in_right, in_forward, in_back;
kbutton_t	in_lookup, in_lookdown, in_moveleft, in_moveright;
kbutton_t	in_strafe, in_speed;
kbutton_t	in_up, in_down;

kbutton_t	in_buttons[32];


qboolean	in_mlooking;


void IN_MLookDown( void ) {
	in_mlooking = qtrue;
}

void IN_CenterView( void );
void IN_MLookUp( void ) {
	in_mlooking = qfalse;
	if ( !cl_freelook->integer ) {
		IN_CenterView ();
	}
}

void IN_KeyDown( kbutton_t *b ) {
	int		k;
	const char	*c;

	c = Cmd_Argv(1);
	if ( c[0] ) {
		k = atoi(c);
	} else {
		k = -1;		// typed manually at the console for continuous down
	}

	if ( k == b->down[0] || k == b->down[1] ) {
		return;		// repeating key
	}

	if ( !b->down[0] ) {
		b->down[0] = k;
	} else if ( !b->down[1] ) {
		b->down[1] = k;
	} else {
		Com_Printf ("Three keys down for a button!\n");
		return;
	}

	if ( b->active ) {
		return;		// still down
	}

	// save timestamp for partial frame summing
	c = Cmd_Argv(2);
	b->downtime = std::strtoll( c, nullptr, 10 );

	b->active = qtrue;
	b->wasPressed = qtrue;
}

void IN_KeyUp( kbutton_t *b ) {
	int		k;
	const char	*c;
	int64_t		uptime;

	c = Cmd_Argv(1);
	if ( c[0] ) {
		k = atoi(c);
	} else {
		// typed manually at the console, assume for unsticking, so clear all
		b->down[0] = b->down[1] = 0;
		b->active = qfalse;
		return;
	}

	if ( b->down[0] == k ) {
		b->down[0] = 0;
	} else if ( b->down[1] == k ) {
		b->down[1] = 0;
	} else {
		return;		// key up without coresponding down (menu pass through)
	}
	if ( b->down[0] || b->down[1] ) {
		return;		// some other key is still holding it down
	}

	b->active = qfalse;

	// save timestamp for partial frame summing
	c = Cmd_Argv(2);
	uptime = std::strtoll( c, nullptr, 10 );
	if ( uptime ) {
		b->usec += uptime - b->downtime;
	} else {
		b->usec += frame_usec / 2;
	}

	b->active = qfalse;
}



/*
===============
CL_KeyState

Returns the fraction of the frame that the key was down
===============
*/
float CL_KeyState( kbutton_t *key ) {
	float		val;
	int64_t		usec;

	usec = key->usec;
	key->usec = 0;

	if ( key->active ) {
		// still down
		if ( !key->downtime || key->downtime <= prev_com_frameTime ) {
			usec = frame_usec;
		} else {
			usec += com_frameTime - key->downtime;
		}
		key->downtime = com_frameTime;
	}


	val = (float)usec / (float)frame_usec;
	if ( val < 0 ) {
		val = 0;
	}
	if ( val > 1 ) {
		val = 1;
	}

	return val;
}



void IN_UpDown(void) {IN_KeyDown(&in_up);}
void IN_UpUp(void) {IN_KeyUp(&in_up);}
void IN_DownDown(void) {IN_KeyDown(&in_down);}
void IN_DownUp(void) {IN_KeyUp(&in_down);}
void IN_LeftDown(void) {IN_KeyDown(&in_left);}
void IN_LeftUp(void) {IN_KeyUp(&in_left);}
void IN_RightDown(void) {IN_KeyDown(&in_right);}
void IN_RightUp(void) {IN_KeyUp(&in_right);}
void IN_ForwardDown(void) {IN_KeyDown(&in_forward);}
void IN_ForwardUp(void) {IN_KeyUp(&in_forward);}
void IN_BackDown(void) {IN_KeyDown(&in_back);}
void IN_BackUp(void) {IN_KeyUp(&in_back);}
void IN_LookupDown(void) {IN_KeyDown(&in_lookup);}
void IN_LookupUp(void) {IN_KeyUp(&in_lookup);}
void IN_LookdownDown(void) {IN_KeyDown(&in_lookdown);}
void IN_LookdownUp(void) {IN_KeyUp(&in_lookdown);}
void IN_MoveleftDown(void) {IN_KeyDown(&in_moveleft);}
void IN_MoveleftUp(void) {IN_KeyUp(&in_moveleft);}
void IN_MoverightDown(void) {IN_KeyDown(&in_moveright);}
void IN_MoverightUp(void) {IN_KeyUp(&in_moveright);}

typedef struct {
	bool	active;
	bool	firedHold;
	int		key;
	int64_t	pressUs;
} df3HoldChord_t;

static df3HoldChord_t s_chordSquad = {};
static df3HoldChord_t s_chordReload = {};
static df3HoldChord_t s_chordBash = {};

static constexpr int64_t kChordSquadHoldUs  = 220 * DF3_USEC_PER_MSEC;
static constexpr int64_t kChordBashHoldUs   = 280 * DF3_USEC_PER_MSEC;
static constexpr int64_t kChordReloadHoldUs = 320 * DF3_USEC_PER_MSEC;

static bool CL_InputGetHudState( hudState_t &out )
{
	memset( &out, 0, sizeof( out ) );
	out.mode = HUDMODE_NONE;
	if ( cls.state != CA_ACTIVE || !cls.cgameStarted ) {
		return false;
	}
	VM_Call( CG_GET_HUD_STATE, (intptr_t)&out );
	return out.version == HUD_STATE_VERSION;
}

static int CL_InputParseCmdKey( void )
{
	const char *c = Cmd_Argv( 1 );
	return c[0] ? atoi( c ) : -1;
}

// Tap V (<220ms) -> squad_context; Hold V (>=220ms) -> Tactical Radial Wheel (UX-01).
static void IN_SquadTacticalDown( void )
{
	const int k = CL_InputParseCmdKey();
	if ( s_chordSquad.active ) {
		return;
	}
	s_chordSquad = { true, false, k, cls.realtime };
}

static void IN_SquadTacticalUp( void )
{
	const int k = CL_InputParseCmdKey();
	if ( !s_chordSquad.active ) {
		return;
	}
	if ( k != -1 && s_chordSquad.key != k ) {
		return;
	}
	const bool openedWheel = s_chordSquad.firedHold;
	s_chordSquad = {};
	if ( openedWheel ) {
		Cbuf_AddText( "-tactical_wheel\n" );
	} else {
		Cbuf_AddText( "squad_context\n" );
	}
}

// Tap R (<320ms) -> reload/active-cool; Hold R (>=320ms) -> overload_toss (UX-01).
static void IN_ReloadDown( void )
{
	const int k = CL_InputParseCmdKey();
	if ( s_chordReload.active ) {
		return;
	}
	s_chordReload = { true, false, k, cls.realtime };
}

static void IN_ReloadUp( void )
{
	const int k = CL_InputParseCmdKey();
	if ( !s_chordReload.active ) {
		return;
	}
	if ( k != -1 && s_chordReload.key != k ) {
		return;
	}
	const bool firedHold = s_chordReload.firedHold;
	s_chordReload = {};
	if ( !firedHold ) {
		Cbuf_AddText( "reload\n" );
	}
}

// Tap C (<280ms) -> bash; Hold C (>=280ms) or Alt-Fire+C -> shield_discharge (UX-01).
static void IN_BashDown( void )
{
	const int k = CL_InputParseCmdKey();
	if ( s_chordBash.active ) {
		return;
	}
	if ( in_buttons[7].active ) {
		s_chordBash = { true, true, k, cls.realtime };
		Cbuf_AddText( "shield_discharge\n" );
		return;
	}
	s_chordBash = { true, false, k, cls.realtime };
}

static void IN_BashUp( void )
{
	const int k = CL_InputParseCmdKey();
	if ( !s_chordBash.active ) {
		return;
	}
	if ( k != -1 && s_chordBash.key != k ) {
		return;
	}
	const bool firedHold = s_chordBash.firedHold;
	s_chordBash = {};
	if ( !firedHold ) {
		Cbuf_AddText( "bash\n" );
	}
}

static void CL_TickInputChords( void )
{
	if ( cls.state != CA_ACTIVE || !cl.frame.valid ) {
		if ( s_chordSquad.active && s_chordSquad.firedHold ) {
			Cbuf_AddText( "-tactical_wheel\n" );
		}
		s_chordSquad = {};
		s_chordReload = {};
		s_chordBash = {};
		return;
	}
	if ( CL_RmlWantsKeys() || Con_IsOpen() ) {
		return;
	}
	if ( s_chordSquad.active && !s_chordSquad.firedHold
		&& ( cls.realtime - s_chordSquad.pressUs ) >= kChordSquadHoldUs )
	{
		s_chordSquad.firedHold = true;
		Cbuf_AddText( "+tactical_wheel\n" );
	}
	if ( s_chordReload.active && !s_chordReload.firedHold
		&& ( cls.realtime - s_chordReload.pressUs ) >= kChordReloadHoldUs )
	{
		s_chordReload.firedHold = true;
		Cbuf_AddText( "overload_toss\n" );
	}
	if ( s_chordBash.active && !s_chordBash.firedHold
		&& ( cls.realtime - s_chordBash.pressUs ) >= kChordBashHoldUs )
	{
		s_chordBash.firedHold = true;
		Cbuf_AddText( "shield_discharge\n" );
	}
}

void IN_SpeedDown(void) {
	const qboolean wasActive = in_speed.active;
	IN_KeyDown(&in_speed);
	if ( !wasActive && in_speed.active && !CL_RmlWheelActive() ) {
		hudState_t hud;
		if ( CL_InputGetHudState( hud ) && hud.mode != HUDMODE_NONE && hud.zeroGMode == 2 ) {
			Cbuf_AddText( "eva_dash\n" );
		}
	}
}
void IN_SpeedUp(void) {IN_KeyUp(&in_speed);}
void IN_StrafeDown(void) {IN_KeyDown(&in_strafe);}
void IN_StrafeUp(void) {IN_KeyUp(&in_strafe);}

void IN_Button0Down(void) {IN_KeyDown(&in_buttons[0]);}
void IN_Button0Up(void) {IN_KeyUp(&in_buttons[0]);}
void IN_Button1Down(void) {IN_KeyDown(&in_buttons[1]);}
void IN_Button1Up(void) {IN_KeyUp(&in_buttons[1]);}
void IN_Button2Down(void) {IN_KeyDown(&in_buttons[2]);}
void IN_Button2Up(void) {IN_KeyUp(&in_buttons[2]);}
void IN_Button3Down(void) {IN_KeyDown(&in_buttons[3]);}
void IN_Button3Up(void) {IN_KeyUp(&in_buttons[3]);}
void IN_Button4Down(void) {IN_KeyDown(&in_buttons[4]);}
void IN_Button4Up(void) {IN_KeyUp(&in_buttons[4]);}
void IN_Button5Down(void) {IN_KeyDown(&in_buttons[5]);}
void IN_Button5Up(void) {IN_KeyUp(&in_buttons[5]);}
void IN_Button6Down(void) {IN_KeyDown(&in_buttons[6]);}
void IN_Button6Up(void) {IN_KeyUp(&in_buttons[6]);}
void IN_Button7Down(void) {IN_KeyDown(&in_buttons[7]);}
void IN_Button7Up(void) {IN_KeyUp(&in_buttons[7]);}
static void IN_AltAttackDown( void ) {
	const qboolean wasActive = in_buttons[7].active;
	IN_KeyDown( &in_buttons[7] );
	if ( !wasActive && in_buttons[7].active && !CL_RmlWheelActive() ) {
		hudState_t hud;
		if ( CL_InputGetHudState( hud ) && hud.mode != HUDMODE_NONE
			&& ( hud.tacticalFlags & ( 1 << 3 ) ) != 0 )
		{
			Cbuf_AddText( "overload_toss\n" );
		}
	}
}
void IN_Button8Down(void) {IN_KeyDown(&in_buttons[8]);}
void IN_Button8Up(void) {IN_KeyUp(&in_buttons[8]);}
void IN_Button9Down(void) {IN_KeyDown(&in_buttons[9]);}
void IN_Button9Up(void) {IN_KeyUp(&in_buttons[9]);}
void IN_Button10Down(void) {IN_KeyDown(&in_buttons[10]);}
void IN_Button10Up(void) {IN_KeyUp(&in_buttons[10]);}
void IN_Button11Down(void) {IN_KeyDown(&in_buttons[11]);}
void IN_Button11Up(void) {IN_KeyUp(&in_buttons[11]);}
void IN_Button12Down(void) {IN_KeyDown(&in_buttons[12]);}
void IN_Button12Up(void) {IN_KeyUp(&in_buttons[12]);}
void IN_Button13Down(void) {IN_KeyDown(&in_buttons[13]);}
void IN_Button13Up(void) {IN_KeyUp(&in_buttons[13]);}
void IN_Button14Down(void) {IN_KeyDown(&in_buttons[14]);}
void IN_Button14Up(void) {IN_KeyUp(&in_buttons[14]);}
void IN_Button15Down(void) {IN_KeyDown(&in_buttons[15]);}
void IN_Button15Up(void) {IN_KeyUp(&in_buttons[15]);}


void IN_CenterView (void) {
	cl.viewangles[PITCH] = -SHORT2ANGLE(cl.frame.ps.delta_angles[PITCH]);
}


//==========================================================================

cvar_t	*cl_upspeed;
cvar_t	*cl_forwardspeed;
cvar_t	*cl_sidespeed;

cvar_t	*cl_yawspeed;
cvar_t	*cl_pitchspeed;

cvar_t	*cl_run;

cvar_t	*cl_anglespeedkey;


/*
================
CL_AdjustAngles

Moves the local angle positions
================
*/
void CL_AdjustAngles( void ) {
	float	speed;

	if ( in_speed.active ) {
		speed = 1e-6 * cls.frametime * cl_anglespeedkey->value;
	} else {
		speed = 1e-6 * cls.frametime;
	}

	if ( !in_strafe.active ) {
		if ( cl_mYawOverride )
		{
			cl.viewangles[YAW] -= cl_mYawOverride*5.0f*speed*cl_yawspeed->value*CL_KeyState (&in_right);
			cl.viewangles[YAW] += cl_mYawOverride*5.0f*speed*cl_yawspeed->value*CL_KeyState (&in_left);
		}
		else
		{
			cl.viewangles[YAW] -= speed*cl_yawspeed->value*CL_KeyState (&in_right);
			cl.viewangles[YAW] += speed*cl_yawspeed->value*CL_KeyState (&in_left);
		}
	}

	if ( cl_mPitchOverride )
	{
		cl.viewangles[PITCH] -= cl_mPitchOverride*5.0f*speed*cl_pitchspeed->value * CL_KeyState (&in_lookup);
		cl.viewangles[PITCH] += cl_mPitchOverride*5.0f*speed*cl_pitchspeed->value * CL_KeyState (&in_lookdown);
	}
	else
	{
		cl.viewangles[PITCH] -= speed*cl_pitchspeed->value * CL_KeyState (&in_lookup);
		cl.viewangles[PITCH] += speed*cl_pitchspeed->value * CL_KeyState (&in_lookdown);
	}
}

/*
================
CL_KeyMove

Sets the usercmd_t based on key states
================
*/
void CL_KeyMove( usercmd_t *cmd ) {
	int		movespeed;
	int		forward, side, up;

	// Player always moves at full speed (walk-on-Shift removed); holding +speed (Shift) sprints.
	movespeed = 127;
	cmd->buttons &= ~BUTTON_WALKING;
	if ( in_speed.active ) {
		cmd->buttons |= BUTTON_SPRINT;
	} else {
		cmd->buttons &= ~BUTTON_SPRINT;
	}

	forward = 0;
	side = 0;
	up = 0;
	if ( in_strafe.active ) {
		side += movespeed * CL_KeyState (&in_right);
		side -= movespeed * CL_KeyState (&in_left);
	}

	side += movespeed * CL_KeyState (&in_moveright);
	side -= movespeed * CL_KeyState (&in_moveleft);


	up += movespeed * CL_KeyState (&in_up);
	up -= movespeed * CL_KeyState (&in_down);

	forward += movespeed * CL_KeyState (&in_forward);
	forward -= movespeed * CL_KeyState (&in_back);

	cmd->forwardmove = ClampChar( forward );
	cmd->rightmove = ClampChar( side );
	cmd->upmove = ClampChar( up );
}

// CL_MouseOwner
mouseOwner_t CL_MouseOwner( void )
{
	if ( CL_RmlWantsMouse() ) {
		return MOUSE_RML;
	}

	return MOUSE_GAME;
}

// CL_UpdateMouseOwner
static mouseOwner_t cl_mouseOwner = MOUSE_GAME;

void CL_UpdateMouseOwner( void )
{
	const mouseOwner_t owner = CL_MouseOwner();

	// The input layer's half of the same answer. Not the same question - it asks
	// "does anything want a pointer", not "which of them" - so it is derived
	// here rather than duplicated there.
	cls.cursorActive = ( owner == MOUSE_GAME ) ? qfalse : qtrue;

	if ( owner == cl_mouseOwner ) {
		return;
	}

	cl_mouseOwner = owner;

	Com_DPrintf( "mouse: %s\n", CL_MouseOwnerName() );
}

const char *CL_MouseOwnerName( void )
{
	switch ( CL_MouseOwner() ) {
	case MOUSE_RML:		return "a document has it";
	default:			return "the game has it";
	}
}

// CL_MouseOwner_f
static void CL_MouseOwner_f( void )
{
	// AND A WORD FOR WHERE IT WAS ASKED, optional and echoed back verbatim.
	char where[64];

	where[0] = '\0';

	{
		float x, y;

		if ( CL_RmlCursorPos( &x, &y ) ) {
			Com_sprintf( where, sizeof( where ), ", pointer at %i %i",
				(int)x, (int)y );
		}
	}

	// The position goes at the END of the line, after the note, and that is not
	// arrangement for its own sake: every check on this line is a prefix of it,
	// so a field inserted in the middle would break them all and a field added
	// after breaks none.
	if ( Cmd_Argc() > 1 ) {
		Com_Printf( "mouse: %s, pointer wanted: %s (%s)%s\n",
			CL_MouseOwnerName(), cls.cursorActive ? "yes" : "no",
			Cmd_Argv( 1 ), where );
		return;
	}

	Com_Printf( "mouse: %s, pointer wanted: %s%s\n",
		CL_MouseOwnerName(), cls.cursorActive ? "yes" : "no", where );
}

void CL_InitMouseOwner( void )
{
	Cmd_AddCommand( "mouseowner", CL_MouseOwner_f );
}

/*
=================
CL_MouseEvent
=================
*/
void CL_MouseEvent( int dx, int dy, int64_t time ) {
	switch ( CL_MouseOwner() ) {
	case MOUSE_RML:
		CL_RmlMouseMove( dx, dy );
		return;

	default:
		if ( CL_RmlWheelActive() ) {
			CL_RmlWheelMouseMove( dx, dy );
			return;
		}
		cl.mouseDx[cl.mouseIndex] += dx;
		cl.mouseDy[cl.mouseIndex] += dy;
		return;
	}
}

/*
=================
CL_MouseMove
=================
*/
void CL_MouseMove( usercmd_t *cmd ) {
	float	mx, my;
	float	accelSensitivity;
	float	rate;
	const float	speed = static_cast<float>(frame_usec) * 0.001f;
	const float pitch = m_pitch->value;

	// allow mouse smoothing (PRF-05: dt-independent exponential accumulator preserving 100% total delta)
	static float s_mouseFilterX = 0.0f;
	static float s_mouseFilterY = 0.0f;
	if ( m_filter->integer ) {
		const float dtSec = std::clamp( DF3_UsToSecF( frame_usec ), 0.0005f, 0.2f );
		const float alpha = 1.0f - std::exp( -dtSec / 0.008f );
		s_mouseFilterX += (float)cl.mouseDx[cl.mouseIndex];
		s_mouseFilterY += (float)cl.mouseDy[cl.mouseIndex];
		mx = s_mouseFilterX * alpha;
		my = s_mouseFilterY * alpha;
		s_mouseFilterX -= mx;
		s_mouseFilterY -= my;
		if ( std::fabs( s_mouseFilterX ) < 1e-4f ) s_mouseFilterX = 0.0f;
		if ( std::fabs( s_mouseFilterY ) < 1e-4f ) s_mouseFilterY = 0.0f;
	} else {
		s_mouseFilterX = 0.0f;
		s_mouseFilterY = 0.0f;
		mx = cl.mouseDx[cl.mouseIndex];
		my = cl.mouseDy[cl.mouseIndex];
	}

	cl.mouseIndex ^= 1;
	cl.mouseDx[cl.mouseIndex] = 0;
	cl.mouseDy[cl.mouseIndex] = 0;

	rate = SQRTFAST( mx * mx + my * my ) / speed;
	accelSensitivity = cl_sensitivity->value + rate * cl_mouseAccel->value;

	// scale by FOV
	accelSensitivity *= cl.cgameSensitivity;

	if ( rate && cl_showMouseRate->integer ) {
		Com_Printf( "%f : %f\n", rate, accelSensitivity );
	}

	mx *= accelSensitivity;
	my *= accelSensitivity;

	if (!mx && !my) {
		return;
	}

	// add mouse X/Y movement to cmd
	if ( in_strafe.active ) {
		cmd->rightmove = ClampChar( cmd->rightmove + m_side->value * mx );
	} else {
		if ( cl_mYawOverride )
		{
			cl.viewangles[YAW] -= cl_mYawOverride * mx;
		}
		else
		{
			cl.viewangles[YAW] -= m_yaw->value * mx;
		}
	}

	if ( (in_mlooking || cl_freelook->integer) && !in_strafe.active ) {
		// VVFIXME - This is supposed to be a CVAR
		const float cl_pitchSensitivity = 1.0f;
		if ( cl_mPitchOverride )
		{
			if ( pitch > 0 )
			{
				cl.viewangles[PITCH] += cl_mPitchOverride * my * cl_pitchSensitivity;
			}
			else
			{
				cl.viewangles[PITCH] -= cl_mPitchOverride * my * cl_pitchSensitivity;
			}
		}
		else
		{
			cl.viewangles[PITCH] += pitch * my * cl_pitchSensitivity;
		}
	} else {
		cmd->forwardmove = ClampChar( cmd->forwardmove - m_forward->value * my );
	}
}


/*
==============
CL_CmdButtons
==============
*/
void CL_CmdButtons( usercmd_t *cmd ) {
	int		i;

	//
	// figure button bits
	// send a button bit even if the key was pressed and released in
	// less than a frame
	//
	for (i = 0 ; i < 32 ; i++) {
		if ( in_buttons[i].active || in_buttons[i].wasPressed ) {
			cmd->buttons |= 1 << i;
		}
		in_buttons[i].wasPressed = qfalse;
	}

	// Shared-Weapon-Wheel.md: while the wheel is open, block fire only.
	if ( CL_RmlWheelActive() ) {
		cmd->buttons &= ~( BUTTON_ATTACK | BUTTON_ALT_ATTACK );
	}
}


/*
==============
CL_FinishMove
==============
*/
void CL_FinishMove( usercmd_t *cmd ) {
	int		i;

	// copy the state that the cgame is currently sending
	cmd->weapon = cl.cgameUserCmdValue;

	if (cl.gcmdSendValue)
	{
		cmd->generic_cmd = cl.gcmdValue;
		cl.gcmdSendValue = qfalse;
	}
	else
	{
		cmd->generic_cmd = 0;
	}

	// send the current server time so the amount of movement
	// can be determined without allowing cheating
	cmd->serverTime = cl.serverTime;

	for (i=0 ; i<3 ; i++) {
		cmd->angles[i] = ANGLE2SHORT(cl.viewangles[i]);
	}
}

/*
=================
CL_CreateCmd
=================
*/
vec3_t cl_overriddenAngles = {0,0,0};
qboolean cl_overrideAngles = qfalse;
usercmd_t CL_CreateCmd( void ) {
	usercmd_t	cmd;
	vec3_t		oldAngles;

	VectorCopy( cl.viewangles, oldAngles );

	// keyboard angle adjustment
	CL_AdjustAngles ();

	memset( &cmd, 0, sizeof( cmd ) );

	CL_CmdButtons( &cmd );

	// get basic movement from keyboard
	CL_KeyMove (&cmd);

	// get basic movement from mouse
	CL_MouseMove( &cmd );

	// check to make sure the angles haven't wrapped
	if ( cl.viewangles[PITCH] - oldAngles[PITCH] > 90 ) {
		cl.viewangles[PITCH] = oldAngles[PITCH] + 90;
	} else if ( oldAngles[PITCH] - cl.viewangles[PITCH] > 90 ) {
		cl.viewangles[PITCH] = oldAngles[PITCH] - 90;
	}

	if ( cl_overrideAngles )
	{
		VectorCopy( cl_overriddenAngles, cl.viewangles );
		cl_overrideAngles = qfalse;
	}
	// store out the final values
	CL_FinishMove( &cmd );

	// draw debug graphs of turning for mouse testing
	if ( cl_debugMove->integer ) {
		if ( cl_debugMove->integer == 1 ) {
			SCR_DebugGraph( std::fabs( cl.viewangles[YAW] - oldAngles[YAW] ), 0 );
		}
		if ( cl_debugMove->integer == 2 ) {
			SCR_DebugGraph( std::fabs( cl.viewangles[PITCH] - oldAngles[PITCH] ), 0 );
		}
	}

	return cmd;
}


/*
=================
CL_CreateNewCommands

Create a new usercmd_t structure for this frame
=================
*/
void CL_CreateNewCommands( void ) {
	int			cmdNum;

	// no need to create usercmds until we have a gamestate
//	if ( cls.state < CA_PRIMED )
//		return;

	frame_usec = com_frameTime - old_com_frameTime;

	// if running over 1000fps, act as if each frame is 1ms
	// prevents divisions by zero
	if ( frame_usec < DF3_USEC_PER_MSEC )
		frame_usec = DF3_USEC_PER_MSEC;

	// if running less than 5fps, truncate the extra time to prevent
	// unexpected moves after a hitch
	if ( frame_usec > 200 * DF3_USEC_PER_MSEC )
		frame_usec = 200 * DF3_USEC_PER_MSEC;

	prev_com_frameTime = old_com_frameTime;
	old_com_frameTime = com_frameTime;

	// generate a command for this frame
	cl.cmdNumber++;
	cmdNum = cl.cmdNumber & CMD_MASK;
	cl.cmds[cmdNum] = CL_CreateCmd();
}

/*
=================
CL_ReadyToSendPacket

Returns qfalse if we are over the maxpackets limit
and should choke back the bandwidth a bit by not sending
a packet this frame.  All the commands will still get
delivered in the next packet, but saving a header and
getting more delta compression will reduce total bandwidth.
=================
*/
qboolean CL_ReadyToSendPacket( void ) {
	// don't send anything if playing back a demo
//	if ( cls.state == CA_CINEMATIC )
	if ( cls.state == CA_CINEMATIC || CL_IsRunningInGameCinematic())
	{
		return qfalse;
	}

	// if we don't have a valid gamestate yet, only send
	// one packet a second
	if ( cls.state != CA_ACTIVE && cls.state != CA_PRIMED
		&& cls.realtime - clc.lastPacketSentTime < DF3_USEC_PER_SEC ) {
		return qfalse;
	}

	// send every frame for loopbacks
	return qtrue;
}

// CL_WritePacket
void CL_WritePacket( void ) {
	int			i, j;
	int			count;

	if ( cls.state == CA_CINEMATIC || CL_IsRunningInGameCinematic())
	{
		return;
	}

	// forward any unsent client commands directly to the server
	for ( i = clc.reliableSent + 1 ; i <= clc.reliableSequence ; i++ ) {
		df3ClToSvMsg_t cmdMsg;
		cmdMsg.kind = df3ClToSvKind::ClientCommand;
		cmdMsg.clientCommand.seq = i;
		cmdMsg.clientCommand.text = clc.reliableCommands[ i & (MAX_RELIABLE_COMMANDS-1) ];
		LocalLink_SendToServer( std::move( cmdMsg ) );
	}
	clc.reliableSent = clc.reliableSequence;

	// send all usercmds generated since the previous batch
	count = cl.cmdNumber - clc.lastSentCmdNum;
	if ( count > DF3_MAX_LOCAL_USERCMDS ) {
		count = DF3_MAX_LOCAL_USERCMDS;
		Com_Printf("MAX_PACKET_USERCMDS\n");
	}
	if ( count >= 1 ) {
		df3ClToSvMsg_t moveMsg;
		moveMsg.kind = df3ClToSvKind::UserMove;
		moveMsg.userMove.serverCommandSequence = clc.serverCommandSequence;
		moveMsg.userMove.serverId = cl.serverId;
		moveMsg.userMove.cmdNum = cl.cmdNumber;
		moveMsg.userMove.cmdCount = count;

		for ( i = 0 ; i < count ; i++ ) {
			j = (cl.cmdNumber - count + i + 1) & CMD_MASK;
			moveMsg.userMove.cmds[i] = cl.cmds[j];
		}
		LocalLink_SendToServer( std::move( moveMsg ) );
	}

	clc.lastSentCmdNum = cl.cmdNumber;
	clc.lastPacketSentTime = cls.realtime;
}

/*
=================
CL_SendCmd

Called every frame to builds and sends a command packet to the server.
=================
*/
void CL_SendCmd( void ) {
	// don't send any message if not connected
	if ( cls.state < CA_CONNECTED ) {
		return;
	}

	// don't send commands if paused
	if ( com_sv_running->integer && sv_paused->integer && cl_paused->integer ) {
		return;
	}

	CL_TickInputChords();

	// we create commands even if a demo is playing,
	CL_CreateNewCommands();

	// don't send a packet if the last packet was sent too recently
	if ( !CL_ReadyToSendPacket() ) {
		if ( cls.state == CA_CINEMATIC || CL_IsRunningInGameCinematic() ) {
			// Discard stale usercmds created while a cinematic plays so we don't burst them on exit.
			clc.lastSentCmdNum = cl.cmdNumber;
		}
		return;
	}

	CL_WritePacket();
}


void CL_SyncGameInputCommands( void ) {
	// Hazard Engine binds action buttons via +attack/+altattack/+use/+button0..8.
}

/*
============
CL_InitInput
============
*/
void CL_InitInput( void ) {
	Cmd_AddCommand ("centerview",IN_CenterView);

	Cmd_AddCommand ("+moveup",IN_UpDown);
	Cmd_AddCommand ("-moveup",IN_UpUp);
	Cmd_AddCommand ("+movedown",IN_DownDown);
	Cmd_AddCommand ("-movedown",IN_DownUp);
	Cmd_AddCommand ("+left",IN_LeftDown);
	Cmd_AddCommand ("-left",IN_LeftUp);
	Cmd_AddCommand ("+right",IN_RightDown);
	Cmd_AddCommand ("-right",IN_RightUp);
	Cmd_AddCommand ("+forward",IN_ForwardDown);
	Cmd_AddCommand ("-forward",IN_ForwardUp);
	Cmd_AddCommand ("+back",IN_BackDown);
	Cmd_AddCommand ("-back",IN_BackUp);
	Cmd_AddCommand ("+lookup", IN_LookupDown);
	Cmd_AddCommand ("-lookup", IN_LookupUp);
	Cmd_AddCommand ("+lookdown", IN_LookdownDown);
	Cmd_AddCommand ("-lookdown", IN_LookdownUp);
	Cmd_AddCommand ("+strafe", IN_StrafeDown);
	Cmd_AddCommand ("-strafe", IN_StrafeUp);
	Cmd_AddCommand ("+moveleft", IN_MoveleftDown);
	Cmd_AddCommand ("-moveleft", IN_MoveleftUp);
	Cmd_AddCommand ("+moveright", IN_MoverightDown);
	Cmd_AddCommand ("-moveright", IN_MoverightUp);
	Cmd_AddCommand ("+speed", IN_SpeedDown);
	Cmd_AddCommand ("-speed", IN_SpeedUp);
	//buttons
	Cmd_AddCommand ("+attack", IN_Button0Down);//attack
	Cmd_AddCommand ("-attack", IN_Button0Up);
	Cmd_AddCommand ("+force_lightning", IN_Button1Down);//force lightning
	Cmd_AddCommand ("-force_lightning", IN_Button1Up);
	Cmd_AddCommand ("+useforce", IN_Button2Down);	//use current force power
	Cmd_AddCommand ("-useforce", IN_Button2Up);
	// Button three / eight assignments are selected by the active game description.
	CL_SyncGameInputCommands();
	Cmd_AddCommand ("+use", IN_Button5Down);//use object
	Cmd_AddCommand ("-use", IN_Button5Up);
	Cmd_AddCommand ("+force_grip", IN_Button6Down);//force jump
	Cmd_AddCommand ("-force_grip", IN_Button6Up);
	Cmd_AddCommand ("+altattack", IN_AltAttackDown);//altattack
	Cmd_AddCommand ("-altattack", IN_Button7Up);
	Cmd_AddCommand ("+squad_tactical", IN_SquadTacticalDown);
	Cmd_AddCommand ("-squad_tactical", IN_SquadTacticalUp);
	Cmd_AddCommand ("+reload", IN_ReloadDown);
	Cmd_AddCommand ("-reload", IN_ReloadUp);
	Cmd_AddCommand ("+bash", IN_BashDown);
	Cmd_AddCommand ("-bash", IN_BashUp);

	Cmd_AddCommand ("+button0", IN_Button0Down);
	Cmd_AddCommand ("-button0", IN_Button0Up);
	Cmd_AddCommand ("+button1", IN_Button1Down);
	Cmd_AddCommand ("-button1", IN_Button1Up);
	Cmd_AddCommand ("+button2", IN_Button2Down);
	Cmd_AddCommand ("-button2", IN_Button2Up);
	Cmd_AddCommand ("+button3", IN_Button3Down);
	Cmd_AddCommand ("-button3", IN_Button3Up);
	Cmd_AddCommand ("+button4", IN_Button4Down);
	Cmd_AddCommand ("-button4", IN_Button4Up);
	Cmd_AddCommand ("+button5", IN_Button5Down);
	Cmd_AddCommand ("-button5", IN_Button5Up);
	Cmd_AddCommand ("+button6", IN_Button6Down);
	Cmd_AddCommand ("-button6", IN_Button6Up);
	Cmd_AddCommand ("+button7", IN_Button7Down);
	Cmd_AddCommand ("-button7", IN_Button7Up);
	Cmd_AddCommand ("+button8", IN_Button8Down);
	Cmd_AddCommand ("-button8", IN_Button8Up);
	Cmd_AddCommand ("+button9", IN_Button9Down);
	Cmd_AddCommand ("-button9", IN_Button9Up);
	Cmd_AddCommand ("+button10", IN_Button10Down);
	Cmd_AddCommand ("-button10", IN_Button10Up);
	Cmd_AddCommand ("+button11", IN_Button11Down);
	Cmd_AddCommand ("-button11", IN_Button11Up);
	Cmd_AddCommand ("+button12", IN_Button12Down);
	Cmd_AddCommand ("-button12", IN_Button12Up);
	Cmd_AddCommand ("+button13", IN_Button13Down);
	Cmd_AddCommand ("-button13", IN_Button13Up);
	Cmd_AddCommand ("+button14", IN_Button14Down);
	Cmd_AddCommand ("-button14", IN_Button14Up);
	Cmd_AddCommand ("+button15", IN_Button15Down);
	Cmd_AddCommand ("-button15", IN_Button15Up);

	// can add up to button31 this just brings the number of available binds up to par with MP

	//end buttons
	Cmd_AddCommand ("+mlook", IN_MLookDown);
	Cmd_AddCommand ("-mlook", IN_MLookUp);

	cl_debugMove = Cvar_Get ("cl_debugMove", "0", 0,
		"draw a bar showing the movement command being sent, which is how a stuck input is seen rather than guessed at" );
}

