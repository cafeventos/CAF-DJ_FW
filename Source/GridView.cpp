#include "GridView.h"
#include "Speech.h"
#include "Lang.h"

namespace cafdj
{
GridView::GridView (DeckEngine& e, juce::AudioThumbnail& t, const Colours& c)
    : engine (e), thumbnail (t), colours (c)
{
    setAccessible (false);
    setWantsKeyboardFocus (false);
    setInterceptsMouseClicks (false, false);
}

GridView::Position GridView::positionOf (const TrackBeats& b, double seconds)
{
    Position p;

    if (! b.known())
        return p;

    // A batida que esta tocando (a ultima que ja passou, com uma folga minima).
    const double k = std::floor ((seconds - b.anchor) / b.period() + 1.0e-6);
    p.beatIndex = (juce::int64) k;
    const auto inBar = ((p.beatIndex % 4) + 4) % 4;
    p.beatInBar = (int) inBar + 1;
    p.bar = (int) ((p.beatIndex - inBar) / 4) + 1;
    return p;
}

void GridView::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (colours.background);
    g.fillRoundedRectangle (r, 6.0f);

    // Deck vazio: so a faixa escura (beta2). O "Grid" escrito no meio, que fazia sentido dentro do
    // deck, no alto da janela parecia um titulo da tela (Be My Eyes leu "Grid" no topo).
    if (! engine.isLoaded() || thumbnail.getTotalLength() <= 0.0)
        return;

    const auto area = getLocalBounds().reduced (4, 4);
    const double pos = engine.getPosition();
    const double t0 = pos - spanSeconds * 0.5, t1 = pos + spanSeconds * 0.5;
    auto xOf = [&] (double t) { return (float) area.getX() + (float) ((t - t0) / spanSeconds * area.getWidth()); };

    // Forma de onda do trecho: a imagem guardada, deslizada ate a posicao (beta3).
    {
        const double porSegundo = area.getWidth() / spanSeconds;
        const auto lidas = thumbnail.getNumSamplesFinished();
        const double agoraMs = juce::Time::getMillisecondCounterHiRes();
        const bool fora = t0 < ondaDe || t1 > ondaAte;
        const bool tamanho = onda.isNull() || onda.getHeight() != area.getHeight()
                             || std::abs (porSegundo - ondaPorSegundo) > 0.001
                             || thumbnail.getTotalLength() != ondaDuracao;
        // Enquanto a onda ainda e lida (logo depois de carregar), redesenha no maximo 2 vezes por segundo.
        const bool cresceu = lidas != ondaAmostras && agoraMs - ondaFeitaEm > 500.0;

        if (fora || tamanho || cresceu)
            refazOnda (area, pos);

        if (onda.isValid())
        {
            const int x = area.getX() + juce::roundToInt ((ondaDe - t0) * porSegundo);
            juce::Graphics::ScopedSaveState salva (g);
            g.reduceClipRegion (area);
            if (ondaEscala > 1.0)
                g.drawImage (onda, juce::Rectangle<float> ((float) x, (float) area.getY(),
                                                           (float) (onda.getWidth() * ondaEscala), (float) onda.getHeight()));
            else
                g.drawImageAt (onda, x, area.getY());
        }
    }

    const auto beats = engine.getBeats();

    if (beats.known())
    {
        const double period = beats.period();
        const auto first = (juce::int64) std::ceil ((t0 - beats.anchor) / period);
        g.setFont (juce::FontOptions (12.0f, juce::Font::bold));

        for (auto k = first; ; ++k)
        {
            const double t = beats.anchor + (double) k * period;

            if (t > t1)
                break;

            if (t < 0.0)
                continue;

            const float x = xOf (t);
            const bool downbeat = ((k % 4) + 4) % 4 == 0;

            if (downbeat)
            {
                // O 1 do compasso: linha grossa e o numero do compasso em cima.
                g.setColour (colours.downbeat);
                g.fillRect (x - 1.5f, (float) area.getY(), 3.0f, (float) area.getHeight());
                const int bar = (int) (k / 4) + 1;

                if (bar >= 1)       // antes do primeiro compasso marcado, so a linha
                    g.drawText (juce::String (bar), juce::Rectangle<float> (x + 3.0f, (float) area.getY(), 40.0f, 14.0f),
                            juce::Justification::centredLeft);
            }
            else
            {
                g.setColour (colours.beat);
                g.fillRect (x - 0.5f, (float) area.getY() + area.getHeight() * 0.25f, 1.0f, area.getHeight() * 0.75f);
            }
        }
    }
    else
    {
        // 0.75 (Be My Eyes): o texto ficava apagado e passava por baixo da agulha do meio. Agora fica
        // claro e na metade da esquerda.
        g.setColour (juce::Colours::white.withAlpha (0.85f));
        g.setFont (juce::FontOptions (14.0f, juce::Font::bold));
        g.drawText (tr (Txt::BpmNotDetectedScreen), area.withWidth (area.getWidth() / 2 - 16), juce::Justification::centred);
    }

    // Agulha no meio
    g.setColour (colours.playhead);
    g.fillRect ((float) area.getCentreX() - 1.5f, r.getY(), 3.0f, r.getHeight());
}

void GridView::refazOnda (juce::Rectangle<int> area, double centro)
{
    // O triplo do trecho visivel: a musica anda um trecho inteiro antes de precisar desenhar de novo.
    ondaPorSegundo = area.getWidth() / spanSeconds;
    ondaDe = centro - spanSeconds * 1.5;
    ondaAte = centro + spanSeconds * 1.5;
    ondaAmostras = thumbnail.getNumSamplesFinished();
    ondaDuracao = thumbnail.getTotalLength();
    ondaFeitaEm = juce::Time::getMillisecondCounterHiRes();
    ++vezesRefeita;

    // Mais pontos por segundo que a onda guardada (uma media a cada 512 amostras) fazem o JUCE ler o proprio
    // arquivo na hora, pela janela: 1,3 s parada no notebook do DJ a cada faixa carregada (pilha de 13/12,
    // AudioThumbnail::drawChannels lendo o MP3). Desenha no maximo nessa densidade e estica a imagem.
    const double taxa = engine.getFileRate() > 0.0 ? engine.getFileRate() : 44100.0;
    const double limite = taxa / 512.0 * 0.9;
    ondaEscala = ondaPorSegundo > limite ? ondaPorSegundo / limite : 1.0;
    const double densidade = ondaPorSegundo / ondaEscala;

    const int largura = juce::jmax (1, juce::roundToInt (area.getWidth() * 3 / ondaEscala));
    onda = juce::Image (juce::Image::ARGB, largura, juce::jmax (1, area.getHeight()), true);
    juce::Graphics g (onda);

    const double from = juce::jmax (0.0, ondaDe), to = juce::jmin (thumbnail.getTotalLength(), ondaAte);

    if (to > from)
    {
        const int x0 = juce::roundToInt ((from - ondaDe) * densidade);
        const int x1 = juce::roundToInt ((to - ondaDe) * densidade);
        g.setColour (colours.wave.withAlpha (0.55f));
        thumbnail.drawChannels (g, juce::Rectangle<int> (x0, 0, juce::jmax (1, x1 - x0), onda.getHeight()), from, to, 1.0f);
    }
}
}
