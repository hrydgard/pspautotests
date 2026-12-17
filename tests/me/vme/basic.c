// The VME's buffers, register windows, DMAC and two small runs, as seen from the Media Engine.
//
// Register meanings are from mcidclan's psp-media-engine-custom-core (vme-lib.h) and Th6uD1nk's
// vme2-next-level (vmee), both MIT; run B is mcidclan's saturate-clamp-second-fu sample.
#include "harness.h"

enum {
	R_VMECTL = 1,  // 4: 0xBCC00010, 30, 40, 70
	R_DMAC = 5,  // 16: 0x440FF000-0x440FF03C
	R_WINDOW = 21,  // 16: 0x440F8000-0x440F803C
	R_WINDOW_AFTER = 37,  // 16: the same after writing the FU constant registers
	R_BASE_WORDS = 53,  // 4
	R_BASE_MIRRORS = 57,  // 16
	R_TOP_WORDS = 73,  // 8
	R_TOP_MIRRORS = 81,  // 4
	R_STATUS = 85,  // 0x44040040, then 0x440FF000
	R_CLEAR = 87,  // polls, status right after the start, after the wait
	R_DMA = 90,  // the same
	R_DMA_TOP0 = 93,  // 16
	R_RUN_A = 109,  // the same
	R_RUN_A_BASE0 = 112,  // 20
	R_RUN_B = 132,  // the same
	R_RUN_B_BASE = 135,  // 4 x 20
	R_END = 215,
};

static u32 dmaSource[16] __attribute__((aligned(64))) = {
	0x000001, 0x000002, 0x7FFFFF, 0x800000, 0xFFFFFF, 0x123456, 0x654321, 0x000000,
	0xFF000001, 0x01000002, 0x00ABCDEF, 0x00100000, 0x000010, 0x000020, 0x000030, 0x000040,
};

static void MeStart(volatile u32 *r, int at, u32 control, u32 mask) {
	DMAC(8) = control;
	asm volatile("sync");
	r[at + 1] = DMAC(0);
	r[at] = MeWaitStatus(mask);
	r[at + 2] = DMAC(0);
}

static void MeMain(volatile u32 *r) {
	PROGRESS(10);
	MeVmeClocks();
	r[R_VMECTL + 0] = HW(0xBCC00010);
	r[R_VMECTL + 1] = HW(0xBCC00030);
	r[R_VMECTL + 2] = HW(0xBCC00040);
	r[R_VMECTL + 3] = HW(0xBCC00070);

	// vmeLibConfigTransfer(0), then control 3, which the library sets before it writes the datapath.
	DMAC(0) |= 0x80;
	DMAC(4) |= 0x10;
	DMAC(8) = 3;
	asm volatile("sync");
	for (int i = 0; i < 16; ++i) {
		r[R_DMAC + i] = DMAC(i * 4);
		r[R_WINDOW + i] = DP(i);
	}
	// Only the FU constant registers, which can't start anything.
	for (int i = 8; i < 24; ++i) {
		DP(i) = 0x00A50000 + i;
	}
	asm volatile("sync");
	for (int i = 0; i < 16; ++i) {
		r[R_WINDOW_AFTER + i] = DP(i);
	}
	for (int i = 8; i < 24; ++i) {
		DP(i) = 0;
	}

	PROGRESS(11);
	volatile u32 *base0 = BASE_BUF(0);
	base0[0] = 0x12345678;
	base0[1] = 0x00800000;
	base0[2] = 0xFF7FFFFF;
	base0[3] = 0x007FFFFF;
	asm volatile("sync");
	for (int i = 0; i < 4; ++i) {
		r[R_BASE_WORDS + i] = base0[i];
	}
	for (int n = 0; n < 4; ++n) {
		BASE_BUF(n)[16] = 0x100000 + n;
	}
	asm volatile("sync");
	for (int k = 0; k < 16; ++k) {
		r[R_BASE_MIRRORS + k] = HW(0x44000000 + k * 0x2000 + 0x40);
	}

	PROGRESS(12);
	volatile u32 *top0 = TOP_BUF(0);
	top0[0] = 0x12345678;
	top0[1] = 0x00800000;
	top0[2] = 0xFF7FFFFF;
	top0[3] = 0x007FFFFF;
	for (int n = 0; n < 4; ++n) {
		TOP_BUF(n)[16] = 0x200000 + n;
	}
	asm volatile("sync");
	for (int i = 0; i < 4; ++i) {
		r[R_TOP_WORDS + i] = top0[i];
		r[R_TOP_WORDS + 4 + i] = TOP_BUF(i)[16];
	}
	r[R_TOP_MIRRORS + 0] = HW(0x44028040);
	r[R_TOP_MIRRORS + 1] = HW(0x4402A040);
	r[R_TOP_MIRRORS + 2] = HW(0x44030040);
	r[R_TOP_MIRRORS + 3] = HW(0x4403E040);
	r[R_STATUS + 0] = HW(0x44040040);
	r[R_STATUS + 1] = DMAC(0);

	// Clear base 1 (2048 words, control 0x21), as Sony's init does each buffer.
	PROGRESS(13);
	DMAC(0x14) = 0x7FF;
	DMAC(0x18) = 0x800;
	MeStart(r, R_CLEAR, 0x21, 0x200);

	// 16 words from main RAM into top 0 (control 0x40), as meCoreDMACPrimMemoryToRingBuffer does.
	PROGRESS(14);
	DMAC(0x10) = 0x40000000 | ((u32)dmaSource & 0x1FFFFFFF);
	DMAC(0x14) = 16 - 1;
	DMAC(0x18) = 0x8000;
	MeStart(r, R_DMA, 0x40, 0x200);
	for (int i = 0; i < 16; ++i) {
		r[R_DMA_TOP0 + i] = top0[i];
	}

	// Run A: PE0's primary FU alone (add_ofa), base 0 out = top 0 + base 0 [32..] + 3, 16 words.
	PROGRESS(15);
	for (int i = 0; i < 20; ++i) {
		base0[i] = 0x777777;
	}
	for (int i = 0; i < 16; ++i) {
		base0[32 + i] = i * 0x100;
	}
	DMAC(8) = 3;
	asm volatile("sync");
	MeClearDatapath();
	DP(ICN_TOP) = 0;
	DP(ICN_WRITE) = 0;
	DP(ICN_BASE) = 0x4440;
	DP(SWEN) = 0;
	DP(FU_PRIMARY(0)) = MUX(SEL_TOP(0), SEL_BASE(0)) | OPCODE(0x030);
	DP(FU_PRIMARY_A(0)) = 3;
	DP(AGU(0, TOP, MODE)) = 0x84000000;
	DP(AGU(0, TOP, COUNT)) = 0x00010000 | 15;
	DP(AGU(0, BASE, MODE)) = 0x84000000 | 32;
	DP(AGU(0, BASE, COUNT)) = 0x00010000 | 15;
	DP(AGU(0, WRITE, MODE)) = 0x84000000 | (6 << 16);
	DP(AGU(0, WRITE, COUNT)) = 0x00010000 | 15;
	MeStart(r, R_RUN_A, 0x18, 0x800);
	for (int i = 0; i < 20; ++i) {
		r[R_RUN_A_BASE0 + i] = base0[i];
	}

	// Run B: mcidclan's saturate-clamp-second-fu. PE n: primary top n + base 0 [32..], sat 7;
	// secondary clamps that to [0, 0x7FFFFF] and is the output. All four write through PE0's AGU.
	PROGRESS(16);
	for (int n = 0; n < 4; ++n) {
		for (int i = 0; i < 16; ++i) {
			TOP_BUF(n)[i] = 0x10 * (n + 1) + i;
		}
		for (int i = 0; i < 20; ++i) {
			BASE_BUF(n)[i] = 0x777777;
		}
	}
	for (int i = 0; i < 16; ++i) {
		base0[32 + i] = (i & 1) == 0 ? 1 : (i & 2) == 0 ? 0x10 * (i / 4 + 1) : 0x7FFFFF + 2;
	}
	DMAC(8) = 3;
	asm volatile("sync");
	MeClearDatapath();
	DP(SWEN) = 0xF0000000;
	DP(ICN_TOP) = 0;
	DP(ICN_WRITE) = 0;
	DP(ICN_BASE) = 0x4440;
	for (int pe = 0; pe < 4; ++pe) {
		DP(FU_PRIMARY(pe)) = MUX(SEL_TOP(pe), SEL_BASE(0)) | OPCODE(0x030) | (7 << 7);
		DP(FU_SECONDARY(pe)) = MUX(0, SEL_STAGING(pe)) | OPCODE(0x07C);
		DP(FU_SECONDARY_A(pe)) = 0x7FFFFF;
		DP(FU_SECONDARY_B(pe)) = 0;
	}
	DP(AGU(0, TOP, MODE)) = 0x84000000;
	DP(AGU(0, TOP, COUNT)) = 0x00010000 | 15;
	DP(AGU(0, BASE, MODE)) = 0x84000000 | 32;
	DP(AGU(0, BASE, COUNT)) = 0x00010000 | 15;
	DP(AGU(0, WRITE, MODE)) = 0x84000000 | (9 << 16);
	DP(AGU(0, WRITE, COUNT)) = 0x00010000 | 15;
	MeStart(r, R_RUN_B, 0x18, 0x800);
	for (int n = 0; n < 4; ++n) {
		for (int i = 0; i < 20; ++i) {
			r[R_RUN_B_BASE + n * 20 + i] = BASE_BUF(n)[i];
		}
	}

	r[R_END] = 0x600DF00D;
	PROGRESS(ME_DONE);
	while (1) {
		continue;
	}
}

static const char *YesNo(int b) {
	return b ? "yes" : "no";
}

// Whether it was busy at the first read depends on how fast this code runs, except for a long one.
static void PrintStart(const char *title, const u32 *w, u32 busy, int showFirst) {
	printf("%s: %s, busy after: %s\n", title, w[0] < 200000 ? "finished" : "timed out", YesNo((w[2] & busy) != 0));
	if (showFirst) {
		printf("  busy right after the start: %s\n", YesNo((w[1] & busy) == busy));
	}
}

int main(int argc, char **argv) {
	static u32 r[RESULT_WORDS];
	int reached = RunOnMe(&MeMain, r, 2000);
	printf("Reached the ME function: %s, finished: %s\n", YesNo(reached), YesNo(r[0] == ME_DONE && r[R_END] == 0x600DF00D));

	PrintWords("VME control 10 30 40 70", r + R_VMECTL, 4);

	int same = 1, unchanged = 1;
	for (int i = 1; i < 16; ++i) {
		same = same && r[R_WINDOW + i] == r[R_DMAC + i];
		unchanged = unchanged && r[R_WINDOW_AFTER + i] == r[R_WINDOW + i];
	}
	printf("0x440F8004-0x440F803C read as the DMAC's 0x440FF004-0x440FF03C: %s\n", YesNo(same));
	printf("Writing datapath registers 8-23 changes what 0x440F8000 reads: %s\n", YesNo(!unchanged));
	printf("0x44040040 reads the DMAC status: %s\n", YesNo(r[R_STATUS] == r[R_STATUS + 1]));

	PrintWords("Base 0 after 12345678 00800000 FF7FFFFF 007FFFFF", r + R_BASE_WORDS, 4);
	PrintWords("Word 16 every 0x2000 from 0x44000000 (base n written 10000n)", r + R_BASE_MIRRORS, 16);
	PrintWords("Top 0 after the same four, then top n word 16 (written 20000n)", r + R_TOP_WORDS, 8);
	PrintWords("Word 16 at 44028000 4402A000 44030000 4403E000", r + R_TOP_MIRRORS, 4);

	PrintStart("Clear (0x21) of 2048 words", r + R_CLEAR, 0x200, 1);
	PrintStart("DMA to top 0 (0x40)", r + R_DMA, 0x200, 0);
	PrintWords("Top 0 after the DMA", r + R_DMA_TOP0, 16);
	PrintStart("Run A (0x18)", r + R_RUN_A, 0x800, 0);
	PrintWords("Run A base 0", r + R_RUN_A_BASE0, 20);
	PrintStart("Run B (0x18)", r + R_RUN_B, 0x800, 0);
	for (int n = 0; n < 4; ++n) {
		char title[32];
		snprintf(title, sizeof(title), "Run B base %d", n);
		PrintWords(title, r + R_RUN_B_BASE + n * 20, 20);
	}
	return 0;
}
