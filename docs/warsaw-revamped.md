# Warsaw Revamped (BF4): reference and local server

Community platform for Battlefield 4 (BF4's counterpart to Venice Unleashed, `venice-unleashed.md`): own
launcher, accounts (WR ID), backend "Poseidon", server browser, dedicated servers and a Luau mod
marketplace. The owner is in the WR Insiders Program (2026-11-24); WR wants BF4-VR on its platform.
Read from the public GitLab group `gitlab.com/warsaw-revamped-oss` on 2026-12-02.

## Where things are

| Repository | What it holds |
| --- | --- |
| `dedicated-server-hosting/pelican-egg` | **the hosting documentation in practice**: README, `egg-warsaw-revamped.json` (startup command, variables), `prepare.sh` (what runs before every start) |
| `dedicated-server-hosting/docker-image` | `ghcr.io/parkervcp/yolks:wine_10` plus x11vnc, strace, rclone; nothing WR-specific |
| `dedicated-server-hosting/bf4-activation-gui-automater-…` | empty, scheduled for deletion ("authenticate on a dockerized BF4 server using your EA details, required for EA entitlement validation") |
| `modding/deployment-tools/wr-cli` | marketplace CLI (`wr-cli token`, `wr-cli install`) |
| `modding/luau`, `luau-lsp`, `wr-api-manifest`, `official-mods/*` | Luau modding |
| `frostycon` | Frostbite RCON library (Rust) |
| `web/developer.warsaw.gg` | developer docs, still mostly empty (one BF4 reference page) |

## How a server runs

The server is WR's launcher around the normal `bf4.exe`; Linux hosting only wraps the same Windows
programs in Wine. The egg's startup command, without Wine:

```
wr_launcher.exe --game-path bf4.exe --wr-path wr_game.dll --crash-handler-path wr_crash_handler.exe
  --wait --realm server --package-cache <dir> --scripts <json> --auth-code <code> --headless [--ranked]
  -- -serverInstancePath <instance>
```

- Binaries: `https://cdn.warsaw.gg/game/{wr_launcher.exe, wr_game.dll, wr_crash_handler.exe}`, each with
  a published SHA-256 at `…/<name>_hash.txt` (`wr_launcher_hash.txt`, `wr_game_hash.txt`,
  `wr_crash_handler_hash.txt`). Dev environment: `cdn.warsaw-revamped.dev`. `wr-cli`:
  `cdn.warsaw.gg/marketplace/application/cli/{linux/wr-cli, windows/wr-cli.exe}`.
- `--auth-code`: the server's auth code from Warsaw Revamped (per server, secret).
- `--scripts`: JSON list of resolved mods `[{"name":…,"version":…}]`, dependencies first; `wr-cli install`
  resolves them from a `wr-config.toml` (`[dependencies]`) and needs a token from `wr-cli token` whose
  account is subscribed to every mod. The egg's default mods: `wr_official wr_siege`.
- Ready line in the log: `Created server on poseidon!`.
- Instance folder (`-serverInstancePath`), as for a launcher-made server: `Admin/Startup.txt`
  (`admin.password`, `vars.serverName`, `vars.serverDescription`, any RCON commands), `Admin/Engine.txt`
  (`Network.ServerPort`, default 25200; `Server.RemoteAdministrationPort`, default port 47200),
  `Admin/MapList.txt` (e.g. `MP_Abandoned ConquestLarge0 2`), `Logs/`.

## Local server on the owner's PC (2026-12-02)

- `E:\WR-Server\bf4`: a robocopy of `E:\EA\Battlefield 4` **without** `dinput8.dll` and the `bfvr*`
  files (648 files, 32.4 GB). A server on the game folder itself would load the VR mod into a multiplayer
  process (`SAFETY.md` rule 1). The launcher script refuses to start if `bf4\dinput8.dll` exists.
- `E:\WR-Server\wr`: the three binaries; `instance\Admin`: Startup (random RCON password, name
  "BF4-VR test server"), Engine (port 25200, RCON on `127.0.0.1:47200` only), MapList.
- Start: `tools\wr-server.ps1` (copy of the egg's command; the auth code goes, alone, in
  `E:\WR-Server\auth-code.txt`; no mods by default). Windows PowerShell 5.1 strips the double quotes
  inside a JSON argument to a native program, so `-Scripts` with mod names needs escaping (`\"`).
- **Windows Defender quarantined `wr_launcher.exe` and `wr_game.dll` as `Trojan:Win32/Malcert`** on
  download (2026-12-02, threat id 2147966144), a verdict about the signing certificate. Not reported in
  WR's public `game-issues` tracker then. `wr_crash_handler.exe` passed: signed by an individual through
  "Microsoft ID Verified CS AOC CA 02" (3-day certificate, Aug-Sep 2025). The owner restored the files by
  hand; check them against the published hashes before running.

## Open questions

1. Does a WR server under Windows need an EA login / entitlement (the activation tool's purpose) or does
   the launcher handle it now?
2. Server and client on one PC: retail BF4 refuses a second instance (`re/notes/server.md`, mutex
   `Global\{000D5EF3-…}_Instance_Mutex`); does WR's launcher lift it?
3. Which BF4 build does `wr_game.dll` expect (ours: 179547), any anti-cheat on WR clients, and are native
   client DLLs such as ours allowed or only Luau mods? (WR said 2026-11-24: modding docs ~2026-12-08.)
