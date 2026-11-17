#pragma once

#include <JuceHeader.h>
#include "Speech.h"
#include "Lang.h"

namespace cafdj
{
    /** Modos da fileira de numeros do teclado (F11 avanca, Shift+F11 volta, Ctrl+F11 diz o modo atual).

        Em todos os modos: Ctrl+numero = Deck A, Alt+numero = Deck B.
        Os numeros sozinhos nao fazem nada (um dedo escapando nao liga efeito nem muda volume).
        O programa sempre abre no modo Efeitos.

        Loop:        1 = 1 batida, 2 = 2 batidas, 3 = Loop In / Loop Out, 4 = 1 compasso, 5 = 2 compassos,
                     6 = 4 compassos, 7 = Reloop, 8 = metade, 9 = dobro, 0 = sai do loop.
        Hot Cue:     1 a 0 = hot cues 1 a 10 (vazio marca, marcado pula). Com Shift junto, apaga.
        Sampler:     Ctrl+1 a 8 = pads (Ctrl+Shift = Shift + pad); Alt+1 a 8 = volume dos grupos (1 e 2 grupo 1,
                     3 e 4 grupo 2...); Alt+9 = saida do sampler (master e fone, ou so fone); Alt+0 = tom original.
        Equalizador: 1 e 2 = agudo menos e mais, 3 e 4 = medio, 5 e 6 = grave, 0 = EQ zerado.
        Efeitos:     1 = Filtro LP, 2 = Filtro HP, 3 = Eco, 4 = Reverb, 5 = Flanger, 6 = Phaser,
                     7 = Loop Out, 0 = desliga os efeitos do deck.
        Volume:      1 e 2 = volume do deck menos e mais (Ctrl+1/2 no A, Alt+1/2 no B);
                     3 e 4 = volume master menos e mais (Ctrl ou Alt);
                     5 e 6 = volume do fone menos e mais (Ctrl ou Alt).
        BPM:         A = aumenta, B = baixa (0,1% por toque), 0 = tempo original, 8 = metade e 9 = dobro do BPM
                     detectado (quando a analise errou), M = metronomo do deck.
        Grid:        1 e 2 = o 1 do compasso uma batida antes e depois, 3 = "batida 1 aqui", 9 = fala o compasso
                     e a batida, 0 = analisa o BPM do deck de novo, M = metronomo (para ajustar ouvindo).
                     O ajuste fino (5 ms) fica nas Ctrl+setas e Alt+setas, em qualquer modo.
        Avanco:      A = avanca 5 segundos, V = volta 5 segundos, 0 = inicio da faixa.
        Sync:        S = sync do deck; D = desliga o sync do deck que esta tocando (o tempo volta ao original
                     devagar, sem tranco).

        Gravacao:    so com Alt: Alt+I = inicia (ou fica esperando o Play, conforme o Config), Alt+P = para e salva,
                     Alt+S = duracao.

        Atalhos diretos (Shift + letra, como no MallMuzik): S Sampler, L Loop, B BPM, V Volume, H Hot Cue,
        Q Equalizador, E Efeitos, A Avanco, R Gravacao, G Grid, K Tom, C Sync, M Microfone.

        Microfone:   Ctrl ou Alt + 1 = reverb, 2 = eco, 3 e 4 = volume menos e mais, 5 e 6 = tom abaixo e acima,
                     9 = desliga os efeitos, 0 = mudo / ligado.

        A logica fica aqui, separada da janela, para os testes automaticos. */
    namespace KeyModes
    {
        enum Mode { loop = 0, hotCue, sampler, eq, effects, volume, bpm, tone, grid, seek, sync, record, mic, count };

        /** Modo em que o programa abre (sempre o mesmo). */
        constexpr int startMode = effects;

        inline juce::String name (int mode)
        {
            switch (mode)
            {
                case loop:    return tr (Txt::ModeLoop);
                case hotCue:  return tr (Txt::ModeHotCue);
                case sampler: return tr (Txt::ModeSampler);
                case eq:      return tr (Txt::ModeEq);
                case effects: return tr (Txt::ModeEffects);
                case volume:  return tr (Txt::ModeVolume);
                case bpm:     return tr (Txt::ModeBpm);
                case tone:    return tr (Txt::ModeKey);
                case grid:    return tr (Txt::ModeGrid);
                case seek:    return tr (Txt::ModeSeek);
                case sync:    return tr (Txt::ModeSync);
                case record:  return tr (Txt::ModeRecord);
                case mic:     return tr (Txt::ModeMic);
                default:      break;
            }

            return {};
        }

        /** O que o F1 fala: so os atalhos do modo (Ctrl = Deck A, Alt = Deck B). */
        inline juce::String help (int mode)
        {
            switch (mode)
            {
                case loop:    return tr (Txt::HelpLoop);
                case hotCue:  return tr (Txt::HelpHotCue);
                case sampler: return tr (Txt::HelpSampler);
                case eq:      return tr (Txt::HelpEq);
                case effects: return tr (Txt::HelpEffects);
                case volume:  return tr (Txt::HelpVolume);
                case bpm:     return tr (Txt::HelpBpm);
                case tone:    return tr (Txt::HelpKey);
                case grid:    return tr (Txt::HelpGrid);
                case seek:    return tr (Txt::HelpSeek);
                case sync:    return tr (Txt::HelpSync);
                case record:  return tr (Txt::HelpRecord);
                case mic:     return tr (Txt::HelpMic);
                default:      break;
            }

            return {};
        }

        /** Proximo modo (direction = 1) ou anterior (-1), dando a volta. */
        inline int step (int mode, int direction)
        {
            const int m = juce::isPositiveAndBelow (mode, (int) count) ? mode : startMode;
            return (m + direction + (int) count) % (int) count;
        }

        /** Shift + letra leva direto a um modo (como no MallMuzik). -1 = a letra nao e de modo. */
        inline int directMode (int key)
        {
            switch (juce::CharacterFunctions::toUpperCase ((juce::juce_wchar) key))
            {
                case 'S': return sampler;
                case 'L': return loop;
                case 'B': return bpm;
                case 'V': return volume;
                case 'H': return hotCue;
                case 'Q': return eq;
                case 'E': return effects;
                case 'A': return seek;
                case 'R': return record;
                case 'G': return grid;
                case 'K': return tone;      // Tom
                case 'C': return sync;
                case 'M': return mic;       // Microfone
                default:  return -1;
            }
        }

        struct Command
        {
            enum Kind
            {
                none,           // nao e do modo: segue para os outros atalhos
                swallow,        // tecla do modo sem funcao: nao faz nada (e nao vai para o Windows)
                beatLoop, loopInOut, reloop, loopHalf, loopDouble, exitLoop,
                hotCue, hotCueErase,
                eqNudge, eqReset,
                effect, effectsOff,
                samplerPitchReset, samplerOutput, samplerGroupVolume,
                volumeNudge, masterNudge, phonesNudge,
                tempoNudge, tempoReset, bpmScale, metronome,
                seekBy, toStart,
                syncDeck, syncOff,      // syncOff: o deck e o que esta tocando (decidido na janela)
                recordStart, recordStop, recordTime,
                downbeatShift, downbeatHere, gridPosition, reanalyse,
                keyShift, keyLock, keyReset, keySpeak,    // Modo Tom (keyReset: o deck e o que esta tocando)
                micReverb, micEcho, micVolume, micPitch, micEffectsOff, micMute,    // Modo Microfone
                brake, filterFade                                                   // Modo Efeitos, 8 e 9
            };

            Kind kind = none;
            int deck = 0;           // 0 = A, 1 = B
            int param = 0;          // hot cue (0 a 9), banda do EQ, efeito
            double amount = 0.0;    // batidas do loop, direcao do EQ e do volume

            bool operator== (const Command& o) const
            {
                return kind == o.kind && deck == o.deck && param == o.param && juce::approximatelyEqual (amount, o.amount);
            }
        };

        /** O que fazer com Ctrl/Alt (+ Shift) + tecla no modo dado. key = '0' a '9' ou a letra (maiuscula ou nao). */
        inline Command resolveKey (int mode, int key, bool ctrl, bool alt, bool shift)
        {
            Command c;

            // So Ctrl ou so Alt. Ctrl+Alt e o AltGr do teclado ABNT2 (¹, ², £...): fica com o Windows.
            if (ctrl == alt)
                return c;

            c.deck = ctrl ? 0 : 1;
            const auto upper = (int) juce::CharacterFunctions::toUpperCase ((juce::juce_wchar) key);
            const bool isDigit = key >= '0' && key <= '9';
            const int digit = isDigit ? key - '0' : -1;

            auto make = [&c] (Command::Kind k, int param = 0, double amount = 0.0)
            {
                c.kind = k;
                c.param = param;
                c.amount = amount;
                return c;
            };

            // Modo Microfone: Ctrl ou Alt (o microfone nao e de um deck). 1 desliga os efeitos, 2 reverb,
            // 3 eco, 4 e 5 volume, 6 e 7 tom, 0 mudo (pedido do voluntario da RMX: o "desliga tudo"
            // primeiro). Letras seguem para os atalhos de sempre.
            if (mode == mic)
            {
                if (! isDigit)
                    return c;

                if (shift)
                    return make (Command::swallow);

                switch (digit)
                {
                    case 1:  return make (Command::micEffectsOff);
                    case 2:  return make (Command::micReverb);
                    case 3:  return make (Command::micEcho);
                    case 4:  return make (Command::micVolume, 0, -1.0);
                    case 5:  return make (Command::micVolume, 0, 1.0);
                    case 6:  return make (Command::micPitch, 0, -1.0);
                    case 7:  return make (Command::micPitch, 0, 1.0);
                    case 0:  return make (Command::micMute);
                    default: return make (Command::swallow);
                }
            }

            // Modos de letras: BPM, Avanco e Sync. Numeros sem funcao nesses modos nao fazem nada;
            // letras sem funcao seguem para os atalhos de sempre (Ctrl+L carrega, Ctrl+E backspin...).
            if (mode == bpm || mode == tone || mode == grid || mode == seek || mode == sync || mode == record)
            {
                if (shift)
                    return isDigit ? make (Command::swallow) : c;

                if (mode == bpm)
                {
                    if (upper == 'A')  return make (Command::tempoNudge, 0, 1.0);
                    if (upper == 'B')  return make (Command::tempoNudge, 0, -1.0);
                    if (digit == 0)    return make (Command::tempoReset);
                    if (digit == 8)    return make (Command::bpmScale, 0, 0.5);
                    if (digit == 9)    return make (Command::bpmScale, 0, 2.0);
                    if (upper == 'M')  return make (Command::metronome);
                }
                else if (mode == tone)
                {
                    // Modo Tom: 1 e 2 = meio tom abaixo e acima; 3 = trava de tom; 9 = fala o tom.
                    // Ctrl+K: tom original no deck que esta tocando (como o Ctrl+D do Sync); o Alt+K nao faz nada.
                    if (digit == 1)    return make (Command::keyShift, 0, -1.0);
                    if (digit == 2)    return make (Command::keyShift, 0, 1.0);
                    if (digit == 3)    return make (Command::keyLock);
                    if (digit == 9)    return make (Command::keySpeak);
                    if (upper == 'K')  return make (ctrl ? Command::keyReset : Command::swallow);
                }
                else if (mode == grid)
                {
                    if (digit == 1)    return make (Command::downbeatShift, 0, -1.0);
                    if (digit == 2)    return make (Command::downbeatShift, 0, 1.0);
                    if (digit == 3)    return make (Command::downbeatHere);
                    if (digit == 9)    return make (Command::gridPosition);
                    if (digit == 0)    return make (Command::reanalyse);
                    if (upper == 'M')  return make (Command::metronome);
                }
                else if (mode == seek)
                {
                    if (upper == 'A')  return make (Command::seekBy, 0, 1.0);
                    if (upper == 'V')  return make (Command::seekBy, 0, -1.0);
                    if (digit == 0)    return make (Command::toStart);
                }
                else if (mode == sync)
                {
                    if (upper == 'S')  return make (Command::syncDeck);
                    if (upper == 'D')  return make (Command::syncOff);
                }
                else if (alt)
                {
                    // Gravacao: nao depende do deck, entao fica so no Alt (o Ctrl+I continua sendo o backspin do B).
                    if (upper == 'I')  return make (Command::recordStart);
                    if (upper == 'P')  return make (Command::recordStop);
                    if (upper == 'S')  return make (Command::recordTime);
                }

                return isDigit ? make (Command::swallow) : c;
            }

            // Os outros modos usam so os numeros.
            if (! isDigit)
                return c;

            // Modos de letras: BPM, Avanco e Sync. Numeros sem funcao nesses modos nao fazem nada;
            // letras sem funcao seguem para os atalhos de sempre (Ctrl+L carrega, Ctrl+E backspin...).
            if (mode == bpm || mode == tone || mode == grid || mode == seek || mode == sync || mode == record)
            {
                if (shift)
                    return isDigit ? make (Command::swallow) : c;

                if (mode == bpm)
                {
                    if (upper == 'A')  return make (Command::tempoNudge, 0, 1.0);
                    if (upper == 'B')  return make (Command::tempoNudge, 0, -1.0);
                    if (digit == 0)    return make (Command::tempoReset);
                    if (digit == 8)    return make (Command::bpmScale, 0, 0.5);
                    if (digit == 9)    return make (Command::bpmScale, 0, 2.0);
                    if (upper == 'M')  return make (Command::metronome);
                }
                else if (mode == tone)
                {
                    // Modo Tom: 1 e 2 = meio tom abaixo e acima; 3 = trava de tom; 9 = fala o tom; 0 ou K = tom original.
                    if (digit == 1)    return make (Command::keyShift, 0, -1.0);
                    if (digit == 2)    return make (Command::keyShift, 0, 1.0);
                    if (digit == 3)    return make (Command::keyLock);
                    if (digit == 9)    return make (Command::keySpeak);
                    if (digit == 0 || upper == 'K')  return make (Command::keyReset);
                }
                else if (mode == grid)
                {
                    if (digit == 1)    return make (Command::downbeatShift, 0, -1.0);
                    if (digit == 2)    return make (Command::downbeatShift, 0, 1.0);
                    if (digit == 3)    return make (Command::downbeatHere);
                    if (digit == 9)    return make (Command::gridPosition);
                    if (digit == 0)    return make (Command::reanalyse);
                    if (upper == 'M')  return make (Command::metronome);
                }
                else if (mode == seek)
                {
                    if (upper == 'A')  return make (Command::seekBy, 0, 1.0);
                    if (upper == 'V')  return make (Command::seekBy, 0, -1.0);
                    if (digit == 0)    return make (Command::toStart);
                }
                else if (mode == sync)
                {
                    if (upper == 'S')  return make (Command::syncDeck);
                    if (upper == 'D')  return make (Command::syncOff);
                }
                else if (alt)
                {
                    // Gravacao: nao depende do deck, entao fica so no Alt (o Ctrl+I continua sendo o backspin do B).
                    if (upper == 'I')  return make (Command::recordStart);
                    if (upper == 'P')  return make (Command::recordStop);
                    if (upper == 'S')  return make (Command::recordTime);
                }

                return isDigit ? make (Command::swallow) : c;
            }

            // Os outros modos usam so os numeros.
            if (! isDigit)
                return c;

            switch (mode)
            {
                case loop:
                    if (shift)
                        return make (Command::swallow);

                    switch (digit)
                    {
                        case 1: return make (Command::beatLoop, 0, 1.0);
                        case 2: return make (Command::beatLoop, 0, 2.0);
                        case 3: return make (Command::loopInOut);
                        case 4: return make (Command::beatLoop, 0, 4.0);
                        case 5: return make (Command::beatLoop, 0, 8.0);
                        case 6: return make (Command::beatLoop, 0, 16.0);
                        case 7: return make (Command::reloop);
                        case 8: return make (Command::loopHalf);
                        case 9: return make (Command::loopDouble);
                        default: return make (Command::exitLoop);
                    }

                case hotCue:
                    return make (shift ? Command::hotCueErase : Command::hotCue, digit == 0 ? 9 : digit - 1);

                case sampler:
                    // Ctrl+1 a 8 (com ou sem Shift) continuam com o codigo do sampler.
                    if (alt && ! shift && digit == 0)
                        return make (Command::samplerPitchReset);

                    if (alt && ! shift && digit == 9)
                        return make (Command::samplerOutput);

                    // Alt+1 e 2: volume do grupo 1 (menos e mais); 3 e 4: grupo 2; 5 e 6: grupo 3; 7 e 8: grupo 4.
                    if (alt && ! shift && digit >= 1 && digit <= 8)
                        return make (Command::samplerGroupVolume, (digit - 1) / 2, (digit % 2) == 1 ? -1.0 : 1.0);

                    if (alt)
                        return make (Command::swallow);

                    return c;   // none

                case eq:
                    if (shift)
                        return make (Command::swallow);

                    if (digit == 0)
                        return make (Command::eqReset);

                    if (digit <= 6)
                    {
                        // Bandas na ordem do DeckEffects::Band: 0 agudo, 1 medio, 2 grave.
                        const int band = (digit - 1) / 2;
                        return make (Command::eqNudge, band, (digit % 2) == 1 ? -1.0 : 1.0);
                    }

                    return make (Command::swallow);

                case effects:
                {
                    if (shift)
                        return make (Command::swallow);

                    if (digit == 0)
                        return make (Command::effectsOff);

                    // Numeros do DeckEffects::Effect: 0 filtro LP, 1 eco, 2 reverb, 3 filtro HP, 4 flanger, 5 phaser, 6 loop out.
                    constexpr int fxForDigit[8] = { -1, 0, 3, 1, 2, 4, 5, 6 };

                    if (digit <= 7)
                        return make (Command::effect, fxForDigit[digit]);

                    if (digit == 8)
                        return make (Command::brake);       // freada com rastro de eco

                    return make (Command::filterFade);      // 9: fade com filtro em 8 batidas
                }

                case volume:
                    if (shift)
                        return make (Command::swallow);

                    // 1 e 2 = volume do deck (Ctrl = A, Alt = B); 3 e 4 = volume master (Ctrl ou Alt).
                    if (digit == 1 || digit == 2)
                        return make (Command::volumeNudge, 0, digit == 1 ? -1.0 : 1.0);

                    if (digit == 3 || digit == 4)
                        return make (Command::masterNudge, 0, digit == 3 ? -1.0 : 1.0);

                    // 5 e 6 = volume do fone. Ate agora so o knob da controladora mexia nisso, e
                    // num salao o DJ precisa baixar a pre-escuta sem procurar knob nenhum.
                    if (digit == 5 || digit == 6)
                        return make (Command::phonesNudge, 0, digit == 5 ? -1.0 : 1.0);

                    return make (Command::swallow);

                default:
                    break;
            }

            return c;
        }

        /** O mesmo, com o numero (0 a 9). */
        inline Command resolve (int mode, int digit, bool ctrl, bool alt, bool shift)
        {
            if (! juce::isPositiveAndBelow (digit, 10))
                return {};

            return resolveKey (mode, '0' + digit, ctrl, alt, shift);
        }
    }
}
