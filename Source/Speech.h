#pragma once

#include <JuceHeader.h>

namespace cafdj
{
    /** Converte um texto UTF-8 (com acentos) para juce::String. */
    inline juce::String T (const char* utf8)   { return juce::String::fromUTF8 (utf8); }

    /** Fala um texto pelo leitor de tela.
        No Windows, usa o NVDA diretamente (voz e braille do proprio NVDA) quando
        o arquivo nvdaControllerClient.dll esta ao lado do programa e o NVDA esta aberto.
        Se nao estiver, usa o anuncio padrao do sistema.
        interrupt = true corta a fala anterior (para comandos do DJ, que precisam ser imediatos).
        Nunca espera pelo NVDA: o texto vai para uma fila e uma thread propria conversa com ele. */
    void announce (const juce::String& text, bool interrupt = true);

    /** A ultima fala e quantas houve desde que o programa abriu (para os registros de diagnostico). */
    juce::String lastAnnouncement();
    int announcementCount();

    /** So para os testes automaticos: tudo o que seria falado vai para esta funcao (e nada para o NVDA). */
    void setSpeechListener (std::function<void (const juce::String&)> listener);

    /** Cala a fala atual do NVDA (por exemplo, o eco da tecla W, O ou Espaco, que nao precisa ser falado). */
    void silenceSpeech();

    /** Diz se a ligacao direta com o NVDA esta ativa (resposta guardada: nao conversa com o NVDA
        na hora, para nunca segurar a thread de quem pergunta). */
    bool isNvdaConnected();

    /** Quantos milissegundos o NVDA esta levando para responder a fala de agora (0 se esta em dia).
        Entra no relatorio de lentidao: leitor de tela travado era um congelamento sem explicacao. */
    double speechWaitingMs();

    /** "4 minutos e 10 segundos" */
    juce::String timeForSpeech (double seconds);

    /** Duracao longa: "1 hora e 35 minutos", "42 minutos", "3 minutos e 10 segundos". */
    juce::String durationForSpeech (double seconds);

    /** "4:10" */
    juce::String timeShort (double seconds);
}
