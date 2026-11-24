# Teste GPU com Log Persistente

## Objetivo

Executar o bring-up mínimo da Adreno 630 no Galaxy S9 a partir do shim M12, registrar o resultado em armazenamento persistente no UFS e terminar com uma tela que instrua o dono a voltar ao TWRP. O teste deve sobreviver a tela preta, travamento, watchdog ou reboot, sem depender de RAM persistente, pstore ou da interface visual.

O teste confirma progressivamente: energia/GPU clock, SMMU, GMU, HFI, ativação do GX, SPTPRAC e, somente se o GX responder, CP_ME_INIT, CP_NOP e CP_MEM_WRITE com readback pela CPU.

## Escopo e não objetivos

Incluído:

- extensão do M12 do repositório `ios-s9/s9/shim/m12.c`;
- log raw em uma área dedicada da partição `boot`;
- marcador transacional e CRC para detectar registro incompleto;
- leitura do log pelo TWRP e ferramenta host para decodificação;
- tela final sem reboot automático.

Não incluído:

- driver GPU no XNU;
- Mesa, EAGL ou aceleração do CoreAnimation;
- Wi-Fi, modem, rmtfs ou userdata/HFS+;
- escrita em userdata, recovery, GPT, modem, persist ou bootloader;
- tentativa de repetir automaticamente uma etapa que falhou.

## Destino persistente

A partição `boot` do S9 tem 64 MiB. O shim atual ocupa aproximadamente 11 MiB. O log usará uma região fixa de 64 KiB no final da partição `boot`, começando em:

```text
BOOT_LOG_OFFSET = boot_size - 0x10000
BOOT_LOG_SIZE   = 0x10000
```

O código não aceitará tamanho de partição diferente de 64 MiB sem uma validação explícita do mapa. A gravação será feita em blocos alinhados de 4096 bytes. Antes do teste, o shim verificará que o intervalo de log não se sobrepõe à imagem carregada nem a áreas de firmware conhecidas.

A região será preservada quando uma imagem posterior for flashada somente se o script de flash escrever o tamanho da imagem sem zerar o restante da partição. O script/check host deverá avisar quando uma imagem exceder `BOOT_LOG_OFFSET` e deverá rejeitar o flash nesse caso.

## Formato do log

A região contém duas cópias independentes de um registro de 32 KiB, seguidas por espaço reservado. Cada cópia tem:

```c
struct gpu_log_header {
    char     magic[8];       /* "S9GPULOG" */
    uint32_t version;
    uint32_t generation;
    uint32_t state;           /* EMPTY, RUNNING, DONE, FAIL */
    uint32_t event_count;
    uint32_t payload_bytes;
    uint32_t payload_crc32;
    uint32_t header_crc32;
    uint64_t timestamp_ticks;
    uint8_t  reserved[32];
};

struct gpu_log_event {
    uint32_t sequence;
    uint16_t stage;
    uint16_t kind;
    uint32_t address_or_code;
    uint64_t value;
    uint64_t timestamp_ticks;
};
```

A cópia válida é a de maior `generation` cujo magic, versão, tamanhos e CRCs conferirem. O `state=RUNNING` permite identificar um teste interrompido; `DONE` indica término normal; `FAIL` indica que o shim parou em uma etapa conhecida. Cada transição importante grava uma cópia nova com generation incrementada, escreve o payload, calcula CRC, e por último publica o header/estado. Assim, uma queda durante a gravação deixa a cópia anterior válida.

Eventos mínimos:

- início e validação da região;
- energia e clocks;
- SMMU probe/configuração/fault status;
- GMU firmware result e RPMh state;
- HFI status, ACKs e erros;
- ARC vote indices, PERF/BW/TEST;
- GX OOB request/result e `GMU2HOST_INTR_INFO`;
- AO interrupt status, fence status e SPTPRAC;
- `RBBM_STATUS` canário;
- cada submissão CP, RPTR/WPTR e fault status;
- valor esperado e valor lido de `CP_MEM_WRITE`;
- estado final e motivo da parada.

## Escrita UFS

A rotina de escrita será isolada atrás de uma interface pequena (`gpu_log_write_block`). Ela deve:

1. aceitar apenas offsets dentro de `BOOT_LOG_OFFSET..BOOT_LOG_OFFSET+BOOT_LOG_SIZE`;
2. exigir alinhamento e tamanho múltiplo de 4096;
3. emitir comandos UFS read/write já compatíveis com o controlador inicializado pelo ABL;
4. fazer barreira/flush após cada commit;
5. reler o bloco e comparar o conteúdo antes de marcar a cópia válida;
6. registrar falha de I/O na tela e não continuar para uma etapa arriscada.

Antes da primeira escrita, o shim fará uma leitura de identificação/capacidade e validará o LUN e o intervalo da partição `boot` contra o mapa conhecido. Nenhuma escrita será feita se a validação falhar. O primeiro protótipo poderá executar o teste sem CP se a escrita UFS não puder ser validada em host; o comportamento deve ser explícito na tela.

## Fluxo de execução

1. Inicializar o transporte UFS sem alterar partições.
2. Validar a partição `boot` e publicar registro `RUNNING`.
3. Executar o fluxo M12 existente: energia, cmd-db, SMMU translate, GMU, HFI, tabelas DCVS e handshake TEST.
4. Tentar GX OOB e SPTPRAC, registrando todos os estados antes e depois.
5. Se o GX não responder, publicar `FAIL` com o diagnóstico e não tocar registros do CP.
6. Se o GX responder, ler `RBBM_STATUS` como canário isolado.
7. Inicializar SQE/ring e enviar `CP_ME_INIT`; esperar RPTR==WPTR com timeout finito.
8. Enviar `CP_NOP`; esperar o ring drenar.
9. Enviar `CP_MEM_WRITE` para scratch mapeado; limpar cache, esperar o ring e reler o scratch pela CPU.
10. Publicar `DONE` se o valor esperado for lido, ou `FAIL` com o valor observado.
11. Restaurar GMU/SMMU somente se o estado de teardown estiver comprovadamente seguro.
12. Gravar commit final, parar qualquer watchdog de teste quando possível e mostrar: **TESTE TERMINOU — VOLTE AO TWRP PARA LER O LOG**.
13. Não reiniciar automaticamente. O dono volta manualmente ao TWRP.

Todos os timeouts serão finitos. Um fault ou timeout não será seguido por retry automático nem por outra escrita especulativa no GPU core.

## Ferramenta no TWRP/host

Adicionar um comando host que:

- use `ADB_LIBUSB=1`;
- leia exatamente 64 KiB do offset da partição `boot` via TWRP para arquivo temporário;
- preserve o raw original e seu SHA-256;
- escolha a cópia válida por generation/CRC;
- imprima estado, etapa, registradores e resultado do CP em português;
- não use `adb reboot`.

O procedimento documentado será `pull-gpu-log.sh OUTPUT`, com o aparelho já no TWRP. A ferramenta não deve interpretar um log `RUNNING` como sucesso.

## Segurança operacional

- O kernel da sda20 e userdata não serão tocados durante o teste.
- Cada imagem será flashada com push, SHA no aparelho, `dd`, readback e comparação.
- O log deverá ser lido antes de qualquer novo flash.
- Uma tentativa por boot; sem loops de retry.
- O shim terá uma tela de fim e não reiniciará sozinho.
- O teste será inicialmente marcado como `host-verified`; somente um log persistente válido será `device-verified`.

## Critério de sucesso

O recurso de log será considerado funcional quando, após um teste interrompido ou concluído, o TWRP permitir recuperar as duas cópias e a ferramenta host validar CRC e generation. O bring-up 3D será considerado confirmado somente quando o log persistente contiver `RBBM_STATUS` válido, `CP_ME_INIT` concluído, `CP_NOP` drenado e `CP_MEM_WRITE` com o valor esperado lido pela CPU.
