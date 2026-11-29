/* ms_shims.c -- the bionic symbol libsandstorm.so imports that the runtime
 * has no shim for. MIT.
 *
 *   __dso_handle  the module's handle for __cxa_atexit (only its address is
 *                 used: the destructors registered with it never run here)
 */
void *b___dso_handle = &b___dso_handle;
