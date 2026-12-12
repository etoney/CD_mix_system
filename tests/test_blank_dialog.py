from overlord import export, studio_app


def setup(monkeypatch, front):
    pressed = []
    monkeypatch.setattr(studio_app, "process_name", lambda: "Studio Pro")
    monkeypatch.setattr(studio_app, "osascript", lambda script, timeout=20: front)
    monkeypatch.setattr(studio_app, "key", lambda combo: pressed.append(combo) or combo)
    monkeypatch.setattr(studio_app, "answer_clipping_warning", lambda: (_ for _ in ()).throw(AssertionError("deep query")))
    return pressed


def test_unreadable_export_dialog_gets_escape_once_the_file_is_written(monkeypatch):
    pressed = setup(monkeypatch, "Studio Pro\tmissing value")
    notes = []
    assert export._answer_clip(notes, file_done=False) is False and not pressed   # still rendering: leave it
    export._answer_clip(notes, file_done=True)
    assert pressed == ["escape"] and "kept" in notes[0]


def test_song_window_in_front_means_no_dialog_and_no_deep_query(monkeypatch):
    pressed = setup(monkeypatch, "Studio Pro - Cold_Daimon\tfile:///Volumes/x/Cold_Daimon.song")
    assert export._answer_clip([], file_done=True) is True and not pressed
