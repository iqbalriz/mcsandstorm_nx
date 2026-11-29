/* ms_saltynx.c -- the frame rate for SaltyNX's overlays (Status Monitor and
 * its forks: the FPS and resolution rows).
 *
 * Those overlays do not measure anything themselves: they read a 4 KB page
 * that the SaltyNX sysmodule shares, where its NX-FPS plugin -- loaded into a
 * retail game, hooking the game's present call -- keeps a block of frame
 * times. SaltyNX does not load into this program (the plugin hooks NVN / EGL /
 * Vulkan entry points of a 64-bit game), so this file does the plugin's part:
 * it asks the sysmodule for the page, takes a block in it, and writes the
 * times of the frames it presents.
 *
 * The protocol, as SaltyNX 0.7+ and the overlays use it (written here from
 * its description; the layouts are SaltyNX's own):
 *   - the named port "SaltySD" (one session at a time): command 7 returns
 *     the page's handle (a copied handle), command 6 reserves `size` bytes and
 *     returns their offset, command 0 ends the session; each sends the PID.
 *     The page is 0x1000 bytes, mapped read-write.
 *   - the block, found in the page by its magic 0x465053 at a 4-byte step,
 *     is NxFpsSharedBlock (174 bytes, packed). The overlay reads the FPS from
 *     ticks[] (the last ten frame times, in system ticks), and the resolution
 *     row from render[0] / viewport[0] (`calls` must not be 0xFFFF, its
 *     "unknown" mark); it clears plugin_active to see whether the writer is
 *     alive, so that is set again on every frame.
 *   - a reservation is only undone when SaltyNX loads into a game, which it
 *     never does here: an existing block is reused, so launches do not use the
 *     page up.
 *
 * Reference: StevensND's nfsmw-nx (docs/console-overlays.md), which worked
 * this out for a homebrew program first. [overlays] saltynx in config.ini turns
 * it off. MIT.
 */
#include <stdint.h>
#include <string.h>
#include <switch.h>

#include "dcr_config.h"
#include "ms.h"
#include "util.h"

#define FPS_MAGIC 0x465053u
#define PAGE_SIZE_SHARED 0x1000
#define API_OPENGL 2 /* NX-FPS's api field: 1 NVN, 2 OpenGL, 3 Vulkan */

typedef struct {
  uint16_t width, height, calls;
} __attribute__((packed)) ResCalls;

typedef struct {
  uint32_t magic;
  uint8_t fps;
  float fps_average;
  uint8_t plugin_active;
  uint8_t fps_locked;
  uint8_t fps_mode;
  uint8_t zero_sync;
  uint8_t patch_applied;
  uint8_t api;
  uint32_t ticks[10];
  uint8_t buffers;
  uint8_t set_buffers;
  uint8_t active_buffers;
  uint8_t set_active_buffers;
  uint8_t display_sync;
  ResCalls render[8];
  ResCalls viewport[8];
  uint8_t force_original_refresh_rate;
  uint8_t dont_force_60_in_docked;
  uint8_t force_suspend;
  uint8_t current_refresh_rate;
  float read_speed_per_second;
  uint8_t fps_locked_docked;
  uint64_t frame_number;
  int8_t expected_set_buffers;
} __attribute__((packed)) FpsBlock;

_Static_assert(sizeof(FpsBlock) == 174, "NxFpsSharedBlock is 174 bytes");

static SharedMemory g_shm;
static uint8_t *g_page;
static volatile FpsBlock *g_block;
static int g_tries, g_told;
static uint64_t g_prev_tick, g_frames;
static unsigned g_tick_pos;
static uint8_t g_fps;
static uint16_t g_w, g_h;

static volatile FpsBlock *find_block(void) {
  if (!g_page)
    return NULL;
  for (size_t o = 0; o + sizeof(FpsBlock) <= PAGE_SIZE_SHARED; o += 4) {
    uint32_t v;
    memcpy(&v, g_page + o, 4);
    if (v == FPS_MAGIC)
      return (volatile FpsBlock *)(g_page + o);
  }
  return NULL;
}

static int block_ok(void) { return g_block && g_block->magic == FPS_MAGIC; }

/* One try at the port: map the page (once), then find or reserve the block. */
static void attach(void) {
  if (!dcr_config()->saltynx || g_tries > 40)
    return;
  if (g_page && (g_block = find_block()))
    return;
  g_tries++;
  Handle port = INVALID_HANDLE;
  Result rc = svcConnectToNamedPort(&port, "SaltySD");
  if (R_FAILED(rc)) {
    if (!g_told++)
      debugPrintf("[saltynx] no SaltySD port (0x%x)%s\n", (unsigned)rc,
                  rc == 0xF201 ? ": SaltyNX is not installed or not running" : "");
    return;
  }
  Service s = {0};
  s.session = port;
  if (!g_page) {
    Handle mem = INVALID_HANDLE;
    rc = serviceDispatch(&s, 7, .in_send_pid = true, .out_handle_attrs = {SfOutHandleAttr_HipcCopy},
                         .out_handles = &mem);
    if (R_SUCCEEDED(rc)) {
      shmemLoadRemote(&g_shm, mem, PAGE_SIZE_SHARED, Perm_Rw);
      if (R_SUCCEEDED(shmemMap(&g_shm)))
        g_page = shmemGetAddr(&g_shm);
    }
    if (!g_page)
      debugPrintf("[saltynx] the port gave no shared page (0x%x)\n", (unsigned)rc);
  }
  if (g_page && !(g_block = find_block())) {
    uint64_t size = sizeof(FpsBlock), off = 0;
    rc = serviceDispatchInOut(&s, 6, size, off, .in_send_pid = true);
    if (R_SUCCEEDED(rc) && off + sizeof(FpsBlock) <= PAGE_SIZE_SHARED) {
      volatile FpsBlock *b = (volatile FpsBlock *)(g_page + off);
      memset((void *)b, 0, sizeof(FpsBlock));
      b->magic = FPS_MAGIC;
      g_block = b;
      debugPrintf("[saltynx] FPS block made at offset 0x%x\n", (unsigned)off);
    } else {
      debugPrintf("[saltynx] no room for the FPS block (0x%x)\n", (unsigned)rc);
    }
  } else if (g_block) {
    debugPrintf("[saltynx] FPS block found: reusing it\n");
  }
  /* command 0, then our end closed too: the port takes one session, and the
   * overlay needs it. The page's handle is ours and stays. */
  const uint64_t zero = 0;
  serviceDispatchIn(&s, 0, zero, .in_send_pid = true);
  svcCloseHandle(port);
  if (g_block)
    g_tries = 0;
}

void ms_saltynx_init(int width, int height) {
  g_w = (uint16_t)width, g_h = (uint16_t)height;
  attach();
}

/* Every presented frame: the frame's time into the ring, and alive. */
void port_gl_after_swap(uint32_t frame) {
  (void)frame;
  if (!block_ok())
    return;
  volatile FpsBlock *b = g_block;
  b->plugin_active = 1;
  b->api = API_OPENGL;
  const uint64_t now = armGetSystemTick();
  if (g_prev_tick) {
    const uint64_t d = now - g_prev_tick;
    b->ticks[g_tick_pos] = (uint32_t)(d > 0xFFFFFFFFull ? 0xFFFFFFFFull : d);
    g_tick_pos = (g_tick_pos + 1) % 10;
    b->frame_number = ++g_frames;
  }
  g_prev_tick = now;
}

/* Once a second, from the frame loop: the rate, the resolution; and a new
 * try when there is no block yet (the overlay or SaltyNX came later), or the
 * block went away. */
void ms_saltynx_second(unsigned fps) {
  if (!dcr_config()->saltynx)
    return;
  g_fps = (uint8_t)(fps > 255 ? 255 : fps);
  if (!block_ok()) {
    g_block = NULL;
    attach();
    if (!block_ok())
      return;
    g_prev_tick = 0;
  }
  volatile FpsBlock *b = g_block;
  b->plugin_active = 1;
  b->api = API_OPENGL;
  b->fps = g_fps;
  b->fps_average = (float)g_fps;
  const ResCalls r = {g_w, g_h, (uint16_t)(g_fps ? g_fps : 1)};
  memcpy((void *)&b->render[0], &r, sizeof r);
  memcpy((void *)&b->viewport[0], &r, sizeof r);
  if (g_fps && b->ticks[0] == 0) { /* an empty ring reads as "inf" */
    const uint32_t per = (uint32_t)(armGetSystemTickFreq() / g_fps);
    for (unsigned i = 0; i < 10; i++)
      b->ticks[i] = per;
  }
}
