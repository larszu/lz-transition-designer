#!/usr/bin/env python3
"""LZ Transition Designer for DaVinci Resolve.

Workspace > Scripts > LZ Transition Designer

Reads the music around a cut directly from the source files of the audio clips
on the timeline (no playback pass), lets lz_transition analyse key, chord,
tempo, level and brightness before and after the cut, renders a matching
transition sound and places it on the audio track "LZ FX" so that its hit lands
exactly on the cut frame. Running it again for the same cut replaces the
previous effect, so the type and length can be changed at any time; the clip can
be moved and trimmed on the timeline like any other.

Needs: lz_transition (installed by install-resolve.sh / .ps1) and ffmpeg.
"""
import array
import json
import os
import platform
import shutil
import struct
import subprocess
import sys
import tempfile
import time

TITLE = "LZ Transition Designer"
FX_TRACK = "LZ FX"
BIN_NAME = "LZ Transitions"
PREFIX = "LZT_"
RATE = 48000
CONTEXT_SECONDS = 4.0
TYPES = [
    ("riser", "Riser"), ("swoosh", "Whoosh"), ("downer", "Downer"), ("impact", "Impact"),
    ("subdrop", "Sub-Drop"), ("swell", "Swell"), ("braam", "Braam"), ("reverse", "Reverse Impact"),
    ("pad", "Pad"),
]
SCOPES = [
    ("playhead", "Schnitt am Playhead"),
    ("markers", "Alle Timeline-Marker"),
    ("v1", "Alle Schnitte auf V1"),
]


# ---------------------------------------------------------------- environment
def get_resolve():
    g = globals()
    if g.get("resolve"):
        return g["resolve"]
    if g.get("bmd"):
        r = g["bmd"].scriptapp("Resolve")
        if r:
            return r
    try:
        import DaVinciResolveScript as dvr  # noqa: N813
        return dvr.scriptapp("Resolve")
    except ImportError:
        return None


def support_dir():
    if platform.system() == "Windows":
        return os.path.join(os.environ.get("APPDATA", os.path.expanduser("~")), "LZ", "TransitionDesigner")
    if platform.system() == "Darwin":
        return os.path.expanduser("~/Library/Application Support/LZ/TransitionDesigner")
    return os.path.expanduser("~/.local/share/LZ/TransitionDesigner")


def find_tool(name, env):
    exe = name + (".exe" if platform.system() == "Windows" else "")
    candidates = [os.environ.get(env, ""), os.path.join(support_dir(), exe)]
    here = os.path.dirname(os.path.abspath(__file__)) if "__file__" in globals() else ""
    if here:
        candidates += [os.path.join(here, exe), os.path.join(here, "..", "build-dsp", exe), os.path.join(here, "..", "build", exe)]
    candidates += [shutil.which(name) or "", "/opt/homebrew/bin/" + name, "/usr/local/bin/" + name]
    for c in candidates:
        if c and os.path.isfile(c) and os.access(c, os.X_OK):
            return os.path.abspath(c)
    return None


# ---------------------------------------------------------------- timeline helpers
def frame_rate(timeline):
    raw = str(timeline.GetSetting("timelineFrameRate") or "25").split()[0]
    try:
        return float(raw)
    except ValueError:
        return 25.0


def tc_to_frames(tc, fps):
    """Timecode to absolute frame count; handles drop frame (';')."""
    drop = ";" in tc
    parts = [int(p) for p in tc.replace(";", ":").split(":")]
    h, m, s, f = (parts + [0, 0, 0, 0])[:4]
    nominal = int(round(fps))
    frames = ((h * 60 + m) * 60 + s) * nominal + f
    if drop:
        dropped = 2 if nominal == 30 else 4
        total_minutes = 60 * h + m
        frames -= dropped * (total_minutes - total_minutes // 10)
    return frames


def playhead_frame(timeline, fps):
    return tc_to_frames(timeline.GetCurrentTimecode(), fps)


def video_cuts(timeline, only_v1=False):
    cuts = set()
    tracks = [1] if only_v1 else range(1, timeline.GetTrackCount("video") + 1)
    for t in tracks:
        items = timeline.GetItemListInTrack("video", t) or []
        for a, b in zip(items, items[1:]):
            if abs(a.GetEnd() - b.GetStart()) < 1:  # adjacent clips: a real cut
                cuts.add(int(b.GetStart()))
    return sorted(cuts)


def find_cuts(timeline, scope, fps):
    start = timeline.GetStartFrame()
    if scope == "markers":
        return sorted(start + int(f) for f in (timeline.GetMarkers() or {}))
    if scope == "v1":
        return video_cuts(timeline, only_v1=True)
    head = playhead_frame(timeline, fps)
    cuts = video_cuts(timeline)
    if not cuts:
        return [head]
    nearest = min(cuts, key=lambda c: abs(c - head))
    return [nearest if abs(nearest - head) <= fps * 2 else head]


def fx_track_index(timeline, create=True):
    for i in range(1, timeline.GetTrackCount("audio") + 1):
        if timeline.GetTrackName("audio", i) == FX_TRACK:
            return i
    if not create:
        return None
    if not timeline.AddTrack("audio", "stereo"):
        raise RuntimeError("Audiospur konnte nicht angelegt werden")
    idx = timeline.GetTrackCount("audio")
    timeline.SetTrackName("audio", idx, FX_TRACK)
    return idx


def music_tracks(timeline, wanted):
    fx = fx_track_index(timeline, create=False)
    out = []
    for i in range(1, timeline.GetTrackCount("audio") + 1):
        if i == fx or not timeline.GetIsTrackEnabled("audio", i):
            continue
        if wanted and i not in wanted:
            continue
        out.append(i)
    return out


# ---------------------------------------------------------------- audio extraction
def source_seconds(item, clip_fps):
    """Seconds into the source file where the item starts.

    GetSourceStartTime() includes the file's start timecode (BWF), so it is only used
    after subtracting it; GetSourceStartFrame() counts from the file start."""
    frame_based = item.GetSourceStartFrame() / clip_fps
    try:
        mpi = item.GetMediaPoolItem()
        tc = str(mpi.GetClipProperty("Start TC") or "")
        t = float(item.GetSourceStartTime()) - tc_to_frames(tc, clip_fps) / clip_fps
        if abs(t - frame_based) < 1.0 / clip_fps:
            return t  # subframe precise
    except Exception:
        pass
    return frame_based


def clip_fps_of(mpi, fallback):
    try:
        return float(str(mpi.GetClipProperty("FPS")).split()[0]) or fallback
    except (ValueError, TypeError):
        return fallback


def decode(ffmpeg, path, start, seconds):
    cmd = [ffmpeg, "-v", "error", "-nostdin", "-ss", "%.6f" % max(0.0, start), "-t", "%.6f" % seconds,
           "-i", path, "-map", "0:a:0?", "-ac", "2", "-ar", str(RATE), "-f", "f32le", "-"]
    res = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=120)
    data = array.array("f")
    data.frombytes(res.stdout[: len(res.stdout) // 4 * 4])
    if sys.byteorder != "little":
        data.byteswap()
    return data


def render_window(timeline, tracks, ffmpeg, fps, t0, t1, log):
    """Mixes all music clips of the given tracks between timeline frames t0 and t1."""
    n = int(round((t1 - t0) / fps * RATE))
    mix = array.array("f", bytes(8 * n))  # interleaved stereo zeros
    used = 0
    for tr in tracks:
        for item in timeline.GetItemListInTrack("audio", tr) or []:
            a, b = item.GetStart(), item.GetEnd()
            lo, hi = max(a, t0), min(b, t1)
            if hi <= lo:
                continue
            mpi = item.GetMediaPoolItem()
            path = mpi.GetClipProperty("File Path") if mpi else ""
            if not path or not os.path.isfile(path):
                log("  A%d: %s ohne Quelldatei, übersprungen" % (tr, item.GetName()))
                continue
            try:
                speed = item.GetSpeed() or {}
                pct = float(speed.get("speed", speed.get("Speed", 100)))
            except Exception:
                pct = 100.0
            if abs(pct - 100.0) > 0.01:
                log("  A%d: %s hat Tempoänderung (%g %%), übersprungen" % (tr, item.GetName(), pct))
                continue
            src = source_seconds(item, clip_fps_of(mpi, fps)) + (lo - a) / fps
            pcm = decode(ffmpeg, path, src, (hi - lo) / fps)
            off = int(round((lo - t0) / fps * RATE)) * 2
            for i in range(min(len(pcm), len(mix) - off)):
                mix[off + i] += pcm[i]
            used += 1
    return mix, used


def write_float_wav(path, inter):
    with open(path, "wb") as f:
        data = inter.tobytes() if sys.byteorder == "little" else _swapped(inter)
        f.write(b"RIFF" + struct.pack("<I", 36 + len(data)) + b"WAVEfmt ")
        f.write(struct.pack("<IHHIIHH", 16, 3, 2, RATE, RATE * 8, 8, 32))
        f.write(b"data" + struct.pack("<I", len(data)) + data)


def _swapped(a):
    b = array.array("f", a)
    b.byteswap()
    return b.tobytes()


# ---------------------------------------------------------------- media pool
def lz_bin(media_pool):
    root = media_pool.GetRootFolder()
    for sub in root.GetSubFolderList() or []:
        if sub.GetName() == BIN_NAME:
            return sub
    return media_pool.AddSubFolder(root, BIN_NAME)


def remove_previous(timeline, track, record, end):
    old = [i for i in (timeline.GetItemListInTrack("audio", track) or [])
           if i.GetName().startswith(PREFIX) and i.GetStart() < end and i.GetEnd() > record]
    if old:
        timeline.DeleteClips(old, False)
    return len(old)


def note_name(n):
    return ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "H"][n] if 0 <= n < 12 else "?"


def describe(ctx):
    if ctx.get("root", -1) < 0:
        key = "Tonart unsicher"
    else:
        key = note_name(ctx["root"]) + {1: "-Moll", 2: "-Dur"}.get(ctx.get("chord", 0), "")
    bpm = " · %.0f BPM" % ctx["bpm"] if ctx.get("bpm", 0) > 0 and ctx.get("bpmConfidence", 0) >= 0.4 else ""
    return key + bpm


# ---------------------------------------------------------------- main action
def generate(opts, log=print):
    resolve = get_resolve()
    if not resolve:
        raise RuntimeError("DaVinci Resolve nicht erreichbar")
    project = resolve.GetProjectManager().GetCurrentProject()
    timeline = project.GetCurrentTimeline() if project else None
    if not timeline:
        raise RuntimeError("Keine Timeline geöffnet")
    cli, ffmpeg = find_tool("lz_transition", "LZT_CLI"), find_tool("ffmpeg", "LZT_FFMPEG")
    if not cli:
        raise RuntimeError("lz_transition fehlt – install-resolve.sh ausführen")
    if not ffmpeg:
        raise RuntimeError("ffmpeg fehlt – macOS: brew install ffmpeg · Windows: winget install ffmpeg")

    fps = frame_rate(timeline)
    cuts = find_cuts(timeline, opts.get("scope", "playhead"), fps)
    tracks = music_tracks(timeline, opts.get("tracks"))
    if not cuts:
        raise RuntimeError("Keine Schnitte oder Marker gefunden")
    outdir = os.path.join(os.path.expanduser("~"), "Documents", TITLE, project.GetName())
    os.makedirs(outdir, exist_ok=True)
    media_pool = project.GetMediaPool()
    fx_track = fx_track_index(timeline)
    ctx_frames = CONTEXT_SECONDS * fps
    placed = []
    log("%s · %g fps · %d Schnitt(e) · Musik aus A%s" % (timeline.GetName(), fps, len(cuts), ",A".join(map(str, tracks)) or "–"))
    tmp = tempfile.mkdtemp(prefix="lzt_")
    try:
        for cut in cuts:
            log("Schnitt %s" % frames_to_tc(cut, fps))
            args = [cli, "auto", "--type", opts.get("type", "riser"), "--duration", str(opts.get("duration", 3.0)),
                    "--fps", repr(fps), "--seed", str(opts.get("seed", 42))]
            for side, (a, b) in (("before", (cut - ctx_frames, cut)), ("after", (cut, cut + ctx_frames))):
                mix, used = render_window(timeline, tracks, ffmpeg, fps, a, b, log)
                if used:
                    path = os.path.join(tmp, side + ".wav")
                    write_float_wav(path, mix)
                    args += ["--" + side, path]
            if opts.get("pad"):
                args.append("--pad")
            if opts.get("snap"):
                args.append("--snap")
            name = "%s%s_%s.wav" % (PREFIX, opts.get("type", "riser"), frames_to_tc(cut, fps).replace(":", "-").replace(";", "-"))
            out = os.path.join(outdir, name)
            if os.path.exists(out):
                out = out[:-4] + "_%d.wav" % int(time.time())
            res = subprocess.run(args + ["--out", out], stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=120)
            try:
                info = json.loads(res.stdout.decode("utf-8", "replace").strip().splitlines()[-1])
            except (ValueError, IndexError):
                info = {"ok": False}
            if not info.get("ok"):
                log("  Fehler: " + res.stderr.decode("utf-8", "replace").strip())
                continue
            log("  davor: %s  |  danach: %s" % (describe(info["before"]), describe(info["after"])))
            record = cut - int(info["hitFrames"])
            if record < timeline.GetStartFrame():
                log("  Effekt würde vor dem Timeline-Anfang beginnen – übersprungen")
                continue
            end = record + int(round(info["seconds"] * fps))
            removed = remove_previous(timeline, fx_track, record, end)
            media_pool.SetCurrentFolder(lz_bin(media_pool))
            clips = media_pool.ImportMedia([out]) or []
            if not clips:
                log("  Import in den Media Pool fehlgeschlagen")
                continue
            items = media_pool.AppendToTimeline([{"mediaPoolItem": clips[0], "mediaType": 2,
                                                  "trackIndex": fx_track, "recordFrame": record}]) or []
            if not items:
                log("  Platzieren auf %s fehlgeschlagen" % FX_TRACK)
                continue
            for it in items:
                it.SetClipColor("Orange")
            placed.append(out)
            log("  %s · %.2f s · Hit auf %s%s" % (note_name(info["root"]) + ("-Moll" if info["chord"] == 1 else "-Dur" if info["chord"] == 2 else ""),
                                                   info["seconds"], frames_to_tc(cut, fps), " · ersetzt" if removed else ""))
    finally:
        shutil.rmtree(tmp, ignore_errors=True)
    log("Fertig: %d Effekt(e) auf %s." % (len(placed), FX_TRACK))
    return placed


NOTES = {"C": 0, "C#": 1, "D": 2, "D#": 3, "E": 4, "F": 5, "F#": 6, "G": 7, "G#": 8, "A": 9, "A#": 10, "H": 11, "B": 11}


def tune_items(opts, log=print):
    """Retunes existing audio clips so that the tone they land on becomes the target note.

    Uses the clip's Pitch setting in the inspector (non-destructive, duration unchanged)."""
    resolve = get_resolve()
    project = resolve.GetProjectManager().GetCurrentProject()
    timeline = project.GetCurrentTimeline() if project else None
    if not timeline:
        raise RuntimeError("Keine Timeline geöffnet")
    cli, ffmpeg = find_tool("lz_transition", "LZT_CLI"), find_tool("ffmpeg", "LZT_FFMPEG")
    if not cli or not ffmpeg:
        raise RuntimeError("lz_transition oder ffmpeg fehlt")
    target = opts.get("target", "G")
    if target not in NOTES:
        raise RuntimeError("Zielton unbekannt: %s" % target)
    fps = frame_rate(timeline)
    if opts.get("items"):
        items = [i for i in timeline.GetItemsByUniqueIds(opts["items"]) if i]
    else:
        items = [i for i in (timeline.GetSelectedClips() or []) if i.GetType() == "audio" or i.GetTrackTypeAndIndex()[0] == "audio"]
    if not items:
        raise RuntimeError("Keinen Audioclip ausgewählt")
    tmp = tempfile.mkdtemp(prefix="lzt_")
    changed = []
    try:
        for item in items:
            mpi = item.GetMediaPoolItem()
            path = mpi.GetClipProperty("File Path") if mpi else ""
            if not path or not os.path.isfile(path):
                log("%s: keine Quelldatei" % item.GetName())
                continue
            seconds = (item.GetEnd() - item.GetStart()) / fps
            pcm = decode(ffmpeg, path, source_seconds(item, clip_fps_of(mpi, fps)), seconds)
            wav = os.path.join(tmp, "clip.wav")
            write_float_wav(wav, pcm)
            res = subprocess.run([cli, "landing", wav, target], stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=60)
            try:
                info = json.loads(res.stdout.decode("utf-8", "replace").strip().splitlines()[-1])
            except (ValueError, IndexError):
                info = {"ok": False}
            if not info.get("ok"):
                log("%s: kein klarer Ton am Ende – unverändert" % item.GetName())
                continue
            shift = float(info["shift"])
            semis = int(round(shift))
            cents = int(round((shift - semis) * 100))
            method = opts.get("method") or ("varispeed" if info["hz"] < 70 else "resolve")
            if opts.get("dry"):
                log("%s: landet auf %s (%.1f Hz) → %+.2f Halbtöne = %s (%s)" % (item.GetName(), info["note"], info["hz"], shift, target, method))
                continue
            if method == "resolve":
                ok = item.SetProperties({"AudioPitchEnabled": True, "AudioPitchSemiTones": semis, "AudioPitchCents": cents})
                log("%s: landet auf %s (%.1f Hz) → Pitch %+d Halbton %+d Cent = %s%s" % (
                    item.GetName(), info["note"], info["hz"], semis, cents, target, "" if ok else "  (Setzen fehlgeschlagen)"))
                if ok:
                    changed.append(item.GetUniqueId())
                continue
            # Resolve's clip pitch leaves deep sub tones in place: render a tape-style copy instead.
            outdir = os.path.join(os.path.expanduser("~"), "Documents", TITLE, project.GetName())
            os.makedirs(outdir, exist_ok=True)
            base = os.path.splitext(os.path.basename(path))[0]
            out = os.path.join(outdir, "%s%s_auf_%s.wav" % (PREFIX, base, target.replace("#", "is")))
            if os.path.exists(out):
                out = out[:-4] + "_%d.wav" % int(time.time())
            res = subprocess.run([cli, "retune", wav, "%.4f" % shift, out, "--varispeed", "--fps", repr(fps)], stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=120)
            try:
                rinfo = json.loads(res.stdout.decode("utf-8", "replace").strip().splitlines()[-1])
            except (ValueError, IndexError):
                rinfo = {"ok": False}
            if not rinfo.get("ok"):
                log("%s: Umrechnen fehlgeschlagen" % item.GetName())
                continue
            track = item.GetTrackTypeAndIndex()[1]
            end = item.GetEnd()
            frames = int(round(rinfo["seconds"] * fps))
            props = item.GetProperties() or {}
            fades = item.GetFades() if hasattr(item, "GetFades") else None
            media_pool = project.GetMediaPool()
            media_pool.SetCurrentFolder(lz_bin(media_pool))
            clips = media_pool.ImportMedia([out]) or []
            if not clips:
                log("%s: Import fehlgeschlagen" % item.GetName())
                continue
            name = item.GetName()
            timeline.DeleteClips([item], False)
            placed = media_pool.AppendToTimeline([{"mediaPoolItem": clips[0], "mediaType": 2, "trackIndex": track,
                                                   "recordFrame": end - frames}]) or []
            if not placed:
                log("%s: Platzieren fehlgeschlagen – Original mit Bearbeiten › Rückgängig zurückholen" % name)
                continue
            new = placed[0]
            new.SetProperties({k: props[k] for k in ("AudioVolume", "AudioPan") if k in props})
            if fades:
                new.SetFades(fades)
            new.SetClipColor("Orange")
            log("%s: landet auf %s (%.1f Hz) → Varispeed %+.2f Halbtöne = %s, %.2f s statt %.2f s, Ende bleibt auf %s" % (
                name, info["note"], info["hz"], shift, target, rinfo["seconds"], seconds, frames_to_tc(end, fps)))
            changed.append(new.GetUniqueId())
    finally:
        shutil.rmtree(tmp, ignore_errors=True)
    return changed


def frames_to_tc(frames, fps):
    nominal = int(round(fps))
    f = int(frames)
    return "%02d:%02d:%02d:%02d" % (f // (3600 * nominal), f // (60 * nominal) % 60, f // nominal % 60, f % nominal)


# ---------------------------------------------------------------- UI
def run_ui():
    ui = fusion.UIManager  # noqa: F821 – provided by Resolve
    disp = bmd.UIDispatcher(ui)  # noqa: F821
    win = disp.AddWindow({"WindowTitle": TITLE, "ID": "LZT", "Geometry": [200, 200, 560, 720]}, ui.VGroup({"Spacing": 6}, [
        ui.Label({"Text": "<b>LZ / Transition Designer</b> – Effekt passend zur Musik am Schnitt", "WordWrap": True}),
        ui.HGroup([ui.Label({"Text": "Typ", "Weight": 0.3}), ui.ComboBox({"ID": "Type"})]),
        ui.HGroup([ui.Label({"Text": "Länge (s)", "Weight": 0.3}), ui.DoubleSpinBox({"ID": "Dur", "Minimum": 0.25, "Maximum": 30, "Value": 3, "SingleStep": 0.25})]),
        ui.HGroup([ui.Label({"Text": "Wo", "Weight": 0.3}), ui.ComboBox({"ID": "Scope"})]),
        ui.HGroup([ui.Label({"Text": "Musikspuren", "Weight": 0.3}), ui.LineEdit({"ID": "Tracks", "PlaceholderText": "leer = alle, sonst z. B. 2,3"})]),
        ui.HGroup([ui.CheckBox({"ID": "Snap", "Text": "Länge auf Beats", "Checked": True}), ui.CheckBox({"ID": "Pad", "Text": "Pad danach"})]),
        ui.HGroup([ui.Button({"ID": "Go", "Text": "Erzeugen und platzieren"}), ui.Button({"ID": "Var", "Text": "Neue Variante"})]),
        ui.Label({"Text": "<b>Vorhandene Clips stimmen</b> – ausgewählte Audioclips landen auf dem Zielton", "WordWrap": True}),
        ui.HGroup([ui.Label({"Text": "Zielton", "Weight": 0.3}), ui.ComboBox({"ID": "Target"}), ui.Button({"ID": "Tune", "Text": "Ausgewählte stimmen"})]),
        ui.TextEdit({"ID": "Log", "ReadOnly": True, "Weight": 2}),
    ]))
    itm = win.GetItems()
    for _, label in TYPES:
        itm["Type"].AddItem(label)
    for _, label in SCOPES:
        itm["Scope"].AddItem(label)
    for n in ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "H"]:
        itm["Target"].AddItem(n)
    itm["Target"].CurrentIndex = 7
    state = {"seed": 42}

    def log(msg):
        itm["Log"].Append(msg)

    def run(_=None):
        itm["Log"].PlainText = ""
        try:
            wanted = [int(x) for x in itm["Tracks"].Text.replace(" ", "").split(",") if x]
        except ValueError:
            log("Musikspuren: Nummern mit Komma, z. B. 2,3")
            return
        opts = {"type": TYPES[itm["Type"].CurrentIndex][0], "duration": itm["Dur"].Value,
                "scope": SCOPES[itm["Scope"].CurrentIndex][0], "tracks": wanted,
                "snap": itm["Snap"].Checked, "pad": itm["Pad"].Checked, "seed": state["seed"]}
        try:
            generate(opts, log)
        except Exception as e:  # shown to the editor, not swallowed
            log("Fehler: %s" % e)

    def variant(ev):
        state["seed"] += 1
        run(ev)

    def tune(_=None):
        itm["Log"].PlainText = ""
        try:
            tune_items({"target": itm["Target"].CurrentText}, log)
        except Exception as e:
            log("Fehler: %s" % e)

    win.On.Tune.Clicked = tune
    win.On.LZT.Close = lambda ev: disp.ExitLoop()
    win.On.Go.Clicked = run
    win.On.Var.Clicked = variant
    win.Show()
    disp.RunLoop()
    win.Hide()


if __name__ == "__main__" or "fusion" in globals():
    if "fusion" in globals() and "bmd" in globals() and not os.environ.get("LZT_HEADLESS"):
        run_ui()
    else:
        opts = json.loads(os.environ.get("LZT_OPTS", "{}"))
        (tune_items if opts.get("action") == "tune" else generate)(opts)
