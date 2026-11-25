#pragma once
#include <stdint.h>

#define GPU_LOG_MAGIC "S9GPULOG"
#define GPU_LOG_VERSION 1u
#define GPU_LOG_SLOT_BYTES 32768u
#define GPU_LOG_TOTAL_BYTES 65536u
#define GPU_LOG_EVENT_MAX 900u

enum gpu_log_state { GPU_LOG_EMPTY, GPU_LOG_RUNNING, GPU_LOG_DONE, GPU_LOG_FAIL };
enum gpu_log_kind { GPU_LOG_BEGIN=1, GPU_LOG_GMU=2, GPU_LOG_HFI=3, GPU_LOG_PERF=4, GPU_LOG_BW=5, GPU_LOG_TEST=6, GPU_LOG_RSC=7, GPU_LOG_GX=8, GPU_LOG_AO=9, GPU_LOG_FENCE=10, GPU_LOG_SPTPRAC=11, GPU_LOG_RBBM=12, GPU_LOG_CP=13, GPU_LOG_MEMW=14, GPU_LOG_END=15 };

struct gpu_log_header {
	char magic[8]; uint32_t version, generation, state, event_count, payload_bytes, payload_crc32, header_crc32; uint64_t timestamp_ticks; uint8_t reserved[32];
} __attribute__((packed));
struct gpu_log_event { uint32_t sequence; uint16_t stage, kind; uint32_t code; uint64_t value, timestamp_ticks; } __attribute__((packed));

int gpu_log_begin(void);
void gpu_log_event(uint16_t stage, uint16_t kind, uint32_t code, uint64_t value);
void gpu_log_finish(uint32_t state, uint32_t reason);
uint32_t gpu_log_crc32(const void *p, uint32_t n);
