#include "WaveformView.h"
#include "Speech.h"
#include "Lang.h"
#include "Theme.h"

namespace cafdj
{
WaveformView::WaveformView (DeckEngine& e, const Colours& c)
    : engine (e), colours (c), thumbnail (512, e.getFormatManager(), cache)
{
    thumbnail.addChangeListener (this);
    setAccessible (false);
    setWantsKeyboardFocus (false);
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

WaveformView::~WaveformView()
{
    thumbnail.removeChangeListener (this);
}

void WaveformView::setFile (const juce::File& file)
{
    thumbnail.setSource (new juce::FileInputSource (file));
    repaint();
}

void WaveformView::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (colours.background);
    g.fillRoundedRectangle (r, 8.0f);

    const double length = thumbnail.getTotalLength();

    if (length <= 0.0)
    {
        g.setColour (colours.wave.withAlpha (0.6f));
        g.setFont (juce::FontOptions (16.0f));
        g.drawText (tr (Txt::WaveformScreen), getLocalBounds(), juce::Justification::centred);
        return;
    }

    auto waveArea = getLocalBounds().reduced (6, 6);

    // A parte ja tocada fica mais apagada, a parte que falta fica forte.
    const double pos = juce::jlimit (0.0, length, engine.getPosition());
    const int playX = waveArea.getX() + (int) (waveArea.getWidth() * (pos / length));

    {
        juce::Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (waveArea.withRight (playX));
        g.setColour (colours.wave.withAlpha (0.45f));
        thumbnail.drawChannels (g, waveArea, 0.0, length, 1.0f);
    }
    {
        juce::Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (waveArea.withLeft (playX));
        g.setColour (colours.wave);
        thumbnail.drawChannels (g, waveArea, 0.0, length, 1.0f);
    }

    // Ponto de cue
    const int cueX = waveArea.getX() + (int) (waveArea.getWidth() * (engine.getCuePoint() / length));
    g.setColour (colours.cue);
    g.fillRect (cueX - 1, waveArea.getY(), 3, waveArea.getHeight());
    juce::Path tri;
    tri.addTriangle ((float) cueX - 7.0f, (float) waveArea.getY(), (float) cueX + 7.0f, (float) waveArea.getY(),
                     (float) cueX, (float) waveArea.getY() + 10.0f);
    g.fillPath (tri);

    // Loop: faixa azul clara entre o inicio e o fim (mais forte quando esta ligado).
    if (engine.getLoop().hasLoop())
    {
        auto& loop = engine.getLoop();
        const int x1 = waveArea.getX() + (int) (waveArea.getWidth() * (loop.loopStart() / length));
        const int x2 = waveArea.getX() + (int) (waveArea.getWidth() * (loop.loopEnd() / length));
        g.setColour (juce::Colour (0xff3d5fa8).withAlpha (loop.isActive() ? 0.45f : 0.18f));
        g.fillRect (x1, waveArea.getY(), juce::jmax (2, x2 - x1), waveArea.getHeight());
    }

    // Hot cues: marcas numeradas na parte de baixo.
    g.setFont (juce::FontOptions (12.0f, juce::Font::bold));

    for (int i = 0; i < HotCues::count; ++i)
    {
        if (! engine.hasHotCue (i))
            continue;

        const int x = waveArea.getX() + (int) (waveArea.getWidth() * (engine.getHotCue (i) / length));
        const juce::Rectangle<int> flag (x - 1, waveArea.getBottom() - 16, 14, 16);
        g.setColour (juce::Colour (0xffff7a00));   // laranja: aparece bem no verde e no amarelo
        g.fillRect (x - 1, waveArea.getY(), 2, waveArea.getHeight());
        g.fillRect (flag);
        g.setColour (juce::Colours::black);
        g.drawText (juce::String (i + 1), flag, juce::Justification::centred);
    }

    // Posicao atual
    g.setColour (colours.playhead);
    g.fillRect (playX - 2, getLocalBounds().getY(), 4, getHeight());
}

void WaveformView::seekTo (float x)
{
    if (! engine.isLoaded() || getWidth() <= 12)
        return;

    const float proportion = juce::jlimit (0.0f, 1.0f, (x - 6.0f) / (float) (getWidth() - 12));
    engine.setPosition (proportion * engine.getLength());
    repaint();
}

void WaveformView::mouseDown (const juce::MouseEvent& e)  { seekTo ((float) e.x); }
void WaveformView::mouseDrag (const juce::MouseEvent& e)  { seekTo ((float) e.x); }
}
