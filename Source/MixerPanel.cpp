#include "MixerPanel.h"
#include "Speech.h"

namespace cafdj
{
MixerPanel::MixerPanel (DeckEngine& engineA, DeckEngine& engineB, const AudioMeter& meter)
    : a (engineA), b (engineB), avatar (meter)
{
    addAndMakeVisible (avatar);

    setTitle ("Mixer");
    setFocusContainerType (FocusContainerType::focusContainer);

    titleLabel.setText ("MIXER", juce::dontSendNotification);
    titleLabel.setFont (juce::FontOptions (26.0f, juce::Font::bold));
    titleLabel.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (titleLabel);

    auto setupVolume = [this] (juce::Slider& s, juce::Label& label, const juce::String& letter, const juce::String& keys)
    {
        label.setText (T ("Volume ") + letter, juce::dontSendNotification);
        label.setJustificationType (juce::Justification::centred);
        addAndMakeVisible (label);

        s.setSliderStyle (juce::Slider::LinearVertical);
        s.setTextBoxStyle (juce::Slider::TextBoxBelow, true, 70, 26);
        s.setRange (0.0, 100.0, 1.0);
        s.setValue (80.0, juce::dontSendNotification);
        s.textFromValueFunction = [] (double v) { return juce::String (juce::roundToInt (v)) + "%"; };
        s.setTitle (T ("Volume ") + letter);
        s.setHelpText (T ("Setas para cima e para baixo. Atalho: ") + keys);
        s.updateText();
        addAndMakeVisible (s);
    };

    setupVolume (volumeA, volumeALabel, "A", T ("1 e 2"));
    setupVolume (volumeB, volumeBLabel, "B", T ("9 e 0"));

    volumeA.onValueChange = [this] { a.setVolume ((float) (volumeA.getValue() / 100.0)); };
    volumeB.onValueChange = [this] { b.setVolume ((float) (volumeB.getValue() / 100.0)); };
    a.setVolume (0.8f);
    b.setVolume (0.8f);

    crossfaderLabel.setText ("Crossfader", juce::dontSendNotification);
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
            return T ("Centro");

        return (v < 0 ? T ("Lado A ") : T ("Lado B ")) + juce::String (juce::roundToInt (std::abs (v) * 100.0)) + "%";
    };
    crossfader.setTitle ("Crossfader");
    crossfader.setHelpText (T ("Atalho: G para o lado A, H para o lado B, C centraliza"));
    crossfader.onValueChange = [this] { applyCrossfader(); };
    crossfader.updateText();
    addAndMakeVisible (crossfader);

    volumeA.setExplicitFocusOrder (1);
    volumeB.setExplicitFocusOrder (2);
    crossfader.setExplicitFocusOrder (3);

    applyPalette (*this, palette);
    applyCrossfader();
}

void MixerPanel::applyCrossfader()
{
    // Curva de corte rapido, comum em DJ: no centro os dois decks ficam no volume cheio.
    const double x = crossfader.getValue();
    a.setCrossfadeGain ((float) juce::jmin (1.0, 1.0 - x));
    b.setCrossfadeGain ((float) juce::jmin (1.0, 1.0 + x));
}

void MixerPanel::nudgeVolume (int deck, double delta)
{
    auto& s = volume (deck);
    s.setValue (s.getValue() + delta, juce::sendNotificationSync);
    announce (T ("Volume ") + (deck == 0 ? "A " : "B ") + volumeText (deck));
}

void MixerPanel::nudgeCrossfader (double delta)
{
    crossfader.setValue (crossfader.getValue() + delta, juce::sendNotificationSync);
    announce (T ("Crossfader ") + crossfaderText());
}

juce::String MixerPanel::setVolumeFromController (int deck, double percent)
{
    auto& s = volume (deck);
    s.setValue (percent, juce::sendNotificationSync);
    return T ("Volume ") + (deck == 0 ? "A " : "B ") + volumeText (deck);
}

juce::String MixerPanel::setCrossfaderFromController (double value)
{
    setCrossfaderSilently (value);
    return T ("Crossfader ") + crossfaderText();
}

void MixerPanel::setCrossfaderSilently (double value)
{
    crossfader.setValue (juce::jlimit (-1.0, 1.0, value), juce::sendNotificationSync);
}

void MixerPanel::centreCrossfader()
{
    crossfader.setValue (0.0, juce::sendNotificationSync);
    announce (T ("Crossfader no centro"));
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

void MixerPanel::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (6.0f);
    g.setColour (palette.background);
    g.fillRoundedRectangle (r, 14.0f);

    // Faixa branca separando volumes e crossfader.
    g.setColour (Brasil::branco.withAlpha (0.35f));
    g.fillRect (juce::Rectangle<float> (r.getX() + 20.0f, (float) crossfaderLabel.getY() - 10.0f, r.getWidth() - 40.0f, 2.0f));
}

void MixerPanel::resized()
{
    auto area = getLocalBounds().reduced (20);

    titleLabel.setBounds (area.removeFromTop (36));
    avatar.setBounds (area.removeFromTop (juce::jlimit (90, 160, area.getHeight() / 3)));
    area.removeFromTop (6);

    auto bottom = area.removeFromBottom (90);
    crossfaderLabel.setBounds (bottom.removeFromTop (26));
    crossfader.setBounds (bottom);
    area.removeFromBottom (16);

    auto left = area.removeFromLeft (area.getWidth() / 2);
    volumeALabel.setBounds (left.removeFromTop (24));
    volumeA.setBounds (left.reduced (10, 0));

    volumeBLabel.setBounds (area.removeFromTop (24));
    volumeB.setBounds (area.reduced (10, 0));
}
}
