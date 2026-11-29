/* config.h -- Modern Combat: Sandstorm's own constants (the runtime's
 * settings are in port_config.h).
 *
 * com.gameloft.android.GAND.GloftMCHP 3.4.2, armeabi: libsandstorm.so is the
 * whole game (Irrlicht + gameswf, OpenGL ES 1, ARMv5TE, soft-float; its only
 * threads are the network's). Its Java is a GLSurfaceView activity; what the
 * library asks of it is small -- the sound (GLMediaPlayer), the APK's raw
 * resources (GLResLoader), the movies and a few activity methods -- and is
 * done here. MIT.
 */
#ifndef MS_CONFIG_H
#define MS_CONFIG_H

#include "rt_settings.h"

#define MS_LIB "libsandstorm.so"
#define MS_PACKAGE PORT_PACKAGE

/* The Java classes whose natives the library exports */
#define MS_PKG "com/gameloft/android/GAND/GloftMCHP/"
#define MS_CLS_GAME     MS_PKG "Sandstorm"
#define MS_CLS_RENDERER MS_PKG "SandstormRenderer"
#define MS_CLS_VIEW     MS_PKG "SandstormGLSurfaceView"
#define MS_CLS_MEDIA    MS_PKG "GLMediaPlayer"
#define MS_CLS_RES      MS_PKG "GLResLoader"

/* The game takes the view's size (SandstormRenderer.nativeInit(kbd, 1, w, h,
 * lang)) and touches in the same pixels (the Java passes MotionEvent's x and y
 * unscaled). The size is [graphics] render_size; these are the largest it can
 * be. */
#define MS_MAX_W 1280
#define MS_MAX_H 720

/* Where the player's files are, as the game names them (dcr_path.c maps it) */
#define MS_DATA_DIR "/sdcard/gameloft/games/sandstorm"

#endif /* MS_CONFIG_H */
