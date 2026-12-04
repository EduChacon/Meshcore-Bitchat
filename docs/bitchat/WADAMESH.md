# T-Deck e T-Deck Plus com WadaMesh e a ponte Bitchat (experimental)

[WadaMesh](https://github.com/ALLFATHER-BV/wadamesh) é um firmware MeshCore com tela de toque para o
T-Deck e o T-Deck Plus: mapa, conversas, contatos e canais na tela, com teclado e trackball, além do
aplicativo MeshCore pelo Bluetooth. A partir da `bitchat0.23`, cada versão da ponte traz também o
WadaMesh com a ponte Bitchat embutida.

**Ainda não funcionou em aparelho.** Até a `bitchat1.2.1`, o arquivo reiniciava em ciclo no T-Deck
Plus, na primeira partida do Bluetooth: uma parte do WadaMesh era montada com a peça de Bluetooth do
núcleo, e não com a da ponte. A `bitchat1.2.2` corrigiu isso; a `bitchat1.2.3` passa ao WadaMesh
`beta_110`. Compila, mas não foi ligada em aparelho: antes de gravar, guarde uma cópia do rádio
(abaixo).

## O que funciona como nas outras pontes

a) Texto público do `#mesh` do Bitchat sai no canal `#bitchat` do MeshCore, e o contrário.

b) **Na tela do T-Deck**, o canal `#bitchat` mostra as mensagens que vêm do Bitchat, com o nome de
quem escreveu, e o que você digita nele vai também para os celulares com Bitchat por perto.

c) Os comandos (`!ponte`, `!ponte guia`, `!ponte bateria`, `!ponte teste` e os demais) valem digitados
no canal, na tela do T-Deck ou no aplicativo MeshCore. A resposta aparece no próprio canal e não sai
pelo LoRa.

d) Os pagamentos Cashu pelo LoRa, como nas outras pontes ([guia](CASHU.md)).

## O que é diferente

a) **Não há página da ponte no menu do WadaMesh.** O estado se vê com `!ponte` no canal.

b) **Rádio de fábrica do Brasil.** O arquivo publicado começa em 923,125 MHz, como os pacotes do
Brasil das outras pontes, se o T-Deck nunca tiver sido configurado. Um T-Deck que já tinha
WadaMesh guarda a configuração de antes; confira o rádio nos ajustes.

c) **Bluetooth e Wi-Fi.** O WadaMesh desliga o Bluetooth em alguns momentos por causa do Wi-Fi (por
exemplo, ao reconectar o Wi-Fi ou ao atualizar pelo Wi-Fi). Enquanto o Bluetooth estiver
desligado, a ponte fica parada e volta sozinha depois.

d) **Espaço.** O firmware ocupa 98,9% do espaço reservado a ele (WadaMesh `beta_110` com a ponte):
sobram cerca de 43 KB.

e) **Versão fixa do WadaMesh.** Cada versão da ponte usa um WadaMesh específico, anotado em
`integrations/wadamesh/wadamesh.json`, com o commit do núcleo MeshCore que ele usa (`core_commit`):
a compilação para se o núcleo baixado for outro. Novidades do WadaMesh só chegam quando essa versão
é trocada aqui.

f) **Memória e pilha.** Os buffers da ponte ficam na PSRAM do T-Deck, para não tirar RAM interna do
Bluetooth, do Wi-Fi e da tela; o ciclo principal tem 16 KB de pilha, como nas outras pontes.

g) **Escopo de região.** O texto e os pagamentos que a ponte põe no LoRa saem com o escopo de região
do próprio canal, como o que se digita na tela.

## Instalação

Arquivos da versão: `LilyGo_TDeck_WadaMesh_bitchat-brasil-merged.bin` (instalação completa) e
`LilyGo_TDeck_WadaMesh_bitchat-brasil.bin` (só o programa).

a) **Vindo de outro firmware** (Saitama, MeshCore, Meshtastic): grave o arquivo `-merged.bin` no
endereço `0x0`, por exemplo pelo [ESP Web Tool da Espressif](https://espressif.github.io/esptool-js/),
no Chrome ou no Edge. Se o computador não reconhecer o T-Deck, segure o clique do trackball ao
ligar o cabo (é o botão de partida do chip, pela configuração da placa no WadaMesh). A gravação
completa apaga contatos e canais guardados no aparelho. O gravador da ponte também faz isso:
**Usar um arquivo deste computador...** com o `-merged.bin` e **Instalar do zero**.

b) **Atualizando um T-Deck que já tem este WadaMesh com a ponte, ou o WadaMesh original até a
`beta_111`**, sem perder ajustes, contatos, canais e Wi-Fi (a `beta_111` troca o núcleo pelo
MeshCore 1.19 sem mudar o formato do que é guardado, e este arquivo volta ao núcleo da `beta_110`; um
WadaMesh original mais novo que a `beta_111` pode ter guardado dados num formato que esta versão não
conhece: nesse caso, espere a versão da ponte com ele): o programa (o `.bin` sem `-merged`) vai no endereço `0x10000`, e na mesma gravação
é preciso apagar o registro que diz por qual das duas metades da memória o T-Deck começa (a
partição `otadata`, em `0xE000`, com 8 KB). O T-Deck tem duas metades para o programa, e a
atualização pelo Wi-Fi do WadaMesh grava na metade que não está em uso e passa a começar por ela.
Depois de uma dessas, gravar só o `0x10000` não muda nada: o aparelho continua no programa antigo.
Com o registro apagado, ele começa pela primeira metade, a do `0x10000`.

Faça antes uma cópia do rádio inteiro: ela traz de volta o que havia se algo der errado. A cópia
contém as chaves do rádio; guarde-a só no seu computador.

- **Pelo gravador da ponte** (Mac e Windows, [como usar](README.md#pelo-gravador-mac-e-windows)):
  o WadaMesh não está na lista de aparelhos. Use **Usar um arquivo deste computador...**, escolha
  `LilyGo_TDeck_WadaMesh_bitchat-brasil.bin`, marque **Atualizar** e deixe marcada a cópia
  completa do rádio. O gravador guarda a cópia, lê a tabela de memória do rádio, recusa a
  atualização se a tabela não tiver o programa em `0x10000` ou se o arquivo não couber nele, apaga
  o registro e grava o programa.
- **Pelo terminal**, com o `esptool` (`pip install esptool`): a cópia, um arquivo de 8 KB só com
  `0xFF` (o registro apagado) e a gravação dos dois:

  ```bash
  python -m esptool --chip esp32s3 read_flash 0x0 ALL copia-tdeck.bin
  python -c "open('otadata-vazio.bin', 'wb').write(b'\xff' * 0x2000)"
  python -m esptool --chip esp32s3 write_flash 0xe000 otadata-vazio.bin 0x10000 LilyGo_TDeck_WadaMesh_bitchat-brasil.bin
  ```

  Os endereços são os da tabela de memória deste WadaMesh no T-Deck (`otadata` em `0xE000`, 8 KB;
  `app0` em `0x10000`). Para voltar ao que havia:
  `python -m esptool --chip esp32s3 write_flash 0x0 copia-tdeck.bin`.

Nos dois casos, se o computador não reconhecer o T-Deck, segure o clique do trackball ao ligar o
cabo, como na instalação completa.

Vindo do WadaMesh original, o telefone pode precisar esquecer o T-Deck nos ajustes de Bluetooth e
parear de novo com o aplicativo MeshCore: a ponte usa outra pilha Bluetooth. Se o T-Deck não ligar
ou reiniciar sem parar depois da gravação, grave de volta a cópia completa (pelo terminal, como
acima, ou pelo gravador, com **Usar um arquivo deste computador...**, a cópia e **Instalar do
zero**).

**Não use a atualização pelo Wi-Fi do WadaMesh** com este arquivo: ela instala o WadaMesh original,
sem a ponte, e o T-Deck passa a começar por ele. Para voltar à ponte, grave de novo como acima.

**Volta ao WadaMesh original:** o gravador do próprio WadaMesh,
[flasher.wadamesh.com](https://flasher.wadamesh.com).

## Licença

O WadaMesh é GPL-3.0-or-later, e o arquivo com a ponte também é. O código-fonte correspondente é o
WadaMesh e o núcleo MeshCore dele, nos commits anotados em `integrations/wadamesh/wadamesh.json`,
mais este repositório: a ponte
(`src/helpers/bitchat`), o encaixe (`integrations/wadamesh`) e o roteiro que monta e compila tudo
(`tools/bitchat/build_wadamesh.py`).

## Para quem desenvolve

```bash
python3 tools/bitchat/build_wadamesh.py --region brasil
```

O roteiro baixa o WadaMesh no commit fixado, confere se o núcleo que o WadaMesh baixa é o commit
fixado em `core_commit`, aplica `integrations/wadamesh/bridge.patch` (ganchos nas
mensagens de canal, no envio pela tela e pelo aplicativo, no Bluetooth e no ciclo principal), copia a
ponte e `integrations/wadamesh/src` para dentro dele, deixa de fora o `SerialBLEInterface.cpp` do
núcleo (a ponte traz o seu, com o mesmo serviço e a mesma senha do aplicativo), aplica no NimBLE a
mesma correção de partida das outras pontes e compila. Detalhes em
[integrations/wadamesh/README.md](../../integrations/wadamesh/README.md).
