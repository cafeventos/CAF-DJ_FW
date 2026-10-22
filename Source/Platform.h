#pragma once

namespace cafdj::platform
{
    /** Forca o Windows a ativar a janela (o mesmo efeito de sair e voltar para ela).
        Sem isso, ao abrir pelo Explorer o Windows as vezes deixa o foco "no ar",
        e o NVDA nao acompanha o Tab ate o usuario trocar de janela e voltar. */
    void forceForeground (void* nativeWindowHandle);
}
