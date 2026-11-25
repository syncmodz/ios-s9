#pragma once
#include <stdint.h>

/* UFS probe and bounded boot-tail journal I/O. */
void test_ufs(void);
int ufs_boot_log_geometry(uint64_t *boot_bytes, uint64_t *log_lba, uint32_t *log_blocks);
int ufs_read_blocks64(uint64_t lba, uint32_t blocks, void *buf);
int ufs_write_verify_blocks64(uint64_t lba, uint32_t blocks, const void *buf);
