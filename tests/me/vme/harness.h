// Runs a C function on the Media Engine, for the VME tests. See harness.c.
#pragma once

#include <common.h>
#include <pspkernel.h>

#define HW(addr) (*(volatile u32 *)(addr))

#define DMAC(off) HW(0x440FF000 + (off))
// The datapath registers are write-only: reads at 0x440F8000 (and 0x44040040) return the DMAC's.
#define DP(index) HW(0x440F8000 + (index) * 4)
#define BASE_BUF(n) ((volatile u32 *)(0x44000000 + (n) * 0x2000))
#define TOP_BUF(n) ((volatile u32 *)(0x44020000 + (n) * 0x2000))

// Datapath register indexes (custom-core's vme-lib.h, vme2-next-level's vmee).
#define FU_PRIMARY(pe) (pe)
#define FU_SECONDARY(pe) (4 + (pe))
#define FU_PRIMARY_A(pe) (8 + 2 * (pe))
#define FU_PRIMARY_B(pe) (9 + 2 * (pe))
#define FU_SECONDARY_A(pe) (16 + 2 * (pe))
#define FU_SECONDARY_B(pe) (17 + 2 * (pe))
#define SWEN 27
#define ICN_TOP 28
#define ICN_BASE 29
#define ICN_WRITE 30
#define AGU(pe, agu, field) (33 + 18 * (pe) + (agu) + (field))
#define TOP 0
#define BASE 6
#define WRITE 12
#define MODE 0
#define COUNT 1
#define DATAPATH_REGS 106

#define MUX(front, back) (((front) << 27) | ((back) << 22))
#define SEL_TOP(n) (2 * (n))
#define SEL_BASE(n) (8 + 2 * (n))
#define SEL_STAGING(n) (16 + (n))
#define OPCODE(n) ((n) << 12)

// The results area the ME function gets in a0: uncached main RAM. Word 0 is its progress, which
// it sets with PROGRESS (a stall can lose the last few progress writes, so don't trust it alone).
#define RESULT_WORDS 1024
#define PROGRESS(n) do { r[0] = (n); asm volatile("sync"); } while (0)
#define ME_DONE 999

typedef void (*MeFunc)(volatile u32 *r);

// Runs func on the ME (through its uncached address, with the stack in the ME's eDRAM), waits up
// to timeoutMs for r[0] to be ME_DONE, copies the results into out, and gives the ME back to
// Sony's firmware. Returns whether the bootstrap reached func.
int RunOnMe(MeFunc func, u32 *out, int timeoutMs);
// While RunOnMe waits: each progress value the ME function set, and when the main CPU saw it, in
// microseconds (sceKernelGetSystemTimeLow), polling every 100 us.
typedef struct {
	u32 progress;
	u32 time;
} ProgressMark;
extern ProgressMark g_progressMarks[32];
extern int g_progressMarkCount;

// Polls until the status bits in mask clear, then acks as Sony's wait does. Returns the polls.
static inline u32 MeWaitStatus(u32 mask) {
	u32 i = 0;
	while ((DMAC(0) & mask) != 0 && i < 200000) {
		++i;
	}
	DMAC(0) = (mask >> 8) | 0x80;
	return i;
}

static inline u32 MeCount() {
	u32 v;
	asm volatile("mfc0 %0, $9" : "=r"(v));
	return v;
}

// Bus clocks for the VME's DMAC and control, as homebrew sets them.
static inline void MeVmeClocks() {
	HW(0xBC100050) |= 0x24;
	HW(0xBC100054) |= 1;
	asm volatile("sync");
}

static inline void MeClearDatapath() {
	for (int i = 0; i < DATAPATH_REGS; ++i) {
		DP(i) = 0;
	}
}

void PrintWords(const char *title, const u32 *w, int count);
