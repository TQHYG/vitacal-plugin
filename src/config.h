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

#define PSVCAL_LOG_DIR "ux0:data/psvcal"
#define PSVCAL_LOG_PATH "ux0:data/psvcal/plugin.log"

/**
 * Loads target host from ur0:data/vitacal.txt.
 * If the file does not exist, creates it with PSVCAL_DEFAULT_TARGET_HOST.
 */
void psvcal_config_init(void);

/**
 * Returns the active null-terminated replacement target host.
 */
const char *psvcal_get_target_host(void);

/**
 * Parses the first valid hostname from raw config file bytes.
 * Strips optional UTF-8 BOM, blank/comment lines, leading scheme, and path.
 *
 * @return 1 if a valid host was written to out, 0 otherwise.
 */
int psvcal_parse_host_config(const char *data, size_t len,
                             char *out, size_t out_size);

#endif /* PSVCAL_CONFIG_H */
