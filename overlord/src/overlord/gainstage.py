"""GAIN STAGE: every track reaches its plugins at an even level.

Each track plugin (Vocals, Guitar, Drums, Bass, Keys) measures the raw recording before its INPUT gain: the average level while the part
plays, how loud its hits get (95th percentile of 50 ms peaks), and its highest peak. Because the reading
is taken before INPUT, it doesn't change when INPUT does, so staging again gives the same answer.

Sustained parts (vocals, guitars, bass, keys) are staged by their average level, drums (Kick, Snare,
Drums) by their hits. No track's loudest peak is pushed above PEAK_CEILING_DB. INPUT is plain gain in
32-bit float, so it doesn't change the sound. Put the track plugin in each track's first insert slot so INPUT
comes before every other plugin.
"""
from __future__ import annotations

TARGET_DB = -18.0          # average level while playing (dBFS RMS), the usual analog-style staging level
DRUM_HITS_DB = -10.0       # where drum hits should land (dBFS peak)
PEAK_CEILING_DB = -3.0     # never push a track's loudest peak above this
MIN_SECONDS = 5.0          # how much of the part the track plugin must have heard
STEP_DB = 0.5              # round to half a dB; smaller changes are left alone
DRUM_ROLES = {"kick", "snare", "drums"}


def _clamp(v: float, lo: float, hi: float) -> float:
    return max(lo, min(hi, v))


def plan(servants: list[dict], target_db: float = TARGET_DB, drum_hits_db: float = DRUM_HITS_DB) -> dict:
    """servants: [{id, track, role, input: {levelDb, hitDb, peakDb, seconds, gainDb}}] -> the plan."""
    moves, skipped = [], []
    for s in servants:
        track = s.get("track") or s.get("id")
        inp = s.get("input")
        if not isinstance(inp, dict):
            skipped.append({"track": track, "why": "this track plugin reports no INPUT gain: update the Mix System"})
            continue
        secs = float(inp.get("seconds") or 0)
        if secs < MIN_SECONDS:
            skipped.append({"track": track, "why": f"heard only {secs:.0f} s of it: play the song through (or bounce it) first"})
            continue
        role = (s.get("role") or "").strip()
        drums = role.lower() in DRUM_ROLES
        level, hits, peak = float(inp["levelDb"]), float(inp["hitDb"]), float(inp["peakDb"])
        want = (drum_hits_db - hits) if drums else (target_db - level)
        why = (f"hits at {hits:.1f} dBFS, staged to {drum_hits_db:g}" if drums
               else f"plays at {level:.1f} dBFS average, staged to {target_db:g}")
        if peak + want > PEAK_CEILING_DB:
            want = PEAK_CEILING_DB - peak
            why += f"; held back so its loudest peak stays at {PEAK_CEILING_DB:g} dBFS"
        new = round(_clamp(want, -24.0, 24.0) / STEP_DB) * STEP_DB
        if abs(want) > 24.0:
            why += "; INPUT tops out at ±24 dB"
        current = float(inp.get("gainDb") or 0.0)
        entry = {"id": s.get("id"), "track": track, "role": role or None, "input_now_db": round(current, 1),
                 "input_db": round(new, 1), "raw_level_db": round(level, 1), "raw_hits_db": round(hits, 1),
                 "raw_peak_db": round(peak, 1), "why": why}
        if abs(new - current) < STEP_DB:
            entry["why"] += " (already there)"
            skipped.append({"track": track, "why": "already staged", "input_db": round(current, 1)})
        else:
            moves.append(entry)
    return {"target_db": target_db, "drum_hits_db": drum_hits_db, "moves": moves, "skipped": skipped}


def servants_from_link(cd) -> list[dict]:
    cd.refresh()
    out = []
    for p in cd.plugins():
        if p.kind != "servant":
            continue
        ex = p.extra or {}
        out.append({"id": p.id, "track": ex.get("track"), "role": ex.get("role"), "input": ex.get("input")})
    return out
