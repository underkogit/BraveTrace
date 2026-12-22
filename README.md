# BraveTrace

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](LICENSE)

BraveTrace logs HTTP requests from Brave through the built-in Chromium NetLog. The loader restarts Brave with the required switch, injects a DLL, and the DLL copies captured requests from the NetLog into a text log.

Every launch creates a separate session folder in the current user's Documents folder:

```text
Documents\BraveTrace\2026-12-23_00-45-01\
    data_log.log
    loader_log.log
    netlog.json
```

## Features

- HTTP and HTTPS requests from Brave: method, full URL, and request type.
- HTTP/1.1 headers when Chromium writes them to the NetLog.
- Automatic detection of the current user's Documents folder through the Windows Known Folder API.
- A separate folder for every session, named with the launch date and time.
- Automatic discovery of Brave in standard installation locations.
- No third-party runtime libraries.

## Requirements

- Windows 10/11 x64.
- MinGW-w64 with `gcc`, `g++`, and `windres` available in `PATH`.
- Brave installed. By default, BraveTrace looks in `%ProgramFiles%`, `%ProgramFiles(x86)%`, and `%LOCALAPPDATA%`.
- Administrator rights. `loader.exe` embeds a `requireAdministrator` manifest, so Windows shows a UAC prompt.

## Build

```powershell
git clone https://github.com/underkogit/BraveTrace.git
cd BraveTrace
cmd /c build.bat
```

The script builds `hook4.dll` and `loader.exe`. No third-party libraries are required, and the DLL is statically linked.

If the build fails with `cannot open output file hook4.dll: Permission denied`, close Brave. Windows does not allow a loaded DLL to be overwritten.

## Usage

1. Run `loader.exe` as administrator. Windows shows a UAC prompt because of the embedded manifest:

   ```powershell
   .\loader.exe
   ```

2. The loader finds Brave, closes its windows, and starts it again with `--restore-last-session` and `--log-net-log`.
3. It waits up to 20 seconds for a Brave window and injects `hook4.dll`.
4. The new session folder receives `loader_log.log`, `data_log.log`, and `netlog.json`.
5. Browse in Brave. Requests are appended to `data_log.log`, for example:

   ```text
   HTTP request: GET https://example.com/ [main frame]
   HTTP request: GET https://example.com/s.js [other]
   ```

A successful run is confirmed by `DLL injected successfully` in `loader_log.log`.

The loader restarts Brave, so do not run it while important work is open in the browser: unsaved forms may be lost. To stop logging, close Brave.

## Log location

The Documents folder is resolved for the current user. Its real path may differ because of OneDrive or Windows localization. BraveTrace creates a `BraveTrace` folder inside it, then a session folder named like `YYYY-MM-DD_HH-MM-SS`.

If two launches happen within the same second, `_2`, `_3`, and so on are appended to the session name.

Each session folder contains:

- `data_log.log` — HTTP requests, headers, and DLL messages;
- `loader_log.log` — Brave discovery, restart, and DLL injection steps;
- `netlog.json` — the internal Chromium NetLog file.

A new session never writes into an older session folder.

## Paths and configuration

No log paths need to be configured. The Documents folder is detected automatically, and `hook4.dll` and `netlog.json` are placed next to the session logs.

Override the Brave executable with the `BRAVETRACE_BRAVE` environment variable:

```powershell
$env:BRAVETRACE_BRAVE = 'D:\Apps\Brave\brave.exe'
.\loader.exe
```

When the variable is not set, BraveTrace checks the standard installation locations. Keep `loader.exe` and `hook4.dll` in the same folder.

## How it works

Brave uses Chromium's own network stack rather than WinHTTP/WinINet. With `--log-net-log`, Chromium writes network-stack events to `netlog.json`.

After `hook4.dll` is injected, the `watch_netlog` thread reads `netlog.json` and writes captured HTTP requests to `data_log.log`. Brave may relaunch itself without elevation during startup and lose the loader's environment, so the DLL takes the session folder from the `--log-net-log` argument in its own process command line. `BRAVETRACE_SESSION_DIR` is used as an additional fallback.

## Limitations

- The method, URL, request type, and headers (when Chromium records them) are saved. Request and response bodies are not saved.
- HTTP/2 and HTTP/3 headers are present in the NetLog, but the current parser handles only the HTTP/1.1 header event.
- Chromium strips cookies and authorization headers in the current NetLog capture mode.
- The loader restarts Brave. If the window does not close normally, the process is terminated after a timeout.
- Windows x64 is supported. The loader, DLL, and Brave must have the same architecture.
- `netlog.json` can become large during a long session.
- Antivirus software or security policies may block DLL injection.

## Privacy

URLs may contain search queries, tokens, and other sensitive values. Session logs stay locally in Documents and are not uploaded anywhere. Review their contents before sharing them.

## Troubleshooting

Check `loader_log.log` in the session folder first, then `data_log.log`.

| Symptom | What to check |
| --- | --- |
| The session folder is not created | Check access to Documents and run `loader.exe` again. |
| `Brave window not found within timeout` | Brave did not start or did not open a window within 20 seconds. Check the Brave path or set `BRAVETRACE_BRAVE`. |
| `NetLog file was not created` | Brave ignored `--log-net-log`, often because another Brave process was already running. Close all Brave windows and background processes, then retry. |
| `Administrator rights are required` | Run `loader.exe` as administrator. |
| `OpenProcess failed, GetLastError=5` | The loader has no access to the Brave process. Run it as administrator. |
| `CreateProcess failed` | Brave could not be started. Check the executable path. |
| `Brave did not close in time, terminating` | Brave did not close within 5 seconds and was terminated. Unsaved data may be lost. |
| `netlog watcher waiting` in `data_log.log` | `netlog.json` has not appeared. Make sure Brave was started by the loader. |
| No HTTP requests appear even though `netlog watcher started` is present | Open or reload a page after DLL injection. Check that `netlog.json` grows while Brave is running. |
| `You are using an unsupported command-line flag: --log-net-log=...` | This is Chromium's standard warning for this diagnostic switch. The NetLog is still written and logging continues. |
| The build fails with `Permission denied` for `hook4.dll` | Close Brave and run `cmd /c build.bat` again. |

## Project layout

- [loader.cpp](loader.cpp) — locates and restarts Brave, injects the DLL, and writes the loader log.
- [main.cpp](main.cpp) — DLL entry point and NetLog watcher startup.
- [watch_netlog.cpp](watch_netlog.cpp) — reads `netlog.json` and writes HTTP requests and headers.
- [paths.cpp](paths.cpp) and [paths.h](paths.h) — Documents folder detection, session creation, and path helpers.
- [logger.cpp](logger.cpp) and [logger.h](logger.h) — thread-safe log writer.
- [build.bat](build.bat) — builds the DLL and loader.
- [loader.manifest](loader.manifest) — administrator privilege manifest.
- [loader.rc](loader.rc) — embeds the manifest into `loader.exe`.
- [LICENSE](LICENSE) — MIT license.

## License

This project is licensed under the MIT License. See [LICENSE](LICENSE).
