# vitacal-plugin (`vitals-redirect` branch)

Ultra-minimal taiHEN user-mode plugin (`psvcal.suprx`) for PS Vita (3.65 Enso) designed to pair with [`vitals`](https://github.com/nyirsh/vitals).

- This branch hooks **only** the 2 strong-imported browser launch APIs (`SceAppUtilWebBrowserCBLimited_3ED8F841` and `sceAppUtilLaunchWebBrowser`) so OAuth browser sign-in opens your bridge server (`ur0:data/vitacal.txt`, default `vitacal.tqhyg.net`).
- All background `SceHttp` requests (OAuth token exchange, UserInfo, Google Calendar / CalDAV API) are delegated to `vitals`'s native host redirection (`ux0:data/vitals/redirects.txt`).

## Requirements

- PS Vita on 3.65 Enso (taiHEN)
- [`vitals`](https://github.com/nyirsh/vitals) installed (provides modern TLS 1.2/1.3, certificate store, and `SceHttp` host redirects)

## Installation

1. Copy `psvcal.suprx` to `ur0:tai/psvcal.suprx`.
2. Add it **only** under the Calendar application TitleID section in `ur0:tai/config.txt` (do **not** place it under `*ALL` or `*main`):

```ini
*NPXS10091
ur0:tai/psvcal.suprx
```

3. Add the following lines to `ux0:data/vitals/redirects.txt` (replace `vitacal.tqhyg.net` if self-hosting):

```text
accounts.google.com            vitacal.tqhyg.net
www.googleapis.com             vitacal.tqhyg.net
oauth2.googleapis.com          vitacal.tqhyg.net
openidconnect.googleapis.com   vitacal.tqhyg.net
apidata.googleusercontent.com  vitacal.tqhyg.net
googleapis.com                 vitacal.tqhyg.net
```

4. Reboot the PS Vita.

## Custom Domain Configuration

On startup, the plugin reads the target bridge domain from:

```text
ur0:data/vitacal.txt
```

- If `ur0:data/vitacal.txt` does not exist, it is automatically created with the default domain:
  ```text
  vitacal.tqhyg.net
  ```
- To point the plugin to your own self-hosted server, edit `ur0:data/vitacal.txt` and put your domain on the first non-comment line (e.g. `calendar.example.com`). Blank lines and `#` comments are ignored; accidental `https://` prefixes or trailing `/` slashes are stripped automatically.

## Building

Requires [VitaSDK](https://vitasdk.org/):

```bash
cmake -S . -B build
cmake --build build --parallel
```

Output binary: `build/psvcal.suprx`.

To disable debug logging (`ur0:data/vitacal.log`):

```bash
cmake -S . -B build -DPSVCAL_ENABLE_LOG=OFF
cmake --build build --parallel
```
