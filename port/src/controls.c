/*
 * controls.c - the six controls of a race, from the keyboard and a game controller.
 *
 * KEYS: the game's own CONFIG\CONTROLS.CFG (0x1b2f4 reads it: six records of
 * 0x1c bytes, then 0x28 joystick-calibration records, then ten ints -- the
 * joystick's port numbers).  A record, seven ints:
 *     +0x00  1 = in use
 *     +0x04  1 = a joystick AXIS (else a button)
 *     +0x08  kind: 1 key, 0 joystick (as it reads), 2 joystick used as a switch
 *     +0x0c  axis number        +0x10  stick number
 *     +0x14  the side that counts: +1 or -1 (a control fires only when the
 *            word's sign is this -- how one axis serves two controls)
 *     +0x18  the key's keyboard scan code / the button's bit
 * The file as shipped: Up, Down, Left, Right, Alt, Ctrl.  The scan codes are
 * the PC keyboard's, where the arrows and the number pad's 8 / 2 / 4 / 6 are
 * the same four codes and so are the two Ctrls and the two Alts: both of each
 * pair work here.
 *
 * GAME CONTROLLER: the port's own.  The file's joystick records are the
 * calibration of a DOS game-port stick (centre, counts per step) and mean
 * nothing to SDL, so the layout is fixed: left stick = the steering axis,
 * triggers = accelerate / brake axes, with the game's own treatment of an
 * axis (0x24e1c..): scaled to +-0x3ff, nothing under 0x66.  Buttons A / B and
 * the d-pad are switches, as keys are.
 */
#include <stdio.h>
#include <string.h>
#include "controls.h"
#ifdef MISTER_HYBRID
#include "mister.h"
#endif
#include "port.h"

static SDL_Scancode g_key[6][2];           /* each control's key, and its twin (the other Ctrl, the number pad) */
static int g_ready, g_menu = 1;
static SDL_GameController *g_pad;
static int g_steer_stick;                  /* the steering last came from the stick */
static int g_gear_was[2];
static int g_stick_was[2];                 /* the stick as menu arrows: -1 / 0 / +1, across and up-down */
static SDL_Keycode g_start_key = SDLK_RETURN, g_back_key = SDLK_ESCAPE;   /* START and BACK (controls_start_back) */

#ifdef OS_A30
/* The A30's HOME button arrives as SDL's Guide (b8); some firmware calls it
   MISC1.  Either ends the program, as the A30 menu would. */
static int a30_home_pressed(void)
{
    if (!g_pad) return 0;
    if (SDL_GameControllerGetButton(g_pad, SDL_CONTROLLER_BUTTON_GUIDE)) return 1;
    return SDL_GameControllerGetButton(g_pad, SDL_CONTROLLER_BUTTON_MISC1);
}
#endif

/* PC keyboard scan code -> SDL's, with the twin of the keys the PC cannot tell apart */
static void scan_to_sdl(int scan, SDL_Scancode out[2])
{
    static const SDL_Scancode row[0x59] = {
        [0x01] = SDL_SCANCODE_ESCAPE, [0x02] = SDL_SCANCODE_1, SDL_SCANCODE_2, SDL_SCANCODE_3, SDL_SCANCODE_4,
        SDL_SCANCODE_5, SDL_SCANCODE_6, SDL_SCANCODE_7, SDL_SCANCODE_8, SDL_SCANCODE_9, SDL_SCANCODE_0,
        SDL_SCANCODE_MINUS, SDL_SCANCODE_EQUALS, SDL_SCANCODE_BACKSPACE, SDL_SCANCODE_TAB,
        [0x10] = SDL_SCANCODE_Q, SDL_SCANCODE_W, SDL_SCANCODE_E, SDL_SCANCODE_R, SDL_SCANCODE_T, SDL_SCANCODE_Y,
        SDL_SCANCODE_U, SDL_SCANCODE_I, SDL_SCANCODE_O, SDL_SCANCODE_P, SDL_SCANCODE_LEFTBRACKET,
        SDL_SCANCODE_RIGHTBRACKET, SDL_SCANCODE_RETURN, SDL_SCANCODE_LCTRL,
        [0x1e] = SDL_SCANCODE_A, SDL_SCANCODE_S, SDL_SCANCODE_D, SDL_SCANCODE_F, SDL_SCANCODE_G, SDL_SCANCODE_H,
        SDL_SCANCODE_J, SDL_SCANCODE_K, SDL_SCANCODE_L, SDL_SCANCODE_SEMICOLON, SDL_SCANCODE_APOSTROPHE,
        SDL_SCANCODE_GRAVE, SDL_SCANCODE_LSHIFT, SDL_SCANCODE_BACKSLASH,
        [0x2c] = SDL_SCANCODE_Z, SDL_SCANCODE_X, SDL_SCANCODE_C, SDL_SCANCODE_V, SDL_SCANCODE_B, SDL_SCANCODE_N,
        SDL_SCANCODE_M, SDL_SCANCODE_COMMA, SDL_SCANCODE_PERIOD, SDL_SCANCODE_SLASH, SDL_SCANCODE_RSHIFT,
        SDL_SCANCODE_KP_MULTIPLY, SDL_SCANCODE_LALT, SDL_SCANCODE_SPACE, SDL_SCANCODE_CAPSLOCK,
        [0x3b] = SDL_SCANCODE_F1, SDL_SCANCODE_F2, SDL_SCANCODE_F3, SDL_SCANCODE_F4, SDL_SCANCODE_F5,
        SDL_SCANCODE_F6, SDL_SCANCODE_F7, SDL_SCANCODE_F8, SDL_SCANCODE_F9, SDL_SCANCODE_F10,
        [0x47] = SDL_SCANCODE_HOME, SDL_SCANCODE_UP, SDL_SCANCODE_PAGEUP, SDL_SCANCODE_KP_MINUS,
        SDL_SCANCODE_LEFT, SDL_SCANCODE_KP_5, SDL_SCANCODE_RIGHT, SDL_SCANCODE_KP_PLUS, SDL_SCANCODE_END,
        SDL_SCANCODE_DOWN, SDL_SCANCODE_PAGEDOWN, SDL_SCANCODE_INSERT, SDL_SCANCODE_DELETE,
        [0x57] = SDL_SCANCODE_F11, SDL_SCANCODE_F12,
    };
    static const struct { int scan; SDL_Scancode twin; } twins[] = {
        { 0x1d, SDL_SCANCODE_RCTRL }, { 0x38, SDL_SCANCODE_RALT }, { 0x1c, SDL_SCANCODE_KP_ENTER },
        { 0x47, SDL_SCANCODE_KP_7 }, { 0x48, SDL_SCANCODE_KP_8 }, { 0x49, SDL_SCANCODE_KP_9 },
        { 0x4b, SDL_SCANCODE_KP_4 }, { 0x4d, SDL_SCANCODE_KP_6 }, { 0x4f, SDL_SCANCODE_KP_1 },
        { 0x50, SDL_SCANCODE_KP_2 }, { 0x51, SDL_SCANCODE_KP_3 }, { 0x52, SDL_SCANCODE_KP_0 },
        { 0x53, SDL_SCANCODE_KP_PERIOD },
    };
    out[0] = (scan > 0 && scan < 0x59) ? row[scan] : SDL_SCANCODE_UNKNOWN;
    out[1] = SDL_SCANCODE_UNKNOWN;
    for (unsigned i = 0; i < sizeof twins / sizeof twins[0]; i++)
        if (twins[i].scan == scan) out[1] = twins[i].twin;
}

void controls_init(const char *const key[6])
{
    /* DEFCTRL.CFG's six, for when there is no file */
    static const int def[6] = { 0x48, 0x50, 0x4b, 0x4d, 0x38, 0x1d };
    int rec[6][7];
    int have = 0;
    FILE *f = os_config_open("CONTROLS.CFG");
    if (!f) f = os_config_open("DEFCTRL.CFG");
    if (f) { have = fread(rec, sizeof rec, 1, f) == 1; fclose(f); }
    for (int i = 0; i < 6; i++) {
        scan_to_sdl(def[i], g_key[i]);
        /* a record that is a key, in use, counting on its positive side */
        if (have && rec[i][0] == 1 && rec[i][2] == 1 && rec[i][5] == 1) {
            SDL_Scancode k[2];
            scan_to_sdl(rec[i][6], k);
            if (k[0] != SDL_SCANCODE_UNKNOWN) { g_key[i][0] = k[0]; g_key[i][1] = k[1]; }
        }
        if (key && key[i] && key[i][0]) {
            SDL_Scancode k = SDL_GetScancodeFromName(key[i]);
            if (k != SDL_SCANCODE_UNKNOWN) { g_key[i][0] = k; g_key[i][1] = SDL_SCANCODE_UNKNOWN; }
            else fprintf(stderr, "openscreamer.cfg: no key is called \"%s\"\n", key[i]);
        }
    }
    g_ready = 1;
}

const char *controls_key_name(int i)
{
    return SDL_GetScancodeName(g_key[i][0]);
}

static void pad_find(void)
{
#ifdef MISTER_HYBRID
    mister_pad_mapping();                               /* MISTER: the core's joystick as a game controller */
#endif
    if (!SDL_WasInit(SDL_INIT_GAMECONTROLLER) && SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER) != 0) return;
    for (int i = 0; !g_pad && i < SDL_NumJoysticks(); i++)
        if (SDL_IsGameController(i)) g_pad = SDL_GameControllerOpen(i);
#ifdef OS_A30
    if (g_pad && getenv("OS_INPUTLOG")) {
        char *map = SDL_GameControllerMapping(g_pad);
        printf("[a30] controller: %s\n[a30] mapping: %s\n",
               SDL_GameControllerName(g_pad), map ? map : "?");
        SDL_free(map);
    }
#endif
}

void controls_menu_mode(int on) { g_menu = on; }
void controls_start_back(SDL_Keycode start, SDL_Keycode back) { g_start_key = start; g_back_key = back; }

#ifdef OS_A30
/* THE SHOULDERS.  The device's own labels and SDL's names do not agree on
   every unit, so the pair is a setting rather than a guess: by default the
   right-hand shoulder is gear up and the left-hand one gear down, and
   OS_A30_SHOULDERS=swap exchanges them for a unit whose R1 and L1 are the
   other way round.  (The mapping string in the log, with OS_INPUTLOG=1,
   shows which SDL button each shoulder is.) */
static int pad_gear_up(void)
{
    static int b = -1;
    if (b < 0) {
        const char *s = getenv("OS_A30_SHOULDERS");
        b = (s && !strcmp(s, "swap")) ? SDL_CONTROLLER_BUTTON_LEFTSHOULDER
                                      : SDL_CONTROLLER_BUTTON_RIGHTSHOULDER;
    }
    return b;
}
static int pad_gear_down(void)
{
    return pad_gear_up() == SDL_CONTROLLER_BUTTON_RIGHTSHOULDER
         ? SDL_CONTROLLER_BUTTON_LEFTSHOULDER : SDL_CONTROLLER_BUTTON_RIGHTSHOULDER;
}
#define PAD_GEAR_UP   pad_gear_up()
#define PAD_GEAR_DOWN pad_gear_down()
#else
#define PAD_GEAR_UP   SDL_CONTROLLER_BUTTON_RIGHTSHOULDER
#define PAD_GEAR_DOWN SDL_CONTROLLER_BUTTON_LEFTSHOULDER
#endif

#ifdef OS_A30
/* The A30's face buttons are wired the same way round as the shoulders: its
   A (the right-hand button) arrives as SDL's B, and its B as SDL's A.  Swap
   them so the A-labelled button accelerates / confirms and B brakes / goes
   back, as the other ports do. */
#define PAD_A SDL_CONTROLLER_BUTTON_B
#define PAD_B SDL_CONTROLLER_BUTTON_A
#else
#define PAD_A SDL_CONTROLLER_BUTTON_A
#define PAD_B SDL_CONTROLLER_BUTTON_B
#endif

static int axis_word(int raw);
int controls_pad(int sw[6])
{
    /* OS_PADTEST6="n:bits,n:bits...": a controller that is not there -- from its n-th asking on,
       the six controls held as the bits say (1 accelerate, 2 brake, 4 left, 8 right, 16 gear up,
       32 gear down) */
    if (getenv("OS_PADTEST6")) {
        static int asked;
        int bits = 0, n, b;
        asked++;
        for (const char *p = getenv("OS_PADTEST6"); p && sscanf(p, "%d:%d", &n, &b) == 2; p = strchr(p, ','), p = p ? p + 1 : NULL)
            if (asked >= n) bits = b;
        for (int k = 0; k < 6; k++) sw[k] = (bits >> k) & 1;
        return 1;
    }
    if (!g_pad) pad_find();
    if (!g_pad) return 0;
    SDL_GameControllerUpdate();
    const int x = SDL_GameControllerGetAxis(g_pad, SDL_CONTROLLER_AXIS_LEFTX);
    sw[0] = SDL_GameControllerGetButton(g_pad, PAD_A);
#ifndef OS_A30
    sw[0] |= axis_word(SDL_GameControllerGetAxis(g_pad, SDL_CONTROLLER_AXIS_TRIGGERRIGHT)) > 0x1ff;
#endif
    sw[1] = SDL_GameControllerGetButton(g_pad, PAD_B);
#ifndef OS_A30
    sw[1] |= axis_word(SDL_GameControllerGetAxis(g_pad, SDL_CONTROLLER_AXIS_TRIGGERLEFT)) > 0x1ff;
#endif
    sw[2] = SDL_GameControllerGetButton(g_pad, SDL_CONTROLLER_BUTTON_DPAD_LEFT) || x < -16000;
    sw[3] = SDL_GameControllerGetButton(g_pad, SDL_CONTROLLER_BUTTON_DPAD_RIGHT) || x > 16000;
    sw[4] = SDL_GameControllerGetButton(g_pad, PAD_GEAR_UP);
    sw[5] = SDL_GameControllerGetButton(g_pad, PAD_GEAR_DOWN);
    return 1;
}

/* the game controller's two motors, 0..1 each (the heavy one, the light one).
   Called every picture: the controller is only told when the strength has
   changed, or to keep it going. */
void controls_rumble(float low, float high)
{
    static int was_low = -1, was_high = -1;
    static Uint32 told;
    int l = low <= 0.0f ? 0 : low >= 1.0f ? 65535 : (int)(low * 65535.0f);
    int h = high <= 0.0f ? 0 : high >= 1.0f ? 65535 : (int)(high * 65535.0f);
    l &= ~0x7ff; h &= ~0x7ff;                    /* (32 steps: no need to tell it of less) */
    if (!g_pad) { was_low = was_high = -1; return; }
    Uint32 now = SDL_GetTicks();
    if (l == was_low && h == was_high && (!(l | h) || now - told < 300)) return;
    SDL_GameControllerRumble(g_pad, (Uint16)l, (Uint16)h, 1000);
    was_low = l; was_high = h; told = now;
}

/* an axis as the game makes it: +-0x3ff, and nothing under 0x66 (0x24ed4) */
static int axis_word(int raw)
{
    int v = raw * 0x3ff / 32767;
    if (v > 0x3ff) v = 0x3ff;
    if (v < -0x3ff) v = -0x3ff;
    return (v < 0x66 && v > -0x66) ? 0 : v;
}

#ifdef OS_A30
/* The A30's stick has a small deadzone of its own (raw SDL units, 0..16000).
   The game's 0x24e1c deadzone is 0x66 of its 1023 (about a tenth) -- right
   for the original's joystick, coarse for a modern one.  The port takes the
   stick with this small deadzone and rescales the rest, so full lock is still
   full lock.  OS_A30_STICK_DEADZONE=n overrides it (0 = none). */
static int stick_deadzone(void)
{
    static int dz = -1;
    if (dz < 0) {
        const char *s = getenv("OS_A30_STICK_DEADZONE");
        dz = s ? atoi(s) : 4915;                /* about 15% of the raw range */
        if (dz < 0) dz = 0;
        if (dz > 16000) dz = 16000;
    }
    return dz;
}

static int axis_stick(int raw)
{
    const int dz = stick_deadzone();
    const int span = 32767 - dz;
    int v;
    if (raw > -dz && raw < dz) return 0;
    if (span < 1) return 0;
    v = raw > 0 ? (raw - dz) * 0x3ff / span : (raw + dz) * 0x3ff / span;
    if (v > 0x3ff) v = 0x3ff;
    if (v < -0x3ff) v = -0x3ff;
    return v;
}
#endif

static int key_down(const Uint8 *keys, int i)
{
    return (g_key[i][0] != SDL_SCANCODE_UNKNOWN && keys[g_key[i][0]])
        || (g_key[i][1] != SDL_SCANCODE_UNKNOWN && keys[g_key[i][1]]);
}

void controls_read(controls_state *out)
{
    if (!g_ready) controls_init(NULL);
    const Uint8 *keys = SDL_GetKeyboardState(NULL);
    int sw[6], stick = 0, gas = 0, stop = 0;
    for (int i = 0; i < 6; i++) sw[i] = key_down(keys, i);
    /* A and Z as well, when they are nobody's: Alt is a poor gear lever under a window manager */
    int a_free = 1, z_free = 1;
    for (int i = 0; i < 6; i++) {
        if (g_key[i][0] == SDL_SCANCODE_A) a_free = 0;
        if (g_key[i][0] == SDL_SCANCODE_Z) z_free = 0;
    }
    if (a_free && keys[SDL_SCANCODE_A]) sw[4] = 1;
    if (z_free && keys[SDL_SCANCODE_Z]) sw[5] = 1;
    if (g_pad) {
        sw[0] |= SDL_GameControllerGetButton(g_pad, PAD_A);
        sw[1] |= SDL_GameControllerGetButton(g_pad, PAD_B);
        sw[2] |= SDL_GameControllerGetButton(g_pad, SDL_CONTROLLER_BUTTON_DPAD_LEFT);
        sw[3] |= SDL_GameControllerGetButton(g_pad, SDL_CONTROLLER_BUTTON_DPAD_RIGHT);
        sw[4] |= SDL_GameControllerGetButton(g_pad, PAD_GEAR_UP);
        sw[5] |= SDL_GameControllerGetButton(g_pad, PAD_GEAR_DOWN);
#ifdef OS_A30
        stick = axis_stick(SDL_GameControllerGetAxis(g_pad, SDL_CONTROLLER_AXIS_LEFTX));
#else
        stick = axis_word(SDL_GameControllerGetAxis(g_pad, SDL_CONTROLLER_AXIS_LEFTX));
#endif
        gas   = axis_word(SDL_GameControllerGetAxis(g_pad, SDL_CONTROLLER_AXIS_TRIGGERRIGHT));
        stop  = axis_word(SDL_GameControllerGetAxis(g_pad, SDL_CONTROLLER_AXIS_TRIGGERLEFT));
#ifdef OS_A30
        gas = stop = 0;         /* L2 is the FPS key; R2 is unmapped; A/B drive */
#endif
    }
    /* OS_PADTEST="stick,right trigger,left trigger" (SDL's raw numbers, +-32767):
       a controller that is not there, held so -- I have no hands to hold one */
    if (getenv("OS_PADTEST")) {
        int v[3] = { 0, 0, 0 };
        sscanf(getenv("OS_PADTEST"), "%d,%d,%d", &v[0], &v[1], &v[2]);
        stick = axis_word(v[0]); gas = axis_word(v[1]); stop = axis_word(v[2]);
    }
#ifdef OS_A30
    if (getenv("OS_INPUTLOG")) {
        static int was[6] = { -1, -1, -1, -1, -1, -1 };
        for (int i = 0; i < 6; i++)
            if (sw[i] != was[i]) {
                printf("input: control %d (%s) = %d\n", i,
                       i == 0 ? "accelerate" : i == 1 ? "brake" : i == 2 ? "left" : i == 3 ? "right" : i == 4 ? "gear up / R1" : "gear down / L1", sw[i]);
                was[i] = sw[i];
            }
    }
#endif
    /* 0x1611c: the pedal is the word over 1023, key or axis alike */
    out->throttle = sw[0] ? 1.0f : (float)gas / 1023.0f;
    /* 0x16174: an axis IS the brake; a switch is eased to full (drive.c) */
    out->brake_analog = !sw[1] && stop > 0;
    out->brake = sw[1] ? 1.0f : (float)stop / 1023.0f;
    /* 0x1633b: the wheel wants word / 1024 of the lock.  Keys: left less
       right, eased.  A stick: the one signed word, taken as it is. */
    if (sw[2] || sw[3]) g_steer_stick = 0;
    else if (stick) g_steer_stick = 1;
    out->steer_analog = g_steer_stick;
    out->steer = g_steer_stick ? (float)-stick * 0.0009765625f
                               : (float)((sw[2] - sw[3]) * 0x3ff) * 0.0009765625f;
    /* 0x18e0a: one gear a press (the game's latch at +0x140) */
    out->shift = (sw[4] && !g_gear_was[0]) ? +1 : (sw[5] && !g_gear_was[1]) ? -1 : 0;
    out->up_held = sw[4]; out->down_held = sw[5];
    g_gear_was[0] = sw[4]; g_gear_was[1] = sw[5];
}

static int as_key(SDL_Event *ev, SDL_Keycode sym, int down)
{
    Uint32 stamp = ev->common.timestamp;
    memset(ev, 0, sizeof *ev);
    ev->type = down ? SDL_KEYDOWN : SDL_KEYUP;
    ev->key.timestamp = stamp;
    ev->key.state = down ? SDL_PRESSED : SDL_RELEASED;
    ev->key.keysym.sym = sym;
    ev->key.keysym.scancode = SDL_GetScancodeFromKey(sym);
    return 1;
}

/* the key a controller button is, here (0: none) */
static SDL_Keycode button_key(int button)
{
    switch (button) {
    case SDL_CONTROLLER_BUTTON_START: return g_start_key;
    case SDL_CONTROLLER_BUTTON_BACK:  return g_back_key;
    case SDL_CONTROLLER_BUTTON_Y:     return g_menu ? 0 : SDLK_c;
    case SDL_CONTROLLER_BUTTON_X:     return g_menu ? 0 : SDLK_m;
    default: break;
    }
    if (!g_menu) return 0;
    switch (button) {
#ifdef MISTER_HYBRID
    /* MISTER: in menus the OSD's Menu OK / Menu Back, which the core's
       joystick has as two buttons of their own (mister.c) */
    case SDL_CONTROLLER_BUTTON_LEFTSTICK:  return SDLK_RETURN;
    case SDL_CONTROLLER_BUTTON_RIGHTSTICK: return SDLK_ESCAPE;
    case SDL_CONTROLLER_BUTTON_MISC1:      return SDLK_RETURN;    /* (the core's own Menu OK / Back buttons) */
    case SDL_CONTROLLER_BUTTON_PADDLE1:    return SDLK_ESCAPE;
#else
    case PAD_A:                            return SDLK_RETURN;
    case PAD_B:                            return SDLK_ESCAPE;
#endif
    case SDL_CONTROLLER_BUTTON_DPAD_UP:    return SDLK_UP;
    case SDL_CONTROLLER_BUTTON_DPAD_DOWN:  return SDLK_DOWN;
    case SDL_CONTROLLER_BUTTON_DPAD_LEFT:  return SDLK_LEFT;
    case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: return SDLK_RIGHT;
    default: return 0;
    }
}

/* Buttons and the stick come as keys, and every key that went down also comes
   up again: a menu that keeps the keys held (Screamer 2's) had the arrows
   stuck down -- the gearbox went back to AUTOMATIC as the stick came back to
   the middle, and the menus took keys nobody pressed (Danik, 2026-10-17). */
#ifdef OS_A30
/* L2 (the left trigger axis) shows/hides the small FPS counter: send the
   keyboard's F5, which every screen's poll_event handles.  Check it after the
   SDL events have been pumped, so the race sees the same press the menu does. */
static int fps_l2_event(SDL_Event *ev)
{
    static int l2_was;
    if (!g_pad) return 0;
    const int raw = SDL_GameControllerGetAxis(g_pad, SDL_CONTROLLER_AXIS_TRIGGERLEFT);
    const int l2 = raw > 16000 || raw < -16000;
    if (l2 && !l2_was) {
        l2_was = 1;
        memset(ev, 0, sizeof *ev);
        ev->type = SDL_KEYDOWN;
        ev->key.state = SDL_PRESSED;
        ev->key.keysym.sym = SDLK_F5;
        ev->key.keysym.scancode = SDL_SCANCODE_F5;
        return 1;
    }
    if (!l2) l2_was = 0;
    return 0;
}
#endif

int controls_poll(SDL_Event *ev)
{
    static SDL_Keycode down_key[SDL_CONTROLLER_BUTTON_MAX], pending;
    if (!g_pad) pad_find();
#ifdef OS_A30
    {
        static int home_was;
        const int home = a30_home_pressed();
        if (home && !home_was) {
            home_was = 1;
            memset(ev, 0, sizeof *ev);
            ev->type = SDL_QUIT;
            return 1;
        }
        if (!home) home_was = 0;
    }
#endif
#ifdef OS_A30
    {
        /* SELECT (BACK) + START held two seconds: leave to the A30 menu */
        static Uint32 both_since;
        const int both = g_pad &&
            SDL_GameControllerGetButton(g_pad, SDL_CONTROLLER_BUTTON_BACK) &&
            SDL_GameControllerGetButton(g_pad, SDL_CONTROLLER_BUTTON_START);
        if (both) {
            const Uint32 now = SDL_GetTicks();
            if (!both_since) both_since = now ? now : 1;
            else if (now - both_since >= 2000) {
                both_since = 0;
                memset(ev, 0, sizeof *ev);
                ev->type = SDL_QUIT;
                return 1;
            }
        } else {
            both_since = 0;
        }
    }
#endif
    if (pending) {                               /* (the stick straight across: the new arrow after the old one's release) */
        const SDL_Keycode k = pending;
        pending = 0;
        return as_key(ev, k, 1);
    }
    while (SDL_PollEvent(ev)) {
        switch (ev->type) {
        case SDL_CONTROLLERDEVICEADDED:
            if (!g_pad) g_pad = SDL_GameControllerOpen(ev->cdevice.which);
            continue;
        case SDL_CONTROLLERDEVICEREMOVED:
            if (g_pad && SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(g_pad)) == ev->cdevice.which) {
                SDL_GameControllerClose(g_pad);
                g_pad = NULL;
            }
            continue;
        case SDL_CONTROLLERBUTTONDOWN:
        case SDL_CONTROLLERBUTTONUP: {
            const int b = ev->cbutton.button, down = ev->type == SDL_CONTROLLERBUTTONDOWN;
            if (b < 0 || b >= SDL_CONTROLLER_BUTTON_MAX) return 1;
            /* (up as the key it went down as, whatever the menu / race state is now) */
#if defined(OS_A30)
            if (getenv("OS_INPUTLOG") && (b == 4 || b == 5))
                printf("input: shoulder SDL button %d (%s) %s\n", b,
                       b == 4 ? "leftshoulder" : "rightshoulder", down ? "down" : "up");
#endif
            const SDL_Keycode k = down ? button_key(b) : down_key[b];
            if (down) down_key[b] = k;
            else down_key[b] = 0;
            if (k) return as_key(ev, k, down);
            if (down) continue;
            return 1;                            /* (a button up that made no key: as it is) */
        }
        case SDL_CONTROLLERAXISMOTION: {
#ifdef OS_A30
            /* the A30's stick also reaches here when the d-pad is pressed, and
               a drifting stick moved the menus by itself: the d-pad navigates,
               the stick only steers (controls_read polls it) */
            continue;
#endif
            /* the stick pushed over counts as an arrow held, in menus */
            static SDL_Keycode held[2];
            int ax = ev->caxis.axis == SDL_CONTROLLER_AXIS_LEFTX ? 0 : ev->caxis.axis == SDL_CONTROLLER_AXIS_LEFTY ? 1 : -1;
            if (ax < 0) continue;
            int now = ev->caxis.value > 16000 ? 1 : ev->caxis.value < -16000 ? -1 : 0;
            if (now == g_stick_was[ax]) continue;
            g_stick_was[ax] = now;
            const SDL_Keycode k = !g_menu || !now ? 0 : ax == 0 ? (now > 0 ? SDLK_RIGHT : SDLK_LEFT) : (now > 0 ? SDLK_DOWN : SDLK_UP);
            const SDL_Keycode was = held[ax];
            held[ax] = k;
            if (was) { pending = k; return as_key(ev, was, 0); }
            if (k) return as_key(ev, k, 1);
            continue;
        }
        default: return 1;
        }
    }
#ifdef OS_A30
    if (fps_l2_event(ev)) return 1;
#endif
    return 0;
}
