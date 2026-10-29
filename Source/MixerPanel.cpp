#include "MixerPanel.h"
#include "Widgets.h"
#include "Settings.h"
#include "Speech.h"
#include "Lang.h"

namespace cafdj
{
namespace { MixerPanel* currentMixer = nullptr; }

MixerPanel::MixerPanel (DeckEngine& engineA, DeckEngine& engineB, const AudioMeter& meter)
    : a (engineA), b (engineB), avatar (meter)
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

    volumeA.setExplicitFocusOrder (1);
    volumeB.setExplicitFocusOrder (2);
    crossfader.setExplicitFocusOrder (3);

    applyPalette (*this, palette);
    applyCrossfader();
    currentMixer = this;
}

void MixerPanel::applyCrossfader()
{
    const double x = crossfader.getValue();
    const double t = (x + 1.0) * 0.5;      // 0 = todo no A, 1 = todo no B
    double ga = 1.0, gb = 1.0;

    switch (Settings::crossfaderCurve())
    {
        case 0:
            // Suave (potencia constante): as faixas se misturam aos poucos, sem buraco no volume.
            ga = std::cos (t * juce::MathConstants<double>::halfPi);
            gb = std::sin (t * juce::MathConstants<double>::halfPi);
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
    clock.setBounds (area.removeFromTop (38).withSizeKeepingCentre (juce::jmin (140, area.getWidth()), 38));
    area.removeFromTop (4);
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
