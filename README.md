# vitacal-plugin

Minimal taiHEN user-mode plugin (`psvcal.suprx`) for PS Vita (3.65 Enso).

Redirects Google OAuth and Google Calendar / CalDAV hosts inside the PS Vita native Calendar application (`NPXS10091` / `NPXS10092`) to a configurable bridge server domain (default: `vitacal.tqhyg.net`), leaving all CalDAV / ICS bridging and account management to the server side.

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

## Configuration

On startup, the plugin reads its configuration from:

```text
ur0:data/vitacal.txt
```

- If `ur0:data/vitacal.txt` does not exist, it is automatically created with the default settings:
  ```text
  vitacal.tqhyg.net
  log=0
  ```
- **Line 1 (Target domain)**: Put your own self-hosted bridge domain on the first non-comment line (e.g. `calendar.example.com`). Blank lines and `#` comments are ignored; accidental `https://` prefixes or trailing `/` slashes are stripped automatically.
- **Line 2 (Debug log switch)**: Optional. Defaults to off (`log=0`) so no log file is written during normal use. Set `log=1` to write debug logs to `ur0:data/vitacal.log`.

## Building

Requires [VitaSDK](https://vitasdk.org/):

```bash
cmake -S . -B build
cmake --build build --parallel
```

Output binary: `build/psvcal.suprx`.

To strip logging code completely at compile time:

```bash
cmake -S . -B build -DPSVCAL_ENABLE_LOG=OFF
cmake --build build --parallel
```
