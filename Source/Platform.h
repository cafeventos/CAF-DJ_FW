#pragma once

#include <string>

namespace cafdj::platform
{
    /** Um leitor de tela esta rodando? (beta3) O Windows tem um aviso para isso, que o NVDA, o JAWS e
        o Narrador ligam; por garantia tambem procura o nvda.exe. Usado para a "tela leve": com leitor
        de tela, as animacoes da tela para o mouse param (quem nao enxerga nao precisa delas, e elas
        pesam na placa de video). Fora do Windows: false. */
    bool screenReaderRunning();

    /** A placa de video principal e a versao do driver ("Intel(R) HD Graphics 5500, driver 20.19.15.4835").
        Vazio se nao der para saber. Para os Eventos do Shift+F2 e a configuracao minima (beta3). */
    std::wstring videoAdapter();

    /** O disco da unidade do caminho (pela letra): 1 = SSD, 0 = HD (com cabeca que se move), -1 = nao
        deu para saber. */
    int diskIsSsd (const wchar_t* path);

    /** Baixa a prioridade da thread que chama (a separacao dos stems, beta4): o som e a janela vem
        antes. No Windows, THREAD_PRIORITY_LOWEST; fora dele, nada. */
    void lowerThisThreadPriority();

    /** Forca o Windows a ativar a janela (o mesmo efeito de sair e voltar para ela).
        Sem isso, ao abrir pelo Explorer o Windows as vezes deixa o foco "no ar",
        e o NVDA nao acompanha o Tab ate o usuario trocar de janela e voltar. */
    void forceForeground (void* nativeWindowHandle);

    /** Um CAF-DJ so por vez (duas copias brigariam pela placa de som e pela controladora).
        Chamar logo ao abrir. Devolve:
        0 = este e o unico (fica com a trava ate fechar);
        1 = ja havia um CAF-DJ aberto, e a janela dele veio para a frente;
        2 = ja havia um, mas sem janela (ainda fechando, ou travado). */
    int claimSingleInstance();

    /** Fecha o loopMIDI (portas MIDI virtuais, usadas por exemplo com o rekordbox).
        Com ele aberto, algumas controladoras (a Numark Mixtrack Pro, por exemplo) abrem,
        mas nenhuma mensagem chega. Guarda onde ele estava, para abrir de novo depois.
        Devolve quantos programas fechou. */
    int stopLoopMidi();

    /** O programa do Voicemeeter (qualquer edicao: Voicemeeter, Banana, Potato) esta aberto? A placa
        "VoiceMeeter Input" so leva o som as caixas com ele aberto (0.78-beta2). Fora do Windows: true. */
    bool voicemeeterRunning();

    /** Abre de novo o que stopLoopMidi fechou (ao sair do CAF-DJ, ou ao desmarcar a opcao). */
    void restartLoopMidi();

    /** Numero do disco fisico onde fica o arquivo (pela letra da unidade), ou -1 se nao der para
        saber. C: e D: podem ser particoes do mesmo HD: a letra nao diz se a gravacao disputa o
        disco com a leitura das musicas (o DJ grava em outra particao do mesmo HD, 26/11). */
    int physicalDiskOf (const wchar_t* path);
}
