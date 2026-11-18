# Le um .dmp do CAF-DJ (a "foto da memoria" que o vigia tira quando a janela trava) e diz onde o
# programa estava parado, sem precisar do WinDbg nem de Windows.
#
#   python3 -I Ferramentas/ler-dump.py travou-2026-11-17_19-28-01.dmp
#
# O que sai: a lista dos modulos carregados, qual thread parou e dentro de que modulo ela estava, e
# uma varredura da pilha de cada thread procurando enderecos que caiam dentro do CAF-DJ.exe. Com o
# .pdb da mesma versao da para transformar esses enderecos em nomes de funcao:
#
#   llvm-pdbutil pretty --lines CAF-DJ.pdb     (ou qualquer leitor de PDB)
#
# Sem o .pdb ja se sabe o essencial: se a thread parada estava dentro do nosso codigo, dentro do
# desenho da tela, esperando uma trava do sistema, ou dentro do driver de audio ou de video.
import struct
import sys

# Os numeros dos "streams" que interessam, do formato MINIDUMP da Microsoft.
THREAD_LIST = 3
MODULE_LIST = 4
EXCEPTION = 6
SYSTEM_INFO = 7
MISC_INFO = 15

ARQUITETURAS = {0: "x86", 5: "ARM", 9: "x64", 12: "ARM64"}


def u16(b, o): return struct.unpack_from("<H", b, o)[0]
def u32(b, o): return struct.unpack_from("<I", b, o)[0]
def u64(b, o): return struct.unpack_from("<Q", b, o)[0]


def texto(dados, posicao):
    """Uma MINIDUMP_STRING: 4 bytes de tamanho e depois UTF-16."""
    if posicao == 0 or posicao + 4 > len(dados):
        return ""

    n = u32(dados, posicao)
    return dados[posicao + 4: posicao + 4 + n].decode("utf-16-le", "replace")


def streams(dados):
    if dados[:4] != b"MDMP" or len(dados) < 32:
        raise SystemExit("Isto nao e um .dmp do Windows (faltou a marca MDMP, ou o arquivo esta cortado).")

    quantos = u32(dados, 8)
    onde = u32(dados, 12)
    achados = {}

    for i in range(quantos):
        p = onde + i * 12
        achados[u32(dados, p)] = (u32(dados, p + 4), u32(dados, p + 8))   # tamanho, posicao

    return achados


def modulos(dados, st):
    if MODULE_LIST not in st:
        return []

    _, p = st[MODULE_LIST]
    quantos = u32(dados, p)
    saida = []

    for i in range(quantos):
        m = p + 4 + i * 108        # sizeof(MINIDUMP_MODULE)
        base = u64(dados, m)
        tamanho = u32(dados, m + 8)
        nome = texto(dados, u32(dados, m + 20))
        saida.append((base, tamanho, nome))

    # O primeiro da lista e sempre o programa; a ordem de busca e por endereco.
    return saida


def de_quem(enderecao, mods):
    for base, tamanho, nome in mods:
        if base <= enderecao < base + tamanho:
            curto = nome.replace("\\", "/").split("/")[-1]
            return curto, enderecao - base

    return None, 0


def threads(dados, st, arquitetura):
    if THREAD_LIST not in st:
        return []

    _, p = st[THREAD_LIST]
    quantos = u32(dados, p)
    saida = []

    for i in range(quantos):
        t = p + 4 + i * 48         # sizeof(MINIDUMP_THREAD)
        tid = u32(dados, t)
        pilhaInicio = u64(dados, t + 24)
        pilhaTam = u32(dados, t + 32)
        pilhaPos = u32(dados, t + 36)
        ctxTam = u32(dados, t + 40)
        ctxPos = u32(dados, t + 44)
        rip = 0

        # No CONTEXT do x64, o Rip fica no byte 0xF8; no do ARM64, o Pc fica no 0x108.
        if ctxPos and ctxTam:
            if arquitetura == "x64" and ctxPos + 0x100 <= len(dados):
                rip = u64(dados, ctxPos + 0xF8)
            elif arquitetura == "ARM64" and ctxPos + 0x110 <= len(dados):
                rip = u64(dados, ctxPos + 0x108)

        saida.append(dict(tid=tid, rip=rip, pilhaInicio=pilhaInicio,
                          pilhaTam=pilhaTam, pilhaPos=pilhaPos))

    return saida


def pilha_do_nosso_codigo(dados, th, mods, nosso):
    """Varre a pilha procurando enderecos que caiam dentro do CAF-DJ.exe.

    Nao e um desempilhamento de verdade (para isso precisa do .pdb e das tabelas de desenrolar):
    e uma varredura, entao pode trazer endereco a mais. Mesmo assim mostra por onde o programa
    andou, que e o que resolve a duvida."""
    achados, vistos = [], set()
    base, tamanho, _ = nosso
    inicio, fim = th["pilhaPos"], th["pilhaPos"] + th["pilhaTam"]

    for p in range(inicio, min(fim, len(dados)) - 8, 8):
        valor = u64(dados, p)

        if base <= valor < base + tamanho and valor not in vistos:
            vistos.add(valor)
            achados.append(valor - base)

    return achados


def main():
    if len(sys.argv) < 2:
        raise SystemExit("uso: python3 -I Ferramentas/ler-dump.py <arquivo.dmp>")

    dados = open(sys.argv[1], "rb").read()
    st = streams(dados)
    arquitetura = "x64"

    if SYSTEM_INFO in st:
        _, p = st[SYSTEM_INFO]
        arquitetura = ARQUITETURAS.get(u16(dados, p), "?")

    mods = modulos(dados, st)
    nosso = mods[0] if mods else None        # o primeiro e o proprio programa
    mods = sorted(mods)
    print("Arquitetura:", arquitetura, " modulos:", len(mods))

    if nosso:
        print("Programa: %s em 0x%X, %d KB" % (nosso[2].replace("\\", "/").split("/")[-1], nosso[0], nosso[1] // 1024))

    if EXCEPTION in st:
        _, p = st[EXCEPTION]
        print("Thread da excecao:", u32(dados, p), " codigo: 0x%X" % u32(dados, p + 8))
    else:
        print("Sem excecao: foi o vigia que tirou a foto, a janela estava parada (nao foi um erro).")

    ths = threads(dados, st, arquitetura)
    print("\n%d threads. Onde cada uma estava:" % len(ths))

    for th in ths:
        modulo, rva = de_quem(th["rip"], mods)
        marca = "  <<< NOSSO CODIGO" if nosso is not None and nosso[0] <= th["rip"] < nosso[0] + nosso[1] else ""
        print("  thread %-6d em %s+0x%X%s" % (th["tid"], modulo or "?", rva, marca))

    # Quem estava envolvido na pilha da thread da janela (a primeira da lista). Sem o .pdb nao da
    # para nomear funcao, mas da para ver por quais modulos a chamada passou - e isso ja diz se o
    # programa estava desenhando, falando com o leitor de tela ou esperando o sistema.
    if ths and mods:
        th = ths[0]
        quem = {}
        inicio, fim = th["pilhaPos"], min(th["pilhaPos"] + th["pilhaTam"], len(dados))

        for pp in range(inicio, fim - 8, 8):
            modulo, _ = de_quem(u64(dados, pp), mods)

            if modulo:
                quem[modulo] = quem.get(modulo, 0) + 1

        print("\nNa pilha da thread da janela (thread %d), modulos envolvidos:" % th["tid"])

        for modulo, quantos in sorted(quem.items(), key=lambda x: -x[1]):
            print("   %-28s %d enderecos" % (modulo, quantos))

    # A thread que tem mais enderecos do programa na pilha e, quase sempre, a da janela.
    if nosso:
        print("\nEnderecos do programa achados na pilha de cada thread (RVA, para o .pdb):")

        for th in ths:
            achados = pilha_do_nosso_codigo(dados, th, mods, nosso)

            if achados:
                print("  thread %-6d: %s" % (th["tid"], " ".join("0x%X" % a for a in achados[:14])))


if __name__ == "__main__":
    main()
