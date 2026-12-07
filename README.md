# vitacal-plugin

Minimal taiHEN user-mode plugin (`psvcal.suprx`) for PS Vita (3.65 Enso).

Redirects Google OAuth and Google Calendar API hosts inside the PS Vita native Calendar application to a configurable bridge server domain (default: `vitacal.tqhyg.net`), leaving all CalDAV / ICS bridging and account management to the server side.

## Requirements

- PS Vita on 3.65 Enso (taiHEN)
- [`iTLS-Enso`](https://github.com/SKGleba/iTLS-Enso) installed (provides TLS 1.2 and modern Let's Encrypt root certificates; this plugin does **not** modify `CA_LIST.cer` or bypass SSL verification)

## Installation

1. Copy `psvcal.suprx` to `ur0:tai/psvcal.suprx`.
2. Add it **only** under the Calendar application TitleID sections in `ur0:tai/config.txt` (do **not** place it under `*ALL` or `*main`):

```ini
*NPXS10091
ur0:tai/psvcal.suprx
*NPXS10092
ur0:tai/psvcal.suprx
```

3. Reboot the PS Vita.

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
