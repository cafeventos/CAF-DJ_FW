#pragma once

#include <JuceHeader.h>
#include "Settings.h"

namespace cafdj::Suporte
{
    /** O diagnostico.txt (Shift+F2 e "Coletar Dados para Suporte", 0.75). */
    inline juce::File arquivoDiagnostico()  { return Settings::dataFolder().getChildFile ("diagnostico.txt"); }

    /** A data no comeco de uma linha do diagnostico ("4 Dec 2026 10:06:12..."), ou Time() se nao tem. */
    inline juce::Time dataDaLinha (const juce::String& linha)
    {
        auto partes = juce::StringArray::fromTokens (linha.substring (0, 24), " ", {});

        if (partes.size() < 3 || ! partes[0].containsOnly ("0123456789") || ! partes[2].containsOnly ("0123456789"))
            return {};

        int mes = -1;

        for (int i = 0; i < 12; ++i)
            if (partes[1] == juce::Time::getMonthName (i, true))   // o mesmo nome que o toString usa
                mes = i;

        const int dia = partes[0].getIntValue(), ano = partes[2].getIntValue();

        if (mes < 0 || dia < 1 || dia > 31 || ano < 2000)
            return {};

        return juce::Time (ano, mes, dia, 0, 0);
    }

    /** Tira os retratos com mais de 'dias' dias. Linhas sem data acompanham a linha de cima. */
    inline juce::String podaPorDias (const juce::String& texto, juce::Time agora, int dias = 7)
    {
        const auto limite = agora - juce::RelativeTime::days (dias);
        juce::StringArray linhas, fica;
        linhas.addLines (texto);
        bool guarda = true;

        for (auto& l : linhas)
        {
            if (const auto quando = dataDaLinha (l); quando != juce::Time())
                guarda = quando >= limite;

            if (guarda && l.isNotEmpty())
                fica.add (l);
        }

        return fica.isEmpty() ? juce::String() : fica.joinIntoString ("\r\n") + "\r\n";
    }

    /** Quem tira o retrato do Shift+F2 antes de o Gerar Logs montar o zip (0.81-beta7): sem isso, o zip so
        levava os retratos de quem apertou Shift+F2 ou marcou "Coletar dados", e as mensagens da controladora
        e os tempos de LOAD da sessao ficavam de fora (log do voluntario da Inpulse 500, 21/12). */
    inline std::function<void()>& retratoAntesDosLogs()
    {
        static std::function<void()> f;
        return f;
    }

    /** Acrescenta uma linha ao diagnostico.txt. Com 'poda', tira o que passou de 7 dias.
        Pode rodar fora da janela (o retrato automatico grava em segundo plano). */
    inline void gravaDiagnostico (const juce::String& linha, bool poda)
    {
        static juce::CriticalSection trava;
        const juce::ScopedLock sl (trava);
        auto f = arquivoDiagnostico();

        if (poda && f.existsAsFile())
            f.replaceWithText (podaPorDias (f.loadFileAsString(), juce::Time::getCurrentTime()) + linha, false, false, nullptr);
        else
            f.appendText (linha, false, false, nullptr);
    }
}
