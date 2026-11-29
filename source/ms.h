/* ms.h -- the Modern Combat: Sandstorm side of the port: the pieces that
 * stand in for the game's Java (the activity, its GLSurfaceView renderer, the
 * sound player, the resource loader), talking to each other. MIT. */
#ifndef MS_H
#define MS_H
#include <stddef.h>
#include <stdint.h>

#include "jni.h"

/* ------------------------------------------------------------ the library */
/* The natives libsandstorm.so exports: (env, this or class, args...). NULL
 * when the library lacks one. Signatures from the APK's classes.dex; argument
 * meanings from the Java that calls them. ms_loader.c fills this in. */
typedef struct {
  /* SandstormRenderer (instance methods) */
  void (*RendererGetEnv)(void *env, void *self);
  /* nativeInit(m_bEnableKeyboard, 1, view width, view height, language) */
  void (*RendererInit)(void *env, void *self, jint keyboard, jint one, jint w, jint h, jint lang);
  void (*RendererResize)(void *env, void *cls, jint w, jint h); /* static */
  void (*RendererRender)(void *env, void *cls);                 /* static */
  void (*RendererDestroy)(void *env, void *self);
  /* SandstormGLSurfaceView */
  void (*ViewPause)(void *env, void *self);
  void (*ViewResume)(void *env, void *self);
  /* Sandstorm (the activity) */
  void (*GameInit)(void *env, void *cls); /* static, no arguments */
  /* x, y in the view's pixels, the pointer (index on a down / up, id on a move) */
  void (*TouchPressed)(void *env, void *self, jint x, jint y, jint id);
  void (*TouchMoved)(void *env, void *self, jint x, jint y, jint id);
  void (*TouchReleased)(void *env, void *self, jint x, jint y, jint id);
  void (*KeyDown)(void *env, void *cls, jint code); /* static */
  void (*KeyUp)(void *env, void *cls, jint code);   /* static */
  jint (*CanInterrupt)(void *env, void *self);
  void (*Accelerometer)(void *env, void *self, float x, float y, float z);
  void (*GameEnd)(void *env, void *self);
  /* GLMediaPlayer (static) */
  void (*MediaInit)(void *env, void *cls);
  jint (*MediaTotalSounds)(void *env, void *cls);
  jint (*MediaTotalSoundsOfSameInstance)(void *env, void *cls);
  void (*MediaSetStopOnMusic)(void *env, void *cls, jint on);
  /* GLResLoader (static) */
  void (*ResInit)(void *env, void *cls, jint zero);
} MsNatives;

extern MsNatives g_n;

int ms_load_engine(void);        /* load, relocate, resolve, map the module; 0 on success */
void ms_run_constructors(void);
/* an export of libsandstorm.so, or 0 */
uintptr_t ms_engine_sym(const char *name);

/* ---------------------------------------------------------- the Java side */
void ms_java_init(void);
int ms_quit_requested(void);
int ms_language(void); /* the game's number for [game] language */
void ms_java_movie_shown(void); /* a movie just ended: its repeated requests are ignored */

/* ------------------------------------------------------------- the game */
int ms_game_run(void);

/* ------------------------------------------------------------- sound */
/* ms_audio.c: GLMediaPlayer's two players, through audout. The library names
 * each sound once (registerSoundFile(id, path)); "sounds" are SoundPool's
 * (short effects: playSound(id, volume, pitch)), "music" MediaPlayer's (one
 * per id, streamed: playMusic(id, volume, loop)). Both are .ogg files. */
int ms_audio_init(void);
void ms_audio_shutdown(void);
void ms_audio_pause(int paused);          /* HOME: everything holds */
void ms_audio_register(int id, const char *path);
/* sounds */
void ms_snd_play(int id, float volume, float pitch);
void ms_snd_stop(int id);
void ms_snd_pause(int id, int paused);
int ms_snd_playing(int id);
void ms_snd_stop_all(void);
void ms_snd_pause_all(int paused);
void ms_snd_set_volume(float volume);     /* every sound */
/* music */
void ms_mus_play(int id, float volume, int loop);
void ms_mus_stop(int id);
void ms_mus_pause(int id, int paused);
int ms_mus_playing(int id);
void ms_mus_stop_all(void);
void ms_mus_pause_all(int paused);
void ms_mus_set_volume(float volume);     /* every music */
int ms_snd_duration_ms(int id);

/* ------------------------------------------------------------- the movies */
/* ms_video.c: the Gameloft logo and the cutscenes (MP4), played by FFmpeg
 * between the engine's frames */
void ms_video_request(const char *name);
int ms_video_pending(void);
int ms_video_begin(void);  /* 1: playing */
int ms_video_active(void);
void ms_video_skip(void);
void ms_video_draw(void);  /* one frame's picture, before the swap */
void ms_video_end(void);
void ms_video_mix(int16_t *out, int frames, int out_rate, float gain); /* from the mixer */

/* ------------------------------------------------------------- the data */
/* ms_res.c: a file of the APK (res/raw/...) or of the game's .pak archives,
 * whole, in a malloc'ed buffer; NULL if there is none */
uint8_t *ms_apk_read(const char *entry, size_t *len);
/* a movie the game names (".../data/video/x.mp4") as a file on the SD card:
 * itself if it is there, else taken out of the .pak that holds it into
 * <game folder>/cache/; 0 when found */
int ms_movie_file(const char *name, char *out, size_t cap);

/* ------------------------------------------------------------- GL */
void ms_gltrace_report(void);           /* ms_gltrace.c */
uintptr_t ms_gltrace_wrap(const char *name, uintptr_t real);
void ms_gl_set_window(int w, int h);    /* ms_gl.c */
void ms_gl_report(void);

/* ms_saltynx.c: the frame rate for SaltyNX's overlays (Status Monitor) */
void ms_saltynx_init(int width, int height);
void ms_saltynx_second(unsigned fps); /* once a second: the frames of the last second */

#endif /* MS_H */
