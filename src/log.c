#include "log.h"

#if PSVCAL_ENABLE_LOG

#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/clib.h>
#include <stdarg.h>

void psvcal_log_init(void) {
  sceIoMkdir("ux0:data", 0777);
  sceIoMkdir(PSVCAL_LOG_DIR, 0777);
}

void psvcal_log(const char *fmt, ...) {
  char buf[1024];
  va_list args;

  va_start(args, fmt);
  sceClibVsnprintf(buf, sizeof(buf), fmt, args);
  va_end(args);

  buf[sizeof(buf) - 1] = '\0';

  SceUID fd = sceIoOpen(PSVCAL_LOG_PATH,
                        SCE_O_WRONLY | SCE_O_CREAT | SCE_O_APPEND,
                        0777);
  if (fd >= 0) {
    SceSize len = sceClibStrnlen(buf, sizeof(buf));
    if (len > 0) {
      sceIoWrite(fd, buf, len);
    }
    sceIoClose(fd);
  }
}

#endif /* PSVCAL_ENABLE_LOG */
