# MeshCore + Bitchat v1.18.0-bitchat1.2.3

A `bitchat1.2.3` traz as correções de uma revisão geral de segurança e de funcionamento da ponte, do
gravador e da compilação no GitHub. Vale para todos os aparelhos. **Quem usa a ponte deve atualizar.**

## Estado

- **Não foi ligada em aparelho.** As correções foram ensaiadas no computador, com celulares e rádio
  simulados: 1110 verificações do núcleo, 223 da criptografia das conversas privadas,
  8146 dos pagamentos Cashu e 7081 do fluxo completo. Cada correção da ponte ganhou um teste,
  conferido por mutação (o teste falha quando a correção é desfeita); umas poucas linhas de
  reforço, cujo efeito outra parte do código já garante (por exemplo, recalcular quem escreveu logo
  depois de cada mensagem, o que a rotina periódica também faz), não têm teste próprio, nem o
  esquecimento, depois de um dia, da hora do último anúncio de um celular pela conexão dele (só para
  que o relógio interno, que dá a volta em 49,7 dias, não a faça parecer recente), nem a regra de que
  uma conversa nunca usada não conta como em curso (só faria diferença nos 30 minutos depois de ligar
  o rádio). As do
  pareamento Bluetooth dependem da pilha Bluetooth do aparelho: a regra de contagem foi ensaiada
  assim, mas a ligação com a pilha só foi compilada.
- O que foi ensaiado em aparelho nas versões anteriores está na seção da `bitchat1.2`, abaixo.
- **Versões novas do Bitchat.** Desde a última conferência, saíram as versões 2.0.0 a 2.1.3 do
  Bitchat para iPhone; para Android, a mais recente é a 2.2.0. A ponte foi conferida com o 2.1.3 e
  com o 2.2.0 pela leitura do código dos dois aplicativos e com mensagens montadas como eles as
  montam, **não em aparelho**. Disso saíram a correção do texto público do Android e os limites
  listados logo depois dela, nas novidades.

## Novidades na `bitchat1.2.3`

- **Texto público do Android chega ao LoRa.** O Bitchat do Android escreve o texto público para o
  endereço de todos (`FF FF FF FF FF FF FF FF`), e o do iPhone o deixa sem destinatário; a ponte só
  reconhecia o segundo e tratava o primeiro como mensagem a uma pessoa. Assim, o texto público, os
  comandos `!ponte`, o histórico e os pagamentos Cashu que partiam de um Android não passavam pela
  ponte. Agora os dois valem como públicos.
- **Limites com as versões novas do Bitchat** (pela leitura do código, não verificados em aparelho;
  detalhes em "Limites conhecidos", no [guia](https://github.com/EduChacon/Meshcore-Bitchat/blob/main/docs/bitchat/README.md#limites-conhecidos)):
  - **Filtro de spam** (iPhone 2.1.1 ou posterior, Android 2.1.0 ou posterior): o aplicativo
    oculta, sem avisar, parte do texto que vem do LoRa quando o canal está movimentado ou quando a
    ponte entrega o histórico. Para ver tudo, desligue o "filtro de spam" na tela de informações do
    aplicativo.
  - **Android com ponte nRF52:** respostas privadas da ponte com mais de cerca de 165 bytes de texto
    não chegam ao celular.
  - **iPhone 2.0.0 e 2.1.0:** parte das mensagens desses celulares falha na conferência da assinatura;
    convém atualizar o aplicativo.
  - **iPhone 2.0.0 ou posterior:** uma mensagem privada a outro celular pode aparecer como "Levada por
    um amigo que talvez encontre o destinatário" sem que a ponte a leve.
- **Texto longo do Bitchat chega ao LoRa.** O aplicativo Bitchat comprime o texto a partir de 100
  bytes, e a ponte recusava todo texto comprimido, sem contar a perda: quase toda mensagem longa
  ficava só no Bitchat, e um `!ponte sos …` longo era ignorado. Agora a ponte descomprime o texto
  (até 512 bytes) antes de ler o comando e de dividi-lo em até três partes.
- **Ponte em espera continua no túnel.** Quando outra ponte cuida do texto público, esta fica em
  espera; ela descartava também o que chegava pelo túnel, e a conversa entre as casas não abria. Agora
  a espera vale só para o texto público e os pagamentos.
- **Resposta de um contato ao celular que voltou.** A resposta guardada para um celular ia para a
  conexão Bluetooth antiga dele, e só saía quando ele escrevia de novo na conversa com a ponte. Agora o
  anúncio do próprio celular atualiza a conexão.
- **Resposta de um contato só com `@apelido`.** Antes, por 30 minutos, tudo o que o favorito escrevia
  ao rádio ia ao último celular que lhe escrevera, inclusive o que ele queria dizer só ao dono. Agora
  só vai ao Bitchat o que começa com `@apelido`; a primeira mensagem a cada contato (e de novo depois
  de 30 minutos) leva no fim `(responda com @ana)`, quando cabe.
- **Tentativas de `@contato` contam no limite** também quando o nome não existe ou não é favorito,
  para que ninguém descubra os favoritos do dono por tentativa.
- **Quebras de linha viram espaços** no texto público, nos dois sentidos, para que ninguém forje uma
  segunda linha com outro remetente. Também os separadores de linha do Unicode (U+0085, U+2028,
  U+2029), que algumas telas quebram, e também nos apelidos, nos recados, no `sos` e nas mensagens
  diretas entre o Bitchat e os contatos do MeshCore.
- **Espera com quebra de linha:** em espera, a ponte confere se a outra ponte leva o texto dos
  telefones daqui; com uma quebra de linha no texto, procurava a quebra, e a outra ponte a escreve como
  espaço. A ponte saía da espera e mandava o texto em dobro. Agora a comparação trata a quebra como
  espaço dos dois lados, também com uma ponte mais antiga, que a escreve como veio.
- **Linhas da ponte Meshtastic com quem as trouxe:** saem no MeshCore como `MT nome@ponte: texto`,
  em que `ponte` é o apelido, no Bitchat, do telefone que as trouxe. Qualquer telefone pode se
  declarar ponte; o apelido mostra quem foi.
- **Pagamento e túnel se revezam.** As partes de um pagamento ocupavam o rádio por mais de um minuto,
  e uma conversa pelo túnel não abria nesse tempo. Agora as partes do pagamento e os pedaços da
  conversa se alternam.
- **Respostas em português.** `!ponte on`, `off`, `local`, `lora`, `reset`, a recusa no canal Public
  e o estado no `!ponte` respondiam em inglês; agora respondem na língua do comando. O estado vem em
  duas mensagens, para caber inteiro. Na conversa privada, `sos` e `radios`, iguais nas duas línguas,
  respondem na língua da conversa.
- **`!Lora` com maiúscula:** com o prefixo ligado, um `!Lora` corrigido pelo teclado do celular era
  descartado; agora vale como `!lora`.
- **Depois de 49 dias ligado,** o contador de tempo do rádio dá a volta, e três esperas voltavam
  sozinhas: 30 segundos de "LoRa em…", com perda do texto desse tempo; um minuto em que o Bitchat
  não achava o rádio; e 30 minutos em que a ponte ignorava a espera verdadeira. Também voltavam a
  lista do `quem` (rádios de muito antes), o recado da casa (um celular deixava de recebê-lo), a
  presença de um celular que se calara (que segurava o seu ID contra outro aparelho) e a dica
  `(responda com @...)` já dada. Corrigido.
- **Segurança:**
  - **PIN do Bluetooth:** cada pareamento errado revela um pouco do PIN. Depois de três falhas
    (qualquer que seja o PIN digitado, em qualquer conexão, por mais que o pareamento demore; nos
    ESP32, também um pareamento abandonado ou feito sem PIN), o rádio para de aceitar pareamento por
    dez minutos; depois de seis desde que ligou, só volta a aceitar ao ser reiniciado. Assim, qualquer
    pessoa ao alcance consegue fechar o pareamento até o reinício; os aparelhos já pareados continuam
    conectando. Na pausa, o rádio pede um PIN que ninguém conhece: a tentativa feita nesse tempo falha
    sem contar (nos ESP32, conta a de um celular que já estava conectado sem parear quando outro
    aparelho recebeu o PIN), e um pareamento que acerte esse PIN é desfeito, também nos ESP32 quando a
    conexão recebeu antes o PIN verdadeiro, e nos nRF52 quando uma conexão nova muda o PIN no meio do
    pareamento. Nos ESP32 a volta de um aparelho pareado não zera mais a contagem, nem a falha de um
    celular cujo pareamento o rádio esqueceu conta como tentativa. A contagem não sobrevive a um
    reinício: quem suspeitar de tentativas deve trocar o PIN nos ajustes do aplicativo MeshCore. Os
    limites que ficam (o acerto do PIN desconhecido, uma chance em um milhão por tentativa, e o
    pareamento pelo modo antigo nos nRF52) estão nos limites conhecidos do guia.
  - **Conexão do aplicativo:** com o rádio cheio de telefones Bitchat, o dono não conseguia conectar o
    aplicativo MeshCore. Agora a última conexão livre fica para o aplicativo: com ele desconectado,
    até dois telefones Bitchat (um nos nRF52).
  - **Pacotes já vistos:** uma enxurrada de pacotes novos enchia a memória de pacotes já vistos, e a
    ponte deixava de aceitar até os próprios. Agora sai o mais antigo, a memória dura até o tempo em
    que um pacote é aceito (245 segundos; menos sob uma enxurrada, quando sai o mais antigo), e o que
    a ponte ignora não ocupa lugar.
  - **Respostas a pagamentos:** quem tivesse a chave do canal podia fazer a ponte assinar e mandar
    ao LoRa uma resposta a cada pacote inventado, inclusive com data antiga ("chegou tarde"). Agora
    só um pagamento assinado por um celular tem resposta, e as respostas são poucas (três seguidas,
    depois uma por minuto). Um pagamento atrasado segue as mesmas regras de um novo (texto que não é
    token é recusado, não "atrasado"), e cada pagamento tem uma resposta só, também quando uma cópia
    chega de novo repassada por outro celular (com outro número de saltos); essa cópia, enquanto a
    ponte se lembra do pagamento (até 245 segundos; menos sob uma enxurrada de pacotes novos), não
    gasta o limite de respostas. Depois disso, ou
    com outro número de pagamento (que quem manda escolhe), a cópia é respondida e gasta o limite.
  - **Processador:** uma enxurrada de pacotes que exigem conferência de assinatura ocupava a ponte
    sem parar, sobretudo nos nRF52. Agora a pausa depois de cada conferência dura pelo menos o tempo
    dela, e o anúncio da ponte a um aparelho que se inscreve de novo sai no máximo a cada 2 segundos.
  - **Lista de pessoas:** uma conexão Bluetooth ocupa no máximo duas identidades de celular presente,
    e um celular que se anuncia diretamente toma o lugar de identidades só repassadas por outros. O
    número de uma conexão é reaproveitado: o aparelho que pega o número de um celular que acabou de
    sair não toma o ID dele, e um número de conexão não passa de quatro identidades presentes em
    três minutos (quem conecta e desconecta várias vezes, com identidades novas, não enche a lista).
    Chegando a quatro, cede o lugar de presente a identidade mais nova de uma conexão anterior: o
    celular que chega não fica de fora por causa delas, e quem volta muitas vezes perde primeiro os
    próprios lugares. A identidade que cede guarda as chaves (o ID) pelos três minutos, como as
    outras, enquanto continuar na lista: pode ser o celular que acabou de sair. Antes disso, com a
    lista cheia, um celular que se anuncia diretamente pode tomar o lugar dela; se ela for anunciada
    de novo pelo túnel, qualquer anúncio pode tomá-lo com a lista cheia, e a ponte pode descartá-la
    como o celular do túnel ouvido há mais tempo. Uma identidade antiga anunciada de novo numa
    conexão nova conta como nova nela. As identidades além disso ficam como repassadas e não tiram o
    lugar de ninguém. Um celular que escreveu a um contato do LoRa guarda por 30 minutos, mesmo
    calado, o lugar na lista, também quando passa a ser ouvido por outra ponte, e o próprio ID:
    nenhum aparelho o anuncia com outra chave nesse tempo.
  - **Mensagem ao LoRa com o nome de outro:** a conversa privada prova o ID do celular, mas não a
    chave de assinatura nem o apelido anunciados com ele, que qualquer aparelho anuncia. Um aparelho
    que anunciasse antes o ID de um celular, com chave e apelido seus, fazia a mensagem desse celular
    a um contato do LoRa sair com o apelido do aparelho (e a conversa do celular passava a guardar as
    chaves dele). Agora só manda mensagem ao LoRa o celular conectado direto à ponte, cujo último
    anúncio direto chegou pela mesma conexão da conversa privada, depois de ela abrir; os demais
    recebem `Conecte o Bitchat direto a esta ponte e tente de novo em instantes.` Um celular que a
    ponte só ouve por meio de outro não manda mais mensagem ao LoRa, e a confirmação mostra o apelido
    com que a mensagem saiu (`Enviado a Fulano pelo LoRa como [Bitchat ana].`). Limite conhecido: a
    ponte só sabe que um pacote veio direto pela contagem de saltos, que o Bitchat não assina; um
    aparelho conectado à ponte que fique no caminho de um celular e repasse os pacotes dele como
    diretos ainda faz a mensagem sair com o apelido do aparelho, pode receber a resposta escrita ao
    apelido verdadeiro do celular, e o ID do celular fica preso à chave do aparelho até 30 minutos
    depois da última mensagem (itens m e n dos limites conhecidos, no README).
  - **Nome na dica `(responda com @...)`:** a dica mostra o apelido sem colchetes, dois-pontos nem
    caracteres de controle, e até 25 bytes; a resposta com esse nome não chegava ao celular. Agora
    chega, e dois apelidos que ficam iguais assim (ou só diferem em maiúsculas) recebem o começo do
    ID, como no Bitchat; o nome com o começo do ID chega só àquele celular (a nenhum, se outro tiver
    nome e começo de ID iguais), e um apelido que já termina assim ganha o começo do próprio ID. Sem
    ele, vale o nome mais longo (`@Ana Paula SP` chega a `Ana Paula [SP]`, não a `Ana Paula`); entre
    dois celulares com esse nome, recebe o que escreveu ao contato nos últimos 30 minutos, e nenhum
    quando os dois escreveram (ou nenhum); e o nome mais longo não leva a mensagem quando um celular
    de nome mais curto escreveu ao contato, mesmo que o de nome mais longo também tenha escrito (vale
    então o nome com o começo do ID). Quem escreveu guarda o lugar na lista da ponte e o próprio ID
    por 30 minutos, e nenhuma conversa em curso cede o lugar: a ponte guarda oito, no máximo quatro de
    cada celular, e com as oito em curso, ou com quatro do próprio celular, a mensagem a um contato
    que não está entre as conversas dele espera (`Aguarde: conversas pelo LoRa demais em aberto.`);
    o celular que não tem nenhuma recebe esse aviso sem gastar o limite de mensagens. Antes, mensagens
    de outras identidades a outros contatos tiravam dele a conversa (e o lugar); o ID dele, livre,
    podia então ser anunciado com outro apelido, e outra identidade com o mesmo apelido dele ficava
    sozinha com esse nome e recebia a resposta. Limite conhecido: duas identidades, que podem estar
    num só aparelho, ocupam as oito conversas e fazem os outros esperarem enquanto continuarem
    escrevendo e até 30 minutos depois.
  - **Canal da ponte renomeado:** com outro nome no aplicativo, o canal continua com a chave aberta
    do `#bitchat`, e a ponte passou a tratá-lo como aberto (por exemplo, só aceita nele pagamento
    travado), e não mais como privado.
  - **Hora guardada:** uma hora errada acertada uma vez (um ano com dois dígitos) ficava guardada e
    travava a ponte. Agora a ponte ignora hora mais de dez anos depois da compilação, e uma hora
    guardada adiantada é corrigida quando o relógio do rádio recebe uma hora anterior: pelo GPS, ou
    pelo aplicativo MeshCore quando o relógio do rádio está atrasado (o aplicativo não atrasa o
    relógio).
- **Gravador:**
  - **Atualizar** lê antes a tabela de memória do rádio, recusa a atualização se o programa não couber
    em `0x10000` e apaga também o registro de partida (`otadata`). Sem isso, um rádio que já se
    atualizou pelo ar (WadaMesh, repetidor MeshCore) continuava começando pelo programa antigo.
  - A cópia completa do rádio, que contém as chaves dele, fica numa pasta do gravador que não vai
    para a nuvem (antes, em `Documentos`).
  - A janela não fecha durante a gravação (avisa para esperar), e uma gravação interrompida avisa que
    o rádio pode não ligar e diz onde está a cópia.
- **Compilação no GitHub:** ações fixadas por versão exata; a versão só é publicada com todos os
  aparelhos compilados e depois de conferidos os arquivos.
- **WadaMesh `beta_110`** (de `beta_109`), com o núcleo MeshCore fixado por commit. Compila (98,9% do
  espaço do programa); **não foi ligado em aparelho.** A `beta_111`, de teste e posterior, passa o
  WadaMesh ao MeshCore 1.19 e não entrou nesta versão; ela não muda o formato do que o T-Deck guarda,
  e a atualização abaixo vale também para quem está nela.

## Atualizar sem perder dados

- **ESP32 com o MeshCore _companion_ Bluetooth:** o `<aparelho>_bitchat.bin` em `0x10000`, ou o
  gravador com **Atualizar**.
- **T-Deck com WadaMesh:** o `LilyGo_TDeck_WadaMesh_bitchat-brasil.bin` em `0x10000` **e** o
  registro de partida apagado (8 KB em `0xE000`), na mesma gravação; o gravador faz os dois com
  **Usar um arquivo deste computador...** e **Atualizar**
  ([guia](https://github.com/EduChacon/Meshcore-Bitchat/blob/main/docs/bitchat/WADAMESH.md)).
  Mantém identidade, contatos, canais, ajustes e Wi-Fi. O `-merged.bin` em `0x0` apaga tudo.
- **nRF52:** o `.uf2`, como sempre.

## O que veio na `bitchat1.2.2`

A `bitchat1.2.2` mudou só o T-Deck com WadaMesh.

- **T-Deck com WadaMesh e a ponte: corrige a partida em ciclo.** O
  `LilyGo_TDeck_WadaMesh_bitchat-brasil` da `bitchat1.2.1` reiniciava sem parar num T-Deck Plus, na
  primeira partida do Bluetooth. Uma parte do WadaMesh era montada com a peça de Bluetooth do núcleo,
  e não com a da ponte, e a ponte usava uma fila que nunca tinha sido criada. Agora as duas partes
  usam a da ponte, e a compilação para se isso voltar a acontecer.
- **WadaMesh `beta_109`** (de `beta_106`).
- **Atualizar sem perder dados** (texto corrigido na `bitchat1.2.3`): gravar o
  `LilyGo_TDeck_WadaMesh_bitchat-brasil.bin` em `0x10000` **e apagar o registro de partida**
  (`otadata`, 8 KB em `0xE000`) mantém identidade, contatos, canais e ajustes. Gravar só o
  `0x10000`, como dizia esta nota, não basta num T-Deck que já se atualizou pelo Wi-Fi: ele continua
  no programa antigo. O `-merged.bin` em `0x0` apaga tudo.

## O que veio na `bitchat1.2.1`

A `bitchat1.2.1` é a `bitchat1.2` com um gravador para Mac e Windows. O firmware dos rádios é o
mesmo (muda só o número da versão); quem já gravou a `bitchat1.2` não precisa gravar de novo.

- **Gravador:** `Gravador-Bitchat-Mac.zip` (Mac com chip Apple), `Gravador-Bitchat-Mac-Intel.zip`
  (Mac com Intel, quando presente) e `Gravador-Bitchat-Windows.zip`. Abre uma janela: escolher o
  aparelho, atualizar (mantém contatos, canais e identidade) ou instalar do zero (com o rádio de
  fábrica do país), a porta USB e **Gravar**. Ele baixa o arquivo desta versão, confere a soma e o
  chip conectado e guarda antes uma cópia do rádio. Na primeira abertura, o Mac e o Windows avisam
  que o aplicativo não tem assinatura paga; o
  [guia](https://github.com/EduChacon/Meshcore-Bitchat/blob/main/docs/bitchat/README.md#pelo-gravador-mac-e-windows)
  diz como abrir. Testado no computador com os arquivos reais da `bitchat1.2` (12 verificações: nomes,
  somas, chip de cada arquivo, pacote do país, passos do esptool), e cada aplicativo se conferiu ao ser
  gerado no Windows e no Mac (janela montada, esptool e lista de aparelhos); **não foi usado com um
  rádio conectado.**

O que segue é o que veio na `bitchat1.2`.

Firmware _companion_ do MeshCore 1.18.0 com uma ponte embutida para o aplicativo Bitchat: celulares
com o Bitchat conversam com a malha MeshCore, e entre si, pelo LoRa, sem internet.

A `bitchat1.2` deixa o túnel utilizável no dia a dia: a pessoa da outra casa fica na lista do
Bitchat enquanto as duas casas estão com ele aberto (com o canal pouco movimentado), e a conversa
privada abre sem esperar minutos. Traz também as correções de segurança de uma revisão geral do
projeto (abaixo).

## Estado

- **Ensaiado em aparelho pelo autor:** o texto público entre o Bitchat e o MeshCore (Heltec V3); a
  conversa privada com a ponte (Heltec V3 e T1000-E); o envio de `@contato` a um favorito do rádio;
  o túnel entre um Heltec V3 e um T1000-E (`bitchat1.0`), com a conversa privada entre os dois
  celulares funcionando.
- **Visto em aparelho com a `bitchat1.1`:** a pessoa do outro lado aparecia na lista só de vez em
  quando, e a conversa privada demorava ou parava no meio da abertura. A `bitchat1.2` corrige (abaixo).
- **Não ensaiado em aparelho:** as mudanças desta versão, a resposta de um contato pelo
  `@contato`, o túnel com repetidores no caminho, a hora pelos anúncios do LoRa, os pagamentos Cashu
  e os demais aparelhos da
  [lista](https://github.com/EduChacon/Meshcore-Bitchat/blob/main/docs/bitchat/DEVICES.md). Não há
  medições de alcance, consumo ou duração.
- **Testes no computador:** 1056 verificações do núcleo, 223 da criptografia das conversas privadas
  (conferida com uma implementação independente do Noise), 8146 dos pagamentos Cashu e 3720 do fluxo
  completo, com celulares e rádio simulados. Compilados no GitHub os 27 aparelhos da versão e o
  WadaMesh.

## O que a ponte faz

- **Texto público:** o `#mesh` do Bitchat vai ao canal `#bitchat` do MeshCore como `apelido: texto`,
  e o canal chega aos celulares como `[MC nome] texto`. O aplicativo MeshCore e o Bitchat usam o
  rádio ao mesmo tempo, e a ponte liga sozinha.
- **Conversa privada com a ponte:** no Bitchat, a ponte aparece como `LoRa bridge` e quatro
  caracteres; ali basta a palavra (`ajuda`, `bateria`, `quem`, `teste`, `recado`, `sos`, `ponte`).
- **Mensagem a um contato do rádio:** na conversa com a ponte, `@Fulano texto` vai ao contato pelo
  LoRa, só se ele for favorito do dono; a resposta volta à conversa. A ponte lê o texto.
- **Túnel:** celulares perto de pontes diferentes aparecem um para o outro no Bitchat e conversam no
  privado, cifrado de ponta a ponta. **Vem ligado**; o dono desliga com `!ponte túnel off`. Com ele
  ligado, o apelido de quem está perto da ponte vai pelo LoRa (ver
  [privacidade](https://github.com/EduChacon/Meshcore-Bitchat/blob/main/docs/bitchat/PRIVACY.md)).
- **Funções da casa:** recado para quem chega, bateria, rádios ao alcance, socorro com posição,
  teste de alcance, hora pelo GPS e pelos anúncios do LoRa, pagamentos Cashu (experimental).
- **Ajuda:** `!ponte ajuda` (ou `!bridge help`) no aplicativo MeshCore; `ajuda` (ou `help`) na
  conversa privada com a ponte. Cada língua tem a ajuda completa.

## Novidades na `bitchat1.2`

- **Túnel: a pessoa do outro lado fica na lista.** O Bitchat tira da lista, 60 segundos depois, quem
  chega retransmitido, e não manda mensagem privada a quem não está na lista: a mensagem ficava na
  fila, e a abertura da conversa podia parar no meio. O túnel repetia a presença de cada celular só a
  cada 3 minutos, e só quando o próprio celular se anunciava. Agora, enquanto houver celular perto
  das duas pontes, a própria ponte manda a presença a cada 40 segundos, com o anúncio mais recente
  do celular: um celular por ponte na configuração de rádio brasileira, até dois nas mais rápidas,
  conforme o tempo de ar (nas configurações mais lentas, com cada pedaço mais de 2 segundos no ar, como SF11 a 125 kHz ou
  SF10 a 62,5 kHz, não há ritmo rápido).
  Sem ninguém do outro lado, volta ao ritmo lento, e sem celular por perto
  nada vai.
- **Custo:** de 5% a 8% do tempo do canal por celular no ritmo rápido, na configuração brasileira
  (estimativa), repetido por cada repetidor que encaminha. Com texto público mais de uma vez por
  minuto, o texto tem a vez e a presença pode atrasar. A presença tem a menor prioridade, só começa com folga para todos os
  seus pedaços no limite de rádio da ponte (10% em média), guardando reserva para as conversas e para a
  abertura delas, e não segura o texto público enquanto espera.
- **Conversa em andamento primeiro:** quem tem conversa privada pelo túnel nos últimos 5 minutos vai
  antes, no ritmo de 40 segundos, dos demais celulares da casa.
- **Segurança (revisão geral do projeto):**
  - **Bluetooth:** quem pareava sem o PIN ("Just Works"), ao lado do aplicativo MeshCore, recebia
    tudo o que o aplicativo recebia, inclusive canais e suas chaves. Agora os dados do aplicativo só
    vão à conexão pareada com o PIN, e um aparelho pareado sem ele é desconectado (ESP32 e nRF52).
  - **Hora:** um anúncio com data adiantada, vindo de um aparelho só, travava a ponte até reiniciar;
    e anúncios falsos do LoRa impediam o celular de corrigir a hora. Agora vale um voto por conexão
    Bluetooth, e o celular corrige a hora do LoRa nos dois sentidos. Quem abrir mais conexões que os
    celulares presentes ainda consegue mudar a hora enquanto estiver por perto.
  - **Espera falsa:** no `#bitchat`, qualquer um podia pôr a ponte em espera e calá-la; agora a
    espera só se mantém se o texto de um celular daqui aparecer no LoRa em até um minuto (quem
    estiver no Bluetooth e no LoRa ao mesmo tempo ainda pode sustentá-la).
  - **Configurações lentas:** uma presença que não chegaria inteira à outra ponte não ocupa mais o
    rádio com um pedaço inútil.
  - **Lista de celulares:** pagamentos vindos do LoRa não a enchem mais; outro aparelho não toma a
    identidade de um celular presente, e um aparelho que a tomou antes de o celular chegar a perde 3
    minutos depois de parar de se anunciar (antes, ficava com ela para sempre).
  - **nRF52 (T1000-E, RAK):** a gravação dos ajustes e da identidade da ponte passou a ser atômica;
    uma queda de energia no meio não apaga mais a identidade.
- **Revisões independentes** do código antes da publicação; os problemas apontados foram corrigidos
  e ganharam testes, conferidos por mutação (cada teste falha quando a correção é desfeita).

## O que veio na `bitchat1.1`

- **Túnel: a conversa abre mais depressa.** O Bitchat do iPhone desiste de abrir uma conversa
  privada em cerca de 10 segundos, e pelo túnel a abertura vai e volta pelo LoRa. A ponte esperava
  1,5 segundo entre dois envios e às vezes mandava antes o anúncio do celular; agora os pedaços da
  abertura saem assim que o rádio fica livre, e o anúncio só vai antes quando a outra ponte pode ter
  esquecido o celular (depois de 4 minutos).
- **Contadores do túnel:** o `!ponte` mostra `Tunnel: out N, in M, far phones K` (pedaços enviados,
  pacotes recebidos e celulares do outro lado).
- **Configurações pelo Bitchat:** um comando de configuração escrito no `#mesh` (por exemplo
  `!ponte túnel off`) recebe agora o aviso de que só o dono do rádio muda isso, como já acontecia na
  conversa privada; antes recebia o estado da ponte.
- **Publicada como versão normal**, não mais como pré-lançamento.
- Documentos: guia, roteiro e lista de aparelhos com o resultado do ensaio do túnel.

## O que veio na `bitchat1.0`

- **Túnel ligado de fábrica**, com aviso no guia e na resposta de `!ponte túnel on`. Também em quem
  atualiza e nunca mexeu nessa escolha.
- **Túnel com a ponte em reserva.** Quando duas pontes se ouvem pelo Bluetooth, uma fica de reserva
  para o texto público, para ele não ir duas vezes ao LoRa. Até a `bitchat0.25`, a reserva também
  parava o túnel dessa ponte, e a conversa entre as casas não abria (visto em aparelho). Agora a
  reserva vale só para o texto público.
- **Hora por um rádio só.** Sem nenhuma hora, a ponte adota a do primeiro anúncio do LoRa que ouvir,
  como hora provisória; dois rádios que concordam, ou um celular, a substituem.
- **Ajuda e guia revistos:** a ajuda do dono em cinco mensagens, completa em português
  (`!ponte ajuda`) e em inglês (`!bridge help`); o guia diz se o túnel está ligado e não fala mais
  que mensagens privadas não atravessam; na conversa privada, a ajuda sai na língua da palavra.
  Palavras novas em português: `ajuda`, `economia on/off`, `prefixo on/off`. O `!ponte` mostra se o
  túnel está ligado.
- **Documentos revistos:** guia com diagramas, privacidade (agora com o túnel), roteiro de ensaio.

## Versões anteriores

O que mudou da `bitchat0.1` à `bitchat0.25`:
[HISTORY.md](https://github.com/EduChacon/Meshcore-Bitchat/blob/main/docs/bitchat/HISTORY.md).

## Arquivos

**Confira o nome do seu aparelho antes de gravar.**

- ESP32: `<aparelho>_bitchat-merged.bin` (rádio novo ou vindo de outro firmware; apagar a memória e
  gravar no endereço `0x0`) e `<aparelho>_bitchat.bin` (rádio que já roda o MeshCore _companion_
  Bluetooth; gravar no endereço `0x10000`, mantendo os dados).
- nRF52 (T1000-E, RAK4631, T-Echo, T114, ThinkNode M1, Xiao nRF52): `<aparelho>_bitchat.uf2`,
  copiado para a unidade que o aparelho mostra em modo de gravação; o `.zip` é o pacote para a
  ferramenta de atualização da Nordic.
- `MeshCore-Bitchat-<versão>-<país>.zip`: os mesmos arquivos, para todos os aparelhos, já com o
  rádio do país (`Brasil`, `EUA`, `Europa-e-Reino-Unido`) ou da rede própria em 918 MHz
  (`Rede-propria-918-MHz`).
- `LilyGo_TDeck_WadaMesh_bitchat-brasil-merged.bin` e `…-brasil.bin`: o WadaMesh com a ponte para o
  T-Deck e o T-Deck Plus, com o rádio do Brasil
  ([guia](https://github.com/EduChacon/Meshcore-Bitchat/blob/main/docs/bitchat/WADAMESH.md)).
- `SHA256SUMS`: somas de conferência.

Instalação, comandos e limites:
[guia](https://github.com/EduChacon/Meshcore-Bitchat/blob/main/docs/bitchat/README.md).

## Avisos

- Depois de gravar, pode ser preciso remover o rádio dos aparelhos Bluetooth pareados do telefone
  e parear de novo.
- A frequência e a predefinição de rádio são ajustadas no aplicativo MeshCore, ou nos ajustes do
  Cardputer ADV, como no original.
- O canal `#bitchat` é aberto: qualquer pessoa entra nele pelo nome.
- Nos nRF52, uma mensagem privada com mais de cerca de 150 caracteres não chega à ponte.
- Os ESP32-C6 não têm arquivo nesta versão.
