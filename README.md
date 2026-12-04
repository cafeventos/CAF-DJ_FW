# CAF-DJ for Windows

**CAF-DJ: Cadê a Faixa DJ?** Software de DJ acessível, feito para ser usado com leitor de tela (NVDA) desde o início.
Idealizado por DJ Anderson Farias para aproximar mais pessoas cegas ou com baixa visão do universo da discotecagem.

Site e suporte: <https://www.cafeventos.com.br/cafdjfw>

![Tela do CAF-DJ: Deck A verde à esquerda, mixer azul e branco no meio, Deck B amarelo à direita](docs/tela.png)

![DJ avatar dançando: DJ negro de óculos escuros com armação rosa](docs/avatar.png)

![Janela do Auto-CAF, a mixagem automática](docs/autocaf.png)

## Usar

- Instruções de uso, atalhos e notas de cada versão: [LEIA-ME.txt](LEIA-ME.txt)
- Para pedir ajuda ou relatar um problema, use o formulário do site. No programa, o botão
  **Gerar Logs** (Config, guia Avançado) junta os registros num arquivo .zip para enviar junto.

## Contribuir

- **Traduções:** os arquivos de idioma ficam na pasta [lang](lang). O próprio programa tem um editor
  de tradução, frase por frase (Config, guia Idiomas, botão "Traduzir o CAF-DJ").
- **Código:** C++17 com [JUCE](https://juce.com) 8 e CMake. No Windows, `compilar.bat` compila tudo.
  Cada compilação no GitHub roda os testes automáticos (veja [Tests/LEIA-ME-TESTES.txt](Tests/LEIA-ME-TESTES.txt)).

## Licença

GNU AGPL versão 3 (veja [LICENCA.txt](LICENCA.txt), com os componentes de terceiros e os créditos,
entre eles o Mixxx, o JUCE, a SoundTouch, o demucs.cpp e o modelo Demucs).
