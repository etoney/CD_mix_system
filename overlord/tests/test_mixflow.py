"""mix_it end to end against a pretend Mix Bus and track plugins (Castle Danger Link) with the Studio Pro export faked."""
import json
from pathlib import Path
import socket
import struct
import threading
import time

import numpy as np
import pytest

from overlord import export, mixflow
from overlord.audio_io import write_wav
from overlord.cdlink import MAGIC, CDLink, encode

FS = 48000


class MasterHub:
    def __init__(self):
        self.srv = socket.socket()
        self.srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self.srv.bind(("127.0.0.1", 0))
        self.srv.listen()
        self.port = self.srv.getsockname()[1]
        self.commands = []
        self.extras = []
        self.faders_done = False
        self.genre = "Rock"
        self.last_refine = None
        self.broken = set()   # profiles The Master lists but won't take (like the Earshot bug)
        self.stage = "not prescribed"
        self.profiles = []
        self.fine_tuning = []
        self.refine_changed = [0]   # what each REFINE moves, in turn (the last one repeats)
        # the track plugins on the link: (id, name, track)
        self.tracks = [("vox", "Vocals", "LVox01"), ("syn", "Keys", "21_Synth1"), ("drm", "Drums", "Drums")]
        threading.Thread(target=self.serve, daemon=True).start()

    def frames(self, conn):
        buf = b""
        while True:
            chunk = conn.recv(65536)
            if not chunk:
                return
            buf += chunk
            while len(buf) >= 8:
                magic, size = struct.unpack("<II", buf[:8])
                if len(buf) < 8 + size:
                    break
                yield json.loads(buf[8:8 + size]); buf = buf[8 + size:]

    def report(self):
        return {"system": "Castle Danger Mix System", "refine_changed": self.last_refine, "stage": self.stage, "next_step": "APPLY", "compared_with": self.genre,
                "my_profiles": self.profiles,
                "report": {"score": 60, "items": [{"type": "FIX", "title": "DIGITAL CLIPPING"}]},
                "master_bus_status": [{"plugin": "Glue", "linked": True}],
                "built_in": {"clipper": {"mix": 0.0}, "glue": {"width": 100.0, "outputDb": -4.9}},
                "track_plugins": [{"plugin": name, "track": track} for _, name, track in self.tracks],
                "fine_tuning": self.fine_tuning,
                "your_tracks": [{"track": "Drums", "plugin": "Drums", "linked": True}],
                "prescription": {"master_bus": [{"plugin": "Glue", "role": "glue"}],
                                 "tracks": [{"track": "Drums", "plugin": "Drums", "summary": "TRIM -3.0", "why": ["TRIM -3.0 dB"]}],
                                 "balance_faders": [{"track": "Drums", "role": "Drums", "fader_change_db": -3.0, "done": self.faders_done}],
                                 "asked_to_add": [], "cant_fix": []},
                "what_i_changed": [{"plugin": "Glue", "title": "DISCIPLINE 25", "detail": "", "confirmed": True}]}

    def serve(self):
        conn, _ = self.srv.accept()
        def send(m):
            conn.sendall(encode({"from": "mst", "kind": "master", "protocol": 1, **m}))
        send({"type": "status", "to": "*", "name": "Mix Bus"})
        for m in self.frames(conn):
            if m["type"] == "hello":
                send({"type": "status", "to": m["from"], "name": "Mix Bus"})
                for pid, name, track in self.tracks:
                    conn.sendall(encode({"type": "status", "from": pid, "kind": "servant", "protocol": 1, "to": m["from"], "name": name,
                                         "params": {"trim": 0.0}, "extra": {"track": track, "chain": name.lower()}}))
            elif m["type"] == "master-query":
                send({"type": "master-report", "to": m["from"], "report": self.report()})
            elif m["type"] == "master-command":
                cmd = m["command"]
                self.commands.append(cmd)
                self.extras.append({k: v for k, v in m.items() if k not in ("type", "from", "to", "command")})
                if cmd == "refine":
                    self.last_refine = self.refine_changed.pop(0) if len(self.refine_changed) > 1 else self.refine_changed[0]
                if cmd == "faders-done":
                    self.faders_done = True
                if cmd == "make-profile":
                    self.profiles = [p for p in self.profiles if p["name"] != m["value"]] + \
                        [{"name": m["value"], "songs_measured": len(m["songs"]), "songs_unreadable": 0}]
                if cmd == "genre" and m["value"] not in self.broken:
                    self.genre = m["value"]
                self.stage = {"prescribe": "prescribed", "apply": "applied", "start-over": "not prescribed"}.get(cmd, self.stage)
                send({"type": "master-result", "to": m["from"], "command": cmd, "ok": True, "report": self.report()})


@pytest.fixture
def setup(tmp_path, monkeypatch):
    monkeypatch.setenv("OVERLORD_BOUNCE_DIR", str(tmp_path / "bounces"))
    refs = tmp_path / "refs"; refs.mkdir()
    rng = np.random.default_rng(3)
    write_wav(refs / "ref.wav", rng.normal(0, 0.1, (FS * 5, 2)).astype(np.float32), FS)
    n = {"i": 0}
    def fake_export(kind="mixdown", timeout=900, **_):
        n["i"] += 1
        p = tmp_path / f"bounce{n['i']}.wav"
        write_wav(p, rng.normal(0, 0.05, (FS * 5, 2)).astype(np.float32), FS)
        return {"files": [str(p)], "seconds": 1.0}
    monkeypatch.setattr(export, "export", fake_export)
    hub = MasterHub()
    cd = CDLink(port=hub.port); cd.start()
    end = time.time() + 3
    while not cd.connected and time.time() < end:
        time.sleep(0.05)
    cd.refresh(0.3)
    yield cd, hub, refs, n
    cd.stop()


def wait(job, states=("waiting_for_approval", "done", "failed"), t=30):
    end = time.time() + t
    while time.time() < end:
        st = job.status()
        if st["state"] in states:
            return st
        time.sleep(0.1)
    raise AssertionError(job.status())


def test_plan_then_apply(setup):
    cd, hub, refs, n = setup
    job = mixflow.MixJob(cd)
    with pytest.raises(RuntimeError):
        job.start("apply", None, None)  # nothing planned yet
    job.start("plan", str(refs), None)
    st = wait(job)
    assert st["state"] == "waiting_for_approval", st
    assert hub.commands == ["make-profile", "genre", "start-over", "prescribe"]
    assert hub.extras[0]["value"] == "Overlord References"   # loose songs, no subfolders
    r = st["result"]
    assert r["tracks"][0]["plan"] == "TRIM -3.0" and "tone_vs_references_db" in r["before_vs_references"]
    assert n["i"] == 1  # one listening export
    job.start("apply", None, None)
    st = wait(job, ("done", "failed"))
    assert st["state"] == "done", st
    # REFINE had nothing to move: the bounce it heard is the final mix (no extra export)
    assert hub.commands[-2:] == ["apply", "refine"] and n["i"] == 2
    assert st["result"]["tone_vs_references_after_db"] and st["result"]["final_bounce"].endswith("bounce2.wav")
    assert "start-over" in hub.commands and "faders-done" not in hub.commands   # levels on MIX TRIM: no fader moves


def test_refine_loops_while_it_still_moves_something(setup):
    cd, hub, refs, n = setup
    hub.refine_changed = [3, 0]   # the first REFINE moves 3 settings, the second nothing
    job = mixflow.MixJob(cd)
    job.start("plan", str(refs), None)
    wait(job)
    job.start("apply", None, None)
    st = wait(job, ("done", "failed"))
    assert st["state"] == "done", st
    assert hub.commands[-3:] == ["apply", "refine", "refine"] and n["i"] == 3   # listen, hear APPLY, hear REFINE (= final)
    hub.refine_changed = [2]      # never settles: two REFINEs, then one final export
    hub.commands.clear(); n["i"] = 0
    job.start("plan", str(refs), None)
    wait(job)
    job.start("apply", None, None)
    st = wait(job, ("done", "failed"))
    assert hub.commands[-3:] == ["apply", "refine", "refine"] and n["i"] == 4


def test_profiles_from_subfolders(setup):
    cd, hub, refs, n = setup
    (refs / "ref.wav").unlink()
    for name in ("Godsmack", "Caged Elephant"):
        d = refs / name; d.mkdir()
        write_wav(d / f"{name}.wav", np.random.default_rng(5).normal(0, 0.1, (FS * 5, 2)).astype(np.float32), FS)
    job = mixflow.MixJob(cd)
    job.start("plan", str(refs), None)
    st = wait(job, ("failed", "waiting_for_approval"))
    assert st["state"] == "failed" and "Which profile?" in st["error"] and "Caged Elephant" in st["error"]
    job.start("plan", str(refs), "Caged Elephant")
    st = wait(job)
    assert st["state"] == "waiting_for_approval", st
    made = {hub.extras[i]["value"]: [Path(s).name for s in hub.extras[i]["songs"]] for i, c in enumerate(hub.commands) if c == "make-profile"}
    assert made["Caged Elephant"] == ["Caged Elephant.wav"] and made["Godsmack"] == ["Godsmack.wav"]   # every subfolder synced first
    assert hub.commands.index("genre") > max(i for i, c in enumerate(hub.commands) if c == "make-profile")
    assert hub.genre == "Caged Elephant"


def test_stops_if_the_master_wont_take_the_profile(setup):
    cd, hub, refs, n = setup
    (refs / "ref.wav").unlink()
    d = refs / "Earshot"; d.mkdir()
    write_wav(d / "wait.wav", np.random.default_rng(5).normal(0, 0.1, (FS * 5, 2)).astype(np.float32), FS)
    hub.broken = {"Earshot"}
    job = mixflow.MixJob(cd)
    job.start("plan", str(refs), "earshot")   # any case
    st = wait(job, ("failed", "waiting_for_approval"))
    assert st["state"] == "failed" and "didn't take profile 'Earshot'" in st["error"]
    assert "start-over" not in hub.commands   # nothing changed


def test_unreadable_reference_doesnt_stop_the_plan(setup):
    cd, hub, refs, n = setup
    (refs / "ref.wav").unlink()
    d = refs / "Earshot"; d.mkdir()
    (d / "01 Wait.m4a").write_bytes(b"not audio")   # Overlord can't read it (The Master can)
    job = mixflow.MixJob(cd)
    job.start("plan", str(refs), "Earshot")
    st = wait(job)
    assert st["state"] == "waiting_for_approval", st
    assert any("couldn't read reference 01 Wait.m4a" in line for line in st["progress"])


def test_refuses_the_old_master(setup, monkeypatch):
    cd, hub, refs, n = setup
    monkeypatch.setattr(hub, "report", lambda: {"stage": "x"})  # the old The Master: not the Mix System
    job = mixflow.MixJob(cd)
    job.start("plan", str(refs), None)
    st = wait(job)
    assert st["state"] == "failed" and "Mix Bus" in st["error"]
    assert "start-over" not in hub.commands


def test_refuses_without_track_plugins(setup, monkeypatch):
    cd, hub, refs, n = setup
    hub.tracks = []
    job = mixflow.MixJob(cd)
    job.start("plan", str(refs), None)
    st = wait(job)
    assert st["state"] == "failed" and "no track plugins" in st["error"]


def test_stops_when_the_bounce_is_only_part_of_the_song(setup, monkeypatch):
    cd, hub, refs, n = setup
    real = export.export
    monkeypatch.setattr(export, "export", lambda *a, **k: {**real(*a, **k), "bounce_seconds": 41.7,
                                                           "short_bounce": "the bounce is 42 s but the song's audio runs 214 s: Studio Pro probably exported a loop or a selection"})
    job = mixflow.MixJob(cd)
    job.start("plan", str(refs), None)
    st = wait(job, ("failed", "waiting_for_approval"))
    assert st["state"] == "failed" and "loop or a selection" in st["error"]
    assert "prescribe" not in hub.commands   # no plan from part of the song


def test_polish_keeps_your_moves_and_runs_the_pass(setup, monkeypatch, tmp_path):
    cd, hub, refs, n = setup
    monkeypatch.setattr(mixflow.config, "data_dir", lambda: tmp_path)
    monkeypatch.setattr(export, "_session_name", lambda: "The Apprehended")
    surface = {"LVox01": {"fader_db": 4.0, "pan_ring": 6}, "21_Synt": {"fader_db": -10.5, "pan_ring": 6},
               "Gtr L": {"fader_db": -3.0, "pan_ring": 6}}
    job = mixflow.MixJob(cd, balance=None, snapshot=lambda: json.loads(json.dumps(surface)))
    with pytest.raises(RuntimeError, match="no POLISH snapshot"):
        job.start("polish", None, None)
    job.polish_start()
    hub.stage = "applied"
    job.start("polish", None, None)
    st = wait(job, ("done", "failed"))
    assert st["state"] == "failed" and "nothing fine-tuned" in st["error"]   # nothing moved yet: nothing to keep
    # you fine-tune: vocal up 1.5 dB, a synth back 3 dB, a guitar panned left, more Glue saturation
    surface["LVox01"]["fader_db"] = 5.5
    surface["21_Synt"]["fader_db"] = -13.5
    surface["Gtr L"]["pan_ring"] = 2
    hub.fine_tuning = [{"plugin": "Glue", "track": "Main", "control": "saturation", "from": 20.0, "to": 35.0}]   # Mix Bus spotted it
    d = job.polish_diff()
    locks = {(l["kind"], l["track"], l["param"]) for l in d["locks"]}
    # Overlord sends what only it can see: the MIX TRIM your fader moves need kept, the Glue's WIDTH for your pan
    assert locks == {("servant", "LVox01", "trim"), ("servant", "21_Synth1", "trim"), ("glue", "", "width"), ("glue", "", "bassMono")}
    assert len(d["faders"]) == 2 and len(d["pans"]) == 1 and d["settings"][0]["param"] == "saturation"
    job.start("polish", None, None)
    st = wait(job, ("done", "failed"))
    assert st["state"] == "done", st
    i = hub.commands.index("polish")
    assert hub.commands[i:] == ["polish", "refine"]
    assert n["i"] == 1   # no bounce before POLISH; REFINE had nothing left to move, so its bounce is the final mix
    assert {(l["kind"], l["track"], l["param"]) for l in hub.extras[i]["locks"]} == locks
    assert st["result"]["your_moves"]["settings"][0]["param"] == "saturation"


def test_polish_snapshot_is_per_song(setup, monkeypatch, tmp_path):
    cd, hub, refs, n = setup
    monkeypatch.setattr(mixflow.config, "data_dir", lambda: tmp_path)
    song = {"name": "Song A"}
    monkeypatch.setattr(export, "_session_name", lambda: song["name"])
    job = mixflow.MixJob(cd, balance=None, snapshot=lambda: {"Vox": {"fader_db": 0.0, "pan_ring": 6}})
    job.polish_start()
    song["name"] = "Song B"
    job2 = mixflow.MixJob(cd, balance=None, snapshot=lambda: {})
    with pytest.raises(RuntimeError, match="no POLISH snapshot"):
        job2.start("polish", None, None)


def test_listening_pass_runs_with_the_main_fader_down_and_puts_it_back(setup):
    cd, hub, refs, n = setup

    class T:
        def __init__(self):
            self.db, self.during = 0.0, []
        def master_db(self):
            return self.db
        def set_master_db(self, db):
            self.db = db

    t = T()
    real = mixflow.MixJob._bounce
    def bounce(self, label):
        t.during.append((label, t.db))
        return real(self, label)
    mixflow.MixJob._bounce = bounce
    try:
        job = mixflow.MixJob(cd, transport=t)
        job.start("plan", str(refs), None)
        st = wait(job)
    finally:
        mixflow.MixJob._bounce = real
    assert st["state"] == "waiting_for_approval", st
    assert t.during == [("listening pass", -12.0)] and t.db == 0.0   # down for the bounce, back after
    assert any("main fader" in n for n in st["result"]["before_vs_references"]["notes"])


def test_the_overlord_panel_approves_and_stops(setup):
    cd, hub, refs, n = setup
    job = mixflow.MixJob(cd)
    job.start("plan", str(refs), None)
    st = wait(job)
    assert job.panel()["state"] == "waiting_for_approval" and job.panel()["plan"]["aimed_at"]
    job.panel_action("approve")              # APPROVE in Mix Bus = the user's OK
    st = wait(job, ("done", "failed"))
    assert st["state"] == "done" and "apply" in hub.commands
    assert job.panel()["done"]["final_bounce"]
    job.start("plan", str(refs), None)
    job.panel_action("stop")                 # STOP in Mix Bus: ends between steps
    st = wait(job, ("failed", "waiting_for_approval"))
    assert st["state"] == "failed" and "stopped" in st["error"]
