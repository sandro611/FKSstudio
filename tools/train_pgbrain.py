#!/usr/bin/env python3
"""
train_pgbrain.py - Standalone PlasticGen (.pgbrain v1) genre model trainer.

Scans a folder of MIDI (.mid/.midi) and/or PCM WAV (.wav) files and extracts
statistical arrangement, role-activity, and spectral/dynamic targets into a
.pgbrain JSON file ready for FKSstudio's PlasticGen "LOAD BRAIN" button.

Pure Python standard library (uses numpy automatically if installed for faster
WAV FFT analysis).

Usage:
    python3 train_pgbrain.py --input ./tracks --name "Deep Techno" --genre "Techno" --output deep_techno.pgbrain
"""

from __future__ import annotations

import argparse
import json
import math
import struct
import sys
import wave
from pathlib import Path
from typing import Dict, List, Optional, Tuple

try:
    import numpy as np  # type: ignore
    HAS_NUMPY = True
except ImportError:
    HAS_NUMPY = False

SECTIONS = ["Intro", "Verse", "Build", "DropChorus", "Breakdown", "Outro"]
ROLES = ["KickDrums", "BassSub", "ChordsKeys", "LeadSynth", "Vocals", "FXAmbience"]

DEFAULT_PROFILES: Dict[str, dict] = {
    "Rock":        {"subRatio": 0.21, "lowMidRatio": 0.24, "highMidRatio": 0.35, "airRatio": 0.20, "idealCrestDb": 10.0, "maxLowMidMudDb": -19.0, "requiresTightMonoSub": False},
    "Pop":         {"subRatio": 0.27, "lowMidRatio": 0.20, "highMidRatio": 0.28, "airRatio": 0.25, "idealCrestDb":  9.0, "maxLowMidMudDb": -20.5, "requiresTightMonoSub": True},
    "Electronic":  {"subRatio": 0.32, "lowMidRatio": 0.18, "highMidRatio": 0.25, "airRatio": 0.25, "idealCrestDb":  7.5, "maxLowMidMudDb": -21.0, "requiresTightMonoSub": True},
    "Techno":      {"subRatio": 0.37, "lowMidRatio": 0.19, "highMidRatio": 0.22, "airRatio": 0.22, "idealCrestDb":  7.0, "maxLowMidMudDb": -21.5, "requiresTightMonoSub": True},
    "House":       {"subRatio": 0.34, "lowMidRatio": 0.18, "highMidRatio": 0.24, "airRatio": 0.24, "idealCrestDb":  7.5, "maxLowMidMudDb": -21.0, "requiresTightMonoSub": True},
    "Trance":      {"subRatio": 0.31, "lowMidRatio": 0.17, "highMidRatio": 0.26, "airRatio": 0.26, "idealCrestDb":  7.0, "maxLowMidMudDb": -21.5, "requiresTightMonoSub": True},
    "R&B":         {"subRatio": 0.33, "lowMidRatio": 0.21, "highMidRatio": 0.24, "airRatio": 0.22, "idealCrestDb":  9.0, "maxLowMidMudDb": -20.0, "requiresTightMonoSub": True},
    "Dubstep":     {"subRatio": 0.38, "lowMidRatio": 0.17, "highMidRatio": 0.24, "airRatio": 0.21, "idealCrestDb":  5.5, "maxLowMidMudDb": -22.0, "requiresTightMonoSub": True},
    "Drum & Bass": {"subRatio": 0.36, "lowMidRatio": 0.17, "highMidRatio": 0.24, "airRatio": 0.23, "idealCrestDb":  6.0, "maxLowMidMudDb": -21.5, "requiresTightMonoSub": True},
    "Electro":     {"subRatio": 0.33, "lowMidRatio": 0.18, "highMidRatio": 0.25, "airRatio": 0.24, "idealCrestDb":  6.5, "maxLowMidMudDb": -21.0, "requiresTightMonoSub": True},
    "Hip-Hop":     {"subRatio": 0.37, "lowMidRatio": 0.20, "highMidRatio": 0.22, "airRatio": 0.21, "idealCrestDb":  8.0, "maxLowMidMudDb": -20.5, "requiresTightMonoSub": True},
    "Hardcore":    {"subRatio": 0.34, "lowMidRatio": 0.21, "highMidRatio": 0.26, "airRatio": 0.19, "idealCrestDb":  5.0, "maxLowMidMudDb": -21.0, "requiresTightMonoSub": True},
}


def clamp(v: float, lo: float, hi: float) -> float:
    return max(lo, min(hi, v))


def lin_to_db(lin: float) -> float:
    return -90.0 if lin <= 1.0e-5 else max(-90.0, 20.0 * math.log10(lin))


# ---------------------------------------------------------------------------
# Pure-Python Standard MIDI File (SMF) parser
# ---------------------------------------------------------------------------
def read_vlq(data: bytes, pos: int) -> Tuple[int, int]:
    val = 0
    while pos < len(data):
        b = data[pos]
        pos += 1
        val = (val << 7) | (b & 0x7F)
        if not (b & 0x80):
            break
    return val, pos


def classify_midi_track(name: str, notes: List[Tuple[float, int, int, int]]) -> str:
    low = name.lower()
    if any(k in low for k in ("kick", "drum", "perc", "hat", "snare", "clap", "beat", "top")):
        return "KickDrums"
    if any(k in low for k in ("bass", "sub", "808", "reese")):
        return "BassSub"
    if any(k in low for k in ("chord", "pad", "key", "piano", "organ", "rhodes", "string")):
        return "ChordsKeys"
    if any(k in low for k in ("vox", "vocal", "voice", "choir", "acapella")):
        return "Vocals"
    if any(k in low for k in ("fx", "riser", "sweep", "amb", "noise", "atmos", "impact")):
        return "FXAmbience"
    if any(k in low for k in ("lead", "synth", "arp", "pluck", "melody", "stab")):
        return "LeadSynth"

    if not notes:
        return "FXAmbience"
    drum_hits = sum(1 for _, _, _, ch in notes if ch == 9)
    if drum_hits > len(notes) * 0.5:
        return "KickDrums"
    avg_pitch = sum(p for _, p, _, _ in notes) / len(notes)
    if avg_pitch < 46.0:
        return "BassSub"
    if avg_pitch >= 68.0:
        return "LeadSynth"
    return "ChordsKeys"


def parse_midi_file(path: Path) -> Optional[dict]:
    data = path.read_bytes()
    if len(data) < 14 or data[:4] != b"MThd":
        return None
    hdr_len = struct.unpack(">I", data[4:8])[0]
    if 8 + hdr_len > len(data):
        return None
    _fmt, num_tracks, division = struct.unpack(">HHH", data[8:14])
    if division & 0x8000 or division <= 0:
        return None  # SMPTE timecode not needed here
    tpq = division

    pos = 8 + hdr_len
    tempos: List[float] = []
    tracks_out: List[dict] = []
    max_beat = 0.0

    for _ in range(num_tracks):
        if pos + 8 > len(data) or data[pos:pos + 4] != b"MTrk":
            break
        trk_len = struct.unpack(">I", data[pos + 4:pos + 8])[0]
        pos += 8
        end = min(len(data), pos + trk_len)
        tick = 0
        running = 0
        trk_name = ""
        notes: List[Tuple[float, int, int, int]] = []  # (beat, pitch, velocity, channel)

        while pos < end:
            delta, pos = read_vlq(data, pos)
            tick += delta
            if pos >= end:
                break
            status = data[pos]
            if status < 0x80:
                status = running
            else:
                pos += 1
                running = status if status < 0xF0 else running

            if status == 0xFF:  # Meta event
                if pos >= end:
                    break
                meta_type = data[pos]
                pos += 1
                length, pos = read_vlq(data, pos)
                payload = data[pos:pos + length]
                pos += length
                if meta_type == 0x03:  # Track name
                    trk_name = payload.decode("latin-1", errors="ignore").strip()
                elif meta_type == 0x51 and len(payload) == 3:
                    usec = (payload[0] << 16) | (payload[1] << 8) | payload[2]
                    if usec > 0:
                        tempos.append(60_000_000.0 / usec)
            elif status in (0xF0, 0xF7):  # SysEx
                length, pos = read_vlq(data, pos)
                pos += length
            else:
                msg = status & 0xF0
                ch = status & 0x0F
                if msg in (0xC0, 0xD0):
                    pos += 1
                else:
                    if pos + 2 > end:
                        break
                    d1, d2 = data[pos], data[pos + 1]
                    pos += 2
                    beat = tick / float(tpq)
                    if msg == 0x90 and d2 > 0:
                        notes.append((beat, d1, d2, ch))
                        if beat > max_beat:
                            max_beat = beat
                    elif beat > max_beat:
                        max_beat = beat

        if notes:
            role = classify_midi_track(trk_name, notes)
            tracks_out.append({"name": trk_name, "role": role, "notes": notes})

    if max_beat < 4.0:
        return None
    bpm = sum(tempos) / len(tempos) if tempos else 120.0
    total_bars = max(8, int(round(max_beat / 4.0)))
    return {"bpm": clamp(bpm, 40.0, 240.0), "total_bars": total_bars, "tracks": tracks_out}


# ---------------------------------------------------------------------------
# WAV spectral & dynamic analyzer
# ---------------------------------------------------------------------------
def read_wav_samples(path: Path) -> Optional[Tuple[int, List[float], List[float]]]:
    try:
        with wave.open(str(path), "rb") as wf:
            ch = wf.getnchannels()
            sw = wf.getsampwidth()
            sr = wf.getframerate()
            nframes = wf.getnframes()
            if ch < 1 or sr < 8000 or nframes < 1024 or sw not in (2, 3, 4):
                return None
            # Cap at ~120 seconds for fast scanning
            max_frames = min(nframes, sr * 120)
            raw = wf.readframes(max_frames)
    except (wave.Error, OSError):
        return None

    left: List[float] = []
    right: List[float] = []
    frame_bytes = ch * sw
    total_frames = len(raw) // frame_bytes
    if total_frames < 1024:
        return None

    if HAS_NUMPY and sw == 2:
        arr = np.frombuffer(raw, dtype="<i2").astype(np.float32) / 32768.0
        arr = arr[:total_frames * ch].reshape(total_frames, ch)
        l_arr = arr[:, 0]
        r_arr = arr[:, 1] if ch >= 2 else l_arr
        return sr, l_arr.tolist(), r_arr.tolist()

    # Pure-Python fallback (stride lightly if huge)
    step = 1 if total_frames <= sr * 30 else 2
    for i in range(0, total_frames, step):
        off = i * frame_bytes
        if sw == 2:
            lv = struct.unpack_from("<h", raw, off)[0] / 32768.0
            rv = struct.unpack_from("<h", raw, off + 2)[0] / 32768.0 if ch >= 2 else lv
        elif sw == 3:
            b = raw[off:off + 3]
            val = int.from_bytes(b, "little", signed=True)
            lv = val / 8388608.0
            if ch >= 2:
                b2 = raw[off + 3:off + 6]
                rv = int.from_bytes(b2, "little", signed=True) / 8388608.0
            else:
                rv = lv
        else:  # 32-bit PCM
            lv = struct.unpack_from("<i", raw, off)[0] / 2147483648.0
            rv = struct.unpack_from("<i", raw, off + 4)[0] / 2147483648.0 if ch >= 2 else lv
        left.append(lv)
        right.append(rv)
    effective_sr = max(8000, sr // step)
    return effective_sr, left, right


def analyze_wav_file(path: Path) -> Optional[dict]:
    parsed = read_wav_samples(path)
    if parsed is None:
        return None
    sr, left, right = parsed
    n = len(left)
    if n < 2048:
        return None

    # RMS, Peak, Crest
    sum_sq = 0.0
    peak = 0.0
    for i in range(n):
        m = 0.5 * (left[i] + right[i])
        am = abs(m)
        if am > peak:
            peak = am
        sum_sq += m * m
    rms = math.sqrt(sum_sq / n)
    rms_db = lin_to_db(rms)
    peak_db = lin_to_db(peak)
    crest_db = clamp(peak_db - rms_db, 2.0, 24.0)

    # Stereo correlation check
    num = 0.0
    dl = 0.0
    dr = 0.0
    stride = max(1, n // 40000)
    for i in range(0, n, stride):
        l, r = left[i], right[i]
        num += l * r
        dl += l * l
        dr += r * r
    corr = num / math.sqrt(dl * dr) if (dl > 1e-9 and dr > 1e-9) else 1.0

    # 4-band spectral ratio estimate
    sub_e = lm_e = hm_e = hi_e = 0.0
    if HAS_NUMPY:
        mono = 0.5 * (np.asarray(left, dtype=np.float32) + np.asarray(right, dtype=np.float32))
        win_size = 4096
        hop = max(win_size, n // 24)
        hann = np.hanning(win_size).astype(np.float32)
        freqs = np.fft.rfftfreq(win_size, d=1.0 / sr)
        m_sub = (freqs >= 20.0) & (freqs < 100.0)
        m_lm = (freqs >= 100.0) & (freqs < 400.0)
        m_hm = (freqs >= 400.0) & (freqs < 3000.0)
        m_hi = (freqs >= 3000.0) & (freqs <= min(20000.0, sr * 0.49))
        for start in range(0, n - win_size + 1, hop):
            spec = np.abs(np.fft.rfft(mono[start:start + win_size] * hann))
            sub_e += float(np.mean(spec[m_sub])) if np.any(m_sub) else 0.0
            lm_e += float(np.mean(spec[m_lm])) if np.any(m_lm) else 0.0
            hm_e += float(np.mean(spec[m_hm])) if np.any(m_hm) else 0.0
            hi_e += float(np.mean(spec[m_hi])) if np.any(m_hi) else 0.0
    else:
        # Lightweight 1-pole crossover energy fallback (no numpy needed)
        def alpha(fc: float) -> float:
            return 1.0 - math.exp(-2.0 * math.pi * fc / sr)
        a100, a400, a3k = alpha(100.0), alpha(400.0), alpha(3000.0)
        lp1 = lp2 = lp3 = 0.0
        for i in range(0, n, 2):
            x = 0.5 * (left[i] + right[i])
            lp1 += a100 * (x - lp1)
            lp2 += a400 * (x - lp2)
            lp3 += a3k * (x - lp3)
            sub_e += lp1 * lp1
            d_lm = lp2 - lp1
            lm_e += d_lm * d_lm
            d_hm = lp3 - lp2
            hm_e += d_hm * d_hm
            d_hi = x - lp3
            hi_e += d_hi * d_hi
        sub_e = math.sqrt(sub_e)
        lm_e = math.sqrt(lm_e)
        hm_e = math.sqrt(hm_e)
        hi_e = math.sqrt(hi_e)

    total_e = sub_e + lm_e + hm_e + hi_e
    if total_e <= 1e-8:
        return None
    sub_r = sub_e / total_e
    lm_r = lm_e / total_e
    hm_r = hm_e / total_e
    hi_r = hi_e / total_e
    low_mid_mud_db = clamp(lin_to_db(lm_r * rms), -36.0, -8.0)

    return {
        "subRatio": sub_r,
        "lowMidRatio": lm_r,
        "highMidRatio": hm_r,
        "airRatio": hi_r,
        "idealCrestDb": crest_db,
        "maxLowMidMudDb": low_mid_mud_db,
        "requiresTightMonoSub": corr > 0.72,
    }


def build_default_arrangement(avg_bars: int) -> List[dict]:
    if avg_bars >= 80:
        return [
            {"section": "Intro", "bars": 16},
            {"section": "Verse", "bars": 16},
            {"section": "Build", "bars": 8},
            {"section": "DropChorus", "bars": 16},
            {"section": "Breakdown", "bars": 8},
            {"section": "Build", "bars": 8},
            {"section": "DropChorus", "bars": 16},
            {"section": "Outro", "bars": 8},
        ]
    if avg_bars <= 40:
        return [
            {"section": "Intro", "bars": 4},
            {"section": "Verse", "bars": 8},
            {"section": "Build", "bars": 4},
            {"section": "DropChorus", "bars": 8},
            {"section": "Breakdown", "bars": 4},
            {"section": "Outro", "bars": 4},
        ]
    return [
        {"section": "Intro", "bars": 8},
        {"section": "Verse", "bars": 8},
        {"section": "Build", "bars": 4},
        {"section": "DropChorus", "bars": 12},
        {"section": "Breakdown", "bars": 8},
        {"section": "Build", "bars": 4},
        {"section": "DropChorus", "bars": 12},
        {"section": "Outro", "bars": 8},
    ]


def train_brain(input_dir: Path, name: str, genre: str, author: str,
                mode: str = "arranger", intensity: int = -1, pattern_variation: int = -1) -> dict:
    base_profile = DEFAULT_PROFILES.get(genre, DEFAULT_PROFILES["Electronic"]).copy()
    midi_files = sorted(list(input_dir.rglob("*.mid")) + list(input_dir.rglob("*.midi")))
    wav_files = sorted(list(input_dir.rglob("*.wav")))

    bpms: List[float] = []
    bar_counts: List[int] = []
    # stats[role][section] -> list of (active: 0/1, avg_vel_norm)
    role_sec_hits: Dict[str, Dict[str, List[float]]] = {
        r: {s: [] for s in SECTIONS} for r in ROLES
    }
    wav_stats: List[dict] = []

    # 1. Analyze MIDI files
    for mf in midi_files:
        parsed = parse_midi_file(mf)
        if not parsed:
            continue
        bpms.append(parsed["bpm"])
        total_bars = parsed["total_bars"]
        bar_counts.append(total_bars)
        arr = build_default_arrangement(total_bars)
        arr_total = sum(s["bars"] for s in arr)
        scale = total_bars / float(arr_total) if arr_total > 0 else 1.0

        # Compute beat ranges for each section instance
        sec_ranges: List[Tuple[str, float, float]] = []
        cur_bar = 0.0
        for s in arr:
            length = s["bars"] * scale
            sec_ranges.append((s["section"], cur_bar * 4.0, (cur_bar + length) * 4.0))
            cur_bar += length

        for trk in parsed["tracks"]:
            role = trk["role"]
            notes = trk["notes"]
            for sec_name, b0, b1 in sec_ranges:
                in_sec = [vel for (bt, _p, vel, _ch) in notes if b0 <= bt < b1]
                if in_sec:
                    avg_vel = sum(in_sec) / (len(in_sec) * 127.0)
                    role_sec_hits[role][sec_name].append(avg_vel)
                else:
                    role_sec_hits[role][sec_name].append(0.0)

    # 2. Analyze WAV files
    for wf in wav_files:
        st = analyze_wav_file(wf)
        if st:
            wav_stats.append(st)

    if wav_stats:
        k = float(len(wav_stats))
        target = {
            "subRatio": round(clamp(sum(x["subRatio"] for x in wav_stats) / k, 0.05, 0.80), 3),
            "lowMidRatio": round(clamp(sum(x["lowMidRatio"] for x in wav_stats) / k, 0.05, 0.80), 3),
            "highMidRatio": round(clamp(sum(x["highMidRatio"] for x in wav_stats) / k, 0.05, 0.80), 3),
            "airRatio": round(clamp(sum(x["airRatio"] for x in wav_stats) / k, 0.05, 0.80), 3),
            "idealCrestDb": round(clamp(sum(x["idealCrestDb"] for x in wav_stats) / k, 2.0, 24.0), 2),
            "maxLowMidMudDb": round(clamp(sum(x["maxLowMidMudDb"] for x in wav_stats) / k, -40.0, -6.0), 2),
            "requiresTightMonoSub": sum(1 for x in wav_stats if x["requiresTightMonoSub"]) * 2 >= len(wav_stats),
        }
    else:
        target = base_profile

    if bpms:
        bpm_min = int(clamp(round(min(bpms) - 2.0), 40, 240))
        bpm_max = int(clamp(round(max(bpms) + 2.0), bpm_min, 240))
    else:
        bpm_min, bpm_max = 118, 128

    avg_bars = int(round(sum(bar_counts) / len(bar_counts))) if bar_counts else 64
    arrangement = build_default_arrangement(avg_bars)

    role_rules: Dict[str, dict] = {}
    for role in ROLES:
        sec_map: Dict[str, dict] = {}
        for sec in SECTIONS:
            samples = role_sec_hits[role][sec]
            if not samples:
                continue
            active_hits = [v for v in samples if v > 0.0]
            prob = len(active_hits) / float(len(samples))
            is_active = prob >= 0.45
            avg_vel = (sum(active_hits) / len(active_hits)) if active_hits else 0.75
            gain_scale = round(clamp(0.65 + avg_vel * 0.50, 0.50, 1.25), 2) if is_active else 0.0
            sec_map[sec] = {
                "active": is_active,
                "buildHpf": is_active and sec in ("Build", "Intro", "Outro"),
                "octaveLift": is_active and sec == "DropChorus" and role == "LeadSynth",
                "preDropMute": is_active and sec == "Build" and role == "KickDrums",
                "gainScale": gain_scale,
                "sourceSlot": 1 if (is_active and sec == "DropChorus") else (2 if (is_active and sec == "Breakdown") else 0),
            }
        if sec_map:
            role_rules[role] = sec_map

    # Infer composerDefaults from analyzed stems when not explicitly provided.
    if 0 <= intensity <= 100:
        eff_intensity = int(intensity)
    else:
        crest = float(target.get("idealCrestDb", 7.5))
        # Dynamic material (> 9 dB crest) defaults gently into automation territory.
        eff_intensity = int(clamp(round(45.0 + max(0.0, crest - 6.0) * 6.0), 40, 85))

    if 0 <= pattern_variation <= 100:
        eff_variation = int(pattern_variation)
    else:
        active_probs = []
        for sec_map in role_rules.values():
            for rule in sec_map.values():
                active_probs.append(float(rule.get("gainScale", 0.0)))
        spread = (max(active_probs) - min(active_probs)) if len(active_probs) >= 2 else 0.5
        eff_variation = int(clamp(round(30.0 + spread * 50.0), 20, 90))

    eff_mode = "writer" if str(mode).strip().lower() == "writer" else "arranger"

    return {
        "format": "pgbrain",
        "version": 1,
        "name": name,
        "genre": genre,
        "author": author,
        "bpmRange": [bpm_min, bpm_max],
        "composerDefaults": {
            "mode": eff_mode,
            "intensity": eff_intensity,
            "patternVariation": eff_variation,
        },
        "target": target,
        "arrangement": arrangement,
        "roleRules": role_rules,
    }


def main() -> int:
    parser = argparse.ArgumentParser(description="Train a PlasticGen .pgbrain JSON file from MIDI/WAV tracks.")
    parser.add_argument("--input", "-i", required=True, help="Folder containing .mid/.midi and/or .wav files")
    parser.add_argument("--name", "-n", default="Custom Genre Brain", help="Display name for the brain")
    parser.add_argument("--genre", "-g", default="Electronic", help="Base genre name (fallback for missing stats)")
    parser.add_argument("--author", "-a", default="FKSstudio Trainer", help="Author tag")
    parser.add_argument("--output", "-o", required=True, help="Output .pgbrain file path")
    parser.add_argument("--mode", choices=["arranger", "writer"], default="arranger",
                        help="Default PlasticGen composer mode (arranger or writer)")
    parser.add_argument("--intensity", type=int, default=-1,
                        help="Default PlasticGen intensity 0-100 (0-50 patterns only, 51-75 +gain/pan, 76-100 +plugin auto; -1 auto)")
    parser.add_argument("--variation", type=int, default=-1,
                        help="Default cell pattern variation 0-100 (low similar, high distinct; -1 auto)")
    args = parser.parse_args()

    input_dir = Path(args.input).expanduser().resolve()
    if not input_dir.is_dir():
        print(f"Error: input folder not found: {input_dir}", file=sys.stderr)
        return 1

    brain = train_brain(input_dir, args.name, args.genre, args.author, args.mode, args.intensity, args.variation)
    out_path = Path(args.output).expanduser().resolve()
    if out_path.suffix.lower() != ".pgbrain":
        out_path = out_path.with_suffix(".pgbrain")
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_text(json.dumps(brain, indent=2), encoding="utf-8")

    midi_count = len(list(input_dir.rglob("*.mid")) + list(input_dir.rglob("*.midi")))
    wav_count = len(list(input_dir.rglob("*.wav")))
    print(f"Wrote {out_path} ({midi_count} MIDI, {wav_count} WAV analyzed, numpy={HAS_NUMPY})")
    print(f"  BPM range: {brain['bpmRange'][0]}-{brain['bpmRange'][1]}, sections: {len(brain['arrangement'])}, roles learned: {len(brain['roleRules'])}")
    cd = brain.get('composerDefaults', {})
    print(f"  Composer defaults: mode={cd.get('mode')}, intensity={cd.get('intensity')}%, variation={cd.get('patternVariation')}%")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
