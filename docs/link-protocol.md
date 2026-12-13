# Castle Danger Link: the Mix System protocol

How Mix Bus, the track plugins and Overlord talk. The plugins' side is `shared/CDLink.h` and `shared/TrackLink.h`;
Overlord's side is `overlord/src/overlord/cdlink.py`. Change them together, and keep this page in step.

## Transport

- TCP on `127.0.0.1:47391`. The first plugin to load listens (the hub); every other plugin, and Overlord, connects
  to it. The hub relays every message to everyone. If the hub's plugin is removed, another plugin takes over.
- Each frame: 4-byte magic `0xCDA51701`, 4-byte payload length (both little-endian), then UTF-8 JSON.
- Every message carries `type`, `from` (a per-instance id, new each time the DAW opens the project), `kind`,
  `to` (an id, or `*` for everyone) and `protocol` (1).

## Who is on the link

| kind | who | notes |
|---|---|---|
| `master` | **Mix Bus** | the master-bus brain. Its DYNAMIC EQ, CLIPPER and GLUE are built in (not separate plugins on the link) |
| `servant` | **Vocals, Guitar, Drums, Bass, Keys** | `extra.chain` says which (`"vocals"`, `"guitar"`...); `name` is its display name |
| `overlord` | **Overlord** | a client only: it never becomes the hub and never sends `status` |
| `testhost` | the end-to-end test hosts | test only (`shared/LinkHost.h`) |
| `daw` | **CDMC Crucible** (repo cd_daw) | the DAW itself; not a plugin (Overlord keeps it apart from the plugin list) |

The kind `servant` is historical: Mix Bus plans every track plugin the way it planned The Servant, so the track
plugins speak The Servant's language.

## Plugin messages

- `hello` — anyone may send it; every plugin answers with a `status` to the sender.
- `status` (4 times a second, to `*`): `name`, `version`, `params` (every control, real units), `env` (level
  fingerprint), `extra`.
  - track plugin `extra`: `track` (DAW track name), `role` (Servant role names: Lead Vocal, Backing Vocals, Lead
    Guitar, Rhythm Guitar, Bass, Kick, Snare, Drums, Keys / Pads, Other), `chain`, `bandPow` (10 bands, mean power
    of what leaves the track), `pow`, `peak`, `seconds` (heard), `sib` {p50, p95, perMin, seconds, hz}, `trans`
    {p95, seconds}, `noise` {floorDb, loudDb, humHz, humDb, humSeconds, quietSeconds, seconds}, `input` {levelDb,
    hitDb, peakDb, seconds, gainDb} (the raw recording before INPUT: gain staging), `listening` (always false),
    `finished` (the last PRESCRIBE sequence it answered).
- `set` {params, note} to one plugin — applied exactly as if the knobs were turned. The answer is `applied`
  {params, changed} to the sender. `changed` lists controls under the names they were sent as.
- `bye` — a plugin is going away.

### Track plugin controls, as Mix Bus and Overlord name them

| control | Vocals | Guitar | Drums | Bass |
|---|---|---|---|---|
| `input` (dB, gain staging) | INPUT | INPUT | INPUT | INPUT |
| `toneOn`, `t1..t6` `f`/`g`/`q` (MIX FIT) | MIX FIT | MIX FIT | MIX FIT | MIX FIT |
| `trim` (MIX TRIM, dB) | MIX TRIM | MIX TRIM | MIX TRIM | MIX TRIM |
| `comp` % with `compOn` 1 | LEVELER PEAKS | GLUE | GLUE | LEVELER SQUEEZE |
| `deess` % with `deessOn` 1, `deessHz` | DE-ESS | — | — | — |
| `transAtk` / `transSus` -100..100 with `transOn` 1 | — | — | ATTACK / SUSTAIN | — |
| `role` | ROLE (0 = AUTO) | | | |

An OFF (`compOn` 0, `deessOn` 0, `transOn` 0) never switches off the plugin's own stage. Anything a track plugin
doesn't have is ignored; its own controls can also be set by their own ids. Presets never change ROLE or MIX FIT /
MIX TRIM.

## Mix Bus messages (Overlord to Mix Bus)

- `master-query` → `master-report` {report}
- `master-command` {command, value?, ...} → `master-result` {command, ok, error?, report} once the step is done
  (PRESCRIBE and UPDATE wait for the track plugins first)

### Commands

| command | what |
|---|---|
| `next` | whatever the main button shows: PRESCRIBE, UPDATE, APPLY, REFINE or POLISH |
| `prescribe`, `update`, `apply`, `refine` | exactly Mix Bus's buttons. The plan includes each track's gain staging (`input`) and level (`trim`, MIX TRIM): no fader moves. APPLY never waits for a missing optional plugin: its part is left out and logged |
| `polish` {locks?, clear?} | keeps every control the user moved since Mix Bus set it (Mix Bus finds them itself), plus Overlord's `locks` [{kind, track, param}] for what only Overlord can see (fader moves → `servant`/track/`trim`; pans → `glue`/`width`, `bassMono`). Then plans the rest around them |
| `set-stage` {stage: `dynamic`/`clipper`/`glue`, params} | sets Mix Bus's built-in stages directly (controls as `built_in` lists them) |
| `faders-done` {tracks} | Overlord moved these BALANCE faders in the mixer |
| `measure-again`, `start-over` | clear what was heard / everything back to neutral |
| `genre` value | a genre or My Profiles name, or `auto` |
| `output` value | `-6` or `-1` (dB) |
| `listen` value | `on` / `off` |
| `make-profile` value + songs | a My Profiles profile from songs on this computer |

### The report

`system` ("Castle Danger Mix System" — Overlord refuses anything else), `link_version` (2), `stage`, `next_step`,
`update_pending`, `heard` / `heard_after`, `report` / `report_after` (score and items), `compared_with`, `genres`,
`my_profiles`, `prescription` {master_bus, changes, tracks, balance_faders, asked_to_add, notes, cant_fix},
`built_in` {dynamic, clipper, glue}, `refine_changed` (settings the last REFINE moved; 0 = it all landed),
`overlord_panel` (what Overlord last told the OVERLORD panel), `track_plugins` [{plugin, track, role, heard_seconds, input_level_db, input_gain_db,
mix_trim_db}], `fine_tuning` [{plugin, track, control, from, to}], `polish_locks` ["kind|track|param"],
`master_bus_status`, `your_tracks`, `what_i_changed` (the change log), `output`, `listening`.

## The OVERLORD panel

- `overlord-status` {status} — Overlord to everyone, every 2 s and at every step: {state (idle / running /
  waiting_for_approval / done / failed), title, progress (the last lines), error, plan {aimed_at, score_before,
  fixes, tracks} while waiting, done {score_after, changes, final_bounce}}. Mix Bus shows it in its OVERLORD column
  and treats Overlord as gone after 6 s of silence.
- `overlord-action` {action: `approve` / `stop`} — Mix Bus to Overlord, from the column's buttons. APPROVE is the
  user's OK for the waiting plan (Overlord runs the apply step); STOP ends the running job between steps.

## Plans never ask for another plugin

What used to be "add Dead Air / Flatliner / Low Blow / The Freak / Cutthroat / Dominatrix" is now set on a plugin
that's already there: a noise gate on Guitar (`gateOn`, `gateThr`, `gateRange`) or Drums, `harmonics` on Bass,
`clip` on Drums, the Vocals LEVELER, Bass's KICK SPACE, Mix Bus's DYNAMIC EQ. Afterlife is an optional note. Only
a track with no track plugin at all is still asked for.

## CDMC Crucible messages

The DAW (cd_daw, `app/DawLink.h`) is on the link as kind `daw`. It sends `status` every second
(`name` "CDMC Crucible", `version`, `extra` {file, tracks, length, playing}) and answers `hello`.

- `daw-command` {request, command, args} from Overlord → `daw-result` {request, command, ok, error?, result}
  to the sender. Every command that changes the session is one undo step.

| command | args | result |
|---|---|---|
| `session` | | the whole session: tracks {number, id, name, role, volume_db, pan, mute, solo, heard, chain [{number, id, type, on, mix, settings}], clips [{id, name, file, start, end, length, offset}]}, file, project, saved, length, playhead, playing; each track also has trim_db (null until gain staged) |
| `add-stems` | paths (files or folders) or path, start | each file on its own new track |
| `add-clip` | track, path, start | one file onto a track |
| `move-clip` / `nudge-clip` | clip (id or name; or track for its only clip), start / ms or seconds | the clip's new place |
| `clip-to-track` | clip, track | |
| `set-track` | track, volume_db or change_db, pan (-1..1), mute, solo, name, role | the track's settings |
| `gain-stage` | tracks (default all), target_db (-18), peak_ceiling_db (-6), keep_balance (true) | per track: rms_db, peak_db, trim_db; each stem's input trim (first in its chain) set from its level, the faders taking it back; also allowed inside `batch` |
| `set-master` | volume_db or change_db | the master level (dB) |
| `headroom` | peak_db (-6) | renders the mix, measures its true peak (4x oversampled) and sets the master level so it lands at peak_db; true_peak_db, master_db, peak_now_db |
| `mix` / `refine` / `master` | wait (false) | Crucible's own engine, the MIX / REFINE / MASTER buttons. mix: DI muted, drums aligned, gain staged, starting chains, then passes (balance, tone, dynamics, pans) until it stops getting closer to the reference, ending at -6 dBFS true peak; no approvals. refine: whatever the user changed since the last pass is kept (locked) and the rest refitted. master: tone, glue and a limiter to -9 LUFS, true peak -1 dBFS, exported to Bounces. Without wait it starts and returns the status; with wait it returns when done |
| `mix-status` | | stage (stems, mixed, mastered), running, doing, step, progress (0..1), pass, summary [lines], error, kept_as_you_left_them [track names], master_file |
| `align` | track, to, max_ms (10) | offset_ms, delayed, polarity_flipped, correlation_before/after; a Phase effect (delay, polarity) on the early / flipped track |
| `projects` | | the Projects screen's list {name, path, missing, modified, tracks, last_export} and default_location |
| `new-project` | name, location, copy_audio (true) | makes `<location>/<name>/` (`<name>.crucible`, Audio, References, Bounces) and opens it empty |
| `open-project` | name (from `projects`) or path | the session |
| `save-as-project` | name, location | the open session becomes a project: stems and references copied in, clips repointed |
| `effect-types` | | every effect type with its settings (name, label, min, max, default, unit), and the track roles |
| `add-effect` | track (or "master"), type, position (1 = first), settings {}, mix, on, key | the effect |
| `set-effect` | track, effect (number, type or id), settings {}, mix, on, key | the effect |
| `move-effect` / `remove-effect` | track, effect, position / | |
| `delete-clip` / `delete-track` | clip / track | |
| `batch` | steps [{command, ...args}] | all of them as ONE undo step |
| `undo` / `redo` | | the session after |
| `transport` | action (play, stop, start, position), position | playhead, playing |
| `render` | path?, bits (16, 24, 32 float), track? | path, seconds, render_seconds, peak_db, rms_db, loudness |
| `new` / `open` {path} / `save` {path?} | | |
| `changes` | | Claude's changes: [{id, what, reason, status (pending, kept, rejected), can_reject}], pending |
| `keep` / `reject` | change (id or "all") | the list after; reject takes back just that change (one undo step) |
| `references` | action (list, add, remove, select), path | references, active |
| `versions` | action (list, save, load, delete), name | versions, current |

`key` (dynamic-eq and ducker): the track the effect listens to, or "none". Effects with a key show it in the session.

Any change command (or a batch step) can carry `reason`: it's recorded with the change for the CLAUDE'S CHANGES
panel. `render` also takes `track` (that track alone, through its chain) and returns `loudness` (K-weighted).

Tracks are named by number (1 = top), id, or name (exact, or a unique part). Changing a result returns
`{result, session}`; `batch` returns `{results, session}`.
