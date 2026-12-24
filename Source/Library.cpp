#include "Tema.h"

void prepararJanelaDeMenu (juce::Component& janela);   // abaixo, junto do nomeiaMenu
#include "AnaliseBiblioteca.h"
#include "Library.h"
#include "EditorTags.h"
#include "Stems.h"
#include "Lang.h"
#include "Dialogs.h"
#include "Settings.h"
#include "Theme.h"
#include "SlowLog.h"
#include "Beats.h"
#include "KeyDetect.h"
#include "Tags.h"
#include "TagsArquivo.h"
#include "EscritaFundo.h"
#include <mutex>
#include <thread>
#include <deque>
#include "TelaMouse.h"
#include "Queda.h"

namespace cafdj
{
//==============================================================================
// Indice da biblioteca (para a busca)
//==============================================================================
namespace LibraryIndex
{
    namespace
    {
        struct Item { juce::File file; juce::String key; };

        struct State
        {
            juce::CriticalSection lock;
            std::vector<Item> items;
            juce::File root;
            bool ready = false, busy = false;
            juce::uint32 builtAt = 0;       // quando terminou a ultima leitura do disco
            std::vector<std::function<void()>> waiting;
        };

        State& state()
        {
            static State s;
            return s;
        }

        juce::File cacheFile()
        {
            return Settings::dataFolder().getChildFile ("indice_biblioteca.txt");
        }

        /** O que a busca compara: a pasta (dentro da biblioteca) e o nome da faixa, sem a extensao. */
        juce::String keyFor (const juce::File& f, const juce::File& root)
        {
            const auto relative = f.getParentDirectory().getRelativePathFrom (root);
            return normalise ((relative == "." ? juce::String() : relative + " ") + f.getFileNameWithoutExtension());
        }

        void publish (const juce::File& root, std::vector<Item>&& items, bool finished)
        {
            std::vector<std::function<void()>> callbacks;
            {
                auto& s = state();
                const juce::ScopedLock sl (s.lock);
                s.items = std::move (items);
                s.root = root;
                s.ready = true;

                if (finished)
                {
                    s.busy = false;
                    s.builtAt = juce::Time::getMillisecondCounter();
                    std::swap (callbacks, s.waiting);
                }
            }

            for (auto& cb : callbacks)
                if (cb)
                    juce::MessageManager::callAsync (cb);
        }
    }

    juce::String normalise (const juce::String& text)
    {
        static const juce::String from = juce::String::fromUTF8 ("àáâãäåçèéêëìíîïñòóôõöùúûüýÿ");
        static const juce::String to   = "aaaaaaceeeeiiiinooooouuuuyy";
        juce::String out;
        out.preallocateBytes ((size_t) text.length() + 4);
        bool lastSpace = true;

        for (auto c : text.toLowerCase())
        {
            if (const int i = from.indexOfChar (c); i >= 0)
                c = to[i];

            if (c == '_' || c == '\\' || c == '/' || juce::CharacterFunctions::isWhitespace (c))
            {
                if (! lastSpace)
                    out << ' ';

                lastSpace = true;
                continue;
            }

            out << juce::String::charToString (c);
            lastSpace = false;
        }

        return out.trimEnd();
    }

    namespace
    {
        std::atomic<bool> stopping { false };

        /** Pastas que nunca tem musica e sao grandes (o sistema, a lixeira, programas). */
        bool skipFolder (const juce::File& dir)
        {
            static const juce::StringArray names { "$recycle.bin", "system volume information", "windows", "program files",
                                                   "program files (x86)", "programdata", "appdata", "recovery", "config.msi",
                                                   "$windows.~bt", "$windows.~ws", "msocache", "perflogs", "node_modules" };
            return names.contains (dir.getFileName().toLowerCase()) || dir.isHidden();
        }
    }

    void walk (const juce::File& root, const std::function<void (const juce::File&)>& found)
    {
        // Leitura das pastas, uma de cada vez e sem pressa (o HD antigo continua livre para a musica):
        // - nao segue atalhos de pasta (as "juncoes" do Windows), que podem apontar para uma pasta
        //   de cima e fazer a leitura girar sem fim (o travamento da versao 0.73-teste1);
        // - nao passa duas vezes pela mesma pasta, pula as pastas do sistema e tem limites.
        constexpr int maxFiles = 200000, maxFolders = 50000, maxDepth = 16;
        std::vector<std::pair<juce::File, int>> pending { { root, 0 } };
        std::set<juce::String> seen;
        int files = 0, folders = 0;

        while (! pending.empty() && ! stopping.load())
        {
            const auto [dir, depth] = pending.back();
            pending.pop_back();

            if (! seen.insert (dir.getFullPathName().toLowerCase()).second || ++folders > maxFolders)
                continue;

            for (const auto& entry : juce::RangedDirectoryIterator (dir, false, "*",
                                                                     juce::File::findFilesAndDirectories | juce::File::ignoreHiddenFiles,
                                                                     juce::File::FollowSymlinks::no))
            {
                if (stopping.load())
                    return;

                const auto f = entry.getFile();

                if (entry.isDirectory())
                {
                    // A pasta Samples (os sons do sampler) fica fora da busca de faixas.
                    if (depth == 0 && f.getFileName().equalsIgnoreCase ("Samples"))
                        continue;

                    if (depth < maxDepth && ! f.isSymbolicLink() && ! skipFolder (f))
                        pending.push_back ({ f, depth + 1 });
                }
                else if (LibraryBrowser::isAudioFile (f))
                {
                    found (f);

                    if (++files >= maxFiles)
                        return;
                }
            }

            juce::Thread::sleep (1);       // uma folga para o disco a cada pasta
        }
    }

    void shutdown()
    {
        stopping.store (true);
    }

    void rebuild (const juce::File& root, std::function<void()> done)
    {
        auto& s = state();
        {
            const juce::ScopedLock sl (s.lock);

            // Lido do disco ha pouco (menos de 10 minutos): nao le de novo (o HD agradece).
            if (! s.busy && s.ready && s.root == root && s.builtAt != 0
                && juce::Time::getMillisecondCounter() - s.builtAt < 10u * 60u * 1000u)
            {
                if (done)
                    juce::MessageManager::callAsync (done);

                return;
            }

            if (done)
                s.waiting.push_back (std::move (done));

            if (s.busy)
                return;     // um de cada vez

            s.busy = true;
        }

        juce::Thread::launch (juce::Thread::Priority::background, [root]
        {
            const SlowLog::Background working ("montar o indice da biblioteca");

            // O indice da ultima vez ja vale enquanto o novo e montado.
            {
                bool needCache = false;
                {
                    auto& st = state();
                    const juce::ScopedLock sl (st.lock);
                    needCache = ! st.ready || st.root != root;
                }

                const auto cache = cacheFile();

                if (needCache && cache.existsAsFile())
                {
                    juce::StringArray lines;
                    cache.readLines (lines);

                    if (! lines.isEmpty() && lines[0] == root.getFullPathName())
                    {
                        std::vector<Item> items;
                        items.reserve ((size_t) lines.size());

                        for (int i = 1; i < lines.size(); ++i)
                            if (lines[i].isNotEmpty())
                            {
                                const juce::File f (lines[i]);
                                items.push_back ({ f, keyFor (f, root) });
                            }

                        publish (root, std::move (items), false);
                    }
                }
            }

            std::vector<Item> items;
            juce::StringArray paths { root.getFullPathName() };

            if (root.isDirectory())
                walk (root, [&] (const juce::File& f)
                {
                    items.push_back ({ f, keyFor (f, root) });
                    paths.add (f.getFullPathName());
                });

            std::sort (items.begin(), items.end(), [] (const Item& a, const Item& b)
                       { return a.file.getFileName().compareNatural (b.file.getFileName()) < 0; });

            cacheFile().replaceWithText (paths.joinIntoString ("\n"), false, false, "\n");
            publish (root, std::move (items), true);
        });
    }

    bool ready()
    {
        auto& s = state();
        const juce::ScopedLock sl (s.lock);
        return s.ready && s.root == Settings::musicFolder();
    }

    juce::Array<juce::File> search (const juce::String& text, int maxResults)
    {
        juce::Array<juce::File> found;
        const auto wanted = normalise (text);

        if (wanted.isEmpty())
            return found;

        auto& s = state();
        const juce::ScopedLock sl (s.lock);

        for (auto& item : s.items)
        {
            if (item.key.contains (wanted))
            {
                found.add (item.file);

                if (found.size() >= maxResults)
                    break;
            }
        }

        return found;
    }

    bool waitUntilReady (int timeoutMs)
    {
        const auto end = juce::Time::getMillisecondCounter() + (juce::uint32) timeoutMs;

        while (juce::Time::getMillisecondCounter() < end)
        {
            {
                auto& s = state();
                const juce::ScopedLock sl (s.lock);

                if (s.ready && ! s.busy)
                    return true;
            }

            juce::Thread::sleep (10);
        }

        return false;
    }
}

//==============================================================================
// Os dois paineis
//==============================================================================
bool LibraryBrowser::isAudioFile (const juce::File& f)
{
    return f.hasFileExtension ("mp3;wav;flac;ogg;aif;aiff;m4a;aac;mp4;wma");
}

void LibraryBrowser::ensureScanned()
{
    // Se a pasta padrao mudou em Config, recomeca nela.
    const auto newRoot = Settings::musicFolder();

    if (scanned && newRoot == root)
        return;

    const bool firstTime = ! scanned;

    // A primeira vez usa o que a leitura em segundo plano (ou a lista guardada) ja trouxe (beta8).
    if (! firstTime || newRoot != root)
        subfolderCache.clear();

    root = newRoot;
    scanned = true;
    searching = false;
    searchInRequests = false;
    currentPane = folders;
    openFolders = Settings::libraryOpenFolders();
    if (firstTime)
        requests = Settings::libraryRequests();

    {
        // Scope fino: so aparece no lentidao.txt se este pedaco for o demorado. O registro do DJ
        // mostrou "ler as pastas da Biblioteca: 4210 ms" sem dizer qual parte da leitura demorou.
        const SlowLog::Scope slow ("montar a arvore de pastas", 150.0);
        rebuildRows();
    }

    folderPos = defaultRow();      // a pasta padrao (antes dela: Pedidos e Meu Computador)

    // Volta para a pasta escolhida da ultima vez (primeiro na arvore da pasta padrao).
    if (firstTime)
    {
        int found = -1;

        for (size_t i = 0; i < rows.size(); ++i)
            if (! rows[i].requests && ! rows[i].stems && ! rows[i].computer && rows[i].dir.getFullPathName() == Settings::libraryFolder()
                 && (found < 0 || (rows[(size_t) found].underComputer && ! rows[i].underComputer)))
                found = (int) i;

        if (found >= 0)
            folderPos = found;
    }

    folderPos = juce::jlimit (0, (int) rows.size() - 1, folderPos);

    const SlowLog::Scope slow ("ler as faixas da pasta", 150.0);
    loadTracks();
}

//==============================================================================
// Leitura em segundo plano (beta8)
//==============================================================================
namespace
{
    juce::File arquivoDaBiblioteca()
    {
        return Settings::dataFolder().getChildFile ("biblioteca-cache.txt");
    }

    juce::Array<juce::File> ordena (juce::Array<juce::File> a)
    {
        std::sort (a.begin(), a.end(), [] (const juce::File& x, const juce::File& y)
                   { return x.getFileName().compareNatural (y.getFileName()) < 0; });
        return a;
    }

    class LeitorDePastas : public juce::Thread
    {
    public:
        using Mapa = std::map<juce::String, juce::Array<juce::File>>;

        LeitorDePastas (juce::File r, juce::StringArray abertas, juce::File ultima, bool computador,
                        std::function<void (Mapa, Mapa)> fim)
            : juce::Thread ("CAF-DJ biblioteca"), root (std::move (r)), open (std::move (abertas)),
              ultimaPasta (std::move (ultima)), computadorAberto (computador), terminou (std::move (fim))
        {
        }

        void run() override
        {
            const auto t0 = juce::Time::getMillisecondCounterHiRes();
            Mapa subs, arquivos;

            std::function<void (const juce::File&, int, bool)> add = [&] (const juce::File& dir, int level, bool underComputer)
            {
                if (threadShouldExit())
                    return;

                const auto filhas = ordena (dir.findChildFiles (juce::File::findDirectories | juce::File::ignoreHiddenFiles, false));
                subs[dir.getFullPathName()] = filhas;

                if ((level == 0 && ! underComputer) || open.contains (dir.getFullPathName()))
                    for (auto& f : filhas)
                        add (f, level + 1, underComputer);
            };

            if (computadorAberto)
            {
                juce::Array<juce::File> roots, prontas;
                juce::File::findFileSystemRoots (roots);

                for (auto& d : roots)
                    if (! (d.isOnCDRomDrive() && ! d.exists()) && d.isDirectory())
                        prontas.add (d);

                subs["::meu-computador"] = prontas;

                for (auto& d : prontas)
                    add (d, 1, true);
            }

            add (root, 0, false);

            if (ultimaPasta.isDirectory() && ! threadShouldExit())
            {
                juce::Array<juce::File> faixas;

                for (auto& f : ordena (ultimaPasta.findChildFiles (juce::File::findFiles | juce::File::ignoreHiddenFiles, false)))
                    if (LibraryBrowser::isAudioFile (f))
                        faixas.add (f);

                arquivos[ultimaPasta.getFullPathName()] = faixas;
            }

            if (threadShouldExit())
                return;

            SlowLog::noteEvent ("biblioteca lida em segundo plano: " + juce::String (subs.size()) + " pastas em "
                                + juce::String (juce::roundToInt (juce::Time::getMillisecondCounterHiRes() - t0)) + " ms");
            terminou (std::move (subs), std::move (arquivos));
        }

    private:
        const juce::File root;
        const juce::StringArray open;
        const juce::File ultimaPasta;
        const bool computadorAberto;
        std::function<void (Mapa, Mapa)> terminou;
    };
}

LibraryBrowser::~LibraryBrowser()
{
    vivo->store (false);

    if (leitor != nullptr)
        leitor->stopThread (3000);
}

void LibraryBrowser::comecaLeitura()
{
    if (leitor != nullptr)
        return;

    // A lista da ultima vez: a Biblioteca abre na hora, mesmo no HD antigo.
    pronta = carregaCache();

    const auto abertas = Settings::libraryOpenFolders();
    auto sinal = vivo;

    leitor = std::make_unique<LeitorDePastas> (Settings::musicFolder(), abertas, juce::File (Settings::libraryFolder()),
                                               abertas.contains ("::meu-computador"),
        [this, sinal] (Mapa subs, Mapa arquivos)
        {
            juce::MessageManager::callAsync ([this, sinal, s = std::move (subs), a = std::move (arquivos)]() mutable
            {
                if (sinal->load())
                    aplicaLeitura (std::move (s), std::move (a));
            });
        });
    leitor->startThread (juce::Thread::Priority::low);
}

void LibraryBrowser::aplicaLeitura (Mapa subs, Mapa arquivos)
{
    // Ja leu outra pasta padrao no meio do caminho: esta leitura nao vale mais.
    if (scanned && root != Settings::musicFolder())
        return;

    bool mudou = ! pronta;

    for (auto& [pasta, filhas] : subs)
    {
        auto it = subfolderCache.find (pasta);

        if (it == subfolderCache.end() || it->second != filhas)
            mudou = true;

        subfolderCache[pasta] = filhas;
    }

    // O que veio da lista guardada e a leitura nao conferiu (pastas fechadas): le de novo quando abrir.
    for (auto& pasta : doArquivo)
        if (subs.find (pasta) == subs.end())
            subfolderCache.erase (pasta);

    doArquivo.clear();

    for (auto& [pasta, faixas] : arquivos)
    {
        if (scanned && tracksOf.getFullPathName() == pasta && ! tracksAreRequests && ! tracksAreStems && ! searching)
        {
            // A pasta ja esta na tela: atualiza a lista mantendo a faixa escolhida.
            if (trackList != faixas)
            {
                const auto escolhida = trackList[trackPos];
                trackList = faixas;
                trackPos = juce::jmax (0, trackList.indexOf (escolhida));
                mudou = true;
            }
        }
        else
        {
            filesCache[pasta] = faixas;
        }
    }

    pronta = true;
    gravaCache();

    if (mudou && scanned)
        rebuildRows();

    if (mudou && onLeituraPronta)
        onLeituraPronta();
}

bool LibraryBrowser::carregaCache()
{
    juce::StringArray linhas;
    linhas.addLines (arquivoDaBiblioteca().loadFileAsString());

    if (linhas.size() < 2 || linhas[0] != "CAF-DJ biblioteca 1"
        || linhas[1] != "R\t" + Settings::musicFolder().getFullPathName())
        return false;

    for (int i = 2; i < linhas.size(); ++i)
    {
        auto partes = juce::StringArray::fromTokens (linhas[i], "\t", {});

        if (partes.size() < 2)
            continue;

        juce::Array<juce::File> lista;

        for (int k = 2; k < partes.size(); ++k)
            if (juce::File::isAbsolutePath (partes[k]))
                lista.add (juce::File (partes[k]));

        if (partes[0] == "D")
        {
            subfolderCache[partes[1]] = lista;
            doArquivo.add (partes[1]);
        }
        else if (partes[0] == "F")
            filesCache[partes[1]] = lista;
    }

    return ! subfolderCache.empty();
}

void LibraryBrowser::gravaCache()
{
    juce::String texto;
    texto << "CAF-DJ biblioteca 1\n" << "R\t" << Settings::musicFolder().getFullPathName() << "\n";

    auto linha = [&texto] (const char* tipo, const juce::String& pasta, const juce::Array<juce::File>& lista)
    {
        texto << tipo << "\t" << pasta;

        for (auto& f : lista)
            texto << "\t" << f.getFullPathName();

        texto << "\n";
    };

    for (auto& [pasta, filhas] : subfolderCache)
        linha ("D", pasta, filhas);

    // As faixas da pasta da ultima vez (a que abre primeiro).
    const auto ultima = Settings::libraryFolder();

    if (auto it = filesCache.find (ultima); it != filesCache.end())
        linha ("F", ultima, it->second);
    else if (tracksOf.getFullPathName() == ultima && ! tracksAreRequests && ! tracksAreStems && ! searching)
        linha ("F", ultima, trackList);

    Settings::dataFolder().createDirectory();
    arquivoDaBiblioteca().replaceWithText (texto, false, false, "\n");
}

juce::Array<juce::File> LibraryBrowser::subfoldersOf (const juce::File& dir)
{
    const auto key = dir.getFullPathName();

    if (auto it = subfolderCache.find (key); it != subfolderCache.end())
        return it->second;

    const SlowLog::Scope slow ("ler as subpastas de " + dir.getFullPathName(), 150.0);
    auto found = dir.findChildFiles (juce::File::findDirectories | juce::File::ignoreHiddenFiles, false);
    std::sort (found.begin(), found.end(), [] (const juce::File& a, const juce::File& b)
               { return a.getFileName().compareNatural (b.getFileName()) < 0; });
    subfolderCache[key] = found;
    return found;
}

namespace
{
    // Chave de Meu Computador na lista de pastas abertas (nao e um caminho de verdade).
    const juce::String computerKey = "::meu-computador";
}

juce::Array<juce::File> LibraryBrowser::drives()
{
    // Uma unidade de rede caida ou um leitor de cartao vazio pode levar segundos para responder.
    const SlowLog::Scope slow ("ver as unidades do computador", 150.0);
    juce::Array<juce::File> roots, ready;
    juce::File::findFileSystemRoots (roots);

    for (auto& d : roots)
    {
        // CD sem disco, leitor de cartao vazio: nao aparecem.
        if (d.isOnCDRomDrive() && ! d.exists())
            continue;

        if (d.isDirectory())
            ready.add (d);
    }

    return ready;
}

int LibraryBrowser::defaultRow() const
{
    for (size_t i = 0; i < rows.size(); ++i)
        if (rows[i].level == 0 && ! rows[i].requests && ! rows[i].stems && ! rows[i].computer)
            return (int) i;

    return juce::jmax (0, (int) rows.size() - 1);
}

void LibraryBrowser::rebuildRows()
{
    const auto old = rows.empty() ? FolderRow() : rows[(size_t) juce::jlimit (0, (int) rows.size() - 1, folderPos)];
    const bool wasRequests = ! rows.empty() && old.requests;
    const bool wasStems = ! rows.empty() && old.stems;
    const bool wasComputer = ! rows.empty() && old.computer;
    const auto selected = rows.empty() || wasRequests || wasStems || wasComputer ? juce::File() : old.dir;
    rows.clear();

    // Pedidos: sempre a primeira linha, para chegar rapido (Home).
    FolderRow requestsRow;
    requestsRow.requests = true;
    rows.push_back (requestsRow);

    // Meus Stems: logo depois de Pedidos (decisao do DJ, 02/12).
    FolderRow stemsRow;
    stemsRow.stems = true;
    rows.push_back (stemsRow);

    std::function<void (const juce::File&, int, bool)> add = [&] (const juce::File& dir, int level, bool underComputer)
    {
        const auto children = subfoldersOf (dir);
        // A pasta padrao fica sempre aberta; as outras, como o DJ deixou.
        const bool open = (level == 0 && ! underComputer) || openFolders.contains (dir.getFullPathName());
        FolderRow row { dir, level, open, ! children.isEmpty() };
        row.underComputer = underComputer;
        rows.push_back (row);

        if (open)
            for (auto& child : children)
                add (child, level + 1, underComputer);
    };

    // Meu Computador: depois de Pedidos e Meus Stems; aberto, mostra as unidades (C:, D:...).
    FolderRow computerRow;
    computerRow.computer = true;
    computerRow.open = openFolders.contains (computerKey);
    computerRow.hasSubfolders = true;
    rows.push_back (computerRow);

    if (computerRow.open)
    {
        // As unidades sao lidas uma vez (uma unidade de rede caida pode demorar para responder).
        if (subfolderCache.find (computerKey) == subfolderCache.end())
            subfolderCache[computerKey] = drives();

        for (auto& d : subfolderCache[computerKey])
            add (d, 1, true);
    }

    add (root, 0, false);

    // Volta para a mesma linha (a mesma pasta, do mesmo lado: padrao ou Meu Computador).
    if (selected != juce::File())
    {
        int found = -1;

        for (size_t i = 0; i < rows.size(); ++i)
            if (rows[i].dir == selected && ! rows[i].computer && ! rows[i].requests && ! rows[i].stems
                 && (found < 0 || (rows[i].underComputer == old.underComputer && rows[(size_t) found].underComputer != old.underComputer)))
                found = (int) i;

        if (found >= 0)
            folderPos = found;
    }

    if (wasRequests)
        folderPos = 0;

    if (wasStems)
        folderPos = 1;

    if (wasComputer)
        folderPos = 2;

    folderPos = juce::jlimit (0, (int) rows.size() - 1, folderPos);
}

bool LibraryBrowser::showingRequests()
{
    ensureScanned();
    return ! rows.empty() && rows[(size_t) folderPos].requests;
}

bool LibraryBrowser::showingStems()
{
    ensureScanned();
    return ! rows.empty() && rows[(size_t) folderPos].stems;
}

namespace
{
    /** Meus Stems: as prontas e, depois, as da fila (a que esta sendo preparada primeiro). */
    juce::Array<juce::File> listaMeusStems()
    {
        auto lista = Stems::Guardados::faixas();

        if (auto& esperando = Stems::ligacao().esperando)
            for (auto& f : esperando())
                lista.addIfNotAlreadyThere (f);

        return lista;
    }
}

int LibraryBrowser::stemsCount()
{
    return listaMeusStems().size();
}

void LibraryBrowser::stemsChanged()
{
    if (! scanned || ! showingStems() || searching)
        return;

    // Refaz a lista, ficando na mesma faixa.
    const auto antes = trackList[trackPos];
    tracksAreStems = false;
    loadTracks();
    const int achou = trackList.indexOf (antes);
    trackPos = achou >= 0 ? achou : juce::jlimit (0, juce::jmax (0, trackList.size() - 1), trackPos);
    changed();
}

juce::String LibraryBrowser::addRequest (const juce::File& f)
{
    ensureScanned();

    if (! f.existsAsFile())
        return tr (Txt::LibChooseTrackPane);

    if (requests.contains (f.getFullPathName()))
        return tr (Txt::RequestAlready);

    requests.add (f.getFullPathName());
    Settings::setLibraryRequests (requests);

    // Pedidos na tela: a lista ja mostra a nova (sem mudar a faixa escolhida).
    if (showingRequests() && ! searching)
    {
        trackList.add (f);
        changed();
    }

    return tr (Txt::RequestAdded);
}

juce::String LibraryBrowser::removeSelectedRequest()
{
    ensureScanned();

    // Com uma busca na tela, o Delete so tira de Pedidos se a busca foi feita dentro de Pedidos:
    // o resultado de uma busca na biblioteca inteira nao e a lista de pedidos.
    if (! showingRequests() || currentPane != tracks || trackList.isEmpty() || (searching && ! searchInRequests))
        return {};

    const auto f = trackList[trackPos];
    requests.removeString (f.getFullPathName());
    Settings::setLibraryRequests (requests);
    trackList.remove (trackPos);
    trackPos = juce::jlimit (0, juce::jmax (0, trackList.size() - 1), trackPos);
    changed();

    const auto removed = tr (Txt::RequestRemoved, f.getFileNameWithoutExtension());

    return trackList.isEmpty() ? removed + " " + tr (Txt::LibTracksEmpty, tr (Txt::RequestsName))
                               : removed + " " + trackName (trackPos);
}

void LibraryBrowser::loadTracks()
{
    if (searching)
        return;

    if (showingStems())
    {
        // Meus Stems: as prontas, na ordem em que ficaram prontas, e depois as da fila.
        if (tracksAreStems)
            return;

        tracksAreStems = true;
        tracksAreRequests = false;
        tracksOf = juce::File();
        trackList = listaMeusStems();
        trackPos = 0;
        return;
    }

    tracksAreStems = false;

    if (showingRequests())
    {
        // Pedidos: na ordem em que foram pedidas. Arquivo que sumiu sai da lista.
        if (tracksAreRequests && ! trackList.isEmpty())
            return;

        tracksAreRequests = true;
        tracksOf = juce::File();
        trackList.clearQuick();
        trackPos = 0;
        juce::StringArray kept;

        for (auto& path : requests)
        {
            juce::File f (path);

            if (f.existsAsFile())
            {
                trackList.add (f);
                kept.add (path);
            }
        }

        if (kept != requests)
        {
            requests = kept;
            Settings::setLibraryRequests (requests);
        }

        return;
    }

    const auto dir = folder();

    if (showingComputer())
    {
        // Meu Computador nao tem faixas: so as unidades.
        tracksAreRequests = tracksAreStems = false;
        tracksOf = juce::File();
        trackList.clearQuick();
        trackPos = 0;
        return;
    }

    if (dir == tracksOf && ! trackList.isEmpty() && ! tracksAreRequests)
        return;

    tracksAreRequests = tracksAreStems = false;
    tracksOf = dir;
    trackList.clearQuick();
    trackPos = 0;

    // Ja lidas em segundo plano (beta8): usa uma vez; da proxima vez que entrar, le de novo.
    if (auto it = filesCache.find (dir.getFullPathName()); it != filesCache.end())
    {
        trackList = it->second;
        filesCache.erase (it);
        ordemDaPasta();
        aplicaOrdem();
        return;
    }

    auto files = dir.findChildFiles (juce::File::findFiles | juce::File::ignoreHiddenFiles, false);
    std::sort (files.begin(), files.end(), [] (const juce::File& a, const juce::File& b)
               { return a.getFileName().compareNatural (b.getFileName()) < 0; });

    for (auto& f : files)
        if (isAudioFile (f))
            trackList.add (f);

    ordemDaPasta();
    aplicaOrdem();
}

// ----- Ordem: a ordem da lista de faixas (0.82) -----
namespace
{
    /** Artista, titulo, ano e tom das tags de cada faixa, lidos em segundo plano (0.82, parte 2) e guardados em
        tags-biblioteca.xml: ler as tags de uma pasta inteira pela janela travaria num HD. Vale enquanto o
        arquivo tiver o mesmo tamanho e a mesma data. */
    struct TagsDaLista
    {
        struct Dados { juce::int64 tamanho = 0, data = 0; juce::String artista, titulo, tom; int ano = 0; };

        std::mutex trava;
        std::map<juce::String, Dados> mapa;
        bool carregado = false;
        std::deque<juce::File> fila;
        std::vector<std::function<void()>> avisos;
        bool lendo = false;
        int geracao = 0;

        static TagsDaLista& get()
        {
            static auto* t = new TagsDaLista();     // nunca destruida: a thread de leitura pode terminar depois
            return *t;
        }

        juce::File arquivo() const { return Settings::dataFolder().getChildFile ("tags-biblioteca.xml"); }

        void carrega()      // com a trava
        {
            if (carregado)
                return;

            carregado = true;

            if (auto xml = juce::parseXML (arquivo()))
                for (auto* e : xml->getChildIterator())
                {
                    Dados d;
                    d.tamanho = e->getStringAttribute ("s").getLargeIntValue();
                    d.data = e->getStringAttribute ("d").getLargeIntValue();
                    d.artista = e->getStringAttribute ("a");
                    d.titulo = e->getStringAttribute ("t");
                    d.tom = e->getStringAttribute ("k");
                    d.ano = e->getIntAttribute ("y");
                    mapa[e->getStringAttribute ("p")] = d;
                }
        }

        bool pega (const juce::File& f, Dados& out, bool conferirDisco = true)
        {
            std::lock_guard<std::mutex> l (trava);
            carrega();
            auto it = mapa.find (f.getFullPathName());

            if (it == mapa.end())
                return false;

            if (conferirDisco && (f.getSize() != it->second.tamanho
                                  || f.getLastModificationTime().toMilliseconds() != it->second.data))
                return false;

            out = it->second;
            return true;
        }

        static Dados le (const juce::File& f)
        {
            Dados d;
            d.tamanho = f.getSize();
            d.data = f.getLastModificationTime().toMilliseconds();
            TagsArquivo::Campos c;

            if (TagsArquivo::formatoSuportado (f) && TagsArquivo::ler (f, c))
            {
                d.artista = c.artista.trim();
                d.titulo = c.titulo.trim();
                d.tom = c.tom.trim();
                d.ano = c.ano;
            }

            return d;       // sem tags tambem fica guardado: nao le de novo a cada vez
        }

        void grava()        // monta o XML com a trava; o disco fica com a fila
        {
            juce::XmlElement raiz ("TAGS");
            {
                std::lock_guard<std::mutex> l (trava);

                for (auto& [p, d] : mapa)
                {
                    auto* e = raiz.createNewChildElement ("F");
                    e->setAttribute ("p", p);
                    e->setAttribute ("s", juce::String (d.tamanho));
                    e->setAttribute ("d", juce::String (d.data));
                    if (d.artista.isNotEmpty()) e->setAttribute ("a", d.artista);
                    if (d.titulo.isNotEmpty())  e->setAttribute ("t", d.titulo);
                    if (d.tom.isNotEmpty())     e->setAttribute ("k", d.tom);
                    if (d.ano > 0)              e->setAttribute ("y", d.ano);
                }
            }

            const auto texto = raiz.toString();
            const auto destino = arquivo();
            EscritaFundo::depois ([texto, destino] { destino.replaceWithText (texto); });
        }

        /** Le as que faltam numa thread so; quem pediu e avisado na janela quando terminar. */
        void pede (const juce::Array<juce::File>& faltam, std::function<void()> aviso)
        {
            bool comecar = false;
            {
                std::lock_guard<std::mutex> l (trava);

                for (auto& f : faltam)
                    fila.push_back (f);

                avisos.push_back (std::move (aviso));
                comecar = ! lendo;
                lendo = true;
            }

            if (! comecar)
                return;

            std::thread ([this]
            {
                for (;;)
                {
                    juce::File f;
                    {
                        std::lock_guard<std::mutex> l (trava);

                        if (fila.empty())
                            break;

                        f = fila.front();
                        fila.pop_front();
                    }

                    const auto d = le (f);
                    std::lock_guard<std::mutex> l (trava);
                    mapa[f.getFullPathName()] = d;
                }

                grava();
                std::vector<std::function<void()>> quem;
                {
                    std::lock_guard<std::mutex> l (trava);
                    quem.swap (avisos);
                    lendo = false;
                }

                for (auto& a : quem)
                    if (a)
                        juce::MessageManager::callAsync (a);
            }).detach();
        }

        void leAgora (const juce::Array<juce::File>& faixas)
        {
            for (auto& f : faixas)
            {
                const auto d = le (f);
                std::lock_guard<std::mutex> l (trava);
                carrega();
                mapa[f.getFullPathName()] = d;
            }

            grava();
        }
    };

    /** Numero da roda Camelot (1 a 12) * 2, mais 1 no maior (B): 8A = 16, 8B = 17. -1 sem tom. */
    int camelot (const juce::String& tom, int semitons = 0)
    {
        int nota = 0;
        bool menor = false;

        if (! Tags::keyNote (tom, nota, menor))
            return -1;

        const int maior = ((nota + semitons + (menor ? 3 : 0)) % 12 + 12) % 12;     // o maior relativo
        const int numero = (7 * maior % 12 + 7) % 12 + 1;                           // C = 8, G = 9...
        return numero * 2 + (menor ? 0 : 1);
    }

    /** 0 = mesmo tom; 1 = vizinho na roda (numero +-1 na mesma letra, ou o relativo); 2 = longe. */
    int distanciaCamelot (int a, int b)
    {
        if (a < 0 || b < 0)
            return 3;

        const int na = a / 2, nb = b / 2;
        const bool mesmaLetra = (a % 2) == (b % 2);
        const int passo = std::min ((na - nb + 12) % 12, (nb - na + 12) % 12);

        if (passo == 0 && mesmaLetra)  return 0;
        if (passo == 0 || (passo == 1 && mesmaLetra)) return 1;
        return 2;
    }

    /** O quanto o BPM se afasta do de referencia, aceitando a metade e o dobro (como no mixar). */
    double distanciaBpm (double bpm, double ref)
    {
        if (bpm <= 0.0 || ref <= 0.0)
            return 1.0e9;

        double melhor = 1.0e9;

        for (double f : { 0.5, 1.0, 2.0 })
            melhor = std::min (melhor, std::abs (std::log (bpm * f / ref)));

        return melhor;
    }
}

int LibraryBrowser::ordemDoConfig()         { return Settings::libraryOrder(); }
bool LibraryBrowser::invertidaDoConfig()    { return Settings::libraryOrderReversed(); }

bool LibraryBrowser::tagsGuardadas (const juce::File& f, juce::String& artista, juce::String& titulo, int& ano, juce::String& tom)
{
    TagsDaLista::Dados d;

    if (! TagsDaLista::get().pega (f, d, false))
        return false;

    artista = d.artista;
    titulo = d.titulo;
    ano = d.ano;
    tom = d.tom;
    return true;
}

bool LibraryBrowser::lendoTags()
{
    auto& t = TagsDaLista::get();
    std::lock_guard<std::mutex> l (t.trava);
    return t.lendo;
}

void LibraryBrowser::leTagsAgora (const juce::Array<juce::File>& faixas)
{
    TagsDaLista::get().leAgora (faixas);
}

bool LibraryBrowser::podeOrdenar()
{
    ensureScanned();
    return searching ? ! searchInRequests : ! (showingRequests() || showingStems() || showingComputer());
}

void LibraryBrowser::ordemDaPasta()
{
    // "Lembrar a ordem de cada pasta" (guia Avisos, 0.82): cada pasta com a sua; sem ordem guardada, por nome.
    if (! Settings::libraryOrderPerFolder())
    {
        ordemAtual = Settings::libraryOrder();
        invertida = Settings::libraryOrderReversed();
        return;
    }

    ordemAtual = porNome;
    invertida = false;
    const auto caminho = tracksOf.getFullPathName();

    for (auto& linha : Settings::libraryFolderOrders())
    {
        auto partes = juce::StringArray::fromTokens (linha, "|", {});

        if (partes.size() >= 3 && partes.strings.getLast() == caminho)
        {
            ordemAtual = juce::jlimit (0, 6, partes[0].getIntValue());
            invertida = partes[1] == "1";
            return;
        }
    }
}

void LibraryBrowser::guardaOrdem()
{
    if (! Settings::libraryOrderPerFolder() || searching || tracksOf == juce::File())
    {
        Settings::setLibraryOrder (ordemAtual);
        Settings::setLibraryOrderReversed (invertida);
        return;
    }

    const auto caminho = tracksOf.getFullPathName();
    auto lista = Settings::libraryFolderOrders();

    for (int i = lista.size(); --i >= 0;)
        if (lista[i].endsWith ("|" + caminho))
            lista.remove (i);

    if (ordemAtual != porNome || invertida)
        lista.add (juce::String (ordemAtual) + "|" + (invertida ? "1" : "0") + "|" + caminho);

    Settings::setLibraryFolderOrders (lista);
}

int LibraryBrowser::aplicaOrdem()
{
    if (trackList.size() < 2)
        return 0;

    struct Item { juce::File f; double chave1 = 0.0, chave2 = 0.0; juce::String texto; bool conhecida = true; };
    std::vector<Item> itens;
    itens.reserve ((size_t) trackList.size());

    double refBpm = 0.0;
    juce::String refTom;
    int refSemitons = 0;
    int refCamelot = -1;
    int ordem = ordemAtual;

    if (ordem == porCombina)
    {
        if (deckNoAr && deckNoAr (refBpm, refTom, refSemitons))
            refCamelot = camelot (refTom, refSemitons);
        else
            ordem = porNome;    // nenhum deck tocando: fica a ordem por nome
    }

    auto& tags = TagsDaLista::get();
    juce::Array<juce::File> faltam;
    const bool usaTags = ordem == porArtista || ordem == porTitulo || ordem == porAno || ordem == porTom || ordem == porCombina;

    for (auto& f : trackList)
    {
        Item it;
        it.f = f;
        TagsDaLista::Dados d;
        bool temTags = false;

        if (usaTags)
        {
            temTags = tags.pega (f, d);

            if (! temTags)
                faltam.add (f);
        }

        // O tom: o da analise do CAF-DJ; sem ela, o da tag (Mixed In Key, rekordbox...).
        auto tomDe = [&] { auto k = KeyDetect::cached (f); return k.isNotEmpty() ? k : d.tom; };

        if (ordem == porBpm || ordem == porCombina)
        {
            TrackBeats b;
            const bool temBpm = Beats::load (f, b) && b.known();

            if (ordem == porBpm)
            {
                it.chave1 = temBpm ? b.bpm : 0.0;
                it.conhecida = temBpm;
            }
            else
            {
                const int c = camelot (tomDe());
                it.chave1 = (double) distanciaCamelot (c, refCamelot);
                it.chave2 = temBpm ? distanciaBpm (b.bpm, refBpm) : 1.0e9;
                it.conhecida = temBpm || c >= 0;
            }
        }
        else if (ordem == porTom)
        {
            const int c = camelot (tomDe());
            it.chave1 = (double) c;
            it.conhecida = c >= 0;
        }
        else if (ordem == porArtista || ordem == porTitulo)
        {
            it.texto = ordem == porArtista ? d.artista : d.titulo;
            it.conhecida = it.texto.isNotEmpty();
        }
        else if (ordem == porAno)
        {
            it.chave1 = (double) d.ano;
            it.conhecida = d.ano > 0;
        }

        itens.push_back (std::move (it));
    }

    const auto porNomeMenor = [] (const Item& a, const Item& b)
        { return a.f.getFileName().compareNatural (b.f.getFileName()) < 0; };

    std::stable_sort (itens.begin(), itens.end(), [&] (const Item& a, const Item& b)
    {
        // As faixas sem o dado vao para o fim, em ordem de nome (o "Analisar pasta" ou as tags resolvem).
        if (a.conhecida != b.conhecida)
            return a.conhecida;

        if (ordem == porNome || ! a.conhecida)
            return porNomeMenor (a, b);

        if (ordem == porArtista || ordem == porTitulo)
        {
            const int c = a.texto.compareNatural (b.texto);     // sem diferenca de maiusculas
            return c != 0 ? c < 0 : porNomeMenor (a, b);
        }

        if (a.chave1 != b.chave1)
            return a.chave1 < b.chave1;

        if (a.chave2 != b.chave2)
            return a.chave2 < b.chave2;

        return porNomeMenor (a, b);
    });

    // Inverter: so as que tem o dado; as sem ele continuam no fim.
    if (invertida)
    {
        const auto fimConhecidas = std::find_if (itens.begin(), itens.end(), [] (const Item& i) { return ! i.conhecida; });
        std::reverse (itens.begin(), fimConhecidas);
    }

    trackList.clearQuick();

    for (auto& i : itens)
        trackList.add (i.f);

    // Tags que faltam: le em segundo plano e reordena quando chegarem (a janela nao espera o disco).
    if (! faltam.isEmpty())
    {
        std::weak_ptr<std::atomic<bool>> ainda = vivo;
        tags.pede (faltam, [this, ainda] { if (auto v = ainda.lock(); v && v->load()) reordena(); });
    }

    return faltam.size();
}

void LibraryBrowser::reordena()
{
    const auto escolhida = trackList[trackPos];
    aplicaOrdem();
    trackPos = juce::jmax (0, trackList.indexOf (escolhida));

    if (onOrdemMudou)
        onOrdemMudou();
}

juce::String LibraryBrowser::ordenar (int nova)
{
    ensureScanned();
    nova = juce::jlimit (0, 6, nova);

    double bpm = 0.0;
    juce::String tom;
    int semitons = 0;

    if (nova == porCombina && ! (deckNoAr && deckNoAr (bpm, tom, semitons)))
        return tr (Txt::OrdemSemDeckNoAr);

    ordemAtual = nova;
    guardaOrdem();

    const auto escolhida = trackList[trackPos];
    const int faltam = aplicaOrdem();
    trackPos = juce::jmax (0, trackList.indexOf (escolhida));
    changed();

    static const Txt nomes[7] = { Txt::OrdemNome, Txt::OrdemBpm, Txt::OrdemTom, Txt::OrdemCombina,
                                  Txt::OrdemArtista, Txt::OrdemTitulo, Txt::OrdemAno };
    auto fala = tr (Txt::OrdenadoPor, tr (nomes[nova]));

    if (faltam > 0)
        fala << ". " << tr (Txt::LendoTagsDasFaixas, faltam);

    return fala;
}

juce::String LibraryBrowser::inverterOrdem()
{
    ensureScanned();
    invertida = ! invertida;
    guardaOrdem();

    const auto escolhida = trackList[trackPos];
    aplicaOrdem();
    trackPos = juce::jmax (0, trackList.indexOf (escolhida));
    changed();
    return tr (invertida ? Txt::OrdemInvertidaFala : Txt::OrdemNormalFala);
}

bool LibraryPanel::letraDeAtalho (juce::juce_wchar letra)
{
    // As mesmas letras do switch de MainComponent::keyPressed (Deck A: Q W D S A; Deck B: P O J K L;
    // crossfader: G H C). Mudou la, muda aqui (o teste "Busca por letra: os atalhos dos decks ganham" confere).
    return juce::String ("qwdsapojklghc").containsChar (juce::CharacterFunctions::toLowerCase (letra));
}

int LibraryBrowser::proximaComLetra (juce::juce_wchar letra) const
{
    const auto alvo = juce::CharacterFunctions::toUpperCase (letra);
    const int n = trackList.size();

    for (int k = 1; k <= n; ++k)
    {
        const int i = (trackPos + k) % n;
        const auto nome = trackList[i].getFileName();

        if (nome.isNotEmpty() && juce::CharacterFunctions::toUpperCase (nome[0]) == alvo)
            return i;
    }

    return -1;
}

void LibraryBrowser::remember()
{
    Settings::setLibraryOpenFolders (openFolders);

    if (! showingRequests() && ! showingStems() && ! showingComputer())
        Settings::setLibraryFolder (folder().getFullPathName());
}

juce::String LibraryBrowser::folderText (int i, bool withLevel)
{
    if (rows.empty())
        return tr (Txt::EmptyFolder, root.getFullPathName());

    const auto& r = rows[(size_t) juce::jlimit (0, (int) rows.size() - 1, i)];

    if (r.requests)
    {
        lastSpokenLevel = 0;
        return tr (Txt::RequestsRow, requests.size());
    }

    if (r.stems)
    {
        lastSpokenLevel = 0;
        return tr (Txt::StemsRow, stemsCount());
    }

    if (r.computer)
    {
        lastSpokenLevel = 0;
        return tr (r.open ? Txt::ComputerOpen : Txt::ComputerClosed);
    }

    auto name = r.dir.getFileName();

    if (name.isEmpty())
    {
        // Unidade inteira: "C:, Disco local".
        name = r.dir.getFullPathName().trimCharactersAtEnd ("\\/");
        const auto label = r.dir.getVolumeLabel().trim();

        if (label.isNotEmpty())
            name << ", " << label;
    }

    juce::String text = name;

    if (r.hasSubfolders && r.level > 0)
        text = tr (Txt::LibRow, name, tr (r.open ? Txt::LibStateOpen : Txt::LibStateClosed));

    // O nivel so e falado quando muda (como o NVDA numa arvore).
    if (withLevel && r.level != lastSpokenLevel)
    {
        if (r.level > 0)
            text << ", " << tr (Txt::LibLevel, r.level);

        lastSpokenLevel = r.level;
    }

    return text;
}

void LibraryBrowser::setFolderIndex (int i)
{
    ensureScanned();
    const int before = folderPos;
    folderPos = juce::jlimit (0, juce::jmax (0, (int) rows.size() - 1), i);

    // Escolher outra pasta encerra a busca: o painel de faixas passa a mostrar a pasta nova. Antes a
    // busca continuava, e o resultado aparecia como se fosse a pasta escolhida - em Pedidos, as faixas
    // achadas se misturavam com os pedidos ate o DJ limpar a busca (relato de 23/11).
    if (searching && folderPos != before)
    {
        searching = false;
        searchInRequests = false;
        searchText.clear();
        tracksOf = juce::File();
        tracksAreRequests = tracksAreStems = false;
        loadTracks();
        changed();
        return;
    }

    if (! searching)
        loadTracks();
}

void LibraryBrowser::setTrackIndex (int i)
{
    ensureScanned();
    trackPos = juce::jlimit (0, juce::jmax (0, trackList.size() - 1), i);
}

juce::String LibraryBrowser::describeCurrent()
{
    ensureScanned();

    if (currentPane == folders)
        return folderText (folderPos, true);

    if (trackList.isEmpty())
        return searching ? tr (Txt::LibSearchNone, searchText)
                         : tr (Txt::LibTracksEmpty, showingRequests() ? tr (Txt::RequestsName)
                                                    : showingStems() ? tr (Txt::StemsName)
                                                    : showingComputer() ? tr (Txt::ComputerName) : folder().getFileName());

    return trackLabel (trackPos);
}

juce::String LibraryBrowser::trackLabel (int i) const
{
    // So o BPM ja guardado (a leitura e da memoria, nada de disco): analisar ou ler as tags de cada
    // faixa enquanto o DJ passa pelas setas pesaria no HD. Faixa nunca carregada: so o nome.
    juce::String s = trackName (i);
    TrackBeats b;

    if (juce::isPositiveAndBelow (i, trackList.size()) && Beats::load (trackList[i], b) && b.known())
        s << ", " << Beats::bpmText (b.bpm);

    // O tom (guia Avisos, 0.82; desmarcado no comeco): da analise do CAF-DJ ou das tags ja lidas, sem disco.
    if (Settings::speakKeyInList() && juce::isPositiveAndBelow (i, trackList.size()))
    {
        auto k = KeyDetect::cached (trackList[i]);
        juce::String artista, titulo, tom;
        int ano = 0;

        if (k.isEmpty() && tagsGuardadas (trackList[i], artista, titulo, ano, tom))
            k = tom;

        if (const auto falado = Tags::keyForSpeech (k); falado.isNotEmpty())
            s << ", " << falado;
    }

    // Meus Stems: as que ainda nao estao prontas dizem "na fila" ou "preparando, 40 por cento".
    if (tracksAreStems && juce::isPositiveAndBelow (i, trackList.size()))
        if (auto& estado = Stems::ligacao().estado)
            if (const auto e = estado (trackList[i]); e.isNotEmpty())
                s = tr (Txt::StemsComEstado, s, e);

    return s;
}

juce::String LibraryBrowser::describePane()
{
    ensureScanned();

    if (currentPane == folders)
    {
        lastSpokenLevel = -1;
        return tr (Txt::LibFoldersPane, folderText (folderPos, true));
    }

    if (trackList.isEmpty())
        return describeCurrent();

    if (searching)
        return trackList.size() == 1 ? tr (Txt::LibSearchOne, trackLabel (trackPos))
                                     : tr (Txt::LibSearchResults, trackList.size(), trackLabel (trackPos));

    return Settings::speakFolderCount() ? tr (Txt::LibTracksPane, trackList.size(), trackLabel (trackPos))
                                        : tr (Txt::LibTracksPaneShort, trackLabel (trackPos));
}

juce::String LibraryBrowser::move (int delta)
{
    ensureScanned();

    if (currentPane == folders)
    {
        setFolderIndex (folderPos + delta);
        changed();
        return folderText (folderPos, true);
    }

    if (trackList.isEmpty())
        return describeCurrent();

    trackPos = juce::jlimit (0, trackList.size() - 1, trackPos + delta);
    changed();
    return trackLabel (trackPos);
}

juce::String LibraryBrowser::enter()
{
    ensureScanned();

    if (currentPane == tracks)
        return trackList.isEmpty() ? describeCurrent() : tr (Txt::TrackChosen, trackName (trackPos));

    if (rows.empty())
        return describeCurrent();

    auto& r = rows[(size_t) folderPos];

    // Pasta sem subpastas: Enter (ou apertar o BROWSE) ja vai para as faixas dela.
    if (! r.hasSubfolders)
        return trackList.isEmpty() ? tr (Txt::LibTracksEmpty, r.requests ? tr (Txt::RequestsName)
                                                            : r.stems ? tr (Txt::StemsName) : r.dir.getFileName())
                                   : goToPane (tracks);

    if (r.level == 0 && ! r.computer)
        return tr (Txt::AlreadyTop, folderText (folderPos, false));     // a pasta padrao fica sempre aberta

    const bool isComputer = r.computer;     // r deixa de valer depois do rebuildRows
    const auto path = r.computer ? computerKey : r.dir.getFullPathName();
    const bool opening = ! r.open;
    const auto name = r.computer ? tr (Txt::ComputerName)
                    : r.dir.getFileName().isNotEmpty() ? r.dir.getFileName()
                    : r.dir.getFullPathName().trimCharactersAtEnd ("\\/");

    if (isComputer)
        subfolderCache.erase (computerKey);     // ao abrir, le as unidades de novo (pendrive recem-ligado)

    if (opening)
        openFolders.addIfNotAlreadyThere (path);
    else
        openFolders.removeString (path);

    rebuildRows();
    remember();
    changed();

    if (isComputer)
    {
        const int units = (int) subfolderCache[computerKey].size();
        return ! opening ? tr (Txt::ComputerClosed)
             : ! Settings::speakFolderCount() ? tr (Txt::ComputerOpen)
             : units == 1 ? tr (Txt::ComputerOpenedOne) : tr (Txt::ComputerOpenedMany, units);
    }

    if (! opening)
        return tr (Txt::LibClosed, name);

    // A caixa do Config (numero de itens) vale tambem para as subpastas.
    if (! Settings::speakFolderCount())
        return tr (Txt::LibRow, name, tr (Txt::LibStateOpen));

    const int count = subfoldersOf (rows[(size_t) folderPos].dir).size();
    return count == 1 ? tr (Txt::LibOpenedOne, name) : tr (Txt::LibOpenedMany, name, count);
}

juce::String LibraryBrowser::closeFolder()
{
    ensureScanned();

    if (currentPane != folders || rows.empty())
        return describeCurrent();

    // A propria pasta, se estiver aberta; senao, a pasta de cima (e o cursor vai para ela).
    int target = folderPos;

    if (! (rows[(size_t) target].open && (rows[(size_t) target].level > 0 || rows[(size_t) target].computer)))
    {
        const int level = rows[(size_t) folderPos].level;
        target = -1;

        for (int i = folderPos - 1; i >= 0; --i)
            if (rows[(size_t) i].level < level)
            {
                target = i;
                break;
            }

        if (target < 0 || (rows[(size_t) target].level == 0 && ! rows[(size_t) target].computer))
            return tr (Txt::AlreadyTop, folderText (folderPos, false));
    }

    if (rows[(size_t) target].computer)
    {
        openFolders.removeString (computerKey);
        setFolderIndex (target);
        rebuildRows();
        remember();
        changed();
        return tr (Txt::ComputerClosed);
    }

    const auto& t = rows[(size_t) target];
    const auto name = t.dir.getFileName().isNotEmpty() ? t.dir.getFileName() : t.dir.getFullPathName().trimCharactersAtEnd ("\\/");
    openFolders.removeString (t.dir.getFullPathName());
    setFolderIndex (target);
    rebuildRows();
    remember();
    changed();
    return tr (Txt::LibClosed, name);
}

juce::String LibraryBrowser::closeAll()
{
    ensureScanned();
    openFolders.clear();
    currentPane = folders;
    rebuildRows();
    setFolderIndex (defaultRow());      // a pasta padrao (antes dela: Pedidos e Meu Computador)
    remember();
    changed();
    return tr (Txt::LibAllClosed);
}

juce::String LibraryBrowser::up()
{
    ensureScanned();

    if (currentPane == tracks)
        return goToPane (folders);

    if (rows.empty())
        return describeCurrent();

    // Na pasta padrao, Backspace vai para Meu Computador; dali nao sobe mais. Pedidos e uma lista a parte,
    // fora das pastas do Windows: fica onde esta.
    if (rows[(size_t) folderPos].computer || rows[(size_t) folderPos].requests || rows[(size_t) folderPos].stems)
        return tr (Txt::AlreadyTop, folderText (folderPos, false));

    if (rows[(size_t) folderPos].level == 0)
    {
        setFolderIndex (2);     // Meu Computador (depois de Pedidos e Meus Stems)
        changed();
        return folderText (folderPos, true);
    }

    const int level = rows[(size_t) folderPos].level;

    for (int i = folderPos - 1; i >= 0; --i)
    {
        if (rows[(size_t) i].level < level)
        {
            setFolderIndex (i);
            changed();
            return folderText (folderPos, true);
        }
    }

    return describeCurrent();
}

juce::String LibraryBrowser::makeDefault()
{
    ensureScanned();

    if (rows.empty() || showingRequests() || showingStems() || showingComputer())
        return tr (Txt::ChooseFolderForDefault);

    const auto dir = folder();

    if (dir == root)
        return tr (Txt::AlreadyDefault, dir.getFileName().isNotEmpty() ? dir.getFileName() : dir.getFullPathName());

    // A nova pasta padrao comeca com a arvore fechada; Meu Computador tambem fecha (missao cumprida).
    Settings::setMusicFolder (dir);
    Settings::setLibraryFolder (dir.getFullPathName());
    openFolders.clear();
    Settings::setLibraryOpenFolders (openFolders);
    scanned = false;
    rows.clear();
    tracksOf = juce::File();
    ensureScanned();
    currentPane = folders;
    changed();
    return tr (Txt::DefaultFolder, dir.getFullPathName());
}

juce::String LibraryBrowser::goToPane (Pane p)
{
    ensureScanned();
    currentPane = p;
    remember();
    changed();
    return describePane();
}

juce::String LibraryBrowser::switchPane()
{
    return goToPane (currentPane == folders ? tracks : folders);
}

juce::File LibraryBrowser::searchScope()
{
    ensureScanned();

    if (rows.empty() || showingRequests() || showingStems() || showingComputer())
        return {};

    // Opcao B, escolhida pelo DJ (23/11): no painel de pastas, a busca vale para a pasta escolhida e
    // as de dentro dela (anos70 com as subpastas). Na pasta padrao, a biblioteca inteira, como antes.
    const auto dir = folder();
    return dir.isAChildOf (root) ? dir : juce::File();
}

juce::String LibraryBrowser::search (const juce::String& text, bool everywhere, const juce::File& within)
{
    ensureScanned();
    const auto wanted = text.trim();

    if (wanted.isEmpty())
        return clearSearch();

    juce::Array<juce::File> found;

    if (everywhere)
    {
        if (! LibraryIndex::ready())
        {
            LibraryIndex::rebuild (root);
            return tr (Txt::LibIndexBuilding);
        }

        if (within == juce::File())
        {
            found = LibraryIndex::search (wanted);
        }
        else
        {
            // Procura no indice inteiro e fica com o que esta dentro da pasta (o limite de 500 vale
            // depois de filtrar, senao as faixas de outras pastas tomariam o lugar das desta).
            for (auto& f : LibraryIndex::search (wanted, 1000000))
            {
                if (f.isAChildOf (within))
                {
                    found.add (f);

                    if (found.size() >= 500)
                        break;
                }
            }
        }
    }
    else
    {
        // So as faixas da pasta escolhida.
        const auto previous = searching;
        searching = false;
        tracksOf = juce::File();
        tracksAreRequests = tracksAreStems = false;
        loadTracks();
        searching = previous;
        const auto key = LibraryIndex::normalise (wanted);

        for (auto& f : trackList)
            if (LibraryIndex::normalise (f.getFileNameWithoutExtension()).contains (key))
                found.add (f);
    }

    searchInRequests = ! everywhere && showingRequests();
    searching = true;
    searchText = wanted;
    trackList = found;

    if (ordemAtual != porNome || invertida)     // na ordem por nome, a busca fica na ordem dela
        aplicaOrdem();

    trackPos = 0;
    currentPane = tracks;
    changed();
    return describePane();
}

juce::String LibraryBrowser::clearSearch()
{
    ensureScanned();
    searching = false;
    searchInRequests = false;
    searchText.clear();
    tracksOf = juce::File();
    tracksAreRequests = tracksAreStems = false;
    loadTracks();
    changed();
    return tr (Txt::LibSearchCleared, describePane());
}

juce::File LibraryBrowser::selectedTrack()
{
    ensureScanned();

    if (currentPane != tracks || ! juce::isPositiveAndBelow (trackPos, trackList.size()))
        return {};

    return trackList[trackPos];
}

//==============================================================================
// Janela Biblioteca (F5)
//==============================================================================
LibraryPanel::PaneList::PaneList (LibraryPanel& o, LibraryBrowser::Pane p)
    : juce::ListBox ({}, nullptr), owner (o), which (p)
{
    setModel (this);
    setRowHeight (30);
    setColour (juce::ListBox::backgroundColourId, Tema::fundoCtrl);
    setColour (juce::ListBox::outlineColourId, Tema::linha);
    setOutlineThickness (1);
}

int LibraryPanel::PaneList::getNumRows()
{
    if (! owner.active)
        return 0;       // ainda sem ler as pastas (o CAF-DJ acabou de abrir)

    return which == LibraryBrowser::folders ? owner.browser.folderCount() : owner.browser.trackCount();
}

juce::String LibraryPanel::PaneList::getNameForRow (int row)
{
    if (which == LibraryBrowser::tracks)
        return owner.browser.trackLabel (row);

    const auto& r = owner.browser.folderRow (row);

    if (r.requests)
        return tr (Txt::RequestsRow, owner.browser.requestCount());

    if (r.stems)
        return tr (Txt::StemsRow, owner.browser.stemsCount());

    return r.dir.getFileName().isNotEmpty() ? r.dir.getFileName() : r.dir.getFullPathName();
}

void LibraryPanel::PaneList::deleteKeyPressed (int)
{
    // Delete em Pedidos: tira da lista, sem apagar o arquivo (a ListBox recebe o Delete primeiro).
    if (which == LibraryBrowser::tracks && owner.browser.showingRequests())
    {
        owner.say (owner.browser.removeSelectedRequest());
        owner.syncFromBrowser();
    }
}

namespace
{
    /** Um pedaco de uma linha da biblioteca na tela: o texto, onde ele fica e a fonte. O desenho e a
        caixinha do mouse (beta2) usam a mesma conta, para a caixa sair exatamente quando o texto
        foi cortado com reticencias. */
    struct Celula
    {
        juce::String text;
        juce::Rectangle<int> area;
        juce::Font font { juce::FontOptions (17.0f) };
    };

    /** "Artista - Musica" vira as duas colunas. Sem o " - " no nome, tudo fica em Musica. */
    std::pair<juce::String, juce::String> artistaEMusica (const juce::String& nome)
    {
        if (nome.contains (" - "))
            return { nome.upToFirstOccurrenceOf (" - ", false, false).trim(),
                     nome.fromFirstOccurrenceOf (" - ", false, false).trim() };

        return { {}, nome };
    }
}

juce::Array<juce::Rectangle<int>> LibraryPanel::colunasDasFaixas (juce::Rectangle<int> linha)
{
    // Artista 40%, Musica o resto, BPM 70 pontos (o "122,8" cabe com folga).
    linha.removeFromLeft (10);
    linha.removeFromRight (10);
    auto bpm = linha.removeFromRight (70);
    auto artista = linha.removeFromLeft (linha.getWidth() * 4 / 9);
    artista.removeFromRight (10);
    return { artista, linha, bpm };
}

static juce::Array<Celula> celulas (LibraryBrowser& browser, LibraryBrowser::Pane which, const juce::String& nome,
                                    int row, juce::Rectangle<int> linha)
{
    juce::Array<Celula> c;

    if (which == LibraryBrowser::folders)
    {
        const auto& r = browser.folderRow (row);
        Celula p;
        p.text = nome;

        if (r.hasSubfolders && r.level > 0)
            p.text = (r.open ? "- " : "+ ") + p.text;

        const int x = 10 + r.level * 20;
        p.area = linha.withTrimmedLeft (x).withTrimmedRight (10);
        p.font = juce::Font (juce::FontOptions (17.0f, juce::Font::bold));
        c.add (p);
        return c;
    }

    // Faixas: tres colunas (beta2). O NVDA continua lendo a linha inteira (getNameForRow).
    const auto f = browser.trackAt (row);
    const auto partes = artistaEMusica (f.getFileNameWithoutExtension());
    TrackBeats b;
    const auto bpm = Beats::load (f, b) && b.known() ? Beats::bpmText (b.bpm).upToFirstOccurrenceOf (" ", false, false)
                                                     : juce::String();
    const auto col = LibraryPanel::colunasDasFaixas (linha);
    c.add ({ partes.first, col[0] });
    c.add ({ partes.second, col[1] });
    c.add ({ bpm, col[2] });
    return c;
}

void LibraryPanel::PaneList::paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool selected)
{
    if (! juce::isPositiveAndBelow (row, getNumRows()))
        return;

    if (selected)
        g.fillAll (Tema::selecao);

    g.setColour (Tema::gelo);

    for (auto& c : celulas (owner.browser, which, getNameForRow (row), row, { 0, 0, width, height }))
    {
        g.setFont (c.font);
        g.drawText (c.text, c.area, juce::Justification::centredLeft, true);
    }
}

juce::String LibraryPanel::PaneList::dicaEm (juce::Point<int> ponto)
{
    // So para quem enxerga: o leitor de tela ja recebe a linha inteira (getNameForRow).
    const int row = getRowContainingPosition (ponto.x, ponto.y);

    if (! juce::isPositiveAndBelow (row, getNumRows()))
        return {};

    const auto linha = juce::Rectangle<int> (0, 0, getVisibleRowWidth(), getRowHeight());

    for (auto& c : celulas (owner.browser, which, getNameForRow (row), row, linha))
        if (ponto.x >= c.area.getX() && ponto.x < c.area.getRight())
            return DicaDoMouse::naoCabe (c.font, c.text, c.area.getWidth()) ? c.text : juce::String();

    return {};
}

juce::var LibraryPanel::PaneList::getDragSourceDescription (const juce::SparseSet<int>& rows)
{
    if (which != LibraryBrowser::tracks || rows.isEmpty() || ! juce::isPositiveAndBelow (rows[0], getNumRows()))
        return {};

    return "cafdj-faixa:" + owner.browser.trackAt (rows[0]).getFullPathName();
}

void LibraryPanel::PaneList::selectedRowsChanged (int row)
{
    if (owner.quiet || row < 0)
        return;

    auto& b = owner.browser;

    if (which == LibraryBrowser::folders)
    {
        b.setFolderIndex (row);
        const juce::ScopedValueSetter<bool> q (owner.quiet, true);
        owner.trackList.updateContent();
        owner.trackList.selectRow (b.trackIndex());
        owner.trackList.repaint();
        owner.folderLabel.setText (b.folder().getFullPathName(), juce::dontSendNotification);
    }
    else
    {
        b.setTrackIndex (row);
    }

    owner.say (b.describeCurrent());
}

void LibraryPanel::PaneList::returnKeyPressed (int)
{
    // Shift+Enter: fecha a pasta; duas vezes rapido (meio segundo), fecha todas.
    if (juce::ModifierKeys::currentModifiers.isShiftDown() && which == LibraryBrowser::folders)
    {
        const auto now = juce::Time::getMillisecondCounterHiRes();
        const bool twice = now - owner.lastShiftEnterMs < 500.0;
        owner.lastShiftEnterMs = twice ? 0.0 : now;
        owner.say (twice ? owner.browser.closeAll() : owner.browser.closeFolder());
        owner.syncFromBrowser();
        return;
    }

    owner.say (owner.browser.enter());
    owner.syncFromBrowser();
}

void LibraryPanel::PaneList::listBoxItemClicked (int row, const juce::MouseEvent& e)
{
    if (! e.mods.isPopupMenu() || row < 0)
        return;

    selectRow (row);
    abrirMenu();
}

bool LibraryPanel::PaneList::keyStateChanged (bool isKeyDown)
{
   #if JUCE_WINDOWS
    // 0x5D = VK_APPS; o 0x10000 diz ao JUCE que e um codigo de tecla do Windows, nao a letra "]".
    const bool agora = juce::KeyPress::isKeyCurrentlyDown (0x5D | 0x10000);

    if (agora && ! aplicacaoApertada && isKeyDown && ! menuAberto)
    {
        aplicacaoApertada = true;
        abrirMenu();
        return true;
    }

    aplicacaoApertada = agora;
   #else
    juce::ignoreUnused (isKeyDown);
   #endif
    return false;
}

void LibraryPanel::PaneList::confirmarApagar (const juce::File& faixa, bool daFila)
{
    if (faixa == juce::File())
        return;

    const auto pergunta = tr (daFila ? Txt::StemsApagarFilaPergunta : Txt::StemsApagarPergunta, faixa.getFileNameWithoutExtension());
    juce::PopupMenu menu;
    menu.addSectionHeader (pergunta);
    menu.addItem (1, tr (Txt::StemsApagarCancelar));
    menu.addItem (2, tr (Txt::StemsApagarSim));

    auto area = getRowPosition (juce::jmax (0, getSelectedRow()), true);
    auto opcoes = juce::PopupMenu::Options().withTargetComponent (this)
                      .withTargetScreenArea (localAreaToGlobal (area));

    juce::Component::SafePointer<PaneList> eu (this);
    menuAberto = true;
    owner.say (pergunta);

    menu.showMenuAsync (opcoes, [eu, faixa, daFila] (int escolha)
    {
        if (eu == nullptr)
            return;

        eu->menuAberto = false;

        if (escolha == 2)
        {
            if (daFila)
            {
                if (auto& tirar = Stems::ligacao().tirarDaFila)
                    eu->owner.say (tirar (faixa));
            }
            else if (auto& apagar = Stems::ligacao().apagar)
            {
                eu->owner.say (apagar (faixa));
            }

            eu->owner.browser.stemsChanged();
            eu->owner.syncFromBrowser();
        }
        else
        {
            eu->owner.say (tr (daFila ? Txt::StemsApagarFilaCancelado : Txt::StemsApagarCancelado));
        }

        if (eu != nullptr)
            eu->grabKeyboardFocus();
    });

    nomeiaMenu();   // tambem prende o Tab no menu
}

namespace
{
    // 0.75-beta2 (teste do DJ, 04/12): com o menu aberto, quem recebe as teclas e a janelinha do menu.
    // Ela nao usa o Tab e o devolvia, e o foco ia para os decks (Play, Cue...). Agora o Tab e o
    // Shift+Tab ficam no menu, como as setas para os lados.
    struct TabPresoNoMenu : juce::KeyListener
    {
        bool keyPressed (const juce::KeyPress& k, juce::Component*) override
        {
            return k.isKeyCode (juce::KeyPress::tabKey);
        }
    };

    TabPresoNoMenu tabPresoNoMenu;
}

// Todo menu e submenu, ao nascer: o nome "Menu" e o Tab preso nele (0.82; antes so a janela principal do menu,
// depois de aberta, e o submenu Ordem falava "CAF-DJ, Teste").
void prepararJanelaDeMenu (juce::Component& janela)
{
    janela.setName (tr (Txt::LibMenuTitulo));
    janela.setTitle (tr (Txt::LibMenuTitulo));
    janela.removeKeyListener (&tabPresoNoMenu);
    janela.addKeyListener (&tabPresoNoMenu);
}

void LibraryPanel::PaneList::nomeiaMenu()
{
    // O menu e uma janelinha sem nome: o NVDA falava o nome do programa. Agora diz "Menu" (beta8).
    for (int i = juce::Desktop::getInstance().getNumComponents(); --i >= 0;)
        if (auto* c = juce::Desktop::getInstance().getComponent (i))
            if (auto* h = c->getAccessibilityHandler())
                if (h->getRole() == juce::AccessibilityRole::popupMenu)
                {
                    c->setName (tr (Txt::LibMenuTitulo));
                    c->setTitle (tr (Txt::LibMenuTitulo));
                    c->removeKeyListener (&tabPresoNoMenu);
                    c->addKeyListener (&tabPresoNoMenu);
                }
}

void LibraryPanel::PaneList::abrirMenu()
{
    auto& b = owner.browser;

    if (b.pane() != which)
        owner.focusPane (which, false);

    juce::PopupMenu menu;

    if (which == LibraryBrowser::tracks)
    {
        if (b.selectedTrack() == juce::File())
        {
            owner.say (tr (Txt::LibMenuVazio));
            return;
        }

        menu.addItem (2, b.showingRequests() ? tr (Txt::LibMenuTirarPedidos) : tr (Txt::LibMenuMandarPedidos));

        // A opcao dos stems conforme a faixa (0.75, pedido do DJ de 03/12): em Meus Stems nao fazia
        // sentido "Preparar stems" numa faixa que ja tem ou que ja esta na fila.
        const auto faixa = b.selectedTrack();
        auto& estado = Stems::ligacao().estado;

        if (Stems::Guardados::voz (faixa) != juce::File())
            menu.addItem (4, tr (Txt::LibMenuApagarStems));
        else if (estado && estado (faixa).isNotEmpty())
            menu.addItem (5, tr (Txt::LibMenuApagarFila));
        else
            menu.addItem (1, tr (Txt::LibMenuPrepararStems));

        // 0.77 (decisao do DJ, 09/12): BPM, tom e volume antes de carregar no deck.
        menu.addItem (6, tr (Txt::LibMenuAnalisarFaixa));

        // 0.80 (decisao do DJ, 10/12): o editor de tags abre so por aqui.
        if (TagsArquivo::formatoSuportado (faixa))
            menu.addItem (8, tr (Txt::LibMenuEditarTags));

        // 0.82 (decisoes do DJ, 06/12 e 22/12): o submenu Ordem. A ordem atual vem marcada. O id e 20 + a ordem.
        if (b.podeOrdenar())
        {
            juce::PopupMenu ordem;
            const std::pair<int, Txt> itens[] = {
                { LibraryBrowser::porNome, Txt::MenuOrdemNome },     { LibraryBrowser::porArtista, Txt::MenuOrdemArtista },
                { LibraryBrowser::porTitulo, Txt::MenuOrdemTitulo }, { LibraryBrowser::porBpm, Txt::MenuOrdemBpm },
                { LibraryBrowser::porTom, Txt::MenuOrdemTom },       { LibraryBrowser::porAno, Txt::MenuOrdemAno },
                { LibraryBrowser::porCombina, Txt::MenuOrdemCombina } };

            for (auto& [o, t] : itens)
                ordem.addItem (20 + o, tr (t), true, b.ordem() == o);

            ordem.addItem (27, tr (Txt::MenuOrdemInverter), true, b.ordemInvertida());
            menu.addSubMenu (tr (Txt::LibMenuExibicao), ordem);
        }
    }
    else
    {
        if (b.showingRequests() || b.showingStems() || b.showingComputer())
        {
            owner.say (tr (Txt::LibMenuVazio));
            return;
        }

        menu.addItem (3, tr (Txt::LibMenuPrepararPasta));
        menu.addItem (7, tr (Txt::LibMenuAnalisarPasta));
    }

    // O menu abre em cima da linha escolhida (pelo teclado o mouse pode estar em qualquer lugar).
    auto area = getRowPosition (juce::jmax (0, getSelectedRow()), true);
    auto opcoes = juce::PopupMenu::Options().withTargetComponent (this)
                      .withTargetScreenArea (localAreaToGlobal (area));

    juce::Component::SafePointer<PaneList> eu (this);
    menuAberto = true;

    menu.showMenuAsync (opcoes, [eu] (int escolha)
    {
        if (eu != nullptr)
            eu->menuAberto = false;

        if (eu == nullptr || escolha == 0)
        {
            if (eu != nullptr)
                eu->grabKeyboardFocus();
            return;
        }

        auto& dono = eu->owner;
        auto& br = dono.browser;

        if (escolha == 1)
        {
            const auto f = br.selectedTrack();

            if (f != juce::File())
                if (auto& pedir = Stems::ligacao().pedir)
                    dono.say (pedir (f));

            br.stemsChanged();
        }
        else if (escolha == 2)
        {
            if (br.showingRequests())
                dono.say (br.removeSelectedRequest());
            else
            {
                const auto f = br.selectedTrack();
                dono.say (f == juce::File() ? tr (Txt::LibChooseTrackPane) : br.addRequest (f));
            }
        }
        else if (escolha == 3)
        {
            dono.prepararPasta();
        }
        else if (escolha >= 20 && escolha <= 27)
        {
            const auto fala = escolha == 27 ? br.inverterOrdem() : br.ordenar (escolha - 20);
            dono.trackList.updateContent();
            dono.syncFromBrowser();
            dono.say (fala);
        }
        else if (escolha == 6)
        {
            const auto f = br.selectedTrack();

            if (f != juce::File())
                if (auto& analisar = AnaliseLigacao::ligacao().faixa)
                    dono.say (analisar (f));
        }
        else if (escolha == 8)
        {
            const auto f = br.selectedTrack();

            if (f != juce::File())
            {
                // A janela fecha (Salvar, Cancelar ou Esc) e o foco volta para a lista.
                juce::Component::SafePointer<PaneList> lista (eu.getComponent());
                EditorTags::abrir (f, &dono, [lista] (const juce::String& fala)
                {
                    juce::MessageManager::callAsync ([lista, fala]
                    {
                        if (lista != nullptr)
                            lista->grabKeyboardFocus();

                        // Depois de o NVDA ler a lista, sem cortar a leitura dela.
                        if (fala.isNotEmpty())
                            Queda::depois (400, "Biblioteca: fala depois do editor de tags", [fala] { announce (fala, false); });
                    });
                });
            }

            return;
        }
        else if (escolha == 7)
        {
            if (auto& analisar = AnaliseLigacao::ligacao().pasta)
                dono.say (analisar (br.folder()));
        }
        else if (escolha == 5)
        {
            // Confirmar antes (pedido do DJ, 03/12), como no "Apagar stems".
            eu->confirmarApagar (br.selectedTrack(), true);
            return;
        }
        else if (escolha == 4)
        {
            // Confirmar antes (decisao do DJ, 03/12): um segundo menu, com Cancelar primeiro.
            const auto f = br.selectedTrack();
            eu->confirmarApagar (f, false);
            return;
        }

        dono.syncFromBrowser();

        if (eu != nullptr)
            eu->grabKeyboardFocus();
    });

    nomeiaMenu();
}

void LibraryPanel::prepararPasta()
{
    const auto dir = browser.folder();
    auto files = dir.findChildFiles (juce::File::findFiles | juce::File::ignoreHiddenFiles, false);
    std::sort (files.begin(), files.end(), [] (const juce::File& a, const juce::File& b)
               { return a.getFileName().compareNatural (b.getFileName()) < 0; });

    int quantas = 0;
    auto& pedir = Stems::ligacao().pedir;

    for (auto& f : files)
        if (LibraryBrowser::isAudioFile (f) && pedir)
        {
            // Quem ja tem stems ou ja esta na fila nao conta (o Fila::pedir nao repete).
            auto& estado = Stems::ligacao().estado;
            const bool antes = Stems::Guardados::tem (f) || (estado && estado (f).isNotEmpty());
            pedir (f);

            if (! antes)
                ++quantas;
        }

    browser.stemsChanged();
    say (quantas == 0 ? tr (Txt::LibPastaSemFaixas) : tr (Txt::LibPastaNaFila, juce::String (quantas)));
}

bool LibraryPanel::PaneList::keyPressed (const juce::KeyPress& key)
{
    // Com o menu aberto, o JUCE repassa as setas para os lados de volta para a lista (pensado para
    // barras de menu). O DJ se perdia entre os paineis (02/12;
    // na beta7 esta conferencia ficou depois das setas e nao valia): o foco fica preso no menu.
    if (menuAberto)
        return true;

    const bool plain = ! key.getModifiers().isAnyModifierKeyDown();

    // Setas direita e esquerda: de um painel para o outro, como no VirtualDJ com o MallMuzik.
    if (plain && key.isKeyCode (juce::KeyPress::rightKey) && which == LibraryBrowser::folders)
    {
        owner.focusPane (LibraryBrowser::tracks, true);
        return true;
    }

    if (plain && key.isKeyCode (juce::KeyPress::leftKey) && which == LibraryBrowser::tracks)
    {
        owner.focusPane (LibraryBrowser::folders, true);
        return true;
    }

    if (plain && (key.isKeyCode (juce::KeyPress::rightKey) || key.isKeyCode (juce::KeyPress::leftKey)))
    {
        owner.say (owner.browser.describeCurrent());     // ja esta na ponta: so repete onde esta
        return true;
    }

    if (key.isKeyCode (juce::KeyPress::backspaceKey))
    {
        const auto before = owner.browser.pane();
        owner.say (owner.browser.up());
        owner.syncFromBrowser();

        if (owner.browser.pane() != before)
            owner.focusPane (owner.browser.pane(), false);

        return true;
    }

    // Menu de contexto (beta6, decisao do DJ de 02/12): Shift+F10 (a tecla de Aplicacao chega pelo
    // keyStateChanged).
    if (key.isKeyCode (juce::KeyPress::F10Key) && key.getModifiers().isShiftDown()
          && ! key.getModifiers().isCtrlDown() && ! key.getModifiers().isAltDown())
    {
        abrirMenu();
        return true;
    }

    // Ctrl+Shift+F nas faixas: a faixa escolhida vai para a Fila dos stems, sem carregar no deck
    // (beta6; na beta5 era Ctrl+Shift+S, o mesmo do Deck A, e o DJ achou que era o deck - 02/12).
    // Para preparar varias de uma vez, de madrugada. O Ctrl+Shift+S continua sendo so do Deck A.
    if (which == LibraryBrowser::tracks && key.getModifiers().isCtrlDown() && key.getModifiers().isShiftDown()
         && ! key.getModifiers().isAltDown() && juce::CharacterFunctions::toUpperCase ((juce::juce_wchar) key.getKeyCode()) == 'F')
    {
        const auto f = owner.browser.selectedTrack();

        if (f != juce::File())
            if (auto& pedir = Stems::ligacao().pedir)
                owner.say (pedir (f));

        owner.browser.stemsChanged();
        owner.syncFromBrowser();
        return true;
    }

    // Esc com uma busca na tela: limpa a busca (sem fechar a janela).
    if (key.isKeyCode (juce::KeyPress::escapeKey) && owner.browser.isSearching())
    {
        owner.cancelSearch();
        return true;
    }

    // Ctrl+Page Up e Ctrl+Page Down sao as paginas do sampler: a lista nao pode "roubar" (0.75;
    // o ListBox anda pelas faixas com Page Down sem olhar o Ctrl).
    if (key.getModifiers().isCtrlDown()
        && (key.isKeyCode (juce::KeyPress::pageUpKey) || key.isKeyCode (juce::KeyPress::pageDownKey)))
        return false;

    // Busca por letra (0.82, decisao do DJ em 19/12): a proxima faixa, na ordem atual, cujo nome de arquivo
    // comeca com a letra ou o numero. As letras dos atalhos dos decks e do crossfader (MainComponent::keyPressed)
    // ficam com os atalhos: na 0.82-beta1/2 o Q na lista procurava faixa em vez de tocar o Deck A (DJ, 23/12:
    // "atalhos primeiro").
    if (which == LibraryBrowser::tracks && ! key.getModifiers().isAnyModifierKeyDown())     // Shift + letra: modos (F11)
    {
        const auto c = key.getTextCharacter();

        if (juce::CharacterFunctions::isLetterOrDigit (c) && ! LibraryPanel::letraDeAtalho (c))
        {
            const int alvo = owner.browser.proximaComLetra (c);

            if (alvo < 0)
                owner.say (tr (Txt::LetraSemFaixa, juce::String::charToString (juce::CharacterFunctions::toUpperCase (c))));
            else
                selectRow (alvo);

            return true;
        }
    }

    const int before = getSelectedRow();
    const bool handled = juce::ListBox::keyPressed (key);

    const bool nav = key.isKeyCode (juce::KeyPress::upKey) || key.isKeyCode (juce::KeyPress::downKey)
                  || key.isKeyCode (juce::KeyPress::homeKey) || key.isKeyCode (juce::KeyPress::endKey)
                  || key.isKeyCode (juce::KeyPress::pageUpKey) || key.isKeyCode (juce::KeyPress::pageDownKey);

    if (nav && getSelectedRow() == before)
        owner.say (owner.browser.describeCurrent());     // na ponta da lista: repete

    return handled;
}

void LibraryPanel::PaneList::focusGained (FocusChangeType cause)
{
    if (! owner.active)
        owner.activate();

    juce::ListBox::focusGained (cause);

    if (owner.quiet)
        return;

    if (owner.browser.pane() != which)
    {
        const juce::ScopedValueSetter<bool> q (owner.quiet, true);
        owner.browser.goToPane (which);
    }

    owner.say (owner.browser.describePane());
}

bool LibraryPanel::SearchBox::keyPressed (const juce::KeyPress& key)
{
    if (key.isKeyCode (juce::KeyPress::returnKey))
    {
        owner.runSearch();
        return true;
    }

    if (key.isKeyCode (juce::KeyPress::escapeKey))
    {
        owner.cancelSearch();
        return true;
    }

    return juce::TextEditor::keyPressed (key);
}

//==============================================================================
LibraryPanel::LibraryPanel (LibraryBrowser& b, std::function<void (int, const juce::File&)> loadToDeck,
                            std::function<bool (const juce::KeyPress&)> forwardKey, bool embeddedIn)
    : browser (b), loadCallback (std::move (loadToDeck)), forward (std::move (forwardKey)), embedded (embeddedIn), active (! embeddedIn)
{
    setTitle (tr (Txt::LibraryName));

    // Todo menu e submenu nasce com o nome "Menu" (0.82): o submenu Ordem falava o nome do programa.
    TemaLookAndFeel::aoNascerMenu() = [] (juce::Component& janela) { prepararJanelaDeMenu (janela); };

    // Ordem (0.82): as tags que faltavam chegaram e a lista foi reordenada; a faixa escolhida continua.
    browser.onOrdemMudou = [safe = juce::Component::SafePointer<LibraryPanel> (this)]
    {
        if (safe != nullptr && safe->active)
        {
            safe->trackList.updateContent();
            safe->syncFromBrowser();
        }
    };

    // Meus Stems: a lista sai na hora e a conferencia no disco termina depois (0.81-beta7).
    Stems::Guardados::quandoConferir ([safe = juce::Component::SafePointer<LibraryPanel> (this)]
    {
        if (safe != nullptr)
        {
            safe->browser.stemsChanged();
            safe->syncFromBrowser();
        }
    });

    // Na janela principal, o Tab passa por aqui como por um botao (entra no painel atual e sai).
    setFocusContainerType (embedded ? FocusContainerType::focusContainer : FocusContainerType::keyboardFocusContainer);

    if (embedded)
        forward = nullptr;      // as teclas sobem sozinhas para a janela principal

    // Beta8: a leitura em segundo plano terminou (ou trouxe mudancas): atualiza sem falar.
    if (embedded)
        browser.onLeituraPronta = [this]
        {
            if (active)
            {
                folderList.updateContent();
                trackList.updateContent();
                syncFromBrowser();
            }
            else if (esperandoLeitura)
            {
                activate();
            }
        };

    folderLabel.setFont (juce::FontOptions (18.0f, juce::Font::bold));
    folderLabel.setColour (juce::Label::textColourId, Tema::gelo);
    addAndMakeVisible (folderLabel);

    for (auto* l : { &foldersTitle, &tracksTitle, &searchLabel })
    {
        l->setFont (juce::FontOptions (16.0f, juce::Font::bold));
        l->setColour (juce::Label::textColourId, Tema::gelo);
        addAndMakeVisible (l);
    }

    foldersTitle.setText (tr (Txt::LibFoldersTitle), juce::dontSendNotification);
    tracksTitle.setText (tr (Txt::LibTracksTitle), juce::dontSendNotification);
    trackList.setTitle (tr (Txt::LibTracksTitle));
    folderList.setTitle (tr (Txt::LibFoldersTitle));
    addAndMakeVisible (folderList);
    addAndMakeVisible (trackList);

    searchLabel.setText (tr (Txt::LibSearchLabel), juce::dontSendNotification);
    searchLabel.attachToComponent (&searchBox, true);
    searchBox.setTitle (tr (Txt::LibSearchLabel));
    searchBox.setColour (juce::TextEditor::outlineColourId, Tema::linha);
    searchBox.setFont (juce::FontOptions (18.0f));
    addChildComponent (searchBox);
    searchLabel.setVisible (false);

    loadAButton.setButtonText (tr (Txt::LoadIntoA));
    loadAButton.setHelpText (tr (Txt::ShortcutOnly, "Ctrl+L"));
    loadAButton.onClick = [this] { load (0); };

    loadBButton.setButtonText (tr (Txt::LoadIntoB));
    loadBButton.setHelpText (tr (Txt::ShortcutOnly, "Alt+L"));
    loadBButton.onClick = [this] { load (1); };

    searchButton.setButtonText (tr (Txt::LibSearchButton));
    searchButton.onClick = [this] { openSearch(); };

    closeButton.setButtonText (tr (Txt::Apply));
    closeButton.getProperties().set ("principal", true);
    closeButton.onClick = [this] { closeParentDialog (*this); };

    int order = 1;
    folderList.setExplicitFocusOrder (order++);
    trackList.setExplicitFocusOrder (order++);
    searchBox.setExplicitFocusOrder (order++);

    for (auto* btn : { &loadAButton, &loadBButton, &searchButton, &closeButton })
    {
        btn->setColour (juce::TextButton::buttonColourId, Tema::botao);
        btn->setColour (juce::TextButton::textColourOffId, Tema::gelo);
        btn->setExplicitFocusOrder (order++);

        // Na janela principal os botoes sao so para o mouse (beta2): fora do Tab, porque Ctrl+L,
        // Alt+L e Ctrl+F fazem o mesmo pelo teclado.
        if (embedded)
        {
            TelaMouse::soMouse (*btn);

            if (btn != &closeButton)
                addAndMakeVisible (btn);
        }
        else
        {
            addAndMakeVisible (btn);
        }
    }

    if (embedded)
    {
        // Linhas um pouco mais baixas na janela principal: cabem mais faixas na parte de baixo.
        folderList.setRowHeight (26);
        trackList.setRowHeight (26);

        loadAButton.setButtonText (tr (Txt::MouseLoadA));
        loadBButton.setButtonText (tr (Txt::MouseLoadB));
        searchButton.setButtonText (tr (Txt::LibSearchLabel));

        dicaArrastar.setText (tr (Txt::MouseDragHint), juce::dontSendNotification);
        dicaArrastar.setColour (juce::Label::textColourId, Tema::amarelo);
        dicaArrastar.setFont (juce::FontOptions (13.0f));
        dicaArrastar.setAccessible (false);
        addAndMakeVisible (dicaArrastar);
    }

    // O BROWSE da controladora mexe nos mesmos paineis: a janela acompanha.
    browser.onChanged = [safe = juce::Component::SafePointer<LibraryPanel> (this)]
    {
        if (safe == nullptr)
            return;

        safe->active = true;        // o BROWSE ja leu as pastas
        safe->syncFromBrowser();

        // O Shift+BROWSE trocou de painel: o foco vai junto (sem falar de novo).
        auto* focused = juce::Component::getCurrentlyFocusedComponent();
        auto& wanted = safe->browser.pane() == LibraryBrowser::folders ? safe->folderList : safe->trackList;

        if ((focused == &safe->folderList || focused == &safe->trackList) && focused != &wanted)
            safe->focusPane (safe->browser.pane(), false);
    };

    if (active)
        syncFromBrowser();

    setSize (820, embedded ? 60 : 560);
}

void LibraryPanel::activate()
{
    if (active)
        return;

    // Beta8: as pastas ainda estao sendo lidas por tras (primeira vez, sem lista guardada). A
    // janela nao para: a Biblioteca aparece quando a leitura terminar.
    if (embedded && ! browser.leituraPronta())
    {
        esperandoLeitura = true;
        updateTabStops();       // o Tab ja para so no painel de pastas, como depois de ler

        if (hasFocusInside() && ! avisouLendo)
        {
            avisouLendo = true;
            say (tr (Txt::LibLendoPastas));
        }

        return;
    }

    const SlowLog::Scope slow ("ler as pastas da Biblioteca");
    active = true;
    syncFromBrowser();
}

bool LibraryPanel::hasFocusInside() const
{
    return folderList.hasKeyboardFocus (true) || trackList.hasKeyboardFocus (true) || searchBox.hasKeyboardFocus (true);
}

void LibraryPanel::updateTabStops()
{
    if (! embedded)
        return;

    // So o painel atual recebe o Tab; o outro se alcanca pelas setas.
    folderList.setWantsKeyboardFocus (browser.pane() == LibraryBrowser::folders);
    trackList.setWantsKeyboardFocus (browser.pane() == LibraryBrowser::tracks);
}

LibraryPanel::~LibraryPanel()
{
    if (embedded)
        browser.onLeituraPronta = nullptr;

    browser.onChanged = nullptr;
}

void LibraryPanel::say (const juce::String& text)
{
    if (text.isNotEmpty())
        announce (text);
}

void LibraryPanel::syncFromBrowser()
{
    const juce::ScopedValueSetter<bool> q (quiet, true);
    folderLabel.setText (browser.folder().getFullPathName(), juce::dontSendNotification);

    const auto tracksName = browser.isSearching() ? tr (Txt::LibSearchTitle, browser.trackCount()) : tr (Txt::LibTracksTitle);
    tracksTitle.setText (tracksName, juce::dontSendNotification);
    trackList.setTitle (tracksName);

    folderList.updateContent();
    trackList.updateContent();

    if (browser.folderCount() > 0)
    {
        folderList.selectRow (browser.folderIndex());
        folderList.scrollToEnsureRowIsOnscreen (browser.folderIndex());
    }

    if (browser.trackCount() > 0)
    {
        trackList.selectRow (browser.trackIndex());
        trackList.scrollToEnsureRowIsOnscreen (browser.trackIndex());
    }
    else
    {
        trackList.deselectAllRows();
    }

    folderList.repaint();
    trackList.repaint();

    if (! (folderList.hasKeyboardFocus (true) || trackList.hasKeyboardFocus (true)))
        updateTabStops();
}

void LibraryPanel::focusPane (LibraryBrowser::Pane p, bool speak)
{
    activate();

    {
        const juce::ScopedValueSetter<bool> q (quiet, true);

        if (browser.pane() != p)
            browser.goToPane (p);

        syncFromBrowser();
        auto& list = p == LibraryBrowser::folders ? folderList : trackList;
        list.setWantsKeyboardFocus (true);
        list.grabKeyboardFocus();
        updateTabStops();
    }

    if (speak)
        say (browser.describePane());
}

void LibraryPanel::focusFirst()
{
    // O titulo da janela ja fala o painel e o item atual.
    active = true;
    syncFromBrowser();
    const juce::ScopedValueSetter<bool> q (quiet, true);
    auto& list = browser.pane() == LibraryBrowser::folders ? folderList : trackList;
    list.setWantsKeyboardFocus (true);
    list.grabKeyboardFocus();
    updateTabStops();
}

void LibraryPanel::openSearch()
{
    // Do painel de pastas, busca pelo indice: na pasta escolhida e nas de dentro dela, ou na biblioteca
    // inteira se a escolhida for a pasta padrao. Do painel de faixas, so nas faixas da pasta escolhida.
    searchEverywhere = browser.pane() == LibraryBrowser::folders;
    searchWithin = searchEverywhere ? browser.searchScope() : juce::File();

    // Busca na biblioteca inteira: o indice so e montado agora (enquanto o DJ escreve), fora da janela.
    if (searchEverywhere)
        LibraryIndex::rebuild (Settings::musicFolder());

    searchBox.setText ({}, false);
    searchBox.setVisible (true);
    searchLabel.setVisible (true);
    resized();
    searchBox.grabKeyboardFocus();
    if (searchEverywhere)
        say (searchWithin == juce::File() ? tr (Txt::LibSearchHintAll)
                                          : tr (Txt::LibSearchHintTree, searchWithin.getFileName()));
    else
        say (tr (Txt::LibSearchHintFolder, browser.showingRequests() ? tr (Txt::RequestsName) : browser.folder().getFileName()));
}

void LibraryPanel::runSearch()
{
    const auto text = searchBox.getText();
    const auto result = browser.search (text, searchEverywhere, searchWithin);
    searchBox.setVisible (false);
    searchLabel.setVisible (false);
    resized();
    focusPane (browser.pane(), false);
    say (result);
}

void LibraryPanel::cancelSearch()
{
    const bool boxOpen = searchBox.isVisible();
    searchBox.setVisible (false);
    searchLabel.setVisible (false);
    resized();

    if (browser.isSearching())
    {
        const auto said = browser.clearSearch();
        focusPane (browser.pane(), false);
        say (said);
        return;
    }

    if (boxOpen)
        focusPane (browser.pane(), true);
}

void LibraryPanel::load (int deck)
{
    const auto track = browser.selectedTrack();

    if (track == juce::File())
    {
        say (browser.pane() == LibraryBrowser::folders ? tr (Txt::LibChooseTrackPane) : tr (Txt::ChooseTrackFirst));
        return;
    }

    if (loadCallback)
        loadCallback (deck, track);
}

bool LibraryPanel::keyPressed (const juce::KeyPress& key)
{
    const auto mods = key.getModifiers();
    const int code = key.getKeyCode();

    if ((code == 'L' || code == 'l') && ! mods.isShiftDown())
    {
        if (mods.isCtrlDown() && ! mods.isAltDown())  { load (0); return true; }
        if (mods.isAltDown() && ! mods.isCtrlDown())  { load (1); return true; }
    }

    if ((code == 'F' || code == 'f') && mods.isCtrlDown() && ! mods.isAltDown() && ! mods.isShiftDown())
    {
        openSearch();
        return true;
    }

    // Shift+F: a pasta escolhida vira a pasta padrao (sem ir ao Config).
    if ((code == 'F' || code == 'f') && mods.isShiftDown() && ! mods.isCtrlDown() && ! mods.isAltDown())
    {
        say (browser.makeDefault());
        syncFromBrowser();
        focusPane (browser.pane(), false);
        return true;
    }

    // Shift+P: a faixa vai para Pedidos (o arquivo fica onde esta).
    if ((code == 'P' || code == 'p') && mods.isShiftDown() && ! mods.isCtrlDown() && ! mods.isAltDown())
    {
        const auto f = browser.selectedTrack();
        say (f == juce::File() ? tr (Txt::LibChooseTrackPane) : browser.addRequest (f));
        syncFromBrowser();
        return true;
    }

    // Delete em Pedidos: tira da lista, sem apagar o arquivo.
    if (key.isKeyCode (juce::KeyPress::deleteKey) && ! mods.isAnyModifierKeyDown() && browser.showingRequests()
        && browser.pane() == LibraryBrowser::tracks)
    {
        say (browser.removeSelectedRequest());
        syncFromBrowser();
        return true;
    }

    // O resto vai para a janela principal: Play, Cue, BPM, modos... com a Biblioteca aberta.
    // Esc fecha a Biblioteca, Tab anda pelos botoes e F5 nao abre outra Biblioteca.
    if (forward && ! key.isKeyCode (juce::KeyPress::escapeKey) && ! key.isKeyCode (juce::KeyPress::tabKey)
        && ! key.isKeyCode (juce::KeyPress::F5Key) && ! searchBox.hasKeyboardFocus (false))
        return forward (key);

    return false;
}

void LibraryPanel::paint (juce::Graphics& g)
{
    g.fillAll (Tema::palco);

    if (embedded)
    {
        g.setColour (Tema::painel);
        g.fillRoundedRectangle (getLocalBounds().toFloat().reduced (1.0f), 10.0f);
    }

    // Os titulos das colunas das faixas (beta2), em cima da lista: so desenho, o NVDA le a linha inteira.
    if (trackList.isVisible() && ! trackList.getBounds().isEmpty())
    {
        auto cabeca = trackList.getBounds().withHeight (18).translated (0, -18);
        const auto col = colunasDasFaixas (cabeca);
        g.setColour (Tema::gelo.withAlpha (0.7f));
        g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
        g.drawText (tr (Txt::LibColArtist), col[0], juce::Justification::centredLeft, true);
        g.drawText (tr (Txt::LibColSong), col[1], juce::Justification::centredLeft, true);
        g.drawText (tr (Txt::LibColBpm), col[2], juce::Justification::centredLeft, true);
    }
}

void LibraryPanel::resized()
{
    if (embedded)
    {
        // Tela nova (beta2): a biblioteca ocupa a parte de baixo da janela. No alto, o titulo e os
        // botoes do mouse; embaixo, Pastas a esquerda e Faixas (em colunas) a direita.
        auto r = getLocalBounds().reduced (8, 6);
        folderLabel.setVisible (false);
        auto topo = r.removeFromTop (30);
        r.removeFromTop (4);
        areaDoTopo = {};

        if (searchBox.isVisible())
        {
            // Digitando a busca: so o campo, como antes (o Tab e o NVDA nao mudam).
            topo.removeFromLeft (70);       // rotulo Buscar
            searchBox.setBounds (topo);
            for (auto* c : { (juce::Component*) &searchButton, (juce::Component*) &loadAButton,
                             (juce::Component*) &loadBButton, (juce::Component*) &dicaArrastar })
                c->setBounds ({});
            foldersTitle.setVisible (false);
            tracksTitle.setVisible (false);
            folderList.setBounds ({});
            trackList.setBounds ({});

            if (onLayout)
                onLayout();

            return;
        }

        if (reservaTopo > 0)
            areaDoTopo = topo.removeFromRight (juce::jmin (reservaTopo, topo.getWidth() - 380)).reduced (0, 1);

        searchButton.setBounds (topo.removeFromLeft (100).reduced (2, 0));
        topo.removeFromLeft (8);
        loadAButton.setBounds (topo.removeFromLeft (130).reduced (2, 0));
        loadBButton.setBounds (topo.removeFromLeft (130).reduced (2, 0));
        topo.removeFromLeft (8);
        dicaArrastar.setBounds (topo);

        foldersTitle.setVisible (true);
        tracksTitle.setVisible (true);
        auto left = r.removeFromLeft (juce::jmax (180, r.getWidth() * 3 / 10));
        r.removeFromLeft (8);
        foldersTitle.setBounds (left.removeFromTop (22));
        folderList.setBounds (left);
        tracksTitle.setBounds (r.removeFromTop (22));
        r.removeFromTop (18);       // os titulos das colunas
        trackList.setBounds (r);

        if (onLayout)
            onLayout();

        return;
    }

    auto r = getLocalBounds().reduced (14);
    folderLabel.setBounds (r.removeFromTop (30));
    r.removeFromTop (6);

    if (searchBox.isVisible())
    {
        auto row = r.removeFromTop (36);
        row.removeFromLeft (90);    // espaco para o rotulo Buscar
        searchBox.setBounds (row);
        r.removeFromTop (8);
    }

    auto buttons = r.removeFromBottom (46);
    const int w = buttons.getWidth() / 4;
    loadAButton.setBounds (buttons.removeFromLeft (w).reduced (4, 0));
    loadBButton.setBounds (buttons.removeFromLeft (w).reduced (4, 0));
    searchButton.setBounds (buttons.removeFromLeft (w).reduced (4, 0));
    closeButton.setBounds (buttons.reduced (4, 0));
    r.removeFromBottom (10);

    auto left = r.removeFromLeft (r.getWidth() * 2 / 5);
    r.removeFromLeft (10);
    foldersTitle.setBounds (left.removeFromTop (24));
    folderList.setBounds (left);
    tracksTitle.setBounds (r.removeFromTop (24));
    r.removeFromTop (18);       // os titulos das colunas (beta2)
    trackList.setBounds (r);
}
}
