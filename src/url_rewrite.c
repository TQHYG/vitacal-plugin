#include "url_rewrite.h"
#include "config.h"

static const char *const k_google_hosts[] = {
    "accounts.google.com",
    "www.googleapis.com",
    "oauth2.googleapis.com",
    "openidconnect.googleapis.com",
    "apidata.googleusercontent.com",
    "googleapis.com",
};

static char ascii_tolower(char c) {
  if (c >= 'A' && c <= 'Z') {
    return (char)(c + ('a' - 'A'));
  }
  return c;
}

static size_t cstr_len(const char *s) {
  size_t n = 0;
  if (!s) {
    return 0;
  }
  while (s[n] != '\0') {
    n++;
  }
  return n;
}

static void mem_copy(char *dst, const char *src, size_t len) {
  for (size_t i = 0; i < len; i++) {
    dst[i] = src[i];
  }
}

static int host_equals_ci(const char *host, size_t host_len, const char *target) {
  size_t target_len = cstr_len(target);
  if (host_len != target_len) {
    return 0;
  }
  for (size_t i = 0; i < host_len; i++) {
    if (ascii_tolower(host[i]) != ascii_tolower(target[i])) {
      return 0;
    }
  }
  return 1;
}

static int is_intercepted_host(const char *host, size_t host_len) {
  const size_t count = sizeof(k_google_hosts) / sizeof(k_google_hosts[0]);
  for (size_t i = 0; i < count; i++) {
    if (host_equals_ci(host, host_len, k_google_hosts[i])) {
      return 1;
    }
  }
  return 0;
}

int psvcal_rewrite_host(const char *host, char *out, size_t out_size) {
  if (!host || !out || out_size == 0) {
    return 0;
  }

  size_t host_len = cstr_len(host);
  if (!is_intercepted_host(host, host_len)) {
    return 0;
  }

  const char *target_host = psvcal_get_target_host();
  size_t target_len = cstr_len(target_host);
  if (target_len == 0 || target_len + 1 > out_size) {
    return 0;
  }

  mem_copy(out, target_host, target_len);
  out[target_len] = '\0';
  return 1;
}

int psvcal_rewrite_url(const char *input, size_t input_len,
                       char *out, size_t out_size, size_t *out_len) {
  if (!input || !out || out_size == 0) {
    return 0;
  }

  size_t len = (input_len > 0) ? input_len : cstr_len(input);
  if (len < 4) {
    return 0;
  }

  /* Find the first "://" before any query ('?') or fragment ('#'). */
  size_t scheme_end = len;
  for (size_t i = 0; i + 2 < len; i++) {
    if (input[i] == '?' || input[i] == '#') {
      break;
    }
    if (input[i] == ':' && input[i + 1] == '/' && input[i + 2] == '/') {
      scheme_end = i + 3;
      break;
    }
  }

  if (scheme_end >= len) {
    return 0;
  }

  /* Determine host bounds right after "://" (handle optional userinfo@). */
  size_t authority_end = scheme_end;
  while (authority_end < len &&
         input[authority_end] != '/' &&
         input[authority_end] != '?' &&
         input[authority_end] != '#') {
    authority_end++;
  }

  size_t host_start = scheme_end;
  for (size_t i = scheme_end; i < authority_end; i++) {
    if (input[i] == '@') {
      host_start = i + 1;
    }
  }

  size_t host_end = host_start;
  while (host_end < authority_end && input[host_end] != ':') {
    host_end++;
  }

  size_t host_len = host_end - host_start;
  if (host_len == 0 || !is_intercepted_host(input + host_start, host_len)) {
    return 0;
  }

  const char *target_host = psvcal_get_target_host();
  size_t target_len = cstr_len(target_host);
  if (target_len == 0) {
    return 0;
  }

  size_t suffix_len = len - host_end;
  size_t total_len = host_start + target_len + suffix_len;

  if (total_len + 1 > out_size) {
    return 0;
  }

  mem_copy(out, input, host_start);
  mem_copy(out + host_start, target_host, target_len);
  mem_copy(out + host_start + target_len, input + host_end, suffix_len);
  out[total_len] = '\0';

  if (out_len) {
    *out_len = total_len;
  }
  return 1;
}
