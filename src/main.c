#include <psp2/apputil.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/modulemgr.h>
#include <psp2/net/http.h>
#include <psp2/sysmodule.h>
#include <stdint.h>
#include <taihen.h>

#include "config.h"
#include "log.h"
#include "url_rewrite.h"

/* GCC may emit implicit calls to memset/memcpy even under -fno-builtin. */
void *memset(void *dst, int value, size_t size) {
  return sceClibMemset(dst, value, size);
}

void *memcpy(void *dst, const void *src, size_t size) {
  return sceClibMemcpy(dst, src, size);
}

/* Verified FW 3.65 SceCalendar (NPXS10091) / SceCalendarBg (NPXS10092) NIDs */
#define NID_LIB_SCE_APPUTIL_WEBBROWSER_CB          0xED5B824D
#define NID_SCE_APPUTIL_LAUNCH_WEB_BROWSER_CB      0x3ED8F841

#define NID_LIB_SCE_APPUTIL                        0x48E01D74
#define NID_SCE_APPUTIL_LAUNCH_WEB_BROWSER         0xF19D0423

#define NID_LIB_SCE_PAF_MISC                       0x3D643CE8
#define NID_SCE_PAF_HTTPFILE_OPENARG_PARSE_URL     0xDE80BFD9

#define NID_LIB_SCE_SYSMODULE                      0x03FCF19D
#define NID_SCE_SYSMODULE_LOAD_MODULE              0x79A0160A
#define NID_SCE_SYSMODULE_UNLOAD_MODULE            0x31D87805
#define NID_SCE_SYSMODULE_LOAD_INTERNAL_WITH_ARG   0xC3C26339
#define NID_SCE_SYSMODULE_UNLOAD_INTERNAL_WITH_ARG 0xA2F40C4C

#define NID_LIB_SCE_HTTP                           0xE8F15CDE
#define NID_SCE_HTTP_CREATE_CONNECTION             0xAEB3307E
#define NID_SCE_HTTP_CREATE_REQUEST_WITH_URL       0xBD5DA1D0

/* Parameter struct for SceAppUtilWebBrowserCBLimited_3ED8F841 (0x18 bytes). */
typedef struct SceAppUtilWebBrowserCBLimitedParam {
  const char *wbstr;
  uint32_t wbstrLength;
  const char *cbstr;
  uint32_t cbstrLength;
  uint32_t launchMode;
  const char *userAgent;
} SceAppUtilWebBrowserCBLimitedParam;

enum {
  HOOK_APPUTIL_WEB_BROWSER_CB = 0,
  HOOK_APPUTIL_WEB_BROWSER,
  HOOK_SYSMOD_LOAD,
  HOOK_SYSMOD_UNLOAD,
  HOOK_SYSMOD_LOAD_INTERNAL_ARG,
  HOOK_SYSMOD_UNLOAD_INTERNAL_ARG,
  HOOK_PAF_HTTPFILE_PARSE_URL,
  HOOK_HTTP_CREATE_CONN,
  HOOK_HTTP_CREATE_REQ_URL,
  HOOK_COUNT
};

static SceUID g_hooks[HOOK_COUNT];
static tai_hook_ref_t g_refs[HOOK_COUNT];

/* Static BSS pools keep stack usage tiny (< 128 bytes) on system app threads. */
static char g_url_pool[4][PSVCAL_URL_BUF_SIZE];
static unsigned int g_url_pool_idx = 0;

static char g_host_pool[4][PSVCAL_HOST_BUF_SIZE];
static unsigned int g_host_pool_idx = 0;

static char *alloc_url_buf(void) {
  return g_url_pool[__sync_fetch_and_add(&g_url_pool_idx, 1) & 3u];
}

static char *alloc_host_buf(void) {
  return g_host_pool[__sync_fetch_and_add(&g_host_pool_idx, 1) & 3u];
}

static int str_equals(const char *a, const char *b) {
  if (!a || !b) {
    return 0;
  }
  while (*a != '\0' && *b != '\0') {
    if (*a != *b) {
      return 0;
    }
    a++;
    b++;
  }
  return *a == '\0' && *b == '\0';
}

/* Split optional ":port" suffix from a rewritten host string. */
static int split_host_port(char *host, unsigned short *out_port) {
  if (!host || !out_port) {
    return 0;
  }
  for (size_t i = 0; host[i] != '\0'; i++) {
    if (host[i] == ':') {
      unsigned int val = 0;
      size_t j = i + 1;
      if (host[j] == '\0') {
        return 0;
      }
      while (host[j] != '\0') {
        if (host[j] < '0' || host[j] > '9') {
          return 0;
        }
        val = val * 10u + (unsigned int)(host[j] - '0');
        if (val > 65535u) {
          return 0;
        }
        j++;
      }
      if (val == 0) {
        return 0;
      }
      host[i] = '\0';
      *out_port = (unsigned short)val;
      return 1;
    }
  }
  return 0;
}

static void install_import_hook(int slot, const char *name,
                                uint32_t lib_nid, uint32_t func_nid,
                                const void *hook_func) {
  if (g_hooks[slot] >= 0) {
    return;
  }
  SceUID uid = taiHookFunctionImport(&g_refs[slot],
                                     TAI_MAIN_MODULE,
                                     lib_nid,
                                     func_nid,
                                     hook_func);
  if (uid >= 0) {
    g_hooks[slot] = uid;
    psvcal_log("[Hook] ok %-30s (lib=0x%08X fn=0x%08X) -> 0x%08X\n",
               name, (unsigned int)lib_nid, (unsigned int)func_nid,
               (unsigned int)uid);
  } else {
    psvcal_log("[Hook] -- %-30s (lib=0x%08X fn=0x%08X) -> 0x%08X\n",
               name, (unsigned int)lib_nid, (unsigned int)func_nid,
               (unsigned int)uid);
  }
}

static void release_hook(int slot) {
  if (g_hooks[slot] >= 0) {
    taiHookRelease(g_hooks[slot], g_refs[slot]);
    g_hooks[slot] = -1;
  }
}

/* -------------------------------------------------------------------------- */
/* Browser launch hooks (always-loaded strong imports in SceCalendar)         */
/* -------------------------------------------------------------------------- */

static int sceAppUtilLaunchWebBrowserCB_patched(
    const SceAppUtilWebBrowserCBLimitedParam *param) {
  if (param && param->wbstr) {
    char *rewritten = alloc_url_buf();
    size_t new_len = 0;

    psvcal_log("[WebBrowserCB] mode=%u len=%u url=%.*s\n",
               (unsigned int)param->launchMode,
               (unsigned int)param->wbstrLength,
               (int)(param->wbstrLength > 0 && param->wbstrLength < 512
                         ? param->wbstrLength
                         : 512),
               param->wbstr);
    if (param->cbstr && param->cbstrLength > 0) {
      psvcal_log("[WebBrowserCB] cb=%.*s\n",
                 (int)(param->cbstrLength < 256 ? param->cbstrLength : 256),
                 param->cbstr);
    }

    if (psvcal_rewrite_url(param->wbstr, param->wbstrLength,
                           rewritten, PSVCAL_URL_BUF_SIZE, &new_len)) {
      SceAppUtilWebBrowserCBLimitedParam patched = *param;
      patched.wbstr = rewritten;
      patched.wbstrLength = (uint32_t)new_len;
      psvcal_log("[WebBrowserCB] -> %s\n", rewritten);
      return TAI_CONTINUE(int, g_refs[HOOK_APPUTIL_WEB_BROWSER_CB], &patched);
    }
  }

  return TAI_CONTINUE(int, g_refs[HOOK_APPUTIL_WEB_BROWSER_CB], param);
}

static int sceAppUtilLaunchWebBrowser_patched(SceAppUtilWebBrowserParam *param) {
  if (param && param->str) {
    char *rewritten = alloc_url_buf();
    size_t new_len = 0;

    psvcal_log("[WebBrowser] orig(len=%u): %.*s\n",
               (unsigned int)param->strlen,
               (int)(param->strlen > 0 && param->strlen < 512
                         ? param->strlen
                         : 512),
               param->str);

    if (psvcal_rewrite_url(param->str, param->strlen,
                           rewritten, PSVCAL_URL_BUF_SIZE, &new_len)) {
      SceAppUtilWebBrowserParam patched = *param;
      patched.str = rewritten;
      patched.strlen = (SceSize)new_len;
      psvcal_log("[WebBrowser] -> %s\n", rewritten);
      return TAI_CONTINUE(int, g_refs[HOOK_APPUTIL_WEB_BROWSER], &patched);
    }
  }

  return TAI_CONTINUE(int, g_refs[HOOK_APPUTIL_WEB_BROWSER], param);
}

/* -------------------------------------------------------------------------- */
/* ScePafMisc hook (installed ONLY after SCE_SYSMODULE_INTERNAL_PAF loads)    */
/* Both SceCalendar and SceCalendarBg load ScePaf dynamically at startup via  */
/* sceSysmoduleLoadModuleInternalWithArg(0x80000008, ...), then route Google  */
/* OAuth/UserInfo/CalDAV requests through paf::HttpFile::OpenArg::ParseUrl.   */
/* -------------------------------------------------------------------------- */

static int32_t pafHttpFileOpenArgParseUrl_patched(void *self, const char *url) {
  if (url) {
    char *rewritten = alloc_url_buf();
    psvcal_log("[PafParseUrl] orig=%s\n", url);

    if (psvcal_rewrite_url(url, 0, rewritten, PSVCAL_URL_BUF_SIZE, NULL)) {
      psvcal_log("[PafParseUrl] -> %s\n", rewritten);
      return TAI_CONTINUE(int32_t, g_refs[HOOK_PAF_HTTPFILE_PARSE_URL],
                          self, rewritten);
    }
  }

  return TAI_CONTINUE(int32_t, g_refs[HOOK_PAF_HTTPFILE_PARSE_URL], self, url);
}

static void install_paf_hooks(void) {
  install_import_hook(HOOK_PAF_HTTPFILE_PARSE_URL, "pafHttpFileOpenArgParseUrl",
                      NID_LIB_SCE_PAF_MISC,
                      NID_SCE_PAF_HTTPFILE_OPENARG_PARSE_URL,
                      pafHttpFileOpenArgParseUrl_patched);
}

static void release_paf_hooks(void) {
  release_hook(HOOK_PAF_HTTPFILE_PARSE_URL);
}

/* -------------------------------------------------------------------------- */
/* SceHttp weak-import hooks (installed ONLY after HTTP/HTTPS sysmod loads)   */
/* -------------------------------------------------------------------------- */

static int sceHttpCreateConnection_patched(int tmplId,
                                           const char *serverName,
                                           const char *scheme,
                                           unsigned short port,
                                           int enableKeepalive) {
  if (serverName) {
    char *rewritten = alloc_host_buf();
    psvcal_log("[HttpConn] scheme=%s host=%s port=%u\n",
               scheme ? scheme : "(null)", serverName, (unsigned int)port);

    if (psvcal_rewrite_host(serverName, rewritten, PSVCAL_HOST_BUF_SIZE)) {
      const char *new_scheme = "https";
      unsigned short new_port = 443;

      if (split_host_port(rewritten, &new_port)) {
        if (scheme && scheme[0] != '\0') {
          new_scheme = scheme;
        }
      }

      psvcal_log("[HttpConn] -> %s://%s:%u\n",
                 new_scheme, rewritten, (unsigned int)new_port);
      return TAI_CONTINUE(int, g_refs[HOOK_HTTP_CREATE_CONN],
                          tmplId, rewritten, new_scheme, new_port,
                          enableKeepalive);
    }
  }

  return TAI_CONTINUE(int, g_refs[HOOK_HTTP_CREATE_CONN],
                      tmplId, serverName, scheme, port, enableKeepalive);
}

static int sceHttpCreateRequestWithURL_patched(int connId,
                                               int method,
                                               const char *url,
                                               unsigned long long int contentLength) {
  if (url) {
    char *rewritten = alloc_url_buf();
    psvcal_log("[HttpReqURL] method=%d orig=%s\n", method, url);

    if (psvcal_rewrite_url(url, 0, rewritten, PSVCAL_URL_BUF_SIZE, NULL)) {
      psvcal_log("[HttpReqURL] -> %s\n", rewritten);
      return TAI_CONTINUE(int, g_refs[HOOK_HTTP_CREATE_REQ_URL],
                          connId, method, rewritten, contentLength);
    }
  }

  return TAI_CONTINUE(int, g_refs[HOOK_HTTP_CREATE_REQ_URL],
                      connId, method, url, contentLength);
}

static void install_http_hooks(void) {
  install_import_hook(HOOK_HTTP_CREATE_CONN, "sceHttpCreateConnection",
                      NID_LIB_SCE_HTTP,
                      NID_SCE_HTTP_CREATE_CONNECTION,
                      sceHttpCreateConnection_patched);

  install_import_hook(HOOK_HTTP_CREATE_REQ_URL, "sceHttpCreateRequestWithURL",
                      NID_LIB_SCE_HTTP,
                      NID_SCE_HTTP_CREATE_REQUEST_WITH_URL,
                      sceHttpCreateRequestWithURL_patched);
}

static void release_http_hooks(void) {
  release_hook(HOOK_HTTP_CREATE_REQ_URL);
  release_hook(HOOK_HTTP_CREATE_CONN);
}

/* -------------------------------------------------------------------------- */
/* SceSysmodule hooks (strictly filtered to HTTP/HTTPS and INTERNAL_PAF only) */
/* -------------------------------------------------------------------------- */

static int is_http_sysmodule(SceSysmoduleModuleId id) {
  return id == SCE_SYSMODULE_HTTP || id == SCE_SYSMODULE_HTTPS;
}

static int is_http_sysmodule_loaded(void) {
  return sceSysmoduleIsLoaded(SCE_SYSMODULE_HTTP) == SCE_SYSMODULE_LOADED ||
         sceSysmoduleIsLoaded(SCE_SYSMODULE_HTTPS) == SCE_SYSMODULE_LOADED;
}

static int is_paf_sysmodule_loaded(void) {
  return sceSysmoduleIsLoadedInternal(SCE_SYSMODULE_INTERNAL_PAF) ==
         SCE_SYSMODULE_LOADED;
}

static int sceSysmoduleLoadModule_patched(SceSysmoduleModuleId id) {
  int ret = TAI_CONTINUE(int, g_refs[HOOK_SYSMOD_LOAD], id);
  if (is_http_sysmodule(id) && ret >= 0) {
    psvcal_log("[Sysmod] loaded 0x%04X -> installing SceHttp hooks\n",
               (unsigned int)id);
    install_http_hooks();
  }
  return ret;
}

static int sceSysmoduleUnloadModule_patched(SceSysmoduleModuleId id) {
  if (is_http_sysmodule(id)) {
    psvcal_log("[Sysmod] unloading 0x%04X -> releasing SceHttp hooks\n",
               (unsigned int)id);
    release_http_hooks();
    int ret = TAI_CONTINUE(int, g_refs[HOOK_SYSMOD_UNLOAD], id);
    if (is_http_sysmodule_loaded()) {
      psvcal_log("[Sysmod] HTTP/HTTPS still loaded (refcnt>0) -> reinstalling hooks\n");
      install_http_hooks();
    }
    return ret;
  }

  return TAI_CONTINUE(int, g_refs[HOOK_SYSMOD_UNLOAD], id);
}

static int sceSysmoduleLoadModuleInternalWithArg_patched(
    SceSysmoduleInternalModuleId id, SceSize args, void *argp,
    const SceSysmoduleOpt *option) {
  int ret = TAI_CONTINUE(int, g_refs[HOOK_SYSMOD_LOAD_INTERNAL_ARG],
                         id, args, argp, option);
  if (id == SCE_SYSMODULE_INTERNAL_PAF && ret >= 0) {
    psvcal_log("[Sysmod] loaded PAF (0x%08X) -> installing ScePafMisc hook\n",
               (unsigned int)id);
    install_paf_hooks();
  }
  return ret;
}

static int sceSysmoduleUnloadModuleInternalWithArg_patched(
    SceSysmoduleInternalModuleId id, SceSize args, void *argp,
    const SceSysmoduleOpt *option) {
  if (id == SCE_SYSMODULE_INTERNAL_PAF) {
    psvcal_log("[Sysmod] unloading PAF (0x%08X) -> releasing ScePafMisc hook\n",
               (unsigned int)id);
    release_paf_hooks();
    int ret = TAI_CONTINUE(int, g_refs[HOOK_SYSMOD_UNLOAD_INTERNAL_ARG],
                           id, args, argp, option);
    if (is_paf_sysmodule_loaded()) {
      psvcal_log("[Sysmod] PAF still loaded (refcnt>0) -> reinstalling hook\n");
      install_paf_hooks();
    }
    return ret;
  }

  return TAI_CONTINUE(int, g_refs[HOOK_SYSMOD_UNLOAD_INTERNAL_ARG],
                      id, args, argp, option);
}

/* -------------------------------------------------------------------------- */
/* Module lifecycle                                                           */
/* -------------------------------------------------------------------------- */

void _start() __attribute__((weak, alias("module_start")));

int module_start(SceSize argc, const void *args) {
  (void)argc;
  (void)args;

  for (int i = 0; i < HOOK_COUNT; i++) {
    g_hooks[i] = -1;
  }

  /* Strictly guard against accidentally running inside SceShell or other apps. */
  tai_module_info_t info;
  info.size = sizeof(info);
  if (taiGetModuleInfo(TAI_MAIN_MODULE, &info) < 0) {
    return SCE_KERNEL_START_NO_RESIDENT;
  }

  if (!str_equals(info.name, "SceCalendar") &&
      !str_equals(info.name, "SceCalendarBg")) {
    return SCE_KERNEL_START_NO_RESIDENT;
  }

  psvcal_log_init();
  psvcal_config_init();
  psvcal_log("=== psvcal.suprx loaded in %s (nid=0x%08X target=%s cfg=%s) ===\n",
             info.name, (unsigned int)info.module_nid,
             psvcal_get_target_host(), PSVCAL_CFG_PATH);

  /* Hook always-loaded browser launchers. */
  install_import_hook(HOOK_APPUTIL_WEB_BROWSER_CB, "sceAppUtilLaunchWebBrowserCB",
                      NID_LIB_SCE_APPUTIL_WEBBROWSER_CB,
                      NID_SCE_APPUTIL_LAUNCH_WEB_BROWSER_CB,
                      sceAppUtilLaunchWebBrowserCB_patched);

  install_import_hook(HOOK_APPUTIL_WEB_BROWSER, "sceAppUtilLaunchWebBrowser",
                      NID_LIB_SCE_APPUTIL,
                      NID_SCE_APPUTIL_LAUNCH_WEB_BROWSER,
                      sceAppUtilLaunchWebBrowser_patched);

  /* Hook SceSysmodule to attach/detach dynamically loaded SceHttp and ScePaf. */
  install_import_hook(HOOK_SYSMOD_LOAD, "sceSysmoduleLoadModule",
                      NID_LIB_SCE_SYSMODULE,
                      NID_SCE_SYSMODULE_LOAD_MODULE,
                      sceSysmoduleLoadModule_patched);

  install_import_hook(HOOK_SYSMOD_UNLOAD, "sceSysmoduleUnloadModule",
                      NID_LIB_SCE_SYSMODULE,
                      NID_SCE_SYSMODULE_UNLOAD_MODULE,
                      sceSysmoduleUnloadModule_patched);

  install_import_hook(HOOK_SYSMOD_LOAD_INTERNAL_ARG,
                      "sceSysmoduleLoadInternalArg",
                      NID_LIB_SCE_SYSMODULE,
                      NID_SCE_SYSMODULE_LOAD_INTERNAL_WITH_ARG,
                      sceSysmoduleLoadModuleInternalWithArg_patched);

  install_import_hook(HOOK_SYSMOD_UNLOAD_INTERNAL_ARG,
                      "sceSysmoduleUnloadInternalArg",
                      NID_LIB_SCE_SYSMODULE,
                      NID_SCE_SYSMODULE_UNLOAD_INTERNAL_WITH_ARG,
                      sceSysmoduleUnloadModuleInternalWithArg_patched);

  /* Never patch unresolved stubs in module_start: defer until loaded. */
  if (is_paf_sysmodule_loaded()) {
    psvcal_log("[Init] PAF already loaded -> installing ScePafMisc hook\n");
    install_paf_hooks();
  } else {
    psvcal_log("[Init] PAF not loaded yet -> deferring ScePafMisc hook\n");
  }

  if (is_http_sysmodule_loaded()) {
    psvcal_log("[Init] HTTP/HTTPS already loaded -> installing SceHttp hooks\n");
    install_http_hooks();
  } else {
    psvcal_log("[Init] HTTP/HTTPS not loaded yet -> deferring SceHttp hooks\n");
  }

  return SCE_KERNEL_START_SUCCESS;
}

int module_stop(SceSize argc, const void *args) {
  (void)argc;
  (void)args;

  for (int i = HOOK_COUNT - 1; i >= 0; i--) {
    release_hook(i);
  }

  psvcal_log("=== psvcal.suprx unloaded ===\n");
  return SCE_KERNEL_STOP_SUCCESS;
}
