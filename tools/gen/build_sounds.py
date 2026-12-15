"""Synthesises every sound effect of the app (no recordings are used).

    python3 build_sounds.py OUT_DIR

Writes 44.1 kHz 16-bit WAV files:
    fire1..3.wav      .45 ACP muzzle blast + slide cycling + room tail (stereo)
    dry.wav           hammer falling on an empty chamber
    slide_back.wav    slide racked to the rear
    slide_fwd.wav     slide running back into battery
    mag_out.wav       magazine release and withdrawal
    mag_in.wav        magazine insertion and lock
    casing1..3.wav    spent case bouncing on a wooden table
    casing_roll.wav   case settling
    trigger.wav       trigger take-up click
"""
import os
import sys
import wave

import numpy as np
from scipy import signal

SR = 44100


def tt(dur):
    return np.arange(int(dur * SR)) / SR


def noise(rng, n):
    return rng.standard_normal(n)


def bp(x, lo, hi, order=2):
    sos = signal.butter(order, [lo, hi], btype='band', fs=SR, output='sos')
    return signal.sosfilt(sos, x)


def lp(x, fc, order=2):
    sos = signal.butter(order, fc, btype='low', fs=SR, output='sos')
    return signal.sosfilt(sos, x)


def hp(x, fc, order=2):
    sos = signal.butter(order, fc, btype='high', fs=SR, output='sos')
    return signal.sosfilt(sos, x)


def env_exp(t, tau, attack=0.0):
    e = np.exp(-t / tau)
    if attack > 0:
        e *= np.clip(t / attack, 0.0, 1.0)
    return e


def place(buf, x, at, gain=1.0):
    """Adds x into buf starting at time `at` (seconds)."""
    i = int(at * SR)
    if i >= len(buf):
        return
    n = min(len(x), len(buf) - i)
    buf[i:i + n] += x[:n] * gain


def modes(rng, dur, freqs, decays, amps=None, jitter=0.03):
    """Sum of exponentially damped sinusoids: a struck metal part."""
    t = tt(dur)
    out = np.zeros(len(t))
    if amps is None:
        amps = [1.0] * len(freqs)
    for f, d, a in zip(freqs, decays, amps):
        f = f * (1.0 + rng.uniform(-jitter, jitter))
        ph = rng.uniform(0, 2 * np.pi)
        out += a * np.sin(2 * np.pi * f * t + ph) * np.exp(-t / d)
    return out


def click(rng, dur=0.004, lo=1500.0, hi=9000.0):
    t = tt(dur)
    return bp(noise(rng, len(t)), lo, hi) * np.exp(-t / (dur * 0.3))


def sweep_sine(dur, f0, f1, tau_f, tau_a):
    """Sine whose frequency glides from f0 to f1 with time constant tau_f."""
    t = tt(dur)
    f = f1 + (f0 - f1) * np.exp(-t / tau_f)
    ph = 2 * np.pi * np.cumsum(f) / SR
    return np.sin(ph) * np.exp(-t / tau_a)


def saturate(x, drive):
    return np.tanh(x * drive) / np.tanh(drive)


def fade_out(x, sec=0.02):
    n = min(len(x), int(sec * SR))
    w = np.linspace(1.0, 0.0, n)
    x = x.copy()
    if x.ndim == 2:
        w = w[:, None]
    x[-n:] *= w
    return x


def norm(x, peak):
    m = np.max(np.abs(x))
    return x * (peak / m) if m > 0 else x


def write(path, x, peak=0.9):
    x = norm(x, peak)
    if x.ndim == 1:
        x = x[:, None]
    pcm = np.clip(x * 32767.0, -32768, 32767).astype('<i2')
    with wave.open(path, 'wb') as w:
        w.setnchannels(pcm.shape[1])
        w.setsampwidth(2)
        w.setframerate(SR)
        w.writeframes(pcm.tobytes())


# ---------------------------------------------------------------------------
def gunshot(seed):
    rng = np.random.default_rng(seed)
    dur = 2.0
    t = tt(dur)
    n = len(t)
    # muzzle blast: an almost instantaneous pressure spike followed by a few ms of turbulent gas
    blast = noise(rng, n) * env_exp(t, 0.0045)
    blast = hp(blast, 300.0)
    crack = hp(noise(rng, n), 2500.0) * env_exp(t, 0.0011)
    bark = bp(noise(rng, n), 280.0, 1700.0) * env_exp(t, 0.06)
    body = bp(noise(rng, n), 150.0, 650.0) * env_exp(t, 0.09)
    # low pressure wave (kept above ~100 Hz so that it survives small phone speakers)
    thump = sweep_sine(dur, 420.0, 115.0, 0.03, 0.07)
    sub = sweep_sine(dur, 190.0, 88.0, 0.05, 0.13) * 0.6
    # slide cycling: two steel-on-steel impacts
    mech = np.zeros(n)
    for at, g in ((0.016, 0.5), (0.058, 0.8)):
        m = modes(rng, 0.12, [1150.0, 2300.0, 3900.0, 5600.0], [0.018, 0.014, 0.010, 0.007], [0.5, 1.0, 0.8, 0.5])
        m[:int(0.002 * SR)] += click(rng, 0.002, 2000.0, 9000.0) * 1.5
        place(mech, m, at, g)
    dry = blast * 1.0 + crack * 1.6 + bark * 1.3 + body * 0.7 + thump * 0.6 + sub * 0.3 + mech * 0.3
    # early reflections off the table and walls
    early = np.zeros(n)
    for at, g, fc in ((0.011, 0.42, 5200.0), (0.021, 0.34, 3800.0), (0.034, 0.27, 3000.0), (0.049, 0.2, 2400.0),
                      (0.071, 0.15, 1900.0)):
        place(early, lp(dry, fc), at, g)
    # diffuse tail: noise whose brightness decays faster than its level
    tailL = np.zeros(n)
    tailR = np.zeros(n)
    for buf, s in ((tailL, 11), (tailR, 23)):
        r2 = np.random.default_rng(seed * 31 + s)
        nz = noise(r2, n)
        a = lp(nz, 6500.0) * env_exp(t, 0.11)
        b = lp(nz, 1800.0) * env_exp(t, 0.33)
        c = lp(nz, 600.0) * env_exp(t, 0.70)
        buf += (a * 0.6 + b * 0.5 + c * 0.22) * np.clip(t / 0.02, 0.0, 1.0)
    left = dry + early + tailL * 0.45
    right = dry + early + tailR * 0.45
    st = np.stack([left, right], axis=1)
    st = saturate(st * 1.3, 1.4)
    st = hp(st.T, 75.0).T
    return fade_out(st, 0.25)


def dry_fire(seed=5):
    rng = np.random.default_rng(seed)
    buf = np.zeros(int(0.3 * SR))
    c1 = modes(rng, 0.05, [1900.0, 4300.0, 7200.0], [0.006, 0.004, 0.003]) * 0.5
    c1[:int(0.003 * SR)] += click(rng, 0.003, 2500.0, 9000.0)
    place(buf, c1, 0.0, 0.45)
    c2 = modes(rng, 0.16, [1250.0, 2900.0, 6100.0, 9300.0], [0.022, 0.016, 0.009, 0.005], [0.7, 1.0, 0.6, 0.3])
    c2[:int(0.004 * SR)] += click(rng, 0.004, 1800.0, 8000.0) * 1.2
    place(buf, c2, 0.027, 1.0)
    place(buf, sweep_sine(0.12, 240.0, 170.0, 0.02, 0.02), 0.027, 0.5)
    return buf


def scrape(rng, dur, f0, f1, q=3.0):
    """Sliding steel: band noise whose centre frequency glides from f0 to f1."""
    n = int(dur * SR)
    x = noise(rng, n)
    t = np.arange(n) / n
    out = np.zeros(n)
    # time-varying band-pass via a state-variable filter
    low = band = 0.0
    fc = f0 + (f1 - f0) * t
    fcoef = 2.0 * np.sin(np.pi * np.minimum(fc, SR / 6.5) / SR)
    for i in range(n):
        low += fcoef[i] * band
        high = x[i] - low - band / q
        band += fcoef[i] * high
        out[i] = band
    env = np.sin(np.pi * np.clip(t, 0, 1)) ** 0.7
    # chatter: the parts stick and slip
    chatter = 0.65 + 0.35 * np.abs(signal.sosfilt(signal.butter(2, 90.0, fs=SR, output='sos'), noise(rng, n))) * 6.0
    return out * env * np.clip(chatter, 0.2, 1.6)


def slide_back(seed=7):
    rng = np.random.default_rng(seed)
    buf = np.zeros(int(0.36 * SR))
    place(buf, scrape(rng, 0.085, 1400.0, 3600.0), 0.0, 0.5)
    m = modes(rng, 0.2, [880.0, 2250.0, 4100.0, 6800.0], [0.03, 0.02, 0.012, 0.007], [0.6, 1.0, 0.7, 0.4])
    m[:int(0.004 * SR)] += click(rng, 0.004, 1500.0, 8000.0) * 1.3
    place(buf, m, 0.085, 1.0)
    place(buf, sweep_sine(0.12, 210.0, 150.0, 0.02, 0.022), 0.085, 0.6)
    return buf


def slide_fwd(seed=9):
    rng = np.random.default_rng(seed)
    buf = np.zeros(int(0.45 * SR))
    place(buf, scrape(rng, 0.055, 3800.0, 1500.0), 0.0, 0.45)
    m = modes(rng, 0.25, [760.0, 1900.0, 3300.0, 5200.0, 7900.0], [0.04, 0.026, 0.016, 0.01, 0.006], [0.7, 1.0, 0.8, 0.5, 0.3])
    m[:int(0.005 * SR)] += click(rng, 0.005, 1200.0, 8000.0) * 1.5
    place(buf, m, 0.055, 1.0)
    place(buf, sweep_sine(0.16, 230.0, 140.0, 0.02, 0.03), 0.055, 0.8)
    # recoil spring twang
    t = tt(0.3)
    tw = np.sin(2 * np.pi * (540.0 * t + 9.0 * np.sin(2 * np.pi * 31.0 * t))) * np.exp(-t / 0.07)
    place(buf, tw, 0.06, 0.16)
    return buf


def mag_out(seed=13):
    rng = np.random.default_rng(seed)
    buf = np.zeros(int(0.42 * SR))
    c = modes(rng, 0.06, [2600.0, 5200.0], [0.006, 0.004]) * 0.6
    c[:int(0.003 * SR)] += click(rng, 0.003, 2500.0, 9000.0)
    place(buf, c, 0.0, 0.7)
    s = scrape(rng, 0.2, 900.0, 2300.0, q=4.0)
    # hollow sheet-metal resonance of the magazine tube
    s += bp(noise(rng, len(s)), 1000.0, 1400.0, 1) * np.sin(np.pi * np.linspace(0, 1, len(s))) * 0.6
    place(buf, s, 0.03, 0.55)
    e = modes(rng, 0.08, [1500.0, 3100.0, 4700.0], [0.012, 0.008, 0.005])
    place(buf, e, 0.235, 0.3)
    return buf


def mag_in(seed=17):
    rng = np.random.default_rng(seed)
    buf = np.zeros(int(0.42 * SR))
    s = scrape(rng, 0.1, 1100.0, 2700.0, q=4.0)
    s += bp(noise(rng, len(s)), 950.0, 1350.0, 1) * np.sin(np.pi * np.linspace(0, 1, len(s))) * 0.6
    place(buf, s, 0.0, 0.5)
    m = modes(rng, 0.2, [690.0, 1650.0, 3300.0, 6100.0], [0.03, 0.02, 0.012, 0.006], [0.8, 1.0, 0.7, 0.35])
    m[:int(0.004 * SR)] += click(rng, 0.004, 1500.0, 9000.0) * 1.4
    place(buf, m, 0.1, 1.0)
    place(buf, sweep_sine(0.14, 190.0, 130.0, 0.02, 0.028), 0.1, 0.8)
    c = modes(rng, 0.04, [3400.0, 6200.0], [0.005, 0.003])
    place(buf, c, 0.128, 0.25)
    return buf


def casing(seed):
    rng = np.random.default_rng(seed)
    dur = 0.62
    buf = np.zeros(int(dur * SR))
    base = np.array([2870.0, 4320.0, 6150.0, 8230.0, 10450.0]) * rng.uniform(0.94, 1.06)
    times = [0.0]
    gap = rng.uniform(0.075, 0.1)
    while len(times) < 7 and times[-1] + gap < dur - 0.12:
        times.append(times[-1] + gap)
        gap *= rng.uniform(0.55, 0.72)
    amps = [1.0, 0.55, 0.33, 0.2, 0.12, 0.07, 0.04]
    for i, (at, a) in enumerate(zip(times, amps)):
        f = base * (1.0 + rng.uniform(-0.012, 0.012))
        ring = modes(rng, 0.16, f, [0.05, 0.04, 0.028, 0.018, 0.012], [1.0, 0.8, 0.6, 0.4, 0.25], jitter=0.0)
        ring[:int(0.0015 * SR)] += click(rng, 0.0015, 3000.0, 12000.0) * 0.8
        place(buf, ring, at, a)
        # the wooden table answers with a short dull knock
        knock = modes(rng, 0.05, [rng.uniform(330.0, 520.0), rng.uniform(700.0, 950.0)], [0.012, 0.007])
        place(buf, knock, at, a * 0.5)
    return buf


def casing_roll(seed=29):
    rng = np.random.default_rng(seed)
    dur = 0.7
    buf = np.zeros(int(dur * SR))
    at = 0.0
    gap = 0.042
    a = 0.5
    base = np.array([2870.0, 4320.0, 6150.0, 8230.0])
    while at < dur - 0.1:
        f = base * rng.uniform(0.97, 1.03)
        ring = modes(rng, 0.06, f, [0.016, 0.012, 0.008, 0.005], [1.0, 0.7, 0.5, 0.3], jitter=0.0)
        place(buf, ring, at, a)
        at += gap * rng.uniform(0.85, 1.15)
        gap = max(0.011, gap * 0.9)
        a *= 0.9
    n = len(buf)
    roll = bp(noise(rng, n), 2500.0, 7000.0) * np.linspace(1.0, 0.0, n) ** 1.5 * 0.05
    return buf + roll


def trigger(seed=31):
    rng = np.random.default_rng(seed)
    buf = np.zeros(int(0.14 * SR))
    c = modes(rng, 0.05, [2400.0, 5100.0], [0.006, 0.003]) * 0.6
    c[:int(0.002 * SR)] += click(rng, 0.002, 1500.0, 7000.0)
    place(buf, c, 0.0, 1.0)
    c2 = modes(rng, 0.03, [3600.0], [0.004])
    place(buf, c2, 0.018, 0.35)
    return buf


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else 'sounds'
    os.makedirs(out, exist_ok=True)
    jobs = [
        ('fire1.wav', gunshot(101), 0.97),
        ('fire2.wav', gunshot(202), 0.97),
        ('fire3.wav', gunshot(303), 0.97),
        ('dry.wav', dry_fire(), 0.55),
        ('slide_back.wav', slide_back(), 0.70),
        ('slide_fwd.wav', slide_fwd(), 0.80),
        ('mag_out.wav', mag_out(), 0.60),
        ('mag_in.wav', mag_in(), 0.70),
        ('casing1.wav', casing(41), 0.42),
        ('casing2.wav', casing(42), 0.42),
        ('casing3.wav', casing(43), 0.42),
        ('casing_roll.wav', casing_roll(), 0.22),
        ('trigger.wav', trigger(), 0.30),
    ]
    for name, x, peak in jobs:
        write(os.path.join(out, name), x, peak)
        print(f'{name:16s} {len(x) / SR:5.2f}s  peak {peak:.2f}  rms {np.sqrt(np.mean(x ** 2)):.3f}')


if __name__ == '__main__':
    main()
