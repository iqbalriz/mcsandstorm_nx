/* ms_java.c -- the Java side of Modern Combat: Sandstorm, as the library sees it.
 *
 * Gameloft's Java (Sandstorm, SandstormRenderer, GLMediaPlayer, GLResLoader,
 * the SMS / HTTP billing, the licence, the installer and the GLive classes)
 * does not run here: ms_game.c does what the activity and the renderer did.
 * What the LIBRARY calls back through JNI is small, all of it static methods
 * it looks up in its nativeInit calls (the names and signatures are strings in
 * the library):
 *
 *   Sandstorm      the demo / billing questions, the ATC switch, trophies,
 *                  the browser and GLive, sending the app away
 *   GLMediaPlayer  the sound: SoundPool for effects, MediaPlayer for music,
 *                  and the movie player
 *   GLResLoader    files of the APK (res/raw)
 *
 * The answers are those of the full game on a phone with no network and no
 * store: not a demo, no billing. Anything else the library asks for is logged
 * once as unhandled (jni_core.c): that list is the to-do list. MIT.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <switch.h>

#include "ms.h"
#include "config.h"
#include "dcr_config.h"
#include "jni.h"
#include "rt_applet.h"
#include "util.h"

#define H(fn) static jvalue fn(JObj *self, const jvalue *a, const JMethod *m)

static int g_quit;

int ms_quit_requested(void) { return g_quit; }

/* Sandstorm.getLanguage(): the phone's ISO-3 language as the game numbers it
 * (ISO3Languages[]): eng 0, fra 1, deu 2, spa 3, ita 4, jpn 5, por (Brazil) 6,
 * por (Portugal) 7. */
int ms_language(void) {
  static const int k_game[] = {0, 1, 2, 3, 4, 5, 6}; /* in ms_language_codes[]'s order */
  const int i = dcr_config()->language;
  return i >= 0 && i < (int)(sizeof k_game / sizeof k_game[0]) ? k_game[i] : 0;
}

/* Sandstorm.Exit(): System.exit -- the game's own quit */
H(h_exit) {
  debugPrintf("[java] Exit(): closing the game\n");
  g_quit = 1;
  return jv_none();
}

/* GetDoubleOptionText1/2/3(): the billing server's texts -- there are none */
H(h_no_bytes) { return jv_l(jni_array('B', 0)); }

/* getHostName(): the Gameloft Live server -- none */
H(h_no_string) { return jv_l(jni_str("")); }

/* ------------------------------------------------------------ GLMediaPlayer */
static float arg_f(const jvalue *a, int i) { return a[i].f; }

H(h_register) {
  ms_audio_register(a[0].i, a[1].l ? jni_utf(a[1].l) : NULL);
  return jv_none();
}
/* isSoundLoaded(id, inst) / isMusicLoaded(id): 0 loaded, -1 not -- every
 * registered sound counts as loaded (a file is opened when it plays) */
H(h_loaded) { return jv_i(0); }
H(h_snd_play) { ms_snd_play(a[0].i, arg_f(a, 1), arg_f(a, 2)); return jv_none(); }
/* playSoundAsync(id, volume): AsyncPlayer, the voices */
H(h_snd_async) { ms_snd_play(a[0].i, arg_f(a, 1), 1.0f); return jv_none(); }
H(h_snd_stop) { ms_snd_stop(a[0].i); return jv_none(); }
H(h_snd_pause) { ms_snd_pause(a[0].i, 1); return jv_none(); }
H(h_snd_resume) { ms_snd_pause(a[0].i, 0); return jv_none(); }
H(h_snd_playing) { return jv_z(ms_snd_playing(a[0].i)); }
H(h_snd_volume) { ms_snd_set_volume(arg_f(a, 0)); return jv_none(); }
H(h_snd_ready) { return jv_i(0); } /* getSoundReady(id): the free instance, 0 */
H(h_duration) { return jv_i(ms_snd_duration_ms(a[0].i)); }
H(h_snd_stop_all) { ms_snd_stop_all(); return jv_none(); }

H(h_mus_play) { ms_mus_play(a[0].i, arg_f(a, 1), a[2].i); return jv_none(); }
H(h_mus_stop) { ms_mus_stop(a[0].i); return jv_none(); }
H(h_mus_pause) { ms_mus_pause(a[0].i, 1); return jv_none(); }
H(h_mus_resume) { ms_mus_pause(a[0].i, 0); return jv_none(); }
H(h_mus_playing) { return jv_z(ms_mus_playing(a[0].i)); }
H(h_mus_volume) { ms_mus_set_volume(arg_f(a, 0)); return jv_none(); }
H(h_mus_stop_all) { ms_mus_stop_all(); return jv_none(); }

H(h_pause_all) {
  ms_snd_pause_all(1);
  ms_mus_pause_all(1);
  return jv_none();
}
H(h_resume_all) {
  ms_snd_pause_all(0);
  ms_mus_pause_all(0);
  return jv_none();
}
H(h_stop_everything) {
  ms_snd_stop_all();
  ms_mus_stop_all();
  return jv_none();
}

/* GLMediaPlayer.loadMovie(name): MyVideoView plays /sdcard/gameloft/games/
 * sandstorm/<name> over the paused game on Android: the Gameloft logo, the
 * cutscenes. Played by the frame loop before the next frame (ms_video.c).
 * A request for the movie played last, while the requests keep coming (less
 * than 5 s apart), is the same request and is not played again. */
static char g_movie_last[256];
static u64 g_movie_tick;

/* the frame loop, after a movie was shown: its requests count from here */
void ms_java_movie_shown(void) { g_movie_tick = armGetSystemTick(); }

H(h_movie) {
  char *last = g_movie_last;
  const char *name = a[0].l ? jni_utf(a[0].l) : NULL;
  const u64 now = armGetSystemTick();
  const int again = name && !strcmp(name, last) && armTicksToNs(now - g_movie_tick) < 5000000000ull;
  g_movie_tick = now;
  if (again)
    return jv_none();
  snprintf(last, sizeof g_movie_last, "%s", name ? name : "");
  debugPrintf("[java] loadMovie(%s)%s\n", name ? name : "?", dcr_config()->intro_video ? "" : ": skipped");
  if (name && dcr_config()->intro_video)
    ms_video_request(name);
  return jv_none();
}

/* ------------------------------------------------------------ GLResLoader */
/* getResourceFull(path) / getResourceLength(path) / getResourceBytes(path,
 * offset, length): the Java takes ".//name.ext" as the raw resource "name"
 * (res/raw/name.*), and "./path" as an asset; anything else as a file. */
static uint8_t *res_load(const char *name, size_t *len) {
  if (!name)
    return NULL;
  char entry[256];
  if (!strncmp(name, ".//", 3) || !strchr(name, '/')) {
    const char *base = strrchr(name, '/');
    base = base ? base + 1 : name;
    snprintf(entry, sizeof entry, "res/raw/%s", base);
    for (char *c = entry; *c; c++)
      if (*c >= 'A' && *c <= 'Z')
        *c = (char)(*c - 'A' + 'a');
  } else if (!strncmp(name, "./", 2)) {
    snprintf(entry, sizeof entry, "assets/%s", name + 2);
  } else {
    snprintf(entry, sizeof entry, "%s", name);
  }
  uint8_t *d = ms_apk_read(entry, len);
  if (dcr_config()->log_files || !d)
    debugPrintf("[java] resource %s -> %s: %s\n", name, entry, d ? "found" : "NOT in the APK");
  return d;
}

static JObj *bytes_of(const uint8_t *d, size_t len) {
  JObj *arr = jni_array('B', (jsize)len);
  if (arr && len)
    memcpy(arr->a.data, d, len);
  return arr;
}

H(h_res_full) {
  size_t len = 0;
  uint8_t *d = res_load(a[0].l ? jni_utf(a[0].l) : NULL, &len);
  if (!d)
    return jv_l(NULL);
  JObj *arr = bytes_of(d, len);
  free(d);
  return jv_l(arr);
}

H(h_res_len) {
  size_t len = 0;
  uint8_t *d = res_load(a[0].l ? jni_utf(a[0].l) : NULL, &len);
  free(d);
  return jv_i(d ? (jint)len : 0);
}

H(h_res_bytes) {
  size_t len = 0;
  uint8_t *d = res_load(a[0].l ? jni_utf(a[0].l) : NULL, &len);
  if (!d)
    return jv_l(NULL);
  size_t off = a[1].i > 0 ? (size_t)a[1].i : 0, n = a[2].i > 0 ? (size_t)a[2].i : 0;
  if (off > len)
    off = len;
  if (n > len - off)
    n = len - off;
  JObj *arr = bytes_of(d + off, n);
  free(d);
  return jv_l(arr);
}

/* getSoundRaw(i) / getResourceLengthSoundRaw(i): the installer's res/raw/raw_NNN.ogg */
H(h_sound_raw) {
  char entry[64];
  snprintf(entry, sizeof entry, "res/raw/raw_%03d.ogg", a[0].i);
  size_t len = 0;
  uint8_t *d = ms_apk_read(entry, &len);
  if (!d)
    return jv_l(NULL);
  JObj *arr = bytes_of(d, len);
  free(d);
  return jv_l(arr);
}

H(h_sound_raw_len) {
  char entry[64];
  snprintf(entry, sizeof entry, "res/raw/raw_%03d.ogg", a[0].i);
  size_t len = 0;
  uint8_t *d = ms_apk_read(entry, &len);
  free(d);
  return jv_i(d ? (jint)len : 0);
}

#define GAME MS_CLS_GAME
#define MP MS_CLS_MEDIA
#define RES MS_CLS_RES

const JMethodDef jni_method_defs[] = {
    {GAME, "Exit", "()V", h_exit},
    {GAME, "IsDemo", NULL, jni_h_zero},
    {GAME, "useAtc", NULL, jni_h_zero}, /* the Java says yes on HTC phones only */
    {GAME, "IsDoubleOption", NULL, jni_h_zero},
    {GAME, "GetDoubleOptionText1", "()[B", h_no_bytes},
    {GAME, "GetDoubleOptionText2", "()[B", h_no_bytes},
    {GAME, "GetDoubleOptionText3", "()[B", h_no_bytes},
    {GAME, "getHostName", NULL, h_no_string},
    {GAME, "LaunchBilling", NULL, jni_h_void},
    {GAME, "ReleaseBillingContext", NULL, jni_h_void},
    {GAME, "sendUnlockMessage", NULL, jni_h_void},
    {GAME, "NotifyTrophy", NULL, jni_h_void},
    {GAME, "openBrowser", NULL, jni_h_void},
    {GAME, "OpenGLive", NULL, jni_h_void},
    {GAME, "sendAppToBackground", NULL, jni_h_void}, /* the HOME button does that here */
    {MP, "registerSoundFile", NULL, h_register},
    {MP, "isSoundLoaded", NULL, h_loaded},
    {MP, "isMusicLoaded", NULL, h_loaded},
    {MP, "loadSound", NULL, jni_h_void},
    {MP, "loadMusic", NULL, jni_h_void},
    {MP, "unloadSound", NULL, jni_h_void},
    {MP, "unloadMusic", NULL, jni_h_void},
    {MP, "getSoundReady", NULL, h_snd_ready},
    {MP, "playSound", NULL, h_snd_play},
    {MP, "playSoundAsync", NULL, h_snd_async},
    {MP, "stopSound", NULL, h_snd_stop},
    {MP, "stopVoice", NULL, h_snd_stop},
    {MP, "pauseSound", NULL, h_snd_pause},
    {MP, "resumeSound", NULL, h_snd_resume},
    {MP, "isSoundPlaying", NULL, h_snd_playing},
    {MP, "setVolume", NULL, h_snd_volume},
    {MP, "getVoiceDuration", NULL, h_duration},
    {MP, "stopAllSFX", NULL, h_snd_stop_all},
    {MP, "playMusic", NULL, h_mus_play},
    {MP, "stopMusic", NULL, h_mus_stop},
    {MP, "pauseMusic", NULL, h_mus_pause},
    {MP, "resumeMusic", NULL, h_mus_resume},
    {MP, "isMediaPlaying", NULL, h_mus_playing},
    {MP, "setVolumeMusic", NULL, h_mus_volume},
    {MP, "stopAllMusic", NULL, h_mus_stop_all},
    {MP, "pauseAllSound", NULL, h_pause_all},
    {MP, "resumeAllSound", NULL, h_resume_all},
    {MP, "stopAllSounds", NULL, h_stop_everything},
    {MP, "destroySoundPool", NULL, h_stop_everything},
    {MP, "resetSound", NULL, jni_h_void},
    {MP, "setPitch", NULL, jni_h_void},
    {MP, "initSoundPoolArray", NULL, jni_h_void},
    {MP, "resume", NULL, jni_h_void},
    {MP, "openCamera", NULL, jni_h_void},
    {MP, "loadMovie", NULL, h_movie},
    /* every other GLMediaPlayer call: accepted, 0 */
    {MP, NULL, NULL, jni_h_zero},
    {RES, "getResourceFull", "(Ljava/lang/String;)[B", h_res_full},
    {RES, "getResourceLength", NULL, h_res_len},
    {RES, "getResourceBytes", NULL, h_res_bytes},
    {RES, "getSoundRaw", NULL, h_sound_raw},
    {RES, "getResourceLengthSoundRaw", NULL, h_sound_raw_len},
    {NULL, NULL, NULL, NULL},
};

const JFieldDef jni_field_defs[] = {
    {NULL, NULL, NULL, 0, NULL},
};

const char *const jni_class_supers[][2] = {
    {NULL, NULL},
};

/* The game's own dex has no optional classes the library probes for. */
const char *const jni_missing_classes[] = {
    NULL,
};

void ms_java_init(void) {
  jni_init();
  debugPrintf("[java] JNI up\n");
}
