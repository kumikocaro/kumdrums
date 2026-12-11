#!/usr/bin/env python3
"""Builds two KumDrums kits from the FreePats "Synthesizer Percussion" bank (CC0):

  Freepats Synth   the original sounds, renamed and mapped to General MIDI so KumDrums
                   (and KumGroove) find every piece.
  KumIndustrial    the same sounds pushed towards industrial rock: layered, pitched down,
                   saturated and crushed, metallic hats and cymbals, an anvil, and a short
                   "factory" room (stereo, on the room bus). 4 velocity layers x 3 round robins.

usage: make_industrial_kit.py <SynthesizerPercussion-SFZ folder> <Kits folder>
Needs numpy, soundfile, scipy.
"""
import shutil
import sys
from pathlib import Path

import numpy as np
import soundfile as sf
from scipy import signal

SR = 48000
rng = np.random.default_rng(7)


def load(src, name):
    x, sr = sf.read(src / "samples" / name, dtype="float64", always_2d=True)
    x = x.mean(axis=1)
    assert sr == SR
    return x / (np.abs(x).max() + 1e-12)


def pitch(x, semis):
    """Resample (tape-style: lower is longer)."""
    r = 2 ** (semis / 12)
    idx = np.arange(0, len(x) - 1, r)
    return np.interp(idx, np.arange(len(x)), x)


def drive(x, amount):
    g = 1 + amount
    return np.tanh(x * g) / np.tanh(g)


def crush(x, bits, hold):
    q = 2 ** (bits - 1)
    y = np.round(x * q) / q
    if hold > 1:
        y = np.repeat(y[::hold], hold)[: len(x)]
    return y


def ring(x, freq, mix):
    t = np.arange(len(x)) / SR
    return (1 - mix) * x + mix * x * np.sin(2 * np.pi * freq * t)


def hp(x, f):
    return signal.sosfilt(signal.butter(2, f, "hp", fs=SR, output="sos"), x)


def lp(x, f):
    return signal.sosfilt(signal.butter(2, f, "lp", fs=SR, output="sos"), x)


def bp(x, f, q=4):
    return signal.sosfilt(signal.butter(2, [f / (1 + 1 / (2 * q)), f * (1 + 1 / (2 * q))], "bp", fs=SR, output="sos"), x)


def mix(*parts):
    n = max(len(p) for p, _ in parts)
    out = np.zeros(n)
    for p, g in parts:
        out[: len(p)] += p * g
    return out


def env(n, attack, decay):
    t = np.arange(n) / SR
    return np.minimum(1, t / max(attack, 1e-4)) * np.exp(-t / decay)


def noise(seconds, decay, attack=0.0005):
    n = int(seconds * SR)
    return rng.standard_normal(n) * env(n, attack, decay)


def fade(x, ms=8):
    n = min(len(x), int(ms * SR / 1000))
    x = x.copy()
    ramp = np.linspace(1, 0, n)
    x[-n:] *= ramp[:, None] if x.ndim == 2 else ramp
    return x


def trim(x, floor_db=-70):
    a = np.abs(x) if x.ndim == 1 else np.abs(x).max(axis=1)
    keep = np.nonzero(a > a.max() * 10 ** (floor_db / 20))[0]
    return fade(x[: keep[-1] + 1] if len(keep) else x)


def anvil(seconds=1.4):
    """Inharmonic metal: a struck bar / pipe."""
    n = int(seconds * SR)
    t = np.arange(n) / SR
    y = np.zeros(n)
    for f, a, d in [(523, 1, 0.5), (1437, 0.7, 0.3), (2817, 0.5, 0.18), (4130, 0.35, 0.1), (811, 0.4, 0.8)]:
        y += a * np.sin(2 * np.pi * f * t + rng.uniform(0, 6)) * np.exp(-t / d)
    return y + 0.5 * noise(seconds, 0.01)


def factory_ir(seconds=0.9, seed=0):
    """A short, hard, metallic room: dense early reflections, comb resonances, fast decay."""
    r = np.random.default_rng(seed)
    n = int(seconds * SR)
    t = np.arange(n) / SR
    ir = r.standard_normal(n) * np.exp(-t / 0.18)
    for d in (0.0071, 0.0113, 0.0167):  # resonant metal walls
        k = int(d * SR)
        y = ir.copy()
        for i in range(k, n):
            y[i] += 0.55 * y[i - k]
        ir = 0.6 * ir + 0.4 * y / (np.abs(y).max() + 1e-12) * np.abs(ir).max()
    ir = hp(lp(ir, 7000), 200)
    ir[: int(0.004 * SR)] *= np.linspace(0, 1, int(0.004 * SR))  # pre-delay
    return ir / np.sqrt((ir ** 2).sum())


IR = [factory_ir(seed=1), factory_ir(seed=2)]


def room(x):
    out = np.stack([signal.fftconvolve(x, ir) for ir in IR], axis=1)
    return trim(out / (np.abs(out).max() + 1e-12), -60)


def norm(x, peak_db):
    return x / (np.abs(x).max() + 1e-12) * 10 ** (peak_db / 20)


# ── the industrial pieces: each is f(layer 0..3, variant 0..2) -> mono sample ──────────────

def make_pieces(src):
    kick04, kick06 = load(src, "Kick04.wav"), load(src, "Kick06.wav")
    sn09, sn14, clap = load(src, "Snare09.wav"), load(src, "Snare14.wav"), load(src, "Clap01.wav")
    ch1, ch2, oh = load(src, "ClosedHiHat01-01.wav"), load(src, "ClosedHiHat02-01.wav"), load(src, "OpenHiHat02-01.wav")
    cym1 = [load(src, f"Cymbal01-0{i}.wav") for i in (1, 2, 3)]
    cym2 = load(src, "Cymbal02.wav")
    toms = {k: load(src, f"{k}02-01.wav") for k in ("HighTom", "MidTom", "LowTom")}
    claves = load(src, "Claves01.wav")

    def det(v):  # round-robin detune, a few cents
        return (-0.12, 0.0, 0.1)[v]

    def kick(L, v):
        body = pitch(kick06, -3 + det(v))
        punch = pitch(kick04, -1 + det(v))
        click = hp(noise(0.012, 0.003), 2500)
        x = mix((body, 1), (punch, 0.7), (click, 0.35 + 0.15 * L))
        x = drive(x, 2 + 3 * L)
        return lp(x, 9000)

    def snare(L, v, rim=False):
        a = pitch(sn09, -2 + det(v))
        b = pitch(sn14, -1 + det(v))
        c = pitch(clap, -3)
        hiss = bp(noise(0.35, 0.09 + 0.03 * L), 3500, 1)
        x = mix((a, 1), (b, 0.6), (c, 0.45 + 0.1 * L), (hiss, 0.5 + 0.15 * L))
        x = drive(x, (3 if rim else 1.5) + 2.5 * L)
        x = crush(x, 9 - L if rim else 11 - L, 2 if rim else 1)
        return hp(x, 120)

    def sidestick(L, v):
        x = mix((pitch(claves, -7 + det(v)), 1), (hp(noise(0.03, 0.006), 3000), 0.5))
        return crush(drive(x, 2 + L), 8, 2)

    def hat(L, v, src_hat, length=None, foot=False):
        x = src_hat[: int(length * SR)] if length else src_hat
        x = ring(pitch(x, -2 + det(v)), 1730 + 90 * v, 0.55)
        x = mix((x, 1), (hp(noise(len(x) / SR, 0.03 if not foot else 0.012), 6000), 0.4))
        x = crush(drive(x, 1 + 1.5 * L), 10, 1 + (L > 2))
        return hp(fade(x, 15), 700 if not foot else 1200)

    def crash(L, v, base, semis=-2, dirt=1.0):
        x = ring(pitch(base, semis + det(v)), 2210 + 130 * v, 0.35 * dirt)
        x = drive(x, (1 + 2 * L) * dirt)
        x = crush(x, 11 - int(2 * dirt), 1)
        return hp(x, 350)

    def ride(L, v, bell=False):
        tick = pitch(ch2, 1 + det(v))
        wash = pitch(cym2, -1 + det(v))[: int(1.2 * SR)]
        x = mix((ring(tick, 3100, 0.5), 1), (wash * env(int(1.2 * SR), 0.001, 0.4)[: len(wash)], 0.5))
        if bell:
            x = mix((x, 0.5), (anvil(1.0) * 0.9, 1))
        return hp(drive(x, 0.8 + L), 400)

    def tom(L, v, name, semis):
        x = pitch(toms[name], semis + det(v))
        x = mix((x, 1), (hp(noise(0.02, 0.004), 2000), 0.25))
        return lp(drive(x, 2 + 2 * L), 8000)

    def metal(L, v):
        return hp(drive(anvil(1.2 + 0.1 * v), 1 + 1.5 * L), 250)

    # name, GM key, chooser group / off_by, builder, peak dB of the top layer
    return [
        ("Kick", 36, None, kick, -0.5),
        ("Snare center", 38, None, lambda L, v: snare(L, v), -0.5),
        ("Snare rimshot", 40, None, lambda L, v: snare(L, v, rim=True), -0.5),
        ("Snare sidestick", 37, None, sidestick, -3),
        ("Hihat closed", 42, (2, None), lambda L, v: hat(L, v, ch1, 0.16), -4),
        ("Hihat closed edge", 22, (2, None), lambda L, v: hat(L, v, ch2, 0.22), -4),
        ("Hihat pedal", 44, (2, None), lambda L, v: hat(L, v, ch1, 0.07, foot=True), -7),
        ("Hihat open", 46, (1, 2), lambda L, v: hat(L, v, oh), -4),
        ("Tom1 center", 48, None, lambda L, v: tom(L, v, "HighTom", -2), -1.5),
        ("Tom2 center", 45, None, lambda L, v: tom(L, v, "MidTom", -3), -1.5),
        ("Floortom1 center", 43, None, lambda L, v: tom(L, v, "LowTom", -4), -1.5),
        ("Crash left", 49, None, lambda L, v: crash(L, v, cym1[v]), -3),
        ("Crash right", 57, None, lambda L, v: crash(L, v, cym1[(v + 1) % 3], -4), -3),
        ("China", 52, None, lambda L, v: crash(L, v, cym2, -1, dirt=2.2), -3),
        ("Ride tip", 51, None, lambda L, v: ride(L, v), -5),
        ("Ride bell", 53, None, lambda L, v: ride(L, v, bell=True), -5),
        ("Cowbell anvil", 56, None, metal, -5),
    ]


VEL = [(1, 50), (51, 85), (86, 112), (113, 127)]
LAYER_DB = [-6, -4, -2, 0]  # on top of amp_veltrack


def write(path, x):
    path.parent.mkdir(parents=True, exist_ok=True)
    sf.write(path, x.astype(np.float32), SR, subtype="PCM_24")


def build_industrial(src, out):
    if out.exists():
        shutil.rmtree(out)
    lines = [
        "// KumIndustrial: industrial rock drums made by KumDrums from FreePats Synthesizer Percussion (CC0).",
        "// Each hit: a close sample (direct bus) and a stereo factory room (room bus).",
        "",
        "<global>",
        "loop_mode=one_shot",
        "amp_veltrack=70",
        "ampeg_release=0.08",
        "",
    ]
    for name, key, choke, build, peak in make_pieces(src):
        slug = name.lower().replace(" ", "_")
        lines += ["<group>", f"group_label={name}", f"key={key}", "seq_length=3"]
        if choke:
            g, off = choke
            lines.append(f"group={g}")
            if off:
                lines.append(f"off_by={off}")
                lines.append("off_mode=fast")
        for L, (lo, hi) in enumerate(VEL):
            for v in range(3):
                dry = trim(norm(build(L, v), peak - 2 + LAYER_DB[L]))
                wet = norm(room(dry), peak + LAYER_DB[L] - 4)
                d = f"samples/{slug}/{slug}_v{L + 1}_rr{v + 1}_close.wav"
                w = f"samples/{slug}/{slug}_v{L + 1}_rr{v + 1}_room.wav"
                write(out / d, dry)
                write(out / w, wet)
                lines.append(f"<region> lovel={lo} hivel={hi} seq_position={v + 1} sample={d} output=0")
                lines.append(f"<region> lovel={lo} hivel={hi} seq_position={v + 1} sample={w} output=2 volume=-3")
        lines.append("")
    (out / "KumIndustrial.sfz").write_text("\n".join(lines))
    (out / "LICENSE.txt").write_text(
        "KumIndustrial was made from the FreePats \"Synthesizer Percussion\" sound bank\n"
        "(https://freepats.zenvoid.org/Percussion/electric-percussion.html), by Roberto <roberto@zenvoid.org>,\n"
        "published under Creative Commons CC0 1.0 (public domain). The processed samples are also CC0.\n")


def build_plain(src, out):
    if out.exists():
        shutil.rmtree(out)
    shutil.copytree(src / "samples", out / "samples")
    shutil.copy(src / "LICENSE", out / "LICENSE")
    shutil.copy(src / "readme.txt", out / "readme.txt")
    pieces = [  # name, key, sample(s), choke, volume
        ("Kick", 36, ["Kick06.wav"], None, 0),
        ("Kick 2", 35, ["Kick04.wav"], None, 0),
        ("Snare center", 38, ["Snare09.wav"], None, 0),
        ("Snare rimshot", 40, ["Snare14.wav"], None, 0),
        ("Snare sidestick", 37, ["Claves01.wav"], None, -2),
        ("Clap", 39, ["Clap01.wav"], None, 0),
        ("Hihat closed", 42, ["ClosedHiHat01-01.wav"], (2, None), 0),
        ("Hihat closed edge", 22, ["ClosedHiHat02-01.wav"], (2, None), 0),
        ("Hihat pedal", 44, ["ShakerLong01.wav"], (2, None), -4),
        ("Hihat open", 46, ["OpenHiHat02-01.wav"], (1, 2), -2),
        ("Tom1 center", 48, ["HighTom02-01.wav", "HighTom02-02.wav"], None, 0),
        ("Tom2 center", 45, ["MidTom02-01.wav", "MidTom02-02.wav"], None, 0),
        ("Floortom1 center", 43, ["LowTom02-01.wav", "LowTom02-02.wav"], None, 0),
        ("Crash left", 49, ["Cymbal01-01.wav", "Cymbal01-02.wav", "Cymbal01-03.wav"], None, 0),
        ("Ride tip", 51, ["Cymbal02.wav"], None, -3),
        ("Shaker", 70, ["Shaker04.wav"], None, -7),
    ]
    lines = ["// FreePats Synthesizer Percussion (CC0), mapped to General MIDI for KumDrums.", "",
             "<global>", "loop_mode=one_shot", "ampeg_release=0.1", ""]
    for name, key, samples, choke, vol in pieces:
        lines += ["<group>", f"group_label={name}", f"key={key}", f"volume={vol}"]
        if len(samples) > 1:
            lines.append(f"seq_length={len(samples)}")
        if choke:
            lines.append(f"group={choke[0]}")
            if choke[1]:
                lines += [f"off_by={choke[1]}", "off_mode=fast"]
        for i, s in enumerate(samples):
            rr = f" seq_position={i + 1}" if len(samples) > 1 else ""
            lines.append(f"<region>{rr} sample=samples/{s}")
        lines.append("")
    (out / "Freepats Synth.sfz").write_text("\n".join(lines))


if __name__ == "__main__":
    src, kits = Path(sys.argv[1]), Path(sys.argv[2])
    build_plain(src, kits / "Freepats Synth")
    build_industrial(src, kits / "KumIndustrial")
    print("ok")
