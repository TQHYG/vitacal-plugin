#include "config.h"
#include "log.h"

#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>

static char g_target_host[PSVCAL_HOST_BUF_SIZE] = PSVCAL_DEFAULT_TARGET_HOST;
static int g_log_enabled = 0;
static char g_cfg_read_buf[512];
static char g_cfg_parsed_buf[PSVCAL_HOST_BUF_SIZE];

static size_t cfg_cstr_len(const char *s) {
  size_t n = 0;
  if (!s) {
    return 0;
  }
  while (s[n] != '\0') {
    n++;
  }
  return n;
}

static void cfg_mem_copy(char *dst, const char *src, size_t len) {
  for (size_t i = 0; i < len; i++) {
    dst[i] = src[i];
  }
}

static char cfg_tolower(char c) {
  if (c >= 'A' && c <= 'Z') {
    return (char)(c + ('a' - 'A'));
  }
  return c;
}

static int cfg_is_space(char c) {
  return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

static int cfg_is_valid_host_char(char c) {
  if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
      (c >= '0' && c <= '9')) {
    return 1;
  }
  return c == '.' || c == '-';
}

static int cfg_starts_with_ci(const char *s, size_t len, const char *prefix) {
  size_t plen = cfg_cstr_len(prefix);
  if (len < plen) {
    return 0;
  }
  for (size_t i = 0; i < plen; i++) {
    if (cfg_tolower(s[i]) != cfg_tolower(prefix[i])) {
      return 0;
    }
  }
  return 1;
}

static int cfg_equals_ci(const char *s, size_t len, const char *lit) {
  size_t llen = cfg_cstr_len(lit);
  if (len != llen) {
    return 0;
  }
  for (size_t i = 0; i < llen; i++) {
    if (cfg_tolower(s[i]) != cfg_tolower(lit[i])) {
      return 0;
    }
  }
  return 1;
}

static int cfg_parse_bool(const char *s, size_t len, int *out_val) {
  while (len > 0 && cfg_is_space(*s)) {
    s++;
    len--;
  }
  while (len > 0 && cfg_is_space(s[len - 1])) {
    len--;
  }
  if (cfg_equals_ci(s, len, "1") || cfg_equals_ci(s, len, "true") ||
      cfg_equals_ci(s, len, "on") || cfg_equals_ci(s, len, "yes")) {
    *out_val = 1;
    return 1;
  }
  if (cfg_equals_ci(s, len, "0") || cfg_equals_ci(s, len, "false") ||
      cfg_equals_ci(s, len, "off") || cfg_equals_ci(s, len, "no")) {
    *out_val = 0;
    return 1;
  }
  return 0;
}

/* Matches "log=0", "log=1", "log = true", etc. */
static int cfg_try_parse_log_kv(const char *p, size_t plen, int *out_val) {
  if (!cfg_starts_with_ci(p, plen, "log")) {
    return 0;
  }
  size_t idx = 3;
  while (idx < plen && cfg_is_space(p[idx])) {
    idx++;
  }
  if (idx >= plen || p[idx] != '=') {
    return 0;
  }
  idx++;
  return cfg_parse_bool(p + idx, plen - idx, out_val);
}

static void cfg_set_default(void) {
  size_t def_len = cfg_cstr_len(PSVCAL_DEFAULT_TARGET_HOST);
  if (def_len >= sizeof(g_target_host)) {
    def_len = sizeof(g_target_host) - 1;
  }
  cfg_mem_copy(g_target_host, PSVCAL_DEFAULT_TARGET_HOST, def_len);
  g_target_host[def_len] = '\0';
  g_log_enabled = 0;
}

int psvcal_parse_config(const char *data, size_t len,
                        char *out_host, size_t out_host_size,
                        int *out_log_enabled) {
  if (out_log_enabled) {
    *out_log_enabled = 0;
  }
  if (!data || !out_host || out_host_size < 2) {
    return 0;
  }

  size_t pos = 0;
  /* Skip optional UTF-8 BOM (EF BB BF). */
  if (len >= 3 &&
      (unsigned char)data[0] == 0xEF &&
      (unsigned char)data[1] == 0xBB &&
      (unsigned char)data[2] == 0xBF) {
    pos = 3;
  }

  int got_host = 0;
  int got_log = 0;

  while (pos < len) {
    size_t line_start = pos;
    while (pos < len && data[pos] != '\n' && data[pos] != '\r') {
      pos++;
    }
    size_t line_end = pos;
    while (pos < len && (data[pos] == '\n' || data[pos] == '\r')) {
      pos++;
    }

    while (line_start < line_end && cfg_is_space(data[line_start])) {
      line_start++;
    }
    while (line_end > line_start && cfg_is_space(data[line_end - 1])) {
      line_end--;
    }

    if (line_start >= line_end) {
      continue;
    }
    if (data[line_start] == '#' || data[line_start] == ';') {
      continue;
    }

    const char *p = data + line_start;
    size_t plen = line_end - line_start;

    int log_val = 0;
    if (cfg_try_parse_log_kv(p, plen, &log_val)) {
      if (out_log_enabled) {
        *out_log_enabled = log_val;
      }
      got_log = 1;
      continue;
    }

    if (!got_host) {
      /* Tolerate accidental http:// or https:// prefix. */
      if (cfg_starts_with_ci(p, plen, "https://")) {
        p += 8;
        plen -= 8;
      } else if (cfg_starts_with_ci(p, plen, "http://")) {
        p += 7;
        plen -= 7;
      }

      /* Stop at any path, query, fragment, or whitespace. */
      size_t host_len = 0;
      while (host_len < plen &&
             p[host_len] != '/' &&
             p[host_len] != '?' &&
             p[host_len] != '#' &&
             !cfg_is_space(p[host_len])) {
        host_len++;
      }

      if (host_len > 0 && host_len + 1 <= out_host_size) {
        int valid = 1;
        for (size_t i = 0; i < host_len; i++) {
          if (!cfg_is_valid_host_char(p[i])) {
            valid = 0;
            break;
          }
        }
        if (valid) {
          cfg_mem_copy(out_host, p, host_len);
          out_host[host_len] = '\0';
          got_host = 1;
        }
      }
      continue;
    }

    /* Optional bare boolean on a subsequent line (e.g. "1" / "0"). */
    if (!got_log && cfg_parse_bool(p, plen, &log_val)) {
      if (out_log_enabled) {
        *out_log_enabled = log_val;
      }
      got_log = 1;
    }
  }

  return got_host;
}

void psvcal_config_init(void) {
  cfg_set_default();

  SceUID fd = sceIoOpen(PSVCAL_CFG_PATH, SCE_O_RDONLY, 0);
  if (fd < 0) {
    sceIoMkdir(PSVCAL_CFG_DIR, 0777);
    SceUID wfd = sceIoOpen(PSVCAL_CFG_PATH,
                           SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC,
                           0777);
    if (wfd >= 0) {
      const char def_content[] = PSVCAL_DEFAULT_TARGET_HOST "\nlog=0\n";
      sceIoWrite(wfd, def_content, sizeof(def_content) - 1);
      sceIoClose(wfd);
    }
    return;
  }

  int bytes = sceIoRead(fd, g_cfg_read_buf, sizeof(g_cfg_read_buf) - 1);
  sceIoClose(fd);

  if (bytes > 0) {
    g_cfg_read_buf[bytes] = '\0';
    int parsed_log = 0;
    int got_host = psvcal_parse_config(g_cfg_read_buf, (size_t)bytes,
                                       g_cfg_parsed_buf, sizeof(g_cfg_parsed_buf),
                                       &parsed_log);
    g_log_enabled = parsed_log;
    if (got_host) {
      size_t plen = cfg_cstr_len(g_cfg_parsed_buf);
      cfg_mem_copy(g_target_host, g_cfg_parsed_buf, plen + 1);
      if (g_log_enabled) {
        psvcal_log_init();
        psvcal_log("[Config] loaded from %s -> host=%s log=%d\n",
                   PSVCAL_CFG_PATH, g_target_host, g_log_enabled);
      }
      return;
    }
  }

  if (g_log_enabled) {
    psvcal_log_init();
    psvcal_log("[Config] %s host empty or invalid, falling back to default %s\n",
               PSVCAL_CFG_PATH, g_target_host);
  }
}

const char *psvcal_get_target_host(void) {
  return g_target_host;
}

int psvcal_is_log_enabled(void) {
  return g_log_enabled;
}
