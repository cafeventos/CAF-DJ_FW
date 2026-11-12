@echo off
setlocal EnableExtensions
title Compilando CAF-DJ for Windows
cd /d "%~dp0"

set "LOG=%~dp0compilar_log.txt"
set "SAIDA=%~dp0CAF-DJ_pronto"
set "NVDA_URL=https://download.nvaccess.org/releases/2024.4/nvda_2024.4_controllerClient.zip"

echo.
echo CAF-DJ for Windows - compilacao automatica
echo.
echo Este processo instala ferramentas gratuitas da Microsoft e baixa arquivos da internet.
echo Na primeira vez pode levar de 20 a 60 minutos. Nas proximas, poucos minutos.
echo O Windows pode pedir permissao de administrador. Responda Sim.
echo.
echo Pressione qualquer tecla para comecar, ou feche esta janela para cancelar.
pause >nul

echo Registro da compilacao do CAF-DJ > "%LOG%"
date /t >> "%LOG%"
time /t >> "%LOG%"

rem ------------------------------------------------------------------
rem Passo 1: winget
rem ------------------------------------------------------------------
where winget >nul 2>nul
if errorlevel 1 goto sem_winget

rem ------------------------------------------------------------------
rem Passo 2: CMake
rem ------------------------------------------------------------------
echo.
echo Passo 1 de 4: verificando o CMake.
set "CMAKE_EXE="
if exist "%ProgramFiles%\CMake\bin\cmake.exe" set "CMAKE_EXE=%ProgramFiles%\CMake\bin\cmake.exe"
if defined CMAKE_EXE goto tem_cmake
where cmake >nul 2>nul
if not errorlevel 1 set "CMAKE_EXE=cmake"
if defined CMAKE_EXE goto tem_cmake

echo Instalando o CMake. Aguarde.
winget install --id Kitware.CMake -e --silent --accept-source-agreements --accept-package-agreements >> "%LOG%" 2>&1
if exist "%ProgramFiles%\CMake\bin\cmake.exe" set "CMAKE_EXE=%ProgramFiles%\CMake\bin\cmake.exe"
if not defined CMAKE_EXE goto falha_cmake

:tem_cmake
echo CMake pronto.

rem ------------------------------------------------------------------
rem Passo 3: compilador C++ da Microsoft (Build Tools)
rem ------------------------------------------------------------------
echo.
echo Passo 2 de 4: verificando o compilador C++ da Microsoft.
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
set "VSPATH="
call :procura_vs
if defined VSPATH goto tem_vs

echo Instalando o Visual Studio Build Tools. Esta e a etapa mais demorada.
echo Uma janela de progresso da Microsoft pode aparecer. Nao precisa mexer nela.
winget install --id Microsoft.VisualStudio.2022.BuildTools -e --accept-source-agreements --accept-package-agreements --override "--wait --passive --norestart --add Microsoft.VisualStudio.Workload.VCTools --includeRecommended" >> "%LOG%" 2>&1
call :procura_vs
if not defined VSPATH goto falha_vs

:tem_vs
echo Compilador pronto.

rem ------------------------------------------------------------------
rem Passo 4: compilar o CAF-DJ
rem ------------------------------------------------------------------
echo.
echo Passo 3 de 4: compilando o CAF-DJ. Na primeira vez o JUCE tambem e baixado.
"%CMAKE_EXE%" -S . -B build -A x64 >> "%LOG%" 2>&1
if errorlevel 1 goto falha_compilar
"%CMAKE_EXE%" --build build --config Release --parallel >> "%LOG%" 2>&1
if errorlevel 1 goto falha_compilar

if not exist "%SAIDA%" mkdir "%SAIDA%"
copy /y "build\CAFDJ_artefacts\Release\CAF-DJ.exe" "%SAIDA%\CAF-DJ.exe" >> "%LOG%" 2>&1
if errorlevel 1 goto falha_compilar
copy /y "LEIA-ME.txt" "%SAIDA%\LEIA-ME.txt" >nul 2>nul
rem Samples do CAF-DJ (sons proprios): vao para a pasta Samples do DJ na primeira vez.
xcopy /y /i /q "samples\Samples CAF-DJ" "%SAIDA%\Samples CAF-DJ" >nul 2>nul
rem Complemento do NVDA (voz no fone): o .nvda-addon e um zip com o manifest.ini na raiz.
powershell -NoProfile -Command "Compress-Archive -Force 'nvda-addon/*' 'CAF-DJ-fone.zip'; Move-Item -Force 'CAF-DJ-fone.zip' '%SAIDA%\CAF-DJ-fone.nvda-addon'" >> "%LOG%" 2>&1
echo Programa compilado.

rem ------------------------------------------------------------------
rem Passo 5: ligacao direta com o NVDA
rem ------------------------------------------------------------------
echo.
echo Passo 4 de 4: baixando a ligacao direta com o NVDA.
if exist "%SAIDA%\nvdaControllerClient.dll" goto tem_nvda
powershell -NoProfile -ExecutionPolicy Bypass -Command "$ErrorActionPreference='Stop'; $ProgressPreference='SilentlyContinue'; [Net.ServicePointManager]::SecurityProtocol='Tls12'; Invoke-WebRequest -Uri '%NVDA_URL%' -OutFile 'build\nvda_client.zip'; Expand-Archive -Force 'build\nvda_client.zip' 'build\nvda_client'; $d = Get-ChildItem 'build\nvda_client' -Recurse -Filter 'nvdaControllerClient*.dll' | Where-Object { $_.FullName -match 'x64|64\.dll' } | Select-Object -First 1; if (-not $d) { exit 1 }; Copy-Item $d.FullName '%SAIDA%\nvdaControllerClient.dll' -Force" >> "%LOG%" 2>&1
if errorlevel 1 goto aviso_nvda

:tem_nvda
echo Ligacao com o NVDA pronta.
goto sucesso

:aviso_nvda
echo.
echo Aviso: nao consegui baixar a ligacao com o NVDA.
echo O CAF-DJ funciona mesmo assim, mas os avisos falados usarao a voz do Windows.
echo Tente rodar este arquivo de novo mais tarde.

:sucesso
echo.
echo Pronto! O CAF-DJ esta na pasta CAF-DJ_pronto, ao lado deste arquivo.
echo Pressione qualquer tecla para abrir o CAF-DJ agora.
pause >nul
start "" "%SAIDA%\CAF-DJ.exe"
exit /b 0

rem ------------------------------------------------------------------
rem Rotinas e mensagens de erro
rem ------------------------------------------------------------------
:procura_vs
set "VSPATH="
if not exist "%VSWHERE%" exit /b 0
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSPATH=%%i"
exit /b 0

:sem_winget
echo.
echo ERRO: o winget nao foi encontrado neste Windows.
echo Abra a Microsoft Store, procure por Instalador de Aplicativo, atualize, e rode este arquivo de novo.
goto fim_erro

:falha_cmake
echo.
echo ERRO: nao consegui instalar o CMake.
goto fim_erro

:falha_vs
echo.
echo ERRO: o compilador da Microsoft nao foi instalado.
echo Se o Windows pediu para reiniciar, reinicie e rode este arquivo de novo.
goto fim_erro

:falha_compilar
echo.
echo ERRO: a compilacao falhou.
goto fim_erro

:fim_erro
echo.
echo Os detalhes estao no arquivo compilar_log.txt, nesta mesma pasta.
echo Envie esse arquivo para o Claude e ele corrige o problema.
echo.
echo Pressione qualquer tecla para fechar.
pause >nul
exit /b 1
