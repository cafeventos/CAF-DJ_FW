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



# ---------------------------------------------------------------------------------------------
# Loops de demonstracao do Loop e do Sync do sampler: 2 compassos 4/4 a 125 BPM, em La menor.
# Cada um tem exatamente 3,84 s (8 batidas): o sampler le 125 BPM pelo tamanho e o loop fecha certinho.
# Harmonia dos dois compassos: Am7 (4 tempos), Fmaj7 (2 tempos), G6 (2 tempos).
BPM = 125.0
BEAT = 60.0 / BPM
LOOP_N = int(round(8 * BEAT * SR))          # 169344 amostras


def midi_hz(m):
    return 440.0 * 2 ** ((m - 69) / 12)


def place(loop, sound, beat):
    """Soma um som no loop, a partir da batida 'beat'; o que passar do fim volta ao comeco (loop sem emenda)."""
    start = int(round(beat * BEAT * SR)) % LOOP_N
    n = len(sound)
    idx = (start + np.arange(n)) % LOOP_N
    np.add.at(loop, idx, sound)


def room(x, seconds=1.2, mix=0.18, seed=7):
    """Ambiencia: convolucao circular com uma cauda de ruido (a cauda tambem da a volta no loop)."""
    r = np.random.default_rng(seed)
    n = int(seconds * SR)
    ir = r.standard_normal(n) * np.exp(-np.arange(n) / SR * 5.0)
    ir = lowpass(ir, 6000)
    ir /= np.sqrt(np.sum(ir ** 2))
    pad = np.zeros(LOOP_N)
    pad[:min(n, LOOP_N)] = ir[:LOOP_N]
    wet = np.real(np.fft.ifft(np.fft.fft(x) * np.fft.fft(pad)))
    return x + mix * wet


def kick():
    t = t_of(0.45)
    f = 48 + 110 * np.exp(-t * 28)
    body = np.sin(phase_of(f)) * np.exp(-t * 7)
    click = highpass(rng.standard_normal(len(t)), 2000) * np.exp(-t * 300) * 0.3
    return fade(np.tanh(1.6 * (body + click)), 0.0, 0.04)


def clap():
    t = t_of(0.35)
    n = rng.standard_normal(len(t))
    env = np.zeros(len(t))
    for d in (0.0, 0.011, 0.022):                      # tres maos quase juntas
        k = int(d * SR)
        env[k:] += np.exp(-(t[: len(t) - k]) * 60)
    env += 0.6 * np.exp(-t * 14)                       # o "rabo" da palma
    b, a = signal.butter(2, [900 / (SR / 2), 2600 / (SR / 2)], "band")
    return signal.lfilter(b, a, n) * env


def hat(open_=False):
    t = t_of(0.28 if open_ else 0.06)
    n = highpass(rng.standard_normal(len(t)), 7000, 3)
    return n * np.exp(-t * (14 if open_ else 70))


def loop_house():
    L = np.zeros(LOOP_N)
    R = np.zeros(LOOP_N)
    for b in range(8):
        k = kick()
        place(L, k, b); place(R, k, b)
        if b % 2 == 1:
            c = clap() * 0.55
            place(L, c, b); place(R, c, b)
        oh = hat(True) * 0.22
        place(L, oh * 0.8, b + 0.5); place(R, oh, b + 0.5)
        for s16 in (0.25, 0.75):
            ch = hat() * (0.12 if s16 == 0.25 else 0.09)
            place(L, ch, b + s16); place(R, ch * 0.8, b + s16)
    # shaker leve, um pouco "atrasado" para dar balanco
    for i in range(32):
        sh = highpass(rng.standard_normal(int(0.05 * SR)), 5000) * np.exp(-np.arange(int(0.05 * SR)) / SR * 50) * 0.05
        place(L if i % 2 else R, sh, i * 0.25 + 0.02)
    return np.stack([L, R], axis=1)


CHORDS = [  # (batida, duracao em batidas, notas MIDI)
    (0, 4, [57, 60, 64, 67]),      # Am7: La Do Mi Sol
    (4, 2, [53, 57, 60, 64]),      # Fmaj7: Fa La Do Mi
    (6, 2, [55, 59, 62, 64]),      # G6: Sol Si Re Mi
]
ROOTS = [(0, 4, 45), (4, 2, 41), (6, 2, 43)]   # La1, Fa1, Sol1


def root_at(beat):
    for b, d, m in ROOTS:
        if b <= beat < b + d:
            return m
    return 45


def chord_at(beat):
    for b, d, notes in CHORDS:
        if b <= beat < b + d:
            return notes
    return CHORDS[0][2]


def loop_baixo():
    out = np.zeros(LOOP_N)
    # Baixo de house: no contratempo, com um "pulo" de oitava no fim de cada compasso.
    hits = [(b + 0.5, 0) for b in range(8)] + [(3.75, 12), (7.75, 12)]
    for beat, octave in hits:
        m = root_at(beat) + octave
        dur = 0.22 if octave == 0 else 0.2
        t = t_of(dur * BEAT * 2.2)
        f = midi_hz(m)
        sw = saw(phase_of(np.full(len(t), f)))
        sine = np.sin(phase_of(np.full(len(t), f)))
        # "Tchum" do baixo: uma camada brilhante que some rapido + o corpo grave que fica.
        y = lowpass(sw, 2200) * np.exp(-t * 22) * 0.6 + lowpass(sw, 420) * 0.6 + 0.5 * sine
        env = np.minimum(1, t / 0.004) * np.exp(-t * 5)
        place(out, fade(np.tanh(1.4 * y * env), 0.0, 0.03), beat)
    return stereo(out)


def piano_note(m, seconds, vel=1.0):
    """Piano por sintese aditiva: parciais levemente desafinadas (inarmonia de corda), cada uma
    sumindo no seu tempo, mais o "toque" do martelo."""
    t = t_of(seconds)
    f0 = midi_hz(m)
    B = 0.0004
    x = np.zeros(len(t))
    for k in range(1, 14):
        fk = f0 * k * np.sqrt(1 + B * k * k)
        if fk > SR * 0.45:
            break
        amp = (1.0 / k ** 1.1) * (1.0 if k < 6 else 0.6)
        decay = 1.2 + 0.9 * k
        x += amp * np.sin(2 * np.pi * fk * t + rng.random() * 6.28) * np.exp(-t * decay)
    hammer = highpass(rng.standard_normal(len(t)), 1500) * np.exp(-t * 120) * 0.08
    x = (x + hammer) * np.minimum(1, t / 0.002) * vel
    return fade(x, 0.0, 0.05)


def loop_piano():
    L = np.zeros(LOOP_N)
    R = np.zeros(LOOP_N)
    # Ritmo classico de piano house (sincopado), em semicolcheias de cada compasso.
    rhythm = [0, 3, 6, 10, 12, 14]
    for bar in range(2):
        for s16 in rhythm:
            beat = bar * 4 + s16 / 4
            notes = chord_at(beat)
            vel = 1.0 if s16 in (0, 6, 12) else 0.75
            for j, m in enumerate(notes):
                n = piano_note(m, 0.9, vel)
                pan = -0.25 + 0.5 * j / (len(notes) - 1)        # graves a esquerda, agudos a direita
                place(L, n * (1 - pan), beat)
                place(R, n * (1 + pan), beat)
    return np.stack([room(L, mix=0.22, seed=3), room(R, mix=0.22, seed=4)], axis=1)


def sax_note(m, seconds, bend=True):
    """Sax por sintese: dente de serra filtrado por ressonancias de "corpo" (formantes), sopro,
    vibrato que entra depois e uma pequena subida de afinacao no ataque."""
    t = t_of(seconds)
    f0 = midi_hz(m)
    scoop = (1 - 0.06 * np.exp(-t * 25)) if bend else 1.0
    vib = 1 + 0.008 * np.sin(2 * np.pi * 5.2 * t) * np.clip((t - 0.15) / 0.2, 0, 1)
    f = f0 * scoop * vib
    src = saw(phase_of(f)) + 0.3 * square(phase_of(f), 0.42)
    body = np.zeros(len(t))
    for fc, q, g in ((650, 5, 1.0), (1300, 6, 0.6), (2600, 7, 0.35)):
        b, a = signal.iirpeak(fc / (SR / 2), q)
        body += g * signal.lfilter(b, a, src)
    breath = highpass(rng.standard_normal(len(t)), 2500) * 0.05
    env = np.minimum(1, t / 0.03) * np.where(t > seconds - 0.06, np.clip((seconds - t) / 0.06, 0, 1), 1)
    swell = 0.8 + 0.2 * np.clip(t / 0.3, 0, 1)
    return np.tanh(1.5 * (body + breath) * env * swell)


def loop_sax():
    out = np.zeros(LOOP_N)
    # Frase em La menor (pentatonica), 2 compassos, termina pedindo a volta.
    melody = [(0.0, 76, 0.75), (0.75, 79, 0.25), (1.0, 81, 1.25), (2.5, 79, 0.5), (3.0, 76, 1.0),
              (4.0, 74, 0.5), (4.5, 76, 0.5), (5.0, 72, 1.0), (6.5, 69, 0.5), (7.0, 72, 0.25), (7.25, 74, 0.5)]
    for beat, m, dur in melody:
        n = sax_note(m, dur * BEAT * 0.95, bend=dur >= 0.5)
        place(out, n, beat)
    return np.stack([room(out, mix=0.25, seed=5), room(out, mix=0.25, seed=6)], axis=1)


LOOPS = [
    ("09 Loop House 125 BPM.wav", loop_house),
    ("10 Loop Baixo 125 BPM.wav", loop_baixo),
    ("11 Loop Piano 125 BPM.wav", loop_piano),
    ("12 Loop Sax 125 BPM.wav", loop_sax),
]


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
    for nome, f in LOOPS:
        x = f()
        assert x.shape[0] == LOOP_N, nome
        save(nome, x, peak_db=-4.0)
        print(f"{nome}: {x.shape[0]} amostras = {x.shape[0] / SR:.4f} s = {8 * 60 * SR / x.shape[0]:.2f} BPM em 8 batidas")
