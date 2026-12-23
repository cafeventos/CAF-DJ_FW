#include "Queda.h"
#include "Settings.h"
#include "SlowLog.h"

#include <atomic>

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <dbghelp.h>
 #include <csignal>
 #include <cstdlib>
 #include <cwchar>
 #include <exception>
 #pragma comment (lib, "dbghelp.lib")
#endif

namespace cafdj::Queda
{
namespace
{
    /** As ultimas acoes adiadas que rodaram. So textos fixos e numeros: na hora da queda nada aqui pede
        memoria nova (a memoria do programa pode ser justamente o que estragou). */
    struct Registro
    {
        std::atomic<const char*> nome { nullptr };
        std::atomic<juce::int64> quando { 0 };
        std::atomic<bool> terminou { false };
    };

    constexpr unsigned int quantas = 8;
    Registro registros[quantas];
    std::atomic<unsigned int> proximo { 0 };

   #if JUCE_WINDOWS
    wchar_t pastaDados[1024] = {};
    std::atomic<bool> instalado { false };
    std::atomic<bool> caindo { false };

    // Codigos proprios: as falhas que o C++ trata sozinho viram uma excecao do Windows, para cair no
    // mesmo guarda (com a pilha de onde aconteceu).
    constexpr DWORD erroPurecall   = 0xE0CAF001;
    constexpr DWORD erroTerminate  = 0xE0CAF002;
    constexpr DWORD erroAbort      = 0xE0CAF003;
    constexpr DWORD erroParametro  = 0xE0CAF004;

    void levanta (DWORD codigo)     { RaiseException (codigo, EXCEPTION_NONCONTINUABLE, 0, nullptr); }

    void aoPurecall()                                                   { levanta (erroPurecall); }
    void aoTerminate()                                                  { levanta (erroTerminate); std::abort(); }
    void aoAbort (int)                                                  { levanta (erroAbort); }
    void aoParametro (const wchar_t*, const wchar_t*, const wchar_t*, unsigned int, uintptr_t)
                                                                        { levanta (erroParametro); }

    /** A linha do eventos.txt. Aqui ja se usa o JUCE (pode pedir memoria): por isso vem depois da foto e
        dentro de um __try (se a memoria estiver estragada demais, a foto ja foi gravada). */
    __declspec (noinline) void escreveLinha (DWORD codigo, const wchar_t* modulo, unsigned long long desloc,
                                             const wchar_t* foto)
    {
        const juce::String onde = juce::String (modulo) + "+0x" + juce::String::toHexString ((juce::int64) desloc);
        const auto texto = textoDaQueda ((unsigned int) codigo, onde, juce::String (foto));
        SlowLog::eventsFile().appendText (juce::Time::getCurrentTime().formatted ("%d/%m %H:%M:%S") + " " + texto
                                          + "\r\n", false, false, nullptr);
    }

    void tentaLinha (DWORD codigo, const wchar_t* modulo, unsigned long long desloc, const wchar_t* foto)
    {
        __try
        {
            escreveLinha (codigo, modulo, desloc, foto);
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
        }
    }

    LONG WINAPI aoCair (EXCEPTION_POINTERS* ep)
    {
        if (caindo.exchange (true))
            return EXCEPTION_CONTINUE_SEARCH;

        const DWORD codigo = ep != nullptr && ep->ExceptionRecord != nullptr ? ep->ExceptionRecord->ExceptionCode : 0;
        void* endereco = ep != nullptr && ep->ExceptionRecord != nullptr ? ep->ExceptionRecord->ExceptionAddress : nullptr;

        // Em que modulo (o CAF-DJ, uma DLL do driver...) e em que ponto dele.
        wchar_t modulo[MAX_PATH] = L"?";
        unsigned long long desloc = (unsigned long long) (uintptr_t) endereco;
        HMODULE mod = nullptr;

        if (endereco != nullptr
            && GetModuleHandleExW (GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                   (LPCWSTR) endereco, &mod) && mod != nullptr)
        {
            wchar_t caminho[MAX_PATH] = {};

            if (GetModuleFileNameW (mod, caminho, MAX_PATH) > 0)
            {
                const wchar_t* nome = wcsrchr (caminho, L'\\');
                wcsncpy_s (modulo, nome != nullptr ? nome + 1 : caminho, _TRUNCATE);
            }

            desloc = (unsigned long long) ((uintptr_t) endereco - (uintptr_t) mod);
        }

        // A foto: a pilha de todas as partes do programa, com o ponto exato da queda.
        SYSTEMTIME t {};
        GetLocalTime (&t);
        wchar_t foto[64] = {};
        swprintf_s (foto, L"caiu-%04u-%02u-%02u_%02u-%02u-%02u.dmp", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
        wchar_t arquivo[1200] = {};
        swprintf_s (arquivo, L"%s\\%s", pastaDados, foto);

        bool gravou = false;
        HANDLE h = CreateFileW (arquivo, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);

        if (h != INVALID_HANDLE_VALUE)
        {
            MINIDUMP_EXCEPTION_INFORMATION info {};
            info.ThreadId = GetCurrentThreadId();
            info.ExceptionPointers = ep;
            info.ClientPointers = FALSE;
            const auto tipo = (MINIDUMP_TYPE) (MiniDumpWithThreadInfo | MiniDumpWithUnloadedModules
                                               | MiniDumpWithIndirectlyReferencedMemory);
            gravou = MiniDumpWriteDump (GetCurrentProcess(), GetCurrentProcessId(), h, tipo,
                                        ep != nullptr ? &info : nullptr, nullptr, nullptr) != FALSE;
            CloseHandle (h);

            if (! gravou)
                DeleteFileW (arquivo);
        }

        tentaLinha (codigo, modulo, desloc, gravou ? foto : L"");

        // O Windows segue como antes (fecha o programa e anota no Visualizador de Eventos).
        return EXCEPTION_CONTINUE_SEARCH;
    }

    /** Guarda so as 3 fotos de queda mais novas (como o vigia faz com as dele). */
    void limpaFotosVelhas()
    {
        auto velhas = Settings::dataFolder().findChildFiles (juce::File::findFiles, false, "caiu-*.dmp");
        std::sort (velhas.begin(), velhas.end(), [] (const juce::File& a, const juce::File& b)
                   { return a.getLastModificationTime() > b.getLastModificationTime(); });

        for (int i = 3; i < velhas.size(); ++i)
            velhas.getReference (i).deleteFile();
    }
   #endif
}

void instalar()
{
   #if JUCE_WINDOWS
    const auto pasta = Settings::dataFolder().getFullPathName();
    wcsncpy_s (pastaDados, pasta.toWideCharPointer(), _TRUNCATE);
    limpaFotosVelhas();

    SetUnhandledExceptionFilter (aoCair);
    _set_purecall_handler (aoPurecall);
    _set_invalid_parameter_handler (aoParametro);
    std::set_terminate (aoTerminate);
    std::signal (SIGABRT, aoAbort);
    instalado.store (true);
   #endif
}

void reforcar()
{
   #if JUCE_WINDOWS
    if (instalado.load())
        SetUnhandledExceptionFilter (aoCair);
   #endif
}

void depois (int milissegundos, const char* nome, std::function<void()> acao)
{
    juce::Timer::callAfterDelay (milissegundos, [nome, acao = std::move (acao)]
    {
        auto& r = registros[proximo.fetch_add (1) % quantas];
        r.terminou.store (false);
        r.quando.store (juce::Time::currentTimeMillis());
        r.nome.store (nome);

        if (acao)
            acao();

        r.terminou.store (true);
    });
}

juce::String ultimasAdiadas()
{
    juce::StringArray linhas;
    const auto fim = proximo.load();

    for (unsigned int i = 0; i < quantas && i < fim; ++i)
    {
        const auto& r = registros[(fim - 1 - i) % quantas];
        const auto* nome = r.nome.load();

        if (nome == nullptr)
            continue;

        linhas.add (juce::Time (r.quando.load()).formatted ("%H:%M:%S") + " " + juce::String (nome)
                    + (r.terminou.load() ? " (terminou)" : " (ainda rodando)"));
    }

    return linhas.joinIntoString ("; ");
}

juce::String nomeDoErro (unsigned int codigo)
{
    switch (codigo)
    {
        case 0xC0000005u: return "acesso invalido a memoria";
        case 0xC00000FDu: return "pilha estourada";
        case 0xC0000374u: return "memoria estragada";
        case 0xC0000409u: return "o Windows fechou o programa por seguranca";
        case 0xC0000094u: return "divisao por zero";
        case 0xC000001Du: return "instrucao invalida";
        case 0xE06D7363u: return "erro de C++ sem tratamento";
        case 0xE0CAF001u: return "funcao virtual pura chamada";
        case 0xE0CAF002u: return "o programa pediu para terminar";
        case 0xE0CAF003u: return "o programa abortou";
        case 0xE0CAF004u: return "parametro invalido numa funcao do C";
        default:          return "erro desconhecido";
    }
}

juce::String textoDaQueda (unsigned int codigo, const juce::String& onde, const juce::String& foto)
{
    const auto adiadas = ultimasAdiadas();

    return "o CAF-DJ caiu: " + nomeDoErro (codigo) + " (0x" + juce::String::toHexString ((juce::int64) codigo).toUpperCase()
           + ") em " + onde + "; ultimas acoes adiadas: " + (adiadas.isNotEmpty() ? adiadas : juce::String ("nenhuma"))
           + (foto.isNotEmpty() ? "; foto em " + foto : juce::String ("; a foto nao foi gravada"));
}
}
