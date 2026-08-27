/*
===========================================================================
Copyright (C) 2005 - 2015, ioquake3 contributors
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

#include <SDL3/SDL.h>
#include "qcommon/qcommon.h"
#include "qcommon/q_shared.h"
#include "client/client.h"
#include "sys/sys_local.h"

static cvar_t *in_keyboardDebug     = NULL;

static SDL_Joystick *stick = NULL;

static qboolean mouseAvailable = qfalse;
static qboolean mouseActive = qfalse;

static cvar_t *in_mouse             = NULL;
static cvar_t *in_nograb;

cvar_t *in_joystick          		= NULL;
static cvar_t *in_joystickThreshold = NULL;
static cvar_t *in_joystickNo        = NULL;
static cvar_t *in_joystickUseAnalog = NULL;

static SDL_Window *SDL_window = NULL;

#define CTRL(a) ((a)-'a'+1)

/*
===============
IN_PrintKey
===============
*/
// WHAT SDL_Keysym WAS, and why it is still here under another name.
//
// SDL3 took the struct away and put scancode, key and mod on the key event
// itself, which is the better shape - except that this file REWRITES two of
// them: with num lock on, the numpad keys are translated to the digit keys, key
// space and scancode space together, so that a binding made on one works on the
// other. That rewrite needs somewhere to write.
//
// So the three travel together in our own struct, filled from the event at the
// one place events arrive. Ours rather than SDL's also means the compiler will
// not let an SDL_Keycode be passed where an SDL_Scancode belongs: they are
// distinct types in SDL3 and an array indexed by one and filled from the other
// compiles perfectly and answers about the wrong key.
typedef struct {
	SDL_Scancode	scancode;
	SDL_Keycode		sym;
	SDL_Keymod		mod;
} jkxKeysym_t;

// A KEY EVENT IS THE THREE FIELDS THEMSELVES NOW.
//
// SDL2 wrapped them in an SDL_Keysym and hung it off the event; SDL3 puts
// scancode, key and mod on the event directly and the struct is gone. This
// takes the three rather than a pointer to a thing that no longer exists,
// which also means the caller cannot pass the wrong one of the two key spaces
// by accident - see the note in IN_TranslateSDLToJKKey.
static void IN_PrintKey( SDL_Scancode scancode, SDL_Keycode sym, SDL_Keymod mod,
	fakeAscii_t key, qboolean down )
{
	if( down )
		Com_Printf( "+ " );
	else
		Com_Printf( "  " );

	Com_Printf( "Scancode: 0x%02x(%s) Sym: 0x%02x(%s)",
			scancode, SDL_GetScancodeName( scancode ),
			sym, SDL_GetKeyName( sym ) );

	if( mod & SDL_KMOD_LSHIFT )   Com_Printf( " KMOD_LSHIFT" );
	if( mod & SDL_KMOD_RSHIFT )   Com_Printf( " KMOD_RSHIFT" );
	if( mod & SDL_KMOD_LCTRL )    Com_Printf( " KMOD_LCTRL" );
	if( mod & SDL_KMOD_RCTRL )    Com_Printf( " KMOD_RCTRL" );
	if( mod & SDL_KMOD_LALT )     Com_Printf( " KMOD_LALT" );
	if( mod & SDL_KMOD_RALT )     Com_Printf( " KMOD_RALT" );
	if( mod & SDL_KMOD_LGUI )     Com_Printf( " KMOD_LGUI" );
	if( mod & SDL_KMOD_RGUI )     Com_Printf( " KMOD_RGUI" );
	if( mod & SDL_KMOD_NUM )      Com_Printf( " KMOD_NUM" );
	if( mod & SDL_KMOD_CAPS )     Com_Printf( " KMOD_CAPS" );
	if( mod & SDL_KMOD_MODE )     Com_Printf( " KMOD_MODE" );

	Com_Printf( " Q:0x%02x(%s)\n", key, Key_KeynumToString( key ) );
}

#define MAX_CONSOLE_KEYS 16

/*
===============
IN_IsConsoleKey

TODO: If the SDL_Scancode situation improves, use it instead of
      both of these methods
===============
*/
static qboolean IN_IsConsoleKey( fakeAscii_t key, int character )
{
	typedef struct consoleKey_s
	{
		enum
		{
			QUAKE_KEY,
			CHARACTER
		} type;

		union
		{
			fakeAscii_t key;
			int character;
		} u;
	} consoleKey_t;

	static consoleKey_t consoleKeys[ MAX_CONSOLE_KEYS ];
	static int numConsoleKeys = 0;
	int i;

	// Only parse the variable when it changes
	if( cl_consoleKeys->modified )
	{
		const char *text_p;
        char *token;

		cl_consoleKeys->modified = qfalse;
		text_p = cl_consoleKeys->string;
		numConsoleKeys = 0;

		COM_BeginParseSession("cl_consoleKeys");
		while( numConsoleKeys < MAX_CONSOLE_KEYS )
		{
			consoleKey_t *c = &consoleKeys[ numConsoleKeys ];
			int charCode = 0;

			token = COM_Parse( &text_p );
			if( !token[ 0 ] )
				break;

			if( strlen( token ) == 4 )
				charCode = Com_HexStrToInt( token );

			if( charCode > 0 )
			{
				c->type = consoleKey_t::CHARACTER;
				c->u.character = charCode;
			}
			else
			{
				c->type = consoleKey_t::QUAKE_KEY;
				c->u.key = (fakeAscii_t)Key_StringToKeynum( token );

				// 0 isn't a key
				if( c->u.key <= 0 )
					continue;
			}

			numConsoleKeys++;
		}
	}

	// If the character is the same as the key, prefer the character
	if( key == character )
		key = A_NULL;

	for( i = 0; i < numConsoleKeys; i++ )
	{
		consoleKey_t *c = &consoleKeys[ i ];

		switch( c->type )
		{
			case consoleKey_t::QUAKE_KEY:
				if( key && c->u.key == key )
					return qtrue;
				break;

			case consoleKey_t::CHARACTER:
				if( c->u.character == character )
					return qtrue;
				break;
		}
	}

	return qfalse;
}

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

static bool IN_NumLockEnabled( void )
{
#if defined(_WIN32)
	return (GetKeyState( VK_NUMLOCK ) & 1) != 0;
#else
	// @fixme : doesn't give proper state if numlock is on before app startup
	return (SDL_GetModState() & SDL_KMOD_NUM) != 0;
#endif
}

static void IN_TranslateNumpad( jkxKeysym_t *keysym, fakeAscii_t *key )
{
	if ( IN_NumLockEnabled() )
	{
		switch ( keysym->sym )
		{
		case SDLK_KP_0:
			keysym->scancode = SDL_SCANCODE_0;
			keysym->sym = SDLK_0;
			*key = A_0;
			break;
		case SDLK_KP_1:
			keysym->scancode = SDL_SCANCODE_1;
			keysym->sym = SDLK_1;
			*key = A_1;
			break;
		case SDLK_KP_2:
			keysym->scancode = SDL_SCANCODE_2;
			keysym->sym = SDLK_2;
			*key = A_2;
			break;
		case SDLK_KP_3:
			keysym->scancode = SDL_SCANCODE_3;
			keysym->sym = SDLK_3;
			*key = A_3;
			break;
		case SDLK_KP_4:
			keysym->scancode = SDL_SCANCODE_4;
			keysym->sym = SDLK_4;
			*key = A_4;
			break;
		case SDLK_KP_5:
			keysym->scancode = SDL_SCANCODE_5;
			keysym->sym = SDLK_5;
			*key = A_5;
			break;
		case SDLK_KP_6:
			keysym->scancode = SDL_SCANCODE_6;
			keysym->sym = SDLK_6;
			*key = A_6;
			break;
		case SDLK_KP_7:
			keysym->scancode = SDL_SCANCODE_7;
			keysym->sym = SDLK_7;
			*key = A_7;
			break;
		case SDLK_KP_8:
			keysym->scancode = SDL_SCANCODE_8;
			keysym->sym = SDLK_8;
			*key = A_8;
			break;
		case SDLK_KP_9:
			keysym->scancode = SDL_SCANCODE_9;
			keysym->sym = SDLK_9;
			*key = A_9;
			break;
		default:
			break;
		}
	}
}

/*
===============
IN_ModTogglesConsole
===============
*/
static qboolean IN_ModTogglesConsole( int mod ) {
	switch (cl_consoleShiftRequirement->integer) {
	case 0:
		return qtrue;
	case 2:
		return (qboolean)!!(mod & SDL_KMOD_SHIFT);
	case 1:
	default:
		return (qboolean)((mod & SDL_KMOD_SHIFT) || (Key_GetCatcher() & KEYCATCH_CONSOLE));
	}
}

/*
===============
IN_TranslateSDLToJKKey
===============
*/
static fakeAscii_t IN_TranslateSDLToJKKey( jkxKeysym_t *keysym, qboolean down ) {
	fakeAscii_t key = A_NULL;

	if ( keysym->sym >= A_LOW_A && keysym->sym <= A_LOW_Z )
		key = (fakeAscii_t)(A_CAP_A + (keysym->sym - A_LOW_A));
	else if ( keysym->sym >= A_LOW_AGRAVE && keysym->sym <= A_LOW_THORN && keysym->sym != A_DIVIDE )
		key = (fakeAscii_t)(A_CAP_AGRAVE + (keysym->sym - A_LOW_AGRAVE));
	else if ( keysym->sym >= SDLK_SPACE && keysym->sym < SDLK_DELETE )
		key = (fakeAscii_t)keysym->sym;
	else
	{
		IN_TranslateNumpad( keysym, &key );

		switch( keysym->sym )
		{
			case SDLK_PAGEUP:       key = A_PAGE_UP;       break;
			case SDLK_KP_9:         key = A_KP_9;          break;
			case SDLK_PAGEDOWN:     key = A_PAGE_DOWN;     break;
			case SDLK_KP_3:         key = A_KP_3;          break;
			case SDLK_KP_7:         key = A_KP_7;          break;
			case SDLK_HOME:         key = A_HOME;          break;
			case SDLK_KP_1:         key = A_KP_1;          break;
			case SDLK_END:          key = A_END;           break;
			case SDLK_KP_4:         key = A_KP_4;          break;
			case SDLK_LEFT:         key = A_CURSOR_LEFT;   break;
			case SDLK_KP_6:         key = A_KP_6;          break;
			case SDLK_RIGHT:        key = A_CURSOR_RIGHT;  break;
			case SDLK_KP_2:         key = A_KP_2;          break;
			case SDLK_DOWN:         key = A_CURSOR_DOWN;   break;
			case SDLK_KP_8:         key = A_KP_8;          break;
			case SDLK_UP:           key = A_CURSOR_UP;     break;
			case SDLK_ESCAPE:       key = A_ESCAPE;        break;
			case SDLK_KP_ENTER:     key = A_KP_ENTER;      break;
			case SDLK_RETURN:       key = A_ENTER;         break;
			case SDLK_TAB:          key = A_TAB;           break;
			case SDLK_F1:           key = A_F1;            break;
			case SDLK_F2:           key = A_F2;            break;
			case SDLK_F3:           key = A_F3;            break;
			case SDLK_F4:           key = A_F4;            break;
			case SDLK_F5:           key = A_F5;            break;
			case SDLK_F6:           key = A_F6;            break;
			case SDLK_F7:           key = A_F7;            break;
			case SDLK_F8:           key = A_F8;            break;
			case SDLK_F9:           key = A_F9;            break;
			case SDLK_F10:          key = A_F10;           break;
			case SDLK_F11:          key = A_F11;           break;
			case SDLK_F12:          key = A_F12;           break;

			case SDLK_BACKSPACE:    key = A_BACKSPACE;     break;
			case SDLK_KP_PERIOD:    key = A_KP_PERIOD;     break;
			case SDLK_DELETE:       key = A_DELETE;        break;
			case SDLK_PAUSE:        key = A_PAUSE;         break;

			case SDLK_LSHIFT:
			case SDLK_RSHIFT:       key = A_SHIFT;         break;

			case SDLK_LCTRL:
			case SDLK_RCTRL:        key = A_CTRL;          break;

			case SDLK_RALT:
			case SDLK_LALT:         key = A_ALT;           break;

			case SDLK_KP_5:         key = A_KP_5;          break;
			case SDLK_INSERT:       key = A_INSERT;        break;
			case SDLK_KP_0:         key = A_KP_0;          break;
			case SDLK_KP_MULTIPLY:  key = A_MULTIPLY;      break;
			case SDLK_KP_PLUS:      key = A_KP_PLUS;       break;
			case SDLK_KP_MINUS:     key = A_KP_MINUS;      break;
			case SDLK_KP_DIVIDE:    key = A_DIVIDE;        break;

			case SDLK_SCROLLLOCK:   key = A_SCROLLLOCK;    break;
			case SDLK_NUMLOCKCLEAR: key = A_NUMLOCK;       break;
			case SDLK_CAPSLOCK:     key = A_CAPSLOCK;      break;

			case L'\u00D7':			key = A_MULTIPLY;		break;
			case L'\u00E0':			key = A_LOW_AGRAVE;		break;
			case L'\u00E1':			key = A_LOW_AACUTE;		break;
			case L'\u00E2':			key = A_LOW_ACIRCUMFLEX; break;
			case L'\u00E3':			key = A_LOW_ATILDE;		break;
			case L'\u00E4':			key = A_LOW_ADIERESIS;	break;
			case L'\u00E5':			key = A_LOW_ARING;		break;
			case L'\u00E6':			key = A_LOW_AE;			break;
			case L'\u00E7':			key = A_LOW_CCEDILLA;	break;
			case L'\u00E8':			key = A_LOW_EGRAVE;		break;
			case L'\u00E9':			key = A_LOW_EACUTE;		break;
			case L'\u00EA':			key = A_LOW_ECIRCUMFLEX; break;
			case L'\u00EB':			key = A_LOW_EDIERESIS;	break;
			case L'\u00EC':			key = A_LOW_IGRAVE;		break;
			case L'\u00ED':			key = A_LOW_IACUTE;		break;
			case L'\u00EE':			key = A_LOW_ICIRCUMFLEX; break;
			case L'\u00EF':			key = A_LOW_IDIERESIS;	break;
			case L'\u00F0':			key = A_LOW_ETH;		break;
			case L'\u00F1':			key = A_LOW_NTILDE;		break;
			case L'\u00F2':			key = A_LOW_OGRAVE;		break;
			case L'\u00F3':			key = A_LOW_OACUTE;		break;
			case L'\u00F4':			key = A_LOW_OCIRCUMFLEX; break;
			case L'\u00F5':			key = A_LOW_OTILDE;		break;
			case L'\u00F6':			key = A_LOW_ODIERESIS;	break;
			case L'\u00F7':			key = A_DIVIDE;			break;
			case L'\u00F8':			key = A_LOW_OSLASH;		break;
			case L'\u00F9':			key = A_LOW_UGRAVE;		break;
			case L'\u00FA':			key = A_LOW_UACUTE;		break;
			case L'\u00FB':			key = A_LOW_UCIRCUMFLEX; break;
			case L'\u00FC':			key = A_LOW_UDIERESIS;	break;
			case L'\u00FD':			key = A_LOW_YACUTE;		break;
			case L'\u00FE':			key = A_LOW_THORN;		break;
			case L'\u00FF':			key = A_LOW_YDIERESIS;	break;

			default:
				break;
		}
	}

	if( in_keyboardDebug->integer )
		IN_PrintKey( keysym->scancode, keysym->sym, keysym->mod, key, down );

	if ( cl_consoleUseScanCode->integer )
	{
		if ( keysym->scancode == SDL_SCANCODE_GRAVE )
		{
			if ( IN_ModTogglesConsole(keysym->mod) ) {
				key = A_CONSOLE;
			}
		}
	}
	else
	{
		if ( IN_IsConsoleKey( key, 0 ) )
		{
			// Console keys can't be bound or generate characters
			key = A_CONSOLE;
		}
	}

	return key;
}

/*
===============
IN_GobbleMotionEvents
===============
*/
static void IN_GobbleMotionEvents( void )
{
	SDL_Event dummy[ 1 ];
	int val = 0;

	// Gobble any mouse motion events
	SDL_PumpEvents( );
	while( ( val = SDL_PeepEvents( dummy, 1, SDL_GETEVENT,
		SDL_EVENT_MOUSE_MOTION, SDL_EVENT_MOUSE_MOTION ) ) > 0 ) { }

	if ( val < 0 )
		Com_Printf( "IN_GobbleMotionEvents failed: %s\n", SDL_GetError( ) );
}

/*
===============
IN_ActivateMouse
===============
*/
static void IN_ActivateMouse( void )
{
	if (!mouseAvailable || !SDL_WasInit( SDL_INIT_VIDEO ) )
		return;

	if( !mouseActive )
	{
		// BOTH OF THESE TAKE THE WINDOW NOW, and that is not a rename for its
		// own sake: relative mode and the grab are properties of a window in
		// SDL3 rather than of the process, so a second window cannot silently
		// take the pointer from the one the game is drawn in.
		SDL_SetWindowRelativeMouseMode( SDL_window, true );
		SDL_SetWindowMouseGrab( SDL_window, true );

		IN_GobbleMotionEvents( );
	}

	// in_nograb makes no sense in fullscreen mode
	if( !Cvar_VariableIntegerValue("r_fullscreen") )
	{
		if( in_nograb->modified || !mouseActive )
		{
			if( in_nograb->integer ) {
				SDL_SetWindowRelativeMouseMode( SDL_window, false );
				SDL_SetWindowMouseGrab( SDL_window, false );
			} else {
				SDL_SetWindowRelativeMouseMode( SDL_window, true );
				SDL_SetWindowMouseGrab( SDL_window, true );
			}

			in_nograb->modified = qfalse;
		}
	}

	mouseActive = qtrue;
}

/*
===============
IN_DeactivateMouse
===============
*/
static void IN_DeactivateMouse( void )
{
	if( !SDL_WasInit( SDL_INIT_VIDEO ) )
		return;

	// Always show the cursor when the mouse is disabled,
	// but not when fullscreen
	// SHOW AND HIDE ARE TWO FUNCTIONS NOW, rather than one taking a flag - and
	// the flag was an int that also had a "query" value, which is how the same
	// call could mean three things.
	if( !Cvar_VariableIntegerValue("r_fullscreen") )
		SDL_ShowCursor( );

	if( !mouseAvailable )
		return;

	if( mouseActive )
	{
		IN_GobbleMotionEvents( );

		SDL_SetWindowMouseGrab( SDL_window, false );
		SDL_SetWindowRelativeMouseMode( SDL_window, false );

		// Don't warp the mouse unless the cursor is within the window
		if( SDL_GetWindowFlags( SDL_window ) & SDL_WINDOW_MOUSE_FOCUS )
			SDL_WarpMouseInWindow( SDL_window, cls.glconfig.vidWidth / 2, cls.glconfig.vidHeight / 2 );

		mouseActive = qfalse;
	}
}

// We translate axes movement into keypresses
static int joy_keys[16] = {
	A_CURSOR_LEFT, A_CURSOR_RIGHT,
	A_CURSOR_UP, A_CURSOR_DOWN,
	A_JOY16, A_JOY17,
	A_JOY18, A_JOY19,
	A_JOY20, A_JOY21,
	A_JOY22, A_JOY23,
	A_JOY24, A_JOY25,
	A_JOY26, A_JOY27
};

// translate hat events into keypresses
// the 4 highest buttons are used for the first hat ...
static int hat_keys[16] = {
	A_JOY28, A_JOY29,
	A_JOY30, A_JOY31,
	A_JOY24, A_JOY25,
	A_JOY26, A_JOY27,
	A_JOY20, A_JOY21,
	A_JOY22, A_JOY23,
	A_JOY16, A_JOY17,
	A_JOY18, A_JOY19
};


struct stick_state_s
{
	qboolean buttons[16];  // !!! FIXME: these might be too many.
	unsigned int oldaxes;
	int oldaaxes[MAX_JOYSTICK_AXIS];
	unsigned int oldhats;
} stick_state;

/*
===============
IN_InitJoystick
===============
*/
static void IN_InitJoystick( void )
{
	int i = 0;
	int total = 0;
	char buf[16384] = "";
	SDL_JoystickID *joysticks = NULL;

	if (stick != NULL)
		SDL_CloseJoystick(stick);

	stick = NULL;
	memset(&stick_state, '\0', sizeof (stick_state));

	if (!SDL_WasInit(SDL_INIT_JOYSTICK))
	{
		Com_DPrintf("Calling SDL_Init(SDL_INIT_JOYSTICK)...\n");
		if (!SDL_Init(SDL_INIT_JOYSTICK))
		{
			Com_DPrintf("SDL_Init(SDL_INIT_JOYSTICK) failed: %s\n", SDL_GetError());
			return;
		}
		Com_DPrintf("SDL_Init(SDL_INIT_JOYSTICK) passed.\n");
	}

	// A LIST OF IDS, NOT A COUNT AND AN INDEX.
	//
	// SDL2 numbered joysticks 0..n-1 and the number meant "the nth device
	// attached right now", which changes when one is unplugged. SDL3 hands back
	// an array of ids that are stable for as long as a device is attached, and
	// the array has to be freed.
	//
	// in_joystickNo is still an INDEX into that array rather than an id: it is
	// a cvar somebody wrote in a config, and an id is not a number a person
	// picks. The list printed below is in the same order.
	joysticks = SDL_GetJoysticks(&total);
	Com_DPrintf("%d possible joysticks\n", total);

	// Print list and build cvar to allow ui to select joystick.
	for (i = 0; i < total; i++)
	{
		const char *name = SDL_GetJoystickNameForID(joysticks[i]);

		Q_strcat(buf, sizeof(buf), name ? name : "unnamed");
		Q_strcat(buf, sizeof(buf), "\n");
	}

	Cvar_Get( "in_availableJoysticks", buf, CVAR_ROM );

	if( !in_joystick->integer ) {
		Com_DPrintf( "Joystick is not active.\n" );
		SDL_free(joysticks);
		SDL_QuitSubSystem(SDL_INIT_JOYSTICK);
		return;
	}

	in_joystickNo = Cvar_Get( "in_joystickNo", "0", CVAR_ARCHIVE_ND ,
		"which SDL joystick to open, reset to 0 if out of range" );
	if( in_joystickNo->integer < 0 || in_joystickNo->integer >= total )
		Cvar_Set( "in_joystickNo", "0" );

	in_joystickUseAnalog = Cvar_Get( "in_joystickUseAnalog", "0", CVAR_ARCHIVE_ND ,
		"1 sends axes as analog values, 0 turns axis deflection into button presses" );

	in_joystickThreshold = Cvar_Get( "joy_threshold", "0.15", CVAR_ARCHIVE_ND ,
		"joystick dead zone as a fraction of full axis deflection" );

	stick = (total > 0) ? SDL_OpenJoystick( joysticks[in_joystickNo->integer] ) : NULL;

	if (stick == NULL) {
		Com_DPrintf( "No joystick opened.\n" );
		SDL_free(joysticks);
		return;
	}

	Com_DPrintf( "Joystick %d opened\n", in_joystickNo->integer );
	Com_DPrintf( "Name:       %s\n", SDL_GetJoystickName(stick) );
	Com_DPrintf( "Axes:       %d\n", SDL_GetNumJoystickAxes(stick) );
	Com_DPrintf( "Hats:       %d\n", SDL_GetNumJoystickHats(stick) );
	Com_DPrintf( "Buttons:    %d\n", SDL_GetNumJoystickButtons(stick) );
	Com_DPrintf( "Balls:      %d\n", SDL_GetNumJoystickBalls(stick) );
	Com_DPrintf( "Use Analog: %s\n", in_joystickUseAnalog->integer ? "Yes" : "No" );
	Com_DPrintf( "Threshold: %f\n", in_joystickThreshold->value );

	SDL_free(joysticks);

	// EVENTS OFF, POLLING ON, which is what SDL_QUERY meant here. This file
	// reads the stick in IN_JoyMove rather than waiting for events, so the
	// events are the ones nobody reads - and in SDL2 the call to ask was the
	// same one used to set, with a magic value for "just tell me".
	SDL_SetJoystickEventsEnabled(false);
}

/*
===============
IN_PushKey_f

Puts a key event into SDL'S OWN QUEUE, so a lane can prove that a key reaches
the engine THROUGH SDL rather than around it.

The bench has always injected input above this layer - inspector_key hands the
interface a key that never came from anywhere - and that was written down as a
hole before the SDL3 move and left open through it. What it means is that every
lane could be green with the translation below completely wrong: the interface
is clicked and photographed, and nothing between an event and fakeAscii_t is
executed at all.

SDL_PushEvent is what closes it without a new dependency. The alternative was
synthesising an X key with XTest, which needs a tool on the build machine, on
the runner and in the container, and still only proves that X can talk to SDL.
This goes in at SDL's queue and comes out of SDL_PollEvent inside
IN_ProcessEvents, so SDL's own types, this file's translation table, the numpad
rules and Sys_QueEvent all run exactly as they do for a person's keyboard. What
it does NOT prove is that a physical keypress reaches SDL. That part is SDL's
job, it did not change in the port, and saying so is cheaper than pretending
otherwise.

The name is SDL's - "a", "Return", "F1", "Keypad 4" - because the point is to
name the key the way the layer under test names it, and SDL_GetKeyFromName is
the same function that reads a person's config.

Down and up together: a key that goes down and never comes up leaves the engine
holding it, and every check after this one in the same run would be measuring
that instead.
===============
*/
static void IN_PushKey_f( void )
{
	SDL_Keycode		sym;
	SDL_Scancode	scancode;
	SDL_Event		ev;
	SDL_Keymod		mod = SDL_KMOD_NONE;

	if ( Cmd_Argc() < 2 ) {
		Com_Printf( "usage: in_pushkey <name>   (SDL's name for the key: a, Return, F1)\n" );
		return;
	}

	sym = SDL_GetKeyFromName( Cmd_Argv( 1 ) );

	if ( sym == SDLK_UNKNOWN ) {
		Com_Printf( "in_pushkey: SDL does not know a key called \"%s\"\n", Cmd_Argv( 1 ) );
		return;
	}

	scancode = SDL_GetScancodeFromKey( sym, &mod );

	// The key catcher is printed with it, and that is not decoration. A plain
	// binding only runs when nothing is catching keys - see CL_ParseBinding -
	// so a lane that says "the binding did not fire" is otherwise unable to
	// distinguish a broken translation from a console somebody left open.
	Com_Printf( "in_pushkey: %s as scancode 0x%02x sym 0x%02x, catcher %i state %i\n",
		SDL_GetKeyName( sym ), (unsigned)scancode, (unsigned)sym,
		Key_GetCatcher(), (int)cls.state );

	memset( &ev, 0, sizeof( ev ) );
	ev.type = SDL_EVENT_KEY_DOWN;
	ev.key.scancode = scancode;
	ev.key.key = sym;
	ev.key.mod = mod;
	ev.key.down = true;

	if ( !SDL_PushEvent( &ev ) ) {
		Com_Printf( "in_pushkey: SDL would not take the event: %s\n", SDL_GetError() );
		return;
	}

	ev.type = SDL_EVENT_KEY_UP;
	ev.key.down = false;

	if ( !SDL_PushEvent( &ev ) ) {
		Com_Printf( "in_pushkey: SDL would not take the release: %s\n", SDL_GetError() );
	}
}

/*
===============
IN_PushMouse_f

A MOUSE EVENT THAT GOES IN WHERE A REAL ONE DOES, and it exists because the
bench had no such thing.

Every lane that clicks a document does it through inspector_click, which calls
the RmlUi context's ProcessMouseMove and ProcessMouseButtonDown directly. That
covers everything from the hit test down - which element was under the point,
which listener fired, which cvar moved - and none of the half above it: not
CL_MouseOwner, not CL_RmlWantsMouse, not the pointer this engine draws. So a
defect in the ROUTING of the pointer is invisible here, and one lived in the
tree for five days: the pointer was handed to a document only on the one screen
that has a settings list, so the main menu, the save list, the datapad, the
character screen, the force screen, the missions screen and the moves screen had
no cursor at all. Reported from a real build, not from this bench.

Same shape as in_pushkey above and for the same reason: SDL_PushEvent puts the
event in SDL's own queue, so it comes back out of SDL_PollEvent inside
IN_ProcessEvents and everything after that - the translation, Sys_QueEvent,
CL_MouseEvent, CL_MouseOwner, CL_RmlMouseMove - runs exactly as it does for a
person's mouse. What it does not prove is that a physical mouse reaches SDL.

RELATIVE, because that is what the event carries and what the engine reads:
SDL_EVENT_MOUSE_MOTION is handed on as e.motion.xrel and yrel, and the pointer
inside the interface accumulates them. To get somewhere absolute, push a delta
big enough to hit the clamp - the pointer stops at the edge of the document - and
then push the offset from there. mouseowner prints where it ended up.

    in_pushmouse <dx> <dy> [click]
===============
*/
void IN_PushMouseDelta( int dx, int dy, qboolean click )
{
	SDL_Event	ev;

	// The mouse being ACTIVE is the first thing that can be wrong and the
	// hardest to see: IN_ProcessEvents drops motion outright when it is not,
	// so a lane whose pointer never moves would otherwise have to guess
	// between "the event was refused", "the routing dropped it" and "the
	// document ignored it".
	Com_Printf( "in_pushmouse: %i %i%s, mouse %s, catcher %i\n",
		dx, dy, click ? " and a click" : "",
		mouseActive ? "active" : "NOT active", Key_GetCatcher() );

	if ( dx || dy ) {
		memset( &ev, 0, sizeof( ev ) );
		ev.type = SDL_EVENT_MOUSE_MOTION;
		ev.motion.xrel = (float)dx;
		ev.motion.yrel = (float)dy;

		if ( !SDL_PushEvent( &ev ) ) {
			Com_Printf( "in_pushmouse: SDL would not take the motion: %s\n",
				SDL_GetError() );
			return;
		}
	}

	if ( !click ) {
		return;
	}

	// Down and up together, for the reason in_pushkey gives: a button that goes
	// down and never comes up leaves the engine holding it, and every check
	// after this one in the same run would be measuring that instead.
	memset( &ev, 0, sizeof( ev ) );
	ev.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
	ev.button.button = SDL_BUTTON_LEFT;
	ev.button.down = true;
	ev.button.clicks = 1;

	if ( !SDL_PushEvent( &ev ) ) {
		Com_Printf( "in_pushmouse: SDL would not take the press: %s\n",
			SDL_GetError() );
		return;
	}

	ev.type = SDL_EVENT_MOUSE_BUTTON_UP;
	ev.button.down = false;

	if ( !SDL_PushEvent( &ev ) ) {
		Com_Printf( "in_pushmouse: SDL would not take the release: %s\n",
			SDL_GetError() );
	}
}

// The console's way in. Split from the function above so that something which
// knows WHERE it wants the pointer - the interface, which is the only thing that
// knows where an element is - can aim without going through a string.
static void IN_PushMouse_f( void )
{
	if ( Cmd_Argc() < 3 ) {
		Com_Printf( "usage: in_pushmouse <dx> <dy> [click]   (relative, like the "
			"event SDL sends)\n" );
		return;
	}

	IN_PushMouseDelta( atoi( Cmd_Argv( 1 ) ), atoi( Cmd_Argv( 2 ) ),
		( Cmd_Argc() > 3 && !Q_stricmp( Cmd_Argv( 3 ), "click" ) )
			? qtrue : qfalse );
}

void IN_Init( void *windowData )
{
	if( !SDL_WasInit( SDL_INIT_VIDEO ) )
	{
		Com_Error( ERR_FATAL, "IN_Init called before SDL_Init( SDL_INIT_VIDEO )" );
		return;
	}

	SDL_window = (SDL_Window *)windowData;

	Com_DPrintf( "\n------- Input Initialization -------\n" );

	// joystick variables
	in_keyboardDebug = Cvar_Get( "in_keyboardDebug", "0", CVAR_ARCHIVE_ND ,
		"1 prints scancode, keysym and character for every key event" );

	in_joystick = Cvar_Get( "in_joystick", "0", CVAR_ARCHIVE_ND|CVAR_LATCH ,
		"1 opens a joystick and reads it, 0 does not" );

	// mouse variables
	in_mouse = Cvar_Get( "in_mouse", "1", CVAR_ARCHIVE ,
		"0 no mouse, 1 raw relative input, 2 warp-based input" );
	in_nograb = Cvar_Get( "in_nograb", "0", CVAR_ARCHIVE_ND ,
		"1 stops grabbing the mouse in a window, and forbids fullscreen" );

	// TEXT INPUT BELONGS TO A WINDOW NOW. It used to be a mode of the process,
	// which is why it had no argument.
	SDL_StartTextInput( SDL_window );

	mouseAvailable = (qboolean)( in_mouse->value != 0 );

	// WARP-BASED RELATIVE INPUT IS NOT A CHOICE ANY MORE.
	//
	// in_mouse 2 asked SDL to fake relative motion by warping the pointer back
	// to the middle of the window after every read - a workaround for drivers
	// and window managers that got raw input wrong. SDL3 has no such hint: it
	// decides for itself, per platform, and relative mode is a property of the
	// window. So the cvar keeps its meaning as far as it can - nought is still
	// no mouse - and 2 now says the same thing as 1, out loud, rather than
	// silently setting a hint nothing reads.
	if ( in_mouse->integer == 2 ) {
		Com_Printf( "in_mouse 2 asked for warp-based mouse input, which SDL3 "
			"chooses for itself; using ordinary relative input\n" );
	}

	IN_DeactivateMouse( );

	const SDL_WindowFlags appState = SDL_GetWindowFlags( SDL_window );
	Cvar_SetValue( "com_unfocused", ( appState & SDL_WINDOW_INPUT_FOCUS ) == 0 );
	Cvar_SetValue( "com_minimized", ( appState & SDL_WINDOW_MINIMIZED ) != 0 );

	IN_InitJoystick( );

	// Put a key event into SDL's queue, by SDL's name for the key.
	Cmd_AddCommand( "in_pushkey", IN_PushKey_f );
	Cmd_AddCommand( "in_pushmouse", IN_PushMouse_f );

	Com_DPrintf( "------------------------------------\n" );
}

// ConvertUTF32ToExpectedCharset used to be here: two hundred lines mapping code
// points onto single bytes of Windows-1251, because everything downstream - the
// edit fields, the console buffer, the font - was one byte per character. All
// three are UTF-8 now, so a code point travels from the keyboard to the atlas
// without being asked which codepage it belongs to.
/*
===============
IN_ProcessEvents
===============
*/
void SNDDMA_Activate( qboolean activate );
static void IN_ProcessEvents( void )
{
	SDL_Event e;
	fakeAscii_t key = A_NULL;
	static fakeAscii_t lastKeyDown = A_NULL;

	if( !SDL_WasInit( SDL_INIT_VIDEO ) )
			return;

	while( SDL_PollEvent( &e ) )
	{
		switch( e.type )
		{
			case SDL_EVENT_KEY_DOWN:
			{
				// THE THREE FIELDS, GATHERED. See jkxKeysym_t: SDL3 puts them
				// on the event and this file rewrites two of them, so they are
				// copied out and the copy is what travels.
				jkxKeysym_t keysym = { e.key.scancode, e.key.key, e.key.mod };

				key = IN_TranslateSDLToJKKey( &keysym, qtrue );
				if ( key != A_NULL )
					Sys_QueEvent( 0, SE_KEY, key, qtrue, 0, NULL );

				if ( key == A_BACKSPACE )
					Sys_QueEvent( 0, SE_CHAR, CTRL('h'), qfalse, 0, NULL);
				else if ( kg.keys[A_CTRL].down && key >= A_CAP_A && key <= A_CAP_Z )
					Sys_QueEvent( 0, SE_CHAR, CTRL(tolower(key)), qfalse, 0, NULL );

				lastKeyDown = key;
				break;
			}

			case SDL_EVENT_KEY_UP:
			{
				jkxKeysym_t keysym = { e.key.scancode, e.key.key, e.key.mod };

				key = IN_TranslateSDLToJKKey( &keysym, qfalse );
				if( key != A_NULL )
					Sys_QueEvent( 0, SE_KEY, key, qfalse, 0, NULL );

				lastKeyDown = A_NULL;
				break;
			}

			case SDL_EVENT_TEXT_INPUT:
				if( lastKeyDown != A_CONSOLE )
				{
					// CONST NOW, because the text belongs to SDL and is freed
					// with the event rather than copied into it.
					const char *c = e.text.text;

					// Quick and dirty UTF-8 to UTF-32 conversion
					while( *c )
					{
						uint32_t utf32 = ConvertUTF8ToUTF32( c, &c );
						if( utf32 != 0 )
						{
							if( IN_IsConsoleKey( A_NULL, utf32 ) && !cl_consoleUseScanCode->integer )
							{
								Sys_QueEvent( 0, SE_KEY, A_CONSOLE, qtrue, 0, NULL );
								Sys_QueEvent( 0, SE_KEY, A_CONSOLE, qfalse, 0, NULL );
							}
							else
							{
								// The code point, not a byte of Windows-1251.
								// SE_CHAR carries an int and always did; what it
								// carried was squeezed through a 256 entry table
								// on the way, and everything outside that page -
								// which is most of the world - arrived as a
								// question mark or as nothing.
								Sys_QueEvent( 0, SE_CHAR, (int)utf32, 0, 0, NULL );
							}
						}
					}
				}
				break;

			case SDL_EVENT_MOUSE_MOTION:
				if ( mouseActive )
				{
					if ( !e.motion.xrel && !e.motion.yrel )
						break;
					Sys_QueEvent( 0, SE_MOUSE, e.motion.xrel, e.motion.yrel, 0, NULL );
				}
				break;

			case SDL_EVENT_MOUSE_BUTTON_DOWN:
			case SDL_EVENT_MOUSE_BUTTON_UP:
				{
					unsigned short b;
					switch( e.button.button )
					{
						case SDL_BUTTON_LEFT:	b = A_MOUSE1;     break;
						case SDL_BUTTON_MIDDLE:	b = A_MOUSE3;     break;
						case SDL_BUTTON_RIGHT:	b = A_MOUSE2;     break;
						case SDL_BUTTON_X1:		b = A_MOUSE4;     break;
						case SDL_BUTTON_X2:		b = A_MOUSE5;     break;
						default: b = A_AUX0 + ( e.button.button - 6 ) % 32; break;
					}
					Sys_QueEvent( 0, SE_KEY, b,
						( e.type == SDL_EVENT_MOUSE_BUTTON_DOWN ? qtrue : qfalse ), 0, NULL );
				}
				break;

			// A WHEEL TURN IS A FLOAT NOW. A notched wheel still reports one
			// per notch, so the comparisons are unchanged; a trackpad reports
			// fractions, and a fraction of a notch is still a turn in that
			// direction.
			case SDL_EVENT_MOUSE_WHEEL:
				if( e.wheel.y > 0.0f )
				{
					Sys_QueEvent( 0, SE_KEY, A_MWHEELUP, qtrue, 0, NULL );
					Sys_QueEvent( 0, SE_KEY, A_MWHEELUP, qfalse, 0, NULL );
				}
				else if( e.wheel.y < 0.0f )
				{
					Sys_QueEvent( 0, SE_KEY, A_MWHEELDOWN, qtrue, 0, NULL );
					Sys_QueEvent( 0, SE_KEY, A_MWHEELDOWN, qfalse, 0, NULL );
				}
				break;

			case SDL_EVENT_QUIT:
				Cbuf_ExecuteText(EXEC_NOW, "quit Closed window\n");
				break;

			// A WINDOW EVENT IS ITS OWN EVENT NOW.
			//
			// SDL2 had one SDL_WINDOWEVENT with a second switch inside it on
			// e.window.event. SDL3 gives each of them a type of its own, which
			// is why these are cases of the outer switch - and why a window
			// event this engine does not care about now falls to the default
			// below instead of into an inner switch that ignored it.
			case SDL_EVENT_WINDOW_MINIMIZED:
				Cvar_SetValue( "com_minimized", 1 );
				break;

			case SDL_EVENT_WINDOW_RESTORED:
			case SDL_EVENT_WINDOW_MAXIMIZED:
				Cvar_SetValue( "com_minimized", 0 );
				break;

			case SDL_EVENT_WINDOW_FOCUS_LOST:
				Cvar_SetValue( "com_unfocused", 1 );
				SNDDMA_Activate( qfalse );
				break;

			case SDL_EVENT_WINDOW_FOCUS_GAINED:
				Cvar_SetValue( "com_unfocused", 0 );
				SNDDMA_Activate( qtrue );
				break;

			default:
				break;
		}
	}
}

/*
===============
IN_JoyMove
===============
*/
static void IN_JoyMove( void )
{
	unsigned int axes = 0;
	unsigned int hats = 0;
	int total = 0;
	int i = 0;

	if (!stick)
		return;

	SDL_UpdateJoysticks();

	// update the ball state.
	total = SDL_GetNumJoystickBalls(stick);
	if (total > 0)
	{
		int balldx = 0;
		int balldy = 0;
		for (i = 0; i < total; i++)
		{
			int dx = 0;
			int dy = 0;
			SDL_GetJoystickBall(stick, i, &dx, &dy);
			balldx += dx;
			balldy += dy;
		}
		if (balldx || balldy)
		{
			// !!! FIXME: is this good for stick balls, or just mice?
			// Scale like the mouse input...
			if (abs(balldx) > 1)
				balldx *= 2;
			if (abs(balldy) > 1)
				balldy *= 2;
			Sys_QueEvent( 0, SE_MOUSE, balldx, balldy, 0, NULL );
		}
	}

	// now query the stick buttons...
	total = SDL_GetNumJoystickButtons(stick);
	if (total > 0)
	{
		if (total > (int)ARRAY_LEN(stick_state.buttons))
			total = ARRAY_LEN(stick_state.buttons);
		for (i = 0; i < total; i++)
		{
			qboolean pressed = (qboolean)(SDL_GetJoystickButton(stick, i) != 0);
			if (pressed != stick_state.buttons[i])
			{
				Sys_QueEvent( 0, SE_KEY, A_JOY1 + i, pressed, 0, NULL );
				stick_state.buttons[i] = pressed;
			}
		}
	}

	// look at the hats...
	total = SDL_GetNumJoystickHats(stick);
	if (total > 0)
	{
		if (total > 4) total = 4;
		for (i = 0; i < total; i++)
		{
			((Uint8 *)&hats)[i] = SDL_GetJoystickHat(stick, i);
		}
	}

	// update hat state
	if (hats != stick_state.oldhats)
	{
		for( i = 0; i < 4; i++ ) {
			if( ((Uint8 *)&hats)[i] != ((Uint8 *)&stick_state.oldhats)[i] ) {
				// release event
				switch( ((Uint8 *)&stick_state.oldhats)[i] ) {
					case SDL_HAT_UP:
						Sys_QueEvent( 0, SE_KEY, hat_keys[4*i + 0], qfalse, 0, NULL );
						break;
					case SDL_HAT_RIGHT:
						Sys_QueEvent( 0, SE_KEY, hat_keys[4*i + 1], qfalse, 0, NULL );
						break;
					case SDL_HAT_DOWN:
						Sys_QueEvent( 0, SE_KEY, hat_keys[4*i + 2], qfalse, 0, NULL );
						break;
					case SDL_HAT_LEFT:
						Sys_QueEvent( 0, SE_KEY, hat_keys[4*i + 3], qfalse, 0, NULL );
						break;
					case SDL_HAT_RIGHTUP:
						Sys_QueEvent( 0, SE_KEY, hat_keys[4*i + 0], qfalse, 0, NULL );
						Sys_QueEvent( 0, SE_KEY, hat_keys[4*i + 1], qfalse, 0, NULL );
						break;
					case SDL_HAT_RIGHTDOWN:
						Sys_QueEvent( 0, SE_KEY, hat_keys[4*i + 2], qfalse, 0, NULL );
						Sys_QueEvent( 0, SE_KEY, hat_keys[4*i + 1], qfalse, 0, NULL );
						break;
					case SDL_HAT_LEFTUP:
						Sys_QueEvent( 0, SE_KEY, hat_keys[4*i + 0], qfalse, 0, NULL );
						Sys_QueEvent( 0, SE_KEY, hat_keys[4*i + 3], qfalse, 0, NULL );
						break;
					case SDL_HAT_LEFTDOWN:
						Sys_QueEvent( 0, SE_KEY, hat_keys[4*i + 2], qfalse, 0, NULL );
						Sys_QueEvent( 0, SE_KEY, hat_keys[4*i + 3], qfalse, 0, NULL );
						break;
					default:
						break;
				}
				// press event
				switch( ((Uint8 *)&hats)[i] ) {
					case SDL_HAT_UP:
						Sys_QueEvent( 0, SE_KEY, hat_keys[4*i + 0], qtrue, 0, NULL );
						break;
					case SDL_HAT_RIGHT:
						Sys_QueEvent( 0, SE_KEY, hat_keys[4*i + 1], qtrue, 0, NULL );
						break;
					case SDL_HAT_DOWN:
						Sys_QueEvent( 0, SE_KEY, hat_keys[4*i + 2], qtrue, 0, NULL );
						break;
					case SDL_HAT_LEFT:
						Sys_QueEvent( 0, SE_KEY, hat_keys[4*i + 3], qtrue, 0, NULL );
						break;
					case SDL_HAT_RIGHTUP:
						Sys_QueEvent( 0, SE_KEY, hat_keys[4*i + 0], qtrue, 0, NULL );
						Sys_QueEvent( 0, SE_KEY, hat_keys[4*i + 1], qtrue, 0, NULL );
						break;
					case SDL_HAT_RIGHTDOWN:
						Sys_QueEvent( 0, SE_KEY, hat_keys[4*i + 2], qtrue, 0, NULL );
						Sys_QueEvent( 0, SE_KEY, hat_keys[4*i + 1], qtrue, 0, NULL );
						break;
					case SDL_HAT_LEFTUP:
						Sys_QueEvent( 0, SE_KEY, hat_keys[4*i + 0], qtrue, 0, NULL );
						Sys_QueEvent( 0, SE_KEY, hat_keys[4*i + 3], qtrue, 0, NULL );
						break;
					case SDL_HAT_LEFTDOWN:
						Sys_QueEvent( 0, SE_KEY, hat_keys[4*i + 2], qtrue, 0, NULL );
						Sys_QueEvent( 0, SE_KEY, hat_keys[4*i + 3], qtrue, 0, NULL );
						break;
					default:
						break;
				}
			}
		}
	}

	// save hat state
	stick_state.oldhats = hats;

	// finally, look at the axes...
	total = SDL_GetNumJoystickAxes(stick);
	if (total > 0)
	{
		if (in_joystickUseAnalog->integer)
		{
			if (total > MAX_JOYSTICK_AXIS) total = MAX_JOYSTICK_AXIS;
			for (i = 0; i < total; i++)
			{
				Sint16 axis = SDL_GetJoystickAxis(stick, i);
				float f = ( (float) abs(axis) ) / 32767.0f;

				if( f < in_joystickThreshold->value ) axis = 0;

				if ( axis != stick_state.oldaaxes[i] )
				{
					Sys_QueEvent( 0, SE_JOYSTICK_AXIS, i, axis, 0, NULL );
					stick_state.oldaaxes[i] = axis;
				}
			}
		}
		else
		{
			if (total > 16) total = 16;
			for (i = 0; i < total; i++)
			{
				Sint16 axis = SDL_GetJoystickAxis(stick, i);
				float f = ( (float) axis ) / 32767.0f;
				if( f < -in_joystickThreshold->value ) {
					axes |= ( 1 << ( i * 2 ) );
				} else if( f > in_joystickThreshold->value ) {
					axes |= ( 1 << ( ( i * 2 ) + 1 ) );
				}
			}
		}
	}

	/* Time to update axes state based on old vs. new. */
	if (axes != stick_state.oldaxes)
	{
		for( i = 0; i < 16; i++ ) {
			if( ( axes & ( 1 << i ) ) && !( stick_state.oldaxes & ( 1 << i ) ) ) {
				Sys_QueEvent( 0, SE_KEY, joy_keys[i], qtrue, 0, NULL );
			}

			if( !( axes & ( 1 << i ) ) && ( stick_state.oldaxes & ( 1 << i ) ) ) {
				Sys_QueEvent( 0, SE_KEY, joy_keys[i], qfalse, 0, NULL );
			}
		}
	}

	/* Save for future generations. */
	stick_state.oldaxes = axes;
}


void IN_Frame (void) {
	qboolean loading;

	IN_JoyMove( );

	// If not DISCONNECTED (main menu) or ACTIVE (in game), we're loading
	loading = (qboolean)( cls.state != CA_DISCONNECTED && cls.state != CA_ACTIVE );

	// THE CONSOLE LETS THE MOUSE GO, unless the console has something to click.
	//
	// Dropping the mouse when the console comes down is right for a console that
	// is a wall of text: the pointer is free for the desktop while you read.
	// It is wrong for this one. The console is a document now with a drawer of
	// settings down its right hand edge, every row of which is clicked - and a
	// panel whose rows do not respond to the pointer looks broken rather than
	// looking ungrabbed.
	//
	// Found the only way it could be: the panel was built, the rows highlighted
	// on hover in the bench's synthetic clicks, and on a real machine the
	// pointer did not move at all. Nothing was wrong downstream; the motion
	// never arrived, because SDL was not being asked for it.
	if( !cls.glconfig.isFullscreen && ( Key_GetCatcher( ) & KEYCATCH_CONSOLE )
		&& !CL_ConsoleWantsMouse() )
	{
		// Console is down in windowed mode, and it is the old one
		IN_DeactivateMouse( );
	}
	else if( !cls.glconfig.isFullscreen && loading && !cls.cursorActive )
	{
		// Loading in windowed mode
		IN_DeactivateMouse( );
	}
	else if( !( SDL_GetWindowFlags( SDL_window ) & SDL_WINDOW_INPUT_FOCUS ) )
	{
		// Window not got focus
		IN_DeactivateMouse( );
	}
	else
		IN_ActivateMouse( );

	IN_ProcessEvents( );
}

/*
===============
IN_ShutdownJoystick
===============
*/
static void IN_ShutdownJoystick( void )
{
	if ( !SDL_WasInit( SDL_INIT_JOYSTICK ) )
		return;

	if (stick)
	{
		SDL_CloseJoystick(stick);
		stick = NULL;
	}

	SDL_QuitSubSystem(SDL_INIT_JOYSTICK);
}

void IN_Shutdown( void ) {
	Cmd_RemoveCommand( "in_pushkey" );
	Cmd_RemoveCommand( "in_pushmouse" );

	SDL_StopTextInput( SDL_window );

	IN_DeactivateMouse( );
	mouseAvailable = qfalse;

	IN_ShutdownJoystick( );

	SDL_window = NULL;
}

/*
===============
IN_Restart
===============
*/
void IN_Restart( void )
{
	IN_ShutdownJoystick( );
	IN_Init( SDL_window );
}
