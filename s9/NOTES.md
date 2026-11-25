# iOS no Galaxy S9 (SM-G9600, starqlte, SDM845): notas de trabalho

> **O alvo agora é iOS 14.3 (18C66), kernel xnu-7195.** O trabalho de iOS 16
> (xnu-8796) descrito daqui para baixo foi arquivado em `archive/ios16/` no
> commit 4a7624a. As notas antigas continuam lá; o que interessa agora é:

## Situação atual (2026-11-25)

- **M12 commit `1ba2358`** — GX bringup com log persistente:
  - `shim/gpu-log.{c,h}`: journal de 2 slots no tail reservado da boot (64 KiB).
  - `shim/ufs.{c,h}`: writer/reader UFS para a área reservada.
  - `tools/pull-gpu-log.sh`, `tools/read-gpu-log.py`, `tools/check-gpu-log-region.sh`.
  - `tools/flash-twrp.sh`: protege o tail de 64 KiB contra sobrescrita.
  - M12 com retry OOB, RPMh 0xF11, `cp_canary` e título CANY.

## Adreno 630 — o que já está provado

- GMU: 0xBABEFACE, firmware a630_gmu.bin carregado no ITCM.
- SMMU: sem falhas (SGFSR = 0).
- HFI: INIT + FW_VER com ACK.
- PERF_TBL / BW_TBL / TEST: ACK recebido.
- GX rail: OOB boot confirmado no log persistente (`stage=4 kind=8 value=1`).
- CP prepare: `cp_prepare` conclui (`stage=12 kind=13`).

## Ainda pendente

- `cp_canary` visual (RBBM_STATUS / CP_STATUS_1) — a tela mostra
  `SKIP cp_canary: GX rail nao subiu` quando o OOB timing falha num boot;
  o retry loop do M22 reduz mas não elimina essa condição.
- Teste 3D real (CP_ME_INIT + NOP + MEM_WRITE + readback).
- ZAP via PAS 13 (só depois do CP canary verde).

## Referências

- `ref/Bergamota/`: driver Adreno A6XX do Linux (ordem de power-on, HFI, RSC).
- `ref/ios-s9plus-exynos/`: projeto Exynos do S9+ com Adreno funcionando
  (`core/drivers/gpu/hakios.adreno.c`) — consultado para a sequência RSC/PDC.
- `../ZTO-G9600ZHA9FVF2`: dump do ZTO do S9 (não versionar).
