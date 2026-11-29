/* ms_res.c -- files out of zip archives: the APK's raw resources (what
 * GLResLoader reads on Android) and the movies inside the game's .pak files.
 *
 * The game's data_*.pak are plain zip archives (data/... inside). The engine
 * reads them itself; only the movies need to be real files, as on Android,
 * where MyVideoView plays /sdcard/gameloft/games/sandstorm/<name>. The
 * cutscenes are inside data_common.pak, so a movie that is not a file is
 * taken out of the .pak that holds it, once, into <game folder>/cache/.
 * MIT (miniz: MIT, Rich Geldreich).
 */
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <switch.h>

#include "ms.h"
#include "config.h"
#include "dcr_path.h"
#include "dcr_setup.h" /* miniz */
#include "util.h"

static mz_zip_archive g_apk;
static int g_apk_open; /* 1 open, -1 failed */

uint8_t *ms_apk_read(const char *entry, size_t *len) {
  *len = 0;
  if (!g_apk_open) {
    memset(&g_apk, 0, sizeof g_apk);
    const char *apk = dcr_apk_path();
    g_apk_open = apk && mz_zip_reader_init_file(&g_apk, apk, 0) ? 1 : -1;
    if (g_apk_open < 0)
      debugPrintf("[res] cannot open the APK %s\n", apk ? apk : "(none)");
  }
  if (g_apk_open < 0)
    return NULL;
  int idx = mz_zip_reader_locate_file(&g_apk, entry, NULL, 0);
  if (idx < 0 && !strncmp(entry, "res/raw/", 8) && !strchr(entry + 8, '.')) {
    /* a raw resource by its name alone: res/raw/<name>.<any> */
    const size_t n = strlen(entry);
    for (mz_uint i = 0; i < mz_zip_reader_get_num_files(&g_apk) && idx < 0; i++) {
      char fn[256];
      mz_zip_reader_get_filename(&g_apk, i, fn, sizeof fn);
      if (!strncasecmp(fn, entry, n) && fn[n] == '.')
        idx = (int)i;
    }
  }
  if (idx < 0)
    return NULL;
  size_t n = 0;
  uint8_t *d = mz_zip_reader_extract_to_heap(&g_apk, (mz_uint)idx, &n, 0);
  if (d)
    *len = n;
  return d;
}

/* The name the game gives loadMovie, relative to the game folder: "LOGO.mp4",
 * "data/video/cut_scene_level_01.mp4" (with or without a leading "./"). */
int ms_movie_file(const char *name, char *out, size_t cap) {
  while (name[0] == '.' && name[1] == '/')
    name += 2;
  while (name[0] == '/')
    name++;
  char want[DCR_PATH_MAX], real[DCR_PATH_MAX];
  snprintf(want, sizeof want, "%s/%s", MS_DATA_DIR, name);
  struct stat sb;
  if (stat(dcr_translate_path(want, real, sizeof real), &sb) == 0 && sb.st_size > 0) {
    snprintf(out, cap, "%s", real);
    return 0;
  }
  const char *base = strrchr(name, '/');
  base = base ? base + 1 : name;
  char dst[DCR_PATH_MAX];
  snprintf(dst, sizeof dst, "%s/cache/%s", dcr_game_root(), base);
  if (stat(dst, &sb) == 0 && sb.st_size > 0) {
    snprintf(out, cap, "%s", dst);
    return 0;
  }
  /* in one of the game's .pak archives */
  char dir[DCR_PATH_MAX];
  dcr_translate_path(MS_DATA_DIR, dir, sizeof dir);
  DIR *d = opendir(dir);
  if (!d)
    return -1;
  int rc = -1;
  struct dirent *e;
  while (rc != 0 && (e = readdir(d))) {
    const size_t n = strlen(e->d_name);
    if (n < 5 || strcasecmp(e->d_name + n - 4, ".pak"))
      continue;
    char pak[DCR_PATH_MAX];
    snprintf(pak, sizeof pak, "%s/%s", dir, e->d_name);
    mz_zip_archive z;
    memset(&z, 0, sizeof z);
    if (!mz_zip_reader_init_file(&z, pak, 0))
      continue; /* the gll_*.pak are not zips */
    int idx = -1;
    for (mz_uint i = 0; i < mz_zip_reader_get_num_files(&z) && idx < 0; i++) {
      char fn[256];
      mz_zip_reader_get_filename(&z, i, fn, sizeof fn);
      const char *p = fn;
      while (p[0] == '.' && p[1] == '/')
        p += 2;
      if (!strcasecmp(p, name))
        idx = (int)i;
    }
    if (idx >= 0) {
      char tmp[DCR_PATH_MAX + 8];
      snprintf(tmp, sizeof tmp, "%s.part", dst);
      rt_mkdirs_for(dst);
      debugPrintf("[res] taking %s out of %s into %s\n", name, e->d_name, dst);
      if (mz_zip_reader_extract_to_file(&z, (mz_uint)idx, tmp, 0) && rename(tmp, dst) == 0) {
        snprintf(out, cap, "%s", dst);
        rc = 0;
      } else {
        remove(tmp);
        debugPrintf("[res] could not write %s\n", dst);
      }
    }
    mz_zip_reader_end(&z);
  }
  closedir(d);
  return rc;
}
