# PSP Spotify (PSP Music Player + WiFi Sync)

[gpt generated description, project unstable might scrap and start from scratch]

A small PSP homebrew music player that can **download songs over WiFi** from a simple local server.

- The **PSP app** (`psp_player/`) shows your downloaded tracks and can play MP3s from `ms0:/MUSIC/`.
- The **server** (`server/`) serves a `list.txt` of available files and exposes `/files/<path>` for downloads.
- Optionally, the server can **sync from your Spotify “Liked Songs”** via Spotify OAuth and download tracks via `spotdl`.

This repo is split into two parts:

- `server/` (Ruby): HTTP server + Spotify OAuth + downloading
- `psp_player/` (C): PSP homebrew app (UI, networking, downloader, MP3 playback)

## Requirements

### Hardware / PSP

- PSP (1000/2000/3000) or PSP Go with **Custom Firmware (CFW)** / homebrew support
- Memory Stick (or internal storage for PSP Go)
- WLAN switch enabled (physical switch on PSP where applicable)
- A configured WiFi network profile on the PSP (the code connects to **Network Profile 1**)

### Host machine (server)

- Ruby (system Ruby is fine)
- `spotdl` (used to download audio once Spotify metadata is fetched)
  - `spotdl` requires Python and typically uses `yt-dlp` under the hood
- A machine on the **same LAN** as your PSP (or reachable IP/port)

### Build machine (PSP app)

- PSP toolchain installed (pspdev + SDK) with `psp-cmake` available
- CMake >= 3.11
- Make

## Repository layout

- `server/server.rb` — WEBrick HTTP server
- `server/spotify_sync.rb` — Spotify OAuth + library fetch + `spotdl` download
- `server/music/` — where downloaded/served audio files live (default)
- `psp_player/` — PSP homebrew project (CMake + sources)

## Quickstart (end-to-end)

### 1) Start the server on your computer

From `server/`:

```bash
ruby server.rb
```

By default it:

- Serves on port `3005`
- Uses `server/music/` as the music folder
- Prints URLs like:
  - `http://<your-ip>:3005/list.txt`
  - `http://<your-ip>:3005/files/<filename>`

#### Server environment variables

- `PORT` — server port (default `3005`)
- `MUSIC_DIR` — path to music directory (default: `./music` relative to where you run)
- `AUTH_TOKEN` — optional token gate for `/list.txt` and `/files/*`

If you set `AUTH_TOKEN`, you must request:

- `http://<your-ip>:3005/list.txt?token=YOUR_TOKEN`
- `http://<your-ip>:3005/files/<path>?token=YOUR_TOKEN`

Important: the **PSP client does not currently add `?token=`** when requesting files, so leave `AUTH_TOKEN` unset unless you also update the PSP networking code.

### 2) Build the PSP app

In `psp_player/`:

```bash
make
```

This uses the `Makefile` to:

- wipe `psp_player/build/`
- run `psp-cmake ..`
- build the EBOOT

The build output is:

- `psp_player/build/EBOOT.PBP`

### 3) Install/run on the PSP

Copy the built homebrew app to your Memory Stick:

- Create a folder:
  - `ms0:/PSP/GAME/psp_player/`
- Copy:
  - `EBOOT.PBP` into `ms0:/PSP/GAME/psp_player/EBOOT.PBP`

Then on the PSP:

- Game -> Memory Stick -> **PSP Music Player**

## Spotify setup (getting tokens)

This project uses Spotify’s **Authorization Code** flow via the local Ruby server.

### 1) Create a Spotify Developer app

- Go to: https://developer.spotify.com/dashboard
- Create an app
- Note your:
  - `Client ID`
  - `Client Secret`

### 2) Set the redirect URI

The server implements these endpoints:

- `/spotify/login` (redirects you to Spotify)
- `/spotify/callback` (Spotify redirects back here)

So your redirect URI must be:

- `http(s)://<your-server-host>/spotify/callback`

In Spotify Dashboard -> your app -> **Edit Settings** -> **Redirect URIs**, add that exact URL.

Notes:

- `server/spotify_sync.rb` contains default values for `SPOTIFY_CLIENT_ID`, `SPOTIFY_CLIENT_SECRET`, and `SPOTIFY_REDIRECT_URI`. Treat these as placeholders and override them via environment variables.
- If you’re testing from a laptop and need a public callback URL, you can use a tunnel (ngrok/cloudflared) and set `SPOTIFY_REDIRECT_URI` accordingly.

### 3) Export Spotify environment variables

Run the server with:

```bash
export SPOTIFY_CLIENT_ID="..."
export SPOTIFY_CLIENT_SECRET="..."
export SPOTIFY_REDIRECT_URI="http://<your-ip>:3005/spotify/callback"
ruby server.rb
```

### 4) Authorize

Open in a browser on your computer:

- `http://localhost:3005/spotify/login`

After approving, the server writes a token file to your music directory:

- `<MUSIC_DIR>/spotify_token.json`

The scope requested is:

- `user-library-read`

### 5) Fetch your library

Trigger a download of newly found tracks:

- `http://localhost:3005/spotify/fetch`

This endpoint does the following (see `server.rb` + `spotify_sync.rb`):

- Calls `GET https://api.spotify.com/v1/me/tracks?limit=50` (Liked Songs)
- For each returned item:
  - Builds a search query: `"<artist(s)> - <track>"`
  - Runs: `spotdl '<query>' --output '<music_dir>'`
  - Skips download if the target file already exists
- Any downloaded `.mp3` files land in `MUSIC_DIR` and are then served to the PSP via `/list.txt` + `/files/...`

Limitations:

- Only the first 50 liked tracks are fetched (no pagination).
- No refresh-token handling is implemented. The server stores whatever Spotify returns into `spotify_token.json` and always uses `access_token` from that file.
- `/spotify/login` short-circuits if a token file is already present; to re-authorize, delete `<MUSIC_DIR>/spotify_token.json` and restart the server.

## Syncing to the PSP (WiFi download)

The PSP app downloads files directly from the server and stores them in:

- `ms0:/MUSIC/`

### How the PSP discovers files

- It fetches a plain-text list from:
  - `http://<BASE_HOST>:<BASE_PORT>/list.txt`
- Each line is treated as a relative path under the server’s `MUSIC_DIR`

### How the PSP downloads files

- For a selected item `X`, it downloads:
  - `http://<BASE_HOST>:<BASE_PORT>/<url-encoded X>`

Note: the Ruby server serves audio under `/files/<path>`. The PSP client currently builds URLs without the `/files/` prefix, so you may need to adjust one side depending on what you intend.

- If you want the PSP client to work with the current Ruby server layout, the PSP should request:
  - `http://<host>:<port>/files/<path>`

You can change this in `psp_player/src/sync_screen.c` / `psp_player/src/network.c` by building URLs with a `files/` prefix.

### Configure the server IP the PSP connects to

The PSP client has the server host/port hardcoded:

- `psp_player/src/network.c`:
  - `BASE_HOST = "10.233.12.187"`
  - `BASE_PORT = 3005`

Update `BASE_HOST` to your computer’s LAN IP (example `192.168.1.50`), rebuild, and reinstall `EBOOT.PBP`.

## Usage on PSP

### Player

- `UP/DOWN` — navigate tracks
- `L/R` — page
- `X` — play selected track (`ms0:/MUSIC/<filename>`) 
- `SQUARE` — exit

### Downloader (sync screen)

From the sync UI (track list):

- `UP/DOWN` — navigate
- `X` — download selected track
- `SQUARE` — download all tracks
- `O` — back

If a file already exists, the UI prompts:

- `X` — overwrite
- `O` — cancel

## Troubleshooting

### PSP can’t connect / stuck connecting

- Ensure WLAN switch is ON
- Ensure you have a saved WiFi profile in Settings
- The code connects to **profile 1**: make sure the first connection slot is configured
- Ensure the server machine is on the same network and not blocking port `3005`

### Server works in browser but PSP download fails

Common causes:

- Wrong `BASE_HOST` (must be reachable from PSP)
- PSP expects a different path than the server provides
  - PSP currently requests `/<filename>`
  - Ruby server provides `/files/<filename>`

### Spotify login succeeds but `/spotify/fetch` downloads nothing

- Only “Liked Songs” are fetched, and only first 50
- Ensure `spotdl` is installed and on your PATH
- Check server logs for `spotdl` errors

## Security notes

- Do not commit Spotify credentials.
- Prefer running with environment variables.
- `server/spotify_sync.rb` currently contains default `SPOTIFY_CLIENT_ID`/`SPOTIFY_CLIENT_SECRET` values. Treat these as placeholders and override them via environment variables.

## License / Disclaimer

This is a personal/homebrew project. Make sure you comply with Spotify’s terms and local copyright laws. Use for personal backups only.
