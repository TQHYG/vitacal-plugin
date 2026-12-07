#include <psp2/appmgr.h>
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

/* Verified VitaSDK / FW 3.65 library & function NIDs (vs0:app/NPXS10091) */
#define NID_LIB_SCE_SYSMODULE                     0x03FCF19D
#define NID_SCE_SYSMODULE_LOAD_MODULE             0x79A0160A
#define NID_SCE_SYSMODULE_UNLOAD_MODULE           0x31D87805
#define NID_SCE_SYSMODULE_LOAD_MODULE_INTERNAL    0x2399BF45
#define NID_SCE_SYSMODULE_LOAD_MODULE_INT_ARG     0xC3C26339

#define NID_LIB_SCE_APPUTIL_WEBBROWSER_CB         0xED5B824D
#define NID_SCE_APPUTIL_LAUNCH_WEB_BROWSER_CB     0x3ED8F841

#define NID_LIB_SCE_APPUTIL                       0x48E01D74
#define NID_SCE_APPUTIL_LAUNCH_WEB_BROWSER        0xF19D0423

#define NID_LIB_SCE_APPMGR_USER                   0xA6605D6F
#define NID_SCE_APPMGR_LAUNCH_APP_BY_URI          0x003C634F

#define NID_LIB_SCE_HTTP                          0xE8F15CDE
#define NID_SCE_HTTP_CREATE_CONNECTION            0xAEB3307E
#define NID_SCE_HTTP_CREATE_CONNECTION_WITH_URL   0xC616C200
#define NID_SCE_HTTP_CREATE_REQUEST_WITH_URL      0xBD5DA1D0
#define NID_SCE_HTTP_CREATE_REQUEST_WITH_URL2     0x1B6B7983

#define TAI_ERR_STUB_NOT_RESOLVED                 0x9001000Au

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
  HOOK_SYSMOD_LOAD = 0,
  HOOK_SYSMOD_UNLOAD,
  HOOK_SYSMOD_LOAD_INT,
  HOOK_SYSMOD_LOAD_INT_ARG,
  HOOK_APPUTIL_WEB_BROWSER_CB,
  HOOK_APPUTIL_WEB_BROWSER,
  HOOK_APPMGR_LAUNCH_URI,
  HOOK_HTTP_CREATE_CONN,
  HOOK_HTTP_CREATE_CONN_URL,
  HOOK_HTTP_CREATE_REQ_URL,
  HOOK_HTTP_CREATE_REQ_URL2,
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

static void try_install_hook(int slot, const char *name,
                             uint32_t lib_nid, uint32_t func_nid,
                             const void *hook_func, int log_unresolved) {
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
  } else if (log_unresolved || (uint32_t)uid != TAI_ERR_STUB_NOT_RESOLVED) {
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
/* Browser / URI launch hooks                                                 */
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

static int sceAppMgrLaunchAppByUri_patched(int flags, const char *uri) {
  if (uri) {
    char *rewritten = alloc_url_buf();
    psvcal_log("[LaunchUri] flags=0x%x orig=%s\n", flags, uri);

    if (psvcal_rewrite_url(uri, 0, rewritten, PSVCAL_URL_BUF_SIZE, NULL)) {
      psvcal_log("[LaunchUri] -> %s\n", rewritten);
      return TAI_CONTINUE(int, g_refs[HOOK_APPMGR_LAUNCH_URI], flags, rewritten);
    }
  }

  return TAI_CONTINUE(int, g_refs[HOOK_APPMGR_LAUNCH_URI], flags, uri);
}

/* -------------------------------------------------------------------------- */
/* SceHttp hooks (installed lazily when SceHttp is loaded via SceSysmodule)   */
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
      psvcal_log("[HttpConn] -> %s\n", rewritten);
      return TAI_CONTINUE(int, g_refs[HOOK_HTTP_CREATE_CONN],
                          tmplId, rewritten, scheme, port, enableKeepalive);
    }
  }

  return TAI_CONTINUE(int, g_refs[HOOK_HTTP_CREATE_CONN],
                      tmplId, serverName, scheme, port, enableKeepalive);
}

static int sceHttpCreateConnectionWithURL_patched(int tmplId,
                                                  const char *url,
                                                  int enableKeepalive) {
  if (url) {
    char *rewritten = alloc_url_buf();
    psvcal_log("[HttpConnURL] orig=%s\n", url);

    if (psvcal_rewrite_url(url, 0, rewritten, PSVCAL_URL_BUF_SIZE, NULL)) {
      psvcal_log("[HttpConnURL] -> %s\n", rewritten);
      return TAI_CONTINUE(int, g_refs[HOOK_HTTP_CREATE_CONN_URL],
                          tmplId, rewritten, enableKeepalive);
    }
  }

  return TAI_CONTINUE(int, g_refs[HOOK_HTTP_CREATE_CONN_URL],
                      tmplId, url, enableKeepalive);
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

static int sceHttpCreateRequestWithURL2_patched(int connId,
                                                const char *method,
                                                const char *url,
                                                unsigned long long int contentLength) {
  if (url) {
    char *rewritten = alloc_url_buf();
    psvcal_log("[HttpReqURL2] method=%s orig=%s\n",
               method ? method : "(null)", url);

    if (psvcal_rewrite_url(url, 0, rewritten, PSVCAL_URL_BUF_SIZE, NULL)) {
      psvcal_log("[HttpReqURL2] -> %s\n", rewritten);
      return TAI_CONTINUE(int, g_refs[HOOK_HTTP_CREATE_REQ_URL2],
                          connId, method, rewritten, contentLength);
    }
  }

  return TAI_CONTINUE(int, g_refs[HOOK_HTTP_CREATE_REQ_URL2],
                      connId, method, url, contentLength);
}

static void install_deferred_hooks(void) {
  try_install_hook(HOOK_APPMGR_LAUNCH_URI, "sceAppMgrLaunchAppByUri",
                   NID_LIB_SCE_APPMGR_USER, NID_SCE_APPMGR_LAUNCH_APP_BY_URI,
                   sceAppMgrLaunchAppByUri_patched, 0);

  try_install_hook(HOOK_HTTP_CREATE_CONN, "sceHttpCreateConnection",
                   NID_LIB_SCE_HTTP, NID_SCE_HTTP_CREATE_CONNECTION,
                   sceHttpCreateConnection_patched, 0);

  try_install_hook(HOOK_HTTP_CREATE_CONN_URL, "sceHttpCreateConnectionWithURL",
                   NID_LIB_SCE_HTTP, NID_SCE_HTTP_CREATE_CONNECTION_WITH_URL,
                   sceHttpCreateConnectionWithURL_patched, 0);

  try_install_hook(HOOK_HTTP_CREATE_REQ_URL, "sceHttpCreateRequestWithURL",
                   NID_LIB_SCE_HTTP, NID_SCE_HTTP_CREATE_REQUEST_WITH_URL,
                   sceHttpCreateRequestWithURL_patched, 0);

  try_install_hook(HOOK_HTTP_CREATE_REQ_URL2, "sceHttpCreateRequestWithURL2",
                   NID_LIB_SCE_HTTP, NID_SCE_HTTP_CREATE_REQUEST_WITH_URL2,
                   sceHttpCreateRequestWithURL2_patched, 0);
}

static void release_http_hooks(void) {
  release_hook(HOOK_HTTP_CREATE_REQ_URL2);
  release_hook(HOOK_HTTP_CREATE_REQ_URL);
  release_hook(HOOK_HTTP_CREATE_CONN_URL);
  release_hook(HOOK_HTTP_CREATE_CONN);
}

/* -------------------------------------------------------------------------- */
/* SceSysmodule hooks                                                         */
/* -------------------------------------------------------------------------- */

static int sceSysmoduleLoadModule_patched(SceSysmoduleModuleId id) {
  int ret = TAI_CONTINUE(int, g_refs[HOOK_SYSMOD_LOAD], id);
  if (ret >= 0) {
    install_deferred_hooks();
  }
  return ret;
}

static int sceSysmoduleUnloadModule_patched(SceSysmoduleModuleId id) {
  if (id == SCE_SYSMODULE_HTTP || id == SCE_SYSMODULE_HTTPS) {
    psvcal_log("[Sysmod] unloading 0x%04X -> releasing HTTP hooks\n",
               (unsigned int)id);
    release_http_hooks();
  }
  int ret = TAI_CONTINUE(int, g_refs[HOOK_SYSMOD_UNLOAD], id);
  install_deferred_hooks();
  return ret;
}

static int sceSysmoduleLoadModuleInternal_patched(
    SceSysmoduleInternalModuleId id) {
  int ret = TAI_CONTINUE(int, g_refs[HOOK_SYSMOD_LOAD_INT], id);
  if (ret >= 0) {
    install_deferred_hooks();
  }
  return ret;
}

static int sceSysmoduleLoadModuleInternalWithArg_patched(
    SceSysmoduleInternalModuleId id, SceSize args, void *argp,
    const SceSysmoduleOpt *option) {
  int ret = TAI_CONTINUE(int, g_refs[HOOK_SYSMOD_LOAD_INT_ARG],
                         id, args, argp, option);
  if (ret >= 0) {
    install_deferred_hooks();
  }
  return ret;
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

  /* Hook SceSysmodule to attach SceHttp weak imports as soon as Calendar loads them. */
  try_install_hook(HOOK_SYSMOD_LOAD, "sceSysmoduleLoadModule",
                   NID_LIB_SCE_SYSMODULE, NID_SCE_SYSMODULE_LOAD_MODULE,
                   sceSysmoduleLoadModule_patched, 1);

  try_install_hook(HOOK_SYSMOD_UNLOAD, "sceSysmoduleUnloadModule",
                   NID_LIB_SCE_SYSMODULE, NID_SCE_SYSMODULE_UNLOAD_MODULE,
                   sceSysmoduleUnloadModule_patched, 1);

  try_install_hook(HOOK_SYSMOD_LOAD_INT, "sceSysmoduleLoadModuleInternal",
                   NID_LIB_SCE_SYSMODULE, NID_SCE_SYSMODULE_LOAD_MODULE_INTERNAL,
                   sceSysmoduleLoadModuleInternal_patched, 0);

  try_install_hook(HOOK_SYSMOD_LOAD_INT_ARG, "sceSysmoduleLoadModuleInternalWithArg",
                   NID_LIB_SCE_SYSMODULE, NID_SCE_SYSMODULE_LOAD_MODULE_INT_ARG,
                   sceSysmoduleLoadModuleInternalWithArg_patched, 0);

  /* Primary OAuth browser launcher in NPXS10091 (SceCalendar) & NPXS10092 (SceCalendarBg). */
  try_install_hook(HOOK_APPUTIL_WEB_BROWSER_CB, "sceAppUtilLaunchWebBrowserCB",
                   NID_LIB_SCE_APPUTIL_WEBBROWSER_CB,
                   NID_SCE_APPUTIL_LAUNCH_WEB_BROWSER_CB,
                   sceAppUtilLaunchWebBrowserCB_patched, 1);

  try_install_hook(HOOK_APPUTIL_WEB_BROWSER, "sceAppUtilLaunchWebBrowser",
                   NID_LIB_SCE_APPUTIL, NID_SCE_APPUTIL_LAUNCH_WEB_BROWSER,
                   sceAppUtilLaunchWebBrowser_patched, 1);

  /* Try weak-imported AppMgr / SceHttp hooks immediately in case already loaded. */
  install_deferred_hooks();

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
