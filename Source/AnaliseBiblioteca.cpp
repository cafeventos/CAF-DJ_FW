#include "AnaliseBiblioteca.h"
#include "Beats.h"
#include "KeyDetect.h"
#include "Loudness.h"
#include "Tags.h"
#include "Library.h"
#include "Lang.h"
#include "Speech.h"
#include "SlowLog.h"

namespace cafdj
{
namespace AnaliseLigacao
{
    Ligacao& ligacao()
    {
        static Ligacao l;
        return l;
    }
}

AnaliseBiblioteca::AnaliseBiblioteca()
{
    startTimer (500);
}

AnaliseBiblioteca::~AnaliseBiblioteca()
{
    *vivo = false;
    stopTimer();
    pool.removeAllJobs (true, 5000);
}

bool AnaliseBiblioteca::jaAnalisada (const juce::File& f)
{
    TrackBeats b;
    Loudness::Result r;
    return Beats::load (f, b) && b.known() && Loudness::cached (f, r);
}

juce::String AnaliseBiblioteca::analisarFaixa (const juce::File& f)
{
    if (jaAnalisada (f))
        return tr (Txt::AnaliseJaFeita);

    if (std::find (fila.begin(), fila.end(), f) == fila.end())
        fila.push_back (f);

    if (! trabalhando && fila.size() == 1)
    {
        lotePasta = false;
        totalLote = 1;
        feitasLote = 0;
    }
    else
        ++totalLote;

    SlowLog::noteControl ("Analisar faixa: " + f.getFileName());
    const bool espera = algumDeckTocando && algumDeckTocando();
    return tr (Txt::AnaliseFaixaComeca) + (espera ? ". " + tr (Txt::AnaliseEspera) : juce::String());
}

juce::String AnaliseBiblioteca::analisarPasta (const juce::File& pasta)
{
    // Ja analisando: o andamento (e as faixas que faltam desta pasta entram no fim da fila).
    const bool emAndamento = trabalhando || ! fila.empty();

    auto arquivos = pasta.findChildFiles (juce::File::findFiles | juce::File::ignoreHiddenFiles, false);
    std::sort (arquivos.begin(), arquivos.end(), [] (const juce::File& a, const juce::File& b)
               { return a.getFileName().compareNatural (b.getFileName()) < 0; });

    int novas = 0;

    for (auto& f : arquivos)
        if (LibraryBrowser::isAudioFile (f) && ! jaAnalisada (f)
            && std::find (fila.begin(), fila.end(), f) == fila.end())
        {
            fila.push_back (f);
            ++novas;
        }

    if (emAndamento)
    {
        totalLote += novas;
        lotePasta = true;
        return tr (Txt::AnaliseAndamento, juce::String (feitasLote + 1), juce::String (totalLote));
    }

    if (novas == 0)
        return tr (Txt::AnalisePastaPronta);

    lotePasta = true;
    totalLote = novas;
    feitasLote = 0;
    SlowLog::noteControl ("Analisar pasta: " + pasta.getFileName() + ", " + juce::String (novas) + " faixas");

    const bool espera = algumDeckTocando && algumDeckTocando();
    return (novas == 1 ? tr (Txt::AnaliseFaixaComeca) : tr (Txt::AnalisePastaComeca, juce::String (novas))) + (espera ? ". " + tr (Txt::AnaliseEspera) : juce::String());
}

void AnaliseBiblioteca::timerCallback()
{
    if (trabalhando || fila.empty())
        return;

    // Decisao do DJ: nao analisar enquanto a musica toca (a faixa que ja comecou termina).
    if (algumDeckTocando && algumDeckTocando())
        return;

    const auto f = fila.front();
    fila.pop_front();

    // Pode ter sido analisada no meio do caminho (carregada no deck, por exemplo).
    if (jaAnalisada (f) || ! f.existsAsFile())
    {
        terminou ({});       // nada a fazer: conta como feita
        return;
    }

    trabalhando = true;
    atual = f;
    auto vivoAgora = vivo;

    pool.addJob ([this, f, vivoAgora]
    {
        const SlowLog::Background working ("analisar na Biblioteca: " + f.getFileName());
        const auto r = analisarAgora (f);

        juce::MessageManager::callAsync ([this, r, vivoAgora]
        {
            if (! *vivoAgora)
                return;

            guardar (r);
            trabalhando = false;
            terminou (r);
        });
    });
}

void AnaliseBiblioteca::terminou (const Resultado&)
{
    ++feitasLote;

    if (! fila.empty() || trabalhando)
        return;

    announce (tr (lotePasta ? Txt::AnalisePastaTerminada : Txt::AnaliseFaixaTerminada));
    lotePasta = false;
    totalLote = feitasLote = 0;
}

AnaliseBiblioteca::Resultado AnaliseBiblioteca::analisarAgora (const juce::File& f)
{
    Resultado r;
    r.faixa = f;
    const auto tags = Tags::read (f);

    TrackBeats antes;
    if (! (Beats::load (f, antes) && antes.known()))
    {
        // Como ao carregar no deck: com BPM na tag, so procura onde caem as batidas.
        const auto b = Beats::analyseNow (f, tags.bpm);
        r.bpm = b.bpm;
        r.ancora = b.anchor;
    }

    if (tags.key.isEmpty() && KeyDetect::cached (f).isEmpty())
        r.tom = KeyDetect::analyseNow (f);

    Loudness::Result l;
    if (! Loudness::cached (f, l))
    {
        l = Loudness::measureFile (f);
        r.lufs = l.lufs;
        r.pico = l.peak;
    }

    return r;
}

void AnaliseBiblioteca::guardar (const Resultado& r)
{
    if (r.faixa == juce::File())
        return;

    // O BPM ajustado pelo DJ nunca e trocado (pode ter sido carregado e ajustado no meio do caminho).
    TrackBeats agora;
    if (r.bpm > 0.0 && ! (Beats::load (r.faixa, agora) && agora.known()))
    {
        TrackBeats b;
        b.bpm = r.bpm;
        b.anchor = r.ancora;
        Beats::save (r.faixa, b);
    }

    if (r.tom.isNotEmpty())
        KeyDetect::remember (r.faixa, r.tom);

    Loudness::Result l;
    l.lufs = r.lufs;
    l.peak = r.pico;
    if (l.valid())
        Loudness::remember (r.faixa, l);
}
}
