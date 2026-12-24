# ZXZ Charge

**Bateria e polling rate na barra de tarefas do Windows 10 e 11 x64.**

[Baixar o instalador](../../releases/latest) · [Histórico de versões](../../releases) · [Relatar um problema](../../issues)

![Painel com perfil de 8.000 Hz](docs/painel.png) ![Tema claro](docs/claro.png)

## Instalação

Abra o instalador da versão mais recente e selecione os atalhos desejados. Se já usa uma cópia portátil, escolha **Sair** no menu da barra antes de instalar. O instalador inclui o código-fonte e a licença. A instalação é por usuário. Não é necessário ter Python ou Node.js para usar o aplicativo.

![Exemplo do indicador](docs/barra.png)

Clique no indicador para abrir o painel. A engrenagem e o botão direito abrem as configurações.

| Recurso | Como usar |
| --- | --- |
| Valorant | Selecione 1.000, 2.000, 4.000 ou 8.000 Hz. Ao sair do jogo ou perder o foco, a taxa volta a 1.000 Hz. |
| Outros jogos | Escolha o CS2 ou adicione um executável. A identificação usa o nome do arquivo. |
| Testar Hz | Mova o mouse em círculos por cinco segundos. O resultado é o pico de eventos de movimento recebidos por segundo. |
| Bateria | Ajuste os alertas por dispositivo ou ative o limite opcional de 1.000 Hz com até 20% de carga. |
| Aparência | Escolha o tema, o tamanho e os dados que aparecem na barra. |

A troca de frequência foi implementada para o **DELUX M900 Pro 8K** com receptor compatível. Outros dispositivos podem oferecer apenas a leitura de bateria. Consulte a [lista de referência do projeto original](https://github.com/krisgfx9/Wireless-Device-Battery-Monitor#supported-devices).

## Privacidade e atualizações

As preferências ficam na conta local do Windows. O instalador compartilhável não inclui o nome da conta proprietária nem credenciais. Por padrão, a instalação sem canal configurado oferece comparação local de versões.

No computador do mantenedor, os valores de Registro em `HKCU\Software\ZXZCharge` definem o canal. `ReleaseOwner` é o nome do proprietário no GitHub (texto). `PrivateChannel` (DWORD) igual a 1 consulta tags estáveis do repositório privado usando o Git for Windows instalado em Program Files e uma sessão já autenticada. Use 0 apenas em repositórios públicos para consultar o GitHub Releases por HTTPS. Reinicie o aplicativo após configurar. A consulta ocorre uma vez por dia e pode ser desativada em **Atualizações**. Nenhum instalador é baixado ou executado automaticamente.

O miniplayer é opcional. Ative-o no menu, carregue a pasta `extension` da instalação como extensão sem compactação no Chrome ou Edge e recarregue a aba do YouTube Music. A extensão transmite título, artista e estado de reprodução ao aplicativo local em 127.0.0.1. Use os arquivos do mesmo pacote. O identificador de integração do pacote não é um segredo de autenticação.

## Compilação

Use LLVM-MinGW x64 com g++ e windres no PATH. Execute `build.bat` para compilar o aplicativo. Para gerar um pacote isolado, use PowerShell 7 e `./scripts/package.ps1 -Compiler "caminho para ISCC.exe"` com Inno Setup 6.7.3. O script testa a comparação de versões e cria o instalador e a soma SHA-256 em `dist`. O fluxo **Windows x64** do GitHub Actions também gera esses arquivos.

## Créditos e licença

Adaptação do [Wireless Device Battery Monitor](https://github.com/krisgfx9/Wireless-Device-Battery-Monitor/tree/bbb5c75f4aaca0adc85fd56fcf377b78ea680f4f), de krisgfx9 e colaboradores. As mudanças desta edição, feitas em 17 de novembro de 2026, incluem nome e identidade roxa, menus em português, limite de bateria baixa ajustável e compilação com LLVM-MinGW, painel nativo, modo econômico e reaproveitamento dos indicadores quando a leitura permanece igual e miniplayer com extensão para o YouTube Music, exibição independente, três larguras, prioridade de dispositivo, alertas individuais com silêncio automático e suporte a múltiplas barras com espelhamento da área de notificação. Distribuído sob a GNU GPL v3 ou posterior; consulte `LICENSE` e os [créditos dos protocolos](https://github.com/krisgfx9/Wireless-Device-Battery-Monitor#credits).
