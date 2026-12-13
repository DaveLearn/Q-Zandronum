// SDL2 input layer.
//
// Ported from the SDL 1.2 version. Differences that matter:
//  - Keys are read by scancode (layout independent) and mapped to the
//    DirectInput-style codes the binding system uses.
//  - Typed text comes from SDL_TEXTINPUT (UTF-8) instead of keysym.unicode.
//  - In-game mouse look uses SDL relative mouse mode; in the browser this is
//    Pointer Lock. Motion is accumulated from events rather than polled.
//  - The wheel has its own event and is turned into key presses here.
//  - Focus changes come from window events.

#include <SDL.h>
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#include <emscripten/html5.h>
#endif
#include <ctype.h>
#include "doomtype.h"
#include "c_dispatch.h"
#include "doomdef.h"
#include "doomstat.h"
#include "m_argv.h"
#include "i_input.h"
#include "v_video.h"

#include "d_main.h"
#include "d_event.h"
#include "d_gui.h"
#include "c_console.h"
#include "c_cvars.h"
#include "i_system.h"
#include "dikeys.h"
#include "templates.h"
#include "s_sound.h"
// [BB] New #includes.
#include "chat.h"
#include "textures/textures.h"
#include "gi.h"
#include "network.h"
#include "c_bind.h"
#include "menu/menu.h"

static void I_CheckGUICapture ();
static void I_CheckNativeMouse ();

bool GUICapture;
static bool NativeMouse = true;
static bool WindowHasFocus = true;

// Relative motion collected from SDL_MOUSEMOTION since the last MouseRead.
static int MouseAccumX, MouseAccumY;

#ifdef __EMSCRIPTEN__
// Browser mouse policy: the game only listens to the mouse while the page
// has captured it with pointer lock (the page requests that on a click; Esc
// releases it). Under pointer lock the system cursor is hidden, so menus and
// the console get a virtual cursor moved by mouse motion and drawn by
// I_DrawBrowserCursor.
static bool PointerLocked;
static int VCursorX = -1, VCursorY = -1;

static bool BrowserPointerLocked ()
{
	EmscriptenPointerlockChangeEvent status;
	return emscripten_get_pointerlock_status (&status) == EMSCRIPTEN_RESULT_SUCCESS && status.isActive;
}

// Browsers keep Esc for themselves: it releases the mouse and the game never
// sees it. So the page calls I_BrowserMenuKey on Shift+Backspace, which
// stands in for Esc while the game has the mouse: it opens the menu and backs
// out of it. Not while typing (chat, console, a menu's text field): it
// returns false and the page lets the key through as an ordinary Backspace.
// The page also calls I_BrowserEscReleased when Esc took the mouse away, so
// that an Esc pressed inside a menu still backs out of it.
static void PushEscape ()
{
	SDL_Event ev;
	memset (&ev, 0, sizeof(ev));
	ev.type = SDL_KEYDOWN;
	ev.key.state = SDL_PRESSED;
	ev.key.keysym.scancode = SDL_SCANCODE_ESCAPE;
	ev.key.keysym.sym = SDLK_ESCAPE;
	SDL_PushEvent (&ev);
	ev.type = SDL_KEYUP;
	ev.key.state = SDL_RELEASED;
	SDL_PushEvent (&ev);
}

extern "C" EMSCRIPTEN_KEEPALIVE int I_BrowserMenuKey ()
{
	if (!PointerLocked || CHAT_GetChatMode () != CHATMODE_NONE)
		return 0;
	if (menuactive != MENU_Off)
	{
		if (menuactive == MENU_WaitKey || DMenu::CurrentMenu == NULL || !DMenu::CurrentMenu->TranslateKeyboardEvents ())
			return 0;
	}
	else if (ConsoleState != c_up && ConsoleState != c_rising)
		return 0;
	PushEscape ();
	return 1;
}

// Runs a console command for the page (debugging, page features).
extern "C" EMSCRIPTEN_KEEPALIVE void I_BrowserCommand (const char *text)
{
	FString copy = text;
	AddCommandString (copy.LockBuffer ());
	copy.UnlockBuffer ();
}

extern "C" EMSCRIPTEN_KEEPALIVE void I_BrowserEscReleased ()
{
	if (menuactive != MENU_Off) PushEscape ();
}
#endif

extern int paused;

CVAR (Bool,  use_mouse,				true, CVAR_ARCHIVE|CVAR_GLOBALCONFIG)
CVAR (Bool,  m_noprescale,			true, CVAR_ARCHIVE|CVAR_GLOBALCONFIG)
CVAR (Bool,	 m_filter,				false, CVAR_ARCHIVE|CVAR_GLOBALCONFIG)
CVAR (Bool,  sdl_nokeyrepeat,		false, CVAR_ARCHIVE|CVAR_GLOBALCONFIG)

// [EP] Allows to keep the sound turned on, when the client is not the active app.
CVAR (Bool,	 cl_soundwhennotactive, true, CVAR_ARCHIVE|CVAR_GLOBALCONFIG)

extern int WaitingForKey;
extern constate_e ConsoleState;

// SDL scancode -> DirectInput key code. Filled by InitKeyMap.
static BYTE ScancodeToDIK[SDL_NUM_SCANCODES];
static BYTE DownState[SDL_NUM_SCANCODES];

static const struct { SDL_Scancode sc; BYTE dik; } KeyMapTable[] =
{
	{ SDL_SCANCODE_ESCAPE, DIK_ESCAPE },
	{ SDL_SCANCODE_1, DIK_1 }, { SDL_SCANCODE_2, DIK_2 }, { SDL_SCANCODE_3, DIK_3 },
	{ SDL_SCANCODE_4, DIK_4 }, { SDL_SCANCODE_5, DIK_5 }, { SDL_SCANCODE_6, DIK_6 },
	{ SDL_SCANCODE_7, DIK_7 }, { SDL_SCANCODE_8, DIK_8 }, { SDL_SCANCODE_9, DIK_9 },
	{ SDL_SCANCODE_0, DIK_0 },
	{ SDL_SCANCODE_MINUS, DIK_MINUS }, { SDL_SCANCODE_EQUALS, DIK_EQUALS },
	{ SDL_SCANCODE_BACKSPACE, DIK_BACK }, { SDL_SCANCODE_TAB, DIK_TAB },
	{ SDL_SCANCODE_Q, DIK_Q }, { SDL_SCANCODE_W, DIK_W }, { SDL_SCANCODE_E, DIK_E },
	{ SDL_SCANCODE_R, DIK_R }, { SDL_SCANCODE_T, DIK_T }, { SDL_SCANCODE_Y, DIK_Y },
	{ SDL_SCANCODE_U, DIK_U }, { SDL_SCANCODE_I, DIK_I }, { SDL_SCANCODE_O, DIK_O },
	{ SDL_SCANCODE_P, DIK_P },
	{ SDL_SCANCODE_LEFTBRACKET, DIK_LBRACKET }, { SDL_SCANCODE_RIGHTBRACKET, DIK_RBRACKET },
	{ SDL_SCANCODE_RETURN, DIK_RETURN }, { SDL_SCANCODE_LCTRL, DIK_LCONTROL },
	{ SDL_SCANCODE_A, DIK_A }, { SDL_SCANCODE_S, DIK_S }, { SDL_SCANCODE_D, DIK_D },
	{ SDL_SCANCODE_F, DIK_F }, { SDL_SCANCODE_G, DIK_G }, { SDL_SCANCODE_H, DIK_H },
	{ SDL_SCANCODE_J, DIK_J }, { SDL_SCANCODE_K, DIK_K }, { SDL_SCANCODE_L, DIK_L },
	{ SDL_SCANCODE_SEMICOLON, DIK_SEMICOLON }, { SDL_SCANCODE_APOSTROPHE, DIK_APOSTROPHE },
	{ SDL_SCANCODE_GRAVE, DIK_GRAVE }, { SDL_SCANCODE_LSHIFT, DIK_LSHIFT },
	{ SDL_SCANCODE_BACKSLASH, DIK_BACKSLASH },
	{ SDL_SCANCODE_Z, DIK_Z }, { SDL_SCANCODE_X, DIK_X }, { SDL_SCANCODE_C, DIK_C },
	{ SDL_SCANCODE_V, DIK_V }, { SDL_SCANCODE_B, DIK_B }, { SDL_SCANCODE_N, DIK_N },
	{ SDL_SCANCODE_M, DIK_M },
	{ SDL_SCANCODE_COMMA, DIK_COMMA }, { SDL_SCANCODE_PERIOD, DIK_PERIOD },
	{ SDL_SCANCODE_SLASH, DIK_SLASH },
	// Right-hand modifiers bind like the left ones, as in the SDL 1.2 code.
	{ SDL_SCANCODE_RSHIFT, DIK_LSHIFT },
	{ SDL_SCANCODE_KP_MULTIPLY, DIK_MULTIPLY },
	{ SDL_SCANCODE_LALT, DIK_LMENU }, { SDL_SCANCODE_SPACE, DIK_SPACE },
	{ SDL_SCANCODE_CAPSLOCK, DIK_CAPITAL },
	{ SDL_SCANCODE_F1, DIK_F1 }, { SDL_SCANCODE_F2, DIK_F2 }, { SDL_SCANCODE_F3, DIK_F3 },
	{ SDL_SCANCODE_F4, DIK_F4 }, { SDL_SCANCODE_F5, DIK_F5 }, { SDL_SCANCODE_F6, DIK_F6 },
	{ SDL_SCANCODE_F7, DIK_F7 }, { SDL_SCANCODE_F8, DIK_F8 }, { SDL_SCANCODE_F9, DIK_F9 },
	{ SDL_SCANCODE_F10, DIK_F10 }, { SDL_SCANCODE_F11, DIK_F11 }, { SDL_SCANCODE_F12, DIK_F12 },
	{ SDL_SCANCODE_F13, DIK_F13 }, { SDL_SCANCODE_F14, DIK_F14 }, { SDL_SCANCODE_F15, DIK_F15 },
	{ SDL_SCANCODE_NUMLOCKCLEAR, DIK_NUMLOCK }, { SDL_SCANCODE_SCROLLLOCK, DIK_SCROLL },
	{ SDL_SCANCODE_KP_7, DIK_NUMPAD7 }, { SDL_SCANCODE_KP_8, DIK_NUMPAD8 }, { SDL_SCANCODE_KP_9, DIK_NUMPAD9 },
	{ SDL_SCANCODE_KP_MINUS, DIK_SUBTRACT },
	{ SDL_SCANCODE_KP_4, DIK_NUMPAD4 }, { SDL_SCANCODE_KP_5, DIK_NUMPAD5 }, { SDL_SCANCODE_KP_6, DIK_NUMPAD6 },
	{ SDL_SCANCODE_KP_PLUS, DIK_ADD },
	{ SDL_SCANCODE_KP_1, DIK_NUMPAD1 }, { SDL_SCANCODE_KP_2, DIK_NUMPAD2 }, { SDL_SCANCODE_KP_3, DIK_NUMPAD3 },
	{ SDL_SCANCODE_KP_0, DIK_NUMPAD0 }, { SDL_SCANCODE_KP_PERIOD, DIK_DECIMAL },
	{ SDL_SCANCODE_NONUSBACKSLASH, DIK_OEM_102 },
	{ SDL_SCANCODE_KP_EQUALS, DIK_NUMPAD_EQUALS },
	{ SDL_SCANCODE_KP_ENTER, DIK_NUMPADENTER },
	{ SDL_SCANCODE_RCTRL, DIK_LCONTROL },
	{ SDL_SCANCODE_KP_DIVIDE, DIK_DIVIDE },
	{ SDL_SCANCODE_PRINTSCREEN, DIK_SYSRQ }, { SDL_SCANCODE_SYSREQ, DIK_SYSRQ },
	{ SDL_SCANCODE_RALT, DIK_LMENU },
	{ SDL_SCANCODE_PAUSE, DIK_PAUSE },
	{ SDL_SCANCODE_HOME, DIK_HOME }, { SDL_SCANCODE_UP, DIK_UP }, { SDL_SCANCODE_PAGEUP, DIK_PRIOR },
	{ SDL_SCANCODE_LEFT, DIK_LEFT }, { SDL_SCANCODE_RIGHT, DIK_RIGHT },
	{ SDL_SCANCODE_END, DIK_END }, { SDL_SCANCODE_DOWN, DIK_DOWN }, { SDL_SCANCODE_PAGEDOWN, DIK_NEXT },
	{ SDL_SCANCODE_INSERT, DIK_INSERT }, { SDL_SCANCODE_DELETE, DIK_DELETE },
	{ SDL_SCANCODE_LGUI, DIK_LWIN }, { SDL_SCANCODE_RGUI, DIK_RWIN },
	{ SDL_SCANCODE_APPLICATION, DIK_APPS }, { SDL_SCANCODE_POWER, DIK_POWER },
	{ SDL_SCANCODE_SLEEP, DIK_SLEEP },
	{ SDL_SCANCODE_MUTE, DIK_MUTE }, { SDL_SCANCODE_VOLUMEUP, DIK_VOLUMEUP },
	{ SDL_SCANCODE_VOLUMEDOWN, DIK_VOLUMEDOWN },
	{ SDL_SCANCODE_AUDIONEXT, DIK_NEXTTRACK }, { SDL_SCANCODE_AUDIOPREV, DIK_PREVTRACK },
	{ SDL_SCANCODE_AUDIOSTOP, DIK_MEDIASTOP }, { SDL_SCANCODE_AUDIOPLAY, DIK_PLAYPAUSE },
};

static void InitKeyMap ()
{
	memset (ScancodeToDIK, 0, sizeof(ScancodeToDIK));
	for (size_t i = 0; i < countof(KeyMapTable); ++i)
	{
		ScancodeToDIK[KeyMapTable[i].sc] = KeyMapTable[i].dik;
	}
}

static void FlushDIKState (int low=0, int high=NUM_KEYS-1)
{
}

static int ModifierFlags (Uint16 mod)
{
	return ((mod & KMOD_SHIFT) ? GKM_SHIFT : 0) |
		   ((mod & KMOD_CTRL) ? GKM_CTRL : 0) |
		   ((mod & KMOD_ALT) ? GKM_ALT : 0);
}

static void I_CheckGUICapture ()
{
	bool wantCapt;

	if (menuactive == MENU_Off)
	{
		wantCapt = ConsoleState == c_down || ConsoleState == c_falling || CHAT_GetChatMode();
	}
	else
	{
		wantCapt = (menuactive == MENU_On || menuactive == MENU_OnNoPause);
	}

	if (wantCapt != GUICapture)
	{
		GUICapture = wantCapt;
		FlushDIKState ();
		memset (DownState, 0, sizeof(DownState));
		// Text events are only wanted while a menu, the console or chat is open.
		if (wantCapt)
			SDL_StartTextInput ();
		else
			SDL_StopTextInput ();
	}
}

void I_SetMouseCapture()
{
}

void I_ReleaseMouseCapture()
{
}

static void PostMouseMove (int x, int y)
{
	static int lastx = 0, lasty = 0;
	event_t ev = { 0,0,0,0,0,0,0 };

	if (m_filter)
	{
		ev.x = (x + lastx) / 2;
		ev.y = (y + lasty) / 2;
	}
	else
	{
		ev.x = x;
		ev.y = y;
	}
	lastx = x;
	lasty = y;
	if (ev.x | ev.y)
	{
		ev.type = EV_Mouse;
		D_PostEvent (&ev);
	}
}

static void MouseRead ()
{
	int x = MouseAccumX, y = MouseAccumY;
	MouseAccumX = MouseAccumY = 0;

	if (NativeMouse)
	{
		return;
	}

	if (!m_noprescale)
	{
		x *= 2;
		y *= 2;
	}
	if (x | y)
	{
		PostMouseMove (x, -y);
	}
}

static void WheelMoved(event_t *event)
{
	if (GUICapture)
	{
		if (event->type != EV_KeyUp)
		{
			event->type = EV_GUI_Event;
			event->subtype = event->data1 == KEY_MWHEELUP ? EV_GUI_WheelUp : EV_GUI_WheelDown;
			event->data1 = 0;
			event->data3 = ModifierFlags (SDL_GetModState());
			D_PostEvent(event);
		}
	}
	else
	{
		D_PostEvent(event);
	}
}

CUSTOM_CVAR(Int, mouse_capturemode, 1, CVAR_GLOBALCONFIG|CVAR_ARCHIVE)
{
	if (self < 0) self = 0;
	else if (self > 2) self = 2;
}

static bool inGame()
{
	switch (mouse_capturemode)
	{
	default:
	case 0:
		return gamestate == GS_LEVEL;
	case 1:
		return gamestate == GS_LEVEL || gamestate == GS_INTERMISSION || gamestate == GS_FINALE;
	case 2:
		return true;
	}
}

static void I_CheckNativeMouse ()
{
	bool wantNative = !WindowHasFocus || (!use_mouse || GUICapture || paused || demoplayback || !inGame());

#ifdef __EMSCRIPTEN__
	bool locked = BrowserPointerLocked ();
	if (locked != PointerLocked)
	{
		PointerLocked = locked;
		// Relative mode makes SDL report movement deltas under pointer lock.
		SDL_SetRelativeMouseMode (locked ? SDL_TRUE : SDL_FALSE);
		MouseAccumX = MouseAccumY = 0;
	}
	// Mouse look only while captured and actually in the game.
	wantNative = wantNative || !PointerLocked;
	if (wantNative != NativeMouse)
	{
		NativeMouse = wantNative;
		MouseAccumX = MouseAccumY = 0;
		if (wantNative) FlushDIKState (KEY_MOUSE1, KEY_MOUSE8);
	}
	return;
#endif

	if (wantNative != NativeMouse)
	{
		NativeMouse = wantNative;
		SDL_ShowCursor (wantNative ? 1 : 0);
		SDL_SetRelativeMouseMode (wantNative ? SDL_FALSE : SDL_TRUE);
		MouseAccumX = MouseAccumY = 0;
		if (wantNative)
		{
			FlushDIKState (KEY_MOUSE1, KEY_MOUSE8);
		}
	}
}

// Maps an SDL2 mouse button to a game key. SDL2 reports the wheel separately,
// so buttons 4 and 5 are the side (X1/X2) buttons.
static int MouseButtonToKey (Uint8 button)
{
	switch (button)
	{
	case SDL_BUTTON_LEFT:	return KEY_MOUSE1;
	case SDL_BUTTON_MIDDLE:	return KEY_MOUSE3;
	case SDL_BUTTON_RIGHT:	return KEY_MOUSE2;
	case SDL_BUTTON_X1:		return KEY_MOUSE4;
	case SDL_BUTTON_X2:		return KEY_MOUSE5;
	case 6:					return KEY_MOUSE6;
	case 7:					return KEY_MOUSE7;
	case 8:					return KEY_MOUSE8;
	default:				return 0;
	}
}

// Decodes one UTF-8 character. Returns 0 for anything that is not valid.
static unsigned DecodeUTF8 (const char *&p)
{
	const unsigned char *s = (const unsigned char *)p;
	unsigned c = *s;
	int extra;

	if (c < 0x80) { p++; return c; }
	else if ((c & 0xE0) == 0xC0) { c &= 0x1F; extra = 1; }
	else if ((c & 0xF0) == 0xE0) { c &= 0x0F; extra = 2; }
	else if ((c & 0xF8) == 0xF0) { c &= 0x07; extra = 3; }
	else { p++; return 0; }

	for (int i = 1; i <= extra; ++i)
	{
		if ((s[i] & 0xC0) != 0x80) { p += i; return 0; }
		c = (c << 6) | (s[i] & 0x3F);
	}
	p += extra + 1;
	return c;
}

static void PostGUIKey (const SDL_KeyboardEvent &key)
{
	event_t event = { 0,0,0,0,0,0,0 };
	SDL_Scancode sc = key.keysym.scancode;

	event.type = EV_GUI_Event;
	event.subtype = key.type == SDL_KEYDOWN ? EV_GUI_KeyDown : EV_GUI_KeyUp;
	event.data3 = ModifierFlags (key.keysym.mod);

	if (event.subtype == EV_GUI_KeyDown)
	{
		if (DownState[sc] || key.repeat)
		{
			if (sdl_nokeyrepeat)
				return;
			event.subtype = EV_GUI_KeyRepeat;
		}
		DownState[sc] = 1;
	}
	else
	{
		DownState[sc] = 0;
	}

	switch (key.keysym.sym)
	{
	case SDLK_KP_ENTER:	event.data1 = GK_RETURN;	break;
	case SDLK_PAGEUP:	event.data1 = GK_PGUP;		break;
	case SDLK_PAGEDOWN:	event.data1 = GK_PGDN;		break;
	case SDLK_END:		event.data1 = GK_END;		break;
	case SDLK_HOME:		event.data1 = GK_HOME;		break;
	case SDLK_LEFT:		event.data1 = GK_LEFT;		break;
	case SDLK_RIGHT:	event.data1 = GK_RIGHT;		break;
	case SDLK_UP:		event.data1 = GK_UP;		break;
	case SDLK_DOWN:		event.data1 = GK_DOWN;		break;
	case SDLK_DELETE:	event.data1 = GK_DEL;		break;
	case SDLK_ESCAPE:	event.data1 = GK_ESCAPE;	break;
	case SDLK_F1:		event.data1 = GK_F1;		break;
	case SDLK_F2:		event.data1 = GK_F2;		break;
	case SDLK_F3:		event.data1 = GK_F3;		break;
	case SDLK_F4:		event.data1 = GK_F4;		break;
	case SDLK_F5:		event.data1 = GK_F5;		break;
	case SDLK_F6:		event.data1 = GK_F6;		break;
	case SDLK_F7:		event.data1 = GK_F7;		break;
	case SDLK_F8:		event.data1 = GK_F8;		break;
	case SDLK_F9:		event.data1 = GK_F9;		break;
	case SDLK_F10:		event.data1 = GK_F10;		break;
	case SDLK_F11:		event.data1 = GK_F11;		break;
	case SDLK_F12:		event.data1 = GK_F12;		break;
	default:
		// SDL2 keycodes for printable keys are their (lowercase) character.
		if (key.keysym.sym < 256)
		{
			event.data1 = key.keysym.sym;
		}
		break;
	}
	if (event.data1 != 0 && event.data1 < 128)
	{
		event.data1 = toupper(event.data1);
		D_PostEvent (&event);
	}
}

static void PostGUIText (const char *text)
{
	const char *p = text;
	while (*p)
	{
		unsigned c = DecodeUTF8 (p);
		// The engine's text handling is 8-bit; Latin-1 is all it can show.
		if (c == 0 || c > 0xFF || iscntrl(c))
			continue;

		event_t event = { 0,0,0,0,0,0,0 };
		event.type = EV_GUI_Event;
		event.subtype = EV_GUI_Char;
		event.data1 = c;
		event.data2 = (SDL_GetModState() & KMOD_ALT) != 0;
		D_PostEvent (&event);
	}
}

void MessagePump (const SDL_Event &sev)
{
	event_t event = { 0,0,0,0,0,0,0 };

	switch (sev.type)
	{
	case SDL_QUIT:
		exit (0);

	case SDL_WINDOWEVENT:
		switch (sev.window.event)
		{
		case SDL_WINDOWEVENT_FOCUS_GAINED:
		case SDL_WINDOWEVENT_FOCUS_LOST:
		{
			bool gain = sev.window.event == SDL_WINDOWEVENT_FOCUS_GAINED;
			WindowHasFocus = gain;
			if (!gain)
			{ // kill focus
				FlushDIKState ();
			}
			if (( NETWORK_GetState() != NETSTATE_CLIENT ) || ( cl_soundwhennotactive == false ))	// [EP]
				S_SetSoundPaused(gain);
			break;
		}
		}
		break;

	case SDL_MOUSEMOTION:
#ifdef __EMSCRIPTEN__
		if (!PointerLocked) break;		// not captured: the game ignores the mouse
		if (GUICapture && screen != NULL)
		{
			// Move the virtual menu cursor.
			if (VCursorX < 0) { VCursorX = screen->GetWidth() / 2; VCursorY = screen->GetHeight() / 2; }
			VCursorX = clamp<int> (VCursorX + sev.motion.xrel, 0, screen->GetWidth() - 1);
			VCursorY = clamp<int> (VCursorY + sev.motion.yrel, 0, screen->GetHeight() - 1);
			event.type = EV_GUI_Event;
			event.subtype = EV_GUI_MouseMove;
			event.data1 = VCursorX;
			event.data2 = VCursorY;
			D_PostEvent(&event);
			break;
		}
#endif
		if (!GUICapture)
		{
			MouseAccumX += sev.motion.xrel;
			MouseAccumY += sev.motion.yrel;
		}
		else
		{
			event.type = EV_GUI_Event;
			event.subtype = EV_GUI_MouseMove;
			event.data1 = sev.motion.x;
			event.data2 = sev.motion.y;
			D_PostEvent(&event);
		}
		break;

	case SDL_MOUSEBUTTONDOWN:
	case SDL_MOUSEBUTTONUP:
#ifdef __EMSCRIPTEN__
		if (!PointerLocked) break;		// the click that captures the mouse isn't game input
		if (GUICapture && sev.button.button >= SDL_BUTTON_LEFT && sev.button.button <= SDL_BUTTON_RIGHT && screen != NULL)
		{
			if (VCursorX < 0) { VCursorX = screen->GetWidth() / 2; VCursorY = screen->GetHeight() / 2; }
			event.type = EV_GUI_Event;
			event.data1 = VCursorX;
			event.data2 = VCursorY;
			event.subtype = sev.type == SDL_MOUSEBUTTONDOWN ? EV_GUI_LButtonDown : EV_GUI_LButtonUp;
			event.subtype += (sev.button.button - 1) * 3;
			D_PostEvent(&event);
			break;
		}
#endif
		if (!GUICapture)
		{
			event.type = sev.type == SDL_MOUSEBUTTONDOWN ? EV_KeyDown : EV_KeyUp;
			event.data1 = MouseButtonToKey (sev.button.button);
			if (event.data1 != 0)
			{
				D_PostEvent(&event);
			}
		}
		else if (sev.button.button >= SDL_BUTTON_LEFT && sev.button.button <= SDL_BUTTON_RIGHT)
		{
			event.type = EV_GUI_Event;
			event.data1 = sev.button.x;
			event.data2 = sev.button.y;
			event.subtype = sev.type == SDL_MOUSEBUTTONDOWN ? EV_GUI_LButtonDown : EV_GUI_LButtonUp;
			event.subtype += (sev.button.button - 1) * 3;
			D_PostEvent(&event);
		}
		break;

	case SDL_MOUSEWHEEL:
	{
#ifdef __EMSCRIPTEN__
		if (!PointerLocked) break;
#endif
		int y = sev.wheel.y;
		if (sev.wheel.direction == SDL_MOUSEWHEEL_FLIPPED)
			y = -y;
		if (y == 0)
			break;
		// The bindings expect a press and release per notch, like SDL 1.2 sent.
		event.data1 = y > 0 ? KEY_MWHEELUP : KEY_MWHEELDOWN;
		event.type = EV_KeyDown;
		WheelMoved(&event);
		event.data1 = y > 0 ? KEY_MWHEELUP : KEY_MWHEELDOWN;
		event.type = EV_KeyUp;
		WheelMoved(&event);
		break;
	}

	case SDL_KEYDOWN:
	case SDL_KEYUP:
		if (sev.key.keysym.scancode >= SDL_NUM_SCANCODES)
			break;

		if (!GUICapture)
		{
			// Game bindings act on press and release only.
			if (sev.key.repeat)
				break;
			event.type = sev.type == SDL_KEYDOWN ? EV_KeyDown : EV_KeyUp;
			event.data1 = ScancodeToDIK[sev.key.keysym.scancode];
			if (event.data1)
			{
				if (sev.key.keysym.sym < 256)
				{
					event.data2 = sev.key.keysym.sym;
				}
				D_PostEvent (&event);
			}
		}
		else
		{
			PostGUIKey (sev.key);
		}
		break;

	case SDL_TEXTINPUT:
		if (GUICapture)
		{
			PostGUIText (sev.text.text);
		}
		break;

	case SDL_JOYBUTTONDOWN:
	case SDL_JOYBUTTONUP:
		if (!GUICapture)
		{
			event.type = sev.type == SDL_JOYBUTTONDOWN ? EV_KeyDown : EV_KeyUp;
			event.data1 = KEY_FIRSTJOYBUTTON + sev.jbutton.button;
			if(event.data1 != 0)
				D_PostEvent(&event);
		}
		break;
	}
}

void I_GetEvent ()
{
	SDL_Event sev;

	while (SDL_PollEvent (&sev))
	{
		MessagePump (sev);
	}
	if (use_mouse)
	{
		MouseRead ();
	}
}

void I_StartTic ()
{
	I_CheckGUICapture ();
	I_CheckNativeMouse ();
	I_GetEvent ();
}

void I_ProcessJoysticks ();
void I_StartFrame ()
{
	static bool keymapready = false;
	if (!keymapready)
	{
		InitKeyMap ();
		keymapready = true;
	}

	I_ProcessJoysticks();
}

//==========================================================================
//
// I_DrawBrowserCursor
//
// Draws the virtual menu cursor while the browser has the mouse captured
// (the system cursor is hidden under pointer lock). No-op natively.
//
//==========================================================================

void I_DrawBrowserCursor ()
{
#ifdef __EMSCRIPTEN__
	if (!PointerLocked || !GUICapture || screen == NULL) return;
	if (VCursorX < 0) { VCursorX = screen->GetWidth() / 2; VCursorY = screen->GetHeight() / 2; }

	FTexture *tex = NULL;
	if (gameinfo.CursorPic.IsNotEmpty()) tex = TexMan[gameinfo.CursorPic];
	if (tex == NULL || tex->UseType == FTexture::TEX_Null) tex = TexMan["cursor"];
	if (tex == NULL || tex->UseType == FTexture::TEX_Null) return;

	// Scale up on big screens so the cursor stays visible.
	int scale = MAX(1, screen->GetHeight() / 480);
	screen->DrawTexture (tex, VCursorX, VCursorY,
		DTA_DestWidth, tex->GetScaledWidth() * scale,
		DTA_DestHeight, tex->GetScaledHeight() * scale,
		DTA_LeftOffset, 0, DTA_TopOffset, 0,
		TAG_DONE);
#endif
}
