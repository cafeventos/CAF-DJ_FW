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

    // A thread que monta o desenho da onda ja nasce em prioridade baixa: quem cria e o
    // AudioThumbnailCache do JUCE, e ele mesmo chama startThread (Priority::low). Nao ha o que
    // ajustar aqui - e nao da para ajustar, porque setPriority e protegido e so vale para a propria
    // thread. Quem estava em prioridade normal, disputando o disco com a musica no ar, era so a
    // analise do BPM (Beats.cpp).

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

WaveformView::Visivel WaveformView::agora() const
{
    Visivel v;
    v.length = thumbnail.getTotalLength();

    if (v.length <= 0.0)
        return v;

    auto waveArea = getLocalBounds().reduced (6, 6);
    const auto x = [&] (double segundos)
    {
        return waveArea.getX() + (int) (waveArea.getWidth() * (juce::jlimit (0.0, v.length, segundos) / v.length));
    };

    v.playX = x (engine.getPosition());
    v.cueX = x (engine.getCuePoint());

    auto& loop = engine.getLoop();

    if (loop.hasLoop())
    {
        v.loopX1 = x (loop.loopStart());
        v.loopX2 = x (loop.loopEnd());
        v.loopOn = loop.isActive();
    }

    for (int i = 0; i < HotCues::count; ++i)
        if (engine.hasHotCue (i))
            v.hotCues |= (juce::uint32) 1 << i;

    for (auto& m : engine.getMemorias())
        v.memorias = v.memorias * 31 + (juce::int64) std::llround ((m.inicio + 1.0) * 1000.0 + (m.loop() ? 7 : 0));

    return v;
}

WaveformView::Desenho WaveformView::refreshPlayhead()
{
    const auto v = agora();

    if (! v.mesmoFundo (desenhado))
    {
        desenhado = v;
        repaint();                  // mudou cue, loop, hot cue ou a faixa: desenha tudo
        return Desenho::tudo;
    }

    if (v.playX == desenhado.playX)
        return Desenho::nada;       // a agulha nem andou um pixel: nada a fazer

    const int antes = desenhado.playX;
    desenhado = v;

    // So as duas tiras: a de onde a agulha estava e a de onde ela esta.
    const int esquerda = juce::jmin (antes, v.playX) - 3;
    const int largura = std::abs (v.playX - antes) + 7;
    repaint (esquerda, 0, largura, getHeight());
    return Desenho::tira;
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

    // O que vai ser desenhado agora; guardado no fim para o refreshPlayhead comparar no proximo
    // quadro e saber se tem algo novo para desenhar.
    const auto v = agora();

    // So o pedaco sujo da tela: quando foi a agulha que andou, isto e uma tira de poucos pixels, e
    // nao a onda inteira. O desenho da onda tambem e recortado no tempo, senao o JUCE percorreria a
    // faixa toda para calcular colunas que ninguem vai ver.
    const auto sujo = g.getClipBounds();

    const auto desenhaOnda = [&] (juce::Rectangle<int> parte, float opacidade)
    {
        parte = parte.getIntersection (sujo).withY (waveArea.getY()).withHeight (waveArea.getHeight());

        if (parte.isEmpty() || waveArea.getWidth() <= 0)
            return;

        const double de  = length * (parte.getX()     - waveArea.getX()) / (double) waveArea.getWidth();
        const double ate = length * (parte.getRight() - waveArea.getX()) / (double) waveArea.getWidth();

        juce::Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (parte);
        g.setColour (colours.wave.withAlpha (opacidade));
        thumbnail.drawChannels (g, parte, de, ate, 1.0f);
    };

    // A parte ja tocada fica mais apagada, a parte que falta fica forte.
    desenhaOnda (waveArea.withRight (v.playX), 0.45f);
    desenhaOnda (waveArea.withLeft (v.playX), 1.0f);

    // Ponto de cue
    g.setColour (colours.cue);
    g.fillRect (v.cueX - 1, waveArea.getY(), 3, waveArea.getHeight());
    juce::Path tri;
    tri.addTriangle ((float) v.cueX - 7.0f, (float) waveArea.getY(), (float) v.cueX + 7.0f, (float) waveArea.getY(),
                     (float) v.cueX, (float) waveArea.getY() + 10.0f);
    g.fillPath (tri);

    // Loop: faixa azul clara entre o inicio e o fim (mais forte quando esta ligado).
    if (v.loopX1 >= 0)
    {
        g.setColour (juce::Colour (0xff3d5fa8).withAlpha (v.loopOn ? 0.45f : 0.18f));
        g.fillRect (v.loopX1, waveArea.getY(), juce::jmax (2, v.loopX2 - v.loopX1), waveArea.getHeight());
    }

    // Hot cues: marcas numeradas na parte de baixo.
    g.setFont (juce::FontOptions (12.0f, juce::Font::bold));

    for (int i = 0; i < HotCues::count; ++i)
    {
        if ((v.hotCues & ((juce::uint32) 1 << i)) == 0)
            continue;

        const int x = waveArea.getX() + (int) (waveArea.getWidth() * (engine.getHotCue (i) / length));
        const juce::Rectangle<int> flag (x - 1, waveArea.getBottom() - 16, 14, 16);
        g.setColour (juce::Colour (0xffff7a00));   // laranja: aparece bem no verde e no amarelo
        g.fillRect (x - 1, waveArea.getY(), 2, waveArea.getHeight());
        g.fillRect (flag);
        g.setColour (juce::Colours::black);
        g.drawText (juce::String (i + 1), flag, juce::Justification::centred);
    }

    // Memory cues (0.81-beta5): triangulos vermelhos em cima, como no rekordbox (memoria de loop: barra ate o fim).
    for (auto& m : engine.getMemorias())
    {
        const int x = waveArea.getX() + (int) (waveArea.getWidth() * (m.inicio / length));
        g.setColour (juce::Colour (0xffe0323c));
        juce::Path tri;
        tri.addTriangle ((float) x - 6.0f, (float) waveArea.getY(), (float) x + 6.0f, (float) waveArea.getY(),
                         (float) x, (float) waveArea.getY() + 9.0f);
        g.fillPath (tri);

        if (m.loop())
        {
            const int x2 = waveArea.getX() + (int) (waveArea.getWidth() * (m.fim / length));
            g.fillRect (x, waveArea.getY(), juce::jmax (2, x2 - x), 3);
        }
    }

    // Posicao atual
    g.setColour (colours.playhead);
    g.fillRect (v.playX - 2, getLocalBounds().getY(), 4, getHeight());
    desenhado = v;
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
