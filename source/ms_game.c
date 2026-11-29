/* ms_game.c -- plays the part of the game's Java: the activity (Sandstorm)
 * and its GLSurfaceView (SandstormGLSurfaceView) with its renderer
 * (SandstormRenderer).
 *
 * What the Java does, in order (read out of the APK's classes.dex), and what
 * this file does for it:
 *
 *   SandstormRenderer.onSurfaceCreated  nativeGetJNIEnv() (the library keeps
 *                                   the JNIEnv); GLResLoader.init():
 *                                   nativeInit(0); GLMediaPlayer.init():
 *                                   nativeInit(), the sound counts;
 *                                   Sandstorm.nativeInit(); then
 *                                   nativeInit(keyboard 0, 1, view width,
 *                                   height, language)
 *   SandstormRenderer.onSurfaceChanged  nativeResize(width, height)
 *   SandstormRenderer.onDrawFrame   nativeRender(), once a frame
 *   Sandstorm.onTouchEvent          nativeTouchPressed / Moved / Released(x,
 *                                   y, pointer), x and y in the view's
 *                                   pixels, unscaled
 *   Sandstorm.onKeyDown/Up          nativeSetOnKeyDown / Up(Android key code)
 *   onWindowFocusChanged            SandstormGLSurfaceView.nativeResume() /
 *                                   nativePause()
 *
 * The movies (the Gameloft logo, the cutscenes) are asked for by the library
 * through GLMediaPlayer.loadMovie and played between two frames (ms_video.c).
 *
 * On Android the UI thread (input) and the GL thread (frames) run side by side;
 * here one thread does both, in the order a frame sees them: input, then the
 * frame, then the present. The library is never called from two threads at
 * once. MIT.
 */
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <switch.h>

#include "ms.h"
#include "config.h"
#include "dcr_boost.h"
#include "dcr_config.h"
#include "dcr_path.h"
#include "dcr_setup.h"
#include "error.h"
#include "gl_layer.h"
#include "jni.h"
#include "rt_applet.h"
#include "rt_pad.h"
#include "rt_window.h"
#include "util.h"
#include "watchdog.h"

#define ENV g_jni_env

/* The shared EGL layer (gl_mesa.c / gl_null.c), as plain C: both define
 * these with the same register-level signatures. */
typedef int32_t fEGLint;
void *b_eglGetDisplay(void *native);
unsigned b_eglInitialize(void *d, fEGLint *maj, fEGLint *min);
unsigned b_eglChooseConfig(void *d, const fEGLint *attrs, void **cfgs, fEGLint cap, fEGLint *num);
void *b_eglCreateWindowSurface(void *d, void *cfg, void *win, const fEGLint *attrs);
void *b_eglCreateContext(void *d, void *cfg, void *share, const fEGLint *attrs);
unsigned b_eglMakeCurrent(void *d, void *draw, void *read, void *ctx);
unsigned b_eglSwapInterval(void *d, fEGLint interval);
unsigned b_eglSwapBuffers(void *d, void *s);
unsigned b_eglDestroySurface(void *d, void *s);
unsigned b_eglDestroyContext(void *d, void *c);
unsigned b_eglTerminate(void *d);
fEGLint b_eglGetError(void);

#define EGL_NONE 0x3038
#define EGL_RED_SIZE 0x3024
#define EGL_GREEN_SIZE 0x3023
#define EGL_BLUE_SIZE 0x3022
#define EGL_DEPTH_SIZE 0x3025
#define EGL_STENCIL_SIZE 0x3026
#define EGL_SURFACE_TYPE 0x3033
#define EGL_WINDOW_BIT 0x0004
#define EGL_RENDERABLE_TYPE 0x3040
#define EGL_OPENGL_ES_BIT 0x0001
#define EGL_CONTEXT_CLIENT_VERSION 0x3098
#define EGL_OPENGL_ES_API 0x30A0

/* Android key codes the library acts on (appOnKeyUp) */
#define AK_BACK 4
#define AK_MENU 82

static int g_w, g_h; /* the window and the game's display: [graphics] render_size */
static void *g_dpy, *g_surf, *g_ctx;
static int g_engine_up;
static void *g_cls_renderer, *g_cls_game, *g_cls_media, *g_cls_view, *g_cls_res;
static void *g_renderer, *g_game, *g_view; /* the Java objects of the instance natives */

/* For the watchdog: frames presented, and whether frames are expected. */
uint64_t dcr_boot_frames(void) { return dcr_gl_frames(); }

/* The runtime logs the translation of the paths this answers 1 for, and the
 * first opens (dcr_path.c, bionic_io.c): the game's own files, once asked for. */
int dcr_path_traced(const char *p) {
  if (!p)
    return 0;
  if (strstr(p, ".apk"))
    return 1;
  return dcr_config()->log_files && strstr(p, "gameloft");
}

/* ----------------------------------------------------------- touch */
/* The game is played by touch only (its HUD is a set of screen zones). Real
 * fingers and the pad's virtual ones share the game's pointer ids, 0 to 4, in
 * the game's display pixels (g_w x g_h). */
#define MAX_FINGERS 5
static struct {
  int on, virt;
  int echo; /* a move to the same place is still to be sent (see touch_echo) */
  u32 id;
  int x, y;
} g_finger[MAX_FINGERS];
static int g_touch_ready;

static void touch_init(void) {
  hidInitializeTouchScreen();
  g_touch_ready = 1;
}

/* The Java hands MotionEvent's coordinates over as they are: the game takes
 * touches in its display's pixels. */
/* action 1 down, 0 up, 2 move (the slot is the pointer: 0 to 4) */
static void send_touch(int slot, int action, int x, int y) {
  if (action == 1)
    g_n.TouchPressed(ENV, g_game, x, y, slot);
  else if (action == 0)
    g_n.TouchReleased(ENV, g_game, x, y, slot);
  else
    g_n.TouchMoved(ENV, g_game, x, y, slot);
}

/* The pad's fingers (buttons.txt, the cursor, the stick) are placed in one
 * 800 x 480 picture whatever the game's size: scaled to it here. */
#define REF_W 800
#define REF_H 480
static int ref_x(int x) { return (int)((int64_t)x * g_w / REF_W); }
static int ref_y(int y) { return (int)((int64_t)y * g_h / REF_H); }

/* a pad-made finger at x,y (800 x 480): a slot from the pool, held until it is let go */
static int vt_down(int x, int y) {
  x = ref_x(x), y = ref_y(y);
  for (int k = 0; k < MAX_FINGERS; k++)
    if (!g_finger[k].on) {
      g_finger[k].on = 1, g_finger[k].virt = 1, g_finger[k].echo = 1, g_finger[k].id = 0xffff0000u + (u32)k;
      g_finger[k].x = x, g_finger[k].y = y;
      if (dcr_config()->log_input)
        debugPrintf("[input] pad touch %d down %d,%d\n", k, x, y);
      send_touch(k, 1, x, y);
      return k;
    }
  return -1;
}

static void vt_move(int slot, int x, int y) {
  x = ref_x(x), y = ref_y(y);
  if (slot < 0 || (g_finger[slot].x == x && g_finger[slot].y == y))
    return;
  g_finger[slot].x = x, g_finger[slot].y = y;
  send_touch(slot, 2, x, y);
}

static void vt_up(int slot) {
  if (slot < 0 || !g_finger[slot].on)
    return;
  if (dcr_config()->log_input)
    debugPrintf("[input] pad touch %d up %d,%d\n", slot, g_finger[slot].x, g_finger[slot].y);
  send_touch(slot, 0, g_finger[slot].x, g_finger[slot].y);
  g_finger[slot].on = 0, g_finger[slot].virt = 0;
}

/* HidTouchScreenState -> nativeOnTouch per finger: the 1280x720 touch screen
 * mapped onto the game's display. */
/* A finger that went down in an earlier frame gets one move to where it
 * already is. The gameswf buttons inside the menus (the world map's places)
 * only take a release after a move: a phone's finger always wobbles a little,
 * a pad's finger or a still finger on the Switch's screen does not. The move
 * goes out the frame after the down, so the down is seen alone first. */
static void touch_echo(void) {
  for (int k = 0; k < MAX_FINGERS; k++)
    if (g_finger[k].on && g_finger[k].echo) {
      g_finger[k].echo = 0;
      send_touch(k, 2, g_finger[k].x, g_finger[k].y);
    }
}

static void touch_poll(void) {
  if (!g_touch_ready || !dcr_config()->touch)
    return;
  HidTouchScreenState st;
  memset(&st, 0, sizeof st);
  if (!hidGetTouchScreenStates(&st, 1))
    return;
  int seen[MAX_FINGERS] = {0};
  for (s32 i = 0; i < st.count; i++) {
    const int x = (int)((int64_t)st.touches[i].x * g_w / 1280);
    const int y = (int)((int64_t)st.touches[i].y * g_h / 720);
    int slot = -1, free_slot = -1;
    for (int k = 0; k < MAX_FINGERS; k++) {
      if (g_finger[k].on && !g_finger[k].virt && g_finger[k].id == st.touches[i].finger_id)
        slot = k;
      else if (!g_finger[k].on && free_slot < 0)
        free_slot = k;
    }
    if (slot < 0) {
      if (free_slot < 0)
        continue;
      slot = free_slot;
      g_finger[slot].on = 1, g_finger[slot].virt = 0, g_finger[slot].echo = 1, g_finger[slot].id = st.touches[i].finger_id;
      g_finger[slot].x = x, g_finger[slot].y = y;
      if (dcr_config()->log_input)
        debugPrintf("[input] touch %d down %d,%d\n", slot, x, y);
      send_touch(slot, 1, x, y);
    } else if (g_finger[slot].x != x || g_finger[slot].y != y) {
      g_finger[slot].x = x, g_finger[slot].y = y;
      send_touch(slot, 2, x, y);
    }
    seen[slot] = 1;
  }
  for (int k = 0; k < MAX_FINGERS; k++)
    if (g_finger[k].on && !g_finger[k].virt && !seen[k]) {
      if (dcr_config()->log_input)
        debugPrintf("[input] touch %d up %d,%d\n", k, g_finger[k].x, g_finger[k].y);
      send_touch(k, 0, g_finger[k].x, g_finger[k].y);
      g_finger[k].on = 0;
    }
}

/* ----------------------------------------------------------- buttons.txt */
/* The pad's buttons as fingers on the game's HUD, in the pad's 800 x 480
 * picture (scaled to the game's size). <game folder>/buttons.txt can change
 * each one: "NAME x y" ("JOY x y r" for the left stick: a finger put down at
 * x,y and moved up to r pixels); a negative x turns one off. Written on the
 * first start with every line commented out. The defaults are read off the
 * gameplay HUD on a Switch (render_size 800x480). */
static const struct {
  const char *name;
  u64 button;
  int x, y; /* the default place; x < 0: none */
} k_btn_names[] = {
    {"A", HidNpadButton_A, 375, 240},   /* the action button in the middle (pick up, C4): look mode only */
    {"B", HidNpadButton_B, 22, 445},    /* crouch (the soldier, bottom left) */
    {"X", HidNpadButton_X, 700, 40},    /* the weapon panel: reload (twice: the other weapon) */
    {"Y", HidNpadButton_Y, 401, 393},   /* the action button low in the middle (climb / vault) */
    {"L", HidNpadButton_L, -1, 0},
    {"R", HidNpadButton_R, 747, 133},   /* grenade */
    {"ZL", HidNpadButton_ZL, 775, 447}, /* aim (the sight, bottom right) */
    {"ZR", HidNpadButton_ZR, 681, 353}, /* fire */
    {"UP", HidNpadButton_Up, -1, 0},
    {"DOWN", HidNpadButton_Down, -1, 0},
    {"LEFT", HidNpadButton_Left, -1, 0},
    {"RIGHT", HidNpadButton_Right, -1, 0},
    {"MINUS", HidNpadButton_Minus, 28, 30}, /* the pause button, top left */
    {"PLUS", HidNpadButton_Plus, -1, 0},   /* none: the phone's Menu key */
};
#define NBTN ((int)(sizeof k_btn_names / sizeof k_btn_names[0]))
#define BTN_A 0
#define BTN_Y 3
#define BTN_ZR 7
#define BTN_MINUS 12
#define BTN_PLUS 13
static struct {
  int on, x, y;
  int slot; /* finger + 1 while held, 0 = none */
} g_btn[NBTN];
/* the virtual stick (bottom left) */
static int g_joy_on = 1, g_joy_x = 141, g_joy_y = 360, g_joy_r = 55, g_joy_slot = -1;
#define JOY_STEP 6.0f /* the most the stick finger slides in a frame (800 x 480 pixels) */

static const char k_buttons_help[] =
    "# mcsandstorm_nx: the controller's buttons as fingers on the game's touch controls.\n"
    "# One line per button: NAME x y, in an 800 x 480 picture of the screen (0,0 top\n"
    "# left; scaled to the game's render_size). NAME is A B X Y L R ZL ZR UP DOWN LEFT\n"
    "# RIGHT MINUS PLUS; JOY x y r is the left stick (a finger put down at x,y and\n"
    "# pushed up to r pixels). Remove the '#' to use a line; a negative x turns the\n"
    "# button off. Read when the game starts. MINUS turned off is the phone's Back\n"
    "# key, PLUS its Menu key; A taps at the cursor in cursor mode (R3 switches).\n"
    "# The lines below are the defaults the port uses without this file.\n"
    "#A 375 240\n"
    "#JOY 141 360 55\n"
    "#MINUS 28 30\n"
    "#ZR 681 353\n"
    "#ZL 775 447\n"
    "#R 747 133\n"
    "#X 700 40\n"
    "#Y 401 393\n"
    "#B 22 445\n";

static void buttons_load(void) {
  for (int i = 0; i < NBTN; i++)
    g_btn[i].on = k_btn_names[i].x >= 0, g_btn[i].x = k_btn_names[i].x, g_btn[i].y = k_btn_names[i].y;
  char path[DCR_PATH_MAX];
  snprintf(path, sizeof path, "%s/buttons.txt", dcr_game_root());
  FILE *f = fopen(path, "r");
  if (!f) {
    f = fopen(path, "w");
    if (f) {
      fputs(k_buttons_help, f);
      fclose(f);
    }
    return;
  }
  char line[160];
  int n = 0;
  while (fgets(line, sizeof line, f)) {
    char name[16];
    int x, y, r = 50;
    const char *p = line;
    while (isspace((unsigned char)*p))
      p++;
    if (*p == '#' || !*p)
      continue;
    const int got = sscanf(p, "%15s %d %d %d", name, &x, &y, &r);
    if (got < 3)
      continue;
    for (char *c = name; *c; c++)
      *c = (char)toupper((unsigned char)*c);
    if (!strcmp(name, "JOY")) {
      g_joy_on = x >= 0, g_joy_x = x, g_joy_y = y, g_joy_r = got >= 4 && r > 0 ? r : 50;
      n++;
      continue;
    }
    for (int i = 0; i < NBTN; i++)
      if (!strcmp(name, k_btn_names[i].name)) {
        g_btn[i].on = x >= 0, g_btn[i].x = x, g_btn[i].y = y;
        n++;
      }
  }
  fclose(f);
  debugPrintf("[input] buttons.txt: %d line(s) over the defaults%s\n", n,
              g_joy_on ? "" : "; the left stick moves the cursor");
}

/* ----------------------------------------------------------------- pad */
static PadState g_pads[RT_PAD_SLOTS]; /* players 1-8, then the attached Joy-Cons */
static int g_pad_ready, g_pad_present;
static float g_stick[2][2];
static u64 g_buttons;
static float g_ptr_x, g_ptr_y; /* the cursor, in the pad's 800 x 480 */
static u64 g_ptr_seen;
static int g_ptr_slot = -1, g_ptr_init;
#define PTR_SPEED 480.0f /* pad pixels a second at full stick */

/* The right stick has two jobs: the cursor (menus) and the look (play: on a
 * phone, a finger dragged on the right of the screen turns the view). R3
 * switches between them; Minus or Plus (the pause menu) brings the cursor,
 * and pushing the left stick (walking) brings the look back. The game starts
 * in cursor mode (its menus first). */
static int g_look_mode;
static int g_look_slot = -1;
static float g_look_x, g_look_y;
/* the look finger's ground: the right half's middle, clear of the stick and
 * (as far as is known) the HUD's buttons. A finger that reaches its edge is
 * lifted and put down at the centre again, so the view keeps turning. */
#define LOOK_X0 460
#define LOOK_X1 660
#define LOOK_Y0 160
#define LOOK_Y1 320
#define LOOK_SPEED 420.0f /* pad pixels a second at full stick */

static void set_look_mode(int on, const char *why) {
  if (g_look_mode == on)
    return;
  g_look_mode = on;
  if (on && g_ptr_slot >= 0) {
    vt_up(g_ptr_slot);
    g_ptr_slot = -1;
  }
  if (!on && g_look_slot >= 0) {
    vt_up(g_look_slot);
    g_look_slot = -1;
  }
  g_ptr_seen = on ? 0 : armGetSystemTick();
  if (dcr_config()->log_input)
    debugPrintf("[input] right stick: %s (%s)\n", on ? "look" : "cursor", why);
}

/* the cursor shows in cursor mode, and while a tap is held */
static int pointer_visible(void) { return !g_look_mode || g_ptr_slot >= 0; }

static void pointer_move(float dt) {
  if (!g_ptr_init) {
    g_ptr_init = 1;
    g_ptr_x = REF_W / 2.0f, g_ptr_y = REF_H / 2.0f;
    g_ptr_seen = armGetSystemTick();
  }
  float sx = g_stick[1][0], sy = -g_stick[1][1]; /* the pad's y is up */
  if (!g_joy_on && fabsf(sx) < 0.2f && fabsf(sy) < 0.2f)
    sx = g_stick[0][0], sy = -g_stick[0][1];
  if (sqrtf(sx * sx + sy * sy) > 0.2f) {
    g_ptr_x += sx * PTR_SPEED * dt;
    g_ptr_y += sy * PTR_SPEED * dt;
    if (g_ptr_x < 0) g_ptr_x = 0;
    if (g_ptr_y < 0) g_ptr_y = 0;
    if (g_ptr_x > REF_W - 1) g_ptr_x = REF_W - 1;
    if (g_ptr_y > REF_H - 1) g_ptr_y = REF_H - 1;
    g_ptr_seen = armGetSystemTick();
  }
}

/* look mode: a finger dragged by the right stick */
static void look_move(float dt) {
  const float sx = g_stick[1][0], sy = -g_stick[1][1];
  const int pushed = sqrtf(sx * sx + sy * sy) > 0.15f;
  if (!pushed) {
    if (g_look_slot >= 0) {
      vt_up(g_look_slot);
      g_look_slot = -1;
    }
    return;
  }
  if (g_look_slot < 0) {
    g_look_x = (LOOK_X0 + LOOK_X1) / 2.0f, g_look_y = (LOOK_Y0 + LOOK_Y1) / 2.0f;
    g_look_slot = vt_down((int)g_look_x, (int)g_look_y);
    return;
  }
  g_look_x += sx * LOOK_SPEED * dt;
  g_look_y += sy * LOOK_SPEED * dt;
  if (g_look_x < LOOK_X0 || g_look_x > LOOK_X1 || g_look_y < LOOK_Y0 || g_look_y > LOOK_Y1) {
    vt_up(g_look_slot); /* down again at the centre next frame */
    g_look_slot = -1;
    return;
  }
  vt_move(g_look_slot, (int)g_look_x, (int)g_look_y);
}

/* In cursor mode A taps with the cursor. */
static void pointer_click(void) {
  const u64 now = armGetSystemTick();
  const int click = (g_buttons & HidNpadButton_A) && !g_look_mode && !g_btn[BTN_A].slot;
  const int px = (int)g_ptr_x, py = (int)g_ptr_y;
  if (click && g_ptr_slot < 0) {
    g_ptr_seen = now;
    g_ptr_slot = vt_down(px, py);
  } else if (!click && g_ptr_slot >= 0) {
    g_ptr_seen = now;
    vt_up(g_ptr_slot);
    g_ptr_slot = -1;
  } else if (g_ptr_slot >= 0) {
    g_ptr_seen = now;
    vt_move(g_ptr_slot, px, py);
  }
}

/* An Android key, down then up (nativeSetOnKeyDown / Up) */
static void key_press(int code) {
  if (dcr_config()->log_input)
    debugPrintf("[input] key %d\n", code);
  if (g_n.KeyDown)
    g_n.KeyDown(ENV, g_cls_game, code);
  if (g_n.KeyUp)
    g_n.KeyUp(ENV, g_cls_game, code);
}

static void pad_poll(void) {
  if (!g_pad_ready)
    return;
  /* Every controller plays: their buttons together, each stick from the
   * controller pushing it furthest. The Joy-Cons are not always player 1
   * (another controller, or a remote tool's virtual one, may hold that slot). */
  u64 buttons = 0;
  float sticks[4] = {0, 0, 0, 0};
  g_pad_present = 0;
  for (int s = 0; s < RT_PAD_SLOTS; s++) {
    padUpdate(&g_pads[s]);
    if (!padIsConnected(&g_pads[s]))
      continue;
    g_pad_present = 1;
    float st[4] = {0, 0, 0, 0};
    buttons |= rt_pad_read(&g_pads[s], st);
    for (int k = 0; k < 4; k += 2)
      if (st[k] * st[k] + st[k + 1] * st[k + 1] > sticks[k] * sticks[k] + sticks[k + 1] * sticks[k + 1])
        sticks[k] = st[k], sticks[k + 1] = st[k + 1];
  }
  g_stick[0][0] = sticks[0], g_stick[0][1] = sticks[1];
  g_stick[1][0] = sticks[2], g_stick[1][1] = sticks[3];
  const u64 pressed = buttons & ~g_buttons;
  g_buttons = buttons;

  /* Minus and Plus with no HUD place: the phone's Back and Menu keys */
  if ((pressed & HidNpadButton_Minus) && !g_btn[BTN_MINUS].on)
    key_press(AK_BACK);
  if ((pressed & HidNpadButton_Plus) && !g_btn[BTN_PLUS].on)
    key_press(AK_MENU);

  /* the right stick's job: R3 switches; Minus / Plus bring the cursor, the
   * left stick the look */
  if (pressed & HidNpadButton_StickR)
    set_look_mode(!g_look_mode, "R3");
  else if (pressed & (HidNpadButton_Minus | HidNpadButton_Plus))
    set_look_mode(0, "Minus / Plus");
  else if (g_joy_on && sqrtf(g_stick[0][0] * g_stick[0][0] + g_stick[0][1] * g_stick[0][1]) > 0.5f)
    set_look_mode(1, "left stick");
  {
    static u64 last;
    const u64 now = armGetSystemTick();
    const float dt = last ? (float)armTicksToNs(now - last) / 1e9f : 0.0f;
    last = now;
    if (g_look_mode)
      look_move(dt);
    else
      pointer_move(dt);
  }

  /* the buttons: a finger held on the HUD's button while the pad's is held
   * (A and Y, the action buttons in the middle, only in look mode: in cursor
   * mode A taps at the cursor, and the middle of the pause menu is its exit) */
  for (int i = 0; i < NBTN; i++) {
    if (!g_btn[i].on)
      continue;
    const int down = !!(buttons & k_btn_names[i].button) && ((i != BTN_A && i != BTN_Y) || g_look_mode || g_btn[i].slot);
    if (down && g_btn[i].slot == 0) {
      const int sl = vt_down(g_btn[i].x, g_btn[i].y);
      g_btn[i].slot = sl < 0 ? 0 : sl + 1;
    } else if (!down && g_btn[i].slot > 0) {
      vt_up(g_btn[i].slot - 1);
      g_btn[i].slot = 0;
    }
  }

  /* the left stick: a finger on the move stick, moved from its centre */
  if (g_joy_on) {
    const float lx = g_stick[0][0], ly = -g_stick[0][1];
    const int pushed = sqrtf(lx * lx + ly * ly) > 0.25f;
    const int tx = g_joy_x + (int)(lx * (float)g_joy_r), ty = g_joy_y + (int)(ly * (float)g_joy_r);
    /* A touch stick may only follow a finger that slides: one that jumps from
     * the centre to the edge can be lost. So the finger goes down on the
     * centre and slides at most JOY_STEP pixels a frame towards where the
     * stick points. */
    static float jx, jy;
    if (pushed && g_joy_slot < 0) {
      g_joy_slot = vt_down(g_joy_x, g_joy_y);
      jx = (float)g_joy_x, jy = (float)g_joy_y;
    } else if (pushed && g_joy_slot >= 0) {
      const float dx = (float)tx - jx, dy = (float)ty - jy, d = sqrtf(dx * dx + dy * dy);
      if (d > JOY_STEP)
        jx += dx * JOY_STEP / d, jy += dy * JOY_STEP / d;
      else
        jx = (float)tx, jy = (float)ty;
      vt_move(g_joy_slot, (int)lroundf(jx), (int)lroundf(jy));
    } else if (!pushed && g_joy_slot >= 0) {
      vt_up(g_joy_slot);
      g_joy_slot = -1;
    }
  }

  pointer_click();
}

static void release_all_fingers(void) {
  for (int k = 0; k < MAX_FINGERS; k++)
    if (g_finger[k].on) {
      send_touch(k, 0, g_finger[k].x, g_finger[k].y);
      g_finger[k].on = 0, g_finger[k].virt = 0;
    }
  for (int i = 0; i < NBTN; i++)
    g_btn[i].slot = 0;
  g_joy_slot = g_ptr_slot = g_look_slot = -1;
}

/* the cursor: an arrow over the engine's frame, drawn with OpenGL ES 1 calls
 * that leave the engine's state as they found it */
static struct {
  void (*GetIntegerv)(unsigned, int *);
  void (*GetFloatv)(unsigned, float *);
  unsigned char (*IsEnabled)(unsigned);
  void (*Enable)(unsigned);
  void (*Disable)(unsigned);
  void (*EnableClientState)(unsigned);
  void (*DisableClientState)(unsigned);
  void (*ClientActiveTexture)(unsigned);
  void (*MatrixMode)(unsigned);
  void (*PushMatrix)(void);
  void (*PopMatrix)(void);
  void (*LoadMatrixf)(const float *);
  void (*LoadIdentity)(void);
  void (*Color4f)(float, float, float, float);
  void (*BlendFunc)(unsigned, unsigned);
  void (*BindBuffer)(unsigned, unsigned);
  void (*VertexPointer)(int, unsigned, int, const void *);
  void (*DrawArrays)(unsigned, int, int);
  void (*Viewport)(int, int, int, int);
  int ok;
} g_gl;

static void pointer_gl_init(void) {
  if (g_gl.ok)
    return;
#define L(n) g_gl.n = (void *)dcr_gl_lookup("gl" #n)
  L(GetIntegerv); L(GetFloatv); L(IsEnabled); L(Enable); L(Disable); L(EnableClientState);
  L(DisableClientState); L(ClientActiveTexture); L(MatrixMode); L(PushMatrix); L(PopMatrix);
  L(LoadMatrixf); L(LoadIdentity); L(Color4f); L(BlendFunc); L(BindBuffer); L(VertexPointer); L(DrawArrays);
#undef L
  g_gl.Viewport = (void *)dcr_gl_lookup("glViewport");
  const int have = g_gl.GetIntegerv && g_gl.GetFloatv && g_gl.IsEnabled && g_gl.Enable && g_gl.Disable &&
            g_gl.EnableClientState && g_gl.DisableClientState && g_gl.ClientActiveTexture && g_gl.MatrixMode &&
            g_gl.PushMatrix && g_gl.PopMatrix && g_gl.LoadMatrixf && g_gl.LoadIdentity && g_gl.Color4f &&
            g_gl.BlendFunc && g_gl.BindBuffer && g_gl.VertexPointer && g_gl.DrawArrays && g_gl.Viewport;
  g_gl.ok = have ? 1 : -1;
  if (!have)
    debugPrintf("[game] the pointer cursor cannot be drawn: a GL function is missing\n");
}

static void pointer_draw(void) {
  if (!g_pad_present || !pointer_visible())
    return;
  pointer_gl_init();
  if (g_gl.ok != 1)
    return;
  static const unsigned caps[] = {0x0DE1 /*TEXTURE_2D*/, 0x0B71 /*DEPTH_TEST*/, 0x0B90 /*STENCIL_TEST*/,
                                  0x0B44 /*CULL_FACE*/,  0x0BE2 /*BLEND*/,      0x0C11 /*SCISSOR_TEST*/,
                                  0x0B50 /*LIGHTING*/,   0x0B60 /*FOG*/,        0x0BC0 /*ALPHA_TEST*/};
  static const unsigned arrays[] = {0x8074 /*VERTEX*/, 0x8075 /*NORMAL*/, 0x8076 /*COLOR*/, 0x8078 /*TEXCOORD*/};
  unsigned char cap_on[sizeof caps / sizeof caps[0]], arr_on[sizeof arrays / sizeof arrays[0]];
  int matrix_mode = 0, client_tex = 0x84C0, blend_src = 1, blend_dst = 0, array_buf = 0, vp[4] = {0, 0, 0, 0};
  float color[4] = {1, 1, 1, 1};
  g_gl.GetIntegerv(0x0BA0 /*MATRIX_MODE*/, &matrix_mode);
  g_gl.GetIntegerv(0x84E1 /*CLIENT_ACTIVE_TEXTURE*/, &client_tex);
  g_gl.GetIntegerv(0x0BE1 /*BLEND_SRC*/, &blend_src);
  g_gl.GetIntegerv(0x0BE0 /*BLEND_DST*/, &blend_dst);
  g_gl.GetIntegerv(0x8894 /*ARRAY_BUFFER_BINDING*/, &array_buf);
  g_gl.GetIntegerv(0x0BA2 /*VIEWPORT*/, vp);
  g_gl.GetFloatv(0x0B00 /*CURRENT_COLOR*/, color);
  for (unsigned i = 0; i < sizeof caps / sizeof caps[0]; i++)
    cap_on[i] = g_gl.IsEnabled(caps[i]);
  g_gl.ClientActiveTexture(0x84C0);
  for (unsigned i = 0; i < sizeof arrays / sizeof arrays[0]; i++)
    arr_on[i] = g_gl.IsEnabled(arrays[i]);

  for (unsigned i = 0; i < sizeof caps / sizeof caps[0]; i++)
    g_gl.Disable(caps[i]);
  g_gl.Viewport(0, 0, g_w, g_h);
  g_gl.Enable(0x0BE2 /*BLEND*/);
  g_gl.BlendFunc(0x0302 /*SRC_ALPHA*/, 0x0303 /*ONE_MINUS_SRC_ALPHA*/);
  g_gl.DisableClientState(0x8075);
  g_gl.DisableClientState(0x8076);
  g_gl.DisableClientState(0x8078);
  g_gl.EnableClientState(0x8074);
  g_gl.BindBuffer(0x8892 /*ARRAY_BUFFER*/, 0);
  const float W = (float)REF_W, H = (float)REF_H;
  const float proj[16] = {2.0f / W, 0, 0, 0, 0, -2.0f / H, 0, 0, 0, 0, -1, 0, -1, 1, 0, 1};
  g_gl.MatrixMode(0x1701 /*PROJECTION*/);
  g_gl.PushMatrix();
  g_gl.LoadMatrixf(proj);
  g_gl.MatrixMode(0x1700 /*MODELVIEW*/);
  g_gl.PushMatrix();
  g_gl.LoadIdentity();
  const float s = H / 720.0f * 1.3f * (g_ptr_slot >= 0 ? 0.85f : 1.0f);
  const float x = g_ptr_x, y = g_ptr_y;
  const float fade = 1.0f;
  const float out[6] = {x, y, x, y + 32 * s, x + 22 * s, y + 23 * s};
  const float in[6] = {x + 2.5f * s, y + 6.5f * s, x + 2.5f * s, y + 25 * s, x + 17 * s, y + 21 * s};
  g_gl.Color4f(0.0f, 0.0f, 0.0f, 0.9f * fade);
  g_gl.VertexPointer(2, 0x1406 /*FLOAT*/, 0, out);
  g_gl.DrawArrays(0x0004 /*TRIANGLES*/, 0, 3);
  g_gl.Color4f(1.0f, 1.0f, 1.0f, 0.95f * fade);
  g_gl.VertexPointer(2, 0x1406, 0, in);
  g_gl.DrawArrays(0x0004, 0, 3);

  g_gl.PopMatrix();
  g_gl.MatrixMode(0x1701);
  g_gl.PopMatrix();
  g_gl.MatrixMode((unsigned)matrix_mode);
  for (unsigned i = 0; i < sizeof caps / sizeof caps[0]; i++)
    cap_on[i] ? g_gl.Enable(caps[i]) : g_gl.Disable(caps[i]);
  for (unsigned i = 0; i < sizeof arrays / sizeof arrays[0]; i++)
    arr_on[i] ? g_gl.EnableClientState(arrays[i]) : g_gl.DisableClientState(arrays[i]);
  g_gl.ClientActiveTexture((unsigned)client_tex);
  g_gl.BlendFunc((unsigned)blend_src, (unsigned)blend_dst);
  g_gl.BindBuffer(0x8892, (unsigned)array_buf);
  g_gl.Color4f(color[0], color[1], color[2], color[3]);
  /* the viewport as it was */
  if (vp[2] > 0 && vp[3] > 0)
    g_gl.Viewport(vp[0], vp[1], vp[2], vp[3]);
}

/* --------------------------------------------------------- lifecycle */
/* The runtime's applet lifecycle (rt_applet.c) calls these from the frame
 * loop's rt_applet_poll(): what the activity's onWindowFocusChanged did. */
void port_focus_lost(void) {
  ms_audio_pause(1); /* a movie's sound too */
  if (!g_engine_up)
    return;
  if (g_n.ViewPause)
    g_n.ViewPause(ENV, g_view);
  release_all_fingers();
}

void port_focus_gained(void) {
  ms_audio_pause(0);
  if (g_engine_up && g_n.ViewResume)
    g_n.ViewResume(ENV, g_view);
}

/* HOME and sleep freeze the whole process; the runtime's clocks find each
 * freeze: what Android does around it, the focus lost then back. */
void port_process_frozen(unsigned count) {
  debugPrintf("[game] the process was held (HOME menu or sleep; freeze %u)\n", count);
  port_focus_lost();
  port_focus_gained();
}

/* ---------------------------------------------------------------- EGL */
static int choose_config(void *dpy, void **cfg) {
  /* the best first: RGB8 with 24-bit depth and stencil, then less */
  static const struct { int depth, stencil; } tries[] = {{24, 8}, {16, 8}, {24, 0}, {16, 0}, {0, 0}};
  for (unsigned t = 0; t < sizeof tries / sizeof tries[0]; t++) {
    const fEGLint attrs[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES_BIT, EGL_SURFACE_TYPE, EGL_WINDOW_BIT, EGL_RED_SIZE, 8,
                             EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_DEPTH_SIZE, tries[t].depth,
                             EGL_STENCIL_SIZE, tries[t].stencil, EGL_NONE};
    fEGLint n = 0;
    if (b_eglChooseConfig(dpy, attrs, cfg, 1, &n) && n >= 1) {
      debugPrintf("[game] EGL config: RGB8, depth %d, stencil %d\n", tries[t].depth, tries[t].stencil);
      return 0;
    }
  }
  return -1;
}

/* The game draws with fixed-function OpenGL ES 1 (Irrlicht's OpenGL ES 1 driver):
 * an ES 1 context. */
static void egl_up(void) {
  {
    const int *sz = ms_render_sizes[dcr_config()->render_size];
    dcr_window_set_size(sz[0], sz[1]); /* before the window surface */
  }
  dcr_window_size(&g_w, &g_h);
  ms_gl_set_window(g_w, g_h);
  g_dpy = b_eglGetDisplay(NULL);
  fEGLint maj = 0, min = 0;
  if (!g_dpy || !b_eglInitialize(g_dpy, &maj, &min))
    fatal_error("The graphics driver did not start (eglInitialize 0x%x).", (unsigned)b_eglGetError());
  unsigned (*bind_api)(unsigned) = (unsigned (*)(unsigned))dcr_gl_lookup("eglBindAPI");
  if (bind_api)
    bind_api(EGL_OPENGL_ES_API);
  void *cfg = NULL;
  if (choose_config(g_dpy, &cfg))
    fatal_error("No OpenGL ES 1 window configuration (0x%x).", (unsigned)b_eglGetError());
  const fEGLint ctx_attrs[] = {EGL_CONTEXT_CLIENT_VERSION, 1, EGL_NONE};
  g_ctx = b_eglCreateContext(g_dpy, cfg, NULL, ctx_attrs);
  g_surf = b_eglCreateWindowSurface(g_dpy, cfg, nwindowGetDefault(), NULL);
  if (!g_surf || !g_ctx || !b_eglMakeCurrent(g_dpy, g_surf, g_surf, g_ctx))
    fatal_error("Could not create the OpenGL ES 1 context (surface %p, context %p, 0x%x).", g_surf, g_ctx,
                (unsigned)b_eglGetError());
  b_eglSwapInterval(g_dpy, 1);
  debugPrintf("[game] EGL %d.%d: OpenGL ES 1 on the window, %dx%d\n", (int)maj, (int)min, g_w, g_h);
}

static void egl_down(void) {
  if (!g_dpy)
    return;
  b_eglMakeCurrent(g_dpy, NULL, NULL, NULL);
  if (g_ctx)
    b_eglDestroyContext(g_dpy, g_ctx);
  if (g_surf)
    b_eglDestroySurface(g_dpy, g_surf);
  b_eglTerminate(g_dpy);
  g_dpy = g_surf = g_ctx = NULL;
}

/* ---------------------------------------------------------------- report */
static void report(void) {
  static u64 last_tick;
  static unsigned long last_frames;
  const u64 tick = armGetSystemTick();
  const unsigned long frames = (unsigned long)dcr_gl_frames();
  const double fps = last_tick ? (double)(frames - last_frames) * 1e9 / (double)armTicksToNs(tick - last_tick) : 0.0;
  last_tick = tick;
  last_frames = frames;
  char rate[24] = "";
  if (fps > 0.0)
    snprintf(rate, sizeof rate, " (%.1f fps)", fps);
  debugPrintf("[game] %lu frames%s, %d Java objects\n", frames, rate, jni_live_objects());
  dcr_boost_report();
  ms_gl_report();
  ms_gltrace_report();
}

/* ------------------------------------------------------------ the movies */
/* Played by ms_video.c on this thread, nothing of the engine running in
 * between (on Android an activity plays it over the paused game). A button
 * or a new touch skips it; the HOME menu holds it where it is. */
static void play_movie(void) {
  if (!ms_video_pending())
    return;
  const int engine = g_engine_up;
  if (engine) {
    if (g_n.ViewPause)
      g_n.ViewPause(ENV, g_view);
    release_all_fingers();
  }
  if (ms_video_begin()) {
    s32 touching = 0;
    HidTouchScreenState st;
    memset(&st, 0, sizeof st);
    if (hidGetTouchScreenStates(&st, 1))
      touching = st.count;
    while (ms_video_active() && !ms_quit_requested() && !rt_exit_requested() && appletMainLoop()) {
      rt_applet_poll();
      if (!rt_focused()) {
        /* HOME / sleep: the movie holds (its clock leaves this time out) */
        svcSleepThread(20000000ll);
        continue;
      } else {
        u64 down = 0;
        for (int s = 0; s < RT_PAD_SLOTS; s++) {
          padUpdate(&g_pads[s]);
          down |= padGetButtonsDown(&g_pads[s]);
        }
        if (down)
          ms_video_skip();
        memset(&st, 0, sizeof st);
        if (hidGetTouchScreenStates(&st, 1)) {
          if (st.count > touching)
            ms_video_skip();
          touching = st.count;
        }
      }
      ms_video_draw();
      b_eglSwapBuffers(g_dpy, g_surf);
    }
    ms_video_end();
    debugPrintf("[game] movie over, the game goes on\n");
    log_flush_ring();
  }
  ms_java_movie_shown();
  /* the buttons that skipped it are not the game's */
  for (int s = 0; s < RT_PAD_SLOTS; s++)
    padUpdate(&g_pads[s]);
  if (engine && g_n.ViewResume)
    g_n.ViewResume(ENV, g_view);
}

/* ----------------------------------------------------------------- run */
int ms_game_run(void) {
  egl_up();
  ms_java_init();

  /* a pad, handheld Joy-Cons included, and the touch screen */
  rt_pad_setup(8, 1);
  for (int s = 0; s < RT_PAD_SLOTS; s++)
    rt_pad_slot(&g_pads[s], s);
  g_pad_ready = 1;
  touch_init();
  buttons_load();

  {
    char real[DCR_PATH_MAX], probe[DCR_PATH_MAX + 32];
    snprintf(probe, sizeof probe, "%s/data_common.pak", dcr_translate_path(MS_DATA_DIR, real, sizeof real));
    struct stat sb;
    if (stat(probe, &sb) != 0)
      debugPrintf("[game] WARNING: no game data at %s -- copy the \"gameloft\" folder to %s\n", real, dcr_game_root());
    else
      debugPrintf("[game] game data: %s\n", real);
  }

  ms_audio_init();

  /* the classes the natives belong to: the static natives get them as "this",
   * the instance ones one object of their class */
  g_cls_renderer = jni_class(MS_CLS_RENDERER)->obj;
  g_cls_game = jni_class(MS_CLS_GAME)->obj;
  g_cls_media = jni_class(MS_CLS_MEDIA)->obj;
  g_cls_view = jni_class(MS_CLS_VIEW)->obj;
  g_cls_res = jni_class(MS_CLS_RES)->obj;
  g_renderer = jni_singleton(MS_CLS_RENDERER);
  g_game = jni_singleton(MS_CLS_GAME);
  g_view = jni_singleton(MS_CLS_VIEW);

  /* ---- SandstormRenderer.onSurfaceCreated ---- */
  debugPrintf("[game] SandstormRenderer.nativeGetJNIEnv()\n");
  g_n.RendererGetEnv(ENV, g_renderer);
  /* GLResLoader.init(): nativeInit(0) */
  if (g_n.ResInit)
    g_n.ResInit(ENV, g_cls_res, 0);
  /* GLMediaPlayer.init(): the sound counts, then nativeInit() */
  if (g_n.MediaInit) {
    const jint total = g_n.MediaTotalSounds ? g_n.MediaTotalSounds(ENV, g_cls_media) : 0;
    const jint same = g_n.MediaTotalSoundsOfSameInstance ? g_n.MediaTotalSoundsOfSameInstance(ENV, g_cls_media) : 0;
    debugPrintf("[game] GLMediaPlayer: %d sounds, %d of the same instance\n", (int)total, (int)same);
    g_n.MediaInit(ENV, g_cls_media);
  }
  debugPrintf("[game] Sandstorm.nativeInit()\n");
  g_n.GameInit(ENV, g_cls_game);
  debugPrintf("[game] SandstormRenderer.nativeInit(0, 1, %d, %d, language %d)\n", g_w, g_h, ms_language());
  g_n.RendererInit(ENV, g_renderer, 0, 1, g_w, g_h, ms_language());
  /* ---- SandstormRenderer.onSurfaceChanged ---- */
  if (g_n.RendererResize)
    g_n.RendererResize(ENV, g_cls_renderer, g_w, g_h);
  /* ---- onWindowFocusChanged(true): the view's onResume ---- */
  if (g_n.ViewResume)
    g_n.ViewResume(ENV, g_view);
  g_engine_up = 1;
  debugPrintf("[game] the engine is up (window %dx%d)\n", g_w, g_h);
  log_flush_ring();

  dcr_watchdog_start();

  u64 last_report = armGetSystemTick(), sec_tick = last_report;
  unsigned long sec_frames = (unsigned long)dcr_gl_frames();
  ms_saltynx_init(g_w, g_h);
  int first = 1;
  unsigned long quiet_at = 0;
  while (!ms_quit_requested() && !rt_exit_requested() && appletMainLoop()) {
    rt_applet_poll(); /* focus, freezes: port_focus_lost/gained, port_process_frozen */
    if (!rt_focused()) {
      svcSleepThread(50000000ll);
      continue;
    }
    play_movie(); /* GLMediaPlayer.loadMovie, if the last frame asked for one */
    touch_echo(); /* before this frame's input: the downs of the last frame */
    pad_poll();
    touch_poll();
    g_n.RendererRender(ENV, g_cls_renderer); /* onDrawFrame */
    pointer_draw();
    b_eglSwapBuffers(g_dpy, g_surf);

    const unsigned long frames = (unsigned long)dcr_gl_frames();
    if (first) {
      first = 0;
      dcr_boost_launch_end();
      debugPrintf("[game] first frame presented\n");
      quiet_at = frames + 180;
    }
    /* From ~3 s after the first picture the log goes to a RAM ring (util.c),
     * written out every 10 s and by the watchdog. */
    if (quiet_at && frames >= quiet_at) {
      quiet_at = 0;
      log_set_quiet(1);
    }
    const u64 now = armGetSystemTick();
    /* once a second: the rate for SaltyNX's overlays */
    if (armTicksToNs(now - sec_tick) >= 1000000000ull) {
      ms_saltynx_second((unsigned)(frames - sec_frames));
      sec_tick = now, sec_frames = frames;
    }
    if (armTicksToNs(now - last_report) >= 10000000000ull) {
      last_report = now;
      report();
      log_flush_ring();
    }
  }

  /* ---- onPause, onDestroy ---- */
  debugPrintf("[game] leaving (%s)\n", ms_quit_requested() ? "the game quit" : "closed from the system");
  log_set_quiet(0);
  rt_applet_stop();
  if (g_n.RendererDestroy)
    g_n.RendererDestroy(ENV, g_renderer);
  ms_audio_shutdown();
  egl_down();
  debugPrintf("[game] closed\n");
  log_flush_ring();
  return 0;
}
