#include <stdint.h>
#include "gpu-log.h"
#include "ufs.h"
#include "plat.h"

static uint8_t slot[GPU_LOG_SLOT_BYTES] __attribute__((aligned(4096)));
static uint32_t seq, generation, enabled;
static uint64_t log_lba;
static struct gpu_log_event *events(void) { return (struct gpu_log_event *)(slot + sizeof(struct gpu_log_header)); }
uint32_t gpu_log_crc32(const void *p, uint32_t n) { const uint8_t *b=p; uint32_t c=~0u; for(uint32_t i=0;i<n;i++){c^=b[i];for(int j=0;j<8;j++)c=(c>>1)^(0xedb88320u&-(c&1));} return ~c; }
static int commit(uint32_t state, uint32_t reason) {
	struct gpu_log_header *h=(struct gpu_log_header *)slot; uint32_t blocks=GPU_LOG_SLOT_BYTES/4096;
	h->state=state; h->event_count=seq; h->payload_bytes=seq*sizeof(struct gpu_log_event); h->payload_crc32=gpu_log_crc32(events(),h->payload_bytes); h->header_crc32=0; h->header_crc32=gpu_log_crc32(h,sizeof(*h));
	if (ufs_write_verify_blocks64(log_lba, blocks, slot))
		return 1;
	/* Mirror the committed record in the second 32-KiB slot. */
	return ufs_write_verify_blocks64(log_lba + (GPU_LOG_SLOT_BYTES / 4096u), blocks, slot);
}
int gpu_log_begin(void) { uint64_t bytes; uint32_t blocks; if(ufs_boot_log_geometry(&bytes,&log_lba,&blocks))return 0; (void)bytes;(void)blocks; for(uint32_t i=0;i<sizeof(slot);i++)slot[i]=0; struct gpu_log_header*h=(void*)slot; for(int i=0;i<8;i++)h->magic[i]=GPU_LOG_MAGIC[i]; h->version=GPU_LOG_VERSION; h->generation=++generation; enabled=1; seq=0; return commit(GPU_LOG_RUNNING,0)==0; }
void gpu_log_event(uint16_t stage,uint16_t kind,uint32_t code,uint64_t value) { if(!enabled||seq>=GPU_LOG_EVENT_MAX)return; struct gpu_log_event*e=&events()[seq]; e->sequence=seq;e->stage=stage;e->kind=kind;e->code=code;e->value=value;e->timestamp_ticks=now();seq++; commit(GPU_LOG_RUNNING,0); }
void gpu_log_finish(uint32_t state,uint32_t reason) { if(enabled){gpu_log_event(0,GPU_LOG_END,reason,state);commit(state,reason);enabled=0;} }
