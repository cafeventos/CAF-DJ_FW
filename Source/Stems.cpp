// O demucs.cpp (e o Eigen) antes do JUCE: no Linux, cabecalhos do sistema puxados pelo JUCE definem
// nomes curtos (Success, None...) que quebram o Eigen.
#include "model.hpp"
#include "tensor.hpp"
#include <Eigen/Dense>

#include "Stems.h"
#include "AudioFormats.h"
#include "Platform.h"
#include "Settings.h"
#include "Lang.h"

#include <functional>
#include <mutex>
#include <thread>
#include <vector>

namespace cafdj::Stems
{
namespace
{
    constexpr int taxa = demucscpp::SUPPORTED_SAMPLE_RATE;     // 44100: o Demucs so trabalha nela
    constexpr int fonteVoz = 3;                                 // drums, bass, other, vocals

    /** O DJ parou: sai de dentro do demucs.cpp pela chamada de progresso. */
    struct Parado {};
}

juce::File modelFile()
{
    return juce::File::getSpecialLocation (juce::File::currentExecutableFile)
               .getParentDirectory().getChildFile ("modelos").getChildFile ("ggml-model-htdemucs-4s-f16.bin");
}

bool modelLooksReal (const juce::File& model)
{
    return model.existsAsFile() && model.getSize() > 50 * 1024 * 1024;
}

Ligacao& ligacao()
{
    static Ligacao l;
    return l;
}

//==============================================================================
Separador::Separador() : juce::Thread ("stems") {}

Separador::~Separador()
{
    *vivo = false;
    parar (3000);       // fechando o programa: nao segura o fechamento mais que 3 s
}

int Separador::processosPadrao()
{
    return processosPara (juce::SystemStats::getNumPhysicalCpus(), juce::SystemStats::getMemorySizeInMegabytes());
}

int Separador::blocosPara (int amostras)
{
    // ~30 s cada; a sobra no fim e dividida entre os blocos (nenhum fica curtinho).
    return juce::jmax (1, (int) std::lround (amostras / (30.0 * taxa)));
}

namespace
{
    std::atomic<bool> deckTocando { false };
}

void Separador::algumDeckTocando (bool tocando)  { deckTocando = tocando; }
bool Separador::soUmaAoVivo()                    { return deckTocando.load(); }

int Separador::processosPara (int nucleos, int memoriaMB)
{
    // Cada separacao ao mesmo tempo gasta uns 600 MB (medido em 01/12, alem dos ~170 MB do modelo).
    // Deixa uns 3 GB para o Windows, o CAF-DJ e o resto: 4 GB = 1; 8 GB = ate 4 (limitado aos nucleos).
    const int pelaMemoria = (memoriaMB - 3000) / 1000;
    return juce::jlimit (1, 4, juce::jmin (nucleos, pelaMemoria));
}

juce::File Separador::arquivoVoz (const juce::File& p, const juce::File& f)
{
    return p.getChildFile (f.getFileNameWithoutExtension() + " (voz).wav");
}

juce::File Separador::arquivoInstrumental (const juce::File& p, const juce::File& f)
{
    return p.getChildFile (f.getFileNameWithoutExtension() + " (instrumental).wav");
}

bool Separador::comecar (const juce::File& f, const juce::File& saida, const juce::File& m, int n)
{
    return comecarPara (f, arquivoVoz (saida, f), arquivoInstrumental (saida, f), m, n);
}

bool Separador::comecarPara (const juce::File& f, const juce::File& v, const juce::File& i, const juce::File& m, int n)
{
    if (isThreadRunning())
        return false;

    faixa = f;
    pasta = v.getParentDirectory();
    saidaVoz = v;
    saidaInstrumental = i;
    modelo = m;
    processos = n > 0 ? n : processosPadrao();
    progressoTotal = 0.0f;
    pararPedido = false;
    return startThread (juce::Thread::Priority::low);
}

void Separador::parar (int esperaMs)
{
    pararPedido = true;

    // Quem pede para parar e a janela: ela nao pode ficar presa esperando. Sem esperaMs, so avisa;
    // a thread sai sozinha no proximo pedaco e o aoTerminar conta que parou.
    if (esperaMs > 0)
        stopThread (esperaMs);
}

void Separador::run()
{
    platform::lowerThisThreadPriority();
    auto r = separar();

    {
        const juce::ScopedLock l (trava);
        ultimoResultado = r;
    }

    // O separador pode ter sido apagado (programa fechando) antes de a janela ler o recado.
    juce::MessageManager::callAsync ([this, r, vivo = vivo]
    {
        if (*vivo && aoTerminar)
            aoTerminar (r);
    });
}

Resultado Separador::separar()
{
    Resultado r;
    r.faixa = faixa;
    r.processos = processos;
    const double comeco = juce::Time::getMillisecondCounterHiRes();
    auto levou = [comeco] { return (juce::Time::getMillisecondCounterHiRes() - comeco) / 1000.0; };

    // 1. A faixa, em estereo, a 44100 Hz.
    juce::AudioFormatManager formatos;
    registerAudioFormats (formatos);
    std::unique_ptr<juce::AudioFormatReader> leitor (formatos.createReaderFor (faixa));

    if (leitor == nullptr || leitor->lengthInSamples <= 0)
    {
        r.erro = "nao abriu a faixa";
        return r;
    }

    const auto total = (int) std::min<juce::int64> (leitor->lengthInSamples, (juce::int64) 60 * 60 * 192000);
    juce::AudioBuffer<float> original (2, total);
    leitor->read (&original, 0, total, 0, true, true);     // mono: o mesmo nos dois canais

    Eigen::MatrixXf audio;
    const double proporcao = leitor->sampleRate / (double) taxa;

    if (std::abs (proporcao - 1.0) < 1.0e-6)
    {
        audio.resize (2, total);
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < total; ++i)
                audio (ch, i) = original.getSample (ch, i);
    }
    else
    {
        const int n = (int) std::floor (total / proporcao);
        std::vector<float> tmp ((size_t) n);
        audio.resize (2, n);

        for (int ch = 0; ch < 2; ++ch)
        {
            juce::WindowedSincInterpolator conversor;
            conversor.process (proporcao, original.getReadPointer (ch), tmp.data(), n);
            for (int i = 0; i < n; ++i)
                audio (ch, i) = tmp[(size_t) i];
        }
    }

    original.setSize (1, 1);     // libera a memoria antes de carregar o modelo
    leitor.reset();
    const auto N = (int) audio.cols();
    r.segundosMusica = N / (double) taxa;

    if (pararPedido.load()) { r.parado = true; r.segundosLevou = levou(); return r; }

    // 2. O modelo (84 MB no arquivo; uns 170 MB na memoria).
    const double antesDoModelo = juce::Time::getMillisecondCounterHiRes();
    auto modeloIA = std::make_unique<demucscpp::demucs_model>();

    if (! demucscpp::load_demucs_model (modelo.getFullPathName().toStdString(), modeloIA.get()) || ! modeloIA->is_4sources)
    {
        r.erro = "o modelo dos stems nao abriu";
        r.segundosLevou = levou();
        return r;
    }

    r.segundosModelo = (juce::Time::getMillisecondCounterHiRes() - antesDoModelo) / 1000.0;

    // 3. Blocos de ~30 s, cruzados por 2 s (1 s para cada lado da emenda). Varios ao mesmo tempo.
    const int sobra = taxa;                                         // 1 s de cada lado
    const int nBlocos = blocosPara (N);
    const int tamanho = (N + nBlocos - 1) / nBlocos;

    Eigen::MatrixXf voz = Eigen::MatrixXf::Zero (2, N), instrumental = Eigen::MatrixXf::Zero (2, N);
    std::mutex somando;
    std::atomic<int> proximo { 0 }, prontos { 0 };
    std::vector<std::atomic<float>> andamento ((size_t) nBlocos);
    for (auto& a : andamento) a = 0.0f;
    std::atomic<bool> falhou { false };
    juce::String erroDoBloco;

    auto atualizaProgresso = [&]
    {
        float soma = 0.0f;
        for (auto& a : andamento) soma += a.load();
        progressoTotal = soma / (float) nBlocos;
    };

    // Com deck tocando, so o trabalhador 0 continua; os outros esperam aqui (no comeco de um bloco ou
    // no meio dele, pelo aviso de andamento do motor), sem perder o que ja fizeram.
    const int nThreads = juce::jlimit (1, nBlocos, processos);
    std::atomic<int> msSoUma { 0 };    // contado por quem espera a vez (o tempo, nao a soma)
    std::atomic<int> daVez { 0 };      // com deck tocando, so este trabalha
    std::vector<std::atomic<bool>> terminou ((size_t) nThreads);
    for (auto& t : terminou) t = false;
    std::mutex passandoAVez;

    // Quem sai passa a vez ao seguinte que ainda trabalha (um bloco pela metade nao fica parado para sempre).
    auto sai = [&] (int quem)
    {
        const std::lock_guard<std::mutex> trava (passandoAVez);
        terminou[(size_t) quem] = true;

        if (daVez.load() == quem)
            for (int k = 1; k <= nThreads; ++k)
            {
                const int outro = (quem + k) % nThreads;
                if (! terminou[(size_t) outro].load())
                {
                    daVez = outro;
                    break;
                }
            }
    };

    // Com deck tocando, so o da vez continua; os outros esperam aqui (no comeco de um bloco ou no meio
    // dele, pelo aviso de andamento do motor), sem perder o que ja fizeram. No comeco, sem bloco
    // sobrando, nao ha o que esperar.
    auto esperaSeTocando = [&] (int quem, bool comecoDeBloco)
    {
        while (quem != daVez.load() && deckTocando.load() && ! pararPedido.load() && ! falhou.load())
        {
            if (comecoDeBloco && proximo.load() >= nBlocos)
                return;

            std::this_thread::sleep_for (std::chrono::milliseconds (200));

            // So um dos que esperam conta (o seguinte ao da vez), para somar o tempo e nao as esperas.
            if (quem == (daVez.load() + 1) % nThreads)
                msSoUma += 200;
        }
    };

    auto trabalhador = [&] (int quem)
    {
        struct AoSair { std::function<void()> f; ~AoSair() { f(); } } aoSair { [&sai, quem] { sai (quem); } };
        platform::lowerThisThreadPriority();
        // Numeros minusculos ("denormais") deixam o processador dezenas de vezes mais lento; o som
        // nao muda zerando-os (o motor de som do CAF-DJ faz o mesmo).
        juce::FloatVectorOperations::disableDenormalisedNumberSupport (true);

        for (;;)
        {
            esperaSeTocando (quem, true);
            const int b = proximo.fetch_add (1);

            if (b >= nBlocos || falhou.load() || pararPedido.load())
                return;

            const int nucleo0 = b * tamanho, nucleo1 = juce::jmin (N, nucleo0 + tamanho);
            const int de = juce::jmax (0, nucleo0 - sobra), ate = juce::jmin (N, nucleo1 + sobra);
            const Eigen::MatrixXf pedaco = audio.block (0, de, 2, ate - de);

            demucscpp::ProgressCallback cb = [&, b] (float p, const std::string&)
            {
                if (pararPedido.load())
                    throw Parado {};

                esperaSeTocando (quem, false);

                if (pararPedido.load())
                    throw Parado {};

                andamento[(size_t) b] = juce::jlimit (0.0f, 1.0f, p);
                atualizaProgresso();
            };

            try
            {
                Eigen::Tensor3dXf fontes;

                if (falsa)
                {
                    fontes = Eigen::Tensor3dXf (4, 2, (int) pedaco.cols());
                    fontes.setZero();
                    for (int ch = 0; ch < 2; ++ch)
                        for (int j = 0; j < (int) pedaco.cols(); ++j)
                            fontes (fonteVoz, ch, j) = pedaco (ch, j);
                    cb (1.0f, {});
                }
                else
                {
                    fontes = demucscpp::demucs_inference (*modeloIA, pedaco, cb);
                }
                const int len = ate - de;
                const int rampaIni = de > 0 ? 2 * sobra : 0;          // sobe nos primeiros 2 s (menos no comeco da faixa)
                const int rampaFim = ate < N ? 2 * sobra : 0;         // desce nos ultimos 2 s

                const std::lock_guard<std::mutex> trava (somando);

                for (int j = 0; j < len; ++j)
                {
                    float peso = 1.0f;
                    if (j < rampaIni)               peso = (j + 0.5f) / (float) rampaIni;
                    else if (j >= len - rampaFim)   peso = (len - j - 0.5f) / (float) rampaFim;

                    for (int ch = 0; ch < 2; ++ch)
                    {
                        const float v = fontes (fonteVoz, ch, j);
                        const float resto = fontes (0, ch, j) + fontes (1, ch, j) + fontes (2, ch, j);
                        voz (ch, de + j) += v * peso;
                        instrumental (ch, de + j) += resto * peso;
                    }
                }

                andamento[(size_t) b] = 1.0f;
                atualizaProgresso();
                ++prontos;
            }
            catch (const Parado&)
            {
                return;
            }
            catch (const std::exception& e)
            {
                const std::lock_guard<std::mutex> trava (somando);
                erroDoBloco = e.what();
                falhou = true;
                return;
            }
            catch (...)
            {
                falhou = true;
                return;
            }
        }
    };

    r.processos = nThreads;
    std::vector<std::thread> threads;

    for (int i = 0; i < nThreads; ++i)
        threads.emplace_back (trabalhador, i);

    for (auto& t : threads)
        t.join();

    r.segundosSoUma = msSoUma.load() / 1000.0;

    modeloIA.reset();

    if (pararPedido.load())
    {
        r.parado = true;
        r.segundosLevou = levou();
        return r;
    }

    if (falhou.load() || prontos.load() != nBlocos)
    {
        r.erro = "a separacao falhou" + (erroDoBloco.isNotEmpty() ? " (" + erroDoBloco + ")" : juce::String());
        r.segundosLevou = levou();
        return r;
    }

    // 4. Grava os dois arquivos (WAV de 16 bits, 44100 Hz).
    pasta.createDirectory();

    auto grava = [N] (const Eigen::MatrixXf& m, const juce::File& destino) -> bool
    {
        juce::AudioBuffer<float> b (2, N);
        for (int ch = 0; ch < 2; ++ch)
        {
            auto* w = b.getWritePointer (ch);
            for (int i = 0; i < N; ++i)
                w[i] = std::isfinite (m (ch, i)) ? juce::jlimit (-1.0f, 1.0f, m (ch, i)) : 0.0f;
        }

        destino.deleteFile();
        std::unique_ptr<juce::OutputStream> saida (destino.createOutputStream());

        if (saida == nullptr)
            return false;

        // FLAC (etapa 1, metade do tamanho, sem perder nada) ou WAV (o teste do Config).
        juce::WavAudioFormat wav;
        juce::FlacAudioFormat flac;
        juce::AudioFormat& formato = destino.hasFileExtension ("flac") ? static_cast<juce::AudioFormat&> (flac) : wav;
        auto opcoes = juce::AudioFormatWriterOptions{}.withSampleRate (taxa).withNumChannels (2).withBitsPerSample (16);
        auto escritor = formato.createWriterFor (saida, opcoes);

        if (escritor == nullptr)
            return false;

        return escritor->writeFromAudioSampleBuffer (b, 0, N);
    };

    r.voz = saidaVoz;
    r.instrumental = saidaInstrumental;

    if (! grava (voz, r.voz) || ! grava (instrumental, r.instrumental))
    {
        r.erro = "nao gravou os arquivos em " + pasta.getFullPathName();
        r.segundosLevou = levou();
        return r;
    }

    progressoTotal = 1.0f;
    r.ok = true;
    r.segundosLevou = levou();
    return r;
}

//==============================================================================
namespace Guardados
{
namespace
{
    struct Linha { juce::String caminho, base; juce::int64 tamanho = 0; };

    juce::File indice()     { return pasta().getChildFile ("indice.txt"); }

    // 0.81-beta3: o indice muda pelo proprio CAF-DJ (grava); cada gravacao soma 1 aqui. A janela confere os decks
    // a cada 0,5 s e nao pode ir ao disco toda vez: no notebook do voluntario da Inpulse 500 (15/12), com 4
    // separacoes gravando, so olhar a data do indice parou a janela 1,9 s (simbolos da 0.81-beta2:
    // MainComponent::timerCallback > atualizaStemsDosDecks > Guardados::tem > le > getLastModificationTime).
    std::atomic<int> geracao { 0 };
    constexpr double confereDiscoMs = 30000.0;     // mudanca feita fora do CAF-DJ: no maximo 30 s para perceber

    std::vector<Linha> le()
    {
        // Copia na memoria, renovada quando o CAF-DJ grava o indice ou, de 30 em 30 s, quando o arquivo mudou.
        static std::vector<Linha> guardadas;
        static juce::Time quando;
        static juce::int64 tamanho = -1;
        static juce::String deQual;
        static int lida = -1;
        static double conferido = 0.0;
        const auto f = indice();
        const double agoraMs = juce::Time::getMillisecondCounterHiRes();

        if (deQual == f.getFullPathName() && lida == geracao.load() && agoraMs - conferido < confereDiscoMs)
            return guardadas;

        conferido = agoraMs;
        lida = geracao.load();
        const auto agora = f.getLastModificationTime();
        const auto tam = f.existsAsFile() ? f.getSize() : -1;

        if (deQual == f.getFullPathName() && agora == quando && tam == tamanho)
            return guardadas;

        std::vector<Linha> linhas;
        juce::StringArray texto;
        texto.addLines (f.loadFileAsString());

        for (auto& t : texto)
        {
            const auto partes = juce::StringArray::fromTokens (t, "\t", {});

            if (partes.size() >= 3)
                linhas.push_back ({ partes[0], partes[1], partes[2].getLargeIntValue() });
        }

        guardadas = linhas;
        quando = agora;
        tamanho = tam;
        deQual = f.getFullPathName();
        return linhas;
    }

    void grava (const std::vector<Linha>& linhas)
    {
        juce::String texto;

        for (auto& l : linhas)
            texto << l.caminho << "\t" << l.base << "\t" << juce::String (l.tamanho) << "\r\n";

        pasta().createDirectory();
        indice().replaceWithText (texto, false, false, "\r\n");
        indice().setLastModificationTime (juce::Time::getCurrentTime());
        ++geracao;
    }

    const Linha* acha (const std::vector<Linha>& linhas, const juce::File& faixa)
    {
        const auto caminho = faixa.getFullPathName();

        for (auto& l : linhas)
            if (l.caminho == caminho)
                return &l;

        return nullptr;
    }

    juce::File arquivo (const juce::String& base, const char* qual)
    {
        return pasta().getChildFile (base + " (" + qual + ").flac");
    }

    /** O nome base para a faixa: o nome dela; se outra faixa (de outra pasta) ja usa, "nome (2)"... */
    juce::String baseNova (const juce::File& faixa)
    {
        const auto linhas = le();

        if (auto* l = acha (linhas, faixa))
            return l->base;

        const auto nome = faixa.getFileNameWithoutExtension();

        for (int n = 1; n < 1000; ++n)
        {
            const auto base = n == 1 ? nome : nome + " (" + juce::String (n) + ")";
            bool usada = false;

            for (auto& l : linhas)
                usada = usada || l.base.equalsIgnoreCase (base);

            if (! usada && ! arquivo (base, "voz").exists())
                return base;
        }

        return nome + " " + juce::String (juce::Random::getSystemRandom().nextInt (1000000));
    }
}

juce::File pasta()      { return Settings::stemsFolder(); }

bool tem (const juce::File& faixa)
{
    // A resposta fica guardada ate o indice mudar ou passar 30 s (a janela pergunta a cada 0,5 s pelos dois
    // decks; cada resposta nova vai ao disco 3 vezes).
    struct Resposta { juce::String caminho; bool sim = false; int geracaoLida = -1; double quando = 0.0; };
    static Resposta respostas[4];
    static int proxima = 0;
    const auto caminho = faixa.getFullPathName();
    const double agoraMs = juce::Time::getMillisecondCounterHiRes();

    for (auto& r : respostas)
        if (r.caminho == caminho && r.geracaoLida == geracao.load() && agoraMs - r.quando < confereDiscoMs)
            return r.sim;

    const int g = geracao.load();
    const bool sim = temNoDisco (faixa);
    respostas[proxima] = { caminho, sim, g, agoraMs };
    proxima = (proxima + 1) % 4;
    return sim;
}

bool temNoDisco (const juce::File& faixa)
{
    const auto linhas = le();
    auto* l = acha (linhas, faixa);
    return l != nullptr && faixa.getSize() == l->tamanho
        && arquivo (l->base, "voz").existsAsFile() && arquivo (l->base, "instrumental").existsAsFile();
}

juce::File voz (const juce::File& faixa)
{
    const auto linhas = le();
    auto* l = acha (linhas, faixa);
    return l != nullptr ? arquivo (l->base, "voz") : juce::File();
}

juce::File instrumental (const juce::File& faixa)
{
    const auto linhas = le();
    auto* l = acha (linhas, faixa);
    return l != nullptr ? arquivo (l->base, "instrumental") : juce::File();
}

juce::File vozNova (const juce::File& faixa)            { return arquivo (baseNova (faixa), "voz"); }
juce::File instrumentalNova (const juce::File& faixa)   { return arquivo (baseNova (faixa), "instrumental"); }

void registra (const juce::File& faixa, const juce::File& v)
{
    auto linhas = le();
    const auto caminho = faixa.getFullPathName();
    linhas.erase (std::remove_if (linhas.begin(), linhas.end(), [&] (const Linha& l) { return l.caminho == caminho; }), linhas.end());

    // "nome (voz).flac" -> "nome"
    auto base = v.getFileNameWithoutExtension();
    base = base.dropLastCharacters (juce::String (" (voz)").length());
    linhas.push_back ({ caminho, base, faixa.getSize() });
    grava (linhas);
}

namespace
{
    /** Conferencia da lista Meus Stems fora da janela (0.81-beta7). No notebook do DJ (17/12, HD), abrir Meus
        Stems parou a janela 2,1 s: para cada faixa do indice, tres perguntas ao disco (simbolos da 0.81-beta4:
        listaMeusStems > Guardados::faixas > File::existsAsFile). */
    struct Conferencia
    {
        std::mutex trava;
        juce::Array<juce::File> ok;
        juce::StringArray ruins;                // caminhos que a ultima conferencia tirou
        int geracaoConferida = -1;
        double quando = 0.0;
        std::atomic<bool> rodando { false };
        std::function<void()> aviso;
    };

    Conferencia& conferencia()
    {
        static auto* c = new Conferencia();     // nunca destruida: a thread da conferencia pode terminar depois
        return *c;
    }

    void confere (const std::vector<Linha>& linhas, juce::Array<juce::File>& ok, juce::StringArray& ruins)
    {
        for (auto& l : linhas)
        {
            const juce::File f (l.caminho);

            if (f.existsAsFile() && f.getSize() == l.tamanho
                && arquivo (l.base, "voz").existsAsFile() && arquivo (l.base, "instrumental").existsAsFile())
                ok.add (f);
            else
                ruins.add (l.caminho);
        }
    }

    juce::Array<juce::File> provisoria (const std::vector<Linha>& linhas, const juce::StringArray& ruins)
    {
        juce::Array<juce::File> lista;

        for (auto& l : linhas)
            if (! ruins.contains (l.caminho))
                lista.add (juce::File (l.caminho));

        return lista;
    }
}

juce::Array<juce::File> faixas()
{
    const auto linhas = le();
    const int g = geracao.load();
    const double agoraMs = juce::Time::getMillisecondCounterHiRes();
    auto& c = conferencia();
    juce::StringArray ruins;

    {
        std::lock_guard<std::mutex> l (c.trava);

        if (c.geracaoConferida == g && agoraMs - c.quando < confereDiscoMs)
            return c.ok;

        ruins = c.ruins;
    }

    const auto lista = provisoria (linhas, ruins);

    if (! c.rodando.exchange (true))
    {
        std::thread ([linhas, g, lista]
        {
            juce::Array<juce::File> ok;
            juce::StringArray tirou;
            confere (linhas, ok, tirou);
            auto& c = conferencia();
            std::function<void()> aviso;

            {
                std::lock_guard<std::mutex> l (c.trava);
                c.ok = ok;
                c.ruins = tirou;
                c.geracaoConferida = g;
                c.quando = juce::Time::getMillisecondCounterHiRes();

                if (ok != lista)
                    aviso = c.aviso;
            }

            c.rodando = false;

            if (aviso)
                juce::MessageManager::callAsync (aviso);
        }).detach();
    }

    return lista;
}

void quandoConferir (std::function<void()> aviso)
{
    auto& c = conferencia();
    std::lock_guard<std::mutex> l (c.trava);
    c.aviso = std::move (aviso);
}

void confereAgora()
{
    const auto linhas = le();
    juce::Array<juce::File> ok;
    juce::StringArray tirou;
    confere (linhas, ok, tirou);
    auto& c = conferencia();
    std::lock_guard<std::mutex> l (c.trava);
    c.ok = ok;
    c.ruins = tirou;
    c.geracaoConferida = geracao.load();
    c.quando = juce::Time::getMillisecondCounterHiRes();
}

bool ehStem (const juce::File& f)
{
    return f.isAChildOf (pasta());
}

bool apaga (const juce::File& faixa)
{
    auto linhas = le();
    auto* l = acha (linhas, faixa);

    if (l == nullptr)
        return true;

    const auto v = arquivo (l->base, "voz"), i = arquivo (l->base, "instrumental");
    const bool ok = (! v.exists() || v.deleteFile()) && (! i.exists() || i.deleteFile());

    if (ok)
    {
        const auto caminho = faixa.getFullPathName();
        linhas.erase (std::remove_if (linhas.begin(), linhas.end(), [&] (const Linha& x) { return x.caminho == caminho; }), linhas.end());
        grava (linhas);
    }

    return ok;
}

juce::File arquivoDaFila()
{
    return pasta().getChildFile ("fila.txt");
}
}

//==============================================================================
Fila::Fila()
{
    separador.aoTerminar = [this] (const Resultado& r) { terminou (r); };
}

Fila::~Fila()
{
    separador.aoTerminar = nullptr;
}

juce::File& Fila::modeloDosTestes()
{
    static juce::File f;
    return f;
}

juce::File Fila::modeloParaUsar()
{
    if (modeloDosTestes() != juce::File())
        return modeloDosTestes();

    const auto outro = juce::SystemStats::getEnvironmentVariable ("CAFDJ_STEMS_MODELO", {});

    if (outro.isNotEmpty())
        return juce::File (outro);

    return modelLooksReal (modelFile()) ? modelFile() : juce::File();
}

juce::String Fila::pedir (const juce::File& f)
{
    if (! f.existsAsFile())
        return {};

    const auto nome = f.getFileNameWithoutExtension();

    if (Guardados::ehStem (f))
        return tr (Txt::StemsEhStem);

    if (Guardados::tem (f))
        return tr (Txt::StemsJaTem, nome);

    if (emPreparo == f && separador.rodando())
        return tr (Txt::StemsPreparando, nome, juce::roundToInt (separador.progresso() * 100.0f));

    if (fila.contains (f))
        return tr (Txt::StemsJaNaFila, nome);

    if (modeloParaUsar() == juce::File())
        return tr (Txt::StemsSemModelo);

    fila.add (f);
    const int frente = fila.size() - 1 + (separador.rodando() ? 1 : 0);
    proxima();

    if (mudou)
        mudou();

    return frente == 0 ? tr (Txt::StemsNaFilaAgora, nome) : tr (Txt::StemsNaFila, nome, frente);
}

bool Fila::tirar (const juce::File& f)
{
    if (fila.contains (f))
    {
        fila.removeAllInstancesOf (f);

        if (mudou)
            mudou();

        return true;
    }

    if (emPreparo == f && separador.rodando())
    {
        // So avisa: a separacao para no proximo pedaco e o terminou() chama a proxima.
        separador.parar (0);

        if (mudou)
            mudou();

        return true;
    }

    return false;
}

juce::String Fila::estado (const juce::File& f) const
{
    if (emPreparo == f && separador.rodando())
        return tr (Txt::StemsEstadoPreparando, juce::roundToInt (separador.progresso() * 100.0f));

    if (fila.contains (f))
        return tr (Txt::StemsEstadoNaFila);

    return {};
}

juce::Array<juce::File> Fila::esperando() const
{
    juce::Array<juce::File> lista;

    if (separador.rodando() && emPreparo != juce::File())
        lista.add (emPreparo);

    lista.addArray (fila);
    return lista;
}

void Fila::proxima()
{
    if (separador.rodando() || fila.isEmpty())
        return;

    // O teste do Config (etapa 0) usa outro separador: os dois juntos nao cabem na memoria.
    if (testeRodando && testeRodando())
        return;

    const auto modelo = modeloParaUsar();

    if (modelo == juce::File())
        return;

    emPreparo = fila.removeAndReturn (0);
    comecouEm = juce::Time::getMillisecondCounterHiRes();
    Guardados::pasta().createDirectory();
    separador.comecarPara (emPreparo, Guardados::vozNova (emPreparo), Guardados::instrumentalNova (emPreparo), modelo);
}

void Fila::terminou (const Resultado& r)
{
    const auto nome = r.faixa.getFileNameWithoutExtension();
    const auto duracao = [] (double s) { const int t = juce::roundToInt (s); return juce::String (t / 60) + ":" + juce::String (t % 60).paddedLeft ('0', 2); };

    if (r.ok)
    {
        Guardados::registra (r.faixa, r.voz);

        if (avisar)
            avisar (tr (Txt::StemsProntosDe, nome),
                    "stems prontos: " + r.faixa.getFileName() + " (" + duracao (r.segundosMusica) + ") em "
                        + duracao (r.segundosLevou) + ", " + juce::String (r.processos) + " ao mesmo tempo"
                        + (r.processos > 1 && r.segundosSoUma > 0.0 ? " (so 1 por " + duracao (r.segundosSoUma) + ", com deck tocando)" : juce::String())
                        + ", "
                        + juce::String (r.segundosLevou / juce::jmax (1.0, r.segundosMusica), 2) + " vezes a duracao da faixa");
    }
    else if (! r.parado && avisar)
    {
        avisar (tr (Txt::StemsErroDe, nome, r.erro), "stems falharam: " + r.faixa.getFileName() + ": " + r.erro);
    }

    emPreparo = juce::File();
    separador.esperaSair();
    proxima();

    if (mudou)
        mudou();
}
}
