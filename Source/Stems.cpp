// O demucs.cpp (e o Eigen) antes do JUCE: no Linux, cabecalhos do sistema puxados pelo JUCE definem
// nomes curtos (Success, None...) que quebram o Eigen.
#include "model.hpp"
#include "tensor.hpp"
#include <Eigen/Dense>

#include "Stems.h"
#include "AudioFormats.h"
#include "Platform.h"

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
    if (isThreadRunning())
        return false;

    faixa = f;
    pasta = saida;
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

    auto trabalhador = [&]
    {
        platform::lowerThisThreadPriority();
        // Numeros minusculos ("denormais") deixam o processador dezenas de vezes mais lento; o som
        // nao muda zerando-os (o motor de som do CAF-DJ faz o mesmo).
        juce::FloatVectorOperations::disableDenormalisedNumberSupport (true);

        for (;;)
        {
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

    const int nThreads = juce::jlimit (1, nBlocos, processos);
    r.processos = nThreads;
    std::vector<std::thread> threads;

    for (int i = 0; i < nThreads; ++i)
        threads.emplace_back (trabalhador);

    for (auto& t : threads)
        t.join();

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

        juce::WavAudioFormat wav;
        auto opcoes = juce::AudioFormatWriterOptions{}.withSampleRate (taxa).withNumChannels (2).withBitsPerSample (16);
        auto escritor = wav.createWriterFor (saida, opcoes);

        if (escritor == nullptr)
            return false;

        return escritor->writeFromAudioSampleBuffer (b, 0, N);
    };

    r.voz = arquivoVoz (pasta, faixa);
    r.instrumental = arquivoInstrumental (pasta, faixa);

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
}
