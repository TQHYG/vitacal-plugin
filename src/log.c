#include "log.h"

#if PSVCAL_ENABLE_LOG

#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/clib.h>
#include <stdarg.h>

static char g_log_pool[2][1024];
static unsigned int g_log_idx = 0;

void psvcal_log_init(void) {
  if (!psvcal_is_log_enabled()) {
    return;
  }
  sceIoMkdir(PSVCAL_LOG_DIR, 0777);
}

void psvcal_log(const char *fmt, ...) {
  if (!psvcal_is_log_enabled()) {
    return;
  }

  unsigned int slot = __sync_fetch_and_add(&g_log_idx, 1) & 1u;
  char *buf = g_log_pool[slot];
  va_list args;

  va_start(args, fmt);
  sceClibVsnprintf(buf, sizeof(g_log_pool[0]), fmt, args);
  va_end(args);

  buf[sizeof(g_log_pool[0]) - 1] = '\0';

  SceUID fd = sceIoOpen(PSVCAL_LOG_PATH,
                        SCE_O_WRONLY | SCE_O_CREAT | SCE_O_APPEND,
                        0777);
  if (fd >= 0) {
    SceSize len = sceClibStrnlen(buf, sizeof(g_log_pool[0]));
    if (len > 0) {
      sceIoWrite(fd, buf, len);
    }
    sceIoClose(fd);
  }
}

#endif /* PSVCAL_ENABLE_LOG */
