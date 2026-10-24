#pragma once

namespace cafdj::platform
{
    /** Forca o Windows a ativar a janela (o mesmo efeito de sair e voltar para ela).
        Sem isso, ao abrir pelo Explorer o Windows as vezes deixa o foco "no ar",
        e o NVDA nao acompanha o Tab ate o usuario trocar de janela e voltar. */
    void forceForeground (void* nativeWindowHandle);

    /** Fecha o loopMIDI (portas MIDI virtuais, usadas por exemplo com o rekordbox).
        Com ele aberto, algumas controladoras (a Numark Mixtrack Pro, por exemplo) abrem,
        mas nenhuma mensagem chega. Guarda onde ele estava, para abrir de novo depois.
        Devolve quantos programas fechou. */
    int stopLoopMidi();

    /** Abre de novo o que stopLoopMidi fechou (ao sair do CAF-DJ, ou ao desmarcar a opcao). */
    void restartLoopMidi();
}
