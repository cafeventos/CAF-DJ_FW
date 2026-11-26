#pragma once

namespace cafdj::platform
{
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

    /** Abre de novo o que stopLoopMidi fechou (ao sair do CAF-DJ, ou ao desmarcar a opcao). */
    void restartLoopMidi();

    /** Numero do disco fisico onde fica o arquivo (pela letra da unidade), ou -1 se nao der para
        saber. C: e D: podem ser particoes do mesmo HD: a letra nao diz se a gravacao disputa o
        disco com a leitura das musicas (o DJ grava em outra particao do mesmo HD, 26/11). */
    int physicalDiskOf (const wchar_t* path);
}
