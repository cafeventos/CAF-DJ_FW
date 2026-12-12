#pragma once

#include <JuceHeader.h>
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>

namespace cafdj
{
    /** Escrita dos registros (loops.txt, lentidao.txt, eventos.txt, config-mudancas.txt, diagnostico.txt)
        fora da janela, numa fila so (a ordem das linhas fica a mesma).

        Por que (0.80-beta3, logs do DJ de 12/12): cada aperto de Loop Out da Mixtrack Pro gravava uma linha
        no loops.txt pela janela, e abrir o arquivo no Windows levou de 1,3 s a 11 s no notebook do DJ
        (logo depois de o computador acordar). A janela ficava parada e o NVDA so falava "Loop desligado"
        depois; o DJ apertava de novo achando que o botao nao tinha funcionado. O Shift+F2 travou 3,3 s
        pelo mesmo motivo (diagnostico.txt). */
    namespace EscritaFundo
    {
        struct Fila
        {
            std::mutex trava;
            std::condition_variable temTrabalho, vazia;
            std::deque<std::function<void()>> trabalhos;
            bool ocupado = false;

            Fila()
            {
                std::thread ([this]
                {
                    for (;;)
                    {
                        std::function<void()> t;
                        {
                            std::unique_lock<std::mutex> l (trava);
                            temTrabalho.wait (l, [this] { return ! trabalhos.empty(); });
                            t = std::move (trabalhos.front());
                            trabalhos.pop_front();
                            ocupado = true;
                        }

                        t();

                        {
                            std::lock_guard<std::mutex> l (trava);
                            ocupado = false;

                            if (trabalhos.empty())
                                vazia.notify_all();
                        }
                    }
                }).detach();
            }
        };

        /** Nunca destruida: a thread vive ate o programa fechar (o fechar espera a fila com esperar()). */
        inline Fila& fila()
        {
            static Fila* f = new Fila();
            return *f;
        }

        /** Poe um trabalho de disco na fila. */
        inline void depois (std::function<void()> trabalho)
        {
            auto& f = fila();
            {
                std::lock_guard<std::mutex> l (f.trava);
                f.trabalhos.push_back (std::move (trabalho));
            }
            f.temTrabalho.notify_one();
        }

        /** Acrescenta texto ao fim do arquivo. Com limite > 0, apaga o arquivo antes se ele passou desse
            tamanho (para nao crescer sem fim, como antes). */
        inline void acrescentar (const juce::File& arquivo, const juce::String& texto, juce::int64 limite = 0)
        {
            depois ([arquivo, texto, limite]
            {
                if (limite > 0 && arquivo.getSize() > limite)
                    arquivo.deleteFile();

                arquivo.appendText (texto, false, false, nullptr);
            });
        }

        /** Espera a fila terminar (antes de ler um desses arquivos, de juntar os logs e ao fechar).
            false = o disco ainda nao terminou depois de 'maxMs'. */
        inline bool esperar (int maxMs = 2000)
        {
            auto& f = fila();
            std::unique_lock<std::mutex> l (f.trava);
            return f.vazia.wait_for (l, std::chrono::milliseconds (maxMs),
                                     [&f] { return f.trabalhos.empty() && ! f.ocupado; });
        }
    }
}
