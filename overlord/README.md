# Overlord

**Let Claude drive Fender Studio Pro, and measure your mix.**
A free MCP server by [Castle Danger Music Company](https://castledangermusic.com). *We make music.*

Overlord connects Claude (or any app that supports MCP) to Studio Pro without a browser and without
clicking around the screen:

- **Mixer control** through a virtual Mackie Control surface: faders (in dB), pan, mute, solo,
  record-arm, select, banking, transport, and the 8 knobs (pan, sends, plugin parameters, EQ).
- **Menus and shortcuts**: any Studio Pro menu command or key combo.
- **Bouncing**: export the mixdown or stems and wait for the files.
- **Measuring**: loudness (LUFS, range), true peak, clipping, dynamics, tone by band, stereo width
  and phase. Compares your mix to a reference song, and finds stems fighting over the same frequencies.

- **The Castle Danger Mix System**: joins the Castle Danger Link that Mix Bus and the track plugins
  (Vocals, Guitar, Drums, Bass, Keys) share, so Claude can read and set every track plugin and Mix
  Bus's built-in Clipper and Glue directly, in real units, read Mix Bus's report and prescription,
  and run its steps (PRESCRIBE, APPLY, REFINE, UPDATE, POLISH) for you, with your OK before anything
  changes. The protocol is in `../docs/link-protocol.md`.

Claude can't hear. It mixes the way an engineer with a meter bridge would: change something, bounce,
measure against a reference, adjust. Your ears make the final call.

Everything runs on your own computer, with your own Claude account. Overlord has no accounts, keys
or servers of its own.

---

## Setup (Mac)

### 1. Install uv

uv runs Overlord and installs what it needs. In Terminal:

```sh
curl -LsSf https://astral.sh/uv/install.sh | sh
```

### 2. Get Overlord

```sh
git clone https://github.com/etoney/CD_mix_system.git ~/cd_mix_system
cd ~/cd_mix_system/overlord
uv run overlord
```

The first run installs everything. When you see `MIDI open: virtual port 'Overlord'`, it works.
Press Ctrl+C to stop it.

### 3. Add it to the Claude desktop app

Claude > Settings > Developer > **Edit Config**, and add `overlord` to `claude_desktop_config.json`
(replace `YOU` with your Mac user name; `which uv` in Terminal shows uv's path):

```json
{
  "mcpServers": {
    "overlord": {
      "command": "/Users/YOU/.local/bin/uv",
      "args": ["--directory", "/Users/YOU/cd_mix_system/overlord", "run", "overlord"]
    }
  }
}
```

Quit and reopen Claude.

### 4. Connect Studio Pro

Keep Claude open (Overlord's MIDI port only exists while it runs), then in Studio Pro:

1. **Studio Pro > Settings > External Devices > Add...**
2. Choose **Mackie > Control**.
3. Set **Receive From: Overlord** and **Send To: Overlord**, then OK.
4. In the Mixer, open the **Banks** pane and make sure the tracks you want are in the **Remote** bank.

Ask Claude "Check Overlord's status." It should say Studio Pro is connected.

### 5. Allow menu control (for bouncing)

System Settings > Privacy & Security > **Accessibility** > turn on **Claude**.

### 6. Exports (nothing to set up)

Songs on an external drive or a network share: give Claude access once (System Settings > Privacy &
Security > Full Disk Access > + > Claude), then quit and reopen Claude.


Export wherever you like. Overlord asks Studio Pro where the open song is saved, so it always checks that
song's own folder (its Mixdown folder by default), on any drive or network share. It also watches its
bounce folder (`~/Music/Overlord/Bounces`) and looks for the new file in Documents, Music and Desktop: in the folder set in Studio Pro's export
settings, a song's Mixdown folder, or any new WAV of the song's length. It uses the file where it is
and remembers that folder for next time (ask Claude to "set the export folder" to tell it up front).

While it waits it answers one Studio Pro question by itself: "Clipping has occurred. Do you want to
delete the exported file?" gets **No**, so the bounce is always kept.

### 7. Calibrate the faders (one time)

Studio Pro doesn't tell control surfaces what dB a fader position means, so Overlord starts with an
estimate. Ask Claude to "calibrate Overlord's faders." It moves one fader to several positions and you
tell it what dB the mixer shows (or Claude reads it off your screen). After that, dB values match.

---

## Using it

### Hands-off: "Mix it"

Put a few finished songs that sound the way you want in a subfolder of `~/Music/Overlord/References`
(WAV, AIFF, FLAC or MP3). Each subfolder is its own profile in Mix Bus, named after the folder
(`References/Godsmack/` → "Godsmack"), so you can keep as many as you like and say which one to aim
at ("mix it with Godsmack"). Keep the songs there if you can: Mix Bus keeps a profile's
measurements even if you remove them, but it re-measures from the audio when its analysis improves.
Put Mix Bus last on your master bus and its track plugin on every track (Vocals, Guitar, Drums,
Bass or Keys, in the first insert slot). Then ask Claude to
**"mix it"**. Overlord:

1. builds a profile in Mix Bus from your references and aims at it,
2. sets every Mix System plugin to pass-through and bounces once (Mix Bus and the track plugins
   listen while it renders, faster than real time),
3. PRESCRIBEs and shows you the plan, with the reason for every change, and waits. The plan starts
   with the BALANCE: how far each track's fader should move.

Say go, and it sets the levels first: it moves those faders in the mixer, where you can see and
adjust them (tracks it can't tell apart on the surface, or whose volume is automated, get the move
on its track plugin's MIX TRIM instead). Then it APPLYs, bounces, REFINEs, bounces the final mix and shows you how close it got to
your references, range by range. Nothing changes in your plugins before you say go.

### Castle Danger DAW

When Castle Danger's own DAW (cd_daw) is open, Overlord runs it directly over Castle Danger Link:
no Mackie surface, no menus, no waiting for bounces. Ask "load the stems in ~/Music/Song and mix them":
Claude adds the stems, lines them up, sets levels and pans, exports the mix in seconds and measures it
against your references. Each change is one undo step in the DAW, and you watch it happen. Tools:
`daw_session`, `daw_add_stems`, `daw_edit`, `daw_undo`, `daw_transport`, `daw_render`, `daw_file`,
`daw_effect_types`, `daw_references`, `daw_fill_chains`, `daw_changes`, `daw_versions`.

To mix toward a song you like: add it as a reference, then ask Claude to "fill the chains to match the
reference". It renders the mix and each track, compares the mix to the reference band by band, and plans
the changes (a starting chain for what's on each track, EQ moves on the tracks that carry each band that's
off, compression from the dynamics, pans for double guitars). It shows you the plan first; once applied,
every change waits in the DAW's CLAUDE'S CHANGES panel with its reason, to keep or reject on its own.

### Asking for anything

Some things to ask Claude:

- "Show me the mixer."
- "Bounce the session and compare it to `~/Music/References/song.wav`."
- "Pull the rhythm guitars down 1.5 dB and pan them 70 left and right."
- "Export stems and tell me which tracks are fighting in the low mids."
- "Select the bass, switch the knobs to plugin mode, and set the compressor threshold to -18."

Tips:

- The surface's display shortens track names to about 6 letters. Names that start the same
  ("Rhythm L", "Rhythm R") can't be told apart, so Claude will use strip numbers or ask. Names that
  differ early ("L Rhythm", "R Rhythm") work best.
- Save your song before letting Claude make a batch of changes. Undo works too.

## Always-on MIDI (recommended)

The virtual port disappears when Claude quits, and the Claude app can run more than one copy of
Overlord, which leaves several ports named "Overlord". Two IAC buses fix both: they always exist,
and every copy of Overlord shares them. Overlord uses them automatically when they're there.

1. Audio MIDI Setup > Window > Show MIDI Studio > double-click **IAC Driver** > tick
   "Device is online". Add two ports: `Overlord In` and `Overlord Out`.
2. In Studio Pro's Mackie Control device: **Send To: IAC Driver Overlord In**,
   **Receive From: IAC Driver Overlord Out**.
3. Quit and reopen Claude so Overlord switches to the buses.

## Settings

| Variable | Default | |
|---|---|---|
| `OVERLORD_BOUNCE_DIR` | `~/Music/Overlord/Bounces` | Where Studio Pro exports and Overlord looks |
| `OVERLORD_MIDI_IN` / `OVERLORD_MIDI_OUT` | (virtual port) | Use existing MIDI ports instead |
| `OVERLORD_PORT_NAME` | `Overlord` | Name of the virtual port |
| `OVERLORD_APP_PROCESS` | auto | Studio Pro's process name, if auto-detect fails |
| `OVERLORD_DATA_DIR` | `~/Library/Application Support/Overlord` | Calibration and settings |

## Development

```sh
uv run --group dev pytest
```

The tests use a pretend Studio Pro (`tests/fake_host.py`), so they run anywhere. The end-to-end test
(`tests/test_mix_system_e2e.py`) drives the real Mix Bus and Vocals over the link: build `MixBusLinkHost` and
`VocalsLinkHost` with CMake and set `CDMS_BUILD_DIR` to the build folder (the cloud build does this).

Bugs: the bug tracker on [castledangermusic.com](https://castledangermusic.com).

## GAIN STAGE: an even input level on every track (Overlord only)

Before the mix, `gain_stage` sets each track plugin's INPUT gain so every track reaches its plugins at the same
level. Studio Pro doesn't show a channel's Input Gain to a Mackie surface, so Overlord uses the track plugin
instead: put it in each track's **first insert slot** and INPUT comes before every other plugin. INPUT is plain
gain in 32-bit float, so the sound doesn't change.

1. `gain_stage_listen` plays the song once from the top in Studio Pro (no export, so no clip warning) while every
   track plugin hears its track, then returns the plan. (Or play it through yourself.)
2. `gain_stage` shows the plan. Each track plugin measures its raw recording *before* INPUT, so staging again
   gives the same answer.
   - Sustained parts (vocals, guitars, bass, keys) are staged by their average level while playing: -18 dBFS.
   - Drums (role Kick, Snare or Drums) are staged by their hits: -10 dBFS.
   - No track's loudest peak is pushed above -3 dBFS.
3. `gain_stage(apply=true)` sets INPUT on every track plugin in the plan. Then play or bounce again and start the mix.

Stage before PRESCRIBE / `mix_it`: staging after a mix changes the balance.

## POLISH: fine-tune after the mix

Mix Bus has POLISH built in (its sixth step): it notices every plugin control you move by ear after it set
them, and keeps them. Through Overlord, POLISH also covers what only Overlord can see, the mixer:

1. `polish_start`: Overlord snapshots every fader and pan.
2. Fine-tune by ear (or ask Claude: "vocals up a little", "synths further back", "more Glue saturation"):
   faders, pans, the Afterlife send, any plugin control, Mix Bus's Clipper and Glue.
3. `polish_changes` shows what you changed. `polish` bounces so Mix Bus hears your polished mix, then Mix Bus
   keeps every move: the plugin controls you moved, the track's MIX TRIM for a fader move, the Glue's WIDTH
   for a pan move. It brings everything else back to the reference around them, REFINEs and exports the final
   mix. Repeat as often as you like; START OVER forgets them.
