#ifndef PSVCAL_LOG_H
#define PSVCAL_LOG_H

#include "config.h"

#if PSVCAL_ENABLE_LOG
void psvcal_log_init(void);
void psvcal_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
#else
static inline void psvcal_log_init(void) {}
static inline void psvcal_log(const char *fmt, ...) { (void)fmt; }
#endif

#endif /* PSVCAL_LOG_H */
