#include "Tema.h"
#include "AvatarView.h"
#include "Settings.h"
#include "Theme.h"
#include "TelaMouse.h"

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

    // DJ Anderson Farias (das fotos): pele clara morena, cabelo bem curto escuro,
    // camisa azul royal com gola branca e listra azul-marinho, fone prata e preto com cabo espiral.
    const juce::Colour pele2      { 0xffd9a07e };
    const juce::Colour pele2Sombra{ 0xffbf8564 };
    const juce::Colour cabelo2    { 0xff2b231e };
    const juce::Colour camisa     { 0xff1f4fc8 };
    const juce::Colour camisaSombra { 0xff173d9c };
    const juce::Colour gola       { 0xfff2f0e8 };
    const juce::Colour marinho    { 0xff15307a };
    const juce::Colour prata      { 0xffc9ced6 };
    const juce::Colour preto      { 0xff151515 };
}

AvatarView::AvatarView (const AudioMeter& m)
    : meter (m)
{
    setAccessible (false);
    setInterceptsMouseClicks (false, false);
    startTimerHz (30);
}

int AvatarView::currentPose() const
{
    if (previewPose >= 0)
        return previewPose;

    // Comemorando: alterna a mao a cada batida (direita, esquerda...).
    return celebrateBeats > 0 ? 1 + (beatCount % 2) : 0;
}

void AvatarView::timerCallback()
{
    const int nowStyle = previewStyle >= 0 ? previewStyle : Settings::avatarStyle();
    const bool nowEnabled = nowStyle != 2;

    if (nowEnabled != enabled || nowStyle != style)
    {
        enabled = nowEnabled;
        style = nowStyle;
        repaint();
    }

    // Tela leve (leitor de tela rodando, beta3): o DJ fica parado onde esta.
    if (! enabled || TelaMouse::telaLeve().load())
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

        if (celebrateBeats > 0)
            --celebrateBeats;

        // Musica animada por um bom tempo (umas 64 batidas fortes): comemora sozinho por 8 batidas.
        calmBeats = energy > 0.35f ? calmBeats + 1 : juce::jmax (0, calmBeats - 1);

        if (calmBeats > 64)
        {
            celebrateBeats = 8;
            calmBeats = 0;
        }
    }

    // Transicao do DJ (a outra faixa assumiu o som): comemora por 16 batidas.
    if (const int t = meter.transitions.load(); t != seenTransitions)
    {
        celebrateBeats = 16;
        seenTransitions = t;
        calmBeats = 0;
    }

    // Sem som, nao comemora.
    if (energy < 0.02f)
        celebrateBeats = 0;

    bounce *= 0.82f;
    phase += 0.06f + energy * 0.10f;

    repaint();
}

void AvatarView::paint (juce::Graphics& g)
{
    if (! enabled && previewStyle < 0)
        return;

    // O desenho e feito numa area de 200 x 160 e ampliado para caber no espaco.
    const float scale = juce::jmin (getWidth() / 200.0f, getHeight() / 160.0f);
    const float offX = (getWidth() - 200.0f * scale) * 0.5f;
    const float offY = (getHeight() - 160.0f * scale) * 0.5f;

    juce::Graphics::ScopedSaveState state (g);
    g.addTransform (juce::AffineTransform::scale (scale).translated (offX, offY));

    if ((previewStyle >= 0 ? previewStyle : style) == 1)
        drawAnderson (g, currentPose());
    else
        drawDj (g);
}

void AvatarView::drawAnderson (juce::Graphics& g, int pose)
{
    const bool dancing = energy > 0.03f;
    const float bobY = dancing ? -bounce * 6.0f : std::sin (phase * 0.5f) * 1.0f;
    // Com o fone levantado, a cabeca inclina para o lado contrario (como nas fotos).
    const float tilt = pose == 1 ? 0.10f : pose == 2 ? -0.10f
                                         : (dancing ? std::sin (phase) * 0.08f * juce::jmin (1.0f, energy * 2.0f) : 0.0f);
    const bool leftUp = (beatCount % 2) == 0;

    // --- Pescoco e camisa azul com gola branca (listra azul-marinho) ---
    g.setColour (pele2Sombra);
    g.fillRect (91.0f, 80.0f + bobY * 0.4f, 18.0f, 16.0f);

    juce::Rectangle<float> torso (56.0f, 92.0f + bobY * 0.3f, 88.0f, 62.0f);
    g.setColour (camisa);
    g.fillRoundedRectangle (torso, 16.0f);
    g.setColour (camisaSombra);
    g.fillRoundedRectangle (torso.withTrimmedTop (34.0f), 12.0f);

    juce::Path collar;
    collar.addCentredArc (100.0f, 92.0f + bobY * 0.3f, 14.0f, 7.0f, 0.0f,
                          juce::MathConstants<float>::halfPi, juce::MathConstants<float>::halfPi * 3.0f, true);
    g.setColour (gola);
    g.strokePath (collar, juce::PathStrokeType (5.0f));
    g.setColour (marinho);
    g.strokePath (collar, juce::PathStrokeType (1.6f));

    // --- Fone na mao, levantado (com o cabo espiral descendo) ---
    auto heldHeadphones = [&g] (juce::Point<float> hand)
    {
        // Cabo espiral ate o mixer
        juce::Path cable;
        const float cableX = hand.x + 17.0f * (hand.x < 100.0f ? 1.0f : -1.0f);
        cable.startNewSubPath (cableX, hand.y + 27.0f);

        for (float y = hand.y + 31.0f; y < 126.0f; y += 4.0f)
            cable.lineTo (cableX + ((int) (y / 4.0f) % 2 == 0 ? -2.5f : 2.5f), y);

        g.setColour (preto);
        g.strokePath (cable, juce::PathStrokeType (1.4f));

        // Arco do fone preso na mao, conchas penduradas dos lados (prata com almofada preta)
        juce::Path band;
        band.addCentredArc (hand.x, hand.y + 4.0f, 17.0f, 15.0f, 0.0f,
                            -juce::MathConstants<float>::halfPi * 1.15f, juce::MathConstants<float>::halfPi * 1.15f, true);
        g.setColour (preto);
        g.strokePath (band, juce::PathStrokeType (6.0f));
        g.setColour (prata);
        g.strokePath (band, juce::PathStrokeType (2.0f));

        for (float side : { -1.0f, 1.0f })
        {
            const juce::Rectangle<float> cup (hand.x + side * 17.0f - 8.0f, hand.y + 6.0f, 16.0f, 21.0f);
            g.setColour (prata);
            g.fillEllipse (cup);
            g.setColour (preto);
            g.fillEllipse (cup.reduced (3.5f));
            g.setColour (prata.withAlpha (0.8f));
            g.fillEllipse (cup.getCentreX() - 2.0f, cup.getCentreY() - 2.0f, 4.0f, 4.0f);
        }
    };

    // --- Bracos: no mixer, ou um levantado segurando o fone ---
    auto arm = [&g, bobY] (juce::Point<float> shoulder, juce::Point<float> hand, bool raised)
    {
        const juce::Point<float> elbow = raised ? juce::Point<float> (shoulder.x + (hand.x < 100.0f ? -14.0f : 14.0f), shoulder.y - 26.0f)
                                                : juce::Point<float> ((shoulder.x + hand.x) * 0.5f + (hand.x < 100.0f ? -10.0f : 10.0f),
                                                                      (shoulder.y + hand.y) * 0.5f + 6.0f);
        juce::Path p;
        p.startNewSubPath (shoulder.translated (0.0f, bobY * 0.3f));
        p.lineTo (elbow);
        p.lineTo (hand);
        g.setColour (pele2);
        g.strokePath (p, juce::PathStrokeType (9.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // Manga curta azul com punho branco (cobre o comeco do braco)
        const auto sleeveEnd = shoulder.translated (0.0f, bobY * 0.3f) + (elbow - shoulder) * 0.32f;
        juce::Path sleeve;
        sleeve.startNewSubPath (shoulder.translated (0.0f, bobY * 0.3f));
        sleeve.lineTo (sleeveEnd);
        g.setColour (gola);
        g.strokePath (sleeve, juce::PathStrokeType (16.0f, juce::PathStrokeType::curved, juce::PathStrokeType::butt));
        g.setColour (camisa);
        g.strokePath (sleeve, juce::PathStrokeType (16.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        juce::Path rim;     // punho branco
        rim.startNewSubPath (sleeveEnd);
        rim.lineTo (sleeveEnd + (elbow - shoulder) * 0.05f);
        g.setColour (gola);
        g.strokePath (rim, juce::PathStrokeType (15.0f, juce::PathStrokeType::curved, juce::PathStrokeType::butt));

        g.setColour (pele2);
        g.fillEllipse (hand.x - 6.5f, hand.y - 6.5f, 13.0f, 13.0f);
    };

    const float lift = 4.0f + bounce * 12.0f;
    const float wave = bounce * 4.0f;

    // pose 1 = mao direita dele (do lado esquerdo de quem olha a tela); pose 2 = mao esquerda.
    if (pose == 1)
    {
        heldHeadphones ({ 40.0f, 22.0f - wave });
        arm ({ 62.0f, 102.0f }, { 40.0f, 24.0f - wave }, true);
        arm ({ 138.0f, 102.0f }, { 134.0f, 126.0f - lift * 0.5f }, false);
    }
    else if (pose == 2)
    {
        heldHeadphones ({ 160.0f, 22.0f - wave });
        arm ({ 138.0f, 102.0f }, { 160.0f, 24.0f - wave }, true);
        arm ({ 62.0f, 102.0f }, { 66.0f, 126.0f - lift * 0.5f }, false);
    }
    else
    {
        arm ({ 62.0f, 102.0f }, { 66.0f, 126.0f - (leftUp ? lift : 2.0f) }, false);
        arm ({ 138.0f, 102.0f }, { 134.0f, 126.0f - (leftUp ? 2.0f : lift) }, false);
    }

    // --- Cabeca (com inclinacao no ritmo) ---
    {
        juce::Graphics::ScopedSaveState s (g);
        g.addTransform (juce::AffineTransform::rotation (tilt, 100.0f, 86.0f).translated (0.0f, bobY));

        // Orelhas
        g.setColour (pele2Sombra);
        g.fillEllipse (69.0f, 50.0f, 10.0f, 16.0f);
        g.fillEllipse (121.0f, 50.0f, 10.0f, 16.0f);

        // Rosto (um pouco mais largo embaixo)
        g.setColour (pele2);
        g.fillEllipse (73.0f, 26.0f, 54.0f, 62.0f);

        // Cabelo bem curto (corte baixinho), com contorno claro para destacar no fundo azul
        juce::Path hair;
        hair.startNewSubPath (74.0f, 50.0f);
        hair.cubicTo (70.0f, 24.0f, 88.0f, 16.0f, 100.0f, 16.0f);
        hair.cubicTo (112.0f, 16.0f, 130.0f, 24.0f, 126.0f, 50.0f);
        hair.cubicTo (122.0f, 40.0f, 118.0f, 34.0f, 112.0f, 33.0f);
        hair.cubicTo (100.0f, 31.0f, 90.0f, 33.0f, 84.0f, 36.0f);
        hair.cubicTo (79.0f, 39.0f, 76.0f, 44.0f, 74.0f, 50.0f);
        hair.closeSubPath();
        g.setColour (cabelo2);
        g.fillPath (hair);
        g.setColour (Tema::gelo.withAlpha (0.35f));
        g.strokePath (hair, juce::PathStrokeType (1.2f));

        // Sobrancelhas grossas e escuras
        g.setColour (cabelo2);
        g.drawLine (83.0f, 47.0f, 95.0f, 46.0f, 3.2f);
        g.drawLine (105.0f, 46.0f, 117.0f, 47.0f, 3.2f);

        // Olhos fechados, curtindo o som
        juce::Path eyes;
        eyes.startNewSubPath (85.0f, 54.0f);
        eyes.quadraticTo (90.0f, 57.0f, 95.0f, 54.0f);
        eyes.startNewSubPath (105.0f, 54.0f);
        eyes.quadraticTo (110.0f, 57.0f, 115.0f, 54.0f);
        g.setColour (cabelo2);
        g.strokePath (eyes, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // Nariz
        juce::Path nose;
        nose.startNewSubPath (100.0f, 56.0f);
        nose.quadraticTo (97.0f, 66.0f, 101.0f, 67.0f);
        g.setColour (pele2Sombra);
        g.strokePath (nose, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // Sorriso de lado (abre um pouco mais com a musica forte)
        juce::Path smile;
        const float open = 2.0f + energy * 4.0f + (pose != 0 ? 2.0f : 0.0f);
        smile.startNewSubPath (91.0f, 74.0f);
        smile.quadraticTo (101.0f, 74.0f + open, 111.0f, 72.0f);
        g.setColour (juce::Colour (0xff8a3d33));
        g.strokePath (smile, juce::PathStrokeType (2.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // Fone na cabeca (so na pose 0): arco preto com prata e conchas prata e preto
        if (pose == 0)
        {
            juce::Path band;
            band.addCentredArc (100.0f, 50.0f, 34.0f, 34.0f, 0.0f,
                                -juce::MathConstants<float>::halfPi * 1.05f, juce::MathConstants<float>::halfPi * 1.05f, true);
            g.setColour (preto);
            g.strokePath (band, juce::PathStrokeType (5.0f));
            g.setColour (prata);
            g.strokePath (band, juce::PathStrokeType (1.8f));

            for (float x : { 61.0f, 125.0f })
            {
                g.setColour (prata);
                g.fillRoundedRectangle (x, 47.0f, 14.0f, 26.0f, 6.0f);
                g.setColour (preto);
                g.fillRoundedRectangle (x + 3.0f, 51.0f, 8.0f, 18.0f, 4.0f);
            }

            // Cabo saindo da concha da direita
            g.setColour (preto);
            g.drawLine (132.0f, 73.0f, 136.0f, 92.0f, 1.4f);
        }
    }

    // --- Mixer na frente do DJ (o mesmo do outro avatar) ---
    juce::Rectangle<float> desk (14.0f, 124.0f, 172.0f, 34.0f);
    g.setColour (Tema::fundoCtrl);
    g.fillRoundedRectangle (desk, Tema::raio);
    g.setColour (Tema::linha);
    g.drawRoundedRectangle (desk, Tema::raio, Tema::borda);

    for (int i = 0; i < 4; ++i)
    {
        const float x = 30.0f + i * 14.0f;
        g.setColour (Tema::nevoa);
        g.fillEllipse (x, 130.0f, 7.0f, 7.0f);
        g.setColour (i % 2 == 0 ? Tema::verde : Tema::azul);
        g.fillEllipse (x + 1.0f, 143.0f, 5.0f, 5.0f * (0.4f + bounce * 0.6f) + 1.0f);
    }

    g.setColour (Tema::linha.brighter (0.3f));
    g.fillRect (112.0f, 141.0f, 50.0f, 3.0f);
    g.setColour (camisa.brighter (0.4f));
    g.fillRect (130.0f + std::sin (phase * 0.5f) * 10.0f * energy, 136.0f, 8.0f, 13.0f);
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
        g.setColour (Tema::gelo.withAlpha (0.45f));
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
        g.setColour (Tema::gelo.withAlpha (0.7f));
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
    g.setColour (Tema::fundoCtrl);
    g.fillRoundedRectangle (desk, Tema::raio);
    g.setColour (Tema::linha);
    g.drawRoundedRectangle (desk, Tema::raio, Tema::borda);

    // Botoes giratorios e faders do mixer de brinquedo, com luzes que pulsam
    for (int i = 0; i < 4; ++i)
    {
        const float x = 30.0f + i * 14.0f;
        g.setColour (Tema::nevoa);
        g.fillEllipse (x, 130.0f, 7.0f, 7.0f);
        g.setColour (i % 2 == 0 ? Tema::verde : Tema::azul);
        g.fillEllipse (x + 1.0f, 143.0f, 5.0f, 5.0f * (0.4f + bounce * 0.6f) + 1.0f);
    }

    g.setColour (Tema::linha.brighter (0.3f));
    g.fillRect (112.0f, 141.0f, 50.0f, 3.0f);
    g.setColour (rosa);
    g.fillRect (130.0f + std::sin (phase * 0.5f) * 10.0f * energy, 136.0f, 8.0f, 13.0f);
}
}
