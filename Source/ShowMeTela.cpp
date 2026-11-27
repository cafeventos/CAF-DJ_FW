#include "ShowMeTela.h"
#include "Lang.h"
#include "AudioFormats.h"
#include <set>

#if JUCE_WINDOWS
 #include <windows.h>
#endif

namespace cafdj
{
    namespace ShowMe
    {
        //==============================================================================
        // O relogio da exibicao
        //==============================================================================

        void Show::begin (const juce::Array<Photo>& photos, double secondsPerPhoto,
                          double transitionSeconds, double now)
        {
            total = photos.size();
            perPhoto = juce::jlimit (2.0, 15.0, secondsPerPhoto);
            transition = juce::jlimit (0.0, 3.0, transitionSeconds);
            at = 0;
            from = -1;
            elapsedIn = 0.0;
            sinceChange = transition;   // a primeira foto entra de uma vez, sem dissolver do preto
            lastNow = now;
            paused = false;
        }

        void Show::update (double now)
        {
            if (total <= 0)
                return;

            const double passou = juce::jmax (0.0, now - lastNow);
            lastNow = now;

            if (paused)
                return;

            elapsedIn += passou;
            sinceChange += passou;

            // Pode ter ficado parado um tempao (a janela escondida, por exemplo): anda quantas
            // fotos for preciso, sem deixar de parar na ultima.
            while (elapsedIn >= perPhoto && at < total - 1)
            {
                const double sobra = elapsedIn - perPhoto;
                goTo (at + 1, now, true);
                elapsedIn = sobra;
                sinceChange = sobra;
                leavingElapsed = perPhoto;  // a sobra ja conta em sinceChange
            }

            if (at >= total - 1 && elapsedIn > perPhoto)
                elapsedIn = perPhoto;   // fim: a ultima foto fica no telao
        }

        void Show::pause (double now)   { update (now); paused = true; }
        void Show::resume (double now)  { lastNow = now; paused = false; }

        void Show::next (double now)
        {
            update (now);

            if (at < total - 1)
                goTo (at + 1, now, true);
        }

        void Show::previous (double now)
        {
            update (now);

            if (at > 0)
                goTo (at - 1, now, true);
        }

        void Show::restart (double now)
        {
            update (now);
            goTo (0, now, true);
        }

        void Show::goTo (int newIndex, double now, bool withTransition)
        {
            leavingElapsed = elapsedIn;
            from = at;
            at = juce::jlimit (0, juce::jmax (0, total - 1), newIndex);
            elapsedIn = 0.0;
            sinceChange = withTransition ? 0.0 : transition;
            lastNow = now;
        }

        double Show::fade() const
        {
            if (transition <= 0.0 || from < 0)
                return 1.0;

            return juce::jlimit (0.0, 1.0, sinceChange / transition);
        }

        double Show::zoomOf (bool leavingPhoto) const
        {
            if (zoomAmount <= 0.0 || total <= 0)
                return 1.0;

            // O zoom dura o tempo inteiro em que a foto aparece: do comeco da entrada ao fim da saida.
            // Assim ela nunca para de crescer no meio da dissolvida (pareceria um tranco).
            const double vida = perPhoto + transition;
            const double t = leavingPhoto ? leavingElapsed + sinceChange : elapsedIn;
            return 1.0 + zoomAmount * juce::jlimit (0.0, 1.0, t / vida);
        }

        double Show::endMessageAlpha() const
        {
            if (total <= 0 || at < total - 1)
                return 0.0;

            return juce::jlimit (0.0, 1.0, elapsedIn - 1.0);
        }

        double Show::remainingSeconds() const
        {
            if (total <= 0)
                return 0.0;

            const double nesta = juce::jmax (0.0, perPhoto - elapsedIn);
            return nesta + (double) (total - 1 - at) * perPhoto;
        }

        juce::String Show::positionText() const
        {
            if (total <= 0)
                return {};

            const int faltam = juce::roundToInt (remainingSeconds());
            const int minutos = faltam / 60, segundos = faltam % 60;

            juce::String tempo;

            if (minutos > 0 && segundos > 0)
                tempo = tr (Txt::ShowMeLeftBoth, juce::String (minutos), juce::String (segundos));
            else if (minutos > 0)
                tempo = tr (Txt::ShowMeLeftMinutes, juce::String (minutos));
            else
                tempo = tr (Txt::ShowMeLeftSeconds, juce::String (segundos));

            return tr (Txt::ShowMeWhereAmI, juce::String (at + 1), juce::String (total), tempo);
        }

        //==============================================================================
        // A thread que prepara as fotos
        //==============================================================================

        PhotoLoader::PhotoLoader() : juce::Thread ("Show Me fotos") {}
        PhotoLoader::~PhotoLoader()  { stop(); }

        void PhotoLoader::start (const juce::Array<Photo>& photos, juce::Rectangle<int> screen)
        {
            stop();

            {
                const juce::ScopedLock sl (lock);
                list = photos;
                size = screen;
                done.clear();
                wanted = 0;
            }

            // Abaixo da thread da tela: preparar foto nunca pode deixar a tela travada.
            startThread (juce::Thread::Priority::low);
        }

        void PhotoLoader::stop()
        {
            stopThread (3000);

            const juce::ScopedLock sl (lock);
            done.clear();
        }

        void PhotoLoader::wantIndex (int index)
        {
            const juce::ScopedLock sl (lock);

            if (wanted == index)
                return;

            wanted = index;

            // Joga fora o que ja passou longe: o telao nao volta mais para la.
            for (auto it = done.begin(); it != done.end(); )
                it = (it->first < index - 1 || it->first > index + keptAtOnce) ? done.erase (it) : std::next (it);

            notify();
        }

        juce::Image PhotoLoader::imageFor (int index)
        {
            const juce::ScopedLock sl (lock);
            const auto found = done.find (index);
            return found != done.end() ? found->second : juce::Image();
        }

        bool PhotoLoader::ready (int index)
        {
            const juce::ScopedLock sl (lock);
            return done.find (index) != done.end();
        }

        int PhotoLoader::nextToPrepare() const
        {
            // A que esta no ar primeiro, depois as seguintes, e por fim a anterior (para a seta
            // de voltar nao esperar).
            for (int i = 0; i < keptAtOnce; ++i)
            {
                const int which = wanted + i;

                if (which >= 0 && which < list.size() && done.find (which) == done.end())
                    return which;
            }

            const int before = wanted - 1;
            return before >= 0 && before < list.size() && done.find (before) == done.end() ? before : -1;
        }

        void PhotoLoader::run()
        {
            while (! threadShouldExit())
            {
                int which = -1;
                Photo photo;
                juce::Rectangle<int> screen;

                {
                    const juce::ScopedLock sl (lock);
                    which = nextToPrepare();

                    if (which >= 0)
                    {
                        photo = list.getReference (which);
                        screen = size;
                    }
                }

                if (which < 0)
                {
                    wait (200);     // tudo pronto: espera a exibicao andar
                    continue;
                }

                auto image = prepare (photo, screen);

                if (threadShouldExit())
                    return;

                const juce::ScopedLock sl (lock);

                // Pode ter mudado de ideia enquanto a foto abria; se ainda serve, guarda.
                if (which >= wanted - 1 && which <= wanted + keptAtOnce)
                    done[which] = image;
            }
        }

        juce::Image PhotoLoader::prepare (const Photo& photo, juce::Rectangle<int> screen)
        {
            if (screen.getWidth() < 2 || screen.getHeight() < 2)
                return {};

            juce::Image telao (juce::Image::ARGB, screen.getWidth(), screen.getHeight(), true);
            juce::Graphics g (telao);
            g.fillAll (juce::Colours::black);

            auto foto = juce::ImageFileFormat::loadFrom (photo.file);

            if (! foto.isValid())
                return telao;    // foto que nao abriu: o telao fica preto, a exibicao segue

            // Orientacao EXIF: a maquina fotografica guarda a foto deitada e anota como virar.
            const int o = photo.orientation;
            const bool deitada = o >= 5 && o <= 8;
            double larguraReal = deitada ? foto.getHeight() : foto.getWidth();
            double alturaReal  = deitada ? foto.getWidth()  : foto.getHeight();

            auto t = juce::AffineTransform();

            switch (o)
            {
                case 2:  t = juce::AffineTransform::scale (-1.0f, 1.0f).translated ((float) foto.getWidth(), 0.0f); break;
                case 3:  t = juce::AffineTransform::rotation (juce::MathConstants<float>::pi)
                                 .translated ((float) foto.getWidth(), (float) foto.getHeight()); break;
                case 4:  t = juce::AffineTransform::scale (1.0f, -1.0f).translated (0.0f, (float) foto.getHeight()); break;
                case 5:  t = juce::AffineTransform::scale (-1.0f, 1.0f).translated ((float) foto.getWidth(), 0.0f)
                                 .rotated (juce::MathConstants<float>::halfPi).translated ((float) foto.getHeight(), 0.0f); break;
                case 6:  t = juce::AffineTransform::rotation (juce::MathConstants<float>::halfPi)
                                 .translated ((float) foto.getHeight(), 0.0f); break;
                case 7:  t = juce::AffineTransform::scale (-1.0f, 1.0f).translated ((float) foto.getWidth(), 0.0f)
                                 .rotated (-juce::MathConstants<float>::halfPi).translated (0.0f, (float) foto.getWidth()); break;
                case 8:  t = juce::AffineTransform::rotation (-juce::MathConstants<float>::halfPi)
                                 .translated (0.0f, (float) foto.getWidth()); break;
                default: break;
            }

            // Depois do EXIF vem o giro que o DJ pediu na mao, pelo mesmo caminho: um quarto de volta
            // para a direita de cada vez, sempre encostando a foto no canto de cima e da esquerda.
            switch (photo.extraQuarters & 3)
            {
                case 1:  t = t.followedBy (juce::AffineTransform::rotation (juce::MathConstants<float>::halfPi)
                                               .translated ((float) alturaReal, 0.0f));
                         std::swap (larguraReal, alturaReal); break;
                case 2:  t = t.followedBy (juce::AffineTransform::rotation (juce::MathConstants<float>::pi)
                                               .translated ((float) larguraReal, (float) alturaReal)); break;
                case 3:  t = t.followedBy (juce::AffineTransform::rotation (-juce::MathConstants<float>::halfPi)
                                               .translated (0.0f, (float) larguraReal));
                         std::swap (larguraReal, alturaReal); break;
                default: break;
            }

            // So agora da para medir: o giro na mao pode ter trocado largura com altura de novo.
            // Cabe inteira no telao, sem cortar nada e sem esticar: o resto fica preto.
            const double escala = juce::jmin ((double) screen.getWidth()  / larguraReal,
                                              (double) screen.getHeight() / alturaReal);
            const double larguraFinal = larguraReal * escala;
            const double alturaFinal  = alturaReal  * escala;

            t = t.scaled ((float) escala)
                 .translated ((float) ((screen.getWidth()  - larguraFinal) * 0.5),
                              (float) ((screen.getHeight() - alturaFinal)  * 0.5));

            g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
            g.drawImageTransformed (foto, t);
            return telao;
        }

        //==============================================================================
        // As telas do computador
        //==============================================================================

        Monitors monitorsNow()
        {
            Monitors m;
            m.screens = juce::jmax (1, juce::Desktop::getInstance().getDisplays().displays.size());
            m.targets = m.screens;

           #if JUCE_WINDOWS
            // O Windows conta "caminhos": uma origem (a area de trabalho) para cada destino (o
            // monitor). Duplicando, dois destinos dividem a mesma origem - e dai que a TV aparece
            // na parede mas o programa so ve uma tela.
            UINT32 numPaths = 0, numModes = 0;

            if (GetDisplayConfigBufferSizes (QDC_ONLY_ACTIVE_PATHS, &numPaths, &numModes) != ERROR_SUCCESS)
                return m;

            std::vector<DISPLAYCONFIG_PATH_INFO> paths (numPaths);
            std::vector<DISPLAYCONFIG_MODE_INFO> modes (numModes);

            if (QueryDisplayConfig (QDC_ONLY_ACTIVE_PATHS, &numPaths, paths.data(),
                                    &numModes, modes.data(), nullptr) != ERROR_SUCCESS)
                return m;

            std::set<juce::uint64> origens, destinos;

            for (UINT32 i = 0; i < numPaths; ++i)
            {
                const auto chave = [] (const LUID& adaptador, UINT32 id)
                {
                    return ((juce::uint64) (juce::uint32) adaptador.LowPart << 32) | (juce::uint64) id;
                };

                origens.insert (chave (paths[i].sourceInfo.adapterId, paths[i].sourceInfo.id));
                destinos.insert (chave (paths[i].targetInfo.adapterId, paths[i].targetInfo.id));
            }

            m.targets = juce::jmax (1, (int) destinos.size());
            m.duplicating = destinos.size() > origens.size();
           #endif

            return m;
        }

        bool extendDisplays()
        {
           #if JUCE_WINDOWS
            // E o mesmo caminho da tecla Windows mais P: nao precisa de permissao de administrador.
            const bool deu = SetDisplayConfig (0, nullptr, 0, nullptr, SDC_TOPOLOGY_EXTEND | SDC_APPLY) == ERROR_SUCCESS;

            if (deu)
                const_cast<juce::Displays&> (juce::Desktop::getInstance().getDisplays()).refresh();

            return deu;
           #else
            return false;
           #endif
        }

        juce::Array<Screen> screens()
        {
            juce::Array<Screen> list;

            // O JUCE guarda a lista de telas e so a refaz quando o Windows avisa. Se a TV foi
            // ligada no HDMI com o programa ja aberto, o aviso pode nao ter chegado: manda refazer
            // agora, que e barato e acontece so quando o DJ abre esta pagina.
            const_cast<juce::Displays&> (juce::Desktop::getInstance().getDisplays()).refresh();

            // A area inteira, e nao so a parte livre: na TV da festa as fotos cobrem tudo, inclusive
            // onde ficaria a barra de tarefas.
            for (auto& d : juce::Desktop::getInstance().getDisplays().displays)
                list.add ({ tr (Txt::ShowMeScreenName, juce::String (list.size() + 1)), d.totalArea, d.isMain, d.scale });

            return list;
        }

        int chooseScreen (const juce::Array<Screen>& list, const juce::String& wanted)
        {
            if (list.isEmpty())
                return -1;

            if (wanted.isNotEmpty())
                for (int i = 0; i < list.size(); ++i)
                    if (list.getReference (i).name == wanted)
                        return i;

            // Sem escolha (ou a TV foi desligada): a primeira que nao e a tela do CAF-DJ.
            for (int i = 0; i < list.size(); ++i)
                if (! list.getReference (i).isMain)
                    return i;

            return 0;       // so tem uma tela: as fotos vao nela mesma
        }

        juce::String screenText (const juce::Array<Screen>& list, int index)
        {
            if (! juce::isPositiveAndBelow (index, list.size()))
                return {};

            const auto& s = list.getReference (index);
            juce::String t = tr (Txt::ShowMeScreenRow, s.name,
                                 juce::String (s.area.getWidth()), juce::String (s.area.getHeight()));

            if (s.isMain)
                t << ", " << tr (Txt::ShowMeMainScreen);

            return t;
        }

        double musicSeconds (const juce::Array<juce::File>& music)
        {
            juce::AudioFormatManager formats;
            registerAudioFormats (formats);
            double total = 0.0;

            for (auto& f : music)
                if (std::unique_ptr<juce::AudioFormatReader> r { formats.createReaderFor (f) })
                    if (r->sampleRate > 0.0)
                        total += (double) r->lengthInSamples / r->sampleRate;

            return total;
        }

        Fit fitToMusic (int photos, double seconds, double currentTransition)
        {
            Fit f;

            if (photos <= 0 || seconds <= 0.0)
                return f;

            f.perPhoto = seconds / (double) photos;
            f.tooFast = f.perPhoto < 4.0;
            f.photosForFive = (int) (seconds / 5.0);
            f.musicForFive = (double) photos * 5.0;

            // A transicao nao passa de um quarto do tempo da foto: senao a foto nem fica parada.
            const double cabe = std::floor (f.perPhoto / 4.0 / 0.5) * 0.5;
            f.transition = juce::jlimit (0.0, juce::jmax (0.0, cabe), currentTransition);
            return f;
        }

        MusicStep musicStep (double remainingSeconds, double fadeOutSeconds, bool alreadyAsked)
        {
            if (fadeOutSeconds <= 0.0)
                return MusicStep::nothing;

            if (! alreadyAsked)
                return remainingSeconds <= fadeOutSeconds ? MusicStep::fadeOut : MusicStep::nothing;

            // Dois segundos de sobra para a volta: senao, uma foto a mais ja faria a musica
            // subir e descer sem parar.
            return remainingSeconds > fadeOutSeconds + 2.0 ? MusicStep::bringBack : MusicStep::nothing;
        }

        //==============================================================================
        // A tela cheia
        //==============================================================================

        ShowView::ShowView (Show& showClock, PhotoLoader& photoLoader)
            : show (showClock), loader (photoLoader)
        {
            setOpaque (true);
            setWantsKeyboardFocus (true);
            setTitle (TRANS ("Show Me"));
        }

        void ShowView::setBlack (bool shouldBeBlack)
        {
            if (black == shouldBeBlack)
                return;

            black = shouldBeBlack;
            repaint();
        }

        void ShowView::paint (juce::Graphics& g)
        {
            g.fillAll (juce::Colours::black);

            if (black || ! show.isRunning())
                return;

            const double quanto = show.fade();
            const auto saindo = quanto < 1.0 ? loader.imageFor (show.leaving()) : juce::Image();
            const auto entrando = loader.imageFor (show.index());

            // As fotos foram preparadas no tamanho da TV em pixels de verdade: desenha nessa
            // medida, desfazendo a escala do programa (a conta final da 1, e a copia e direta).
            if (std::abs (pixelScale - 1.0) > 0.001)
            {
                g.addTransform (juce::AffineTransform::scale ((float) (1.0 / pixelScale)));
                paintFrame (g, (getLocalBounds().toDouble() * pixelScale).toNearestInt(), show,
                            saindo, entrando, endMessage, cardStyle);
                return;
            }

            paintFrame (g, getLocalBounds(), show, saindo, entrando, endMessage, cardStyle);
        }

        void ShowView::paintFrame (juce::Graphics& g, juce::Rectangle<int> area, const Show& show,
                                   const juce::Image& saindo, const juce::Image& entrando,
                                   const juce::String& message, int style)
        {
            const double quanto = show.fade();

            // A foto com o zoom dela, crescendo a partir do centro da tela. Sem zoom, o desenho de
            // sempre (copia direta, o mais barato).
            auto desenha = [&] (const juce::Image& img, double zoom)
            {
                if (zoom <= 1.0001)
                {
                    g.drawImageAt (img, area.getX(), area.getY());
                    return;
                }

                const float cx = (float) area.getCentreX(), cy = (float) area.getCentreY();
                g.drawImageTransformed (img, juce::AffineTransform::translation ((float) area.getX(), (float) area.getY())
                                                 .scaled ((float) zoom, (float) zoom, cx, cy));
            };

            if (saindo.isValid())
                desenha (saindo, show.zoomOf (true));

            if (entrando.isValid())
            {
                // Dissolvida: a foto nova vai aparecendo por cima da antiga.
                g.setOpacity (saindo.isValid() ? (float) quanto : 1.0f);
                desenha (entrando, show.zoomOf (false));
                g.setOpacity (1.0f);
            }

            if (message.isNotEmpty())
                paintMessage (g, area, message, (float) show.endMessageAlpha(), style);
        }

        namespace
        {
            // Os enfeites da mensagem final. Cada um desenhado num quadrado "c" (centro e tamanho),
            // so com formas simples: nada de imagem de fora (direito autoral) e nada que dependa
            // de fonte instalada no computador do DJ.
            juce::Path coracao (juce::Point<float> c, float t)
            {
                juce::Path p;
                const float x = c.x, y = c.y - t * 0.15f, w = t * 0.5f;
                p.startNewSubPath (x, y + t * 0.45f);
                p.cubicTo (x - w * 1.9f, y - t * 0.05f, x - w * 0.9f, y - t * 0.55f, x, y - t * 0.18f);
                p.cubicTo (x + w * 0.9f, y - t * 0.55f, x + w * 1.9f, y - t * 0.05f, x, y + t * 0.45f);
                p.closeSubPath();
                return p;
            }

            juce::Path estrela (juce::Point<float> c, float t)
            {
                juce::Path p;
                p.addStar (c, 5, t * 0.22f, t * 0.5f, -juce::MathConstants<float>::pi / 2.0f);
                return p;
            }

            void balao (juce::Graphics& g, juce::Point<float> c, float t, juce::Colour cor)
            {
                const float w = t * 0.62f, h = t * 0.78f;
                const auto corpo = juce::Rectangle<float> (w, h).withCentre ({ c.x, c.y - t * 0.12f });
                g.setColour (juce::Colours::white.withAlpha (cor.getFloatAlpha() * 0.8f));
                juce::Path fio;
                fio.startNewSubPath (c.x, corpo.getBottom());
                fio.quadraticTo (c.x - t * 0.12f, corpo.getBottom() + t * 0.2f, c.x + t * 0.04f, corpo.getBottom() + t * 0.42f);
                g.strokePath (fio, juce::PathStrokeType (juce::jmax (1.0f, t * 0.025f)));
                g.setColour (cor);
                g.fillEllipse (corpo);
                juce::Path no;
                no.addTriangle (c.x, corpo.getBottom() - t * 0.02f, c.x - t * 0.06f, corpo.getBottom() + t * 0.07f,
                                c.x + t * 0.06f, corpo.getBottom() + t * 0.07f);
                g.fillPath (no);
                g.setColour (juce::Colours::white.withAlpha (cor.getFloatAlpha() * 0.45f));      // o brilho
                g.fillEllipse (corpo.getX() + w * 0.22f, corpo.getY() + h * 0.14f, w * 0.2f, h * 0.24f);
            }

            void capelo (juce::Graphics& g, juce::Point<float> c, float t, juce::Colour cor, juce::Colour borla)
            {
                // O chapeu de formatura: o quadrado de cima visto de lado (um losango) e a copa.
                juce::Path topo;
                topo.addQuadrilateral (c.x - t * 0.5f, c.y - t * 0.12f, c.x, c.y - t * 0.34f,
                                       c.x + t * 0.5f, c.y - t * 0.12f, c.x, c.y + t * 0.1f);
                juce::Path copa;
                copa.addQuadrilateral (c.x - t * 0.3f, c.y, c.x + t * 0.3f, c.y,
                                       c.x + t * 0.28f, c.y + t * 0.3f, c.x - t * 0.28f, c.y + t * 0.3f);
                g.setColour (cor);
                g.fillPath (copa);
                g.fillPath (topo);
                g.setColour (borla);
                juce::Path cordao;
                cordao.startNewSubPath (c.x, c.y - t * 0.12f);
                cordao.lineTo (c.x + t * 0.36f, c.y - t * 0.06f);
                cordao.lineTo (c.x + t * 0.36f, c.y + t * 0.26f);
                g.strokePath (cordao, juce::PathStrokeType (juce::jmax (1.0f, t * 0.04f)));
                g.fillEllipse (c.x + t * 0.31f, c.y + t * 0.24f, t * 0.1f, t * 0.14f);
            }

            void diploma (juce::Graphics& g, juce::Point<float> c, float t, juce::Colour papel, juce::Colour fita)
            {
                // O canudo: um rolo de papel deitado, com a fita no meio.
                const auto rolo = juce::Rectangle<float> (t * 0.9f, t * 0.24f).withCentre (c);
                g.setColour (papel);
                g.fillRoundedRectangle (rolo, t * 0.12f);
                g.setColour (papel.darker (0.25f));
                g.drawEllipse (rolo.getRight() - t * 0.14f, rolo.getY(), t * 0.14f, rolo.getHeight(), juce::jmax (1.0f, t * 0.02f));
                g.setColour (fita);
                g.fillRect (juce::Rectangle<float> (t * 0.1f, rolo.getHeight() + t * 0.04f).withCentre (c));
                juce::Path pontas;
                pontas.addTriangle (c.x - t * 0.05f, rolo.getBottom(), c.x - t * 0.16f, rolo.getBottom() + t * 0.2f, c.x, rolo.getBottom() + t * 0.14f);
                pontas.addTriangle (c.x + t * 0.05f, rolo.getBottom(), c.x + t * 0.16f, rolo.getBottom() + t * 0.2f, c.x, rolo.getBottom() + t * 0.14f);
                g.fillPath (pontas);
            }

            void aliancas (juce::Graphics& g, juce::Point<float> c, float t, juce::Colour ouro)
            {
                // Duas aliancas entrelacadas.
                const float r = t * 0.26f, grossura = juce::jmax (1.5f, t * 0.075f);
                g.setColour (ouro);
                g.drawEllipse (c.x - r * 1.55f, c.y - r, r * 2.0f, r * 2.0f, grossura);
                g.drawEllipse (c.x - r * 0.45f, c.y - r * 0.85f, r * 2.0f, r * 2.0f, grossura);
                g.setColour (juce::Colours::white.withAlpha (ouro.getFloatAlpha() * 0.6f));     // o brilho
                g.fillEllipse (c.x - r * 1.2f, c.y - r * 0.95f, grossura, grossura);
                g.fillEllipse (c.x + r * 0.85f, c.y - r * 0.8f, grossura, grossura);
            }

            // Desenha o enfeite de um estilo; n = qual dos enfeites do lado (0, 1, 2), para variar cor.
            void enfeite (juce::Graphics& g, int style, juce::Point<float> c, float t, int n, float a)
            {
                using S = ShowMe::CardStyle;

                switch ((S) style)
                {
                    case S::coracoes:
                    {
                        const juce::Colour cores[] { juce::Colour (0xffff5c8a), juce::Colour (0xffffb3c8), juce::Colour (0xffe8174f) };
                        g.setColour (cores[n % 3].withAlpha (a));
                        g.fillPath (coracao (c, t));
                        break;
                    }
                    case S::estrelas:
                    {
                        const juce::Colour cores[] { juce::Colour (0xffffd34d), juce::Colours::white, juce::Colour (0xff8fd3ff) };
                        g.setColour (cores[n % 3].withAlpha (a));
                        g.fillPath (estrela (c, t));
                        break;
                    }
                    case S::baloes:
                    {
                        const juce::Colour cores[] { juce::Colour (0xffff4d4d), juce::Colour (0xffffd23f), juce::Colour (0xff3fa7ff), juce::Colour (0xff4cd964) };
                        balao (g, c, t, cores[n % 4].withAlpha (a));
                        break;
                    }
                    case S::formatura:
                        if (n % 2 == 0)
                            capelo (g, c, t, juce::Colour (0xffe9e4d4).withAlpha (a), juce::Colour (0xffd4af37).withAlpha (a));
                        else
                            diploma (g, c, t, juce::Colour (0xfff5efe0).withAlpha (a), juce::Colour (0xffc0392b).withAlpha (a));
                        break;
                    case S::bodas:
                        aliancas (g, c, t, juce::Colour (n % 2 == 0 ? 0xffe6be5a : 0xffd9d9e0).withAlpha (a));
                        break;
                    default:
                        break;
                }
            }

            // A cor da faixa de cada estilo (com a transparencia de base).
            juce::Colour corDaFaixa (int style)
            {
                using S = ShowMe::CardStyle;

                switch ((S) style)
                {
                    case S::coracoes:   return juce::Colour (0xff7a1438).withAlpha (0.72f);    // vinho rosado
                    case S::estrelas:   return juce::Colour (0xff0b1a4a).withAlpha (0.74f);    // azul-marinho
                    case S::baloes:     return juce::Colour (0xff17202c).withAlpha (0.68f);    // grafite
                    case S::formatura:  return juce::Colour (0xff0d1630).withAlpha (0.78f);    // azul quase preto
                    case S::bodas:      return juce::Colour (0xff3d2410).withAlpha (0.74f);    // marrom dourado
                    default:            return juce::Colours::black.withAlpha (0.55f);
                }
            }
        }

        void ShowView::paintMessage (juce::Graphics& g, juce::Rectangle<int> area, const juce::String& message,
                                     float alpha, int style)
        {
            if (alpha <= 0.0f || message.trim().isEmpty())
                return;

            // Uma faixa transparente no terco de baixo, com letras grandes e brancas: da para ler em
            // qualquer foto, clara ou escura, e o rosto de quem esta na foto (quase sempre no meio ou
            // em cima) continua aparecendo. Os enfeites ficam dos dois lados do texto, dentro da faixa.
            const auto r = area.toFloat();
            const float altura = r.getHeight() * 0.20f;
            const auto faixa = juce::Rectangle<float> (r.getX(), r.getY() + r.getHeight() * 0.72f, r.getWidth(), altura);
            const auto cor = corDaFaixa (style);
            g.setColour (cor.withMultipliedAlpha (alpha));
            g.fillRect (faixa);

            auto texto = faixa.reduced (r.getWidth() * 0.05f, altura * 0.08f);
            const bool comEnfeite = style > 0 && style < (int) ShowMe::CardStyle::count;

            if (comEnfeite)
            {
                // Um filete claro em cima e em baixo da faixa, e tres enfeites de cada lado.
                g.setColour (juce::Colours::white.withAlpha (0.35f * alpha));
                g.fillRect (faixa.withHeight (juce::jmax (1.0f, altura * 0.02f)));
                g.fillRect (faixa.withTop (faixa.getBottom() - juce::jmax (1.0f, altura * 0.02f)));

                const float lado = altura * 1.5f;      // a largura reservada para os enfeites de cada lado
                const float cy = faixa.getCentreY();
                const float tamanhos[] { 0.62f, 0.42f, 0.32f };
                const float xs[] { 0.5f, 1.0f, 1.3f };       // em alturas, a partir da borda da tela
                const float ys[] { 0.02f, -0.22f, 0.24f };

                for (int n = 0; n < 3; ++n)
                {
                    const float t = altura * tamanhos[n];
                    enfeite (g, style, { faixa.getX() + altura * xs[n], cy + altura * ys[n] }, t, n, alpha);
                    enfeite (g, style, { faixa.getRight() - altura * xs[n], cy + altura * ys[n] }, t, n + 1, alpha);
                }

                texto = faixa.reduced (lado, altura * 0.08f);
            }

            g.setColour (juce::Colours::white.withAlpha (alpha));
            g.setFont (juce::FontOptions (altura * 0.42f, juce::Font::bold));
            g.drawFittedText (message.trim(), texto.toNearestInt(), juce::Justification::centred, 2, 0.6f);
        }
    }
}
