#include "Tema.h"
#include "MixerPanel.h"
#include "Widgets.h"
#include "Settings.h"
#include "Speech.h"
#include "Lang.h"
#include "StemsDeck.h"

namespace cafdj
{
namespace { MixerPanel* currentMixer = nullptr; }

MixerPanel::MixerPanel (DeckEngine& engineA, DeckEngine& engineB, const AudioMeter& meter)
    : a (engineA), b (engineB), avatar (meter), nivelA (meter.deck[0]), nivelB (meter.deck[1])
{
    addAndMakeVisible (avatar);
    addAndMakeVisible (clock);

    setTitle (tr (Txt::MixerTitle));
    setFocusContainerType (FocusContainerType::focusContainer);

    titleLabel.setText (tr (Txt::MixerTitle).toUpperCase(), juce::dontSendNotification);
    titleLabel.setFont (juce::FontOptions (26.0f, juce::Font::bold));
    titleLabel.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (titleLabel);

    auto setupVolume = [this] (juce::Slider& s, juce::Label& label, const juce::String& letter, const juce::String& keys)
    {
        label.setText (tr (Txt::VolumeName, letter), juce::dontSendNotification);
        label.setJustificationType (juce::Justification::centred);
        addAndMakeVisible (label);

        s.setSliderStyle (juce::Slider::LinearVertical);
        s.setTextBoxStyle (juce::Slider::TextBoxBelow, true, 70, 26);
        s.setRange (0.0, 100.0, 1.0);
        s.setValue (80.0, juce::dontSendNotification);
        s.textFromValueFunction = [] (double v) { return juce::String (juce::roundToInt (v)) + "%"; };
        s.setTitle (tr (Txt::VolumeName, letter));
        s.setHelpText (tr (Txt::VolumeHint, keys));
        s.updateText();
        addAndMakeVisible (s);
    };

    setupVolume (volumeA, volumeALabel, "A", tr (Txt::VolumeKeysA));
    setupVolume (volumeB, volumeBLabel, "B", tr (Txt::VolumeKeysB));

    volumeA.onValueChange = [this] { a.setVolume ((float) (volumeA.getValue() / 100.0)); };
    volumeB.onValueChange = [this] { b.setVolume ((float) (volumeB.getValue() / 100.0)); };
    a.setVolume (0.8f);
    b.setVolume (0.8f);

    crossfaderLabel.setText (tr (Txt::CrossfaderName), juce::dontSendNotification);
    crossfaderLabel.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (crossfaderLabel);

    crossfader.setSliderStyle (juce::Slider::LinearHorizontal);
    crossfader.setTextBoxStyle (juce::Slider::TextBoxBelow, true, 120, 26);
    crossfader.setRange (-1.0, 1.0, 0.01);   // passo fino, para a transicao do Auto-CAF ficar suave
    crossfader.setValue (0.0, juce::dontSendNotification);
    crossfader.setDoubleClickReturnValue (true, 0.0);
    crossfader.textFromValueFunction = [] (double v)
    {
        if (std::abs (v) < 0.001)
            return tr (Txt::CrossfaderCentre);

        return tr (v < 0 ? Txt::CrossfaderSideA : Txt::CrossfaderSideB, juce::roundToInt (std::abs (v) * 100.0));
    };
    crossfader.setTitle (tr (Txt::CrossfaderName));
    crossfader.setHelpText (tr (Txt::CrossfaderHint));
    crossfader.onValueChange = [this] { applyCrossfader(); };
    crossfader.updateText();
    addAndMakeVisible (crossfader);

    // --- Tela para o mouse (fase 1, beta2) ---
    auto preparaMouse = [this] (juce::Slider& s)
    {
        TelaMouse::soMouse (s);
        s.setAccessible (false);        // o NVDA nao ganha nada novo: o teclado tem os modos
        s.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
        addAndMakeVisible (s);
    };

    for (int d = 0; d < 2; ++d)
    {
        const auto cor = d == 0 ? Palette::deckA().accent : Palette::deckB().accent;

        for (int band = 0; band < 3; ++band)
        {
            auto& k = eqKnob[d][band];
            k.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
            k.setRange (0.0, 1.0, 0.001);
            k.setValue (0.5, juce::dontSendNotification);
            k.setDoubleClickReturnValue (true, 0.5);
            k.setColour (juce::Slider::rotarySliderFillColourId, cor);
            k.onValueChange = [this, d, band, &k] { if (onEq) onEq (d, band, k.getValue()); };
            preparaMouse (k);
        }

        auto& f = filterKnob[d];
        f.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        f.setRange (-1.0, 1.0, 0.001);
        f.setValue (0.0, juce::dontSendNotification);
        f.setDoubleClickReturnValue (true, 0.0);
        f.setColour (juce::Slider::rotarySliderFillColourId, cor);
        f.onValueChange = [this, d, &f] { if (onFilter) onFilter (d, f.getValue()); };
        preparaMouse (f);
    }

    for (auto* s : { &masterFader, &phonesFader })
    {
        s->setSliderStyle (juce::Slider::LinearVertical);
        s->setRange (0.0, 1.0, 0.001);
        s->setValue (1.0, juce::dontSendNotification);
        preparaMouse (*s);
    }

    // --- Fase 3 e 4 da tela (0.75-beta5): Trim, fone de cada deck, Mix do fone e microfone ---
    // Os mesmos caminhos dos knobs e botoes da controladora; fora do Tab; o NVDA nao ganha nada novo.
    for (int d = 0; d < 2; ++d)
    {
        const auto cor = d == 0 ? Palette::deckA().accent : Palette::deckB().accent;
        auto& t = trimKnob[d];
        t.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        t.setRange (0.0, 1.0, 0.001);
        t.setValue (0.5, juce::dontSendNotification);
        t.setDoubleClickReturnValue (true, 0.5);
        t.setColour (juce::Slider::rotarySliderFillColourId, cor);
        t.onValueChange = [this, d, &t] { if (onTrim) onTrim (d, t.getValue()); };
        preparaMouse (t);

        auto& c = cueButtons[d];
        c.setButtonText (juce::String::fromUTF8 ("\xf0\x9f\x8e\xa7 ") + (d == 0 ? "A" : "B"));
        c.setTitle (tr (Txt::MapPfl, d == 0 ? "A" : "B"));
        c.setToggleable (true);
        c.getProperties().set ("letraMiuda", true);
        c.getProperties().set ("bordaCor", (juce::int64) cor.getARGB());
        c.onClick = [this, d] { if (onCue) onCue (d); atualizaTelaMouse(); };
        c.setAccessible (false);        // o teclado tem Ctrl+H e Alt+H; o NVDA nao ganha nada novo
        TelaMouse::soMouse (c);
        addAndMakeVisible (c);
    }

    headMixKnob.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    headMixKnob.setRange (-1.0, 1.0, 0.001);
    headMixKnob.setValue (0.0, juce::dontSendNotification);
    headMixKnob.setDoubleClickReturnValue (true, 0.0);
    headMixKnob.setColour (juce::Slider::rotarySliderFillColourId, Tema::amarelo);
    headMixKnob.onValueChange = [this] { if (onHeadMix) onHeadMix (headMixKnob.getValue()); };
    preparaMouse (headMixKnob);

    micButton.setButtonText (tr (Txt::MouseMicOff));
    micButton.setTitle (tr (Txt::MouseMicTitle));
    micButton.setToggleable (true);
    micButton.getProperties().set ("letraMiuda", true);
    micButton.onClick = [this] { if (onMic) onMic(); atualizaTelaMouse(); };
    micButton.setAccessible (false);    // o teclado tem o modo Microfone (Shift+M)
    TelaMouse::soMouse (micButton);
    addAndMakeVisible (micButton);

    // Volume do microfone: -24 a +12 dB, de 3 em 3 (13 posicoes, como as teclas do modo Microfone).
    micVolKnob.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    micVolKnob.setRange (-24.0, 12.0, 3.0);
    micVolKnob.setValue (0.0, juce::dontSendNotification);
    micVolKnob.setDoubleClickReturnValue (true, 0.0);
    micVolKnob.setColour (juce::Slider::rotarySliderFillColourId, juce::Colour (0xffff5a52));
    micVolKnob.onValueChange = [this] { if (onMicVolume) onMicVolume (juce::roundToInt (micVolKnob.getValue())); };
    preparaMouse (micVolKnob);

    masterFader.onValueChange = [this] { if (onMaster) onMaster (masterFader.getValue()); };
    phonesFader.onValueChange = [this] { if (onPhones) onPhones (phonesFader.getValue()); };

    addAndMakeVisible (nivelA);
    addAndMakeVisible (nivelB);

    // Os volumes A e B tinham uma caixa de numero larga embaixo; na fileira de seis faders ela fica estreita.
    volumeA.setTextBoxStyle (juce::Slider::TextBoxBelow, true, 48, 20);
    volumeB.setTextBoxStyle (juce::Slider::TextBoxBelow, true, 48, 20);

    volumeA.setExplicitFocusOrder (1);
    volumeB.setExplicitFocusOrder (2);
    crossfader.setExplicitFocusOrder (3);

    applyPalette (*this, palette);

    // Os trilhos dos faders bem marcados, mais escuros que o painel (beta2): na fileira de seis,
    // com a cor da paleta, so os botoes apareciam.
    for (auto* s : { &volumeA, &volumeB, &masterFader, &phonesFader, &crossfader })
        s->setColour (juce::Slider::backgroundColourId, Tema::fundoCtrl);

    // Fone ligado: preenchido com a cor do deck; desligado, so a borda nessa cor. Microfone aberto:
    // vermelho (o pior erro num show e o microfone aberto sem querer). Depois da paleta.
    cueButtons[0].setColour (juce::TextButton::buttonOnColourId, Tema::verde);
    cueButtons[0].setColour (juce::TextButton::textColourOnId, Tema::sobreVerde);
    cueButtons[0].setColour (juce::TextButton::textColourOffId, Tema::verde.brighter (0.3f));
    cueButtons[1].setColour (juce::TextButton::buttonOnColourId, Tema::azul);
    cueButtons[1].setColour (juce::TextButton::textColourOnId, Tema::sobreAzul);
    cueButtons[1].setColour (juce::TextButton::textColourOffId, Tema::azul.brighter (0.3f));
    micButton.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xffb3261e));
    micButton.setColour (juce::TextButton::textColourOnId, juce::Colours::white);
    applyCrossfader();
    currentMixer = this;
}

void MixerPanel::applyCrossfader()
{
    const double x = crossfader.getValue();
    const double t = (x + 1.0) * 0.5;      // 0 = todo no A, 1 = todo no B
    double ga = 1.0, gb = 1.0;

    switch (corteForcado ? 2 : Settings::crossfaderCurve())
    {
        case 0:
            // Suave (potencia constante): as faixas se misturam aos poucos, sem buraco no volume.
            ga = std::cos (t * juce::MathConstants<double>::halfPi);
            gb = std::sin (t * juce::MathConstants<double>::halfPi);
            break;

        case 3:
            // Desligado (0.81-beta3, pedido do DJ): o crossfader nao faz nada; mixa-se pelos faders de volume.
            break;

        case 2:
            // Corte (scratch): a faixa entra no volume cheio assim que o crossfader sai da ponta.
            ga = juce::jlimit (0.0, 1.0, (1.0 - t) / 0.04);
            gb = juce::jlimit (0.0, 1.0, t / 0.04);
            break;

        default:
            // Completa: no centro, os dois decks no volume cheio.
            ga = juce::jmin (1.0, 1.0 - x);
            gb = juce::jmin (1.0, 1.0 + x);
            break;
    }

    if (crossfaderDesligado && ! corteForcado)
        ga = gb = 1.0;

    a.setCrossfadeGain ((float) ga);
    b.setCrossfadeGain ((float) gb);

    if (onCrossfaderMoved)
        onCrossfaderMoved (t);
}

MixerPanel* MixerPanel::current()   { return currentMixer; }

void MixerPanel::nudgeVolume (int deck, double delta)
{
    auto& s = volume (deck);
    setSliderQuietly (s, s.getValue() + delta);
    announce (tr (Txt::VolumeValue, deck == 0 ? "A" : "B", volumeText (deck)));
}

void MixerPanel::nudgeCrossfader (double delta)
{
    setSliderQuietly (crossfader, crossfader.getValue() + delta);
    announce (tr (Txt::CrossfaderValue, crossfaderText()));
}

juce::String MixerPanel::setVolumeFromController (int deck, double percent)
{
    auto& s = volume (deck);
    setSliderQuietly (s, percent);
    return tr (Txt::VolumeValue, deck == 0 ? "A" : "B", volumeText (deck));
}

juce::String MixerPanel::setCrossfaderFromController (double value)
{
    setCrossfaderSilently (value);
    return tr (Txt::CrossfaderValue, crossfaderText());
}

void MixerPanel::setCrossfaderSilently (double value)
{
    setSliderQuietly (crossfader, juce::jlimit (-1.0, 1.0, value));
}

void MixerPanel::centreCrossfader()
{
    setSliderQuietly (crossfader, 0.0);
    announce (tr (Txt::CrossfaderCentred));
}

juce::String MixerPanel::volumeText (int deck)
{
    auto& s = volume (deck);
    return s.getTextFromValue (s.getValue());
}

juce::String MixerPanel::crossfaderText()
{
    return crossfader.getTextFromValue (crossfader.getValue());
}

double MixerPanel::knobDoEq (float db)
{
    // O contrario de DeckEffects::setEqKnob: onde o botao fica para este dB.
    if (std::abs (db) < 0.05f)
        return 0.5;

    if (db > 0.0f)
        return juce::jlimit (0.5, 1.0, 0.52 + 0.48 * db / 6.0);

    if (db <= -40.0f)
        return 0.0;

    return juce::jlimit (0.0, 0.5, 0.48 - 0.45 * (-db) / 26.0);
}

void MixerPanel::atualizaTelaMouse()
{
    // A controladora e o teclado tambem mexem no EQ, no filtro, no master e no fone: os botoes
    // acompanham, menos o que esta na mao do mouse agora.
    for (int d = 0; d < 2; ++d)
    {
        auto& fx = (d == 0 ? a : b).getEffects();

        for (int band = 0; band < 3; ++band)
            if (! eqKnob[d][band].isMouseButtonDown())
                eqKnob[d][band].setValue (knobDoEq (fx.getEqDb ((DeckEffects::Band) band)), juce::dontSendNotification);

        if (! filterKnob[d].isMouseButtonDown())
            filterKnob[d].setValue (fx.getFilterSweep(), juce::dontSendNotification);

        // Modo Stems com stems prontos (beta7): os nomes viram Voz e Instrum., e o medio fica apagado.
        const bool stems = Stems::modoStems().load() && (d == 0 ? a : b).stemsProntos();

        if (stems != stemsNoEq[d])
        {
            stemsNoEq[d] = stems;
            eqKnob[d][DeckEffects::mid].setAlpha (stems ? 0.35f : 1.0f);
            repaint (rotulosEq[d]);
        }
    }

    for (int d = 0; d < 2; ++d)
    {
        if (trimAgora && ! trimKnob[d].isMouseButtonDown())
            trimKnob[d].setValue (trimAgora (d), juce::dontSendNotification);

        if (cueAgora && cueButtons[d].getToggleState() != cueAgora (d))
            cueButtons[d].setToggleState (cueAgora (d), juce::dontSendNotification);
    }

    if (headMixAgora && ! headMixKnob.isMouseButtonDown())
        headMixKnob.setValue (headMixAgora(), juce::dontSendNotification);

    if (micEstado)
    {
        const int estado = micEstado();
        const auto texto = tr (estado == 1 ? Txt::MouseMicOn : estado == 2 ? Txt::MouseMicMudo : Txt::MouseMicOff);

        if (micButton.getButtonText() != texto)
            micButton.setButtonText (texto);

        micButton.setToggleState (estado == 1, juce::dontSendNotification);
        micVolKnob.setAlpha (estado == 0 ? 0.45f : 1.0f);
    }

    if (micVolumeAgora && ! micVolKnob.isMouseButtonDown())
        micVolKnob.setValue (micVolumeAgora(), juce::dontSendNotification);

    if (masterAgora && ! masterFader.isMouseButtonDown())
        masterFader.setValue (masterAgora(), juce::dontSendNotification);

    if (phonesAgora && ! phonesFader.isMouseButtonDown())
        phonesFader.setValue (phonesAgora(), juce::dontSendNotification);
}

void MixerPanel::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (3.0f);
    g.setColour (palette.background);
    g.fillRoundedRectangle (r, 10.0f);

    // Os nomes dos botoes giratorios e dos faders, escritos no painel (so desenho: o NVDA ja tem
    // os modos e os nomes dos controles dele).
    g.setFont (juce::FontOptions (12.0f));

    for (int d = 0; d < 2; ++d)
    {
        auto linha = rotulosEq[d];

        if (linha.isEmpty())
            continue;

        g.setColour (d == 0 ? Palette::deckA().accent : Palette::deckB().accent);
        g.setFont (juce::FontOptions (14.0f, juce::Font::bold));
        g.drawText (d == 0 ? "A" : "B", linha.removeFromLeft (16), juce::Justification::centred);

        // Fase 3 (0.75-beta5): o Trim vem primeiro, com o nome na cor do deck.
        const int w = linha.getWidth() / 5;
        g.setColour (d == 0 ? Palette::deckA().accent : Palette::deckB().accent);
        g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
        g.drawText (tr (Txt::MouseTrim), linha.removeFromLeft (w), juce::Justification::centred, true);

        g.setFont (juce::FontOptions (12.0f));
        const bool stems = stemsNoEq[d];
        const juce::String nomes[] = { stems ? tr (Txt::StemsKnobVoz) : DeckEffects::nameOf (DeckEffects::high),
                                       DeckEffects::nameOf (DeckEffects::mid),
                                       stems ? tr (Txt::StemsKnobInstrumental) : DeckEffects::nameOf (DeckEffects::low),
                                       tr (Txt::MouseFilter) };

        for (int i = 0; i < 4; ++i)
        {
            // No modo Stems o medio fica apagado (sem funcao); voz e instrumental em amarelo.
            // Rotulos mais claros (0.75-beta5, Be My AI: contraste).
            const bool medioApagado = stems && i == 1;
            const bool destaque = stems && (i == 0 || i == 2);
            g.setColour (medioApagado ? Tema::gelo.withAlpha (0.3f) : destaque ? Tema::amarelo : Tema::gelo.withAlpha (0.9f));
            g.drawText (nomes[i], linha.removeFromLeft (w), juce::Justification::centred, true);
        }
    }

    if (! rotulosFaders.isEmpty())
    {
        auto linha = rotulosFaders;
        const int w = linha.getWidth() / 6;
        // "Vol. A" e "Vol. B" so no desenho: "Volume A" nao cabia na coluna (Be My Eyes, beta2). O rotulo
        // "Volume A" continua existindo para o NVDA.
        const juce::String nomes[] = { tr (Txt::MouseLevel, "A"), tr (Txt::MouseVolShort, "A"), tr (Txt::Master),
                                       tr (Txt::MousePhones), tr (Txt::MouseVolShort, "B"), tr (Txt::MouseLevel, "B") };

        for (int i = 0; i < 6; ++i)
        {
            // O Master um pouco maior (0.75-beta5, Be My AI): e a saida para o publico.
            const bool master = i == 2;
            g.setColour (Tema::gelo.withAlpha (master ? 1.0f : 0.9f));
            g.setFont (juce::FontOptions (master ? 13.0f : 12.0f, master ? juce::Font::bold : juce::Font::plain));
            g.drawText (nomes[i], linha.removeFromLeft (w), juce::Justification::centred, true);
        }
    }

    // Divisorias suaves: canal A | Master e Fone | canal B (0.75-beta5, Be My AI).
    g.setColour (Tema::linha.withAlpha (0.8f));

    for (auto& div : divisorias)
        if (! div.isEmpty())
            g.fillRect (div);

    // Mix do fone: o nome em cima, Pre e Caixas dos lados do botao.
    if (! rotuloMix.isEmpty())
    {
        auto r = rotuloMix;
        g.setColour (Tema::gelo.withAlpha (0.9f));
        g.setFont (juce::FontOptions (11.0f));
        g.drawText (tr (Txt::MouseHeadMix), r.removeFromTop (13), juce::Justification::centred, false);
        g.setFont (juce::FontOptions (10.0f));
        g.drawText (tr (Txt::MouseHeadMixPre), r.withRight (headMixKnob.getX() - 2), juce::Justification::centredRight, false);
        g.drawText (tr (Txt::MouseHeadMixCaixas), r.withLeft (headMixKnob.getRight() + 2), juce::Justification::centredLeft, false);
    }

    // O microfone num quadrinho proprio, com o nome do volume.
    if (! caixaMic.isEmpty())
    {
        g.setColour (Tema::botao.withAlpha (0.55f));
        g.fillRoundedRectangle (caixaMic.toFloat(), 6.0f);
        g.setColour (Tema::linha);
        g.drawRoundedRectangle (caixaMic.toFloat().reduced (0.5f), 6.0f, 1.0f);
        g.setColour (Tema::gelo.withAlpha (0.9f));
        g.setFont (juce::FontOptions (10.0f));
        g.drawText (tr (Txt::MouseMicVol), caixaMic.withTop (micVolKnob.getY()).withRight (micVolKnob.getX() - 2).reduced (4, 0),
                    juce::Justification::centredRight, false);
    }

    // Risco separando volumes e crossfader.
    g.setColour (Tema::linha);
    g.fillRect (juce::Rectangle<float> (r.getX() + 14.0f, (float) crossfaderLabel.getY() - 5.0f, r.getWidth() - 28.0f, 1.5f));
}

void MixerPanel::resized()
{
    // Tela nova (fase 1 do mouse, beta2): relogio e o DJ no alto, as duas fileiras de botoes
    // giratorios (A e B), os seis faders e o crossfader.
    auto area = getLocalBounds().reduced (10, 8);

    auto topo = area.removeFromTop (52);
    titleLabel.setFont (juce::FontOptions (12.0f, juce::Font::bold));
    auto esquerda = topo.removeFromLeft (70);
    titleLabel.setBounds (esquerda.removeFromTop (18));
    clock.setBounds (esquerda.withSizeKeepingCentre (70, 30));
    topo.removeFromLeft (6);

    // O microfone num quadrinho a direita do DJ (fase 4, 0.75-beta5).
    caixaMic = topo.removeFromRight (82).reduced (0, 1);
    {
        auto c = caixaMic.reduced (5, 4);
        micButton.setBounds (c.removeFromTop (22));
        c.removeFromTop (2);
        micVolKnob.setBounds (c.removeFromRight (24).withSizeKeepingCentre (22, 22));
    }
    topo.removeFromRight (6);
    avatar.setBounds (topo);
    area.removeFromTop (6);

    for (int d = 0; d < 2; ++d)
    {
        auto linha = area.removeFromTop (48);
        rotulosEq[d] = linha.removeFromBottom (15);
        linha.removeFromLeft (16);      // a letra do deck
        const int w = linha.getWidth() / 5;      // Trim, Agudo, Medio, Grave, Filtro (0.75-beta5)

        trimKnob[d].setBounds (linha.removeFromLeft (w).withSizeKeepingCentre (32, 32));

        for (int band = 0; band < 3; ++band)
            eqKnob[d][band].setBounds (linha.removeFromLeft (w).withSizeKeepingCentre (32, 32));

        filterKnob[d].setBounds (linha.withSizeKeepingCentre (32, 32));
        area.removeFromTop (2);
    }

    auto baixo = area.removeFromBottom (50);
    crossfaderLabel.setBounds (baixo.removeFromTop (18));
    crossfader.setBounds (baixo);
    area.removeFromBottom (8);

    // Fone de cada deck embaixo do volume dele, e o Mix do fone no meio (fase 3, 0.75-beta5).
    auto fileiraFone = area.removeFromBottom (36);
    area.removeFromBottom (2);

    // Seis colunas: Nivel A, Vol. A, Master, Fone, Vol. B, Nivel B.
    rotulosFaders = area.removeFromTop (16);
    const int w = area.getWidth() / 6;
    auto coluna = [&area, w] { return area.removeFromLeft (w); };

    nivelA.setBounds (coluna().withSizeKeepingCentre (12, area.getHeight() - 22).withY (area.getY()));
    auto colA = coluna();
    volumeA.setBounds (colA);
    masterFader.setBounds (coluna().withTrimmedBottom (22));
    phonesFader.setBounds (coluna().withTrimmedBottom (22));
    auto colB = coluna();
    volumeB.setBounds (colB);
    nivelB.setBounds (area.withSizeKeepingCentre (12, area.getHeight() - 22).withY (area.getY()));

    {
        const int y = fileiraFone.getY() + 6;
        cueButtons[0].setBounds (juce::Rectangle<int> (colA.getCentreX() - 30, y, 60, 26));
        cueButtons[1].setBounds (juce::Rectangle<int> (colB.getCentreX() - 30, y, 60, 26));
        const int meio = (masterFader.getX() + phonesFader.getRight()) / 2;
        rotuloMix = juce::Rectangle<int> (meio - 60, fileiraFone.getY(), 120, fileiraFone.getHeight());
        headMixKnob.setBounds (juce::Rectangle<int> (meio - 11, fileiraFone.getY() + 13, 22, 22));

        // Divisorias entre as colunas: canal A | Master e Fone | canal B.
        const int topoDiv = rotulosFaders.getY(), baseDiv = fileiraFone.getBottom();
        divisorias[0] = juce::Rectangle<int> (masterFader.getX() - 1, topoDiv, 1, baseDiv - topoDiv);
        divisorias[1] = juce::Rectangle<int> (phonesFader.getRight(), topoDiv, 1, baseDiv - topoDiv);
    }

    // Os rotulos "Volume A" e "Volume B" ficam sem tamanho na tela (o desenho escreve "Vol. A" e
    // "Vol. B" no lugar), mas continuam no painel: o NVDA os encontra como antes.
    volumeALabel.setBounds (rotulosFaders.withX (colA.getX()).withSize (0, 0));
    volumeBLabel.setBounds (rotulosFaders.withX (colB.getX()).withSize (0, 0));
}
}
