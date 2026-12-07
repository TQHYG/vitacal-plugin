# psvcal-plugin

Minimal taiHEN user-mode plugin (`psvcal.suprx`) for PS Vita (3.65 Enso).

Redirects Google OAuth and Google Calendar API hosts inside the PS Vita native Calendar application to `psvcal.tqhyg.net`, leaving all CalDAV / ICS bridging and account management to the server side.

## Requirements

- PS Vita on 3.65 Enso (taiHEN)
- [`iTLS-Enso`](https://github.com/SKGleba/iTLS-Enso) installed (provides TLS 1.2 and modern Let's Encrypt root certificates; this plugin does **not** modify `CA_LIST.cer` or bypass SSL verification)

## Installation

1. Copy `psvcal.suprx` to `ur0:tai/psvcal.suprx`.
2. Add it **only** under the Calendar application TitleID section in `ur0:tai/config.txt` (do **not** place it under `*ALL`):

```ini
*NPXS10091
ur0:tai/psvcal.suprx
```

3. Reboot the PS Vita.

## Building

Requires [VitaSDK](https://vitasdk.org/):

```bash
cmake -S . -B build
cmake --build build --parallel
```

Output binary: `build/psvcal.suprx`.

To disable debug logging (`ux0:data/psvcal/plugin.log`):

```bash
cmake -S . -B build -DPSVCAL_ENABLE_LOG=OFF
cmake --build build --parallel
```
