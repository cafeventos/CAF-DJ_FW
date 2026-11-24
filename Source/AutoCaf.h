#pragma once

#include "DeckPanel.h"
#include "MixerPanel.h"

namespace cafdj
{
    /** Calcula, em segundo plano, a duracao de cada faixa da lista (para o Shift+F4). */
    class TrackDurations : private juce::Thread
    {
    public:
        TrackDurations();
        ~TrackDurations() override;

        /** Pede o calculo das faixas que ainda nao tem duracao conhecida. */
        void request (const juce::Array<juce::File>& files);

        /** Duracao em segundos; devolve false se ainda nao foi calculada. */
        bool get (const juce::File& file, double& seconds) const;

    private:
        void run() override;

        juce::AudioFormatManager formats;
        juce::CriticalSection lock;
        std::map<juce::String, double> known;
        juce::Array<juce::File> pending;
    };

    /** Auto-CAF: mixagem automatica de uma lista de faixas.
        Toca uma faixa num deck e ja deixa a proxima carregada no outro.
        Na hora da transicao, a proxima entra JA no volume cheio (sem fade-in) e a que esta
        saindo vai abaixando ate sumir. Com transicao de 0 segundos, cada faixa toca inteira
        e a proxima comeca assim que a anterior acaba. */
    class AutoCaf
    {
    public:
        AutoCaf (DeckPanel& deckA, DeckPanel& deckB, DeckEngine& engineA, DeckEngine& engineB, MixerPanel& mixer);

        // Lista temporaria
        juce::Array<juce::File> playlist;
        bool created = false;              // o usuario apertou "Criar"
        bool shuffle = false;              // ordem aleatoria desta lista

        bool isRunning() const              { return running; }
        int currentTrack() const            { return current; }   // indice na lista (0 = primeira)
        juce::String currentName() const    { return nowPlaying; }

        void start();
        void stop (bool speak = true);

        /** Chamado varias vezes por segundo pela janela principal. */
        void update();

        /** F7: a proxima faixa da lista entra agora, ja com Play. So depois que a primeira faixa
            comecou a tocar. Modo Desfile (Config): corte seco ou fade out de 3 s da que sai. */
        void playNextNow();

        /** Texto do Shift+F4: em que faixa esta e quanto falta para a lista acabar. */
        juce::String describeRemaining();

        /** Grava a lista em M3U (UTF-8, .m3u8): o formato aberto que VirtualDJ, Winamp, VLC e outros leem. */
        static bool savePlaylist (const juce::Array<juce::File>& tracks, const juce::File& destination);
        /** Le uma lista .m3u, .m3u8 ou .pls (so as faixas que existem). */
        static juce::Array<juce::File> readPlaylist (const juce::File& list);
        /** Pasta das listas salvas: playlists, dentro da pasta das musicas (nome fixo em qualquer idioma). */
        static juce::File playlistFolder();

        /** Pede o calculo das duracoes (chamado quando a lista muda). */
        void listChanged()                  { durations.request (playlist); }
        /** Lista limpa: o proximo Play comeca do inicio. */
        void forgetPosition()               { resumeFrom = -1; current = 0; nowPlaying.clear(); }

    private:
        DeckPanel& panel (int d)            { return d == 0 ? a : b; }
        DeckEngine& engine (int d)          { return d == 0 ? ea : eb; }
        static double sideOf (int d)        { return d == 0 ? -1.0 : 1.0; }

        bool prepareNext();
        void beginTransition (double now, double seconds = -1.0);
        void finishFade();
        void announceTrack (int index);
        void shufflePlaylist (const juce::File& avoidFirst);

        DeckPanel& a;
        DeckPanel& b;
        DeckEngine& ea;
        DeckEngine& eb;
        MixerPanel& mixer;
        TrackDurations durations;
        juce::Random random;

        bool running = false;
        bool fading = false;
        int active = 0;                     // deck que esta no ar (0 = A, 1 = B)
        int current = 0;                    // faixa no ar
        int preloaded = -1;                 // faixa ja carregada no outro deck
        int resumeFrom = -1;                // depois do Stop: o Play continua daqui (-1 = do comeco)
        double fadeStartMs = 0.0, fadeSeconds = 8.0;
        juce::String nowPlaying;
    };
}
