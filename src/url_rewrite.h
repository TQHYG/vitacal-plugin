#ifndef PSVCAL_URL_REWRITE_H
#define PSVCAL_URL_REWRITE_H

#include <stddef.h>

/**
 * Rewrites a bare hostname if it matches one of the intercepted Google hosts.
 *
 * @param host      Input null-terminated hostname (e.g. "www.googleapis.com").
 * @param out       Destination buffer for rewritten hostname.
 * @param out_size  Size of destination buffer in bytes.
 * @return          1 if rewritten into out, 0 if unchanged or buffer too small.
 */
int psvcal_rewrite_host(const char *host, char *out, size_t out_size);

/**
 * Rewrites the authority host of a URL or prefixed URI (e.g. "https://..."
 * or "webmodal:https://...") if its host matches one of the intercepted
 * Google hosts. Scheme, prefix, port, path, query, and fragment are preserved.
 *
 * @param input     Input string (may not be null-terminated if input_len > 0).
 * @param input_len Explicit byte length of input, or 0 to treat input as C-string.
 * @param out       Destination buffer for rewritten null-terminated URL.
 * @param out_size  Size of destination buffer in bytes.
 * @param out_len   Optional pointer receiving length of rewritten string.
 * @return          1 if rewritten into out, 0 if unchanged or buffer too small.
 */
int psvcal_rewrite_url(const char *input, size_t input_len,
                       char *out, size_t out_size, size_t *out_len);

#endif /* PSVCAL_URL_REWRITE_H */
