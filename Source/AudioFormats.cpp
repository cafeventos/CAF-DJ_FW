#include "AudioFormats.h"

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <mfapi.h>
 #include <mfidl.h>
 #include <mfreadwrite.h>
 #include <mferror.h>
 #include <propvarutil.h>
 #include <mutex>
 #include <vector>
 #pragma comment (lib, "mfplat.lib")
 #pragma comment (lib, "mfreadwrite.lib")
 #pragma comment (lib, "mfuuid.lib")
 #pragma comment (lib, "ole32.lib")
 #pragma comment (lib, "propsys.lib")
#endif

namespace cafdj
{
void registerAudioFormats (juce::AudioFormatManager& formats)
{
    formats.registerBasicFormats();
   #if JUCE_WINDOWS
    formats.registerFormat (new MediaFoundationAudioFormat(), false);
   #endif
}

MediaFoundationAudioFormat::MediaFoundationAudioFormat()
    : juce::AudioFormat ("M4A (Media Foundation)", juce::StringArray (".m4a", ".mp4", ".aac", ".m4b"))
{
}

#if JUCE_WINDOWS
namespace
{
    /** Cada thread que usa o Media Foundation precisa do COM ligado (o audio e a leitura antecipada
        rodam em threads proprias). Se a thread ja tiver o COM de outro jeito, tudo bem. */
    void ensureCom()
    {
        thread_local bool done = false;

        if (! done)
        {
            CoInitializeEx (nullptr, COINIT_MULTITHREADED);
            done = true;
        }
    }

    bool startMediaFoundation()
    {
        static std::once_flag once;
        static bool ok = false;
        std::call_once (once, [] { ok = SUCCEEDED (MFStartup (MF_VERSION, MFSTARTUP_LITE)); });
        return ok;
    }

    template <typename T>
    void release (T*& p)
    {
        if (p != nullptr)
        {
            p->Release();
            p = nullptr;
        }
    }

    class MediaFoundationReader : public juce::AudioFormatReader
    {
    public:
        MediaFoundationReader (juce::InputStream* in, const juce::File& file)
            : juce::AudioFormatReader (in, "M4A (Media Foundation)")
        {
            ensureCom();

            if (! startMediaFoundation())
                return;

            if (FAILED (MFCreateSourceReaderFromURL (file.getFullPathName().toWideCharPointer(), nullptr, &reader)))
                return;

            reader->SetStreamSelection ((DWORD) MF_SOURCE_READER_ALL_STREAMS, FALSE);
            reader->SetStreamSelection ((DWORD) MF_SOURCE_READER_FIRST_AUDIO_STREAM, TRUE);

            // Pede o som ja decodificado, em ponto flutuante de 32 bits.
            IMFMediaType* wanted = nullptr;

            if (FAILED (MFCreateMediaType (&wanted)))
                return;

            wanted->SetGUID (MF_MT_MAJOR_TYPE, MFMediaType_Audio);
            wanted->SetGUID (MF_MT_SUBTYPE, MFAudioFormat_Float);
            const auto hr = reader->SetCurrentMediaType ((DWORD) MF_SOURCE_READER_FIRST_AUDIO_STREAM, nullptr, wanted);
            release (wanted);

            if (FAILED (hr))
                return;

            IMFMediaType* actual = nullptr;

            if (FAILED (reader->GetCurrentMediaType ((DWORD) MF_SOURCE_READER_FIRST_AUDIO_STREAM, &actual)))
                return;

            UINT32 channels = 0, rate = 0;
            actual->GetUINT32 (MF_MT_AUDIO_NUM_CHANNELS, &channels);
            actual->GetUINT32 (MF_MT_AUDIO_SAMPLES_PER_SECOND, &rate);
            release (actual);

            if (channels == 0 || rate == 0)
                return;

            PROPVARIANT duration;
            PropVariantInit (&duration);

            if (SUCCEEDED (reader->GetPresentationAttribute ((DWORD) MF_SOURCE_READER_MEDIASOURCE, MF_PD_DURATION, &duration)))
            {
                ULONGLONG hundredNs = 0;

                if (SUCCEEDED (PropVariantToUInt64 (duration, &hundredNs)))
                    lengthInSamples = (juce::int64) ((double) hundredNs * rate / 1.0e7);
            }

            PropVariantClear (&duration);

            numChannels = channels;
            sampleRate = rate;
            bitsPerSample = 32;
            usesFloatingPointData = true;
            ok = lengthInSamples > 0;
        }

        ~MediaFoundationReader() override
        {
            release (reader);
        }

        bool isOk() const       { return ok; }

        bool readSamples (int* const* destChannels, int numDestChannels, int startOffsetInDestBuffer,
                          juce::int64 startSampleInFile, int numSamples) override
        {
            ensureCom();
            const int channels = (int) numChannels;
            int seeks = 0;

            while (numSamples > 0 && reader != nullptr)
            {
                // Pulou para la, mas o trecho decodificado comecou um pouquinho depois do ponto pedido
                // (arredondamento do tempo do quadro): usa daqui mesmo, em vez de pular de novo para sempre.
                if (seeks >= 2 && chunkFrames > 0 && startSampleInFile < chunkStart)
                    chunkStart = startSampleInFile;

                // Ja decodificado?
                if (chunkFrames > 0 && startSampleInFile >= chunkStart && startSampleInFile < chunkStart + chunkFrames)
                {
                    const int offset = (int) (startSampleInFile - chunkStart);
                    const int count = juce::jmin (numSamples, chunkFrames - offset);

                    for (int ch = 0; ch < numDestChannels; ++ch)
                    {
                        if (destChannels[ch] == nullptr)
                            continue;

                        auto* dest = reinterpret_cast<float*> (destChannels[ch]) + startOffsetInDestBuffer;
                        const int srcCh = juce::jmin (ch, channels - 1);

                        for (int i = 0; i < count; ++i)
                            dest[i] = chunk[(size_t) ((offset + i) * channels + srcCh)];
                    }

                    startOffsetInDestBuffer += count;
                    startSampleInFile += count;
                    numSamples -= count;
                    continue;
                }

                // Logo adiante do que ja foi decodificado: segue decodificando. Senao, pula para la.
                const bool justAhead = chunkFrames > 0 && startSampleInFile >= chunkStart + chunkFrames
                                       && startSampleInFile < chunkStart + chunkFrames + (juce::int64) sampleRate;

                if (! justAhead)
                {
                    if (! seekTo (startSampleInFile))
                        break;

                    ++seeks;
                }

                if (! decodeNext())
                    break;      // acabou o arquivo (ou erro): o resto fica em silencio
            }

            // O que nao deu para ler vira silencio.
            if (numSamples > 0)
                for (int ch = 0; ch < numDestChannels; ++ch)
                    if (destChannels[ch] != nullptr)
                        juce::FloatVectorOperations::clear (reinterpret_cast<float*> (destChannels[ch]) + startOffsetInDestBuffer, numSamples);

            return true;
        }

        /** Abrir falhou: o stream nao e apagado junto com o leitor. */
        void detachInput()      { input = nullptr; }

    private:
        bool seekTo (juce::int64 sample)
        {
            // Volta um pouco antes (os quadros do AAC): o que vier antes do ponto e descartado pelo laco acima.
            const auto target = juce::jmax ((juce::int64) 0, sample - 4096);
            seekTarget = target;
            PROPVARIANT pos;
            InitPropVariantFromInt64 ((LONGLONG) ((double) target * 1.0e7 / sampleRate), &pos);
            const auto hr = reader->SetCurrentPosition (GUID_NULL, pos);
            PropVariantClear (&pos);
            chunkFrames = 0;
            chunkStart = -1;
            atEnd = false;
            afterSeek = true;
            return SUCCEEDED (hr);
        }

        bool decodeNext()
        {
            if (reader == nullptr || atEnd)
                return false;

            for (int attempts = 0; attempts < 64; ++attempts)
            {
                DWORD flags = 0;
                LONGLONG timestamp = 0;
                IMFSample* sample = nullptr;

                if (FAILED (reader->ReadSample ((DWORD) MF_SOURCE_READER_FIRST_AUDIO_STREAM, 0, nullptr, &flags, &timestamp, &sample)))
                    return false;

                if ((flags & MF_SOURCE_READERF_ENDOFSTREAM) != 0)
                {
                    release (sample);
                    atEnd = true;
                    return false;
                }

                if (sample == nullptr)
                    continue;       // sem dados nesta volta (troca de formato, por exemplo)

                IMFMediaBuffer* buffer = nullptr;
                bool got = false;

                if (SUCCEEDED (sample->ConvertToContiguousBuffer (&buffer)))
                {
                    BYTE* data = nullptr;
                    DWORD length = 0;

                    if (SUCCEEDED (buffer->Lock (&data, nullptr, &length)))
                    {
                        const int frames = (int) (length / (sizeof (float) * numChannels));
                        const auto* samples = reinterpret_cast<const float*> (data);
                        chunk.assign (samples, samples + (size_t) frames * numChannels);

                        // Depois de um pulo, a posicao vem do tempo do quadro; seguindo em frente, emenda
                        // exatamente no fim do trecho anterior (sem buraco nem repeticao por arredondamento).
                        if (afterSeek && seekTarget <= 0)
                            chunkStart = (juce::int64) std::llround ((double) timestamp * sampleRate / 1.0e7);
                        else if (afterSeek && seekTarget > 0)
                            // Depois de um pulo, o decodificador AAC do Windows entrega o primeiro quadro com o
                            // tempo do quadro anterior (medido: exatamente um quadro, 1024 amostras, adiantado).
                            // O quadro que sai e o seguinte ao do tempo informado.
                            chunkStart = (juce::int64) std::llround ((double) timestamp * sampleRate / 1.0e7) + frames;
                        else
                            chunkStart += chunkFrames;

                        afterSeek = false;
                        chunkFrames = frames;
                        buffer->Unlock();
                        got = frames > 0;
                    }
                }

                release (buffer);
                release (sample);

                if (got)
                    return true;
            }

            return false;
        }

        IMFSourceReader* reader = nullptr;
        std::vector<float> chunk;
        juce::int64 chunkStart = -1;
        int chunkFrames = 0;
        bool atEnd = false, ok = false, afterSeek = true;
        juce::int64 seekTarget = 0;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MediaFoundationReader)
    };
}
#endif

juce::AudioFormatReader* MediaFoundationAudioFormat::createReaderFor (juce::InputStream* in, bool deleteStreamIfOpeningFails)
{
   #if JUCE_WINDOWS
    // O Media Foundation abre pelo caminho do arquivo (o CAF-DJ sempre abre arquivos do disco).
    if (auto* fileStream = dynamic_cast<juce::FileInputStream*> (in))
    {
        auto reader = std::make_unique<MediaFoundationReader> (in, fileStream->getFile());

        if (reader->isOk())
            return reader.release();

        reader->detachInput();      // nao apaga o stream junto: quem decide e o deleteStreamIfOpeningFails
    }
   #endif

    if (deleteStreamIfOpeningFails)
        delete in;

    return nullptr;
}
}
