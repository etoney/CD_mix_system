# Castle Danger Mix System installers

Built by `.github/workflows/build.yml` from this repo's own plugin build, on every push to main
(build, sign, notarize, test-install). **Run workflow** with **publish** ticked makes a package version
(the build date, Chicago), a GitHub release `mix-system-v<version>`, and puts the newest zips on the
`downloads-macos` / `downloads-windows` branches.

## What the Mac installer sets up

| Choice | What it does |
|---|---|
| Mix Bus, Vocals, Guitar, Drums, Bass | VST3 + AU (universal) in `/Library/Audio/Plug-Ins`, clears the download flag, refreshes the AU cache |
| Guides (always) | `/Applications/Castle Danger Music Company/Mix System Guides` |
| Overlord | its code and a universal `uv` in `/Library/Application Support/Castle Danger/Overlord`; for the person logged in: its own Python 3.12 and libraries in `~/Library/Application Support/Castle Danger/Overlord`, and `~/Music/Overlord/References` + `Bounces` |
| Connect Overlord to Claude | adds `overlord` to `claude_desktop_config.json` (command `.../Overlord/bin/overlord-mcp`), keeping every other server and the old entry's `env`; the file is copied to `claude_desktop_config.json.before-mix-system` first |
| Remove the old Overlord | moves `~/overlord` to the Trash, only once Claude no longer starts it from there |

Without internet during the install, Overlord's first start finishes its setup. Everything the
installer did is in `/Library/Logs/Castle Danger Mix System.log`.

Left to the person (macOS or Studio Pro won't let an installer do them): quit and reopen Claude,
turn on Claude under Privacy & Security > Accessibility, and add the Mackie Control device in Studio Pro
(once; an existing one from the old Overlord keeps working, the port name is the same).

Windows gets the plugins (VST3) and guides; Overlord is Mac only.

Files: `stage.sh` (lays out what ships), `plugins.txt`, `mac/` (sign, build, notarize, test-install,
`overlord/` scripts), `windows/make_iss.py`. Signing secrets: `mac/SIGNING.md`.
