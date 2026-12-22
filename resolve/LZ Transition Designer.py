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

Needs: lz_transition and ffmpeg. The installers (macOS .pkg in the DMG, Windows setup) put both
next to each other; install-resolve.sh / .ps1 remain for builds from source.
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
import wave

TITLE = "LZ Transition Designer"
FX_TRACK = "LZ FX"
BIN_NAME = "LZ Transitions"
PREFIX = "LZT_"
PAD_PREFIX = "LZP_"
PAD_BIN = "LZ Pads"
PAD_TRACKS = [("base", "LZ Pad Grund"), ("chord", "LZ Pad Akkord"), ("shimmer", "LZ Pad Glanz")]
PAD_PRESETS = [("warm", "Warm"), ("airy", "Luftig"), ("choir", "Chor"), ("shimmer", "Glanz"), ("drone", "Grundton (Drone)"), ("glass", "Glas")]
PAD_RANGES = [("inout", "In/Out-Punkte der Timeline"), ("selection", "Ausgewählte Clips"), ("timeline", "Ganze Timeline")]
PAD_CHORDS = [("hold", "Grundakkord halten"), ("follow", "Tonart folgt der Musik"), ("cuts", "Akkordfolge, Wechsel an den Schnitten"), ("custom", "Eigene Akkorde (Feld unten)")]
TUNE_METHODS = [("auto", "Automatisch"), ("resolve", "Resolve-Pitch (Clip)"), ("stretch", "Signalsmith (Kopie, gleiche Länge)"), ("varispeed", "Varispeed (Kopie, wie Tonband)")]
KEY_NAMES = ["C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "H"]
MEASURE_SECONDS = 60.0
FFMPEG_MISSING = ("ffmpeg fehlt – bitte den Installer erneut ausführen (macOS: „Plugins und Resolve installieren.pkg“ "
                  "aus dem DMG, Windows: Setup mit „Resolve-Skript“)")
FOLLOW_SECONDS = 300.0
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
    if platform.system() == "Darwin":  # installed for all users by the .pkg in the DMG
        candidates.append(os.path.join("/Library/Application Support/LZ/TransitionDesigner", exe))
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


def named_track(timeline, name, create=True):
    for i in range(1, timeline.GetTrackCount("audio") + 1):
        if timeline.GetTrackName("audio", i) == name:
            return i
    if not create:
        return None
    if not timeline.AddTrack("audio", "stereo"):
        raise RuntimeError("Audiospur konnte nicht angelegt werden")
    idx = timeline.GetTrackCount("audio")
    timeline.SetTrackName("audio", idx, name)
    return idx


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
    own = {FX_TRACK} | {name for _, name in PAD_TRACKS}
    out = []
    for i in range(1, timeline.GetTrackCount("audio") + 1):
        if timeline.GetTrackName("audio", i) in own or not timeline.GetIsTrackEnabled("audio", i):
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


def clip_pitch(item):
    """Semitones of the clip's Pitch setting in the inspector (0 when off)."""
    try:
        p = item.GetProperties() or {}
        if not p.get("AudioPitchEnabled", True):
            return 0.0
        return float(p.get("AudioPitchSemiTones", 0) or 0) + float(p.get("AudioPitchCents", 0) or 0) / 100.0
    except Exception:
        return 0.0


def clip_gain_db(item):
    try:
        return float((item.GetProperties() or {}).get("AudioVolume", 0) or 0)
    except Exception:
        return 0.0


def decode(ffmpeg, path, start, seconds, semitones=0.0, gain_db=0.0):
    filters = []
    if abs(semitones) > 0.004:
        # Pitch like the clip's Pitch setting: resample for the pitch, atempo restores the length.
        r = 2 ** (semitones / 12.0)
        filters += ["aresample=%d" % RATE, "asetrate=%.3f" % (RATE * r), "aresample=%d" % RATE, "atempo=%.6f" % (1 / r)]
    if abs(gain_db) > 0.01:
        filters.append("volume=%.2fdB" % gain_db)
    cmd = [ffmpeg, "-v", "error", "-nostdin", "-ss", "%.6f" % max(0.0, start), "-t", "%.6f" % seconds,
           "-i", path, "-map", "0:a:0?"] + (["-af", ",".join(filters)] if filters else []) + [
           "-ac", "2", "-ar", str(RATE), "-f", "f32le", "-"]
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
            pcm = decode(ffmpeg, path, src, (hi - lo) / fps, clip_pitch(item), clip_gain_db(item))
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
        raise RuntimeError(FFMPEG_MISSING)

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
            method = opts.get("method") or "auto"
            if method == "auto":
                # Resolve's clip pitch leaves deep sub tones in place; Signalsmith moves everything, length stays.
                method = "stretch" if info["hz"] < 70 else "resolve"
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
            # Rendered copy: Signalsmith Stretch (polyphonic, same length) or tape-style varispeed.
            outdir = os.path.join(os.path.expanduser("~"), "Documents", TITLE, project.GetName())
            os.makedirs(outdir, exist_ok=True)
            base = os.path.splitext(os.path.basename(path))[0]
            out = os.path.join(outdir, "%s%s_auf_%s.wav" % (PREFIX, base, target.replace("#", "is")))
            if os.path.exists(out):
                out = out[:-4] + "_%d.wav" % int(time.time())
            res = subprocess.run([cli, "retune", wav, "%.4f" % shift, out] + (["--varispeed"] if method == "varispeed" else []) + ["--fps", repr(fps)], stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=120)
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
            if method == "varispeed":
                log("%s: landet auf %s (%.1f Hz) → Varispeed %+.2f Halbtöne = %s, %.2f s statt %.2f s, Ende bleibt auf %s" % (
                    name, info["note"], info["hz"], shift, target, rinfo["seconds"], seconds, frames_to_tc(end, fps)))
            else:
                log("%s: landet auf %s (%.1f Hz) → Signalsmith %+.2f Halbtöne = %s, Länge gleich, Ende bleibt auf %s" % (
                    name, info["note"], info["hz"], shift, target, frames_to_tc(end, fps)))
            changed.append(new.GetUniqueId())
    finally:
        shutil.rmtree(tmp, ignore_errors=True)
    return changed


# ---------------------------------------------------------------- shared helpers for measuring and pads
def _context():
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
        raise RuntimeError(FFMPEG_MISSING)
    return project, timeline, cli, ffmpeg


def run_json(args, timeout=300):
    res = subprocess.run(args, stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=timeout)
    try:
        info = json.loads(res.stdout.decode("utf-8", "replace").strip().splitlines()[-1])
    except (ValueError, IndexError):
        info = {"ok": False}
    if not info.get("ok"):
        info["error"] = res.stderr.decode("utf-8", "replace").strip() or "keine Antwort"
    return info


def key_text(info):
    k = info.get("key")
    if not k:
        return "Tonart: nicht erkennbar"
    c = k["confidence"]
    level = "sicher" if c >= 0.12 else "wahrscheinlich" if c >= 0.05 else "unsicher"
    alt = ", ".join(x["name"] for x in k.get("candidates", [])[1:3])
    return "Tonart: %s (%s, Abstand %.2f; danach %s)" % (k["name"], level, c, alt)


def measurement_text(info, target):
    lines = []
    land = info.get("landing")
    if land:
        lines.append("Landeton: %s · %.1f Hz · %+.0f Cent · bis %s: %+.2f Halbtöne%s" % (
            land["note"], land["hz"], land["cents"], target, land["shift"], "  ✓ passt" if abs(land["shift"]) < 0.1 else ""))
    else:
        lines.append("Landeton: kein klarer Ton am Ende")
    lines.append(key_text(info))
    if info.get("chord"):
        lines.append("Akkord: %s" % info["chord"]["name"])
    t = info.get("tuning", {})
    if t.get("confidence", 0) >= 0.3:
        lines.append("Stimmung: %+.0f Cent gegen A = 440 Hz" % t["cents"])
    extra = "Pegel: RMS %.1f dB · Spitze %.1f dB" % (info.get("rmsDb", -120), info.get("peakDb", -120))
    if info.get("bpm", 0) > 0:
        extra += " · %.0f BPM" % info["bpm"]
    lines.append(extra)
    segs = info.get("segments") or []
    if len(segs) > 1:
        lines.append("Tonartverlauf: " + " · ".join("%s ab %.0f s" % (g["name"], g["start"]) for g in segs))
    return lines


def measure_wav(cli, path, target):
    return run_json([cli, "measure", path, target], timeout=120)


# ---------------------------------------------------------------- "Nur messen"
def measure_action(opts, log=print):
    """Measures without changing anything: selected audio clips, otherwise the music around the playhead."""
    project, timeline, cli, ffmpeg = _context()
    target = opts.get("target", "G")
    fps = frame_rate(timeline)
    items = [i for i in (timeline.GetSelectedClips() or []) if i.GetTrackTypeAndIndex()[0] == "audio"]
    tmp = tempfile.mkdtemp(prefix="lzt_")
    results = []
    try:
        if items:
            for item in items:
                mpi = item.GetMediaPoolItem()
                path = mpi.GetClipProperty("File Path") if mpi else ""
                if not path or not os.path.isfile(path):
                    log("%s: keine Quelldatei" % item.GetName())
                    continue
                seconds = min((item.GetEnd() - item.GetStart()) / fps, 300.0)
                start = source_seconds(item, clip_fps_of(mpi, fps)) + (item.GetEnd() - item.GetStart()) / fps - seconds
                wav = os.path.join(tmp, "clip.wav")
                pitch = clip_pitch(item)
                write_float_wav(wav, decode(ffmpeg, path, start, seconds, pitch))
                info = measure_wav(cli, wav, target)
                tr = item.GetTrackTypeAndIndex()[1]
                log("<b>%s</b> (A%d, %s–%s)" % (item.GetName(), tr, frames_to_tc(item.GetStart(), fps), frames_to_tc(item.GetEnd(), fps)))
                if not info.get("ok"):
                    log("  Fehler: %s" % info.get("error"))
                    continue
                for line in measurement_text(info, target):
                    log("  " + line)
                if pitch:
                    log("  (gemessen mit der Pitch-Einstellung des Clips: %+.2f Halbtöne)" % pitch)
                results.append(info)
        else:
            tracks = music_tracks(timeline, opts.get("tracks"))
            head = playhead_frame(timeline, fps)
            ctx = CONTEXT_SECONDS * fps
            log("Kein Clip ausgewählt – Musik am Playhead %s (A%s)" % (frames_to_tc(head, fps), ",A".join(map(str, tracks)) or "–"))
            for label, (a, b) in (("davor", (head - ctx, head)), ("danach", (head, head + ctx))):
                a = max(a, timeline.GetStartFrame())
                if b <= a:
                    continue
                mix, used = render_window(timeline, tracks, ffmpeg, fps, a, b, log)
                if not used:
                    log("<b>%s</b>: keine Musik" % label)
                    continue
                wav = os.path.join(tmp, label + ".wav")
                write_float_wav(wav, mix)
                info = measure_wav(cli, wav, target)
                log("<b>%s</b> (%s–%s)" % (label, frames_to_tc(a, fps), frames_to_tc(b, fps)))
                for line in (measurement_text(info, target) if info.get("ok") else ["Fehler: %s" % info.get("error")]):
                    log("  " + line)
                results.append(info)
    finally:
        shutil.rmtree(tmp, ignore_errors=True)
    log("Nur gemessen, nichts verändert.")
    return results


# ---------------------------------------------------------------- pad generator ("Tonerzeuger")
def pad_range(timeline, how, fps):
    start, end = timeline.GetStartFrame(), timeline.GetEndFrame()
    if how == "inout":
        marks = timeline.GetMarkInOut() or {}
        m = marks.get("video") or marks.get("audio") or {}
        if "in" not in m or "out" not in m:
            raise RuntimeError("Keine In/Out-Punkte gesetzt (I und O in der Timeline)")
        return start + int(m["in"]), start + int(m["out"]) + 1
    if how == "selection":
        sel = timeline.GetSelectedClips() or []
        if not sel:
            raise RuntimeError("Keine Clips ausgewählt")
        return int(min(i.GetStart() for i in sel)), int(max(i.GetEnd() for i in sel))
    return start, end


def measure_range(timeline, tracks, ffmpeg, cli, fps, a, b, tmp, log):
    """Key and tuning of the music in [a, b); at most MEASURE_SECONDS from the middle."""
    span = MEASURE_SECONDS * fps
    if b - a > span:
        mid = (a + b) / 2
        a, b = int(mid - span / 2), int(mid + span / 2)
    mix, used = render_window(timeline, tracks, ffmpeg, fps, a, b, log)
    if not used:
        return None
    wav = os.path.join(tmp, "range.wav")
    write_float_wav(wav, mix)
    info = measure_wav(cli, wav, "G")
    return info if info.get("ok") else None


def slice_wav(src, dst, first, count):
    with wave.open(src, "rb") as r:
        params = r.getparams()
        r.setpos(min(first, r.getnframes()))
        data = r.readframes(count)
    with wave.open(dst, "wb") as w:
        w.setparams(params)
        w.writeframes(data)


def generate_pads(opts, log=print):
    project, timeline, cli, ffmpeg = _context()
    fps = frame_rate(timeline)
    a, b = pad_range(timeline, opts.get("range", "timeline"), fps)
    if b - a < fps:
        raise RuntimeError("Bereich kürzer als eine Sekunde")
    seconds = (b - a) / fps
    if seconds > 600:
        raise RuntimeError("Bereich länger als 10 Minuten – In/Out-Punkte setzen")
    tmp = tempfile.mkdtemp(prefix="lzp_")
    try:
        key, minor, cents = opts.get("key"), opts.get("minor", True), float(opts.get("cents", 0) or 0)
        if key is None or key == "auto":
            tracks = music_tracks(timeline, opts.get("tracks"))
            info = measure_range(timeline, tracks, ffmpeg, cli, fps, a, b, tmp, log)
            if not info or not info.get("key"):
                raise RuntimeError("Tonart der Musik nicht messbar – Tonart von Hand wählen")
            k = info["key"]
            key, minor = KEY_NAMES[k["tonic"]], k["minor"]
            log(key_text(info))
            if not k.get("reliable"):
                log("  Messung unsicher – bei Bedarf Tonart von Hand wählen")
            if opts.get("follow_tuning", True) and info.get("tuning", {}).get("confidence", 0) >= 0.3:
                cents = info["tuning"]["cents"]
                log("  Stimmung der Musik übernommen: %+.0f Cent" % cents)
        cuts = [c for c in video_cuts(timeline, only_v1=True) if a < c < b]
        mode = opts.get("chords", "hold")
        if mode == "follow":
            chords = follow_progression(timeline, cli, ffmpeg, fps, a, b, cuts, opts, tmp, log)
        elif mode == "custom":
            chords = (opts.get("progression") or "").strip()
            if not chords:
                raise RuntimeError("Eigene Akkorde: z. B. „Gm Eb Bb F“ oder „i VI III VII“")
        elif mode == "cuts":
            chords = "i VI III VII" if minor else "I V vi IV"
        else:
            chords = "i" if minor else "I"
        per_cut = mode == "cuts" or (mode == "custom" and opts.get("custom_at_cuts", True) and ":" not in chords)
        layers = [l for l, _ in PAD_TRACKS if l in opts.get("layers", ["base", "chord", "shimmer"])]
        if not layers:
            raise RuntimeError("Keine Schicht gewählt")
        outdir = os.path.join(os.path.expanduser("~"), "Documents", TITLE, project.GetName(), "Pads")
        os.makedirs(outdir, exist_ok=True)
        stamp = "%s_%d" % (frames_to_tc(a, fps).replace(":", "-"), int(time.time()))
        out = os.path.join(outdir, "%spad_%s.wav" % (PAD_PREFIX, stamp))
        args = [cli, "pad", "--chords", chords, "--key", key, "--minor" if minor else "--major",
                "--seconds", "%.6f" % seconds, "--preset", opts.get("preset", "warm"), "--layers", ",".join(layers), "--stems",
                "--cents", "%.2f" % cents, "--fade-in", str(opts.get("fade_in", 2.0)), "--fade-out", str(opts.get("fade_out", 3.0)),
                "--gain", str(opts.get("gain", -18.0)), "--movement", str(opts.get("movement", 0.5)), "--seed", str(opts.get("seed", 1)),
                "--out", out]
        if per_cut and cuts:
            args += ["--cuts", ",".join("%.6f" % ((c - a) / fps) for c in cuts)]
        info = run_json(args, timeout=600)
        if not info.get("ok"):
            raise RuntimeError("Pad-Erzeugung: %s" % info.get("error"))
        log("%s · %s · %.1f s · %s" % (keyName_de(key, minor), dict(PAD_PRESETS).get(info["preset"], info["preset"]), info["seconds"],
                                        " → ".join(c["name"] for c in info["chords"][:12]) + (" …" if len(info["chords"]) > 12 else "")))
        # One clip per section between cuts ("einzeln") or one clip per layer.
        bounds = [a] + (cuts if opts.get("split", True) and cuts else []) + [b]
        media_pool = project.GetMediaPool()
        root = media_pool.GetRootFolder()
        folder = next((f for f in (root.GetSubFolderList() or []) if f.GetName() == PAD_BIN), None) or media_pool.AddSubFolder(root, PAD_BIN)
        placed = 0
        for layer in layers:
            stem = info.get("stems", {}).get(layer)
            if not stem:
                continue
            track = named_track(timeline, dict(PAD_TRACKS)[layer])
            old = [i for i in (timeline.GetItemListInTrack("audio", track) or [])
                   if i.GetName().startswith(PAD_PREFIX) and i.GetStart() < b and i.GetEnd() > a]
            if old:
                timeline.DeleteClips(old, False)
            files, records = [], []
            for s0, s1 in zip(bounds, bounds[1:]):
                f0 = int(round((s0 - a) / fps * RATE))
                f1 = int(round((s1 - a) / fps * RATE))
                part = stem[:-4] + "_%s.wav" % frames_to_tc(s0, fps).replace(":", "-") if len(bounds) > 2 else stem
                if len(bounds) > 2:
                    slice_wav(stem, part, f0, f1 - f0)
                files.append(part)
                records.append(s0)
            media_pool.SetCurrentFolder(folder)
            clips = media_pool.ImportMedia(files) or []
            by_path = {c.GetClipProperty("File Path"): c for c in clips}
            for path, rec in zip(files, records):
                clip = by_path.get(path)
                if not clip:
                    log("  Import fehlgeschlagen: %s" % os.path.basename(path))
                    continue
                items = media_pool.AppendToTimeline([{"mediaPoolItem": clip, "mediaType": 2, "trackIndex": track, "recordFrame": rec}]) or []
                for it in items:
                    it.SetClipColor("Teal")
                placed += len(items)
            log("  %s: %d Clip(s)%s" % (dict(PAD_TRACKS)[layer], len(files), ", alte ersetzt" if old else ""))
        log("Fertig: %d Pad-Clip(s) von %s bis %s. Dateien: %s" % (placed, frames_to_tc(a, fps), frames_to_tc(b, fps), outdir))
        return placed
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


def follow_progression(timeline, cli, ffmpeg, fps, a, b, cuts, opts, tmp, log):
    """Chords that follow the key of the music over time: the tonic chord of every key segment,
    changes moved onto the nearest V1 cut within 1.5 s."""
    if (b - a) / fps > FOLLOW_SECONDS:
        raise RuntimeError("„Tonart folgt der Musik“ geht bis %d s – In/Out-Punkte setzen" % FOLLOW_SECONDS)
    tracks = music_tracks(timeline, opts.get("tracks"))
    mix, used = render_window(timeline, tracks, ffmpeg, fps, a, b, log)
    if not used:
        raise RuntimeError("Keine Musik im Bereich")
    wav = os.path.join(tmp, "follow.wav")
    write_float_wav(wav, mix)
    info = run_json([cli, "keys", wav], timeout=300)
    segs = info.get("segments") or []
    if not info.get("ok") or not segs:
        raise RuntimeError("Tonartverlauf nicht messbar – Tonart von Hand wählen")
    cut_s = [(c - a) / fps for c in cuts]
    bounds = [0.0]
    for g in segs[1:]:
        t = g["start"]
        near = min(cut_s, key=lambda c: abs(c - t)) if cut_s else None
        bounds.append(near if near is not None and abs(near - t) <= 1.5 and near > bounds[-1] + 0.5 else t)
    bounds.append((b - a) / fps)
    parts = []
    for g, s0, s1 in zip(segs, bounds, bounds[1:]):
        if s1 - s0 > 0.05:
            parts.append("%s%s:%.3f" % (KEY_NAMES[g["tonic"]], "m" if g["minor"] else "", s1 - s0))
    log("Tonartverlauf: " + " · ".join("%s ab %.1f s (%.2f)" % (g["name"], s0, g["confidence"]) for g, s0 in zip(segs, bounds)))
    if all(g["confidence"] < 0.05 for g in segs):
        log("  Messung unsicher – bei Bedarf Tonart von Hand wählen")
    return " ".join(parts)


def keyName_de(key, minor):  # noqa: N802
    de = {"C": "C", "C#": "Cis", "D": "D", "Eb": "Es", "E": "E", "F": "F", "F#": "Fis", "G": "G", "Ab": "As", "A": "A", "Bb": "B", "H": "H"}
    return "%s-%s" % (de.get(key, key), "Moll" if minor else "Dur")


def frames_to_tc(frames, fps):
    nominal = int(round(fps))
    f = int(frames)
    return "%02d:%02d:%02d:%02d" % (f // (3600 * nominal), f // (60 * nominal) % 60, f // nominal % 60, f % nominal)


# ---------------------------------------------------------------- UI
def run_ui():
    ui = fusion.UIManager  # noqa: F821 – provided by Resolve
    disp = bmd.UIDispatcher(ui)  # noqa: F821
    win = disp.AddWindow({"WindowTitle": TITLE, "ID": "LZT", "Geometry": [200, 100, 620, 940]}, ui.VGroup({"Spacing": 6}, [
        ui.Label({"Text": "<b>LZ / Transition Designer</b> – Effekt passend zur Musik am Schnitt", "WordWrap": True}),
        ui.HGroup([ui.Label({"Text": "Typ", "Weight": 0.3}), ui.ComboBox({"ID": "Type"})]),
        ui.HGroup([ui.Label({"Text": "Länge (s)", "Weight": 0.3}), ui.DoubleSpinBox({"ID": "Dur", "Minimum": 0.25, "Maximum": 30, "Value": 3, "SingleStep": 0.25})]),
        ui.HGroup([ui.Label({"Text": "Wo", "Weight": 0.3}), ui.ComboBox({"ID": "Scope"})]),
        ui.HGroup([ui.Label({"Text": "Musikspuren", "Weight": 0.3}), ui.LineEdit({"ID": "Tracks", "PlaceholderText": "leer = alle, sonst z. B. 2,3"})]),
        ui.HGroup([ui.CheckBox({"ID": "Snap", "Text": "Länge auf Beats", "Checked": True}), ui.CheckBox({"ID": "Pad", "Text": "Pad danach"})]),
        ui.HGroup([ui.Button({"ID": "Go", "Text": "Erzeugen und platzieren"}), ui.Button({"ID": "Var", "Text": "Neue Variante"})]),
        ui.Label({"Text": "<b>Vorhandene Clips stimmen</b> – ausgewählte Audioclips landen auf dem Zielton", "WordWrap": True}),
        ui.HGroup([ui.Label({"Text": "Zielton", "Weight": 0.3}), ui.ComboBox({"ID": "Target"}), ui.Button({"ID": "Measure", "Text": "Nur messen"}), ui.Button({"ID": "Tune", "Text": "Ausgewählte stimmen"})]),
        ui.HGroup([ui.Label({"Text": "Stimmen mit", "Weight": 0.3}), ui.ComboBox({"ID": "TMethod"})]),
        ui.Label({"Text": "Nur messen: ausgewählte Audioclips, sonst die Musik 4 s vor und nach dem Playhead. Ändert nichts.", "WordWrap": True}),
        ui.Label({"Text": "<b>Tonerzeuger</b> – Pads in der Tonart der Musik, je Schicht eine eigene Spur", "WordWrap": True}),
        ui.HGroup([ui.Label({"Text": "Bereich", "Weight": 0.3}), ui.ComboBox({"ID": "PRange"})]),
        ui.HGroup([ui.Label({"Text": "Tonart", "Weight": 0.3}), ui.ComboBox({"ID": "PKey"}), ui.ComboBox({"ID": "PMode"})]),
        ui.HGroup([ui.Label({"Text": "Akkorde", "Weight": 0.3}), ui.ComboBox({"ID": "PChords"})]),
        ui.HGroup([ui.Label({"Text": "Eigene Akkorde", "Weight": 0.3}), ui.LineEdit({"ID": "PProg", "PlaceholderText": "Gm Eb Bb F · i VI III VII · Gm:4 Eb:2"})]),
        ui.HGroup([ui.Label({"Text": "Klang", "Weight": 0.3}), ui.ComboBox({"ID": "PPreset"})]),
        ui.HGroup([ui.CheckBox({"ID": "LBase", "Text": "Grund", "Checked": True}), ui.CheckBox({"ID": "LChord", "Text": "Akkord", "Checked": True}),
                   ui.CheckBox({"ID": "LShim", "Text": "Glanz", "Checked": True}), ui.CheckBox({"ID": "PSplit", "Text": "Einzeln je Schnitt", "Checked": True})]),
        ui.HGroup([ui.Label({"Text": "Pegel dB", "Weight": 0.3}), ui.DoubleSpinBox({"ID": "PGain", "Minimum": -40, "Maximum": -3, "Value": -18, "SingleStep": 1}),
                   ui.Label({"Text": "Bewegung", "Weight": 0.3}), ui.DoubleSpinBox({"ID": "PMove", "Minimum": 0, "Maximum": 1, "Value": 0.5, "SingleStep": 0.1})]),
        ui.HGroup([ui.Label({"Text": "Einblenden s", "Weight": 0.3}), ui.DoubleSpinBox({"ID": "PIn", "Minimum": 0, "Maximum": 20, "Value": 2, "SingleStep": 0.5}),
                   ui.Label({"Text": "Ausblenden s", "Weight": 0.3}), ui.DoubleSpinBox({"ID": "POut", "Minimum": 0, "Maximum": 20, "Value": 3, "SingleStep": 0.5})]),
        ui.HGroup([ui.CheckBox({"ID": "PTune", "Text": "Stimmung der Musik übernehmen", "Checked": True}),
                   ui.Button({"ID": "Pads", "Text": "Pads erzeugen"}), ui.Button({"ID": "PVar", "Text": "Neue Variante"})]),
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
    for _, label in TUNE_METHODS:
        itm["TMethod"].AddItem(label)
    for _, label in PAD_RANGES:
        itm["PRange"].AddItem(label)
    itm["PRange"].CurrentIndex = 2
    itm["PKey"].AddItem("Automatisch (gemessen)")
    for n in KEY_NAMES:
        itm["PKey"].AddItem(n)
    itm["PMode"].AddItem("Moll")
    itm["PMode"].AddItem("Dur")
    for _, label in PAD_CHORDS:
        itm["PChords"].AddItem(label)
    for _, label in PAD_PRESETS:
        itm["PPreset"].AddItem(label)
    state = {"seed": 42, "padSeed": 1}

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
            tune_items({"target": itm["Target"].CurrentText, "method": TUNE_METHODS[itm["TMethod"].CurrentIndex][0]}, log)
        except Exception as e:
            log("Fehler: %s" % e)

    def tracks_or_log():
        try:
            return [int(x) for x in itm["Tracks"].Text.replace(" ", "").split(",") if x]
        except ValueError:
            log("Musikspuren: Nummern mit Komma, z. B. 2,3")
            return None

    def measure(_=None):
        itm["Log"].PlainText = ""
        wanted = tracks_or_log()
        if wanted is None:
            return
        try:
            measure_action({"target": itm["Target"].CurrentText, "tracks": wanted}, log)
        except Exception as e:
            log("Fehler: %s" % e)

    def pads(_=None):
        itm["Log"].PlainText = ""
        wanted = tracks_or_log()
        if wanted is None:
            return
        layers = [l for l, box in (("base", "LBase"), ("chord", "LChord"), ("shimmer", "LShim")) if itm[box].Checked]
        opts = {"range": PAD_RANGES[itm["PRange"].CurrentIndex][0],
                "key": "auto" if itm["PKey"].CurrentIndex == 0 else itm["PKey"].CurrentText,
                "minor": itm["PMode"].CurrentIndex == 0, "chords": PAD_CHORDS[itm["PChords"].CurrentIndex][0],
                "progression": itm["PProg"].Text, "preset": PAD_PRESETS[itm["PPreset"].CurrentIndex][0], "layers": layers,
                "split": itm["PSplit"].Checked, "gain": itm["PGain"].Value, "movement": itm["PMove"].Value,
                "fade_in": itm["PIn"].Value, "fade_out": itm["POut"].Value, "follow_tuning": itm["PTune"].Checked,
                "tracks": wanted, "seed": state["padSeed"]}
        try:
            generate_pads(opts, log)
        except Exception as e:
            log("Fehler: %s" % e)

    def pad_variant(ev):
        state["padSeed"] += 1
        pads(ev)

    win.On.Measure.Clicked = measure
    win.On.Pads.Clicked = pads
    win.On.PVar.Clicked = pad_variant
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
        actions = {"tune": tune_items, "measure": measure_action, "pads": generate_pads}
        actions.get(opts.get("action"), generate)(opts)
