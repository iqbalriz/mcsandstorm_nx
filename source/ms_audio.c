/* ms_audio.c -- the game's GLMediaPlayer, played through audout.
 *
 * Gameloft's Java has two players over .ogg files the library names once
 * (registerSoundFile(id, path): the path without its extension):
 *   "sounds"  android.media.SoundPool: playSound(id, volume, pitch) --
 *             effects, one instance per id (a new play restarts it)
 *   "music"   one android.media.MediaPlayer per id: playMusic(id, volume,
 *             loop), pause / resume / stop, and isMediaPlaying(id), which the
 *             library polls to know one is over (music, speech, ambiences).
 * Both are answered here (ms_java.c routes the calls): a voice decodes its
 * ogg as it plays (stb_vorbis, a short chunk at a time), and the runtime's
 * mixer pump (rt_audout.c) sums the playing voices, resampled to the
 * device's 48 kHz. "Loaded" is only a flag: a file is opened when it plays.
 * MIT (stb_vorbis: public domain / MIT, Sean Barrett).
 */
#include <malloc.h>
#include <math.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <switch.h>

#define STB_VORBIS_NO_PUSHDATA_API
#include "stb_vorbis.h"

#include "ms.h"
#include "config.h"
#include "dcr_config.h"
#include "dcr_path.h"
#include "rt_audout.h"
#include "util.h"

#define MAX_VOICES 24
#define MAX_IDS 2048
#define CHUNK 2048 /* frames decoded at a time */

enum { K_SND, K_MUS };

typedef struct {
  int used;
  int kind, id, inst;
  stb_vorbis *vb;
  int ch, rate, loop, paused;
  float gain;
  double pos, step; /* in source frames, relative to buf[0]; source frames per output frame */
  int n;            /* frames in buf */
  uint32_t age;
  int16_t buf[(CHUNK + 1) * 2];
} Voice;

static Voice g_voices[MAX_VOICES];
static char *g_name[MAX_IDS]; /* registerSoundFile's path, without the extension */
static float g_vol[2] = {1.0f, 1.0f}; /* setVolume (sounds), setVolumeMusic */
static Mutex g_lock;
static uint32_t g_started;
static unsigned g_out_rate = 48000;
static float g_master = 1.0f;
static int g_ready;

#define LOG(...)                       \
  do {                                 \
    if (dcr_config()->log_sound)       \
      debugPrintf("[audio] " __VA_ARGS__); \
  } while (0)

static int id_ok(int id) { return id >= 0 && id < MAX_IDS && g_name[id]; }

static void voice_free(Voice *v) {
  if (v->vb)
    stb_vorbis_close(v->vb);
  v->vb = NULL;
  v->used = 0;
}

/* the next chunk of the ogg, the last frame kept in front for the interpolation */
static int refill(Voice *v) {
  const int ch = v->ch;
  int base = 0;
  if (v->n > 0) {
    memcpy(v->buf, v->buf + (size_t)(v->n - 1) * ch, sizeof(int16_t) * ch);
    base = 1;
  }
  int got = stb_vorbis_get_samples_short_interleaved(v->vb, ch, v->buf + base * ch, CHUNK * ch);
  if (got == 0 && v->loop && stb_vorbis_seek_start(v->vb))
    got = stb_vorbis_get_samples_short_interleaved(v->vb, ch, v->buf + base * ch, CHUNK * ch);
  if (got == 0)
    return 0;
  if (base)
    v->pos -= (double)(v->n - 1);
  else
    v->pos = 0;
  v->n = base + got;
  return 1;
}

static void mix(int16_t *out, int frames, void *ud) {
  (void)ud;
  static int32_t acc[RT_AUDOUT_FRAMES * 2];
  memset(acc, 0, sizeof(int32_t) * (size_t)frames * 2);
  mutexLock(&g_lock);
  for (int k = 0; k < MAX_VOICES; k++) {
    Voice *v = &g_voices[k];
    if (!v->used || v->paused)
      continue;
    const float g = v->gain * g_vol[v->kind] * g_master * 0.8f;
    for (int f = 0; f < frames; f++) {
      while ((int)v->pos + 1 >= v->n) {
        if (!refill(v)) {
          voice_free(v);
          goto next;
        }
      }
      const int i0 = (int)v->pos;
      const float t = (float)(v->pos - (double)i0);
      float l, r;
      if (v->ch == 2) {
        l = v->buf[i0 * 2] + (v->buf[i0 * 2 + 2] - v->buf[i0 * 2]) * t;
        r = v->buf[i0 * 2 + 1] + (v->buf[i0 * 2 + 3] - v->buf[i0 * 2 + 1]) * t;
      } else {
        l = r = v->buf[i0] + (v->buf[i0 + 1] - v->buf[i0]) * t;
      }
      acc[f * 2] += (int32_t)lrintf(l * g);
      acc[f * 2 + 1] += (int32_t)lrintf(r * g);
      v->pos += v->step;
    }
  next:;
  }
  mutexUnlock(&g_lock);
  for (int i = 0; i < frames * 2; i++)
    out[i] = (int16_t)(acc[i] > 32767 ? 32767 : acc[i] < -32768 ? -32768 : acc[i]);
  ms_video_mix(out, frames, (int)g_out_rate, g_master); /* the logo movie's sound, if it plays */
}

int ms_audio_init(void) {
  mutexInit(&g_lock);
  g_master = (float)dcr_config()->volume / 100.0f;
  if (rt_audout_open() != 0)
    return -1;
  g_out_rate = rt_audout_rate();
  if (rt_audout_pump_start(mix, NULL, 0x2A, -2) != 0) {
    debugPrintf("[audio] mixer thread -- no sound\n");
    return -1;
  }
  g_ready = 1;
  debugPrintf("[audio] %d voices, mixed at %u Hz, volume %d%%\n", MAX_VOICES, g_out_rate, dcr_config()->volume);
  return 0;
}

void ms_audio_shutdown(void) {
  if (!g_ready)
    return;
  g_ready = 0;
  rt_audout_pump_stop();
  rt_audout_close();
  mutexLock(&g_lock);
  for (int i = 0; i < MAX_VOICES; i++)
    if (g_voices[i].used)
      voice_free(&g_voices[i]);
  mutexUnlock(&g_lock);
}

void ms_audio_pause(int paused) {
  if (g_ready)
    rt_audout_pause(paused);
}

/* with g_lock held */
static Voice *find(int kind, int id, int inst) {
  for (int i = 0; i < MAX_VOICES; i++) {
    Voice *v = &g_voices[i];
    if (v->used && v->kind == kind && v->id == id && (inst < 0 || v->inst == inst))
      return v;
  }
  return NULL;
}


/* registerSoundFile(id, path): the Java keeps the path up to its first '.' and
 * plays <that>.ogg; a relative one is the game folder's */
void ms_audio_register(int id, const char *path) {
  if (id < 0 || id >= MAX_IDS || !path)
    return;
  char buf[DCR_PATH_MAX];
  if (path[0] == '/')
    snprintf(buf, sizeof buf, "%s", path);
  else
    snprintf(buf, sizeof buf, "%s/%s", MS_DATA_DIR, path[0] == '.' && path[1] == '/' ? path + 2 : path);
  char *slash = strrchr(buf, '/'), *dot = strchr(slash ? slash : buf, '.');
  if (dot)
    *dot = 0;
  free(g_name[id]);
  g_name[id] = strdup(buf);
  LOG("sound %d = %s\n", id, buf);
}

static stb_vorbis *open_sound(int id, int *err) {
  char real[DCR_PATH_MAX], path[DCR_PATH_MAX + 8];
  snprintf(path, sizeof path, "%s.ogg", g_name[id]);
  return stb_vorbis_open_filename(dcr_translate_path(path, real, sizeof real), err, NULL);
}

static void start(int kind, int id, float volume, float pitch, int loop) {
  if (!g_ready || !id_ok(id))
    return;
  int err = 0;
  stb_vorbis *vb = open_sound(id, &err);
  LOG("%s %d vol %.2f pitch %.2f%s: %s\n", kind == K_MUS ? "music" : "sound", id, (double)volume, (double)pitch,
      loop ? " loop" : "", vb ? "playing" : "cannot open");
  if (!vb)
    return;
  const stb_vorbis_info info = stb_vorbis_get_info(vb);
  if (info.channels < 1 || info.channels > 2) {
    stb_vorbis_close(vb);
    return;
  }
  if (!(pitch >= 0.25f && pitch <= 4.0f))
    pitch = 1.0f;
  mutexLock(&g_lock);
  Voice *v = find(kind, id, -1);
  for (int i = 0; i < MAX_VOICES && !v; i++)
    if (!g_voices[i].used)
      v = &g_voices[i];
  if (!v) { /* all busy: the oldest effect goes (a looping one last) */
    for (int i = 0; i < MAX_VOICES; i++) {
      Voice *c = &g_voices[i];
      if (!v || (c->loop < v->loop) || (c->loop == v->loop && (int32_t)(c->age - v->age) < 0))
        v = c;
    }
  }
  voice_free(v);
  v->used = 1;
  v->kind = kind, v->id = id, v->inst = 0;
  v->vb = vb;
  v->ch = info.channels;
  v->rate = (int)info.sample_rate;
  v->loop = loop;
  v->paused = 0;
  v->gain = volume < 0 ? 0 : volume > 1 ? 1 : volume;
  v->pos = 0;
  v->n = 0;
  v->step = (double)v->rate * (double)pitch / (double)g_out_rate;
  v->age = ++g_started;
  mutexUnlock(&g_lock);
}

static void stop(int kind, int id) {
  if (!g_ready)
    return;
  mutexLock(&g_lock);
  for (Voice *v; (v = find(kind, id, -1));)
    voice_free(v);
  mutexUnlock(&g_lock);
}

static void set_paused(int kind, int id, int paused) {
  if (!g_ready)
    return;
  mutexLock(&g_lock);
  for (int i = 0; i < MAX_VOICES; i++) {
    Voice *v = &g_voices[i];
    if (v->used && v->kind == kind && (id < 0 || v->id == id))
      v->paused = paused;
  }
  mutexUnlock(&g_lock);
}

static void stop_kind(int kind) {
  if (!g_ready)
    return;
  mutexLock(&g_lock);
  for (int i = 0; i < MAX_VOICES; i++)
    if (g_voices[i].used && g_voices[i].kind == kind)
      voice_free(&g_voices[i]);
  mutexUnlock(&g_lock);
}

/* started, not over and not paused */
static int playing(int kind, int id) {
  if (!g_ready)
    return 0;
  mutexLock(&g_lock);
  const Voice *v = find(kind, id, -1);
  const int on = v && !v->paused;
  mutexUnlock(&g_lock);
  return on;
}

/* ------------------------------------------------------------ sounds */
void ms_snd_play(int id, float volume, float pitch) { start(K_SND, id, volume, pitch, 0); }
void ms_snd_stop(int id) { stop(K_SND, id); }
void ms_snd_pause(int id, int paused) { set_paused(K_SND, id, paused); }
int ms_snd_playing(int id) { return playing(K_SND, id); }
void ms_snd_stop_all(void) { stop_kind(K_SND); }
void ms_snd_pause_all(int paused) { set_paused(K_SND, -1, paused); }
void ms_snd_set_volume(float volume) { g_vol[K_SND] = volume < 0 ? 0 : volume > 1 ? 1 : volume; }

/* getVoiceDuration(id): the sound's length in ms (the Java measures it once
 * with MediaPlayer.getDuration) */
int ms_snd_duration_ms(int id) {
  if (!id_ok(id))
    return 0;
  int err = 0;
  stb_vorbis *vb = open_sound(id, &err);
  if (!vb)
    return 0;
  const stb_vorbis_info info = stb_vorbis_get_info(vb);
  const unsigned n = stb_vorbis_stream_length_in_samples(vb);
  stb_vorbis_close(vb);
  return info.sample_rate ? (int)((uint64_t)n * 1000u / info.sample_rate) : 0;
}

/* ------------------------------------------------------------- music */
/* playMusic(id, volume, loop): loop != 0 loops (MediaPlayer.setLooping) */
void ms_mus_play(int id, float volume, int loop) { start(K_MUS, id, volume, 1.0f, loop != 0); }
void ms_mus_stop(int id) { stop(K_MUS, id); }
void ms_mus_pause(int id, int paused) { set_paused(K_MUS, id, paused); }
int ms_mus_playing(int id) { return playing(K_MUS, id); }
void ms_mus_stop_all(void) { stop_kind(K_MUS); }
void ms_mus_pause_all(int paused) { set_paused(K_MUS, -1, paused); }
void ms_mus_set_volume(float volume) { g_vol[K_MUS] = volume < 0 ? 0 : volume > 1 ? 1 : volume; }
