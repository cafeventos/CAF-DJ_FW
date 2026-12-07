#!/usr/bin/env python3
"""Converte os mapas de controladoras do Mixxx (res/controllers/*.midi.xml) em mapas prontos do CAF-DJ.

Uso:  python3 converte-mapas-mixxx.py <pasta res/controllers do Mixxx> <Source/MixxxMaps.inc>

So o basico entra (decisao do DJ em 07/12, 0.76-beta2): Play, Cue, Sync, fone, Load, trava de tom, volume,
tempo, EQ, filtro, trim, crossfader, Master, fone, Mix do fone, loops, hot cues, pitch bend e Browse. O que no
Mixxx depende de programa (script) so entra quando o nome deixa claro o que e (ex.: "deck[0].playButton.input"
num grupo [Channel1]). Jogs e luzes ficam de fora. Mesas com mapa feito a mao no CAF-DJ sao puladas.

Os mapas do Mixxx sao GPL 2 ou posterior (compativel com a AGPLv3 do CAF-DJ; credito em LICENCA.txt).
"""
import os, re, sys
import xml.etree.ElementTree as ET

# Mesas que ja tem mapa feito a mao (o CAF-DJ usa o dele).
JA_TEM = {"Pioneer-DDJ-FLX4", "Pioneer-DDJ-400", "Pioneer-DDJ-SB3", "Pioneer-DDJ-SB2", "Hercules DJ Console RMX 2",
          "Hercules_DJControl_Inpulse_500", "Numark Mixtrack Pro FX", "Numark Mixtrack Platinum FX",
          "Numark Mixtrack Platinum", "Numark Mixtrack Pro"}

# Nao sao mesas de DJ (teclado MIDI, placa de gravacao, aplicativos de celular).
NAO_MESA = {"Midi-Keyboard", "us428", "Wireless DJ App", "TrakProDJ iPad", "Midi_for_light"}
MIN_CONTROLES = 6      # menos que isso (quase tudo por programa no Mixxx): nao vale a pena

MARCAS = ["pioneer", "numark", "hercules", "denon", "reloop", "roland", "behringer", "akai", "vestax", "stanton",
          "gemini", "korg", "novation", "american audio", "dj-tech", "djtech", "ion", "m-audio", "mixvibes",
          "allen and heath", "dj techtools", "djtechtools", "arturia", "native instruments", "electrix", "icon",
          "intech", "kontrol dj", "midi tech", "miditech", "mvave", "yaeltex", "soundless", "evolution", "faderfox",
          "mixman", "trakprodj", "kane"]

def norm(s):
    return re.sub(r"[^a-z0-9]", "", s.lower())

def deck_of(group):
    m = re.search(r"\[Channel([12])\]", group or "")
    return int(m.group(1)) - 1 if m else None

def opts_of(ctrl):
    o = ctrl.find("options")
    return [c.tag.lower() for c in o] if o is not None else []

# Controle nativo do Mixxx -> (acao, param, amount, continuo)
def nativo(group, key):
    d = deck_of(group)
    g = group or ""
    if g in ("[Master]", "[Mixer]"):
        return {"crossfader": ("crossfader", 0, 0, True), "headMix": ("headMix", 0, 0, True),
                "gain": ("masterVolume", 0, 0, True), "headGain": ("phonesVolume", 0, 0, True)}.get(key), 0
    if g in ("[Playlist]", "[Library]"):
        if key in ("SelectTrackKnob", "MoveVertical", "ScrollVertical"):
            return ("browse", 0, 0, "rel"), 0
        if key in ("SelectNextTrack", "MoveDown"):
            return ("browse", 1, 0, "step"), 0
        if key in ("SelectPrevTrack", "MoveUp"):
            return ("browse", -1, 0, "step"), 0
        if key in ("GoToItem",):
            return ("browseEnter", 0, 0, False), 0
        return None, 0
    if d is None:
        return None, 0
    if g.startswith("[EqualizerRack1_"):
        return {"parameter3": ("eq", 0, 0, True), "parameter2": ("eq", 1, 0, True),
                "parameter1": ("eq", 2, 0, True)}.get(key), d
    if g.startswith("[QuickEffectRack1_"):
        return ({"super1": ("filter", 0, 0, True)}.get(key)), d
    if not re.fullmatch(r"\[Channel[12]\]", g):
        return None, d
    m = re.fullmatch(r"hotcue_(\d+)_(activate|clear)", key)
    if m and 1 <= int(m.group(1)) <= 8:
        return (("hotCue" if m.group(2) == "activate" else "hotCueClear"), int(m.group(1)) - 1, 0, False), d
    m = re.fullmatch(r"beatloop_(\d+(?:\.\d+)?)_(activate|toggle)", key)
    if m:
        return ("autoLoop", 0, float(m.group(1)), False), d
    tabela = {
        "play": ("play", 0, 0, False), "start_stop": ("play", 0, 0, False),
        "cue_default": ("cue", 0, 0, False), "cue_gotoandplay": ("cuePlay", 0, 0, False),
        "sync_enabled": ("sync", 0, 0, False), "beatsync": ("sync", 0, 0, False),
        "pfl": ("pfl", 0, 0, False), "LoadSelectedTrack": ("load", 0, 0, False), "keylock": ("keyLock", 0, 0, False),
        "eject": ("unload", 0, 0, False),
        "volume": ("volume", 0, 0, True), "rate": ("tempo", 0, 0, True), "pregain": ("trim", 0, 0, True),
        "filterHigh": ("eq", 0, 0, True), "filterMid": ("eq", 1, 0, True), "filterLow": ("eq", 2, 0, True),
        "loop_in": ("loopIn", 0, 0, False), "loop_out": ("loopOut", 0, 0, False),
        "reloop_exit": ("reloop", 0, 0, False), "reloop_toggle": ("reloop", 0, 0, False),
        "loop_halve": ("loopHalf", 0, 0, False), "loop_double": ("loopDouble", 0, 0, False),
        "rate_temp_up": ("bendUp", 0, 0, False), "rate_temp_down": ("bendDown", 0, 0, False),
        "fwd": ("seekForward", 0, 0, False), "back": ("seekBack", 0, 0, False),
    }
    return tabela.get(key), d

# Controle por programa: so quando o nome nao deixa duvida.
def por_programa(group, key):
    d = deck_of(group)
    if d is None or "." not in key:
        return None, d
    k = key.lower()
    ult = k.split(".")
    nome = ".".join(ult[:-1]) if ult[-1] in ("input", "inputmsb", "inputlsb") else k
    nome = nome.split(".")[-1]
    if re.search(r"shift|led|light|output|indicator|jog|wheel|scratch|touch|sampler|pad|hotcue|fx|effect|beatjump|key", nome):
        return None, d
    botoes = [(r"^play(button)?$", "play"), (r"^cue(button)?$", "cue"), (r"^sync(button)?$", "sync"),
              (r"^(pfl|headphone|headphones|cueheadphone)(button)?$", "pfl"), (r"^load(button)?$", "load")]
    for padrao, acao in botoes:
        if re.search(padrao, nome):
            return (acao, 0, 0, False), d
    knobs = [(r"^(high|treble|hi)(_eq|eq)?$", ("eq", 0)), (r"^(mid)(_eq|eq)?$", ("eq", 1)),
             (r"^(low|bass)(_eq|eq)?$", ("eq", 2)), (r"^eqknob\[1\]$", ("eq", 2)), (r"^eqknob\[2\]$", ("eq", 1)),
             (r"^eqknob\[3\]$", ("eq", 0)), (r"^(filter|filterknob|super1)$", ("filter", 0)),
             (r"^(pregain|gain|gainknob|trim)$", ("trim", 0)), (r"^(volume|fader|volumefader)$", ("volume", 0))]
    for padrao, (acao, param) in knobs:
        if re.search(padrao, nome):
            return (acao, param, 0, True), d
    return None, d

def converte(path):
    try:
        root = ET.parse(path).getroot()
    except ET.ParseError:
        return None
    info = root.find("info")
    nome = (info.findtext("name") if info is not None else None) or os.path.basename(path)
    nome = re.sub(r"\s+", " ", nome).strip()
    linhas = {}
    for ctrl in root.iter("control"):
        group, key = ctrl.findtext("group"), (ctrl.findtext("key") or "").strip()
        try:
            status = int(ctrl.findtext("status"), 16)
            data1 = int(ctrl.findtext("midino"), 16)
        except (TypeError, ValueError):
            continue
        tipo = status & 0xF0
        if tipo not in (0x90, 0x80, 0xB0):
            continue
        if tipo == 0x80:
            status = 0x90 | (status & 0x0F)
        opts = opts_of(ctrl)
        r, d = nativo(group, key)
        heur = False
        if r is None:
            r, d = por_programa(group, key)
            heur = True
        if r is None or d is None:
            continue
        acao, param, amount, continuo = r
        k = key.lower()
        if continuo == "rel":
            estilo = "relative64" if "spread64" in opts else "relative"
            if tipo != 0xB0:
                continue
        elif continuo == "step":
            estilo, acao = "button", ("browseDown" if param > 0 else "browseUpOne")
            param = 0
        elif continuo:
            if tipo != 0xB0:
                continue
            if "fourteen-bit-lsb" in opts or k.endswith("inputlsb"):
                estilo = "lsb14"
            elif "fourteen-bit-msb" in opts or k.endswith("inputmsb"):
                estilo = "msb14"
            else:
                estilo = "absolute"
            if acao == "tempo":
                param = 1 if "invert" in opts else 0
            elif "invert" in opts and estilo == "absolute":
                estilo = "absoluteInvert"
        else:
            estilo = "button"
        chave = (status, data1)
        if chave in linhas and (not linhas[chave]["heur"] or heur):
            continue
        linhas[chave] = dict(status=status, data1=data1, acao=acao, deck=d, param=param, estilo=estilo,
                             amount=amount, heur=heur, key=key)
    # Pares de 14 bits: o lsb aponta para o msb (amount = distancia).
    msbs = {(v["acao"], v["deck"], v["param"], v["status"]): v["data1"] for v in linhas.values() if v["estilo"] == "msb14"}
    for v in list(linhas.values()):
        if v["estilo"] == "lsb14":
            msb = msbs.get((v["acao"], v["deck"], v["param"], v["status"]))
            if msb is None:
                del linhas[(v["status"], v["data1"])]
            else:
                v["amount"] = float(v["data1"] - msb)
    # Browse por passos: o CAF-DJ usa "browse" relativo; vira botao com param +1/-1 (Act::browse em botao).
    for v in linhas.values():
        if v["acao"] in ("browseDown", "browseUpOne"):
            v["param"] = 1 if v["acao"] == "browseDown" else -1
            v["acao"] = "browse"            # botao: anda uma linha (param +1 ou -1)
    decks = {v["deck"] for v in linhas.values() if v["acao"] in ("play", "volume", "cue")}
    if len(decks) < 2:
        return None
    return nome, sorted(linhas.values(), key=lambda v: (v["status"], v["data1"]))

def token(nome):
    """As palavras do modelo (sem a marca e sem o que esta entre parenteses), separadas por espaco: o CAF-DJ
    reconhece a mesa quando todas aparecem no nome que o Windows da a ela."""
    n = nome.lower()
    for m in sorted(MARCAS, key=len, reverse=True):
        n = re.sub(r"\b" + re.escape(m) + r"\b", " ", n)
    n = re.sub(r"\(.*?\)", " ", n)
    return " ".join(w for w in (norm(x) for x in re.split(r"[\s/]+", n)) if w)

def main():
    pasta, saida = sys.argv[1], sys.argv[2]
    modelos = []
    for arq in sorted(os.listdir(pasta)):
        if not arq.endswith(".midi.xml"):
            continue
        base = arq[:-len(".midi.xml")]
        if base in JA_TEM or base in NAO_MESA:
            continue
        r = converte(os.path.join(pasta, arq))
        if r is None:
            continue
        nome, linhas = r
        if len(linhas) < MIN_CONTROLES:
            continue
        if any(m[0] == nome for m in modelos):
            nome = nome + " (" + base + ")"
        modelos.append((nome, token(nome), linhas, base))
    modelos.sort(key=lambda m: m[0].lower())
    out = ["// GERADO por Ferramentas/converte-mapas-mixxx.py a partir dos mapas do Mixxx (GPL 2 ou posterior).",
           "// Nao editar a mao: rode o script de novo. %d mesas." % len(modelos), ""]
    for i, (nome, tok, linhas, base) in enumerate(modelos):
        out.append("static const MixxxRow mixxxRows%d[] = {   // %s" % (i, base))
        for v in linhas:
            out.append("    { 0x%02X, 0x%02X, Act::%s, %d, %d, Style::%s, %s }," % (
                v["status"], v["data1"], v["acao"], v["deck"], v["param"], v["estilo"], repr(float(v["amount"]))))
        out.append("};")
    out.append("")
    out.append("static const MixxxModel mixxxModels[] = {")
    for i, (nome, tok, linhas, base) in enumerate(modelos):
        out.append('    { "%s", "%s", "%s", mixxxRows%d, %d },' % (nome.replace('"', "'"), tok, norm(nome), i, len(linhas)))
    out.append("};")
    open(saida, "w", encoding="utf-8").write("\n".join(out) + "\n")
    print(len(modelos), "mesas;", sum(len(m[2]) for m in modelos), "controles")

if __name__ == "__main__":
    main()
