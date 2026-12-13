"""Overlord MCP server: Fender Studio Pro control and mix analysis for Claude.

Run with `overlord` (or `python -m overlord`). Speaks MCP over stdio.
"""

from __future__ import annotations

import functools
import logging
import os
import sys
from typing import Annotated, Literal
from pathlib import Path

import anyio
from pydantic import Field

from . import __version__, analysis, cdlink, chainmatch, config, export, gainstage, mixflow, studio_app
from .mcu import BUTTONS, MASTER, MCUSurface
from .midi_port import MidiLink
from .mixer import Mixer

logging.basicConfig(stream=sys.stderr, level=logging.INFO, format="overlord %(levelname)s: %(message)s")
log = logging.getLogger("overlord")

INSTRUCTIONS = """\
CASTLE DANGER DAW (Castle Danger's own DAW): when it's open, use the daw_* tools.
They reach everything directly: no Mackie surface, no menus, no waiting for a
bounce. daw_session shows every track (number, name, level, pan, mute, solo)
and every clip (id, file, start/end in seconds). daw_add_stems puts files or a
folder in, one track each at 0:00 (in a project they're copied into its Audio folder;
daw_projects makes, lists and opens projects). daw_edit makes changes (one undo step per
call; give every change a "reason", it shows in the DAW's CLAUDE'S CHANGES panel
where the user keeps or rejects each one): move or nudge clips to line them up, set levels/pans/mutes/solos, set what's
on a track (role), and build each track's chain of separate effects (EQ, compressor,
gate, saturation, reverb, delay, chorus, flanger, phaser, dynamic EQ, ducker,
de-esser, resonance suppressor, transient shaper, multiband compressor, phase, stereo
width, level rider, noise removal; daw_effect_types lists their settings). The EQ has
high/low-pass, low/high shelves and four mid bands. The master has its own chain
(track "master" in daw_edit: glue compression, width with mono_below_hz for the low end);
set-master sets its level. Every mix ends at -6 dBFS true peak (headroom for a mastering
chain later): headroom does it, and daw_fill_chains ends with it. "align" lines up two
tracks recorded from the same source (a close drum and the overheads, two mics on one amp):
it finds the offset and polarity and sets a Phase effect. DI tracks (a dry recording before
the amp, e.g. "23_BassDI") are never part of the mix: keep them muted (daw_fill_chains mutes
them first and leaves them out). A de-esser
turns down "s" sounds only while they happen (listen = 1 plays only what it removes);
a resonance suppressor finds narrow peaks that ring out (fizz, honk, room notes)
and cuts them only while they stick out. Gain staging comes before any processing:
gain-stage gives every stem an input trim (first in its chain) so it reaches its effects
at -18 dBFS with peaks under -6, and the faders take the trims back so the balance holds;
daw_fill_chains starts with it for any track that isn't staged yet. A dynamic EQ or ducker can listen to another
track ("key"): guitars keyed to the lead vocal make room for it while it sings, the
bass keyed to the kick ducks under each hit. Every effect has a mix (0 dry .. 1 all effect), so no parallel
tracks; the chain runs before the track's level and pan. There is no mixer:
everything is on the tracks. To mix toward a reference: daw_references (add the
song), daw_fill_chains (plan; show it and ask; then apply), daw_render compare=true,
and run daw_fill_chains again to refine. daw_versions keeps takes to compare.
Crucible also mixes on its own (its MIX, REFINE and MASTER buttons; daw_stage presses
them): MIX runs every step and pass with no approvals and ends at -6 dBFS; the user then
makes their own changes; REFINE keeps those exactly as they are and fits the rest of the
mix around them; MASTER adds the mastering chain (-9 LUFS, true peak -1 dBFS) and exports
the master. When the user asks Crucible to mix, use daw_stage rather than daw_fill_chains.
daw_render
exports the mix (faster than real time) and measures it, or compares it to a
reference. daw_undo takes back your last change. The user watches the DAW while
you work: say what you changed and why, and make small moves (1-2 dB) and
re-render to check. Tracks: their number (1 = top) or name. Clips: id or name.

Overlord also runs the Castle Danger Mix System in Fender Studio Pro: it drives the
mixer through a virtual Mackie Control surface, drives Studio Pro's menus,
bounces the song, measures audio, and talks to the Mix System plugins over
Castle Danger Link. You cannot hear the audio: judge it with the analysis tools
and the user's ears.

The Mix System: Mix Bus last on the master bus (the brain, with its DYNAMIC EQ,
CLIPPER and GLUE built in), and on every track its track plugin: Vocals, Guitar, Drums,
Bass or Keys (each reads its ROLE from the track name). Mix Bus plans every
track's MIX FIT (tone), MIX TRIM (level), INPUT (gain staging) and dynamics.

Hands-off: mix_it (plan: one listening bounce, then the plan) -> show the
user the plan -> with their OK mix_it (apply: one APPLY sets gain staging,
levels on MIX TRIM, tone and dynamics; then export + REFINE until nothing is
left to move) -> report before/after. The faders stay the user's. Poll mix_status meanwhile. References live in
~/Music/Overlord/References (one subfolder per profile) or a folder the user names.

Fine-tuning: after the mix, polish_start -> the user (or you, with set_fader,
set_pan, set_plugin) fine-tunes by ear -> polish_changes -> polish. Mix Bus
keeps every move and plans the rest of the mix around them. There is no
"hands off" switch: POLISH is how the user keeps their own settings.

Step by step: mix_bus_report, and mix_bus_step 'next' (or prescribe, apply,
refine, update, polish) does exactly what Mix Bus's main button does. linked_plugins lists the
track plugins and Mix Bus's built-in stages; set_plugin sets a track plugin
(by track name) or Mix Bus's 'clipper' / 'glue'.

Manual mixing loop: get_mixer -> change faders/pan/knobs -> export_mixdown ->
compare_to_reference (or analyze_audio) -> adjust -> repeat. Make small moves
(1-2 dB) and re-measure. Tell the user what you changed and why.

- The surface shows 8 channels at a time ("strips"); tracks can be named and
  Overlord banks to them. Only tracks in Studio Pro's Remote Bank are reachable.
- Fader dB values are estimates until calibrate_fader has been run.
- Ask before recording, before exporting over a file the user cares about,
  and before menu commands that delete or overwrite. Suggest saving the song
  (press_keys cmd+s) before a big batch of changes.
- Studio Pro's display lags ~0.2 s; tools wait for it.
- In the normal 'pan' overview the display's bottom row shows each track's
  VOLUME, while the knobs pan each track. set_pan handles pan with a readout.
"""

Track = Annotated[str, Field(description="Track name as shown in Studio Pro (partial is fine), a strip number 1-8, or 'master'")]

mcp_server = None
surface: MCUSurface | None = None
mixer: Mixer | None = None
link: MidiLink | None = None
cd: cdlink.CDLink | None = None
mix_job: "mixflow.MixJob | None" = None


EXPECTED_ERRORS = (ValueError, LookupError, RuntimeError, OSError, TimeoutError, studio_app.AutomationError)


def _blocking(fn):
    """Run a tool body in a worker thread (keeps the server responsive) and turn
    expected failures into messages the model can read and act on."""
    from mcp.server.mcpserver.exceptions import ToolError

    @functools.wraps(fn)
    async def wrapper(*args, **kwargs):
        try:
            return await anyio.to_thread.run_sync(functools.partial(fn, *args, **kwargs))
        except EXPECTED_ERRORS as exc:
            raise ToolError(str(exc)) from exc
    return wrapper


def _need_surface() -> tuple[MCUSurface, Mixer]:
    if surface is None or mixer is None or link is None or link.midi_out is None:
        msg = link.error if link and link.error else "MIDI isn't connected"
        raise RuntimeError(f"{msg}. See overlord_status for setup help.")
    if not surface.state.host_seen:
        # Overlord may have (re)started after Studio Pro last drew the surface. Studio Pro
        # only sends on changes, so nudge it: toggling Pan twice makes it redraw.
        import time as _t
        for _ in range(2):
            surface.press_named("assign_pan")
            _t.sleep(0.25)
        end = _t.time() + 1.5
        while not surface.state.host_seen and _t.time() < end:
            _t.sleep(0.05)
        surface.wait_quiet(0.2, 1.5)
    if not surface.state.host_seen:
        raise RuntimeError(
            "Studio Pro hasn't talked to Overlord yet. In Studio Pro: Settings > External Devices > Add > "
            "Mackie > Control, with Receive From and Send To set to the Overlord port."
        )
    return surface, mixer


def build_server():
    from mcp.server.mcpserver import MCPServer

    app = MCPServer(name="overlord", title="Overlord", version=__version__, instructions=INSTRUCTIONS,
                    website_url="https://castledangermusic.com")

    # ------------------------------------------------------------- status
    @app.tool(description="Connection status: MIDI port, whether Studio Pro is talking, bounce folder, calibration.")
    @_blocking
    def overlord_status() -> dict:
        state = surface.state if surface else None
        warning = None
        if link and link.description.startswith("virtual"):
            names = link.ports().get("inputs", [])
            if sum(1 for n in names if n == link.description.split("'")[1]) > 1:
                warning = ("More than one Overlord is running (the Claude app can start one per window or "
                           "session), so Studio Pro may be connected to a different copy. Use the IAC buses "
                           "'Overlord In' / 'Overlord Out' (see README: Always-on MIDI); Overlord picks them up automatically.")
        return {
            "warning": warning,
            "version": __version__,
            "midi": link.description if link else None,
            "midi_error": link.error if link else None,
            "studio_pro_connected": bool(state and state.host_seen),
            "messages_from_studio_pro": state.messages_in if state else 0,
            "bounce_folder": str(config.bounce_dir()),
            "fader_calibrated": mixer.is_calibrated() if mixer else False,
            "settings_folder": str(config.data_dir()),
            "castle_danger_link": ("connected" if cd and cd.connected else (cd.last_error if cd else "off")),
            "castle_danger_plugins": len(cd.plugins()) if cd else 0,
            "castle_danger_daw": (cd.daw.extra if cd and cd.daw is not None else None),
        }

    @app.tool(description="List the MIDI inputs and outputs on this computer (to troubleshoot the connection).")
    @_blocking
    def midi_ports() -> dict:
        return link.ports() if link else {}

    @app.tool(description="Diagnostics: the most recent raw MIDI messages from and to Studio Pro (hex), with SysEx text decoded.")
    @_blocking
    def midi_log(count: Annotated[int, Field(ge=1, le=400)] = 60, direction: Literal["in", "out", "both"] = "in") -> dict:
        if surface is None:
            raise RuntimeError("not started")
        def fmt(entries):
            out = []
            for t, m in list(entries)[-count:]:
                row = {"t": round(t % 1000, 3), "hex": " ".join(f"{b:02X}" for b in m)}
                if m and m[0] == 0xF0 and len(m) > 7:
                    row["text"] = "".join(chr(b) if 32 <= b < 127 else "." for b in m[6:-1])
                out.append(row)
            return out
        res = {}
        if direction in ("in", "both"):
            res["from_studio_pro"] = fmt(surface.log_in)
        if direction in ("out", "both"):
            res["to_studio_pro"] = fmt(surface.log_out)
        return res

    # -------------------------------------------------------------- mixer
    @app.tool(description="The 8 channels currently on the surface: names, display values, fader positions/dB, mute/solo/arm/select, meters, plus the master fader.")
    @_blocking
    def get_mixer() -> dict:
        s, m = _need_surface()
        snap = s.snapshot()
        for st in snap["strips"]:
            st["fader_db"] = round(m.pos_to_db(st["fader"]), 2) if st["fader"] is not None else None
        if snap["master_fader"] is not None:
            snap["master_db"] = round(m.pos_to_db(snap["master_fader"]), 2)
        snap["knob_mode"] = m.knob_mode
        snap["db_is_estimate"] = not m.is_calibrated()
        return snap

    @app.tool(description="Set a track's fader. Give exactly one of db (absolute), change_db (relative), or position (0-1 raw).")
    @_blocking
    def set_fader(track: Track,
                  db: Annotated[float | None, Field(description="Target level in dB, e.g. -6")] = None,
                  change_db: Annotated[float | None, Field(description="Relative change in dB, e.g. -1.5")] = None,
                  position: Annotated[float | None, Field(ge=0, le=1, description="Raw fader position 0-1")] = None) -> dict:
        _, m = _need_surface()
        if sum(v is not None for v in (db, change_db, position)) != 1:
            raise ValueError("give exactly one of db, change_db, position")
        strip = m.resolve(track)
        m.check_moves_alone(strip)
        strip = m.resolve(track)   # the check may have banked away and back
        if position is not None:
            surface.set_fader(strip, position)
            surface.wait_quiet()
            return m.fader_info(strip)
        if change_db is not None:
            return m.nudge_fader_db(strip, change_db)
        return m.set_fader_db(strip, db)

    @app.tool(description="Set a track's pan: -100 hard left, 0 center, 100 hard right. Closes the loop on Studio Pro's pan readout.")
    @_blocking
    def set_pan(track: Track, pan: Annotated[float, Field(ge=-100, le=100)]) -> dict:
        _, m = _need_surface()
        strip = m.resolve(track)
        if strip == MASTER:
            raise ValueError("the master has no pan on the surface")
        return m.set_pan(strip, pan)

    @app.tool(description="Turn mute, solo, record-arm or select on/off for a track (omit 'on' to toggle).")
    @_blocking
    def set_switch(track: Track, switch: Literal["mute", "solo", "rec", "select"], on: bool | None = None) -> dict:
        _, m = _need_surface()
        strip = m.resolve(track)
        if strip == MASTER:
            raise ValueError("not available on the master")
        state = m.set_button(switch, strip, on)
        return {"track": m.names()[strip], "strip": strip + 1, switch: state}

    @app.tool(description=(
        "Choose what the 8 knobs control (Studio Pro's Mackie modes): "
        "pan = track overview (names + volumes on the display, knobs pan each track); "
        "pan_focus = the selected track's pan parameters; "
        "send = sends (press again to switch between the selected channel's sends and send slot 1-8 on all channels); "
        "plugin = Control Link (only parameters mapped in Studio Pro appear); "
        "track = selected track's settings; eq = bypass inserts 1-8 of the selected channel. "
        "Return to 'pan' when done so track names show again."))
    @_blocking
    def knob_mode(mode: Literal["pan", "pan_focus", "send", "plugin", "eq", "track"]) -> dict:
        s, m = _need_surface()
        m.set_knob_mode(mode)
        return {"knob_mode": mode, "view": m.view(), "names": s.lcd_cells(0), "values": s.lcd_cells(1)}

    @app.tool(description="Press a knob (strip 1-8): Studio Pro resets that parameter to its default (e.g. pan to center).")
    @_blocking
    def reset_knob(strip: Annotated[int, Field(ge=1, le=8)]) -> dict:
        import time as _t
        s, _ = _need_surface()
        t = _t.time()
        s.push_knob(strip - 1)
        s.wait_display(t, 1.0)
        return {"strip": strip, "name": s.lcd_cells(0)[strip - 1], "display": s.lcd_cells(1)[strip - 1]}

    @app.tool(description="Turn one knob (strip 1-8) by relative ticks; returns what the display shows afterwards.")
    @_blocking
    def turn_knob(strip: Annotated[int, Field(ge=1, le=8)], ticks: Annotated[int, Field(ge=-200, le=200)]) -> dict:
        import time as _t
        s, _ = _need_surface()
        t = _t.time()
        s.turn_knob(strip - 1, ticks)
        if ticks:
            s.wait_display(t, 1.0)
        return {"strip": strip, "name": s.lcd_cells(0)[strip - 1], "display": s.lcd_cells(1)[strip - 1]}

    @app.tool(description="Turn a knob until its display reads the target number (e.g. a plugin threshold of -18). Works for any knob mode whose display shows a number.")
    @_blocking
    def set_knob_value(strip: Annotated[int, Field(ge=1, le=8)], target: float,
                       tolerance: Annotated[float, Field(gt=0)] = 0.5) -> dict:
        _, m = _need_surface()
        return m.set_knob_to(strip - 1, target, tolerance=tolerance)

    @app.tool(description="Bank the surface to other channels: by 8 ('bank') or by 1 ('channel').")
    @_blocking
    def bank(direction: Literal["left", "right"], by: Literal["bank", "channel"] = "bank") -> dict:
        s, _ = _need_surface()
        s.press_named(f"{by}_{direction}")
        s.wait_quiet(0.2, 2.0)
        return {"names": s.lcd_cells(0)}

    @app.tool(description="Transport: play, stop, record, rewind, fast_forward, cycle (loop), click (metronome), marker.")
    @_blocking
    def transport(action: Literal["play", "stop", "record", "rewind", "fast_forward", "cycle", "click", "marker"]) -> dict:
        s, _ = _need_surface()
        s.press_named(action)
        return {"pressed": action}

    @app.tool(description="Press any Mackie Control button by name (see the list in the error if unsure), e.g. 'undo', 'save', 'f1', 'flip', 'name_value'.")
    @_blocking
    def press_button(name: str) -> dict:
        s, _ = _need_surface()
        if name not in BUTTONS:
            raise ValueError(f"unknown button. Options: {sorted(BUTTONS)}")
        s.press_named(name)
        s.wait_quiet()
        return {"pressed": name, "names": s.lcd_cells(0), "values": s.lcd_cells(1)}

    @app.tool(description="Make Studio Pro resend track names and fader positions to the surface.")
    @_blocking
    def refresh_surface() -> dict:
        s, m = _need_surface()
        m.refresh()
        return {"names": s.lcd_cells(0)}

    @app.tool(description="Save the fader curve so dB values match Studio Pro's mixer. points = [[position 0-1, dB shown in Studio Pro], ...], at least 3, ideally 8+ spread from bottom to top.")
    @_blocking
    def calibrate_fader(points: list[tuple[float, float]]) -> dict:
        if mixer is None:
            raise RuntimeError("not started")
        mixer.save_fader_curve(points)
        return {"saved_points": mixer.fader_curve()}

    # ------------------------------------------------- Castle Danger plugins
    @app.tool(description=(
        "List the Mix System plugins open in the DAW (via Castle Danger Link): Mix Bus and its built-in CLIPPER and GLUE, "
        "and every track plugin (Vocals, Guitar, Drums, Bass, Keys) with its track, ROLE and current settings in real "
        "units (under the names Mix Bus uses: input, trim, t1..t6 f/g/q, comp...). Also what the user has fine-tuned by ear "
        "since Mix Bus last set it (POLISH keeps those)."))
    @_blocking
    def linked_plugins(details: bool = True) -> dict:
        if cd is None:
            raise RuntimeError("Castle Danger Link is off")
        cd.refresh()
        peers = cd.plugins()
        out = {"connected": cd.connected, "plugins": [p.summary(details) for p in peers],
               "note": None if peers else (cd.last_error or "no Mix System plugins are open")}
        if any(p.kind == "master" for p in peers):
            try:
                rep = cd.master_report()
                out["mix_bus_built_in"] = rep.get("built_in")
                out["fine_tuning"] = rep.get("fine_tuning")
            except (LookupError, RuntimeError, TimeoutError) as e:
                out["mix_bus_note"] = str(e)
        return out

    @app.tool(description=(
        "Change a Mix System plugin's settings, exactly as if its knobs were turned (undo and automation work). "
        "target: a track name (its track plugin), 'clipper' or 'glue' (Mix Bus's built-in stages), or an id from "
        "linked_plugins. params: {control: value in real units}. Track plugins (Vocals, Guitar, Drums, Bass, Keys) take "
        "Mix Bus's names: input -24..24 dB (gain staging), trim -24..12 dB (MIX TRIM), toneOn 0/1 + t1..t6 f/g/q "
        "(MIX FIT bands: t1g -12..12 dB, t1f Hz, t1q 0.3-6), comp 0-100 % with compOn 1 (Vocals: LEVELER, Guitar/Drums: "
        "GLUE, Bass: SQUEEZE), Vocals deess 0-100 + deessOn/deessHz, Drums transAtk/transSus -100..100 with transOn 1; "
        "plus any of the plugin's own controls by their ids (linked_plugins lists them). clipper / glue: the controls "
        "mix_bus_report's built_in lists (e.g. glue outputDb, saturation, ceiling; clipper ceilingDb, mix). "
        "Ask the user before changing their plugins, and say what you changed."))
    @_blocking
    def set_plugin(target: str, params: dict[str, float], note: str = "") -> dict:
        if cd is None:
            raise RuntimeError("Castle Danger Link is off")
        if not params:
            raise ValueError("give at least one parameter")
        if target.strip().lower() in cdlink.STAGES:
            res = cd.master_command("set-stage", stage=target.strip().lower(), params=params, timeout=10.0)
            if not res["ok"]:
                raise ValueError(res.get("error") or "Mix Bus refused it")
            return {"plugin": "Mix Bus " + target.strip().upper(), "now": (res["report"].get("built_in") or {}).get(target.strip().lower())}
        return cd.set_params(target, params, note=note or "Set by Overlord")

    @app.tool(description=(
        "GAIN STAGE on its own (Mix Bus already stages every track's INPUT as part of each plan and APPLY, so mix_it "
        "doesn't need this): every track reaches its plugins at an even level, using its track plugin's INPUT gain "
        "(plain gain, no change to the sound). Each track plugin measures its raw recording before INPUT; sustained parts are "
        "staged to target_db average (default -18 dBFS), drums (role Kick/Snare/Drums) by their hits to drum_hits_db "
        "(default -10 dBFS peak), and no track's loudest peak goes above -3 dBFS. The track plugins must have heard the song "
        "(play it through or bounce it). Afterwards it changes the balance. The track plugin should be in each track's first insert slot. apply=false shows the plan; apply=true sets "
        "INPUT on every track plugin in it. Show the plan and get the user's OK before apply=true."))
    @_blocking
    def gain_stage(apply: bool = False, target_db: float = gainstage.TARGET_DB,
                   drum_hits_db: float = gainstage.DRUM_HITS_DB) -> dict:
        if cd is None:
            raise RuntimeError("Castle Danger Link is off")
        servants = gainstage.servants_from_link(cd)
        if not servants:
            raise RuntimeError("no track plugins (Vocals, Guitar, Drums, Bass, Keys) are reporting on Castle Danger Link")
        result = gainstage.plan(servants, target_db, drum_hits_db)
        if apply:
            done, failed = [], []
            for m in result["moves"]:
                try:
                    r = cd.set_params(m["id"], {"input": m["input_db"]}, note="GAIN STAGE by Overlord")
                    (done if "input" in r.get("changed", []) else failed).append(
                        {"track": m["track"], "input_db": m["input_db"], **({"note": r["note"]} if r.get("note") else {})})
                except Exception as e:  # keep going: one stuck plugin shouldn't stop the rest
                    failed.append({"track": m["track"], "error": str(e)})
            result["applied"] = done
            if failed:
                result["not_applied"] = failed
            result["next"] = ("Play the song through (or bounce) so Mix Bus and the track plugins hear the staged tracks, "
                              "then PRESCRIBE / mix_it.")
        return result

    @app.tool(description=(
        "Mix Bus's report: stage and next step (PLAY YOUR SONG / PRESCRIBE / APPLY / REFINE / UPDATE / POLISH), the "
        "genre or profile it compares with, score and FIX/CHECK/GOOD items, measurements, the prescription (the master "
        "bus chain, every track plan with reasons, the fader BALANCE), built_in (its CLIPPER and GLUE settings), "
        "track_plugins (each track's plugin, ROLE, what it heard, INPUT and MIX TRIM), fine_tuning (what the user moved "
        "by ear since Mix Bus set it), polish_locks and the change log. Set brief=false for every measurement."))
    @_blocking
    def mix_bus_report(brief: bool = True) -> dict:
        if cd is None:
            raise RuntimeError("Castle Danger Link is off")
        rep = cd.master_report()
        if brief:
            rep.pop("genres", None)
            for k in ("heard", "heard_after"):
                if isinstance(rep.get(k), dict):
                    rep[k] = {x: v for x, v in rep[k].items() if x not in ("swing", "levelSwing", "swingSpread", "analyzerVersion")}
            if isinstance(rep.get("prescription"), dict):
                rep["prescription"].pop("made_from", None)
        return rep

    @app.tool(description=(
        "Run one of Mix Bus's steps exactly like its buttons. next: whatever comes next (the step its main button "
        "shows: PRESCRIBE, UPDATE, APPLY, REFINE or POLISH). Or by name: prescribe (needs 20+ s of the song played with the track "
        "plugins listening), apply (sends the prescription to every plugin), refine (after a play-through), update "
        "(plugins added or removed since the prescription), polish (keeps every control the user moved by ear and plans "
        "the rest around them; after a play-through), measure-again, start-over (every Mix System plugin back to neutral!), "
        "genre (value: genre or profile name, or auto), output (value -6 or -1), listen (value on/off). apply, refine, "
        "update, polish and start-over change the user's plugins: get the user's OK first, then report what changed and "
        "why from the result."))
    @_blocking
    def mix_bus_step(command: Literal["next", "prescribe", "update", "apply", "refine", "polish", "measure-again", "start-over", "genre", "output", "listen"],
                     value: str = "") -> dict:
        if cd is None:
            raise RuntimeError("Castle Danger Link is off")
        res = cd.master_command(command, value)
        rep = res.get("report") or {}
        res["report"] = {k: rep.get(k) for k in ("stage", "next_step", "compared_with", "update_pending", "output", "genre_choice",
                                                 "fine_tuning", "polish_locks", "what_i_changed") if k in rep}
        if isinstance(rep.get("report"), dict):
            res["report"]["score"] = rep["report"].get("score")
        if isinstance(rep.get("report_after"), dict):
            res["report"]["score_after"] = rep["report_after"].get("score")
        return res

    @app.tool(description=(
        "Mix the song with the Mix System in one go (runs in the background; poll mix_status). "
        "step 'plan': first syncs every subfolder of ~/Music/Overlord/References into a profile in Mix Bus "
        "named after it (new songs added, all measured), then aims at profile_name (any existing profile, any "
        "case; with several and no profile_name it stops and lists them, so ask the user which). It stops, "
        "changing nothing, if Mix Bus doesn't take that profile. Songs loose in References (no subfolders) "
        "make 'Overlord References'. Then it runs START OVER (every Mix System plugin to pass-through), "
        "exports once so Mix Bus and the track plugins hear the song, PRESCRIBEs, and compares the bounce to the "
        "references. Then it waits: show the user the plan. step 'apply' (only with the user's OK): one APPLY sets "
        "every track's gain staging (INPUT), level (MIX TRIM), tone and dynamics and the master bus (the faders stay "
        "the user's), then exports and REFINEs until nothing's left to move (at most twice; the last export is the "
        "final mix), and compares before/after with the references. Calling mix_it is the user's go-ahead for "
        "START OVER: confirm with them first that they want the Mix System to remix this song."))
    @_blocking
    def mix_it(step: Literal["plan", "apply"] = "plan", references_folder: str | None = None,
               profile_name: str | None = None) -> dict:
        return _job().start(step, references_folder, profile_name)

    def _job():
        global mix_job
        if cd is None:
            raise RuntimeError("Castle Danger Link is off")
        if mix_job is None:
            def snapshot():
                _, mx = _need_surface()
                return mx.snapshot()
            class _Transport:
                def leds(self):
                    s, _ = _need_surface()
                    return dict(s.state.leds)
                def press(self, name):
                    s, _ = _need_surface()
                    s.press_named(name)
                def to_zero(self):
                    studio_app.click_menu(["Transport", "Return to Zero"])
                def master_db(self):
                    s, mx = _need_surface()
                    pos = mx.fader_position(MASTER)
                    if pos is None:   # not heard since Overlord started: ask Studio Pro where it is
                        s.ask_fader(MASTER)
                        s.wait_quiet(0.3, 2.0)
                        pos = mx.fader_position(MASTER)
                    return None if pos is None else mx.pos_to_db(pos)
                def set_master_db(self, db):
                    _, mx = _need_surface()
                    mx.set_fader_db(MASTER, db)
            mix_job = mixflow.MixJob(cd, None, snapshot, _Transport())   # levels go on MIX TRIM: no fader moves
        return mix_job

    @app.tool(description=(
        "POLISH, step 1 (after mix_it is done): snapshot every fader and pan (Mix Bus itself keeps track of the plugin "
        "settings it set). Then the user fine-tunes by ear (or asks you to: set_fader, set_pan, set_plugin), e.g. "
        "vocals up a little, an instrument back, more Glue saturation, a pan wider. Changes nothing."))
    @_blocking
    def polish_start() -> dict:
        return _job().polish_start()

    @app.tool(description=(
        "POLISH, step 2: what the user fine-tuned: fader and pan moves since polish_start, and every plugin control "
        "moved since Mix Bus last set it (Mix Bus's fine_tuning). Read-only: show it to the user before running polish."))
    @_blocking
    def polish_changes() -> dict:
        job = _job()
        if not job._load_polish():
            raise RuntimeError("no POLISH snapshot for this song: run polish_start first")
        return job.polish_diff()

    @app.tool(description=(
        "POLISH, step 3 (runs in the background; poll mix_status): Mix Bus hears the polished mix, keeps every move the "
        "user made (plugin controls, plus the levels and stereo their fader and pan moves set), plans everything else "
        "around them to bring the mix back to the reference, REFINE, final export and the compare. Changes the user's "
        "plugins: get their OK first."))
    @_blocking
    def polish() -> dict:
        return _job().start("polish", None, None)

    @app.tool(description="Progress and result of mix_it. Poll every 20-30 s while state is 'running'.")
    @_blocking
    def mix_status() -> dict:
        if mix_job is None:
            return {"state": "idle"}
        return mix_job.status()

    @app.tool(description=(
        "Make (or add to) one of Mix Bus's MY PROFILES from songs on this computer: Mix Bus links them into "
        "its profile folder and measures them in the background (a few seconds a song)."))
    @_blocking
    def make_profile(name: str, song_paths: list[str]) -> dict:
        if cd is None:
            raise RuntimeError("Castle Danger Link is off")
        from pathlib import Path as _P
        paths = [str(_P(p).expanduser().resolve()) for p in song_paths]
        res = cd.master_command("make-profile", name, songs=paths)
        mine = (res.get("report") or {}).get("my_profiles", [])
        return {"ok": res["ok"], "note": res.get("error"), "my_profiles": mine,
                "next": "Measuring takes a few seconds a song: check mix_bus_report's my_profiles, then mix_bus_step genre <name>."}

    # ---------------------------------------------------- Studio Pro app
    @app.tool(description="Diagnostics: list what macOS can see in Studio Pro's front window (each control's role, "
                          "name, description and value, and the window's document path if it has one). Read-only.")
    @_blocking
    def inspect_window(limit: Annotated[int, Field(ge=10, le=2000)] = 400) -> dict:
        return studio_app.inspect_front_window(limit)

    @app.tool(description="List a Studio Pro menu's items, e.g. ['Song'] or ['Song','Export']. Empty list returns the menu bar.")
    @_blocking
    def list_menu(path: list[str] | None = None) -> dict:
        if not path:
            return {"menu_bar": studio_app.menu_bar()}
        resolved = studio_app.resolve_menu_path(path)
        return {"menu": resolved, "items": studio_app.menu_items(resolved)}

    @app.tool(description="Click a Studio Pro menu command, e.g. ['Edit','Undo'] or ['Song','Export Mixdown']. Matching is loose.")
    @_blocking
    def click_menu(path: list[str]) -> dict:
        return {"clicked": studio_app.click_menu(path)}

    @app.tool(description="Send a keyboard shortcut to Studio Pro, e.g. 'cmd+s', 'space', 'return', 'escape', 'shift+cmd+e'.")
    @_blocking
    def press_keys(combo: str) -> dict:
        return {"pressed": studio_app.key(combo), "windows": studio_app.windows()}

    # -------------------------------------------------------- bounce & measure
    @app.tool(description="Bounce the song (Session > Export Mixdown, confirms the dialog) and wait for the file in the bounce folder. Returns the file and a quick analysis.")
    @_blocking
    def export_mixdown(timeout_s: Annotated[int, Field(ge=10, le=3600)] = 900, analyze: bool = True) -> dict:
        out = export.export("mixdown", timeout=timeout_s)
        if analyze and out["files"]:
            rep = analysis.analyze_file(out["files"][-1])
            out["analysis"] = {k: rep[k] for k in ("loudness", "peaks", "dynamics", "notes")}
        return out

    @app.tool(description="Export stems (Session > Export Stems, confirms the dialog) and wait for the files.")
    @_blocking
    def export_stems(timeout_s: Annotated[int, Field(ge=10, le=3600)] = 1800) -> dict:
        return export.export("stems", timeout=timeout_s)

    @app.tool(description="Newest audio files in the bounce folder and in Studio Pro's export folder.")
    @_blocking
    def list_bounces(limit: Annotated[int, Field(ge=1, le=200)] = 20) -> dict:
        known = export.studio_export_dir()
        return {"folder": str(config.bounce_dir()), "studio_export_folder": str(known) if known else None,
                "files": export.list_bounces(limit)}

    @app.tool(description="The folder Studio Pro's Export Mixdown dialog saves to. Overlord learns it by "
                          "itself the first time it finds a bounce there; set it here to tell it up front, or "
                          "clear=True to forget it. Bounces found there are used where they are.")
    @_blocking
    def export_folder(path: str | None = None, clear: bool = False) -> dict:
        if clear:
            export.set_studio_export_dir(None)
        elif path:
            p = Path(path).expanduser()
            try:
                os.listdir(p)
            except FileNotFoundError:
                raise ValueError(f"{p} doesn't exist (is the drive plugged in, or the share mounted?)") from None
            except NotADirectoryError:
                raise ValueError(f"{p} is a file, not a folder") from None
            except PermissionError:
                raise ValueError(f"macOS won't let Overlord read {p}. Give Claude access: System Settings > Privacy & "
                                 "Security > Full Disk Access (or Files & Folders > Removable / Network Volumes), "
                                 "then quit and reopen Claude.") from None
            export.set_studio_export_dir(p)
        known = export.studio_export_dir()
        return {"studio_export_folder": str(known) if known else None, "bounce_folder": str(config.bounce_dir())}

    @app.tool(description="Measure an audio file: loudness (LUFS, range), true peak, clipping, dynamics, tonal balance by band, stereo width/phase, plus plain-language notes. Omit path for the newest bounce.")
    @_blocking
    def analyze_audio(path: str | None = None) -> dict:
        target = path or export.latest_bounce()
        if not target:
            raise FileNotFoundError("no path given and the bounce folder is empty")
        return analysis.analyze_file(target)

    @app.tool(description="Compare a mix to a reference song, loudness-matched: tonal balance differences per band and third-octave, loudness, dynamics and width deltas, with notes. Omit mix_path for the newest bounce.")
    @_blocking
    def compare_to_reference(reference_path: str, mix_path: str | None = None) -> dict:
        target = mix_path or export.latest_bounce()
        if not target:
            raise FileNotFoundError("no mix_path given and the bounce folder is empty")
        return analysis.compare(target, reference_path)

    # ------------------------------------------------------- CDMC Crucible
    def _daw(command: str, timeout: float = 30.0, **args) -> dict:
        if cd is None:
            raise RuntimeError("Castle Danger Link is off")
        return cd.daw_command(command, timeout=timeout, **{k: v for k, v in args.items() if v is not None})

    @app.tool(description="CDMC Crucible: the whole session. Tracks (number, id, name, role, volume_db, pan, mute, solo, heard) "
                          "with their chain of effects (number, type, on, mix, settings) and their clips (id, name, file, start, end, "
                          "length in seconds), the playhead, whether it's playing, the session file and length.")
    @_blocking
    def daw_session() -> dict:
        return _daw("session")

    @app.tool(description="CDMC Crucible: add stems. Each audio file (WAV, AIFF, FLAC, MP3, OGG; folders are opened) gets "
                          "its own new track, named after the file, starting at `start` seconds (0 = 0:00, the usual for stems).")
    @_blocking
    def daw_add_stems(paths: Annotated[list[str], Field(description="Audio files and/or folders (~ is fine)")],
                      start: Annotated[float, Field(ge=0)] = 0.0) -> dict:
        return _daw("add-stems", paths=paths, start=start)

    @app.tool(description=(
        "CDMC Crucible: change the session. `changes` run in order as ONE undo step. Each is {command, ...}:\n"
        "- move-clip {clip, start}  (seconds; clip = id or name, or give track for a track's only clip)\n"
        "- nudge-clip {clip, ms}  (or seconds; negative = earlier)\n"
        "- clip-to-track {clip, track}\n"
        "- set-track {track, volume_db | change_db, pan (-1 left..1 right), mute, solo, name, role}\n"
        "- add-effect {track, type, position (1 = first; default last), settings {name: value}, mix, on, key}\n"
        "- set-effect {track, effect, settings {name: value}, mix, on, key}\n"
        "key (dynamic-eq and ducker only) = the track it listens to, or \"none\": a dynamic-eq on a guitar keyed to the "
        "lead vocal cuts its bands only while the vocal sings; a ducker on the bass keyed to the kick dips the bass's low end on "
        "each hit.\n"
        "de-esser settings: freq_hz, amount_db (most cut), threshold_db (sensitivity), release_ms, listen. "
        "resonance settings: depth_db, sensitivity_db, sharpness (Q), speed_ms, low_hz, high_hz.\n"
        "track \"master\" in add-effect / set-effect / remove-effect / move-effect works on the master's chain.\n"
        "- set-master {volume_db | change_db}: the master level\n"
        "- headroom {peak_db (-6)}: renders the mix and sets the master level so its true peak lands there; the last step of a mix\n"
        "- align {track, to, max_ms (10)}: lines `track` up with `to` (same source, different mics): delay and polarity on a Phase effect\n"
        "transient: attack_db, sustain_db, speed_ms. multiband: low_hz, high_hz, then low_/mid_/high_ threshold_db, ratio, gain_db, "
        "attack_ms, release_ms. phase: invert (0/1), delay_ms. width: width (%), mono_below_hz (0 off). rider: target_db, range_db, "
        "speed_ms, gate_db. denoise: hum (0 off, 1 = 50 Hz, 2 = 60 Hz), hiss_db, sensitivity_db. eq also has mid3_/mid4_ hz, db, q.\n"
        "- gain-stage {tracks (default all), target_db (-18), peak_ceiling_db (-6), keep_balance (true)}: each stem's input trim "
        "set from its measured level so every chain is hit evenly; the faders take the trims back. Do this before setting effects.\n"
        "- move-effect {track, effect, position}, remove-effect {track, effect}\n"
        "effect = its number in the track's chain (1 = first), its type if there's only one, or its id. "
        "Types and their settings: daw_effect_types.\n"
        "- add-clip {track, path, start}  (one file onto an existing track)\n"
        "- add-stems {paths, start}\n"
        "- delete-clip {clip}, delete-track {track}\n"
        "track = its number (1 = top), name (a part is fine if it's unique) or id. Returns each result and the session."))
    @_blocking
    def daw_edit(changes: Annotated[list[dict], Field(description="e.g. [{\"command\": \"set-track\", \"track\": \"Bass\", \"change_db\": -1.5}]")]) -> dict:
        if not changes:
            raise ValueError("give at least one change")
        return _daw("batch", steps=changes)

    @app.tool(description="CDMC Crucible: every effect type with its settings (name, label, min, max, default, unit), "
                          "and the track roles (what can be on a track: Lead Vocal, Rhythm Guitar, Kick...).")
    @_blocking
    def daw_effect_types() -> dict:
        return _daw("effect-types")

    @app.tool(description="CDMC Crucible: take back your last daw_edit (or the user's last change), or put it back with redo=true.")
    @_blocking
    def daw_undo(redo: bool = False) -> dict:
        return _daw("redo" if redo else "undo")

    @app.tool(description="CDMC Crucible: play, stop, 'start' (stop and back to 0:00), or move the playhead (position, seconds).")
    @_blocking
    def daw_transport(action: Literal["play", "stop", "start", "position"] = "position",
                      position: Annotated[float | None, Field(ge=0)] = None) -> dict:
        return _daw("transport", action=action, position=position)

    @app.tool(description="CDMC Crucible: export the mix (every track as heard: levels, pans, mutes, solos, chains; reverb "
                          "and delay tails included) to a WAV, faster than real time, and measure it. compare=true compares it "
                          "to the session's reference (or reference_path), loudness-matched. track = render that one track "
                          "alone, through its chain. Without path it goes to the bounce folder.")
    @_blocking
    def daw_render(path: str | None = None, compare: bool = False, reference_path: str | None = None, analyze: bool = True,
                   track: str | int | None = None, bits: Literal[16, 24, 32] = 24) -> dict:
        r = _daw("render", timeout=600.0, path=path, bits=bits, track=track)
        out = {"render": r}
        ref = reference_path
        if compare and not ref:
            ref = _daw("session").get("active_reference") or None
            if not ref:
                raise ValueError("the session has no reference song: add one with daw_references, or give reference_path")
        if ref:
            out["comparison"] = analysis.compare(r["path"], ref)
        elif analyze:
            out["analysis"] = analysis.analyze_file(r["path"])
        return out

    @app.tool(description=(
        "CDMC Crucible: fill each track's chain so the mix moves toward the reference. Renders the mix and each track "
        "alone, compares the mix to the reference (tone band by band, dynamics, width), and works out the changes: a "
        "starting chain for what's on each track (its role), EQ moves on the tracks that carry each band that's off, "
        "compression from the dynamics, and pans for double-tracked rhythm guitars when the reference is wider. "
        "apply=false (default) returns the plan with a reason for every change: show the user and ask. apply=true sends "
        "it as one step; each change then waits in the DAW's CLAUDE'S CHANGES panel, where the user keeps or rejects it "
        "on its own. Run it again after a render to refine: moves are partial (about 70%, at most 6 dB a pass)."))
    @_blocking
    def daw_fill_chains(reference_path: str | None = None, apply: bool = False) -> dict:
        return chainmatch.fill(lambda command, **args: _daw(command, timeout=600.0, **args), reference_path, apply)

    @app.tool(description=(
        "CDMC Crucible's own mix engine, the buttons under its header. action mix: mutes DI tracks, lines up the drums, "
        "gain stages, builds chains, then works in passes (balance, tone, dynamics, pans) toward the active reference until "
        "it stops getting closer, ending at -6 dBFS true peak; nothing waits for approval. refine: after the user's own "
        "changes, keeps whatever they changed exactly as they left it and fits the rest around it. master: the mastering "
        "chain (tone, glue, limiter) to -9 LUFS with the true peak at -1 dBFS, then exports the master to Bounces. "
        "status: what it's doing, the stage, and the report of what it did and why. wait=true returns when it's done "
        "(minutes on a long song); otherwise it starts and you can poll status."))
    @_blocking
    def daw_stage(action: Literal["mix", "refine", "master", "status"] = "status", wait: bool = False) -> dict:
        if action == "status":
            return _daw("mix-status")
        return _daw(action, timeout=3600.0 if wait else 30.0, wait=wait)

    @app.tool(description="CDMC Crucible: Claude's changes, each with its reason and status (pending, kept, rejected). "
                          "action=keep or reject with change = its id or \"all\". Reject takes back just that change. "
                          "The user does this in the DAW too; only reject when they ask.")
    @_blocking
    def daw_changes(action: Literal["list", "keep", "reject"] = "list", change: str | int | None = None) -> dict:
        if action == "list":
            return _daw("changes")
        return _daw(action, change=str(change) if change is not None else ("all" if action == "keep" else None))

    @app.tool(description="CDMC Crucible: the session's reference songs (never part of the mix). action=add (a file or a "
                          "folder), remove, select (makes it the active one, used by daw_render compare and daw_fill_chains), "
                          "or list. The user switches between the mix and the reference with R in the DAW, loudness-matched.")
    @_blocking
    def daw_references(action: Literal["list", "add", "remove", "select"] = "list", path: str | None = None) -> dict:
        return _daw("references", action=action, path=path)

    @app.tool(description="CDMC Crucible: mix versions, whole snapshots of the session kept in it. action=save (name), load "
                          "(name; switches the session to it), delete, list. Make two or three takes (e.g. \"drier\", "
                          "\"wetter\") as versions so the user can pick by ear; tell them the names.")
    @_blocking
    def daw_versions(action: Literal["list", "save", "load", "delete"] = "list", name: str | None = None) -> dict:
        return _daw("versions", action=action, name=name)

    @app.tool(description="CDMC Crucible: a new empty (untitled) session, open a .crucible project or older .cdsession file, or "
                          "save (path optional once it has a file). For projects use daw_projects. "
                          "Ask before new or open if the session has unsaved changes (daw_session 'saved').")
    @_blocking
    def daw_file(action: Literal["new", "open", "save"], path: str | None = None) -> dict:
        if action == "open" and not path:
            raise ValueError("give the path of a .crucible or .cdsession to open")
        return _daw(action, path=path)

    @app.tool(description="CDMC Crucible projects. A project is a folder: <Name>/<Name>.crucible, Audio/ (the stems, copied in), "
                          "References/, Bounces/ (exports and daw_render output). action=list (the Projects screen: name, path, "
                          "changed, tracks, last export, and the default location), new (name, location optional, copy_audio "
                          "default true; makes the folder and opens it empty: then daw_add_stems), open (name or path from the list), "
                          "save_as (name, location: turns the open session into a project, copying its stems and references in). "
                          "Ask the user for the name and where to keep it before new or save_as; ask before open if there are "
                          "unsaved changes.")
    @_blocking
    def daw_projects(action: Literal["list", "new", "open", "save_as"] = "list", name: str | None = None,
                     location: str | None = None, copy_audio: bool = True, path: str | None = None) -> dict:
        if action == "list":
            return _daw("projects")
        if action == "open":
            if not (name or path):
                raise ValueError("give the project's name (from action=list) or its path")
            return _daw("open-project", name=name or path)
        if not name:
            raise ValueError("give the project a name")
        if action == "new":
            return _daw("new-project", name=name, location=location, copy_audio=copy_audio)
        return _daw("save-as-project", name=name, location=location)

    @app.tool(description="Analyze a folder of stems: each stem's loudness and peak, its level relative to the sum, its main frequency band, and which stems compete in the same band.")
    @_blocking
    def analyze_stems(folder: str) -> dict:
        return analysis.analyze_stems(folder)

    return app


def main() -> None:
    global surface, mixer, link, mcp_server

    def outgoing(msg):
        if link is not None:
            link.send(msg)

    surface = MCUSurface(outgoing)
    link = MidiLink(surface.handle)
    link.open()
    mixer = Mixer(surface)
    if link.midi_out is not None:
        try:
            surface.enable_meters()
        except Exception:
            log.exception("enabling meters failed")
    log.info("bounce folder: %s", config.bounce_dir())
    global cd
    cd = cdlink.CDLink()
    cd.start()
    mcp_server = build_server()
    try:
        mcp_server.run("stdio")
    finally:
        link.close()
        cd.stop()


if __name__ == "__main__":
    main()
