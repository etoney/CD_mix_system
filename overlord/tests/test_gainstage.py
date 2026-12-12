from overlord import gainstage


def svt(track, role, level, hits, peak, secs=60.0, gain=0.0):
    return {"id": track, "track": track, "role": role,
            "input": {"levelDb": level, "hitDb": hits, "peakDb": peak, "seconds": secs, "gainDb": gain}}


def test_sustained_parts_by_level_drums_by_hits():
    p = gainstage.plan([svt("Vox", "Lead Vocal", -27.0, -16.0, -13.0), svt("Kick", "Kick", -30.0, -20.0, -16.0)])
    m = {x["track"]: x for x in p["moves"]}
    assert m["Vox"]["input_db"] == 9.0      # -27 -> -18
    assert m["Kick"]["input_db"] == 10.0    # hits -20 -> -10, by its hits, not its average


def test_peak_ceiling_holds_it_back():
    p = gainstage.plan([svt("Gtr", "Rhythm Guitar", -30.0, -10.0, -6.0)])
    mv = p["moves"][0]
    assert mv["input_db"] == 3.0 and "loudest peak" in mv["why"]   # +12 wanted, peak -6 allows +3


def test_not_heard_old_and_already_staged_are_skipped():
    p = gainstage.plan([svt("Bass", "Bass", -24.0, -12, -8, secs=2.0),
                        {"id": "x", "track": "Old", "role": "Bass"},
                        svt("Keys", "Keys / Pads", -26.0, -15, -14, gain=8.0)])
    assert not p["moves"]
    why = {s["track"]: s["why"] for s in p["skipped"]}
    assert "play the song" in why["Bass"] and "no INPUT gain" in why["Old"] and why["Keys"] == "already staged"


def test_staging_twice_gives_the_same_answer():
    # the raw level is measured before INPUT, so after applying, the same reading -> no moves
    first = gainstage.plan([svt("Vox", "Lead Vocal", -27.0, -16.0, -13.0)])
    again = gainstage.plan([svt("Vox", "Lead Vocal", -27.0, -16.0, -13.0, gain=first["moves"][0]["input_db"])])
    assert not again["moves"]
