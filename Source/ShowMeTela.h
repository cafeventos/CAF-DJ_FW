#pragma once

#include <JuceHeader.h>
#include "ShowMe.h"

namespace cafdj
{
    /** O telao do Show Me: o relogio da exibicao, a thread que prepara as fotos com antecedencia
        e a tela cheia que mostra uma foto dissolvendo na outra.

        Nada aqui toca na thread de audio: as fotos sao abertas e reduzidas numa thread propria,
        e a tela so desenha imagens que ja estao prontas na memoria. */
    namespace ShowMe
    {
        /** O relogio da exibicao: que foto esta no ar, quanto da proxima ja apareceu, quanto falta
            para o fim. So conta, nao desenha nada - assim da para conferir nos testes. */
        class Show
        {
        public:
            void begin (const juce::Array<Photo>& photos, double secondsPerPhoto,
                        double transitionSeconds, double now);

            /** Chamado de tempo em tempo com o relogio em segundos; passa de foto quando chega a hora. */
            void update (double now);

            void pause (double now);
            void resume (double now);
            void next (double now);
            void previous (double now);
            /** Volta para a primeira foto (o "repetir desde o comeco"). */
            void restart (double now);

            bool isPaused() const           { return paused; }
            bool isRunning() const          { return total > 0; }
            bool finished() const           { return total > 0 && at >= total - 1 && elapsedIn >= perPhoto; }
            int index() const               { return at; }
            int leaving() const             { return from; }     // a foto que esta saindo (-1 = nenhuma)
            int count() const               { return total; }

            /** Quanto da foto nova ja apareceu, de 0 a 1. Em 1 a foto antiga nao aparece mais. */
            double fade() const;

            /** Zoom lento (0.74-beta1): cada foto se aproxima devagar enquanto esta no ar, do momento
                em que entra ate sair de vez. amount = quanto ela cresce no total (0,10 = 10%; 0 = sem). */
            void setZoom (double amount)    { zoomAmount = juce::jlimit (0.0, 0.5, amount); }
            bool hasZoom() const            { return zoomAmount > 0.0; }

            /** O tamanho da foto agora: 1 = a foto inteira, sem corte; 1,1 = 10% maior. leavingPhoto:
                a que esta saindo na dissolvida (ela continua crescendo enquanto some). */
            double zoomOf (bool leavingPhoto) const;

            /** A mensagem final por cima da ultima foto: 0 = nao aparece, 1 = inteira. Surge 1 s
                depois de a ultima foto entrar, em 1 s. */
            double endMessageAlpha() const;

            /** Quantos segundos faltam para o fim da ultima foto. */
            double remainingSeconds() const;

            /** "Foto 34 de 80, faltam 4 minutos e 10 segundos" - a tecla que diz onde o DJ esta. */
            juce::String positionText() const;

        private:
            void goTo (int newIndex, double now, bool withTransition);

            int total = 0, at = 0, from = -1;
            double perPhoto = 6.0, transition = 1.0;
            double elapsedIn = 0.0;      // segundos dentro da foto atual
            double leavingElapsed = 0.0; // quanto a foto que esta saindo ficou no ar (para o zoom dela)
            double zoomAmount = 0.0;
            double sinceChange = 0.0;    // segundos desde a troca (para a dissolvida)
            double lastNow = 0.0;
            bool paused = false;
        };

        /** Prepara as fotos de antemao: abre o arquivo, corrige a orientacao EXIF e reduz ao
            tamanho do telao, numa thread separada. A tela cheia so pede a imagem pronta. */
        class PhotoLoader : private juce::Thread
        {
        public:
            PhotoLoader();
            ~PhotoLoader() override;

            /** As fotos e o tamanho da tela de saida. Comeca a preparar as primeiras na hora. */
            void start (const juce::Array<Photo>& photos, juce::Rectangle<int> screen);
            void stop();

            /** Diz qual foto esta no ar: a thread prepara essa, a seguinte e a anterior. */
            void wantIndex (int index);

            /** A foto pronta, ja do tamanho do telao; invalida se ainda nao ficou pronta. */
            juce::Image imageFor (int index);
            bool ready (int index);

            /** Abre, gira e reduz uma foto - sem thread nenhuma, para os testes conferirem. */
            static juce::Image prepare (const Photo& photo, juce::Rectangle<int> screen);

            /** Quantas fotos a thread guarda prontas ao mesmo tempo (a atual, as proximas e a anterior). */
            static constexpr int keptAtOnce = 4;

        private:
            void run() override;
            int nextToPrepare() const;

            juce::CriticalSection lock;
            juce::Array<Photo> list;
            juce::Rectangle<int> size;
            std::map<int, juce::Image> done;
            int wanted = 0;
        };

        /** Uma tela do computador (o monitor do DJ, a TV do HDMI...). */
        struct Screen
        {
            juce::String name;
            juce::Rectangle<int> area;
            bool isMain = false;
            /** Quantos pixels de verdade cada ponto do programa tem nesta tela (o zoom do Windows
                vezes o tamanho da interface do CAF-DJ). 1 = um ponto e um pixel. */
            double scale = 1.0;
        };

        /** O que o Windows esta fazendo com os monitores agora. */
        struct Monitors
        {
            int screens = 1;        // telas que o programa pode usar
            int targets = 1;        // monitores ligados de verdade (inclusive os duplicados)
            bool duplicating = false;   // dois monitores mostrando a mesma coisa
        };

        /** Pergunta ao Windows quantos monitores estao ligados e se ele esta duplicando. Fora do
            Windows devolve o que o JUCE sabe, sem duplicacao. */
        Monitors monitorsNow();

        /** Poe o Windows em "Estender" - o mesmo que a tecla Windows mais P faz. Devolve false se
            nao conseguiu (ou se nao e Windows). */
        bool extendDisplays();

        /** As telas que o Windows conhece agora, na ordem em que ele conta. */
        juce::Array<Screen> screens();

        /** Qual tela usar para o telao: a que o DJ escolheu pelo nome; se ela nao estiver mais
            ligada, a primeira que nao for a tela principal (a TV, normalmente); se so tem uma tela,
            ela mesma. Devolve o indice na lista, ou -1 se a lista esta vazia. */
        int chooseScreen (const juce::Array<Screen>& list, const juce::String& wanted);

        /** O nome da tela do jeito que o DJ ouve: "Tela 2, 1920 por 1080" (a principal vem dita). */
        juce::String screenText (const juce::Array<Screen>& list, int index);

        /** Quanto toda a trilha dura, em segundos. Zero se nenhum arquivo abrir. */
        double musicSeconds (const juce::Array<juce::File>& music);

        /** A conta de encaixar as fotos na trilha: a ultima foto cai no fim da musica. */
        struct Fit
        {
            double perPhoto = 5.0;      // segundos por foto para as fotos durarem o tanto da trilha
            double transition = 1.0;    // a transicao cabe em um quarto do tempo da foto
            bool tooFast = false;       // menos de 4 s: a plateia nao acompanha
            int photosForFive = 0;      // quantas fotos caberiam a 5 segundos nesta trilha
            double musicForFive = 0.0;  // quanta trilha as fotos de hoje pediriam a 5 segundos
        };

        /** Faz a conta sem mexer em nada: quem decide e o DJ, com o numero na mao.
            Quatro segundos e o minimo em que uma plateia reconhece quem esta na foto, se procura
            nela e ainda tem tempo de reagir em voz alta - e a reacao e o que vale numa festa. */
        Fit fitToMusic (int photos, double seconds, double currentTransition);

        /** O que fazer com a musica a cada instante da exibicao. */
        enum class MusicStep { nothing, fadeOut, bringBack };

        /** Chegando ao fim das fotos a musica desce para acabar junto com a ultima; se o DJ voltar
            fotos com a seta, ela sobe de novo. fadeOutSeconds em zero = o DJ nao pediu descida. */
        MusicStep musicStep (double remainingSeconds, double fadeOutSeconds, bool alreadyAsked);

        /** A tela cheia no telao: fundo preto, a foto no meio e a dissolvida de uma para a outra. */
        class ShowView : public juce::Component
        {
        public:
            ShowView (Show& showClock, PhotoLoader& photoLoader);
            void paint (juce::Graphics& g) override;

            /** Pixels de verdade por ponto do programa nesta tela (Screen::scale). O telao desenha
                as fotos pixel por pixel da TV: nem o zoom do Windows nem o tamanho da interface
                (Config, Avancado) deixam a foto borrada (beta2). */
            void setPixelScale (double s)   { pixelScale = s > 0.0 ? s : 1.0; }

            /** Tela preta de emergencia: a exibicao continua andando por baixo. */
            void setBlack (bool shouldBeBlack);
            bool isBlack() const            { return black; }

            /** A mensagem final, por cima da ultima foto (vazia = nenhuma). */
            void setEndMessage (const juce::String& text, int style = 0)   { endMessage = text.trim(); cardStyle = style; }

            /** Desenha um quadro do telao: a foto que sai, a que entra (cada uma com o seu zoom) e a
                mensagem final. Separado do paint para os testes e para as imagens de conferencia. */
            static void paintFrame (juce::Graphics& g, juce::Rectangle<int> area, const Show& show,
                                    const juce::Image& leaving, const juce::Image& entering,
                                    const juce::String& message, int style = 0);

            /** So a faixa da mensagem final (alpha de 0 a 1), no estilo escolhido (ShowMe::CardStyle). */
            static void paintMessage (juce::Graphics& g, juce::Rectangle<int> area, const juce::String& message,
                                      float alpha, int style = 0);

        private:
            Show& show;
            PhotoLoader& loader;
            bool black = false;
            double pixelScale = 1.0;
            juce::String endMessage;
            int cardStyle = 0;
        };
    }
}
