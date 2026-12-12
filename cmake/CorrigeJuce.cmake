# Correcoes no JUCE baixado (0.80-beta3). Roda a cada configuracao; so mexe uma vez (marca "CAF-DJ").
#
# Campo de texto com o NVDA, Backspace (teste do DJ de 12/12): o NVDA dizia "em branco" em vez do
# caractere apagado. No provedor de texto do UI Automation do JUCE 8.0.14, o Move:
#  - devolvia o numero de unidades sempre positivo, mesmo andando para tras (o NVDA confere se e negativo
#    para saber que andou e so entao le o caractere);
#  - nao mudava a faixa de texto (expandia no lugar antigo, o fim do texto: vazio).
# O MoveEndpointByUnit tinha o mesmo sinal errado.

function(cafdj_corrige_juce juce_dir)
    set(arquivo "${juce_dir}/modules/juce_gui_basics/native/accessibility/juce_UIATextProvider_windows.h")

    if(NOT EXISTS "${arquivo}")
        message(FATAL_ERROR "CAF-DJ: nao achei ${arquivo} para corrigir o texto do NVDA")
    endif()

    file(READ "${arquivo}" texto)

    if(texto MATCHES "CAF-DJ")
        return()
    endif()

    set(antes_move "                *pRetVal = numMoved;\n\n                ExpandToEnclosingUnit (unit);")
    set(depois_move "                *pRetVal = count < 0 ? -numMoved : numMoved;   // CAF-DJ: para tras e negativo\n                selectionRange = Range<int> (movedEndpoint, movedEndpoint);   // CAF-DJ: a faixa anda\n                ExpandToEnclosingUnit (unit);")
    set(antes_ponta "                *pRetVal = numMoved;\n\n                setEndpointChecked (endpoint, movedEndpoint);")
    set(depois_ponta "                *pRetVal = count < 0 ? -numMoved : numMoved;   // CAF-DJ: para tras e negativo\n\n                setEndpointChecked (endpoint, movedEndpoint);")

    string(FIND "${texto}" "${antes_move}" achou_move)
    string(FIND "${texto}" "${antes_ponta}" achou_ponta)

    if(achou_move EQUAL -1 OR achou_ponta EQUAL -1)
        message(FATAL_ERROR "CAF-DJ: o JUCE mudou; rever a correcao do texto do NVDA (cmake/CorrigeJuce.cmake)")
    endif()

    string(REPLACE "${antes_move}" "${depois_move}" texto "${texto}")
    string(REPLACE "${antes_ponta}" "${depois_ponta}" texto "${texto}")
    file(WRITE "${arquivo}" "${texto}")
    message(STATUS "CAF-DJ: JUCE corrigido (Backspace com o NVDA)")
endfunction()
