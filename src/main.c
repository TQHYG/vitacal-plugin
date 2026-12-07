#include <psp2/appmgr.h>
#include <psp2/apputil.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/modulemgr.h>
#include <psp2/net/http.h>
#include <taihen.h>

#include "config.h"
#include "log.h"
#include "url_rewrite.h"

/* Verified VitaSDK NIDs (db/360) */
#define NID_SCE_APPUTIL_LAUNCH_WEB_BROWSER      0xF19D0423
#define NID_SCE_APPMGR_LAUNCH_APP_BY_URI        0x003C634F
#define NID_SCE_APPMGR_LAUNCH_APP_BY_URI2       0x0ED6AF54
#define NID_SCE_HTTP_CREATE_CONNECTION          0xAEB3307E
#define NID_SCE_HTTP_CREATE_CONNECTION_WITH_URL 0xC616C200
#define NID_SCE_HTTP_CREATE_REQUEST_WITH_URL    0xBD5DA1D0
#define NID_SCE_HTTP_CREATE_REQUEST_WITH_URL2   0x1B6B7983

enum {
  HOOK_APPUTIL_WEB_BROWSER = 0,
  HOOK_APPMGR_LAUNCH_URI,
  HOOK_APPMGR_LAUNCH_URI2,
  HOOK_HTTP_CREATE_CONN,
  HOOK_HTTP_CREATE_CONN_URL,
  HOOK_HTTP_CREATE_REQ_URL,
  HOOK_HTTP_CREATE_REQ_URL2,
  HOOK_COUNT
};

static SceUID g_hooks[HOOK_COUNT];
static tai_hook_ref_t g_refs[HOOK_COUNT];

/* -------------------------------------------------------------------------- */
/* Browser / URI launch hooks                                                 */
/* -------------------------------------------------------------------------- */

static int sceAppUtilLaunchWebBrowser_patched(SceAppUtilWebBrowserParam *param) {
  if (param && param->str) {
    char rewritten[PSVCAL_URL_BUF_SIZE];
    size_t new_len = 0;

    psvcal_log("[WebBrowser] orig(len=%u): %.*s\n",
               (unsigned int)param->strlen,
               (int)(param->strlen > 0 ? param->strlen : 512),
               param->str);

    if (psvcal_rewrite_url(param->str, param->strlen,
                           rewritten, sizeof(rewritten), &new_len)) {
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
    char rewritten[PSVCAL_URL_BUF_SIZE];
    psvcal_log("[LaunchUri] flags=0x%x orig=%s\n", flags, uri);

    if (psvcal_rewrite_url(uri, 0, rewritten, sizeof(rewritten), NULL)) {
      psvcal_log("[LaunchUri] -> %s\n", rewritten);
      return TAI_CONTINUE(int, g_refs[HOOK_APPMGR_LAUNCH_URI], flags, rewritten);
    }
  }

  return TAI_CONTINUE(int, g_refs[HOOK_APPMGR_LAUNCH_URI], flags, uri);
}

static int sceAppMgrLaunchAppByUri2_patched(const char *uri,
                                            const void *param,
                                            const void *opt) {
  if (uri) {
    char rewritten[PSVCAL_URL_BUF_SIZE];
    psvcal_log("[LaunchUri2] orig=%s\n", uri);

    if (psvcal_rewrite_url(uri, 0, rewritten, sizeof(rewritten), NULL)) {
      psvcal_log("[LaunchUri2] -> %s\n", rewritten);
      return TAI_CONTINUE(int, g_refs[HOOK_APPMGR_LAUNCH_URI2],
                          rewritten, param, opt);
    }
  }

  return TAI_CONTINUE(int, g_refs[HOOK_APPMGR_LAUNCH_URI2], uri, param, opt);
}

/* -------------------------------------------------------------------------- */
/* SceHttp hooks                                                              */
/* -------------------------------------------------------------------------- */

static int sceHttpCreateConnection_patched(int tmplId,
                                           const char *serverName,
                                           const char *scheme,
                                           unsigned short port,
                                           int enableKeepalive) {
  if (serverName) {
    char rewritten[PSVCAL_HOST_BUF_SIZE];
    psvcal_log("[HttpConn] scheme=%s host=%s port=%u\n",
               scheme ? scheme : "(null)", serverName, (unsigned int)port);

    if (psvcal_rewrite_host(serverName, rewritten, sizeof(rewritten))) {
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
    char rewritten[PSVCAL_URL_BUF_SIZE];
    psvcal_log("[HttpConnURL] orig=%s\n", url);

    if (psvcal_rewrite_url(url, 0, rewritten, sizeof(rewritten), NULL)) {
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
    char rewritten[PSVCAL_URL_BUF_SIZE];
    psvcal_log("[HttpReqURL] method=%d orig=%s\n", method, url);

    if (psvcal_rewrite_url(url, 0, rewritten, sizeof(rewritten), NULL)) {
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
    char rewritten[PSVCAL_URL_BUF_SIZE];
    psvcal_log("[HttpReqURL2] method=%s orig=%s\n",
               method ? method : "(null)", url);

    if (psvcal_rewrite_url(url, 0, rewritten, sizeof(rewritten), NULL)) {
      psvcal_log("[HttpReqURL2] -> %s\n", rewritten);
      return TAI_CONTINUE(int, g_refs[HOOK_HTTP_CREATE_REQ_URL2],
                          connId, method, rewritten, contentLength);
    }
  }

  return TAI_CONTINUE(int, g_refs[HOOK_HTTP_CREATE_REQ_URL2],
                      connId, method, url, contentLength);
}

/* -------------------------------------------------------------------------- */
/* Module lifecycle                                                           */
/* -------------------------------------------------------------------------- */

static void install_import_hook(int slot, const char *name,
                                uint32_t func_nid, const void *hook_func) {
  g_hooks[slot] = taiHookFunctionImport(&g_refs[slot],
                                        TAI_MAIN_MODULE,
                                        TAI_ANY_LIBRARY,
                                        func_nid,
                                        hook_func);
  psvcal_log("[Init] hook %-32s (0x%08X) -> 0x%08X\n",
             name, (unsigned int)func_nid, (unsigned int)g_hooks[slot]);
}

void _start() __attribute__((weak, alias("module_start")));

int module_start(SceSize argc, const void *args) {
  (void)argc;
  (void)args;

  for (int i = 0; i < HOOK_COUNT; i++) {
    g_hooks[i] = -1;
  }

  psvcal_log_init();
  psvcal_config_init();
  psvcal_log("=== psvcal.suprx loaded (target=%s, cfg=%s) ===\n",
             psvcal_get_target_host(), PSVCAL_CFG_PATH);

  install_import_hook(HOOK_APPUTIL_WEB_BROWSER, "sceAppUtilLaunchWebBrowser",
                      NID_SCE_APPUTIL_LAUNCH_WEB_BROWSER,
                      sceAppUtilLaunchWebBrowser_patched);

  install_import_hook(HOOK_APPMGR_LAUNCH_URI, "sceAppMgrLaunchAppByUri",
                      NID_SCE_APPMGR_LAUNCH_APP_BY_URI,
                      sceAppMgrLaunchAppByUri_patched);

  install_import_hook(HOOK_APPMGR_LAUNCH_URI2, "sceAppMgrLaunchAppByUri2",
                      NID_SCE_APPMGR_LAUNCH_APP_BY_URI2,
                      sceAppMgrLaunchAppByUri2_patched);

  install_import_hook(HOOK_HTTP_CREATE_CONN, "sceHttpCreateConnection",
                      NID_SCE_HTTP_CREATE_CONNECTION,
                      sceHttpCreateConnection_patched);

  install_import_hook(HOOK_HTTP_CREATE_CONN_URL, "sceHttpCreateConnectionWithURL",
                      NID_SCE_HTTP_CREATE_CONNECTION_WITH_URL,
                      sceHttpCreateConnectionWithURL_patched);

  install_import_hook(HOOK_HTTP_CREATE_REQ_URL, "sceHttpCreateRequestWithURL",
                      NID_SCE_HTTP_CREATE_REQUEST_WITH_URL,
                      sceHttpCreateRequestWithURL_patched);

  install_import_hook(HOOK_HTTP_CREATE_REQ_URL2, "sceHttpCreateRequestWithURL2",
                      NID_SCE_HTTP_CREATE_REQUEST_WITH_URL2,
                      sceHttpCreateRequestWithURL2_patched);

  return SCE_KERNEL_START_SUCCESS;
}

int module_stop(SceSize argc, const void *args) {
  (void)argc;
  (void)args;

  for (int i = HOOK_COUNT - 1; i >= 0; i--) {
    if (g_hooks[i] >= 0) {
      taiHookRelease(g_hooks[i], g_refs[i]);
      g_hooks[i] = -1;
    }
  }

  psvcal_log("=== psvcal.suprx unloaded ===\n");
  return SCE_KERNEL_STOP_SUCCESS;
}
