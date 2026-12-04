@echo off
rem CAF-DJ: instala o certificado de teste (gratuito) para o Windows aceitar o CAF-DJ-teste.msix.
rem Basta uma vez por computador. O Windows pede permissao de administrador (Controle de Conta de Usuario).
rem O certificado vai para "Pessoas Confiaveis" do computador: so serve para instalar pacotes do CAF-DJ de teste.
powershell -NoProfile -Command "Start-Process powershell -Verb RunAs -Wait -ArgumentList '-NoProfile -Command Import-Certificate -FilePath ''%~dp0CAF-DJ-teste.cer'' -CertStoreLocation Cert:\LocalMachine\TrustedPeople | Out-Null'"
echo.
echo Pronto. Agora abra o arquivo CAF-DJ-teste.msix para instalar.
pause
