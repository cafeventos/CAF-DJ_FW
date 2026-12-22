#pragma once

#include <JuceHeader.h>

namespace cafdj
{
    /** Configuracoes do usuario, salvas em %APPDATA%\CAF-DJ\CAF-DJ.xml */
    namespace Settings
    {
        void initialise();
        void shutdown();

        /** Esc no Config (0.80-beta4, decisao do DJ de 12/12): retrato das opcoes ao abrir e volta a ele ao
            desistir. As opcoes que o programa grava sozinho (pasta da Biblioteca, pedidos...) nao voltam.
            restaura devolve as chaves que mudaram (vazio = nada mudou). */
        juce::StringPairArray retrato();
        juce::StringArray restaura (const juce::StringPairArray& antes);

        /** Pasta dos arquivos do CAF-DJ: %APPDATA%\\CAF-DJ (batidas, hot cues, mapeamentos, placas...). */
        juce::File dataFolder();
        /** So para os testes automaticos: tudo vai para esta pasta, nunca para a do usuario.
            Chamar antes de qualquer outra coisa. */
        void useTestFolder (const juce::File& folder);

        /** Pasta onde o "Carregar faixa" comeca. Padrao: a pasta Musicas do Windows. */
        juce::File musicFolder();
        void setMusicFolder (const juce::File& folder);

        /** Stems com IA (beta5): a pasta "CAF-DJ Stems", dentro da pasta Musicas do Windows (decisao
            do DJ, 02/12: separada das pastas de musica). Nos testes, dentro da pasta dos testes. */
        juce::File stemsFolder();
        /** Config, Avancado, "Stems": 0 = Oferecer para preparar (padrao), 1 = Nunca oferecer. */
        int stemsOffer();               void setStemsOffer (int);
        /** Guia Stems (beta8): ao abrir, continuar a fila dos stems de onde parou. Desmarcada: a fila
            nao sobrevive a fechar o CAF-DJ. */
        bool stemsKeepQueue();          void setStemsKeepQueue (bool);
        /** Guia Avancado (0.75): "Coletar Dados para Suporte". Ligada, o retrato do Shift+F2 e gravado
            sozinho no diagnostico.txt a cada 10 minutos com musica tocando e ao fechar. Nada sai do
            computador: so pelo "Gerar Logs". Comeca desligada; a pergunta vem na primeira abertura. */
        bool supportData();             void setSupportData (bool);
        bool supportAsked();            void setSupportAsked (bool);
        /** Os testes automaticos usam uma pasta propria (sem perguntas na abertura). */
        bool usingTestFolder();
        /** Guia Stems (beta6): "EQ atua como" 0 = Equalizador (padrao), 1 = Stems. */
        int eqActsAs();                 void setEqActsAs (int);
        /** "Quanto extrair", de 0 a 100 (como o VirtualDJ): ao tirar a voz e ao isolar a voz. 0 = rigido. */
        int stemsBleedRemove();         void setStemsBleedRemove (int);
        int stemsBleedIsolate();        void setStemsBleedIsolate (int);

        /** Pasta das gravacoes. Padrao: "CAF-DJ Gravacoes", dentro da pasta Musicas do Windows. */
        juce::File recordFolder();
        void setRecordFolder (const juce::File& folder);
        /** A gravacao espera o Play de um deck para comecar. Padrao: sim. */
        bool recordWaitForPlay();       void setRecordWaitForPlay (bool);

        /** Mostrar o DJ avatar no mixer. Padrao: sim. */
        bool avatarEnabled();
        /** Qual DJ avatar: 0 = DJ de oculos rosa, 1 = DJ Anderson Farias, 2 = desligado. */
        int avatarStyle();
        /** Idioma (Config, secao Avancado): "auto" (o do Windows) ou o codigo ("pt", "es"...). */
        juce::String language();          void setLanguage (const juce::String& code);
        void setAvatarStyle (int style);

        /** Ao carregar uma faixa nova, desligar os efeitos do deck. Padrao: nao. */
        bool resetEffectsOnLoad();
        void setResetEffectsOnLoad (bool);

        /** Ao carregar uma faixa nova, zerar o equalizador do deck. Padrao: nao. */
        bool resetEqOnLoad();
        void setResetEqOnLoad (bool);

        /** O que fazer com o tempo quando uma faixa nova entra no deck (Config, "Ao carregar faixa"):
            0 = manter o tempo que ja estava (como sempre foi), 1 = zerar, 2 = igualar ao deck que
            esta tocando, se estiver perto. Padrao: 0. */
        int tempoOnLoad();
        void setTempoOnLoad (int);

        /** Sensibilidade do jog no pitch bend (empurrar o prato com a faixa tocando): 0 muito leve,
            1 leve, 2 normal, 3 forte, 4 muito forte. Padrao: 0 (muito leve). Era 0,15% por dente,
            fixo - o "normal" desta escala -, e na FLX4 isso estourava o limite de 10% com um oitavo
            de volta. O DJ testou e pediu o muito leve como ponto de partida.
            Nao mexe no scratch nem no vinyl mode - so em quanto cada dente do jog empurra o andamento. */
        /** Mapa escolhido no Config para uma controladora (guia Controladora, 0.76-beta2); vazio = Automatico. */
        juce::String controllerModelFor (const juce::String& baseDeviceName);
        void setControllerModelFor (const juce::String& baseDeviceName, const juce::String& model);
        int jogSensitivity();
        void setJogSensitivity (int);
        /** O multiplicador que corresponde a escolha acima (0,25 a 2,0; 1,0 = normal). */
        double jogSensitivityFactor();

        /** O ultimo projeto do Show Me que o DJ abriu ou guardou, para o F6 ja trazer ele pronto. */
        juce::String lastShowMeProject();
        void setLastShowMeProject (const juce::String&);

        // --- Auto-CAF ---
        /** Segundos de transicao entre faixas. 0 = cada faixa toca inteira, sem sobrepor. Padrao: 3. */
        int autoCafFadeSeconds();
        void setAutoCafFadeSeconds (int);

        /** Ordem aleatoria marcada por padrao na tela de criacao da lista. Padrao: nao. */
        bool autoCafShuffle();
        void setAutoCafShuffle (bool);

        /** Recomecar a lista (embaralhada de novo) quando ela terminar. Padrao: nao. */
        bool autoCafRepeat();
        void setAutoCafRepeat (bool);

        /** Modo Desfile, F7 (proxima faixa): 0 = corte seco (padrao), 1 = fade out de 3 segundos. */
        int autoCafNextMode();
        void setAutoCafNextMode (int);

        /** Carregou Faixa, Liga Cue do Fone e Desliga do Outro: o DJ carrega uma faixa num deck e a
            pre-escuta passa para ele (nao vale quando quem carrega e o Auto-CAF). Padrao: nao. */
        bool loadSetsPhonesCue();
        int loadWhilePlaying();         void setLoadWhilePlaying (int);   // LOAD num deck tocando: 0 recusa, 1 para e carrega, 2 pergunta, 3 fora do ar (beta6)
        void setLoadSetsPhonesCue (bool);

        /** Abrir o Explorer do Auto-CAF na ultima pasta usada. Padrao: sim. */
        bool autoCafRememberFolder();
        void setAutoCafRememberFolder (bool);
        /** Cue no deck que esta tocando desliga o Auto-CAF. Desmarcado: o Cue fica bloqueado
            durante o Auto-CAF, para nao parar a musica por engano. Padrao: sim. */
        bool autoCafCueStops();
        void setAutoCafCueStops (bool);
        /** Config, secao Avancado: o botao Criar do Auto-CAF ja da o Play na lista. */
        bool autoCafPlayOnCreate();         void setAutoCafPlayOnCreate (bool);
        /** Abrir uma lista: junta com a que ja esta (marcado) ou troca por ela (padrao). */
        bool autoCafMergeLists();           void setAutoCafMergeLists (bool);
        /** Auto-CAF: salvar a lista ao criar, e o nome do arquivo. */
        bool autoCafSaveList();             void setAutoCafSaveList (bool);
        juce::String autoCafListName();     void setAutoCafListName (const juce::String&);

        // Biblioteca (F5): pastas abertas na arvore e a pasta escolhida, para a proxima vez.
        juce::StringArray libraryOpenFolders();   void setLibraryOpenFolders (const juce::StringArray&);
        juce::String libraryFolder();             void setLibraryFolder (const juce::String&);
        /** Lista Pedidos (Shift+P na Biblioteca): os caminhos, na ordem em que foram pedidos. */
        juce::StringArray libraryRequests();      void setLibraryRequests (const juce::StringArray&);
        int libraryOrder();                       void setLibraryOrder (int);       // 0.82: 0 nome, 1 BPM, 2 tom, 3 combina, 4 artista, 5 titulo, 6 ano
        bool libraryOrderPerFolder();             void setLibraryOrderPerFolder (bool);         // guia Avisos: lembrar a ordem de cada pasta
        juce::StringArray libraryFolderOrders();  void setLibraryFolderOrders (const juce::StringArray&);  // "ordem|invertida|pasta"
        bool speakKeyInList();                    void setSpeakKeyInList (bool);    // guia Avisos: o tom na lista de faixas
        bool libraryOrderReversed();              void setLibraryOrderReversed (bool);
        bool clearRequestsOnClose();              void setClearRequestsOnClose (bool);

        /** Falar o que for mexido na controladora. Padrao: sim. */
        bool controllerSpeech();
        void setControllerSpeech (bool);

        // Avisos falados opcionais (secao Controladora). Padrao: todos ligados.
        bool speakTrackEnd();          void setSpeakTrackEnd (bool);         // "a faixa terminou"
        bool speakThirtySeconds();     void setSpeakThirtySeconds (bool);    // "faltam 30 segundos"
        bool speakTapBpm();            void setSpeakTapBpm (bool);           // "Tap: 128 BPM, A" (0.81-beta3; comeca desligado)
        bool speakBpmNotices();        void setSpeakBpmNotices (bool);       // BPM detectado depois de carregar, ou nao detectado
        bool faderStart();             void setFaderStart (bool);            // subir o fader do zero da Play; descer ao zero volta ao cue
        bool loopQuantize();           void setLoopQuantize (bool);          // loops e Beat Jump nas batidas da faixa
        bool speakFolderCount();       void setSpeakFolderCount (bool);      // "atuais2024, 105 itens" ao entrar na pasta
        bool speakKeyOnLoad();         void setSpeakKeyOnLoad (bool);        // ". Tom Lá menor, 8A" ao carregar (antiga)
        /** Como o tom e falado (0.75-beta4, decisao do DJ de 06/12), ao carregar e no modo Key:
            0 = nao informar ao carregar (no modo Key fala as duas), 1 = Camelot ("8A"), 2 = notacao musical
            ("Lá menor"), 3 = cifra falada ("A menor"), 4 = ambas ("Lá menor, 8A", como antes).
            Sem escolha gravada, vem da caixa antiga: marcada = 4, desmarcada = 0. */
        int keyFormat();               void setKeyFormat (int);
        void forgetKeyFormat();        // volta a seguir a caixa antiga (testes)
        bool speakYearOnLoad();        void setSpeakYearOnLoad (bool);       // ". Ano 1993" ao carregar (desmarcada)
        bool keyLockOnStart();         void setKeyLockOnStart (bool);        // trava de tom ligada ao abrir o CAF-DJ
        bool nvdaVoiceInPhones();      void setNvdaVoiceInPhones (bool);     // voz do NVDA no fone (complemento cafdjFone)
        /** Quanto a voz do NVDA abaixa (%) com o knob de fone da mesa no zero: 0 a 95, de 5 em 5; comeca em 80 (0.75-beta5). */
        int nvdaVoiceKnobDrop();       void setNvdaVoiceKnobDrop (int);
        bool speakDurationOnLoad();    void setSpeakDurationOnLoad (bool);   // ". Duração 3 minutos..." ao carregar
        bool speakLoopInOut();         void setSpeakLoopInOut (bool);        // "Loop In A", "Loop A, 2 segundos"

        /** Curva do crossfader: 0 = suave, 1 = completa (padrao), 2 = corte. */
        int crossfaderCurve();          void setCrossfaderCurve (int);
        int eqRange();                  void setEqRange (int);   // 0 = isolador (corte total), 1 = equalizador ate -26 dB
        /** Vinyl mode: com a faixa parada, o jog toca o som enquanto gira. Padrao: sim. */
        bool vinylMode();               void setVinylMode (bool);
        /** Vinyl mode de cada deck (beta4), so enquanto o programa esta aberto: o botao Scratch muda
            so o deck dele, como em todo programa de DJ (pedido do DJ, 01/12). Ao abrir, os dois decks
            comecam como a caixa do Config (vinylMode); mudar a caixa muda os dois. */
        bool vinylModeDeck (int deck);  void setVinylModeDeck (int deck, bool);
        /** Falar a posicao ao girar o jog com a faixa parada. Padrao: sim. */
        bool speakJogPosition();        void setSpeakJogPosition (bool);
        /** Soltar o jog girando para tras (vinyl mode) faz o backspin: o disco ainda volta um pouco antes
            da musica seguir. Desligado: a musica segue na hora. Padrao: sim. */
        bool jogBackspin();             void setJogBackspin (bool);
        /** Hot cue na controladora com o deck parado: toca dali (como pelo teclado). Padrao: nao (fica parado no ponto). */
        /** Eco que acompanha o backspin e a freada: 0 = normal, 1 = leve, 2 = sem eco. Padrao: normal. */
        int stopEffectEcho();           void setStopEffectEcho (int);
        /** Ao carregar, por a agulha onde o som comeca. Padrao: sim. */
        bool autoGain();                void setAutoGain (bool);        // ganho automatico por faixa (-14 LUFS)
        int masterLevelDb();            void setMasterLevelDb (int);    // nivel do master: 0, -3, -6, -9 ou -12 dB
        bool speakTempoBpm();           void setSpeakTempoBpm (bool);   // fader de tempo da controladora fala o BPM ("126 BPM")
        bool stopLoopMidi();            void setStopLoopMidi (bool);    // fechar o loopMIDI enquanto o CAF-DJ estiver aberto
        int interfaceSize();            void setInterfaceSize (int);    // tamanho da interface: 0 = automatica, 1 a 4 = 100% a 175% (beta2)
        bool drawWithCpu();             void setDrawWithCpu (bool);     // desenhar a tela pelo processador, sem a placa de video (beta3, ligado sozinho pelo vigia)
        bool startAtSound();            void setStartAtSound (bool);

        /** Inverter o fader de tempo da Numark, da Hercules e dos mapeamentos do usuario. Padrao: nao. */
        bool controllerTempoInverted();
        void setControllerTempoInverted (bool);

        // --- Sampler ---
        /** Lugares escolhidos para os sons ("arquivo<TAB>lugar" por linha). */
        // Sampler: sons com Loop e com Sync (um nome de arquivo por linha), modo dos pads e Quantize.
        juce::String samplerLoops();   void setSamplerLoops (const juce::String&);
        juce::String samplerSyncs();   void setSamplerSyncs (const juce::String&);
        /** Nomes dos sons que vieram com o CAF-DJ e ja foram instalados uma vez (o que o DJ apagou nao volta). */
        juce::String samplerBundledInstalled();   void setSamplerBundledInstalled (const juce::String&);
        /** Pasta dos sons do sampler: Musicas\\Samples do Windows (nao muda com a pasta padrao da Biblioteca). */
        juce::File samplesFolder();     void setSamplesFolder (const juce::File&);
        /** Pastas Samples antigas (dentro da pasta padrao) cujos sons ja foram trazidos. */
        juce::String samplesAdopted();  void setSamplesAdopted (const juce::String&);
        int samplerMode();             void setSamplerMode (int);      // 0 liga e desliga, 1 segurar, 2 stutter, 3 toca a cada toque
        // Grupos do sampler (cada linha de 4 pads): modo, volume (0 a 1) e corte (0 nenhum, 1 todo o grupo, 2 so os marcados).
        int samplerGroupMode (int group);       void setSamplerGroupMode (int group, int mode);
        float samplerGroupVolume (int group);   void setSamplerGroupVolume (int group, float volume);
        int samplerGroupChoke (int group);      void setSamplerGroupChoke (int group, int choke);
        juce::String samplerChokes();  void setSamplerChokes (const juce::String&);   // sons marcados para o corte
        /** Pads do Deck B da FLX4 tocam a pagina seguinte do sampler (16 pads de uma vez). Padrao: sim. */
        bool samplerSixteenPads();     void setSamplerSixteenPads (bool);
        bool samplerQuantize();        void setSamplerQuantize (bool);
        juce::String samplerPads();
        void setSamplerPads (const juce::String&);
        /** Volume do sampler, 0 a 1. Padrao: 0,8. */
        float samplerVolume();
        void setSamplerVolume (float);

        // --- Saidas da placa ---
        /** Par de saidas do master e dos fones: 0 = canais 1 e 2, 1 = canais 3 e 4, e assim por diante.
            Padrao: master 1 e 2, fones 3 e 4. */
        int masterPair();
        void setMasterPair (int);
        int phonesPair();
        void setPhonesPair (int);
        /** Os mesmos valores, para ler na thread de audio sem travar. */
        int masterPairNow();
        int phonesPairNow();

        /** Master em mono (esquerda e direita iguais): para som de pista ligado num canal so,
            ou caixas espalhadas pelo salao. A gravacao continua em estereo. */
        bool masterMono();
        void setMasterMono (bool);
        bool masterMonoNow();       // para a thread de audio

        /** Microfone da controladora (FLX4: o microfone chega pelo USB e o CAF-DJ mistura no master). */
        bool micEnabled();
        void setMicEnabled (bool);

        juce::File autoCafLastFolder();
        void setAutoCafLastFolder (const juce::File&);
    }
}
