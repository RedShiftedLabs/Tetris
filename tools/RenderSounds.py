"""Synthesize stereo SFX chimes and multi-track dynamic BGM loops with Python 3 stdlib."""

from array import array
from math import exp, pi, sin, tan, tanh, tau
from pathlib import Path
from random import Random
from struct import pack
import wave

RATE = 44100
ROOT = Path(__file__).resolve().parents[1]
SFX_OUT = ROOT / "data/Audios/SFX/chimes"
UI_OUT = ROOT / "data/Audios/SFX/ui"
GAME_OUT = ROOT / "data/Audios/SFX/game"
WINTER_SFX_OUT = ROOT / "data/Audios/SFX/winter"
BGM_OUT = ROOT / "data/Audios/BGM"


def midi_freq(note: float) -> float:
    return 440.0 * (2.0 ** ((note - 69.0) / 12.0))


def loop_freq(note: float, duration: float) -> float:
    return max(1.0, round(midi_freq(note) * duration)) / duration


def poly_blep(t: float, dt: float) -> float:
    if t < dt:
        t /= dt
        return t + t - t * t - 1.0
    if t > 1.0 - dt:
        t = (t - 1.0) / dt
        return t * t + t + t + 1.0
    return 0.0


def svf_lowpass(buf: list[float], cutoff_fn, q: float = 0.75) -> list[float]:
    """Smooth 2-pole Chamberlin state-variable lowpass filter."""
    out = [0.0] * len(buf)
    low = 0.0
    band = 0.0
    inv_q = 1.0 / max(0.5, q)
    for i, x in enumerate(buf):
        fc = min(14000.0, max(60.0, cutoff_fn(i)))
        f = 2.0 * sin(pi * fc / RATE)
        low += f * band
        high = x - low - inv_q * band
        band += f * high
        out[i] = low
    return out


def svf_bandpass(buf: list[float], cutoff_hz: float, q: float = 1.4) -> list[float]:
    out = [0.0] * len(buf)
    low = 0.0
    band = 0.0
    f = 2.0 * sin(pi * min(14000.0, cutoff_hz) / RATE)
    inv_q = 1.0 / max(0.5, q)
    for i, x in enumerate(buf):
        low += f * band
        high = x - low - inv_q * band
        band += f * high
        out[i] = band
    return out


def add_stereo(left: list[float], right: list[float], mono: list[float],
               start: int, pan: float = 0.0, gain: float = 1.0,
               wrap: bool = False) -> None:
    """Pan in [-1, 1] using equal-power law."""
    theta = (pan + 1.0) * (pi * 0.25)
    gl = gain * sin(pi * 0.5 - theta)
    gr = gain * sin(theta)
    n = len(left)
    if wrap:
        for i, v in enumerate(mono):
            idx = (start + i) % n
            left[idx] += v * gl
            right[idx] += v * gr
    else:
        end = min(n, start + len(mono))
        for idx in range(max(0, start), end):
            v = mono[idx - start]
            left[idx] += v * gl
            right[idx] += v * gr


def add_stereo_pair(left: list[float], right: list[float],
                    ml: list[float], mr: list[float],
                    start: int, gain: float = 1.0, wrap: bool = False) -> None:
    n = len(left)
    if wrap:
        for i in range(len(ml)):
            idx = (start + i) % n
            left[idx] += ml[i] * gain
            right[idx] += mr[i] * gain
    else:
        end = min(n, start + len(ml))
        for idx in range(max(0, start), end):
            j = idx - start
            left[idx] += ml[j] * gain
            right[idx] += mr[j] * gain


def ping_pong_delay(left: list[float], right: list[float],
                    delay_sec: float, feedback: float, wet: float,
                    wrap: bool = True) -> None:
    """Stereo ping-pong delay with warm lowpass damping."""
    n = len(left)
    d = max(1, round(delay_sec * RATE))
    dl = [0.0] * n
    dr = [0.0] * n
    passes = 2 if wrap else 1
    lp_l = 0.0
    lp_r = 0.0
    damp = 0.55
    for _ in range(passes):
        for i in range(n):
            src_idx = (i - d) % n
            if not wrap and i < d:
                in_l = in_r = 0.0
            else:
                in_l = left[src_idx] + dr[src_idx] * feedback
                in_r = right[src_idx] + dl[src_idx] * feedback
            lp_l += damp * (in_l - lp_l)
            lp_r += damp * (in_r - lp_r)
            dl[i] = lp_l
            dr[i] = lp_r
    for i in range(n):
        left[i] += dl[i] * wet
        right[i] += dr[i] * wet


def stereo_reverb(left: list[float], right: list[float], wet: float = 0.20,
                  wrap: bool = True) -> None:
    """Lightweight multi-tap stereo diffuser (circular for seamless loops)."""
    taps_l = [(0.023, 0.34), (0.041, -0.25), (0.067, 0.19), (0.097, -0.14)]
    taps_r = [(0.029, 0.33), (0.047, -0.24), (0.073, 0.18), (0.107, -0.13)]
    n = len(left)
    rl = [0.0] * n
    rr = [0.0] * n
    for delay_s, g in taps_l:
        d = round(delay_s * RATE)
        for i in range(n):
            if wrap or i >= d:
                rl[i] += right[(i - d) % n] * g
    for delay_s, g in taps_r:
        d = round(delay_s * RATE)
        for i in range(n):
            if wrap or i >= d:
                rr[i] += left[(i - d) % n] * g
    lp_l = lp_r = 0.0
    for i in range(n):
        lp_l += 0.38 * (rl[i] - lp_l)
        lp_r += 0.38 * (rr[i] - lp_r)
        left[i] += lp_l * wet
        right[i] += lp_r * wet


def save_stereo(path: Path, left: list[float], right: list[float],
                target_peak: float = 0.85, drive: float = 1.15,
                fade_tail: bool = False) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    n = len(left)
    if fade_tail:
        tail = min(n // 4, round(0.015 * RATE))
        for i in range(tail):
            g = (tail - 1 - i) / max(1, tail - 1)
            left[n - tail + i] *= g
            right[n - tail + i] *= g
    shaped_l = [tanh(v * drive) for v in left]
    shaped_r = [tanh(v * drive) for v in right]
    peak = max(max(map(abs, shaped_l)), max(map(abs, shaped_r)), 1e-6)
    scale = (32767.0 * target_peak) / peak
    pcm = array("h", [0]) * (n * 2)
    for i in range(n):
        pcm[2 * i] = max(-32767, min(32767, round(shaped_l[i] * scale)))
        pcm[2 * i + 1] = max(-32767, min(32767, round(shaped_r[i] * scale)))
    with wave.open(str(path), "wb") as wav:
        wav.setparams((2, 2, RATE, n, "NONE", ""))
        wav.writeframes(pcm.tobytes())


# ---------------------------------------------------------------------------
# Instrument voices
# ---------------------------------------------------------------------------

def synth_bell_pluck(freq: float, dur: float, bright: float = 1.0,
                     warmth: float = 0.25) -> list[float]:
    n = max(1, round(dur * RATE))
    out = [0.0] * n
    w = tau * freq / RATE
    attack = max(1, round(0.0025 * RATE))
    release = max(1, round(0.014 * RATE))
    for i in range(n):
        t = i / RATE
        fm = 0.45 * bright * exp(-18.0 * t) * sin(2.0 * w * i)
        ph = w * i + fm
        body = sin(ph) + warmth * sin(2.0 * ph) * exp(-4.5 * t)
        sparkle = 0.30 * bright * exp(-28.0 * t) * (
            sin(3.0 * ph) + 0.45 * sin(4.01 * ph)
        )
        env = min(1.0, i / attack, (n - 1 - i) / release) * exp(-4.4 * t / dur)
        out[i] = env * (body + sparkle)
    return out


def synth_rhodes(freq: float, dur: float) -> list[float]:
    n = max(1, round(dur * RATE))
    out = [0.0] * n
    w = tau * freq / RATE
    attack = max(1, round(0.004 * RATE))
    release = max(1, round(0.03 * RATE))
    for i in range(n):
        t = i / RATE
        tine = 0.32 * exp(-26.0 * t) * sin(7.0 * w * i)
        bell = 0.22 * exp(-9.0 * t) * sin(2.0 * w * i)
        fund = sin(w * i + 0.12 * exp(-14.0 * t) * sin(2.0 * w * i))
        env = min(1.0, i / attack, (n - 1 - i) / release) * exp(-2.2 * t / dur)
        out[i] = env * (fund + bell + tine)
    return out


def synth_bass_note(freq: float, dur: float, punch: float = 1.0) -> list[float]:
    n = max(1, round(dur * RATE))
    raw = [0.0] * n
    dt = freq / RATE
    phase = 0.0
    attack = max(1, round(0.004 * RATE))
    release = max(1, round(0.018 * RATE))
    for i in range(n):
        t = i / RATE
        phase = (phase + dt) % 1.0
        saw = (2.0 * phase - 1.0) - poly_blep(phase, dt)
        sub = sin(tau * phase)
        env = min(1.0, i / attack, (n - 1 - i) / release) * exp(-2.5 * t / dur)
        raw[i] = env * (0.62 * sub + 0.45 * saw)
    return svf_lowpass(
        raw, lambda i: freq * (1.8 + 4.2 * punch * exp(-14.0 * (i / RATE))), 1.1
    )


def synth_lead_note(freq: float, dur: float, vibrato: bool = True) -> list[float]:
    n = max(1, round(dur * RATE))
    raw = [0.0] * n
    p1 = 0.0
    p2 = 0.23
    dt_base = freq / RATE
    attack = max(1, round(0.012 * RATE))
    release = max(1, round(0.025 * RATE))
    for i in range(n):
        t = i / RATE
        vib = 1.0 + (0.0045 * min(1.0, t / 0.14) * sin(tau * 5.3 * t) if vibrato else 0.0)
        dt1 = dt_base * vib * 0.997
        dt2 = dt_base * vib * 1.003
        p1 = (p1 + dt1) % 1.0
        p2 = (p2 + dt2) % 1.0
        s1 = (2.0 * p1 - 1.0) - poly_blep(p1, dt1)
        s2 = (2.0 * p2 - 1.0) - poly_blep(p2, dt2)
        env = min(1.0, i / attack, (n - 1 - i) / release) * exp(-1.6 * t / dur)
        raw[i] = env * 0.5 * (s1 + s2)
    return svf_lowpass(
        raw, lambda i: 900.0 + 2600.0 * exp(-7.0 * (i / RATE)), 1.35
    )


def synth_kick(dur: float = 0.22) -> list[float]:
    n = round(dur * RATE)
    out = [0.0] * n
    phase = 0.0
    for i in range(n):
        t = i / RATE
        f = 46.0 + 135.0 * exp(-36.0 * t)
        phase += tau * f / RATE
        click = 0.35 * exp(-220.0 * t) * sin(tau * 1800.0 * t)
        body = sin(phase) * exp(-9.5 * t)
        out[i] = min(1.0, t / 0.001) * (body + click)
    return out


def synth_snare(rng: Random, dur: float = 0.18) -> list[float]:
    n = round(dur * RATE)
    noise = [rng.uniform(-1.0, 1.0) for _ in range(n)]
    crisp = svf_bandpass(noise, 2400.0, 0.85)
    out = [0.0] * n
    phase = 0.0
    for i in range(n):
        t = i / RATE
        f = 165.0 + 95.0 * exp(-45.0 * t)
        phase += tau * f / RATE
        body = 0.52 * sin(phase) * exp(-19.0 * t)
        snap = 0.72 * crisp[i] * exp(-16.0 * t)
        out[i] = min(1.0, t / 0.001) * (body + snap)
    return out


def synth_hat(rng: Random, open_hat: bool = False) -> list[float]:
    dur = 0.16 if open_hat else 0.055
    n = round(dur * RATE)
    noise = [rng.uniform(-1.0, 1.0) for _ in range(n)]
    hp = svf_bandpass(noise, 7600.0, 1.2)
    decay = 16.0 if open_hat else 58.0
    return [min(1.0, (i / RATE) / 0.001) * exp(-decay * (i / RATE)) * hp[i] for i in range(n)]


def synth_stereo_pad_layer(
    chords: list[list[int]], duration: float, cutoff_base: float,
    cutoff_sweep: float, saw_mix: float = 0.55
) -> tuple[list[float], list[float]]:
    """Detuned stereo analog pad with seamless loop frequencies and sweeping LPF."""
    total = round(duration * RATE)
    raw_l = [0.0] * total
    raw_r = [0.0] * total
    chord_len = total // len(chords)
    fade = round(0.28 * RATE)

    for c_idx, chord in enumerate(chords):
        start = c_idx * chord_len
        freqs = [loop_freq(n, duration) for n in chord]
        inv_n = 0.48 / len(freqs)
        # Loop-quantize each detuned voice so pad wraparound is mathematically seamless.
        l_dt = [max(1.0, round(f * (1.0 - 0.0022 * ((v % 3) - 1) - 0.0012) * duration)) / (duration * RATE)
                for v, f in enumerate(freqs)]
        r_dt = [max(1.0, round(f * (1.0 + 0.0022 * ((v % 3) - 1) + 0.0012) * duration)) / (duration * RATE)
                for v, f in enumerate(freqs)]
        for local in range(-fade, chord_len + fade):
            idx = (start + local) % total
            env = 1.0
            if local < fade:
                env = max(0.0, (local + fade) / (2.0 * fade))
            elif local >= chord_len - fade:
                env = max(0.0, (chord_len + fade - local) / (2.0 * fade))
            vl = vr = 0.0
            for v in range(len(freqs)):
                pl = (l_dt[v] * idx) % 1.0
                pr = (r_dt[v] * idx) % 1.0
                sl = sin(tau * pl) * (1.0 - saw_mix) + (2.0 * pl - 1.0) * saw_mix
                sr = sin(tau * pr) * (1.0 - saw_mix) + (2.0 * pr - 1.0) * saw_mix
                vl += sl
                vr += sr
            raw_l[idx] += env * vl * inv_n
            raw_r[idx] += env * vr * inv_n

    # 2-pass circular SVF so filter state wraps seamlessly around loop boundaries.
    def filter_wrap(buf: list[float]) -> list[float]:
        out = [0.0] * total
        low = band = 0.0
        inv_q = 1.0 / 0.85
        for pass_i in range(2):
            for i in range(total):
                fc = cutoff_base + cutoff_sweep * (0.5 - 0.5 * sin(tau * i / total + 0.7))
                f = 2.0 * sin(pi * min(12000.0, fc) / RATE)
                low += f * band
                high = buf[i] - low - inv_q * band
                band += f * high
                if pass_i == 1:
                    out[i] = low
        return out

    return filter_wrap(raw_l), filter_wrap(raw_r)


# ---------------------------------------------------------------------------
# Sound effects (stereo chimes)
# ---------------------------------------------------------------------------

def render_chime(name: str, notes: list[int], spacing: float, decay: float,
                 bright: float = 1.0, spread: float = 0.45,
                 delay_wet: float = 0.16, tail_pad: float = 0.08,
                 reverb_wet: float = 0.14) -> None:
    total = round(((len(notes) - 1) * spacing + decay + tail_pad) * RATE)
    left = [0.0] * total
    right = [0.0] * total
    count = max(1, len(notes) - 1)
    for idx, note in enumerate(notes):
        voice = synth_bell_pluck(midi_freq(note), decay, bright=bright)
        pan = 0.0 if len(notes) == 1 else ((idx / count) * 2.0 - 1.0) * spread
        add_stereo(left, right, voice, round(idx * spacing * RATE), pan=pan,
                   gain=0.85, wrap=False)
    if delay_wet > 0.0:
        ping_pong_delay(left, right, max(0.032, spacing * 0.85), 0.25, delay_wet,
                        wrap=False)
    if reverb_wet > 0.0:
        stereo_reverb(left, right, wet=reverb_wet, wrap=False)
    save_stereo(SFX_OUT / (name + ".wav"), left, right, target_peak=0.82, fade_tail=True)


def render_step() -> None:
    n = round(0.055 * RATE)
    mono = [0.0] * n
    for i in range(n):
        t = i / RATE
        phase = tau * (260.0 * t + 1.8 * (1.0 - exp(-220.0 * t)))
        body = sin(phase) + 0.42 * sin(2.0 * phase)
        click = sin(tau * 1240.0 * t) + 0.45 * sin(tau * 2720.0 * t)
        mono[i] = min(1.0, t / 0.0005) * (
            body * exp(-6.0 * t / 0.05) + 0.56 * click * exp(-340.0 * t)
        )
    left = [v * 0.72 for v in mono]
    right = [v * 0.72 for v in mono]
    save_stereo(SFX_OUT / "step.wav", left, right, target_peak=0.78, fade_tail=True)


def render_danger() -> None:
    """Urgent dual-tone stereo radar chime with clean echo."""
    total = round(0.28 * RATE)
    left = [0.0] * total
    right = [0.0] * total
    for idx, (note, pan) in enumerate([(76, -0.25), (83, 0.25)]):
        dur = 0.085
        n = round(dur * RATE)
        raw = [0.0] * n
        dt = midi_freq(note) / RATE
        p = 0.0
        for i in range(n):
            t = i / RATE
            p = (p + dt) % 1.0
            pulse = (2.0 * p - 1.0) - poly_blep(p, dt)
            tone = 0.65 * sin(tau * p) + 0.45 * pulse
            env = min(1.0, t / 0.002, (dur - t) / 0.01) * exp(-10.0 * t)
            raw[i] = env * tone
        filtered = svf_lowpass(raw, lambda i: 2800.0 * exp(-9.0 * (i / RATE)) + 700.0, 1.4)
        add_stereo(left, right, filtered, round(idx * 0.072 * RATE), pan=pan,
                   gain=0.9, wrap=False)
    ping_pong_delay(left, right, 0.055, 0.22, 0.20, wrap=False)
    save_stereo(SFX_OUT / "danger.wav", left, right, target_peak=0.82, fade_tail=True)


def render_time_warn() -> None:
    """Crisp final-seconds countdown tick distinct from 3-2-1 countdown (<85ms)."""
    dur = 0.068
    total = round(dur * RATE)
    voice = synth_bell_pluck(midi_freq(91), dur, bright=1.35, warmth=0.14)
    left = [v * 0.85 for v in voice]
    right = [v * 0.85 for v in voice]
    save_stereo(SFX_OUT / "time_warn.wav", left, right, target_peak=0.82, fade_tail=True)


# ---------------------------------------------------------------------------
# UI & gameplay SFX synthesis helpers
# ---------------------------------------------------------------------------

def synth_air_sweep(dur: float, f_start: float, f_end: float,
                    seed: int = 7, q: float = 1.6) -> list[float]:
    n = max(1, round(dur * RATE))
    rng = Random(seed)
    out = [0.0] * n
    low = band = 0.0
    inv_q = 1.0 / max(0.6, q)
    for i in range(n):
        t = i / RATE
        u = i / max(1, n - 1)
        fc = f_start * ((f_end / f_start) ** u)
        f = 2.0 * sin(pi * min(12000.0, fc) / RATE)
        x = rng.uniform(-1.0, 1.0)
        low += f * band
        high = x - low - inv_q * band
        band += f * high
        env = sin(pi * u) ** 0.8
        out[i] = band * env
    return out


def synth_glide(dur: float, f_start: float, f_end: float,
                saw_mix: float = 0.25, click_hz: float = 0.0) -> list[float]:
    n = max(1, round(dur * RATE))
    out = [0.0] * n
    phase = 0.0
    att = max(1, round(0.002 * RATE))
    rel = max(1, round(0.008 * RATE))
    for i in range(n):
        t = i / RATE
        u = i / max(1, n - 1)
        freq = f_start * ((f_end / f_start) ** u)
        dt = freq / RATE
        phase = (phase + dt) % 1.0
        saw = (2.0 * phase - 1.0) - poly_blep(phase, dt)
        tone = sin(tau * phase) * (1.0 - saw_mix) + saw * saw_mix
        click = 0.0
        if click_hz > 0.0:
            click = 0.45 * exp(-280.0 * t) * sin(tau * click_hz * t)
        env = min(1.0, i / att, (n - 1 - i) / rel) * exp(-3.5 * u)
        out[i] = env * (tone + click)
    return out


def render_ui_sfx() -> None:
    # 1. Focus (MenuMove): tactile micro-glass click + subtle E5->G5 shimmer (<82ms)
    dur = 0.078
    n = round(dur * RATE)
    left = [0.0] * n
    right = [0.0] * n
    tick = synth_glide(0.026, 2900.0, 1800.0, saw_mix=0.1, click_hz=4200.0)
    shimmer = synth_glide(0.072, midi_freq(76), midi_freq(79), saw_mix=0.05)
    add_stereo(left, right, tick, 0, pan=-0.12, gain=0.45)
    add_stereo(left, right, shimmer, 0, pan=0.12, gain=0.72)
    save_stereo(UI_OUT / "focus.wav", left, right, target_peak=0.80, fade_tail=True)

    # 2. Click (MenuClick): mechanical-crystal notch for toggles & sliders (<70ms)
    c_dur = 0.066
    cn = round(c_dur * RATE)
    cl = [0.0] * cn
    cr = [0.0] * cn
    pop = synth_glide(0.048, midi_freq(81), midi_freq(88), saw_mix=0.20, click_hz=3600.0)
    air = synth_air_sweep(0.032, 1800.0, 4200.0, seed=11, q=1.8)
    add_stereo(cl, cr, pop, 0, pan=0.0, gain=0.78)
    add_stereo(cl, cr, air, 0, pan=0.18, gain=0.28)
    save_stereo(UI_OUT / "click.wav", cl, cr, target_peak=0.82, fade_tail=True)

    # 3. Select (MenuSelect): tactile snap + ascending C5-G5-C6 stereo crystal confirm
    sn = round(0.26 * RATE)
    sl = [0.0] * sn
    sr = [0.0] * sn
    add_stereo(sl, sr, synth_glide(0.04, 180.0, 95.0, saw_mix=0.15, click_hz=3200.0),
               0, pan=0.0, gain=0.42)
    for idx, (note, pan) in enumerate([(72, -0.35), (79, 0.0), (84, 0.35)]):
        v = synth_bell_pluck(midi_freq(note), 0.19, bright=1.22, warmth=0.24)
        add_stereo(sl, sr, v, round(idx * 0.026 * RATE), pan=pan, gain=0.68)
    ping_pong_delay(sl, sr, 0.042, 0.24, 0.18, wrap=False)
    stereo_reverb(sl, sr, wet=0.14, wrap=False)
    save_stereo(UI_OUT / "select.wav", sl, sr, target_peak=0.84, fade_tail=True)

    # 4. Back (MenuBack): warm receding air sweep + E5->B4 damped crystal interval
    bn = round(0.22 * RATE)
    bl = [0.0] * bn
    br = [0.0] * bn
    add_stereo(bl, br, synth_air_sweep(0.14, 2400.0, 750.0, seed=19, q=1.5),
               0, pan=-0.25, gain=0.35)
    for idx, (note, pan) in enumerate([(76, 0.22), (71, -0.22)]):
        v = synth_bell_pluck(midi_freq(note), 0.14, bright=0.65, warmth=0.32)
        add_stereo(bl, br, v, round(idx * 0.045 * RATE), pan=pan, gain=0.72)
    stereo_reverb(bl, br, wet=0.14, wrap=False)
    save_stereo(UI_OUT / "back.wav", bl, br, target_peak=0.82, fade_tail=True)

    # 5. Tab (MenuTab): glass-card flip swoosh + shimmering fifth
    tn = round(0.21 * RATE)
    tl = [0.0] * tn
    tr = [0.0] * tn
    air_l = synth_air_sweep(0.11, 800.0, 2900.0, seed=23, q=1.9)
    add_stereo(tl, tr, air_l, 0, pan=-0.45, gain=0.38)
    for idx, (note, pan) in enumerate([(72, -0.3), (79, 0.3)]):
        v = synth_bell_pluck(midi_freq(note), 0.14, bright=1.1, warmth=0.22)
        add_stereo(tl, tr, v, round((0.015 + idx * 0.032) * RATE), pan=pan, gain=0.70)
    ping_pong_delay(tl, tr, 0.038, 0.20, 0.15, wrap=False)
    save_stereo(UI_OUT / "tab.wav", tl, tr, target_peak=0.82, fade_tail=True)

    # 6. Error (Error): tight lowpassed minor-second reject pulse (280ms, non-jarring)
    en = round(0.28 * RATE)
    el = [0.0] * en
    er = [0.0] * en
    for step_i, (n1, n2, pan) in enumerate([(63, 62, -0.25), (60, 59, 0.25)]):
        st = round(step_i * 0.088 * RATE)
        for note in (n1, n2):
            raw = synth_glide(0.11, midi_freq(note), midi_freq(note) * 0.96,
                              saw_mix=0.55, click_hz=0.0)
            flt = svf_lowpass(raw, lambda i: 1550.0 * exp(-9.0 * (i / RATE)) + 360.0, 1.2)
            add_stereo(el, er, flt, st, pan=pan, gain=0.56)
    stereo_reverb(el, er, wet=0.10, wrap=False)
    save_stereo(UI_OUT / "error.wav", el, er, target_peak=0.82, fade_tail=True)

    # 7. Pause & Resume: filter-swept crystal triads
    for is_pause in (True, False):
        pn = round(0.26 * RATE)
        pl = [0.0] * pn
        pr = [0.0] * pn
        notes = [79, 74, 71] if is_pause else [71, 74, 79]
        f0, f1 = (2600.0, 520.0) if is_pause else (650.0, 3400.0)
        add_stereo(pl, pr, synth_air_sweep(0.15, f0, f1, seed=31 if is_pause else 37),
                   0, pan=-0.2 if is_pause else 0.2, gain=0.28)
        for idx, note in enumerate(notes):
            v = synth_bell_pluck(midi_freq(note), 0.16,
                                 bright=0.75 if is_pause else 1.22, warmth=0.28)
            add_stereo(pl, pr, v, round(idx * 0.036 * RATE),
                       pan=(idx - 1) * (0.35 if not is_pause else -0.35), gain=0.68)
        stereo_reverb(pl, pr, wet=0.16, wrap=False)
        fname = "pause.wav" if is_pause else "resume.wav"
        save_stereo(UI_OUT / fname, pl, pr, target_peak=0.82, fade_tail=True)


def render_gameplay_sfx() -> None:
    # 1. Move: low-fatigue soft tactile micro-tick (45ms)
    ml = [0.0] * round(0.045 * RATE)
    mr = [0.0] * round(0.045 * RATE)
    add_stereo(ml, mr, synth_glide(0.038, 320.0, 210.0, saw_mix=0.08, click_hz=1150.0),
               0, pan=0.0, gain=0.72)
    add_stereo(ml, mr, synth_air_sweep(0.025, 1600.0, 900.0, seed=41, q=1.2),
               0, pan=0.0, gain=0.22)
    save_stereo(GAME_OUT / "move.wav", ml, mr, target_peak=0.78, fade_tail=True)

    # 2. Rotate: crisp upward synth-mechanical snap (68ms)
    rl = [0.0] * round(0.068 * RATE)
    rr = [0.0] * round(0.068 * RATE)
    add_stereo(rl, rr, synth_glide(0.062, 420.0, 820.0, saw_mix=0.25, click_hz=2300.0),
               0, pan=0.15, gain=0.76)
    add_stereo(rl, rr, synth_bell_pluck(midi_freq(84), 0.055, bright=1.1, warmth=0.1),
               round(0.008 * RATE), pan=-0.15, gain=0.35)
    save_stereo(GAME_OUT / "rotate.wav", rl, rr, target_peak=0.80, fade_tail=True)

    # 3. Lock: solid sub-thump + wooden block seat (<120ms)
    ln = round(0.115 * RATE)
    ll = [0.0] * ln
    lr = [0.0] * ln
    body = synth_glide(0.105, 125.0, 52.0, saw_mix=0.10, click_hz=680.0)
    tap = synth_glide(0.032, 480.0, 290.0, saw_mix=0.22, click_hz=1750.0)
    add_stereo(ll, lr, body, 0, pan=0.0, gain=0.85)
    add_stereo(ll, lr, tap, 0, pan=0.0, gain=0.45)
    save_stereo(GAME_OUT / "lock.wav", ll, lr, target_peak=0.82, fade_tail=True)

    # 4. HardDrop: punchy neon air-whoosh + sub slam (<140ms)
    hn = round(0.135 * RATE)
    hl = [0.0] * hn
    hr = [0.0] * hn
    zap = synth_glide(0.11, 1350.0, 120.0, saw_mix=0.45, click_hz=2600.0)
    zap_flt = svf_lowpass(zap, lambda i: 3200.0 * exp(-20.0 * (i / RATE)) + 420.0, 1.2)
    whoosh = synth_air_sweep(0.09, 2800.0, 420.0, seed=53, q=1.3)
    add_stereo(hl, hr, zap_flt, 0, pan=0.0, gain=0.82)
    add_stereo(hl, hr, whoosh, 0, pan=0.0, gain=0.38)
    save_stereo(GAME_OUT / "hard_drop.wav", hl, hr, target_peak=0.84, fade_tail=True)

    # 5. Hold & Swap: magnetic capture + stereo cross-chirp
    hln = round(0.18 * RATE)
    hll = [0.0] * hln
    hlr = [0.0] * hln
    add_stereo(hll, hlr, synth_glide(0.11, 340.0, 880.0, saw_mix=0.18), 0, pan=-0.2, gain=0.58)
    add_stereo(hll, hlr, synth_bell_pluck(midi_freq(77), 0.14, bright=1.1, warmth=0.2),
               round(0.015 * RATE), pan=0.25, gain=0.62)
    stereo_reverb(hll, hlr, wet=0.12, wrap=False)
    save_stereo(GAME_OUT / "hold.wav", hll, hlr, target_peak=0.82, fade_tail=True)

    sn = round(0.20 * RATE)
    swl = [0.0] * sn
    swr = [0.0] * sn
    add_stereo(swl, swr, synth_bell_pluck(midi_freq(84), 0.10, bright=1.15), 0, pan=-0.45, gain=0.62)
    add_stereo(swl, swr, synth_bell_pluck(midi_freq(77), 0.10, bright=1.0), round(0.035 * RATE), pan=0.0, gain=0.55)
    add_stereo(swl, swr, synth_bell_pluck(midi_freq(84), 0.12, bright=1.25), round(0.070 * RATE), pan=0.45, gain=0.68)
    stereo_reverb(swl, swr, wet=0.12, wrap=False)
    save_stereo(GAME_OUT / "swap.wav", swl, swr, target_peak=0.82, fade_tail=True)

    # 6. Countdown: tight punchy synth-bell tone (<=40ms so 0.89x pitch finishes <50ms)
    cdn = round(0.040 * RATE)
    cdl = [0.0] * cdn
    cdr = [0.0] * cdn
    tone = synth_bell_pluck(midi_freq(69), 0.039, bright=1.35, warmth=0.35)
    sub = synth_glide(0.038, midi_freq(57), midi_freq(57) * 0.99, saw_mix=0.35, click_hz=1900.0)
    add_stereo(cdl, cdr, tone, 0, pan=0.0, gain=0.72)
    add_stereo(cdl, cdr, sub, 0, pan=0.0, gain=0.42)
    save_stereo(GAME_OUT / "countdown.wav", cdl, cdr, target_peak=0.84, fade_tail=True)

    # 7. Level Up: rising 4-note synth-brass + bell fanfare (480ms)
    lun = round(0.48 * RATE)
    lul = [0.0] * lun
    lur = [0.0] * lun
    for idx, note in enumerate([72, 76, 79, 84]):
        st = round(idx * 0.055 * RATE)
        pan = (idx - 1.5) * 0.35
        add_stereo(lul, lur, synth_bell_pluck(midi_freq(note), 0.24, bright=1.28),
                   st, pan=pan, gain=0.68)
        add_stereo(lul, lur, synth_lead_note(midi_freq(note), 0.22, vibrato=False),
                   st, pan=-pan * 0.5, gain=0.28)
    ping_pong_delay(lul, lur, 0.058, 0.26, 0.20, wrap=False)
    stereo_reverb(lul, lur, wet=0.16, wrap=False)
    save_stereo(GAME_OUT / "level_up.wav", lul, lur, target_peak=0.84, fade_tail=True)

    # 8. Game Over: retro-modern descending synth chords with closing LPF + reverb (950ms)
    gon = round(0.95 * RATE)
    gol = [0.0] * gon
    gor = [0.0] * gon
    prog = [
        (0.00, [67, 74]),  # G4+D5
        (0.18, [63, 70]),  # Eb4+Bb4
        (0.36, [62, 69]),  # D4+A4
        (0.54, [60, 67]),  # C4+G4
    ]
    for idx, (t_off, notes) in enumerate(prog):
        dur_c = 0.36 if idx == 3 else 0.21
        for k, note in enumerate(notes):
            raw = synth_lead_note(midi_freq(note), dur_c, vibrato=(idx == 3))
            flt = svf_lowpass(raw, lambda i, d=idx: (1900.0 - 280.0 * d) * exp(-4.5 * (i / RATE)) + 260.0, 1.0)
            add_stereo(gol, gor, flt, round(t_off * RATE),
                       pan=-0.25 if k == 0 else 0.25, gain=0.52)
    add_stereo(gol, gor, synth_bass_note(midi_freq(36), 0.42, punch=0.6),
               round(0.54 * RATE), pan=0.0, gain=0.55)
    stereo_reverb(gol, gor, wet=0.25, wrap=False)
    save_stereo(GAME_OUT / "game_over.wav", gol, gor, target_peak=0.84, fade_tail=True)

    # 9. Personal Best: radiant cascading Cmaj9 trophy fanfare (850ms)
    pbn = round(0.85 * RATE)
    pbl = [0.0] * pbn
    pbr = [0.0] * pbn
    for idx, note in enumerate([72, 79, 83, 84, 88, 91]):
        st = round(idx * 0.058 * RATE)
        pan = ((idx / 5.0) * 2.0 - 1.0) * 0.72
        add_stereo(pbl, pbr, synth_bell_pluck(midi_freq(note), 0.42, bright=1.35),
                   st, pan=pan, gain=0.66)
    for note, pan in [(60, -0.3), (67, 0.3)]:
        add_stereo(pbl, pbr, synth_rhodes(midi_freq(note), 0.65),
                   round(0.06 * RATE), pan=pan, gain=0.35)
    ping_pong_delay(pbl, pbr, 0.072, 0.28, 0.24, wrap=False)
    stereo_reverb(pbl, pbr, wet=0.22, wrap=False)
    save_stereo(GAME_OUT / "personal_best.wav", pbl, pbr, target_peak=0.84, fade_tail=True)

    # 10. Unlock: luminous Fmaj7 achievement sparkle (720ms)
    uln = round(0.72 * RATE)
    ull = [0.0] * uln
    ulr = [0.0] * uln
    for idx, note in enumerate([77, 81, 84, 88, 89]):
        st = round(idx * 0.052 * RATE)
        pan = ((idx / 4.0) * 2.0 - 1.0) * 0.65
        add_stereo(ull, ulr, synth_bell_pluck(midi_freq(note), 0.36, bright=1.32),
                   st, pan=pan, gain=0.68)
    ping_pong_delay(ull, ulr, 0.065, 0.25, 0.22, wrap=False)
    stereo_reverb(ull, ulr, wet=0.20, wrap=False)
    save_stereo(GAME_OUT / "unlock.wav", ull, ulr, target_peak=0.84, fade_tail=True)

    # 11. Attack (GarbageSend): crisp upward laser-whoosh + twin crystal sting (170ms)
    atn = round(0.17 * RATE)
    atl = [0.0] * atn
    atr = [0.0] * atn
    swp = synth_glide(0.12, 340.0, 1480.0, saw_mix=0.45, click_hz=1800.0)
    swp_flt = svf_lowpass(swp, lambda i: 900.0 + 3200.0 * (i / max(1, atn)), 1.3)
    add_stereo(atl, atr, swp_flt, 0, pan=-0.2, gain=0.72)
    add_stereo(atl, atr, synth_bell_pluck(midi_freq(84), 0.12, bright=1.3),
               round(0.025 * RATE), pan=0.35, gain=0.60)
    save_stereo(GAME_OUT / "attack.wav", atl, atr, target_peak=0.82, fade_tail=True)

    # 12. Garbage Hit (GarbageHit): heavy seismic sub-rise + gritty mid impact (190ms)
    gbn = round(0.19 * RATE)
    gbl = [0.0] * gbn
    gbr = [0.0] * gbn
    sub_hit = synth_glide(0.16, 130.0, 42.0, saw_mix=0.30, click_hz=520.0)
    crunch = svf_lowpass(synth_air_sweep(0.13, 1400.0, 260.0, seed=71, q=1.5),
                         lambda i: 1200.0 * exp(-10.0 * (i / RATE)) + 240.0, 1.2)
    add_stereo(gbl, gbr, sub_hit, 0, pan=0.0, gain=0.88)
    add_stereo(gbl, gbr, crunch, 0, pan=0.0, gain=0.52)
    save_stereo(GAME_OUT / "garbage.wav", gbl, gbr, target_peak=0.84, fade_tail=True)


# ---------------------------------------------------------------------------
# Multi-track BGM arrangements
# ---------------------------------------------------------------------------

def render_menu_bgm() -> None:
    """Cosmic Horizon: 8-bar ambient synthwave menu theme (90 BPM, 21.333s)."""
    bpm = 90.0
    beat = 60.0 / bpm
    bars = 8
    duration = bars * 4 * beat
    total = round(duration * RATE)
    left = [0.0] * total
    right = [0.0] * total

    # 8-bar cosmic progression: Cm9 -> Abmaj7 -> Fm9 -> G7sus4 -> Cm9 -> Ebmaj7 -> Abmaj9 -> G13
    chords = [
        [48, 55, 60, 62, 63, 67],
        [44, 51, 56, 60, 63, 67],
        [41, 48, 53, 55, 56, 60],
        [43, 50, 55, 58, 60, 65],
        [48, 55, 60, 62, 63, 67],
        [51, 58, 63, 65, 67, 70],
        [44, 51, 56, 60, 62, 67],
        [43, 50, 55, 59, 64, 67],
    ]
    pl, pr = synth_stereo_pad_layer(chords, duration, 620.0, 720.0, saw_mix=0.52)
    add_stereo_pair(left, right, pl, pr, 0, gain=0.68, wrap=True)

    # Deep pulsing sub bass on bar roots + octave fifth pickup.
    roots = [36, 32, 29, 31, 36, 39, 32, 31]
    for bar, root in enumerate(roots):
        t0 = bar * 4 * beat
        for off, note, dur, punch in [
            (0.0, root, beat * 1.8, 0.7),
            (2.0 * beat, root, beat * 1.3, 0.55),
            (3.5 * beat, root + 7, beat * 0.45, 0.8),
        ]:
            b = synth_bass_note(midi_freq(note), dur, punch=punch)
            add_stereo(left, right, b, round((t0 + off) * RATE), pan=0.0, gain=0.52, wrap=True)

    # Starlight bell arpeggio across 8th notes.
    arp = [2, 4, 5, 3, 2, 5, 4, 1]
    step = beat * 0.5
    steps = round(duration / step)
    for s in range(steps):
        chord = chords[(s * len(chords)) // steps]
        note = chord[arp[s % len(arp)] % len(chord)] + 12
        vel = 0.28 if (s % 2 == 0) else 0.19
        pan = -0.35 if (s % 4 < 2) else 0.35
        bell = synth_bell_pluck(midi_freq(note), step * 1.7, bright=0.85, warmth=0.2)
        add_stereo(left, right, bell, round(s * step * RATE), pan=pan, gain=vel, wrap=True)

    # Warm counter-melody enters in bars 5-8.
    melody = [
        (16.0, 79, 1.5), (17.5, 77, 0.5), (18.0, 75, 1.5), (19.5, 74, 0.5),
        (20.0, 75, 1.5), (21.5, 79, 1.0), (22.5, 77, 1.5),
        (24.0, 75, 1.5), (25.5, 74, 0.5), (26.0, 72, 1.5), (27.5, 74, 0.5),
        (28.0, 71, 2.5), (31.0, 74, 1.0),
    ]
    for b_pos, note, b_len in melody:
        v = synth_lead_note(midi_freq(note), b_len * beat * 0.95, vibrato=True)
        add_stereo(left, right, v, round(b_pos * beat * RATE), pan=0.14, gain=0.26, wrap=True)

    # Soft brushed pulse on bars 5-8.
    rng = Random(42)
    hat = synth_hat(rng, open_hat=False)
    for b in range(16, 32):
        add_stereo(left, right, hat, round((b + 0.5) * beat * RATE), pan=-0.2, gain=0.12, wrap=True)

    ping_pong_delay(left, right, beat * 0.75, 0.34, 0.24, wrap=True)
    stereo_reverb(left, right, wet=0.24, wrap=True)
    save_stereo(BGM_OUT / "menuBGM.wav", left, right, target_peak=0.80, drive=1.12)


def render_zen_bgm() -> None:
    """Floating Glass: 8-bar meditative Rhodes + marimba Zen theme (75 BPM, 25.6s)."""
    bpm = 75.0
    beat = 60.0 / bpm
    duration = 8 * 4 * beat
    total = round(duration * RATE)
    left = [0.0] * total
    right = [0.0] * total

    chords = [
        [53, 57, 60, 64, 67],  # Fmaj9
        [52, 55, 59, 62, 67],  # Em7
        [50, 53, 57, 60, 64],  # Dm9
        [46, 53, 57, 60, 62],  # Bbmaj7
        [53, 57, 60, 64, 69],  # Fmaj9 (high)
        [45, 52, 55, 59, 64],  # Am9
        [43, 50, 53, 57, 62],  # Gm9
        [48, 53, 55, 58, 62],  # C9sus4
    ]
    pl, pr = synth_stereo_pad_layer(chords, duration, 460.0, 420.0, saw_mix=0.24)
    add_stereo_pair(left, right, pl, pr, 0, gain=0.58, wrap=True)

    # Warm Rhodes chord stabs with gentle stereo spread.
    for bar, chord in enumerate(chords):
        t0 = bar * 4 * beat
        for v_i, note in enumerate(chord):
            r = synth_rhodes(midi_freq(note), beat * 3.4)
            pan = ((v_i / max(1, len(chord) - 1)) * 2.0 - 1.0) * 0.45
            add_stereo(left, right, r, round((t0 + v_i * 0.035) * RATE), pan=pan,
                       gain=0.26, wrap=True)
        # Soft round sub root.
        sub = synth_bass_note(midi_freq(chord[0] - 12), beat * 3.2, punch=0.2)
        add_stereo(left, right, sub, round(t0 * RATE), pan=0.0, gain=0.38, wrap=True)

    # Cascading kalimba / glass-drop melody.
    drops = [
        (1.5, 81), (2.5, 84), (3.0, 79), (5.0, 79), (6.5, 83), (7.5, 76),
        (9.5, 77), (10.5, 81), (11.5, 84), (13.0, 86), (14.5, 81), (15.5, 79),
        (17.5, 84), (18.5, 88), (19.5, 86), (21.0, 83), (22.5, 84), (23.5, 79),
        (25.5, 81), (26.5, 79), (27.5, 77), (29.0, 79), (30.5, 84), (31.5, 86),
    ]
    for idx, (b_pos, note) in enumerate(drops):
        bell = synth_bell_pluck(midi_freq(note), beat * 1.4, bright=0.62, warmth=0.32)
        pan = -0.45 if (idx % 2 == 0) else 0.45
        add_stereo(left, right, bell, round(b_pos * beat * RATE), pan=pan, gain=0.22, wrap=True)

    ping_pong_delay(left, right, beat * 0.75, 0.36, 0.28, wrap=True)
    stereo_reverb(left, right, wet=0.28, wrap=True)
    save_stereo(BGM_OUT / "zenBGM.wav", left, right, target_peak=0.78, drive=1.08)


def render_daily_bgm() -> None:
    """Midnight UTC: 8-bar crisp synth-pop groove (100 BPM, 19.2s)."""
    bpm = 100.0
    beat = 60.0 / bpm
    duration = 8 * 4 * beat
    total = round(duration * RATE)
    left = [0.0] * total
    right = [0.0] * total
    rng = Random(100)

    chords = [
        [45, 52, 57, 59, 60, 64],  # Am9
        [41, 48, 53, 57, 60, 64],  # Fmaj7
        [48, 55, 60, 64, 67, 71],  # Cmaj7
        [43, 50, 55, 59, 62, 64],  # G6
        [45, 52, 57, 59, 60, 64],  # Am9
        [41, 48, 53, 57, 60, 64],  # Fmaj7
        [50, 53, 57, 60, 64, 69],  # Dm9
        [40, 47, 52, 57, 59, 64],  # E7sus4
    ]
    pl, pr = synth_stereo_pad_layer(chords, duration, 750.0, 900.0, saw_mix=0.58)
    add_stereo_pair(left, right, pl, pr, 0, gain=0.50, wrap=True)

    # Bouncy octave bassline.
    roots = [33, 29, 36, 31, 33, 29, 38, 28]
    bass_pattern = [(0.0, 0, 0.7), (0.75, 12, 0.45), (1.5, 0, 0.65),
                    (2.0, 12, 0.55), (2.75, 0, 0.65), (3.5, 7, 0.45)]
    for bar, root in enumerate(roots):
        for off, semis, dur_b in bass_pattern:
            b = synth_bass_note(midi_freq(root + semis), dur_b * beat, punch=1.0)
            add_stereo(left, right, b, round((bar * 4 + off) * beat * RATE),
                       pan=0.0, gain=0.54, wrap=True)

    # Crisp synth-pop drum groove.
    kick = synth_kick()
    snare = synth_snare(rng)
    hat_c = synth_hat(rng, open_hat=False)
    hat_o = synth_hat(rng, open_hat=True)
    for bar in range(8):
        t0 = bar * 4
        for k_b in (0.0, 1.5, 2.0):
            add_stereo(left, right, kick, round((t0 + k_b) * beat * RATE), gain=0.68, wrap=True)
        for s_b in (1.0, 3.0):
            add_stereo(left, right, snare, round((t0 + s_b) * beat * RATE), pan=0.05, gain=0.45, wrap=True)
        for h_idx in range(8):
            h = hat_o if h_idx == 7 else hat_c
            gain = 0.22 if (h_idx % 2 == 1) else 0.14
            add_stereo(left, right, h, round((t0 + h_idx * 0.5) * beat * RATE),
                       pan=-0.28, gain=gain, wrap=True)

    # Bright poly-pluck arp.
    arp = [1, 3, 4, 5, 2, 4, 5, 3]
    for s in range(64):
        chord = chords[s // 8]
        note = chord[arp[s % 8] % len(chord)] + 12
        pluck = synth_bell_pluck(midi_freq(note), beat * 0.55, bright=1.15, warmth=0.22)
        add_stereo(left, right, pluck, round(s * 0.5 * beat * RATE),
                   pan=0.32 if (s % 2) else -0.32, gain=0.26, wrap=True)

    # Catchy lead hook in bars 5-8.
    hook = [
        (16.0, 76, 0.75), (16.75, 79, 0.75), (17.5, 81, 1.0), (18.5, 79, 1.5),
        (20.0, 76, 0.75), (20.75, 79, 0.75), (21.5, 84, 1.25), (23.0, 83, 1.0),
        (24.0, 81, 0.75), (24.75, 79, 0.75), (25.5, 76, 1.0), (26.5, 77, 1.5),
        (28.0, 76, 1.5), (29.5, 74, 1.0), (30.5, 76, 1.5),
    ]
    for b_pos, note, b_len in hook:
        v = synth_lead_note(midi_freq(note), b_len * beat * 0.92, vibrato=True)
        add_stereo(left, right, v, round(b_pos * beat * RATE), pan=0.10, gain=0.28, wrap=True)

    ping_pong_delay(left, right, beat * 0.75, 0.28, 0.20, wrap=True)
    stereo_reverb(left, right, wet=0.18, wrap=True)
    save_stereo(BGM_OUT / "dailyBGM.wav", left, right, target_peak=0.84, drive=1.18)


def render_versus_bgm() -> None:
    """Overdrive 40: 8-bar driving competitive electro-synth battle loop (128 BPM, 15.0s)."""
    bpm = 128.0
    beat = 60.0 / bpm
    duration = 8 * 4 * beat
    total = round(duration * RATE)
    left = [0.0] * total
    right = [0.0] * total
    rng = Random(128)

    chords = [
        [40, 47, 52, 55, 59],  # Em
        [36, 48, 52, 55, 59],  # Cmaj7
        [38, 50, 54, 57, 62],  # D
        [35, 47, 54, 57, 59],  # Bm7
        [40, 47, 52, 55, 59],  # Em
        [43, 50, 55, 59, 62],  # G
        [45, 52, 57, 60, 64],  # Am
        [35, 47, 54, 57, 63],  # B7
    ]
    pl, pr = synth_stereo_pad_layer(chords, duration, 920.0, 1400.0, saw_mix=0.72)
    add_stereo_pair(left, right, pl, pr, 0, gain=0.45, wrap=True)

    # Driving 16th-note electro bassline.
    roots = [28, 24, 26, 23, 28, 31, 33, 23]
    for bar, root in enumerate(roots):
        for step_i in range(16):
            note = root + (12 if (step_i % 4 == 2 or step_i == 15) else 0)
            duck = 0.45 if (step_i % 4 == 0) else 1.0  # pump around kick
            b = synth_bass_note(midi_freq(note), beat * 0.23, punch=1.35)
            add_stereo(left, right, b, round((bar * 4 + step_i * 0.25) * beat * RATE),
                       pan=0.0, gain=0.52 * duck, wrap=True)

    # Four-on-the-floor kick, snappy snare, 16th hats.
    kick = synth_kick(0.20)
    snare = synth_snare(rng, 0.16)
    hat_c = synth_hat(rng, open_hat=False)
    hat_o = synth_hat(rng, open_hat=True)
    for b_idx in range(32):
        add_stereo(left, right, kick, round(b_idx * beat * RATE), gain=0.78, wrap=True)
        if b_idx % 2 == 1:
            add_stereo(left, right, snare, round(b_idx * beat * RATE), pan=0.04, gain=0.52, wrap=True)
        for sub in range(4):
            if sub == 0:
                continue
            h = hat_o if (sub == 2) else hat_c
            add_stereo(left, right, h, round((b_idx + sub * 0.25) * beat * RATE),
                       pan=-0.25 if (sub % 2) else 0.25,
                       gain=0.22 if sub == 2 else 0.12, wrap=True)

    # Urgent 16th-note battle arp + soaring bars 5-8 lead.
    arp = [1, 2, 4, 2, 3, 4, 2, 1]
    for s in range(64):
        chord = chords[s // 8]
        note = chord[arp[s % 8] % len(chord)] + 12
        pluck = synth_bell_pluck(midi_freq(note), beat * 0.42, bright=1.3, warmth=0.28)
        add_stereo(left, right, pluck, round(s * 0.5 * beat * RATE),
                   pan=0.38 if (s % 2) else -0.38, gain=0.24, wrap=True)

    lead = [
        (16.0, 76, 0.75), (16.75, 79, 0.75), (17.5, 83, 1.0), (18.5, 81, 0.75),
        (19.25, 79, 0.75), (20.0, 78, 1.5), (21.5, 79, 1.0), (22.5, 76, 1.5),
        (24.0, 76, 0.75), (24.75, 81, 0.75), (25.5, 84, 1.0), (26.5, 83, 0.75),
        (27.25, 81, 0.75), (28.0, 83, 2.0), (30.0, 86, 1.0), (31.0, 83, 1.0),
    ]
    for b_pos, note, b_len in lead:
        v = synth_lead_note(midi_freq(note), b_len * beat * 0.90, vibrato=False)
        add_stereo(left, right, v, round(b_pos * beat * RATE), pan=0.0, gain=0.32, wrap=True)

    ping_pong_delay(left, right, beat * 0.5, 0.26, 0.18, wrap=True)
    stereo_reverb(left, right, wet=0.14, wrap=True)
    save_stereo(BGM_OUT / "versusBGM.wav", left, right, target_peak=0.86, drive=1.22)


def synth_crash(rng: Random, dur: float = 0.65) -> list[float]:
    n = round(dur * RATE)
    noise = [rng.uniform(-1.0, 1.0) for _ in range(n)]
    shimmer = svf_bandpass(noise, 6200.0, 0.65)
    body = svf_bandpass(noise, 3100.0, 0.90)
    out = [0.0] * n
    for i in range(n):
        t = i / RATE
        env = min(1.0, t / 0.002) * exp(-5.8 * t)
        out[i] = env * (0.65 * shimmer[i] + 0.40 * body[i])
    return out


def synth_boss_bass(freq: float, dur: float, grit: float = 1.6) -> list[float]:
    n = max(1, round(dur * RATE))
    raw = [0.0] * n
    dt = freq / RATE
    p1 = 0.0
    p2 = 0.17
    attack = max(1, round(0.003 * RATE))
    release = max(1, round(0.015 * RATE))
    for i in range(n):
        t = i / RATE
        p1 = (p1 + dt) % 1.0
        p2 = (p2 + dt * 2.0) % 1.0
        saw = (2.0 * p1 - 1.0) - poly_blep(p1, dt)
        sq = (1.0 if p2 < 0.5 else -1.0) - poly_blep(p2, dt * 2.0) + poly_blep((p2 + 0.5) % 1.0, dt * 2.0)
        sub = sin(tau * p1)
        env = min(1.0, i / attack, (n - 1 - i) / release) * exp(-2.2 * t / dur)
        raw[i] = env * tanh((0.68 * sub + 0.52 * saw + 0.25 * sq) * 1.35)
    return svf_lowpass(
        raw, lambda i: freq * (2.2 + 6.0 * grit * exp(-16.0 * (i / RATE))), 1.30
    )


def synth_boss_brass_stab(chord_midi: list[int], dur: float) -> tuple[list[float], list[float]]:
    n = max(1, round(dur * RATE))
    raw_l = [0.0] * n
    raw_r = [0.0] * n
    attack = max(1, round(0.010 * RATE))
    release = max(1, round(0.035 * RATE))
    inv = 0.45 / len(chord_midi)
    for idx, note in enumerate(chord_midi):
        f0 = midi_freq(note)
        dt_a = f0 * 0.994 / RATE
        dt_b = f0 * 1.006 / RATE
        pa = (idx * 0.13) % 1.0
        pb = (idx * 0.37) % 1.0
        for i in range(n):
            pa = (pa + dt_a) % 1.0
            pb = (pb + dt_b) % 1.0
            sa = (2.0 * pa - 1.0) - poly_blep(pa, dt_a)
            sb = (2.0 * pb - 1.0) - poly_blep(pb, dt_b)
            raw_l[i] += (sa * 0.72 + sb * 0.28) * inv
            raw_r[i] += (sb * 0.72 + sa * 0.28) * inv
    fl = svf_lowpass(raw_l, lambda i: 540.0 + 3600.0 * exp(-7.5 * (i / RATE)), 1.45)
    fr = svf_lowpass(raw_r, lambda i: 540.0 + 3600.0 * exp(-7.5 * (i / RATE)), 1.45)
    for i in range(n):
        t = i / RATE
        env = min(1.0, i / attack, (n - 1 - i) / release) * exp(-2.4 * t / dur)
        fl[i] *= env
        fr[i] *= env
    return fl, fr


def synth_boss_lead(freq: float, dur: float) -> list[float]:
    n = max(1, round(dur * RATE))
    raw = [0.0] * n
    p1 = 0.0
    p2 = 0.29
    p_sub = 0.0
    dt0 = freq / RATE
    attack = max(1, round(0.008 * RATE))
    release = max(1, round(0.022 * RATE))
    for i in range(n):
        t = i / RATE
        vib = 1.0 + 0.0065 * min(1.0, t / 0.11) * sin(tau * 6.4 * t)
        d1 = dt0 * vib * 0.995
        d2 = dt0 * vib * 1.005
        ds = dt0 * vib * 0.5
        p1 = (p1 + d1) % 1.0
        p2 = (p2 + d2) % 1.0
        p_sub = (p_sub + ds) % 1.0
        s1 = (2.0 * p1 - 1.0) - poly_blep(p1, d1)
        s2 = (2.0 * p2 - 1.0) - poly_blep(p2, d2)
        sq_sub = (1.0 if p_sub < 0.5 else -1.0) - poly_blep(p_sub, ds) + poly_blep((p_sub + 0.5) % 1.0, ds)
        env = min(1.0, i / attack, (n - 1 - i) / release) * exp(-1.1 * t / dur)
        raw[i] = env * (0.42 * s1 + 0.42 * s2 + 0.26 * sq_sub)
    return svf_lowpass(
        raw, lambda i: 1400.0 + 4200.0 * exp(-5.5 * (i / RATE)), 1.55
    )


def render_king_bgm() -> None:
    """Sovereign of Stack: 16-bar final boss D harmonic minor theme (150 BPM, 25.60s)."""
    bpm = 150.0
    beat = 60.0 / bpm
    bars = 16
    duration = bars * 4 * beat
    total = round(duration * RATE)
    left = [0.0] * total
    right = [0.0] * total
    rng = Random(999)

    # 16-bar imperial D Phrygian Dominant / Harmonic Minor progression
    chords = [
        [38, 45, 50, 53, 57, 62],  # Dm
        [34, 46, 50, 53, 57, 62],  # Bbmaj7
        [31, 43, 50, 53, 57, 58],  # Gm9
        [33, 45, 49, 52, 55, 58],  # A7(b9)
        [38, 45, 50, 53, 57, 62],  # Dm
        [36, 48, 52, 55, 60, 64],  # C
        [39, 46, 51, 55, 58, 63],  # Eb (Neapolitan Phrygian drop)
        [33, 45, 49, 55, 57, 61],  # A7
        [38, 50, 53, 57, 62, 65],  # Dm (climax)
        [41, 48, 53, 57, 60, 65],  # F
        [43, 50, 55, 58, 62, 67],  # Gm
        [37, 46, 52, 55, 61, 64],  # C#dim7 / A7
        [34, 46, 50, 53, 58, 62],  # Bbmaj7
        [36, 48, 52, 55, 62, 64],  # Cadd9
        [39, 46, 51, 55, 57, 63],  # Eb(#11)
        [33, 45, 49, 52, 57, 61],  # A7
    ]
    pl, pr = synth_stereo_pad_layer(chords, duration, 980.0, 1950.0, saw_mix=0.80)
    add_stereo_pair(left, right, pl, pr, 0, gain=0.44, wrap=True)

    # Heavy imperial brass power-chord stabs hitting dramatic syncopations
    for bar, chord in enumerate(chords):
        for stab_off, stab_len in [(0.0, 0.70), (1.5, 0.45), (3.0, 0.55)]:
            sl, sr = synth_boss_brass_stab([n + 12 for n in chord[1:5]], stab_len * beat)
            add_stereo_pair(left, right, sl, sr, round((bar * 4 + stab_off) * beat * RATE),
                            gain=0.38, wrap=True)

    # Galloping 16th-note boss shred bassline with octave + Phrygian b2 teeth
    roots = [26, 22, 19, 21, 26, 24, 27, 21, 26, 29, 31, 25, 22, 24, 27, 21]
    for bar, root in enumerate(roots):
        intense = bar >= 8
        for step_i in range(16):
            accent = (step_i in (0, 3, 6, 8, 11, 14))
            semi = 12 if (step_i % 4 == 2 or step_i == 15) else (1 if (bar in (6, 14) and step_i == 13) else 0)
            duck = 0.50 if (step_i % 4 == 0) else (1.08 if accent else 0.85)
            if intense:
                duck *= 1.08
            b = synth_boss_bass(midi_freq(root + semi), beat * 0.23, grit=1.65)
            add_stereo(left, right, b, round((bar * 4 + step_i * 0.25) * beat * RATE),
                       pan=0.0, gain=0.56 * duck, wrap=True)

    # Double-kick boss drums, industrial snare fills, and crash cymbals
    kick = synth_kick(0.19)
    snare = synth_snare(rng, 0.17)
    hat_c = synth_hat(rng, open_hat=False)
    hat_o = synth_hat(rng, open_hat=True)
    crash = synth_crash(rng, 0.65)
    for bar in range(bars):
        t0 = bar * 4.0
        if bar % 4 == 0:
            add_stereo(left, right, crash, round(t0 * beat * RATE), pan=0.22, gain=0.30, wrap=True)
        for beat_i in range(4):
            bt = t0 + beat_i
            add_stereo(left, right, kick, round(bt * beat * RATE), gain=0.80, wrap=True)
            # Double-kick gallops in climax bars or pre-turnaround
            if bar >= 8 or beat_i == 2 or (bar % 4 == 3):
                add_stereo(left, right, kick, round((bt + 0.5) * beat * RATE), gain=0.62, wrap=True)
            if bar >= 12 and beat_i in (1, 3):
                add_stereo(left, right, kick, round((bt + 0.25) * beat * RATE), gain=0.52, wrap=True)
            if beat_i in (1, 3):
                add_stereo(left, right, snare, round(bt * beat * RATE), pan=0.05, gain=0.56, wrap=True)
            for sub in range(4):
                if sub == 0:
                    continue
                h = hat_o if (sub == 2 and beat_i % 2 == 1) else hat_c
                add_stereo(left, right, h, round((bt + sub * 0.25) * beat * RATE),
                           pan=-0.30 if (sub % 2) else 0.30,
                           gain=0.20 if sub == 2 else 0.11, wrap=True)
        # Snare turnaround rush on bars 4, 8, 12, 16
        if bar % 4 == 3:
            for fill in (3.25, 3.5, 3.75):
                add_stereo(left, right, snare, round((t0 + fill) * beat * RATE),
                           pan=-0.15 + 0.1 * fill, gain=0.46, wrap=True)

    # Neoclassical 16th-note baroque harvester shred arpeggio
    arp = [0, 2, 4, 5, 4, 2, 3, 5]
    steps = bars * 16
    for s in range(steps):
        chord = chords[s // 16]
        note = chord[arp[s % 8] % len(chord)] + 24
        pluck = synth_bell_pluck(midi_freq(note), beat * 0.24, bright=1.45, warmth=0.35)
        pan = -0.48 + 0.96 * ((s % 8) / 7.0)
        add_stereo(left, right, pluck, round(s * 0.25 * beat * RATE),
                   pan=pan, gain=0.20, wrap=True)

    # Iconic 16-bar Monarch Boss Lead (climbs an octave at bar 9)
    melody = [
        # Bars 1-4: Dm -> Bb -> Gm -> A7
        (0.0, 74, 0.75), (0.75, 76, 0.75), (1.5, 77, 1.0), (2.5, 81, 0.75), (3.25, 79, 0.75),
        (4.0, 77, 1.25), (5.25, 76, 0.75), (6.0, 74, 1.5), (7.5, 76, 0.5),
        (8.0, 79, 0.75), (8.75, 81, 0.75), (9.5, 82, 1.0), (10.5, 81, 0.75), (11.25, 79, 0.75),
        (12.0, 77, 1.0), (13.0, 76, 1.0), (14.0, 73, 1.5), (15.5, 76, 0.5),
        # Bars 5-8: Dm -> C -> Eb (Phrygian!) -> A7
        (16.0, 74, 0.75), (16.75, 77, 0.75), (17.5, 81, 1.0), (18.5, 86, 1.0), (19.5, 84, 0.5),
        (20.0, 84, 1.25), (21.25, 83, 0.75), (22.0, 79, 1.5), (23.5, 81, 0.5),
        (24.0, 82, 0.75), (24.75, 84, 0.75), (25.5, 87, 1.0), (26.5, 86, 0.75), (27.25, 82, 0.75),
        (28.0, 81, 1.5), (29.5, 79, 0.5), (30.0, 77, 0.75), (30.75, 76, 0.5), (31.25, 73, 0.75),
        # Bars 9-12: Climax octave surge
        (32.0, 86, 0.75), (32.75, 88, 0.75), (33.5, 89, 1.0), (34.5, 93, 0.75), (35.25, 91, 0.75),
        (36.0, 89, 1.0), (37.0, 88, 0.75), (37.75, 86, 0.75), (38.5, 84, 1.0), (39.5, 88, 0.5),
        (40.0, 91, 0.75), (40.75, 89, 0.75), (41.5, 88, 1.0), (42.5, 86, 0.75), (43.25, 82, 0.75),
        (44.0, 85, 1.0), (45.0, 88, 0.75), (45.75, 91, 0.75), (46.5, 93, 1.5),
        # Bars 13-16: Final Sovereign Descent -> A7 turnaround
        (48.0, 94, 1.0), (49.0, 93, 0.5), (49.5, 91, 0.5), (50.0, 89, 1.25), (51.25, 86, 0.75),
        (52.0, 88, 1.0), (53.0, 89, 0.75), (53.75, 91, 0.75), (54.5, 88, 1.0), (55.5, 86, 0.5),
        (56.0, 87, 0.75), (56.75, 89, 0.75), (57.5, 91, 1.0), (58.5, 93, 1.0), (59.5, 91, 0.5),
        (60.0, 89, 1.0), (61.0, 88, 0.75), (61.75, 85, 0.75), (62.5, 81, 1.5),
    ]
    for b_pos, note, b_len in melody:
        v = synth_boss_lead(midi_freq(note), b_len * beat * 0.94)
        add_stereo(left, right, v, round(b_pos * beat * RATE), pan=0.04, gain=0.33, wrap=True)

    ping_pong_delay(left, right, beat * 0.5, 0.28, 0.18, wrap=True)
    stereo_reverb(left, right, wet=0.14, wrap=True)
    save_stereo(BGM_OUT / "kingBGM.wav", left, right, target_peak=0.88, drive=1.28)


# ---------------------------------------------------------------------------
# Phase 4: Seasonal & Spatial Winter Audio
# ---------------------------------------------------------------------------

def _synth_sleigh_bell_hit(rng: Random, bright: float = 1.0) -> list[float]:
    dur = 0.14
    n = round(dur * RATE)
    noise = [rng.uniform(-1.0, 1.0) for _ in range(n)]
    shimmer = svf_bandpass(noise, 7400.0 * bright, 1.6)
    out = [0.0] * n
    freqs = (3120.0, 4680.0, 6240.0, 8110.0)
    for i in range(n):
        t = i / RATE
        ring = sum(sin(tau * f * t) for f in freqs) * 0.20
        env = min(1.0, t / 0.002) * exp(-24.0 * t)
        out[i] = env * (0.65 * shimmer[i] + 0.35 * ring)
    return out


def render_winter_sfx() -> None:
    WINTER_SFX_OUT.mkdir(parents=True, exist_ok=True)
    rng = Random(20261225)

    # 1. snow_crunch.wav: granular crisp crystalline boot/scoop crunch
    dur = 0.18
    n = round(dur * RATE)
    raw = [rng.uniform(-1.0, 1.0) for _ in range(n)]
    band = svf_bandpass(raw, 2200.0, 1.1)
    crunch_l, crunch_r = [0.0] * n, [0.0] * n
    for i in range(n):
        t = i / RATE
        pulses = 0.55 + 0.45 * sin(tau * 46.0 * t)
        env = min(1.0, t / 0.004) * exp(-13.0 * t)
        crunch_l[i] = env * pulses * band[i]
        crunch_r[i] = env * pulses * band[(i + 17) % n]
    save_stereo(WINTER_SFX_OUT / "snow_crunch.wav", crunch_l, crunch_r, target_peak=0.78, fade_tail=True)

    # 2. snow_scatter.wav: powdery airy dispersion
    n = round(0.28 * RATE)
    ns = [rng.uniform(-1.0, 1.0) for _ in range(n)]
    hi = svf_bandpass(ns, 4200.0, 0.9)
    sl = [min(1.0, i / 180.0) * exp(-9.5 * (i / RATE)) * hi[i] for i in range(n)]
    sr = [min(1.0, i / 180.0) * exp(-9.5 * (i / RATE)) * hi[(i + 31) % n] for i in range(n)]
    save_stereo(WINTER_SFX_OUT / "snow_scatter.wav", sl, sr, target_peak=0.78, fade_tail=True)

    # 3. snowball_throw.wav: crisp aerodynamic whoosh
    sweep = synth_air_sweep(0.20, 420.0, 1450.0)
    wl, wr = list(sweep), list(sweep)
    add_stereo(wl, wr, synth_bell_pluck(880.0, 0.09, bright=0.7), 0, pan=0.0, gain=0.18)
    save_stereo(WINTER_SFX_OUT / "snowball_throw.wav", wl, wr, target_peak=0.76, fade_tail=True)

    # 4. snowball_shatter.wav: impact thump + icy spray
    n = round(0.32 * RATE)
    sl, sr = [0.0] * n, [0.0] * n
    add_stereo(sl, sr, synth_kick(0.11), 0, pan=0.0, gain=0.45)
    spray = svf_bandpass([rng.uniform(-1.0, 1.0) for _ in range(n)], 4800.0, 1.1)
    for i in range(n):
        t = i / RATE
        e = min(1.0, t / 0.002) * exp(-10.0 * t)
        sl[i] += e * spray[i] * 0.65
        sr[i] += e * spray[(i + 23) % n] * 0.65
    for idx, note in enumerate((91, 95, 98)):
        add_stereo(sl, sr, synth_bell_pluck(midi_freq(note), 0.14, 1.3), round(idx * 0.025 * RATE),
                   pan=-0.35 + 0.35 * idx, gain=0.22)
    save_stereo(WINTER_SFX_OUT / "snowball_shatter.wav", sl, sr, target_peak=0.82, fade_tail=True)

    # 5. ice_crack.wav: sparkling faceted crystal crack
    n = round(0.28 * RATE)
    il, ir = [0.0] * n, [0.0] * n
    snap = svf_bandpass([rng.uniform(-1.0, 1.0) for _ in range(round(0.12 * RATE))], 6200.0, 2.2)
    for i in range(len(snap)):
        t = i / RATE
        e = exp(-34.0 * t)
        il[i] += snap[i] * e * 0.7
        ir[i] += snap[(i + 11) % len(snap)] * e * 0.7
    for idx, freq in enumerate((2640.0, 3951.0, 5274.0)):
        add_stereo(il, ir, synth_bell_pluck(freq, 0.18, 1.4, warmth=0.08), round(idx * 0.018 * RATE),
                   pan=-0.4 + 0.4 * idx, gain=0.45)
    save_stereo(WINTER_SFX_OUT / "ice_crack.wav", il, ir, target_peak=0.82, fade_tail=True)

    # 6. plow_engine.wav: seamless 2.0s warm miniature truck motor purr
    dur_e = 2.0
    ne = round(dur_e * RATE)
    f_eng = loop_freq(33, dur_e)
    pl_raw = [0.0] * ne
    for i in range(ne):
        t = i / RATE
        chug = 0.78 + 0.22 * sin(tau * (8.0 * t))
        tone = sin(tau * f_eng * t) + 0.48 * sin(2.0 * tau * f_eng * t) + 0.22 * sin(3.0 * tau * f_eng * t)
        pl_raw[i] = tone * chug
    filtered_e = svf_lowpass(pl_raw, lambda _: 240.0, 0.9)
    save_stereo(WINTER_SFX_OUT / "plow_engine.wav", filtered_e, list(filtered_e), target_peak=0.72)

    # 7. plow_horn.wav: cheerful toy truck double beep
    dur_h = 0.38
    nh = round(dur_h * RATE)
    hl, hr = [0.0] * nh, [0.0] * nh
    for t_off, t_len in ((0.0, 0.12), (0.16, 0.19)):
        for f_hz in (midi_freq(65), midi_freq(69)):
            note_v = synth_lead_note(f_hz, t_len, vibrato=False)
            add_stereo(hl, hr, note_v, round(t_off * RATE), pan=0.0, gain=0.48)
    save_stereo(WINTER_SFX_OUT / "plow_horn.wav", hl, hr, target_peak=0.82, fade_tail=True)

    # 8. festive_chime.wav: twinkling celesta shimmer
    n = round(0.58 * RATE)
    fl, fr = [0.0] * n, [0.0] * n
    for idx, note in enumerate((84, 88, 91, 96, 100)):
        add_stereo(fl, fr, synth_bell_pluck(midi_freq(note), 0.36, 1.35, 0.15),
                   round(idx * 0.048 * RATE), pan=-0.55 + 0.275 * idx, gain=0.55)
    stereo_reverb(fl, fr, wet=0.22, wrap=False)
    save_stereo(WINTER_SFX_OUT / "festive_chime.wav", fl, fr, target_peak=0.82, fade_tail=True)

    # 9. ornament_clink.wav: hollow glass tree ornament ting
    n = round(0.24 * RATE)
    ol, or_ = [0.0] * n, [0.0] * n
    add_stereo(ol, or_, synth_bell_pluck(midi_freq(96), 0.19, 1.5, 0.05), 0, pan=-0.15, gain=0.6)
    add_stereo(ol, or_, synth_bell_pluck(midi_freq(103), 0.16, 1.4, 0.05), round(0.014 * RATE), pan=0.15, gain=0.45)
    save_stereo(WINTER_SFX_OUT / "ornament_clink.wav", ol, or_, target_peak=0.78, fade_tail=True)

    # 10. gift_pop.wav: cork-lid pop + ascending gift shimmer
    n = round(0.38 * RATE)
    gl, gr = [0.0] * n, [0.0] * n
    add_stereo(gl, gr, synth_glide(0.09, 260.0, 920.0), 0, pan=0.0, gain=0.65)
    for idx, note in enumerate((79, 84, 91)):
        add_stereo(gl, gr, synth_bell_pluck(midi_freq(note), 0.22, 1.25),
                   round((0.05 + idx * 0.045) * RATE), pan=-0.3 + 0.3 * idx, gain=0.48)
    save_stereo(WINTER_SFX_OUT / "gift_pop.wav", gl, gr, target_peak=0.82, fade_tail=True)

    # 11. winter_fanfare.wav: warm holiday celebration flourish
    n = round(0.95 * RATE)
    wl, wr = [0.0] * n, [0.0] * n
    for idx, (note, dur_n) in enumerate(((74, 0.18), (78, 0.18), (81, 0.20), (86, 0.56))):
        add_stereo(wl, wr, synth_bell_pluck(midi_freq(note), dur_n, 1.35, 0.22),
                   round(idx * 0.11 * RATE), pan=-0.45 + 0.30 * idx, gain=0.48)
        add_stereo(wl, wr, synth_rhodes(midi_freq(note - 12), dur_n + 0.15),
                   round(idx * 0.11 * RATE), pan=0.25 - 0.15 * idx, gain=0.35)
    add_stereo(wl, wr, _synth_sleigh_bell_hit(rng), round(0.33 * RATE), pan=0.0, gain=0.45)
    stereo_reverb(wl, wr, wet=0.25, wrap=False)
    save_stereo(WINTER_SFX_OUT / "winter_fanfare.wav", wl, wr, target_peak=0.84, fade_tail=True)

    # 12. distant_bells.wav: stereo panned soft distant sleigh bells
    n = round(0.62 * RATE)
    dl, dr = [0.0] * n, [0.0] * n
    for k in range(5):
        add_stereo(dl, dr, _synth_sleigh_bell_hit(rng, bright=0.9 + 0.05 * k),
                   round(k * 0.09 * RATE), pan=-0.5 + 0.25 * k, gain=0.52)
    stereo_reverb(dl, dr, wet=0.32, wrap=False)
    save_stereo(WINTER_SFX_OUT / "distant_bells.wav", dl, dr, target_peak=0.76, fade_tail=True)

    # 13. winter_ambience.wav: seamless 6.0s gentle winter breeze loop
    dur_a = 6.0
    na = round(dur_a * RATE)
    n_l = [rng.uniform(-1.0, 1.0) for _ in range(na)]
    n_r = [rng.uniform(-1.0, 1.0) for _ in range(na)]
    # Make filter seamless via double pass
    w_l = svf_bandpass(n_l * 2, 520.0, 1.25)[na:]
    w_r = svf_bandpass(n_r * 2, 560.0, 1.25)[na:]
    for i in range(na):
        lfo = 0.62 + 0.38 * sin(tau * i / na)
        lfo_r = 0.62 + 0.38 * sin(tau * i / na + 0.9)
        w_l[i] *= lfo * 0.45
        w_r[i] *= lfo_r * 0.45
    save_stereo(WINTER_SFX_OUT / "winter_ambience.wav", w_l, w_r, target_peak=0.55)


def render_winter_bgm() -> None:
    rng = Random(20261205)

    # 1. winterMenuBGM.wav (8 bars @ 108 BPM G Major warm glockenspiel + hearth pad)
    bpm = 108.0
    beat = 60.0 / bpm
    bars = 8
    dur = bars * 4.0 * beat
    n = round(dur * RATE)
    chords = [[67, 71, 74, 78], [64, 67, 71, 74], [60, 64, 67, 72], [62, 66, 69, 74],
              [67, 71, 74, 79], [64, 67, 71, 76], [60, 64, 67, 71], [62, 66, 69, 72]]
    left, right = synth_stereo_pad_layer(chords, dur, 560.0, 320.0, saw_mix=0.25)
    bass_roots = [43, 40, 36, 38, 43, 40, 36, 38]
    sleigh = _synth_sleigh_bell_hit(rng, 0.85)
    mel = [79, 83, 81, 79, 76, 79, 74, 76, 79, 81, 83, 86, 84, 83, 81, 78]
    for bar in range(bars):
        b0 = bar * 4.0
        bv = synth_bass_note(midi_freq(bass_roots[bar]), beat * 1.9, punch=0.45)
        add_stereo(left, right, bv, round(b0 * beat * RATE), pan=0.0, gain=0.22, wrap=True)
        add_stereo(left, right, bv, round((b0 + 2.0) * beat * RATE), pan=0.0, gain=0.18, wrap=True)
        for sub in range(4):
            gain_s = 0.08 if (sub % 2) else 0.13
            add_stereo(left, right, sleigh, round((b0 + sub) * beat * RATE),
                       pan=-0.25 + 0.5 * (sub % 2), gain=gain_s, wrap=True)
        for step_i in range(2):
            idx = (bar * 2 + step_i) % len(mel)
            v = synth_bell_pluck(midi_freq(mel[idx]), beat * 1.4, bright=1.05, warmth=0.2)
            add_stereo(left, right, v, round((b0 + step_i * 2.0) * beat * RATE),
                       pan=-0.22 if step_i == 0 else 0.22, gain=0.34, wrap=True)
            rh = synth_rhodes(midi_freq(chords[bar][1]), beat * 1.2)
            add_stereo(left, right, rh, round((b0 + step_i * 2.0 + 0.5) * beat * RATE),
                       pan=0.18 if step_i == 0 else -0.18, gain=0.18, wrap=True)
    ping_pong_delay(left, right, beat * 0.75, 0.25, 0.18, wrap=True)
    stereo_reverb(left, right, wet=0.24, wrap=True)
    save_stereo(BGM_OUT / "winterMenuBGM.wav", left, right, target_peak=0.84)

    # 2. winterArcadeBGM.wav (8 bars @ 136 BPM crisp sleigh pulse + bright fest synthwave)
    bpm = 136.0
    beat = 60.0 / bpm
    dur = bars * 4.0 * beat
    chords_a = [[64, 67, 71, 74], [60, 64, 67, 72], [67, 71, 74, 79], [62, 66, 69, 74]] * 2
    left, right = synth_stereo_pad_layer(chords_a, dur, 920.0, 620.0, saw_mix=0.45)
    kick = synth_kick(0.20)
    snare = synth_snare(rng, 0.16)
    hat = synth_hat(rng, False)
    roots_a = [40, 36, 43, 38] * 2
    for bar in range(bars):
        b0 = bar * 4.0
        for q in range(4):
            bt = b0 + q
            add_stereo(left, right, kick, round(bt * beat * RATE), pan=0.0, gain=0.48, wrap=True)
            if q % 2 == 1:
                add_stereo(left, right, snare, round(bt * beat * RATE), pan=0.04, gain=0.35, wrap=True)
            add_stereo(left, right, hat, round((bt + 0.5) * beat * RATE), pan=0.28, gain=0.16, wrap=True)
            add_stereo(left, right, sleigh, round((bt + 0.5) * beat * RATE), pan=-0.30, gain=0.14, wrap=True)
            b_note = synth_bass_note(midi_freq(roots_a[bar]), beat * 0.45, punch=1.0)
            add_stereo(left, right, b_note, round((bt + 0.5) * beat * RATE), pan=0.0, gain=0.28, wrap=True)
        for e_i in range(4):
            note = chords_a[bar][e_i % 4] + 12
            v = synth_bell_pluck(midi_freq(note), beat * 0.5, bright=1.3)
            add_stereo(left, right, v, round((b0 + e_i * 0.75) * beat * RATE),
                       pan=-0.35 + 0.22 * e_i, gain=0.28, wrap=True)
    ping_pong_delay(left, right, beat * 0.5, 0.24, 0.16, wrap=True)
    stereo_reverb(left, right, wet=0.16, wrap=True)
    save_stereo(BGM_OUT / "winterArcadeBGM.wav", left, right, target_peak=0.86)

    # 3. winterZenBGM.wav (8 bars @ 78 BPM serene ambient snow chime pads)
    bpm = 78.0
    beat = 60.0 / bpm
    dur = bars * 4.0 * beat
    chords_z = [[62, 66, 69, 73], [59, 62, 66, 69], [55, 59, 62, 66], [57, 61, 64, 69]] * 2
    left, right = synth_stereo_pad_layer(chords_z, dur, 480.0, 220.0, saw_mix=0.18)
    zen_notes = [74, 78, 81, 86, 85, 81, 78, 76]
    for bar in range(bars):
        b0 = bar * 4.0
        for step_i in range(2):
            nt = zen_notes[(bar * 2 + step_i) % len(zen_notes)]
            v = synth_bell_pluck(midi_freq(nt), beat * 2.2, bright=0.85, warmth=0.35)
            add_stereo(left, right, v, round((b0 + step_i * 2.0) * beat * RATE),
                       pan=-0.42 if (step_i == 0) else 0.42, gain=0.32, wrap=True)
    ping_pong_delay(left, right, beat * 1.0, 0.30, 0.24, wrap=True)
    stereo_reverb(left, right, wet=0.30, wrap=True)
    save_stereo(BGM_OUT / "winterZenBGM.wav", left, right, target_peak=0.82)

    # 4. winterKingBGM.wav (8 bars @ 144 BPM orchestral winter sovereign boss drama)
    bpm = 144.0
    beat = 60.0 / bpm
    dur = bars * 4.0 * beat
    chords_k = [[62, 65, 69], [60, 63, 67], [58, 62, 65], [57, 61, 64]] * 2
    left, right = synth_stereo_pad_layer(chords_k, dur, 840.0, 640.0, saw_mix=0.58)
    roots_k = [38, 36, 34, 33] * 2
    lead_k = [74, 77, 81, 80, 79, 77, 76, 73]
    for bar in range(bars):
        b0 = bar * 4.0
        for q in range(4):
            bt = b0 + q
            add_stereo(left, right, kick, round(bt * beat * RATE), pan=0.0, gain=0.52, wrap=True)
            if q % 2 == 1:
                add_stereo(left, right, snare, round(bt * beat * RATE), pan=0.0, gain=0.40, wrap=True)
            bb = synth_bass_note(midi_freq(roots_k[bar]), beat * 0.45, punch=1.35)
            add_stereo(left, right, bb, round(bt * beat * RATE), pan=0.0, gain=0.30, wrap=True)
            add_stereo(left, right, bb, round((bt + 0.5) * beat * RATE), pan=0.0, gain=0.22, wrap=True)
        for st in range(2):
            v = synth_boss_lead(midi_freq(lead_k[(bar * 2 + st) % len(lead_k)]), beat * 1.4)
            add_stereo(left, right, v, round((b0 + st * 2.0) * beat * RATE),
                       pan=-0.16 if st == 0 else 0.16, gain=0.28, wrap=True)
            bell = synth_bell_pluck(midi_freq(lead_k[(bar * 2 + st) % len(lead_k)] + 12), beat * 0.8, 1.4)
            add_stereo(left, right, bell, round((b0 + st * 2.0) * beat * RATE),
                       pan=0.25 if st == 0 else -0.25, gain=0.24, wrap=True)
    ping_pong_delay(left, right, beat * 0.5, 0.25, 0.16, wrap=True)
    stereo_reverb(left, right, wet=0.16, wrap=True)
    save_stereo(BGM_OUT / "winterKingBGM.wav", left, right, target_peak=0.87, drive=1.24)

    # 5. winterSleighStem.wav (Hybrid overlay stem: gentle sparkling sleigh bells & celesta)
    bpm = 124.0
    beat = 60.0 / bpm
    dur = bars * 4.0 * beat
    n_s = round(dur * RATE)
    sl, sr = [0.0] * n_s, [0.0] * n_s
    stem_notes = [79, 83, 86, 91, 88, 86, 83, 79]
    for bar in range(bars):
        b0 = bar * 4.0
        for q in range(4):
            add_stereo(sl, sr, sleigh, round((b0 + q + 0.5) * beat * RATE),
                       pan=-0.35 if (q % 2 == 0) else 0.35, gain=0.28, wrap=True)
        nt = stem_notes[bar % len(stem_notes)]
        add_stereo(sl, sr, synth_bell_pluck(midi_freq(nt), beat * 1.1, bright=1.25),
                   round(b0 * beat * RATE), pan=0.20 if (bar % 2 == 0) else -0.20, gain=0.36, wrap=True)
    stereo_reverb(sl, sr, wet=0.24, wrap=True)
    save_stereo(BGM_OUT / "winterSleighStem.wav", sl, sr, target_peak=0.78)


if __name__ == "__main__":
    import sys
    SFX_OUT.mkdir(parents=True, exist_ok=True)
    UI_OUT.mkdir(parents=True, exist_ok=True)
    GAME_OUT.mkdir(parents=True, exist_ok=True)
    WINTER_SFX_OUT.mkdir(parents=True, exist_ok=True)
    BGM_OUT.mkdir(parents=True, exist_ok=True)

    winter_only = "--winter-only" in sys.argv
    if not winter_only:
        render_step()
        render_danger()
        render_time_warn()
        render_ui_sfx()
        render_gameplay_sfx()
        render_chime("denied", [52, 48], 0.068, 0.11, bright=0.55, spread=0.25, delay_wet=0.0)
        for rows in range(1, 5):
            render_chime(
                f"clear{rows}",
                [72, 76, 79, 84, 88][: rows + 1],
                0.047,
                0.25,
                bright=1.0 + 0.12 * rows,
                spread=0.65,
                delay_wet=0.18,
            )
        render_chime("spin", [81, 76, 72, 84, 88], 0.042, 0.24, bright=1.25, spread=0.7, delay_wet=0.20)
        render_chime("perfect", [72, 76, 79, 83, 84, 88, 91, 96], 0.054, 0.42, bright=1.30, spread=0.8, delay_wet=0.24)
        render_chime("finish", [67, 72, 76, 79, 76, 84], 0.082, 0.46, bright=1.20, spread=0.6, delay_wet=0.22)
        render_chime("draw", [72, 67, 72], 0.11, 0.36, bright=0.85, spread=0.35, delay_wet=0.18)

        render_menu_bgm()
        render_zen_bgm()
        render_daily_bgm()
        render_versus_bgm()
        render_king_bgm()

    render_winter_sfx()
    render_winter_bgm()
