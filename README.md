# ⚡ ZXZ Charge

[![Open Source · GPL v3+](https://img.shields.io/badge/Open_Source-GPL_v3%2B-198754?style=flat&logo=opensourceinitiative&logoColor=white)](https://github.com/andrezxz/ZXZ-Charge/blob/main/LICENSE)
[![Versão mais recente](https://img.shields.io/github/v/release/andrezxz/ZXZ-Charge?label=vers%C3%A3o&color=7957D5&logo=github)](https://github.com/andrezxz/ZXZ-Charge/releases/latest)
[![Downloads do instalador](https://img.shields.io/github/downloads/andrezxz/ZXZ-Charge/total?filter=*.exe&label=downloads&color=087E8B)](https://github.com/andrezxz/ZXZ-Charge/releases)
[![Windows 10 e 11 x64](https://img.shields.io/badge/Windows-10_%7C_11_x64-0078D4?style=flat)](#instalação)
[![C++17](https://img.shields.io/badge/C%2B%2B-17-00599C?logo=cplusplus&logoColor=white)](https://github.com/andrezxz/ZXZ-Charge/tree/main/src)

**A bateria dos seus periféricos à vista. O mouse pronto para cada jogo.**

Aplicativo inteligente e leve, feito em **C++** para Windows 10 e 11. Acompanhe a porcentagem de bateria dos seus periféricos sem fio direto na barra de tarefas.

**[⬇ Baixar para Windows x64](https://github.com/andrezxz/ZXZ-Charge/releases/download/v2.1.1/ZXZ-Charge-2.1.1-Windows-x64.exe)** · [Versões e verificação SHA-256](https://github.com/andrezxz/ZXZ-Charge/releases/latest) · [Relatar um problema](https://github.com/andrezxz/ZXZ-Charge/issues)

![Indicador de bateria e frequência na barra de tarefas](docs/barra.png)

## Funcionalidades

- **🔋 Bateria e alertas** — Veja a carga de mouses, teclados, fones e controles compatíveis. Escolha quando receber um aviso de bateria baixa.
- **🎮 Perfis por jogo** — Escolha 1.000, 2.000, 4.000 ou 8.000 Hz para cada jogo. Ao minimizar, fechar ou trocar de janela, o mouse volta a 1.000 Hz.
- **📊 Teste de movimento** — Mova o mouse por cinco segundos para ver o pico de eventos por segundo registrado pelo Windows.
- **🍃 Economia de bateria** — Se quiser, limite a frequência a 1.000 Hz quando a carga chegar a 20%.
- **🎨 Personalização** — Escolha entre quatro temas e ajuste o tamanho e as informações do indicador.
- **🎵 Miniplayer opcional** — Controle o YouTube Music pela barra de tarefas com a extensão incluída.

> A troca automática e o teste exigem um mouse e um receptor compatíveis com o aplicativo. O suporte a 8.000 Hz por si só não garante compatibilidade. A leitura de bateria funciona em mais dispositivos.

## Instalação

1. Baixe o instalador acima. Se já usa uma cópia portátil, escolha **Sair** no menu antes de instalar.
2. Execute o arquivo e escolha se deseja iniciar o aplicativo com o Windows. O instalador ainda não possui assinatura digital.
3. Clique no indicador para abrir o painel. Use a engrenagem para personalizar a barra e configurar seus jogos.

O instalador inclui o código-fonte e a licença. A instalação é por usuário e dispensa Python e Node.js.

## Privacidade e atualizações

As preferências ficam na conta local do Windows. O instalador compartilhável não inclui o nome da conta proprietária nem credenciais. Por padrão, a instalação sem canal configurado oferece comparação local de versões.

No computador do mantenedor, os valores de Registro em `HKCU\Software\ZXZCharge` definem o canal. `ReleaseOwner` é o nome do proprietário no GitHub (texto). `PrivateChannel` (DWORD) igual a 1 consulta tags estáveis do repositório privado usando o Git for Windows instalado em Program Files e uma sessão já autenticada. Use 0 apenas em repositórios públicos para consultar o GitHub Releases por HTTPS. Reinicie o aplicativo após configurar. A consulta ocorre uma vez por dia e pode ser desativada em **Atualizações**. Nenhum instalador é baixado ou executado automaticamente.

O miniplayer é opcional. Ative-o no menu, carregue a pasta `extension` da instalação como extensão sem compactação no Chrome ou Edge e recarregue a aba do YouTube Music. A extensão transmite título, artista e estado de reprodução ao aplicativo local em 127.0.0.1. Use os arquivos do mesmo pacote. O identificador de integração do pacote não é um segredo de autenticação.

## Compilação

Use LLVM-MinGW x64 com g++ e windres no PATH. Execute `build.bat` para compilar o aplicativo. Para gerar um pacote isolado, use PowerShell 7 e `./scripts/package.ps1 -Compiler "caminho para ISCC.exe"` com Inno Setup 6.7.3. O script testa a comparação de versões e cria o instalador e a soma SHA-256 em `dist`. O fluxo **Windows x64** do GitHub Actions também gera esses arquivos.

## Créditos e licença

Adaptação do [Wireless Device Battery Monitor](https://github.com/krisgfx9/Wireless-Device-Battery-Monitor/tree/bbb5c75f4aaca0adc85fd56fcf377b78ea680f4f), de krisgfx9 e colaboradores. As mudanças desta edição, feitas em 17 de novembro de 2026, incluem nome e identidade roxa, menus em português, limite de bateria baixa ajustável e compilação com LLVM-MinGW, painel nativo, modo econômico e reaproveitamento dos indicadores quando a leitura permanece igual e miniplayer com extensão para o YouTube Music, exibição independente, três larguras, prioridade de dispositivo, alertas individuais com silêncio automático e suporte a múltiplas barras com espelhamento da área de notificação. Distribuído sob a GNU GPL v3 ou posterior; consulte `LICENSE` e os [créditos dos protocolos](https://github.com/krisgfx9/Wireless-Device-Battery-Monitor#credits).
