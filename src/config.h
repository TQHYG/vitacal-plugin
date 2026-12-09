#ifndef PSVCAL_CONFIG_H
#define PSVCAL_CONFIG_H

#include <stddef.h>

#define PSVCAL_CFG_DIR "ur0:data"
#define PSVCAL_CFG_PATH "ur0:data/vitacal.txt"
#define PSVCAL_DEFAULT_TARGET_HOST "vitacal.tqhyg.net"

#define PSVCAL_URL_BUF_SIZE 2048
#define PSVCAL_HOST_BUF_SIZE 256

#ifndef PSVCAL_ENABLE_LOG
#define PSVCAL_ENABLE_LOG 1
#endif

#define PSVCAL_LOG_DIR "ur0:data"
#define PSVCAL_LOG_PATH "ur0:data/vitacal.log"

/**
 * Loads target host and log switch from ur0:data/vitacal.txt.
 * If the file does not exist, creates it with default domain and log=0.
 */
void psvcal_config_init(void);

/**
 * Returns the active null-terminated replacement target host.
 */
const char *psvcal_get_target_host(void);

/**
 * Returns 1 if file logging is enabled in ur0:data/vitacal.txt, 0 otherwise.
 */
int psvcal_is_log_enabled(void);

/**
 * Parses target host and optional log switch from raw config file bytes.
 * Strips optional UTF-8 BOM, blank/comment lines, leading scheme, and path.
 *
 * @return 1 if a valid host was written to out, 0 otherwise.
 */
int psvcal_parse_config(const char *data, size_t len,
                        char *out_host, size_t out_host_size,
                        int *out_log_enabled);

#endif /* PSVCAL_CONFIG_H */
