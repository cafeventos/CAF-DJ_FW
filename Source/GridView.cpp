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

    // Forma de onda do trecho (o comeco e o fim da faixa ficam vazios).
    {
        const double from = juce::jmax (0.0, t0), to = juce::jmin (thumbnail.getTotalLength(), t1);

        if (to > from)
        {
            const int x0 = (int) xOf (from), x1 = (int) xOf (to);
            g.setColour (colours.wave.withAlpha (0.55f));
            thumbnail.drawChannels (g, juce::Rectangle<int> (x0, area.getY(), juce::jmax (1, x1 - x0), area.getHeight()), from, to, 1.0f);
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
        g.setColour (colours.beat);
        g.setFont (juce::FontOptions (13.0f));
        g.drawText (tr (Txt::BpmNotDetectedScreen), area, juce::Justification::centred);
    }

    // Agulha no meio
    g.setColour (colours.playhead);
    g.fillRect ((float) area.getCentreX() - 1.5f, r.getY(), 3.0f, r.getHeight());
}
}
