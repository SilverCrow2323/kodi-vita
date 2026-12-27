/*
 * Derived from VitaSurf's vita/platform/vita_heap.c.
 * Copyright 2026 VitaSurf contributors
 * Licensed under the GNU General Public License version 2.
 */

/* See cdm_reserve.h. No newlib here: the heap may not exist yet. */

#include <psp2/io/fcntl.h>
#include <psp2/kernel/sysmem.h>

#include "cdm_reserve.h"

#define MB (1024u * 1024u)
/* what the loader itself accepts (SPAN_MAX in elf_arm.c) */
#define SPAN_MAX (64u * MB)

static SceUID block;
static void *block_base;
static unsigned int block_size;

static int read_at(SceUID fd, unsigned int at, void *buf, unsigned int n)
{
	if (sceIoLseek(fd, at, SCE_SEEK_SET) != (SceOff)at)
		return -1;
	return sceIoRead(fd, buf, n) == (int)n ? 0 : -1;
}

static unsigned int le16(const unsigned char *p)
{
	return p[0] | (unsigned int)p[1] << 8;
}

static unsigned int le32(const unsigned char *p)
{
	return le16(p) | le16(p + 2) << 16;
}

/* The bytes the module's PT_LOAD segments span, as the loader lays them out;
   0 if the file is not a 32-bit ARM ELF it can read. */
static unsigned int module_span(SceUID fd)
{
	unsigned char eh[52], ph[32];
	unsigned int lo = 0xffffffffu, hi = 0, phoff, phnum, i;

	if (read_at(fd, 0, eh, sizeof(eh)) != 0 ||
	    eh[0] != 0x7f || eh[1] != 'E' || eh[2] != 'L' || eh[3] != 'F' ||
	    eh[4] != 1 || le16(eh + 18) != 40 || le16(eh + 42) != 32)
		return 0;
	phoff = le32(eh + 28);
	phnum = le16(eh + 44);
	if (phnum == 0 || phnum > 64 || phoff > 0x10000000u)
		return 0;
	for (i = 0; i < phnum; i++) {
		unsigned int vaddr, memsz;

		if (read_at(fd, phoff + i * 32, ph, sizeof(ph)) != 0)
			return 0;
		if (le32(ph) != 1)	/* PT_LOAD */
			continue;
		vaddr = le32(ph + 8);
		memsz = le32(ph + 20);
		if (memsz > 0x10000000u || vaddr > 0x10000000u)
			return 0;
		if (vaddr < lo)
			lo = vaddr;
		if (vaddr + memsz > hi)
			hi = vaddr + memsz;
	}
	if (hi <= lo)
		return 0;
	return ((hi + 0xfffu) & ~0xfffu) - (lo & ~0xfffu);
}

int cdm_reserve(const char *path)
{
	unsigned int span;
	SceUID fd;
	int r;

	if (block > 0)
		return (int)(block_size / 1024);
	fd = sceIoOpen(path, SCE_O_RDONLY, 0);
	if (fd < 0)
		return 0;
	span = module_span(fd);
	sceIoClose(fd);
	if (span == 0 || span > SPAN_MAX)
		return -1;
	/* whole megabytes, and one more for the stubs of its imports */
	block_size = ((span + MB - 1) & ~(MB - 1)) + MB;
	block = sceKernelAllocMemBlock("cdm-set-aside",
				       SCE_KERNEL_MEMBLOCK_TYPE_USER_RW,
				       block_size, NULL);
	if (block < 0) {
		r = block;
		block = 0;
		return r;
	}
	r = sceKernelGetMemBlockBase(block, &block_base);
	if (r < 0) {
		sceKernelFreeMemBlock(block);
		block = 0;
		return r;
	}
	return (int)(block_size / 1024);
}

int cdm_reserve_take(void **base, unsigned int *size)
{
	SceUID uid = block;

	block = 0;
	*base = uid > 0 ? block_base : NULL;
	*size = uid > 0 ? block_size : 0;
	return uid > 0 ? uid : 0;
}
