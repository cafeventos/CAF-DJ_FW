#include "EditorTags.h"
#include "Tema.h"
#include "Speech.h"
#include "Lang.h"
#include "SlowLog.h"
#include "Queda.h"

namespace cafdj::EditorTags
{
Ligacao& ligacao()
{
    static Ligacao l;
    return l;
}

bool lerBpm (const juce::String& texto, double& bpm)
{
    const auto t = texto.trim().replaceCharacter (',', '.');
    bpm = 0.0;

    if (t.isEmpty())
        return true;

    if (! t.containsOnly ("0123456789.") || t.indexOfChar ('.') != t.lastIndexOfChar ('.'))
        return false;

    const double v = t.getDoubleValue();

    if (v < 40.0 || v > 300.0)
        return false;

    bpm = std::round (v * 100.0) / 100.0;      // o arquivo guarda ate duas casas
    return true;
}

bool lerAno (const juce::String& texto, int& ano)
{
    const auto t = texto.trim();
    ano = 0;

    if (t.isEmpty())
        return true;

    if (t.length() != 4 || ! t.containsOnly ("0123456789"))
        return false;

    const int v = t.getIntValue();

    if (v < 1900 || v > 2100)
        return false;

    ano = v;
    return true;
}

void guardarBpm (const juce::File& faixa, double bpm)
{
    if (bpm <= 0.0)
        return;

    TrackBeats b;

    if (Beats::load (faixa, b) && b.known())
    {
        // Ja tem grid: a ancora (onde cai uma batida) continua; so o BPM muda, como no tap.
        b.bpm = bpm;
        b.fromTap = true;
        Beats::save (faixa, b);
        return;
    }

    // Sem grid: guarda ja (o deck que carregar nao faz outra analise por cima) e procura a fase com o BPM
    // fixo. A analise pode achar 131,99 numa faixa de 132: o numero que vale e o do DJ.
    b = { bpm, 0.0, true };
    Beats::save (faixa, b);

    Beats::analyse (faixa, bpm, [faixa, bpm] (TrackBeats achado)
    {
        TrackBeats agora;

        // O DJ pode ter mexido de novo nesse meio tempo (tap, outro BPM no editor): entao fica o dele.
        if (! Beats::load (faixa, agora) || agora.bpm != bpm || agora.anchor != 0.0)
            return;

        if (! achado.known())
            return;

        const TrackBeats novo { bpm, achado.anchor, true };
        Beats::save (faixa, novo);

        if (auto& pronto = ligacao().gridPronto)
            pronto (faixa, novo);
    });
}

double bpmParaMostrar (const juce::File& faixa, double bpmDoArquivo)
{
    // O M4A so guarda o BPM inteiro; o numero exato que o DJ digitou fica guardado no CAF-DJ (ajustado).
    // Decisao do DJ (12/12): o campo mostra o exato, se ele arredonda para o do arquivo.
    TrackBeats b;

    if (bpmDoArquivo > 0.0 && Beats::load (faixa, b) && b.fromTap && b.bpm > 0.0
         && std::round (b.bpm) == std::round (bpmDoArquivo))
        return std::round (b.bpm * 100.0) / 100.0;

    return bpmDoArquivo;
}

juce::String textoDoBpm (double bpm)
{
    if (bpm <= 0.0)
        return {};

    auto t = TagsArquivo::textoDoBpm (bpm);

    if (t.containsChar ('.'))
        t = t.trimCharactersAtEnd ("0");

    // Como o CAF-DJ fala o BPM: "127,5" (em ingles, "127.5").
    return Lang::currentCode().startsWith ("en") ? t : t.replaceCharacter ('.', ',');
}

//==============================================================================
namespace
{
    const Txt nomes[] = { Txt::TagsCampoTitulo, Txt::TagsCampoArtista, Txt::TagsCampoAlbum, Txt::TagsCampoGenero,
                          Txt::TagsCampoAno, Txt::TagsCampoBpm, Txt::TagsCampoTom, Txt::TagsCampoComentario };
}

Janela::Janela (const juce::File& f, const TagsArquivo::Campos& lidos)
    : faixa (f), antes (lidos)
{
    setTitle (tr (Txt::TagsTitulo, faixa.getFileNameWithoutExtension()));
    setFocusContainerType (FocusContainerType::keyboardFocusContainer);

    const juce::String valores[] = { lidos.titulo, lidos.artista, lidos.album, lidos.genero,
                                     lidos.ano > 0 ? juce::String (lidos.ano) : juce::String(),
                                     textoDoBpm (lidos.bpm),
                                     lidos.tom, lidos.comentario };
    int ordem = 1;

    for (int i = 0; i < numCampos; ++i)
    {
        auto& c = campos[(size_t) i];
        c = std::make_unique<Caixa> (*this);
        c->setMultiLine (false);
        c->setReturnKeyStartsNewLine (false);
        c->setText (valores[i], juce::dontSendNotification);
        c->setTitle (tr (nomes[i]));
        c->setHelpText (tr (Txt::TagsDica));
        c->setFont (juce::FontOptions (18.0f));
        c->setColour (juce::TextEditor::outlineColourId, Tema::linha);
        c->setColour (juce::TextEditor::focusedOutlineColourId, Tema::amarelo);
        c->setExplicitFocusOrder (ordem++);
        addAndMakeVisible (*c);

        auto& r = rotulos[(size_t) i];
        r.setText (tr (nomes[i]), juce::dontSendNotification);
        r.setColour (juce::Label::textColourId, Tema::gelo);
        r.setFont (juce::FontOptions (16.0f, juce::Font::bold));
        r.attachToComponent (c.get(), true);
        addAndMakeVisible (r);
    }

    campos[(size_t) ano]->setInputRestrictions (4, "0123456789");
    campos[(size_t) bpm]->setInputRestrictions (7, "0123456789.,");

    salvarBotao.setButtonText (tr (Txt::TagsSalvar));
    salvarBotao.onClick = [this]
    {
        bool fechar = false;
        salvar (fechar);

        if (fechar)
            fecha();
    };
    cancelarBotao.setButtonText (tr (Txt::TagsCancelar));
    cancelarBotao.onClick = [this] { fecha(); };

    for (auto* b : { &salvarBotao, &cancelarBotao })
    {
        b->setColour (juce::TextButton::buttonColourId, Tema::botao);
        b->setColour (juce::TextButton::textColourOffId, Tema::gelo);
        b->setExplicitFocusOrder (ordem++);
        addAndMakeVisible (b);
    }

    setSize (640, 40 + numCampos * 44 + 60);
}

Janela::~Janela()
{
    // A fala vai depois de o foco voltar para a Biblioteca: falada antes, o NVDA a cortava ao ler a lista
    // (teste do DJ de 12/12: "Tags salvas" e "Nada mudou" nao eram ouvidos).
    if (aoFechar)
        aoFechar (falaAoFechar);
}

void Janela::fecha()
{
    if (auto* dw = findParentComponentOfClass<juce::DialogWindow>())
        dw->exitModalState (0);
}

void Janela::focusFirst()
{
    campos[0]->grabKeyboardFocus();
}

bool Janela::Caixa::keyPressed (const juce::KeyPress& key)
{
    if (key.isKeyCode (juce::KeyPress::returnKey) && ! key.getModifiers().isAnyModifierKeyDown())
    {
        bool fechar = false;
        dono.salvar (fechar);

        if (fechar)
            dono.fecha();

        return true;
    }

    return juce::TextEditor::keyPressed (key);
}

juce::String Janela::salvar (bool& fechar)
{
    fechar = false;
    auto fala = [] (const juce::String& s) { announce (s); return s; };

    TagsArquivo::Campos depois;
    depois.titulo = campos[(size_t) titulo]->getText().trim();
    depois.artista = campos[(size_t) artista]->getText().trim();
    depois.album = campos[(size_t) album]->getText().trim();
    depois.genero = campos[(size_t) genero]->getText().trim();
    depois.tom = campos[(size_t) tom]->getText().trim();
    depois.comentario = campos[(size_t) comentario]->getText().trim();

    if (! lerAno (campos[(size_t) ano]->getText(), depois.ano))
    {
        campos[(size_t) ano]->grabKeyboardFocus();
        return fala (tr (Txt::TagsAnoInvalido));
    }

    if (! lerBpm (campos[(size_t) bpm]->getText(), depois.bpm))
    {
        campos[(size_t) bpm]->grabKeyboardFocus();
        return fala (tr (Txt::TagsBpmInvalido));
    }

    if (depois == antes)
    {
        fechar = true;
        return falaAoFechar = tr (Txt::TagsNadaMudou);
    }

    // Confere de novo: o deck pode ter comecado a tocar com a janela aberta.
    if (auto& ocupada = ligacao().ocupada)
        if (const auto motivo = ocupada (faixa); motivo.isNotEmpty())
            return fala (motivo);

    if (auto& soltar = ligacao().soltar)
        soltar (faixa);

    if (const auto problema = TagsArquivo::gravar (faixa, depois); problema.isNotEmpty())
    {
        if (auto& recarregar = ligacao().recarregar)
            recarregar (faixa);

        SlowLog::noteEvent ("Editor de tags: nao gravou " + faixa.getFileName() + " (" + problema + ")");
        return fala (tr (Txt::TagsFalhou));
    }

    // Anota o que mudou (o Gerar Logs ja leva os eventos; o nome da faixa e o mesmo que o deck anota).
    juce::StringArray mudou;
    if (depois.titulo != antes.titulo)          mudou.add ("titulo");
    if (depois.artista != antes.artista)        mudou.add ("artista");
    if (depois.album != antes.album)            mudou.add ("album");
    if (depois.genero != antes.genero)          mudou.add ("genero");
    if (depois.ano != antes.ano)                mudou.add ("ano");
    if (depois.bpm != antes.bpm)                mudou.add ("BPM " + TagsArquivo::textoDoBpm (depois.bpm));
    if (depois.tom != antes.tom)                mudou.add ("tom " + depois.tom);
    if (depois.comentario != antes.comentario)  mudou.add ("comentario");
    SlowLog::noteEvent ("Editor de tags: gravou " + faixa.getFileName() + " (" + mudou.joinIntoString (", ") + ")");

    if (depois.bpm != antes.bpm)
        guardarBpm (faixa, depois.bpm);

    antes = depois;
    juce::String s = tr (Txt::TagsSalvas);

    if (auto& gravou = ligacao().gravou)
        s << gravou (faixa);

    fechar = true;
    return falaAoFechar = s;
}

void Janela::paint (juce::Graphics& g)
{
    g.fillAll (Tema::palco);
}

void Janela::resized()
{
    auto r = getLocalBounds().reduced (16);
    r.removeFromLeft (140);     // os nomes dos campos, a esquerda

    for (auto& c : campos)
    {
        c->setBounds (r.removeFromTop (36));
        r.removeFromTop (8);
    }

    r.removeFromTop (8);
    auto botoes = r.removeFromTop (40);
    salvarBotao.setBounds (botoes.removeFromLeft (160));
    botoes.removeFromLeft (12);
    cancelarBotao.setBounds (botoes.removeFromLeft (160));
}

//==============================================================================
void abrir (const juce::File& faixa, juce::Component* perto, std::function<void (const juce::String&)> aoFechar)
{
    auto volta = [aoFechar] (const juce::String& s)
    {
        if (aoFechar)
            aoFechar (s);
        else
            announce (s);
    };

    if (auto& ocupada = ligacao().ocupada)
        if (const auto motivo = ocupada (faixa); motivo.isNotEmpty())
            return volta (motivo);

    TagsArquivo::Campos lidos;

    if (! TagsArquivo::ler (faixa, lidos))
        return volta (tr (Txt::TagsNaoAbre));

    lidos.bpm = bpmParaMostrar (faixa, lidos.bpm);

    auto* janela = new Janela (faixa, lidos);
    janela->aoFechar = aoFechar;
    juce::Component::SafePointer<Janela> seguro (janela);
    const auto titulo = tr (Txt::TagsTitulo, faixa.getFileNameWithoutExtension());

    juce::DialogWindow::LaunchOptions opcoes;
    opcoes.content.setOwned (janela);
    opcoes.dialogTitle = titulo;
    opcoes.componentToCentreAround = perto;
    opcoes.escapeKeyTriggersCloseButton = true;
    opcoes.useNativeTitleBar = true;
    opcoes.resizable = true;
    opcoes.launchAsync();

    Queda::depois (300, "Editor de tags: foco na janela", [seguro, titulo]
    {
        if (seguro == nullptr)
            return;

        if (auto* w = seguro->getTopLevelComponent())
            w->toFront (true);

        seguro->focusFirst();
        announce (titulo, false);
    });
}
}
