#include "AvatarView.h"
#include "Settings.h"
#include "Theme.h"

namespace cafdj
{
namespace
{
    const juce::Colour pele      { 0xff5c3a21 };
    const juce::Colour cabelo    { 0xff141414 };
    const juce::Colour rosa      { 0xffff3fa4 };
    const juce::Colour lente     { 0xff0d0d0d };
    const juce::Colour fone      { 0xffe6e6e6 };
    const juce::Colour console   { 0xff0b0b0b };
}

AvatarView::AvatarView (const AudioMeter& m)
    : meter (m)
{
    setAccessible (false);
    setInterceptsMouseClicks (false, false);
    startTimerHz (30);
}

void AvatarView::timerCallback()
{
    const bool nowEnabled = Settings::avatarEnabled();

    if (nowEnabled != enabled)
    {
        enabled = nowEnabled;
        repaint();
    }

    if (! enabled)
        return;

    const float level = meter.level.load();

    // Media lenta e energia rapida do som.
    average += (level - average) * 0.03f;
    energy  += (juce::jmin (1.0f, level * 4.0f) - energy) * 0.15f;

    // Batida: o som sobe bem acima da media (bumbo, caixa...).
    const double now = juce::Time::getMillisecondCounterHiRes();

    if (level > 0.02f && level > average * 1.35f && now - lastBeatMs > 250.0)
    {
        lastBeatMs = now;
        bounce = 1.0f;
        ++beatCount;
    }

    bounce *= 0.82f;
    phase += 0.06f + energy * 0.10f;

    repaint();
}

void AvatarView::paint (juce::Graphics& g)
{
    if (! enabled)
        return;

    // O desenho e feito numa area de 200 x 160 e ampliado para caber no espaco.
    const float scale = juce::jmin (getWidth() / 200.0f, getHeight() / 160.0f);
    const float offX = (getWidth() - 200.0f * scale) * 0.5f;
    const float offY = (getHeight() - 160.0f * scale) * 0.5f;

    juce::Graphics::ScopedSaveState state (g);
    g.addTransform (juce::AffineTransform::scale (scale).translated (offX, offY));
    drawDj (g);
}

void AvatarView::drawDj (juce::Graphics& g)
{
    const bool dancing = energy > 0.03f;
    const float bobY = dancing ? -bounce * 7.0f : std::sin (phase * 0.5f) * 1.0f;
    const float tilt = dancing ? std::sin (phase) * 0.10f * juce::jmin (1.0f, energy * 2.0f) : 0.0f;
    const bool leftUp = (beatCount % 2) == 0;

    // --- Corpo (camiseta amarela com faixa verde) ---
    g.setColour (pele);
    g.fillRect (92.0f, 80.0f + bobY * 0.4f, 16.0f, 16.0f);   // pescoco

    juce::Rectangle<float> torso (58.0f, 92.0f + bobY * 0.3f, 84.0f, 62.0f);
    g.setColour (Brasil::amarelo);
    g.fillRoundedRectangle (torso, 16.0f);
    g.setColour (Brasil::verde);
    g.fillRect (torso.getX() + 6.0f, torso.getY() + 26.0f, torso.getWidth() - 12.0f, 7.0f);

    // --- Bracos: as maos sobem e descem nos botoes do mixer ---
    auto arm = [&g, bobY] (juce::Point<float> shoulder, juce::Point<float> hand)
    {
        const juce::Point<float> elbow ((shoulder.x + hand.x) * 0.5f + (hand.x < 100.0f ? -10.0f : 10.0f),
                                        (shoulder.y + hand.y) * 0.5f + 6.0f);
        juce::Path p;
        p.startNewSubPath (shoulder.translated (0.0f, bobY * 0.3f));
        p.lineTo (elbow);
        p.lineTo (hand);
        g.setColour (pele);
        g.strokePath (p, juce::PathStrokeType (9.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.fillEllipse (hand.x - 6.5f, hand.y - 6.5f, 13.0f, 13.0f);
    };

    const float lift = 4.0f + bounce * 12.0f;
    arm ({ 64.0f, 102.0f }, { 66.0f, 126.0f - (leftUp ? lift : 2.0f) });
    arm ({ 136.0f, 102.0f }, { 134.0f, 126.0f - (leftUp ? 2.0f : lift) });

    // --- Cabeca (com inclinacao no ritmo) ---
    {
        juce::Graphics::ScopedSaveState s (g);
        g.addTransform (juce::AffineTransform::rotation (tilt, 100.0f, 86.0f).translated (0.0f, bobY));

        // Cabelo black power, com contorno claro para destacar no fundo azul
        g.setColour (cabelo);
        g.fillEllipse (66.0f, 16.0f, 68.0f, 52.0f);
        g.setColour (Brasil::branco.withAlpha (0.45f));
        g.drawEllipse (66.0f, 16.0f, 68.0f, 52.0f, 1.5f);

        // Rosto
        g.setColour (pele);
        g.fillEllipse (74.0f, 30.0f, 52.0f, 58.0f);

        // Fone de ouvido: arco e conchas
        juce::Path band;
        band.addCentredArc (100.0f, 50.0f, 34.0f, 32.0f, 0.0f,
                            -juce::MathConstants<float>::halfPi * 1.05f, juce::MathConstants<float>::halfPi * 1.05f, true);
        g.setColour (fone);
        g.strokePath (band, juce::PathStrokeType (5.0f));
        g.fillRoundedRectangle (63.0f, 50.0f, 12.0f, 22.0f, 5.0f);
        g.fillRoundedRectangle (125.0f, 50.0f, 12.0f, 22.0f, 5.0f);

        // Oculos escuros com armacao rosa
        juce::Rectangle<float> leftLens (79.0f, 50.0f, 19.0f, 13.0f), rightLens (102.0f, 50.0f, 19.0f, 13.0f);
        g.setColour (lente);
        g.fillRoundedRectangle (leftLens, 4.0f);
        g.fillRoundedRectangle (rightLens, 4.0f);
        g.setColour (rosa);
        g.drawRoundedRectangle (leftLens, 4.0f, 3.0f);
        g.drawRoundedRectangle (rightLens, 4.0f, 3.0f);
        g.drawLine (98.0f, 55.0f, 102.0f, 55.0f, 3.0f);
        g.drawLine (79.0f, 54.0f, 75.0f, 52.0f, 3.0f);
        g.drawLine (121.0f, 54.0f, 125.0f, 52.0f, 3.0f);

        // Brilho nas lentes
        g.setColour (Brasil::branco.withAlpha (0.7f));
        g.fillEllipse (82.0f, 52.0f, 4.0f, 3.0f);
        g.fillEllipse (105.0f, 52.0f, 4.0f, 3.0f);

        // Sorriso (abre mais quando a musica esta forte)
        juce::Path smile;
        const float open = 5.0f + energy * 5.0f;
        smile.startNewSubPath (89.0f, 73.0f);
        smile.quadraticTo (100.0f, 73.0f + open, 111.0f, 73.0f);
        g.setColour (Brasil::branco);
        g.strokePath (smile, juce::PathStrokeType (2.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // --- Mixer na frente do DJ ---
    juce::Rectangle<float> desk (14.0f, 124.0f, 172.0f, 34.0f);
    g.setColour (console);
    g.fillRoundedRectangle (desk, 6.0f);
    g.setColour (Brasil::branco.withAlpha (0.35f));
    g.drawRoundedRectangle (desk, 6.0f, 1.5f);

    // Botoes giratorios e faders do mixer de brinquedo, com luzes que pulsam
    for (int i = 0; i < 4; ++i)
    {
        const float x = 30.0f + i * 14.0f;
        g.setColour (Brasil::branco.withAlpha (0.8f));
        g.fillEllipse (x, 130.0f, 7.0f, 7.0f);
        g.setColour (i % 2 == 0 ? Brasil::verde : Brasil::amarelo);
        g.fillEllipse (x + 1.0f, 143.0f, 5.0f, 5.0f * (0.4f + bounce * 0.6f) + 1.0f);
    }

    g.setColour (Brasil::branco.withAlpha (0.8f));
    g.fillRect (112.0f, 141.0f, 50.0f, 3.0f);
    g.setColour (rosa);
    g.fillRect (130.0f + std::sin (phase * 0.5f) * 10.0f * energy, 136.0f, 8.0f, 13.0f);
}
}
