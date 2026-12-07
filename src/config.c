#include "config.h"
#include "log.h"

#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>

static char g_target_host[PSVCAL_HOST_BUF_SIZE] = PSVCAL_DEFAULT_TARGET_HOST;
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
  return c == '.' || c == '-' || c == ':';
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

static void cfg_set_default(void) {
  size_t def_len = cfg_cstr_len(PSVCAL_DEFAULT_TARGET_HOST);
  if (def_len >= sizeof(g_target_host)) {
    def_len = sizeof(g_target_host) - 1;
  }
  cfg_mem_copy(g_target_host, PSVCAL_DEFAULT_TARGET_HOST, def_len);
  g_target_host[def_len] = '\0';
}

int psvcal_parse_host_config(const char *data, size_t len,
                             char *out, size_t out_size) {
  if (!data || !out || out_size < 2) {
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

    if (host_len == 0 || host_len + 1 > out_size) {
      return 0;
    }

    for (size_t i = 0; i < host_len; i++) {
      if (!cfg_is_valid_host_char(p[i])) {
        return 0;
      }
    }

    cfg_mem_copy(out, p, host_len);
    out[host_len] = '\0';
    return 1;
  }

  return 0;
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
      const char def_content[] = PSVCAL_DEFAULT_TARGET_HOST "\n";
      sceIoWrite(wfd, def_content, sizeof(def_content) - 1);
      sceIoClose(wfd);
      psvcal_log("[Config] created default config %s -> %s\n",
                 PSVCAL_CFG_PATH, g_target_host);
    } else {
      psvcal_log("[Config] failed to create %s (0x%08X), using default %s\n",
                 PSVCAL_CFG_PATH, (unsigned int)wfd, g_target_host);
    }
    return;
  }

  int bytes = sceIoRead(fd, g_cfg_read_buf, sizeof(g_cfg_read_buf) - 1);
  sceIoClose(fd);

  if (bytes > 0) {
    g_cfg_read_buf[bytes] = '\0';
    if (psvcal_parse_host_config(g_cfg_read_buf, (size_t)bytes,
                                 g_cfg_parsed_buf, sizeof(g_cfg_parsed_buf))) {
      size_t plen = cfg_cstr_len(g_cfg_parsed_buf);
      cfg_mem_copy(g_target_host, g_cfg_parsed_buf, plen + 1);
      psvcal_log("[Config] loaded target host from %s -> %s\n",
                 PSVCAL_CFG_PATH, g_target_host);
      return;
    }
  }

  psvcal_log("[Config] %s empty or invalid, falling back to default %s\n",
             PSVCAL_CFG_PATH, g_target_host);
}

const char *psvcal_get_target_host(void) {
  return g_target_host;
}
