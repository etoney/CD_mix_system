"""mix_it: the whole Mix System loop as one job, with one approval in the middle.

    plan   1. check: Studio Pro, The Master (1.19+), the Servants, the master bus
           2. references folder -> a My Profiles profile in The Master (measured), and aim at it
           3. START OVER (every Mix System plugin to pass-through, measurements cleared)
           4. listen: an offline export (The Master and every Servant measure the bounce as it renders)
           5. PRESCRIBE, compare the bounce to the references -> the plan, for the user to approve
    apply  6. BALANCE: the level moves on the track faders first (visible in the mixer), then
              APPLY, export (The Master hears the result), REFINE, final export
           7. compare the final bounce to the references, before vs after
    polish (after the mix, Overlord only)
           polish_start: a snapshot of every fader, pan and Mix System plugin setting
           (you fine-tune by ear: faders, pans, Afterlife send, any plugin control)
           polish: the differences become locks The Master never changes; it listens again, plans
              the rest around your moves (UPDATE), REFINE, final export, compare to the references

Runs on a background thread; mix_status() reports progress and the result.
"""

from __future__ import annotations

import json
import threading
import time
import traceback
from pathlib import Path

from . import analysis, config, export, gainstage
from .audio_io import AUDIO_EXTENSIONS
from .cdlink import CDLink

DEFAULT_REFS = Path.home() / "Music" / "Overlord" / "References"
# The listening pass comes before the balance, so the raw sum of every track can run over 0 dBFS and
# Studio Pro stops on its clip dialog. The main fader comes after the master-bus plugins in Studio Pro,
# so pulling it down keeps the bounce clean while The Master, Cutthroat and Dominatrix still hear the
# whole mix at full level. It goes back as soon as the bounce is done.
LISTEN_PULL_DB = 12.0


class MixJob:
    def __init__(self, cd: CDLink, balance=None, snapshot=None, transport=None):
        self.cd = cd
        self.transport = transport      # object with leds(), press(name), to_zero(); None = no surface
        self.balance = balance          # callable([{track, fader_change_db}]) -> {moved, faders, skipped}; None = no surface
        self.snapshot = snapshot        # callable() -> {track: {fader_db, pan_ring}} from the control surface; None = no surface
        self.lock = threading.Lock()
        self.thread: threading.Thread | None = None
        self.state = "idle"          # idle | running | waiting_for_approval | done | failed
        self.phase = ""
        self.log: list[str] = []
        self.result: dict = {}
        self.error: str | None = None
        self.refs: list[Path] = []
        self.before_bounce: str | None = None

    # ----------------------------------------------------------------- public
    def start(self, phase: str, references: str | None, profile: str | None) -> dict:
        with self.lock:
            if self.state == "running":
                raise RuntimeError("mix_it is already running: check mix_status")
            if phase == "apply" and self.state != "waiting_for_approval":
                raise RuntimeError("nothing to apply: run mix_it with step 'plan' first")
            if phase == "polish" and not self._load_polish():
                raise RuntimeError("no POLISH snapshot yet: run polish_start right after the mix, then fine-tune, then polish")
            self.state, self.phase, self.error = "running", phase, None
            if phase in ("plan", "polish", "gain-stage"):
                self.log, self.result = [], {}
        target = {"plan": self._plan, "apply": self._apply, "polish": self._polish, "gain-stage": self._gain_listen}[phase]
        args = (references, profile) if phase == "plan" else ()
        self.thread = threading.Thread(target=self._guard, args=(target, *args), daemon=True)
        self.thread.start()
        return self.status()

    def status(self) -> dict:
        with self.lock:
            out = {"state": self.state, "step": self.phase, "progress": self.log[-12:]}
            if self.state == "running" and self.thread is not None:   # where it's waiting, if it seems stuck
                import sys, traceback as _tb
                frame = sys._current_frames().get(self.thread.ident)
                if frame is not None:
                    out["at"] = [f"{Path(f.filename).name}:{f.lineno} {f.name}" for f in _tb.extract_stack(frame)[-4:]]
            if self.error:
                out["error"] = self.error
            if self.state in ("waiting_for_approval", "done"):
                out["result"] = self.result
            return out

    # ------------------------------------------------------------ gain stage
    PLAY_LED, LOOP_LED = 0x5E, 0x56

    def _gain_listen(self, target_db: float = gainstage.TARGET_DB, drum_hits_db: float = gainstage.DRUM_HITS_DB) -> None:
        """Play the song once from the top (no export, so no clip warning) while every Servant measures its
        raw recording, then work out the GAIN STAGE plan. Nothing is changed: apply it with gain_stage."""
        t = self.transport
        if t is None:
            raise RuntimeError("playing the song needs the control surface (Overlord's MIDI ports)")
        secs = export.song_audio_seconds(export.song_dir())
        if not secs:
            raise RuntimeError("couldn't tell how long the song is (no recorded audio in its Media folder): "
                               "play it through yourself, then run gain_stage")
        servants = [p for p in self.cd.plugins() if p.kind == "servant"]
        if not servants:
            raise RuntimeError("no Servants are reporting on Castle Danger Link")
        leds = t.leds()
        if leds.get(self.PLAY_LED):
            t.press("stop"); time.sleep(0.5)
        loop_was_on = bool(leds.get(self.LOOP_LED))
        if loop_was_on:   # a loop would play one part over and over instead of the whole song
            t.press("cycle"); time.sleep(0.3)
        for p in servants:
            self.cd.send({"type": "measure-reset"}, to=p.id)
        t.to_zero(); time.sleep(0.4)
        self._say(f"playing the song from the top ({secs:.0f} s) while {len(servants)} Servants listen")
        t.press("play")
        try:
            end, nxt = time.time() + secs + 3.0, time.time() + 30
            while time.time() < end:
                time.sleep(0.5)
                if time.time() >= nxt:
                    nxt += 30
                    self._say(f"  {max(0, end - time.time()):.0f} s to go")
        finally:
            t.press("stop"); time.sleep(0.4)
            t.to_zero()
            if loop_was_on:
                t.press("cycle")
        time.sleep(1.0)   # the Servants' last status
        plan = gainstage.plan(gainstage.servants_from_link(self.cd), target_db, drum_hits_db)
        self._say(f"heard it: {len(plan['moves'])} tracks to stage, {len(plan['skipped'])} left as they are")
        with self.lock:
            self.result = {"plan": plan, "next": "Show the plan to the user; with their OK run gain_stage(apply=true)."}
            self.state = "done"

    # ----------------------------------------------------------------- polish
    @staticmethod
    def _polish_path() -> Path:
        return config.data_dir() / "polish.json"

    def _plugin_settings(self) -> dict:
        """kind|track -> settings of every linked Mix System plugin (The Master itself left out)."""
        self.cd.refresh()
        out = {}
        for p in self.cd.plugins():
            if p.kind in ("master", "overlord"):
                continue
            track = (p.extra or {}).get("track") or ""
            out[f"{p.kind}|{track}"] = {k: v for k, v in (p.params or {}).items() if isinstance(v, (int, float)) and k != "rebel"}
        return out

    def polish_start(self) -> dict:
        """Snapshot the mix as the system left it: faders, pans and every Mix System plugin setting."""
        if self.state == "running":
            raise RuntimeError("mix_it is running: wait for it to finish")
        if self.snapshot is None:
            raise RuntimeError("POLISH needs the control surface (Overlord's MIDI ports): it reads your fader and pan moves")
        snap = {"song": export._session_name(), "time": time.time(), "faders": self.snapshot(), "plugins": self._plugin_settings()}
        path = self._polish_path()
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(json.dumps(snap, indent=1))
        self.polish_snap = snap
        return {"song": snap["song"], "tracks": len(snap["faders"]), "plugins": len(snap["plugins"]),
                "next": "Fine-tune by ear (faders, pans, Afterlife send, any plugin control), then run polish."}

    def _load_polish(self) -> bool:
        snap = getattr(self, "polish_snap", None)
        if snap is None and self._polish_path().is_file():
            try:
                snap = json.loads(self._polish_path().read_text())
            except ValueError:
                snap = None
        song = export._session_name()
        if snap is None or (song and snap.get("song") and snap["song"] != song):
            return False   # no snapshot, or it's another song's
        self.polish_snap = snap
        return True

    def polish_diff(self) -> dict:
        """What you changed since polish_start: fader and pan moves, plugin settings. And the locks for The Master."""
        snap = self.polish_snap
        now_f = self.snapshot() if self.snapshot else {}
        now_p = self._plugin_settings()
        faders, pans, settings, locks = [], [], [], []
        servant_tracks = {k.split("|", 1)[1] for k in now_p if k.startswith("servant|")}
        for name, was in snap["faders"].items():
            cur = now_f.get(name)
            if not cur:
                continue
            if was.get("fader_db") is not None and cur.get("fader_db") is not None and abs(cur["fader_db"] - was["fader_db"]) >= 0.25:
                faders.append({"track": name, "from_db": was["fader_db"], "to_db": cur["fader_db"]})
                match = next((t for t in servant_tracks if t == name or t.startswith(name) or name.startswith(t[:7])), None)
                if match:   # The Servant's TRIM would undo a level you set
                    locks.append({"kind": "servant", "track": match, "param": "trim"})
            if was.get("pan_ring") and cur.get("pan_ring") and was["pan_ring"] != cur["pan_ring"]:
                pans.append({"track": name, "from": was["pan_ring"], "to": cur["pan_ring"]})
        if pans:   # your stereo picture: Dominatrix's WIDTH on the master bus stays as it is
            for key in now_p:
                if key.startswith("dominatrix|") and key.split("|", 1)[1].lower() in ("main", "master", ""):
                    locks += [{"kind": "dominatrix", "track": key.split("|", 1)[1], "param": "width"},
                              {"kind": "dominatrix", "track": key.split("|", 1)[1], "param": "bassMono"}]
        for key, was in snap["plugins"].items():
            cur = now_p.get(key)
            if not cur:
                continue
            kind, track = key.split("|", 1)
            for param, v in was.items():
                nv = cur.get(param)
                if nv is None or abs(nv - v) <= max(1e-3, abs(v) * 1e-3):
                    continue
                settings.append({"plugin": kind, "track": track, "param": param, "from": v, "to": nv})
                locks.append({"kind": kind, "track": track, "param": param})
        seen, unique = set(), []
        for l in locks:
            k = (l["kind"], l["track"].lower(), l["param"])
            if k not in seen:
                seen.add(k)
                unique.append(l)
        return {"faders": faders, "pans": pans, "settings": settings, "locks": unique}

    def _polish(self) -> None:
        diff = self.polish_diff()
        moves = len(diff["faders"]) + len(diff["pans"]) + len(diff["settings"])
        if not moves:
            raise RuntimeError("nothing fine-tuned since polish_start: move a fader, a pan or a plugin control first")
        for f in diff["faders"]:
            self._say(f"  your fader {f['track']}: {f['from_db']:+.1f} -> {f['to_db']:+.1f} dB")
        for p in diff["pans"]:
            self._say(f"  your pan {p['track']}: moved")
        for st in diff["settings"]:
            self._say(f"  your {st['plugin']} on {st['track'] or 'the master bus'}: {st['param']} {st['from']:g} -> {st['to']:g}")
        self._bounce("The Master and the Servants hear your polished mix")
        self._say(f"POLISH: {len(diff['locks'])} control(s) locked; The Master plans the rest around them")
        self._master("polish", locks=diff["locks"], timeout=180.0)
        time.sleep(2.0)
        self._bounce("The Master hears the polish pass")
        self._say("REFINE")
        self._master("refine")
        time.sleep(2.0)
        final = self._bounce("final")
        rep = self.cd.master_report()
        compare = self._compare(final) if self.refs else self._compare_profile(final)
        with self.lock:
            self.result = {
                "your_moves": {k: diff[k] for k in ("faders", "pans", "settings")},
                "locked": [f"{l['kind']} {l['track']} {l['param']}" for l in diff["locks"]],
                "kept_by_the_master": [e["title"] for e in rep.get("what_i_changed", []) if e["title"].startswith("POLISH")],
                "changes": [f"{e['plugin']}: {e['title']}" for e in rep.get("what_i_changed", []) if not e["title"].startswith("POLISH")],
                "score_after": (rep.get("report") or {}).get("score"),
                "aimed_at": rep.get("compared_with"),
                "final_bounce": final,
                "tone_vs_references_db": compare.get("tone_vs_references_db"),
                "final_mix": compare.get("mix"),
                "remaining": compare.get("worst_ranges"),
            }
            self.state = "done"
        self._say("done")

    def _compare_profile(self, mix: str) -> dict:
        """No references from this session (e.g. after a restart): the aimed-at profile's folder, if it has songs."""
        rep = self.cd.master_report()
        name = rep.get("compared_with") or ""
        folder = DEFAULT_REFS / name
        if folder.is_dir():
            self.refs = sorted(p for p in folder.iterdir() if p.suffix.lower() in AUDIO_EXTENSIONS)
        return self._compare(mix)

    def _pull_master(self, by_db: float):
        """Main fader down by_db for the listening bounce. Returns (dB before, by_db), or None if it can't."""
        t = self.transport
        if t is None or not hasattr(t, "master_db"):
            return None
        try:
            was = t.master_db()
            if was is None:
                self._say("couldn't read the main fader, so the listening pass runs at full level")
                return None
            t.set_master_db(was - by_db)
        except Exception as e:   # never stop the mix over this
            self._say(f"couldn't pull the main fader down ({e}); the listening pass runs at full level")
            return None
        self._say(f"main fader {was:+.1f} -> {was - by_db:+.1f} dB for the listening pass (the master-bus plugins still hear full level)")
        return (was, by_db)

    def _restore_master(self, pulled) -> None:
        if not pulled:
            return
        was, _ = pulled
        for _ in range(3):
            try:
                self.transport.set_master_db(was)
                self._say(f"main fader back to {was:+.1f} dB")
                return
            except Exception as e:
                last = e
                time.sleep(0.5)
        self._say(f"COULDN'T put the main fader back to {was:+.1f} dB ({last}): set it by hand")

    @staticmethod
    def _unpull(compare: dict, by_db: float) -> dict:
        """The listening bounce was made with the main fader down: report its loudness as the mix really is."""
        mix = dict(compare.get("mix") or {})
        for k in ("integrated_lufs", "short_term_max_lufs", "momentary_max_lufs", "true_peak_dbtp", "sample_peak_dbfs"):
            if isinstance(mix.get(k), (int, float)):
                mix[k] = round(mix[k] + by_db, 2)
        if mix:
            mix.pop("clipped_runs", None)
            compare = {**compare, "mix": mix}
        compare.setdefault("notes", [])
        compare["notes"] = list(compare["notes"]) + [
            f"the listening bounce was made with the main fader {by_db:g} dB down (so it couldn't clip); the loudness "
            "and peak above are the mix at full level"]
        return compare

    # ---------------------------------------------------------------- helpers
    def _say(self, text: str) -> None:
        with self.lock:
            self.log.append(f"{time.strftime('%H:%M:%S')} {text}")

    def _guard(self, fn, *args) -> None:
        try:
            fn(*args)
        except Exception as exc:  # report, never crash the server
            with self.lock:
                self.state = "failed"
                self.error = f"{exc}"
                self.log.append(f"FAILED: {exc}")
                self.log.append(traceback.format_exc(limit=2).strip().splitlines()[-1])

    def _master(self, command: str, value: str = "", timeout: float = 120.0, **extra) -> dict:
        res = self.cd.master_command(command, value, timeout=timeout, **extra)
        if not res["ok"]:
            raise RuntimeError(f"The Master refused {command.upper()}: {res.get('error')}")
        return res

    def _bounce(self, label: str) -> str:
        self._say(f"exporting ({label}) - The Master and the Servants listen while it renders")
        out = export.export("mixdown", timeout=1200)
        for note in out.get("notes", []):
            self._say(note)
        path = out["files"][-1]
        length = out.get("bounce_seconds")
        self._say(f"bounce ready: {Path(path).name}" + (f" ({length} s of audio)" if length else f" ({out['seconds']} s)"))
        if out.get("short_bounce"):   # only part of the song: planning from it would be wrong
            raise RuntimeError(out["short_bounce"][0].upper() + out["short_bounce"][1:] + ".")
        return path

    def _compare(self, mix: str) -> dict:
        if not self.refs:
            rep = analysis.analyze_file(mix)
            return {"mix": rep["loudness"], "notes": rep["notes"]}
        per, skipped = [], []
        for r in self.refs:
            try:
                per.append(analysis.compare(mix, r))
            except Exception as e:   # a reference Overlord can't read: compare with the rest (The Master still uses it)
                skipped.append(f"{Path(r).name}: {e}")
        for sk in skipped:
            self._say(f"couldn't read reference {sk}")
        if not per:
            rep = analysis.analyze_file(mix)
            return {"mix": rep["loudness"], "notes": rep["notes"] + ["No reference Overlord could read: compare left to The Master."]}
        bands = {}
        for name in per[0]["band_difference_db"]:
            vals = [p["band_difference_db"][name] for p in per if p["band_difference_db"][name] is not None]
            bands[name] = round(sum(vals) / len(vals), 1) if vals else None
        return {
            "tone_vs_references_db": bands,
            "worst_ranges": sorted(((k, v) for k, v in bands.items() if v is not None), key=lambda kv: -abs(kv[1]))[:3],
            "mix": per[0]["mix_summary"]["loudness"] | {"true_peak_dbtp": per[0]["mix_summary"]["peaks"]["true_peak_dbtp"],
                                                       "clipped_runs": per[0]["mix_summary"]["peaks"]["clipped_runs"]},
        }

    def _wait_profile(self, name: str, n_songs: int, timeout: float = 240.0) -> None:
        end = time.time() + timeout
        while time.time() < end:
            rep = self.cd.master_report()
            for f in rep.get("my_profiles", []):
                if f.get("name", "").lower() == name.lower():
                    done = f.get("songs_measured", 0) + f.get("songs_unreadable", 0)
                    if done >= n_songs:
                        if f.get("songs_measured", 0) == 0:
                            raise RuntimeError(f"The Master couldn't read any song in '{name}'")
                        if f.get("songs_unreadable"):
                            self._say(f"{f['songs_unreadable']} reference song(s) couldn't be read and are left out")
                        return
            time.sleep(1.5)
        raise TimeoutError(f"The Master is still measuring the references for '{name}'")

    # ------------------------------------------------------------------ steps
    def _plan(self, references: str | None, profile: str | None) -> None:
        cd = self.cd
        cd.refresh()
        peers = cd.plugins()
        if not any(p.kind == "master" for p in peers):
            raise RuntimeError("The Master isn't on the master bus (or isn't linked)")
        servants = [p for p in peers if p.kind == "servant"]
        rep = cd.master_report()
        if "my_profiles" not in rep:
            raise RuntimeError("mix_it needs The Master 1.19 or newer")
        self._say(f"found The Master and {len(servants)} Servant(s); master bus: "
                  + (", ".join(s["plugin"] for s in rep.get("master_bus_status", [])) or "no bus plugins linked yet"))
        no_servant = [t["track"] for t in rep.get("your_tracks", []) if t.get("plugin") == "The Servant" and not t.get("linked")]
        if no_servant:
            self._say(f"not linked: {', '.join(no_servant)}")

        # references -> profiles, before anything else: every subfolder of References is a profile named
        # after it (References/Earshot -> "Earshot"). Each one is synced (new songs linked in) and measured
        # first; then the run aims at the one asked for. Songs loose in References (no subfolders) make
        # "Overlord References", as before. A subfolder never adds songs to another profile.
        folder = Path(references).expanduser() if references else DEFAULT_REFS
        exts = AUDIO_EXTENSIONS | {".mp3", ".m4a", ".ogg", ".aac"}
        def songs_in(d: Path) -> list[Path]:
            return sorted(p for p in d.glob("*") if p.is_file() and p.suffix.lower() in exts) if d.is_dir() else []
        subs = [d for d in sorted(folder.iterdir()) if d.is_dir() and not d.name.startswith(".") and songs_in(d)] \
            if folder.is_dir() else []
        loose = songs_in(folder)
        sets: dict[str, list[Path]] = {d.name: songs_in(d) for d in subs}
        if loose and not subs:
            sets["Overlord References"] = loose
        elif loose:
            self._say(f"{len(loose)} song(s) loose in {folder} are left out: put them in a subfolder to make them a profile")
        for pname, songs in sets.items():
            self._say(f"profile '{pname}': syncing {len(songs)} reference song(s)")
            self._master("make-profile", pname, songs=[str(p) for p in songs])
        for pname, songs in sets.items():
            self._wait_profile(pname, len(songs))
        known = {p.get("name", "").lower(): p.get("name") for p in self.cd.master_report().get("my_profiles", [])}
        name = None
        if profile:
            name = known.get(profile.lower()) or next((n for n in sets if n.lower() == profile.lower()), None)
            if name is None:
                raise RuntimeError(f"No profile called '{profile}'. Profiles: " + ", ".join(sorted(known.values()))
                                   + f". To make one, put its songs in {folder / profile}.")
        elif len(sets) == 1:
            name = next(iter(sets))
        elif sets:
            raise RuntimeError("Which profile? " + ", ".join(sorted(known.values()))
                               + ". Run mix_it again with profile_name set to one of them.")
        self.refs = sets.get(name, []) if name else []
        if name:
            self._master("genre", name)
            got = self.cd.master_report()
            if (got.get("compared_with") or "").lower() != name.lower():
                raise RuntimeError(f"The Master didn't take profile '{name}' (it's comparing with "
                                   f"'{got.get('compared_with')}'). Nothing was changed: check the profile in The Master's genre menu.")
            self._say(f"aiming at profile '{name}'")
        else:
            self._say("no references found: The Master keeps its current genre")

        self._master("start-over")
        self._say("START OVER: every Mix System plugin set to pass-through, measurements cleared")
        time.sleep(1.0)
        pulled = self._pull_master(LISTEN_PULL_DB)
        try:
            before = self._bounce("listening pass")
        finally:
            self._restore_master(pulled)
        self.before_bounce = before
        self._say("PRESCRIBE (waits for the Servants)")
        res = self._master("prescribe", timeout=180)
        rep = self.cd.master_report()
        p = rep.get("prescription", {})
        compare = self._compare(before)
        if pulled:
            compare = self._unpull(compare, pulled[1])
        with self.lock:
            self.result = {
                "aimed_at": rep.get("compared_with"),
                "score_before": (rep.get("report") or {}).get("score"),
                "fix_items": [i["title"] for i in (rep.get("report") or {}).get("items", []) if i.get("type") in ("FIX", "CHECK")],
                "master_bus": [{"plugin": s["plugin"], "role": s["role"]} for s in p.get("master_bus", [])],
                "balance_faders": [{"track": m["track"], "role": m.get("role"), "fader_change_db": m["fader_change_db"]}
                                   for m in p.get("balance_faders", [])],
                "tracks": [{"track": t["track"], "plugin": t["plugin"], "plan": t["summary"], "why": t["why"]} for t in p.get("tracks", [])],
                "asked_to_add": p.get("asked_to_add", []),
                "cant_fix": p.get("cant_fix", []),
                "missing_bus_plugins": [s["plugin"] for s in rep.get("master_bus_status", []) if not s.get("linked")],
                "before_bounce": before,
                "before_vs_references": compare,
                "next": "Show the user this plan. With their OK, call mix_it with step 'apply'.",
            }
            self.state = "waiting_for_approval"
        self._say(f"plan ready ({res['report'].get('next_step')}): waiting for the user's OK")

    def _apply(self) -> None:
        # 1) levels first: the BALANCE on the faders, where you can see and adjust it
        rep = self.cd.master_report()
        moves = [m for m in (rep.get("prescription") or {}).get("balance_faders", []) if not m.get("done")]
        balance_note = None
        if moves:
            if self.balance is None:
                self._say("BALANCE: no control surface, so The Master puts the level moves on TRIM instead")
            else:
                self._say(f"BALANCE: moving {len(moves)} fader(s) first")
                try:
                    got = self.balance(moves)
                except Exception as e:
                    if "selected in Studio Pro" in str(e):   # stop before anything changes: the user can fix it
                        raise
                    # surface trouble: the moves go on TRIM at APPLY
                    got = {"moved": [], "faders": [], "skipped": [{"track": m["track"], "why": str(e)} for m in moves]}
                for f in got.get("faders", []):
                    self._say(f"  fader {f['channel']}: {f['from_db']:+.1f} -> {f['to_db']:+.1f} dB ({', '.join(f['tracks'])})")
                if got.get("moved"):
                    self._master("faders-done", tracks=got["moved"])
                for sk in got.get("skipped", []):
                    self._say(f"  {sk['track']}: left to TRIM ({sk['why']})")
                balance_note = got
        self._say("APPLY")
        self._master("apply")
        time.sleep(2.0)
        self._bounce("The Master hears the applied mix")
        self._say("REFINE")
        self._master("refine")
        time.sleep(2.0)
        final = self._bounce("final")
        rep = self.cd.master_report()
        compare = self._compare(final)
        with self.lock:
            before = self.result.get("before_vs_references", {})
            self.result = {
                "aimed_at": rep.get("compared_with"),
                "score_after": (rep.get("report") or {}).get("score"),
                "changes": [f"{e['plugin']}: {e['title']}" for e in rep.get("what_i_changed", [])],
                "unconfirmed": [f"{e['plugin']}: {e['title']}" for e in rep.get("what_i_changed", []) if not e.get("confirmed")],
                "final_bounce": final,
                "before_bounce": self.before_bounce,
                "tone_vs_references_before_db": before.get("tone_vs_references_db"),
                "tone_vs_references_after_db": compare.get("tone_vs_references_db"),
                "final_mix": compare.get("mix"),
                "remaining": compare.get("worst_ranges"),
                "balance_faders": balance_note,
            }
            self.state = "done"
        self._say("done")
