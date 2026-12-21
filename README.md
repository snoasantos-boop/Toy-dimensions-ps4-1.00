# legodimensions_toypad

Plugin **GoldHEN** para PS4 que cria um **toy pad virtual** do LEGO Dimensions, para jogar sem o pad físico.
Alvo: **LEGO Dimensions, versão 1.00 do jogo** (configurável).

> **Estado: v0.1.0, experimental.** O núcleo do protocolo (`core/`) é testado no PC. A parte que se
> encaixa no PS4 (`plugin/`) foi escrita a partir da API do libusb e **ainda não foi testada num
> console**. Por isso o plugin grava um log detalhado: o fluxo é rodar, olhar `log.txt` e ajustar.

## Como funciona

```
jogo ──(libSceUsbd)──► plugin (intercepta sceUsbd*) ──► core/toypad_core.c ──► caixa de tags (.bin)
```

* `core/` – emulador do toy pad (VID 0E6F, PID 0241): despertar, seed/challenge (B1/B3), modelo (D4),
  leitura/escrita de páginas (D2/D3), lista de tags (D0), cores, eventos de entrada/saída de tag.
  Criptografia de personagem (TEA com chave derivada do UID) incluída.
* `plugin/usb_hooks.c` – faz o jogo enxergar um dispositivo USB `0E6F:0241` e responde às transferências.
* `plugin/main.c` – config, carga das tags, versão do jogo, controle em tempo de execução.
* `tools/gen_tag.c` – cria arquivos de tag (personagem/veículo) com UID aleatório.

## 1. Subir no GitHub

```bash
cd legodimensions_toypad
git init && git add . && git commit -m "legodimensions_toypad 0.1.0"
git branch -M main
git remote add origin https://github.com/SEU_USUARIO/legodimensions_toypad.git
git push -u origin main
```

Em **Actions** o workflow `build` roda sozinho: testes do núcleo, comparação com o `node-ld` e
compilação do `.prx` (baixa o OpenOrbis Toolchain e o GoldHEN SDK). O `.prx` fica em *Artifacts*.

## 2. Compilar na sua máquina (Linux)

```bash
export OO_PS4_TOOLCHAIN=/caminho/OpenOrbis-PS4-Toolchain
git clone --depth 1 https://github.com/GoldHEN/GoldHEN_Plugins_SDK third_party/GoldHEN_Plugins_SDK
make            # -> build/legodimensions_toypad.prx
make test       # testes do núcleo (rodam em qualquer PC)
make tools      # -> ./gen_tag
```

Se o link falhar com a sua versão do toolchain, compare as flags com o Makefile de um plugin oficial
(<https://github.com/GoldHEN/GoldHEN_Plugins_Repository>).

## 3. Instalar no PS4

1. Copie `build/legodimensions_toypad.prx` para `/data/GoldHEN/plugins/`.
2. Copie a pasta `config/legodimensions/` para `/data/GoldHEN/legodimensions/`.
3. Edite `/data/GoldHEN/plugins.ini` (veja `config/plugins.ini.example`) e troque `CUSAxxxxx` pelo ID
   do seu LEGO Dimensions.
4. Crie as tags no PC e copie os `.bin` para `/data/GoldHEN/legodimensions/tags/`:
   ```bash
   ./gen_tag char 1   batman.bin      # personagem (ID começa em 1)
   ./gen_tag veh  1123 ghosttrap.bin  # veículo/acessório (1123 = Ghost Trap)
   ./gen_tag info batman.bin
   ```
   Os IDs estão em <https://github.com/Ellerbach/LegoDimensions/wiki>.
5. Liste no `tags.txt`, com a posição inicial se quiser:
   ```
   batman.bin center
   ghosttrap.bin left
   ```
6. Abra o jogo. Com o pad virtual ativo, as tags de `tags.txt` aparecem no pad.

## 4. Controle durante o jogo

Escreva comandos em `/data/GoldHEN/legodimensions/control.txt` (FTP). O plugin lê a cada 250 ms e apaga o arquivo:

```
place batman.bin left      # center | left | right (ou 1, 2, 3)
remove batman.bin
load outro.bin
clearlog
```

`status.txt` mostra o que está no pad e os contadores de quadros trocados. Upgrades de veículo que o
jogo gravar são salvos de volta no `.bin`.

## 5. Versão 1.00 do jogo

O plugin lê `proc_info.version` e só liga se for igual a `game_version` de `config.ini` (padrão `01.00`).
Como as chamadas são interceptadas por **nome de função** da `libSceUsbd` (e não por endereço fixo do
executável), não há offsets por versão para atualizar. Outras versões funcionam trocando
`game_version` ou usando `enforce_version=0`.

## 6. Se não funcionar: o que me mandar

Rode o jogo uns 30 segundos e envie `/data/GoldHEN/legodimensions/log.txt` e `status.txt`.

| O que o log mostra | Significado |
|---|---|
| `0 funções interceptadas` / `[--] ... não encontrado` | O jogo (ou o PS4) usa outra API USB; preciso dos nomes que existem |
| `GetDeviceList` aparece, mas nenhum `Open` | O jogo não achou o pad na enumeração (descritor/ID) |
| `Open` e `Claim` ok, mas sem `jogo->pad` | Transferências por outra função (ex.: HID) |
| `jogo->pad` com `55 .. B0`, sem resposta | Problema no ciclo leitura/escrita |
| `cmds desconhecidos` > 0 em `status.txt` | Comando que o núcleo ainda não trata (me envie o byte) |

## Testes

```bash
make test
npm pack node-ld && mkdir ref && tar xzf node-ld-*.tgz -C ref
LD_DIST=$PWD/ref/package/dist/lib node tests/crosscheck.js   # compara com a implementação de referência
```

## Créditos e licença

Protocolo: [Ellerbach/LegoDimensions](https://github.com/Ellerbach/LegoDimensions) (documentação) e
[ags131/node-ld](https://github.com/ags131/node-ld) (ISC; chave do pad, Burtle e derivação de chave das tags).
SDK: [GoldHEN Plugins SDK](https://github.com/GoldHEN/GoldHEN_Plugins_SDK). Este projeto: MIT.
LEGO e LEGO Dimensions são marcas da LEGO Group / Warner Bros.; projeto de fã, sem vínculo com elas.
Use com o jogo que você possui.
