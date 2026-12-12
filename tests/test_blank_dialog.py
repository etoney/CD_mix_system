from overlord import studio_app


def run(monkeypatch, front):
    pressed = []
    monkeypatch.setattr(studio_app, "process_name", lambda: "Studio Pro")
    monkeypatch.setattr(studio_app, "osascript", lambda script, timeout=20: front)
    monkeypatch.setattr(studio_app, "key", lambda combo: pressed.append(combo) or combo)
    return studio_app.answer_blank_export_dialog(), pressed


def test_unreadable_export_dialog_gets_escape(monkeypatch):
    said, pressed = run(monkeypatch, "Studio Pro\tmissing value\t3")
    assert pressed == ["escape"] and "kept" in said


def test_song_window_is_left_alone(monkeypatch):
    said, pressed = run(monkeypatch, "Studio Pro - Cold_Daimon\tfile:///Volumes/x/Cold_Daimon.song\t40")
    assert said is None and not pressed


def test_named_dialog_is_left_alone(monkeypatch):
    said, pressed = run(monkeypatch, "Export Mixdown\tmissing value\t12")
    assert said is None and not pressed
