"""The whole Mix System, end to end: Overlord's real link client drives the real Mix Bus and the real Vocals
plugin, each running in its own host process on Castle Danger Link (shared/LinkHost.h), as in a DAW.

Needs the two hosts built (MixBusLinkHost, VocalsLinkHost): set CDMS_BUILD_DIR to the CMake build folder.
Skipped when they aren't there. Uses the real link port, so nothing else may be using it.
"""
import os
import subprocess
import time
from pathlib import Path

import pytest

from overlord import gainstage
from overlord.cdlink import PORT, CDLink


def _find(name: str) -> Path | None:
    root = os.environ.get("CDMS_BUILD_DIR")
    if not root:
        return None
    for p in Path(root).rglob(name):
        if p.is_file() and os.access(p, os.X_OK):
            return p
    return None


MIXBUS, VOCALS = _find("MixBusLinkHost"), _find("VocalsLinkHost")
pytestmark = pytest.mark.skipif(MIXBUS is None or VOCALS is None, reason="link hosts not built (set CDMS_BUILD_DIR)")


class HostLink(CDLink):
    """Overlord's client, plus the test hosts' "host-played" answers."""

    def __init__(self):
        super().__init__(PORT)
        self.played: set[str] = set()

    def _handle(self, m: dict) -> None:
        if isinstance(m, dict) and m.get("type") == "host-played":
            with self.lock:
                self.played.add(m.get("who", ""))
                self.changed.notify_all()
            return
        super()._handle(m)

    def play(self, seconds: float, hosts=("mixbus", "vocals"), timeout: float = 240.0) -> None:
        with self.lock:
            self.played.clear()
        self.send({"type": "host-play", "who": "*", "seconds": seconds})
        end = time.time() + timeout
        with self.lock:
            while not set(hosts) <= self.played and time.time() < end:
                self.changed.wait(0.2)
            assert set(hosts) <= self.played, f"the hosts didn't finish playing: {self.played}"
        time.sleep(1.0)   # their next status


def _start(exe: Path, *args: str) -> subprocess.Popen:
    p = subprocess.Popen([str(exe), *args], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    line = p.stdout.readline()
    assert line.startswith("READY"), line
    return p


@pytest.fixture(scope="module")
def system():
    procs = [_start(MIXBUS, "rock")]
    time.sleep(0.5)   # Mix Bus is the hub
    procs.append(_start(VOCALS, "Lead Vox"))
    cd = HostLink()
    cd.start()
    end = time.time() + 15
    while time.time() < end:
        if cd.connected:
            cd.refresh(0.5)
            kinds = {p.kind for p in cd.plugins()}
            if {"master", "servant"} <= kinds:
                break
        time.sleep(0.2)
    else:
        pytest.fail("Mix Bus and Vocals didn't show up on the link")
    yield cd
    try:
        cd.send({"type": "host-quit"})
    except RuntimeError:
        pass
    cd.stop()
    for p in procs:
        try:
            p.wait(timeout=10)
        except subprocess.TimeoutExpired:
            p.kill()


def _wait(cond, timeout=10.0, step=0.25):
    end = time.time() + timeout
    while time.time() < end:
        got = cond()
        if got:
            return got
        time.sleep(step)
    return cond()


def test_the_whole_mix_system(system):
    cd = system
    # 1) Overlord sees Mix Bus and the track plugin by their names
    names = {(p.kind, p.name) for p in cd.plugins()}
    assert ("master", "Mix Bus") in names and ("servant", "Vocals") in names, names
    vox = cd.find("Lead Vox")
    assert vox.extra.get("chain") == "vocals" and vox.extra.get("role") == "Lead Vocal"

    # the OVERLORD panel in Mix Bus hears what Overlord is doing
    cd.publish({"state": "running", "title": "MIX IT: THE PLAN", "progress": ["exporting (listening pass)"]})
    assert _wait(lambda: (cd.master_report().get("overlord_panel") or {}).get("title") == "MIX IT: THE PLAN", 6)

    # 2) the song plays: Mix Bus and Vocals both listen
    cd.master_command("measure-again")
    cd.play(30.0)
    rep = cd.master_report()
    assert rep["system"] == "Castle Danger Mix System" and rep["link_version"] >= 2
    tp = {t["track"]: t for t in rep["track_plugins"]}
    assert tp["Lead Vox"]["plugin"] == "Vocals" and tp["Lead Vox"]["heard_seconds"] > 20, tp
    assert -60 < tp["Lead Vox"]["input_level_db"] < -10, tp

    # 3) PRESCRIBE with 'next': the plan stages the vocal's INPUT itself and puts the level on MIX TRIM
    res = cd.master_command("next", timeout=120)
    assert res["ok"] and res["report"]["stage"] == "prescribed", res
    p = res["report"]["prescription"]
    vplan = next(t for t in p["tracks"] if t["track"] == "Lead Vox")
    assert vplan["plugin"] == "Vocals" and vplan["settings"], vplan
    assert "input" in vplan["settings"] and any(w.startswith("GAIN STAGE") for w in vplan["why"]), vplan
    assert not p.get("balance_faders"), p.get("balance_faders")   # no fader moves: levels on MIX TRIM
    staged = vplan["settings"]["input"]
    want = gainstage.plan(gainstage.servants_from_link(cd))     # Overlord's own rules agree with Mix Bus's
    ov = next((m for m in want["moves"] if m["track"] == "Lead Vox"), None)
    assert ov is not None and abs(ov["input_db"] - staged) < 0.6, (ov, staged)

    # 4) APPLY ('next' again): Vocals takes the whole plan, INPUT and MIX TRIM included
    res = cd.master_command("next", timeout=120)
    assert res["ok"] and res["report"]["stage"] == "applied", res
    def vocals_set():
        cd.refresh(0.3)
        now = cd.find("Lead Vox").params
        return all(abs(now.get(k, 1e9) - v) < 0.15 for k, v in vplan["settings"].items() if k in ("trim", "t1g", "t2g", "t3g", "toneOn", "input"))
    assert _wait(vocals_set, 10), (vplan["settings"], cd.find("Lead Vox").params)
    rep = cd.master_report()
    assert any(e["plugin"] == "Vocals" and e["confirmed"] for e in rep["what_i_changed"]), rep["what_i_changed"]
    assert rep["fine_tuning"] == [], rep["fine_tuning"]   # nothing moved by ear yet
    assert set(rep["built_in"]) == {"dynamic", "clipper", "glue"}, rep["built_in"].keys()
    assert rep["next_step"] == "REFINE"

    # 5) Mix Bus's built-in GLUE, set by Overlord directly
    res = cd.master_command("set-stage", stage="glue", params={"saturation": 35.0}, timeout=10)
    assert res["ok"] and abs(res["report"]["built_in"]["glue"]["saturation"] - 35.0) < 0.2, res
    res = cd.master_command("set-stage", stage="glue", params={"sparkle": 1.0}, timeout=10)
    assert not res["ok"] and "saturation" in res["error"]   # says which controls there are
    res = cd.master_command("set-stage", stage="dynamic", params={"b3on": 1.0, "b3g": -1.5}, timeout=10)
    assert res["ok"] and abs(res["report"]["built_in"]["dynamic"]["b3g"] + 1.5) < 0.05, res

    # 6) fine-tuning by ear on Vocals: Mix Bus spots it; its own Glue move by Overlord isn't the user's
    cd.set_params("Lead Vox", {"air": 2.5})
    def spotted():
        ft = cd.master_report().get("fine_tuning") or []
        return [f for f in ft if f["plugin"] == "Vocals" and f["control"] == "air"]
    assert _wait(spotted, 8), cd.master_report().get("fine_tuning")
    assert cd.master_report()["next_step"] == "POLISH"   # the main button offers it
    assert not any(f["plugin"] == "Glue" for f in cd.master_report()["fine_tuning"])

    # 7) POLISH: Overlord adds the lock for a fader move (the track's MIX TRIM); Mix Bus keeps both
    res = cd.master_command("polish", locks=[{"kind": "servant", "track": "Lead Vox", "param": "trim"}], timeout=120)
    assert res["ok"], res
    locks = res["report"]["polish_locks"]
    assert "servant|lead vox|air" in locks and "servant|lead vox|trim" in locks, locks
    assert res["report"]["what_i_changed"][0]["title"].startswith("POLISH"), res["report"]["what_i_changed"][:2]
    assert abs(cd.find("Lead Vox").params.get("air", 0) - 2.5) < 0.05   # your move stays
    assert cd.master_report()["fine_tuning"] == []   # kept now: nothing left to polish

    # 8) REFINE after a play-through, and it says how much it moved (Overlord's REFINE loop stops at 0)
    cd.play(25.0)
    res = cd.master_command("next", timeout=120)
    assert res["ok"] and isinstance(res["report"].get("refine_changed"), int), res
    assert abs(cd.find("Lead Vox").params.get("air", 0) - 2.5) < 0.05   # REFINE never undoes POLISH
