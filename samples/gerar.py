"""Gera os samples do CAF-DJ por sintese (sons proprios, sem direito autoral de terceiros).

Uso: python3 samples/gerar.py   (grava os .wav na pasta samples/Samples CAF-DJ)
Os arquivos ficam no repositorio; rodar de novo da exatamente os mesmos sons (semente fixa).
"""
import os
import wave

import numpy as np
from scipy import signal

SR = 44100
rng = np.random.default_rng(2026)
OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "Samples CAF-DJ")


def t_of(seconds):
    return np.arange(int(seconds * SR)) / SR


def phase_of(freq):
    """Fase de uma frequencia que muda no tempo (freq e um array, em Hz)."""
    return 2 * np.pi * np.cumsum(freq) / SR


def saw(ph):
    return 2 * ((ph / (2 * np.pi)) % 1.0) - 1


def square(ph, duty=0.5):
    return np.where(((ph / (2 * np.pi)) % 1.0) < duty, 1.0, -1.0)


def fade(x, a=0.005, r=0.05):
    n = len(x)
    env = np.ones(n)
    na, nr = int(a * SR), int(r * SR)
    if na:
        env[:na] = np.linspace(0, 1, na)
    if nr:
        env[-nr:] *= np.linspace(1, 0, nr)
    return x * env


def lowpass(x, hz, order=4):
    b, a = signal.butter(order, min(hz, SR * 0.45) / (SR / 2), "low")
    return signal.lfilter(b, a, x)


def highpass(x, hz, order=2):
    b, a = signal.butter(order, hz / (SR / 2), "high")
    return signal.lfilter(b, a, x)


def sweep_filter(x, f_start, f_end, kind="low", q=4.0, step=256):
    """Filtro que anda (ressonante), em blocos, para riser e downlifter."""
    y = np.zeros_like(x)
    zi = None
    n = len(x)
    for i in range(0, n, step):
        frac = i / max(1, n - 1)
        f = f_start * (f_end / f_start) ** frac
        w0 = 2 * np.pi * min(f, SR * 0.45) / SR
        alpha = np.sin(w0) / (2 * q)
        cw = np.cos(w0)
        if kind == "low":
            b = np.array([(1 - cw) / 2, 1 - cw, (1 - cw) / 2])
        elif kind == "band":
            b = np.array([alpha, 0, -alpha])
        else:
            b = np.array([(1 + cw) / 2, -(1 + cw), (1 + cw) / 2])
        a = np.array([1 + alpha, -2 * cw, 1 - alpha])
        b, a = b / a[0], a / a[0]
        if zi is None:
            zi = np.zeros(2)
        seg, zi = signal.lfilter(b, a, x[i:i + step], zi=zi)
        y[i:i + step] = seg
    return y


def stereo(left, right=None, width=0.0):
    if right is None:
        right = left
    if width:
        d = int(width * SR)
        right = np.concatenate([np.zeros(d), right])[:len(left)]
    return np.stack([left, right], axis=1)


def save(name, x, peak_db=-3.0, drive=1.0):
    """drive > 1: saturacao suave, para ruidos (riser, descida) nao ficarem baixos demais perto dos outros."""
    if x.ndim == 1:
        x = stereo(x)
    if drive > 1.0:
        x = np.tanh(x / np.max(np.abs(x)) * drive)
    peak = np.max(np.abs(x))
    if peak > 0:
        x = x / peak * (10 ** (peak_db / 20))
    data = (np.clip(x, -1, 1) * 32767).astype("<i2")
    os.makedirs(OUT, exist_ok=True)
    with wave.open(os.path.join(OUT, name), "wb") as w:
        w.setnchannels(2)
        w.setsampwidth(2)
        w.setframerate(SR)
        w.writeframes(data.tobytes())


# 1. Sirene dub: o classico "uiu-uiu" que sobe e desce, com eco.
def sirene_dub():
    t = t_of(3.2)
    lfo = 0.5 * (1 + np.sin(2 * np.pi * 2.2 * t - np.pi / 2))
    freq = 380 + 900 * lfo ** 1.5
    x = 0.6 * square(phase_of(freq), 0.5) + 0.4 * np.sin(phase_of(freq))
    x = lowpass(x, 3500)
    x = fade(x, 0.01, 0.4)
    out = x.copy()
    d = int(0.28 * SR)
    for k, g in enumerate([0.45, 0.25, 0.12], start=1):      # eco
        out = np.concatenate([out, np.zeros(d)])
        out[k * d:k * d + len(x)] += g * x
    return stereo(out, width=0.012)


# 2. Sirene alarme: duas notas alternando (estilo policia europeia).
def sirene_alarme():
    t = t_of(2.4)
    freq = np.where((t * 2.5) % 1.0 < 0.5, 660.0, 880.0)
    freq = lowpass(freq, 40, 1)                               # troca de nota sem estalo
    x = 0.7 * saw(phase_of(freq)) + 0.3 * saw(phase_of(freq * 1.005))
    x = lowpass(x, 4000)
    return stereo(fade(x, 0.01, 0.15), width=0.008)


# 3. Buzina (airhorn): tres toques curtos e um longo, acorde de dentes de serra.
def buzina():
    def blast(seconds):
        t = t_of(seconds)
        bend = 1.0 + 0.04 * np.exp(-t * 30)                  # ataque um pouco acima, como o ar entrando
        base = 466.0
        x = sum(saw(phase_of(base * r * bend * (1 + 0.003 * k))) for k, r in enumerate([1.0, 1.26, 1.5, 2.0]))
        x = lowpass(x, 5000) + 0.15 * highpass(rng.standard_normal(len(t)), 3000) * np.exp(-t * 20)
        return fade(x, 0.004, 0.03)
    gap = np.zeros(int(0.05 * SR))
    x = np.concatenate([blast(0.12), gap, blast(0.12), gap, blast(0.12), gap, blast(0.7)])
    return stereo(x, width=0.006)


# 4. Laser: "piu" descendo rapido.
def laser():
    t = t_of(0.45)
    freq = 2600 * np.exp(-t * 9) + 120
    mod = np.sin(phase_of(freq * 2.01)) * 2.5                  # FM: brilho de "raio"
    x = np.sin(phase_of(freq) + mod) * np.exp(-t * 6)
    return stereo(fade(x, 0.002, 0.05), width=0.01)


# 5. Rajada de laser: quatro tiros, cada um um pouco mais grave.
def laser_rajada():
    shots = []
    for k in range(4):
        t = t_of(0.16)
        f0 = 3200 / (1.18 ** k)
        freq = f0 * np.exp(-t * 18) + 200
        x = np.sin(phase_of(freq) + 2.0 * np.sin(phase_of(freq * 1.5))) * np.exp(-t * 14)
        shots.append(fade(x, 0.001, 0.02))
        shots.append(np.zeros(int(0.04 * SR)))
    x = np.concatenate(shots)
    left = x.copy()
    right = x.copy()
    n = len(x)
    pan = np.linspace(-0.6, 0.6, n)                            # os tiros cruzam de um lado ao outro
    return np.stack([left * (1 - pan) / 1.6, right * (1 + pan) / 1.6], axis=1)


# 6. Explosao: grave caindo + ruido que abre e se fecha.
def explosao():
    t = t_of(2.6)
    sub = np.sin(phase_of(30 + 120 * np.exp(-t * 6))) * np.exp(-t * 2.2)
    noise = rng.standard_normal(len(t))
    burst = lowpass(noise, 900) * np.exp(-t * 3.0) + 0.4 * lowpass(noise, 5000) * np.exp(-t * 14)
    crackle = (rng.random(len(t)) > 0.9985) * rng.standard_normal(len(t)) * np.exp(-t * 2.5) * 0.8
    x = 1.0 * sub + 0.9 * burst + lowpass(crackle, 3000)
    x = np.tanh(x * 1.8)                                       # saturacao: mais "peso"
    l = x + 0.1 * lowpass(rng.standard_normal(len(t)), 600) * np.exp(-t * 2)
    r = x + 0.1 * lowpass(rng.standard_normal(len(t)), 600) * np.exp(-t * 2)
    return stereo(fade(l, 0.001, 0.3), fade(r, 0.001, 0.3))


# 7. Subida (riser): ruido com filtro abrindo + tom subindo, 4 segundos de tensao.
def subida():
    t = t_of(4.0)
    noise = rng.standard_normal(len(t))
    x = sweep_filter(noise, 200, 9000, "band", q=2.5) * (0.2 + 0.8 * (t / t[-1]) ** 2)
    tone = 0.25 * saw(phase_of(110 * 2 ** (3 * t / t[-1]))) * (t / t[-1]) ** 3
    x = x + lowpass(tone, 6000)
    l = fade(x, 0.05, 0.02)
    r = fade(sweep_filter(rng.standard_normal(len(t)), 200, 9000, "band", q=2.5)
             * (0.2 + 0.8 * (t / t[-1]) ** 2) + lowpass(tone, 6000), 0.05, 0.02)
    return stereo(l, r)


# 8. Descida (downlifter): ruido fechando e caindo, para depois do drop.
def descida():
    t = t_of(3.0)
    env = np.exp(-t * 1.3)
    l = sweep_filter(rng.standard_normal(len(t)), 9000, 150, "low", q=3.0) * env
    r = sweep_filter(rng.standard_normal(len(t)), 9000, 150, "low", q=3.0) * env
    tone = 0.3 * np.sin(phase_of(880 * 2 ** (-4 * t / t[-1]))) * env
    return stereo(fade(l + tone, 0.002, 0.2), fade(r + tone, 0.002, 0.2))


SONS = [
    ("01 Sirene dub.wav", sirene_dub, 1.0),
    ("02 Sirene alarme.wav", sirene_alarme, 1.0),
    ("03 Buzina.wav", buzina, 1.6),
    ("04 Laser.wav", laser, 1.0),
    ("05 Rajada de laser.wav", laser_rajada, 1.0),
    ("06 Explosao.wav", explosao, 1.0),
    ("07 Subida (riser).wav", subida, 3.0),
    ("08 Descida.wav", descida, 3.0),
]

if __name__ == "__main__":
    for nome, f, drive in SONS:
        x = f()
        save(nome, x, drive=drive)
        print(f"{nome}: {x.shape[0] / SR:.2f} s")
