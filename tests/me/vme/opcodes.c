// What each functional unit opcode computes on this model: PE 0's primary unit over 16 elements,
// front from top 0 and back from base 0 [32..], writing base 0 [0..15], with A and B set. Then the
// opcodes that shift by k, with k = 4 and the round bit, and two with saturation.
//
// Opcodes from vme2-next-level's table (swept on a PSP Slim), plus 0x028 (sub on the fat, per
// vme2) and a few it doesn't list.
#include "harness.h"

static const int ops[] = {
	0x000, 0x004, 0x008, 0x00C, 0x010, 0x014, 0x018, 0x01C, 0x020, 0x024, 0x028, 0x02C, 0x030, 0x034,
	0x038, 0x03C, 0x040, 0x044, 0x048, 0x04C, 0x050, 0x054, 0x058, 0x05C, 0x060, 0x064, 0x068, 0x06C,
	0x070, 0x074, 0x078, 0x07C, 0x080, 0x084, 0x088, 0x08C, 0x090, 0x094, 0x098, 0x09C, 0x0A0, 0x0A4,
	0x0A8, 0x0AC, 0x0B0, 0x0B4, 0x0B8, 0x0BC, 0x0C0, 0x0C4, 0x0C8, 0x0CC, 0x0D0, 0x0D4, 0x0D8, 0x0DC,
	0x0E0, 0x0E4, 0x0E8, 0x0EC, 0x0F0, 0x0F4, 0x0F8, 0x0FC, 0x100, 0x200, 0x204, 0x210, 0x220, 0x240,
	0x250,
};

// Opcode, then the low bits of the descriptor: sat << 7 | round << 6 | k.
static const u32 variants[][2] = {
	{ 0x010, 4 }, { 0x010, 0x40 | 4 }, { 0x014, 4 }, { 0x014, 0x40 | 4 }, { 0x018, 4 }, { 0x018, 0x40 | 4 },
	{ 0x024, 4 }, { 0x028, 4 }, { 0x028, 0x40 | 4 }, { 0x02C, 4 }, { 0x034, 0x40 | 4 }, { 0x048, 0x40 | 4 },
	{ 0x050, 0x40 | 4 }, { 0x200, 4 }, { 0x200, 0x40 | 4 }, { 0x200, 23 }, { 0x200, 0x40 | 23 },
	{ 0x204, 0x40 | 4 }, { 0x220, 0x40 | 4 }, { 0x240, 4 }, { 0x250, 4 }, { 0x058, 1 }, { 0x070, 1 },
	{ 0x030, 8 << 7 }, { 0x200, 12 << 7 }, { 0x020, 4 }, { 0x020, 0x40 | 4 }, { 0x078, 4 }, { 0x100, 4 },
	{ 0x100, 0x40 | 4 }, { 0x250, 0x40 | 4 }, { 0x240, 0x40 | 4 }, { 0x210, 4 }, { 0x210, 0x40 | 4 },
	{ 0x210, 12 << 7 },
};

// Run again with other constants.
static const int otherOps[] = { 0x030, 0x044, 0x060, 0x068, 0x070, 0x078, 0x07C, 0x0A4, 0x0C4, 0x100, 0x250, 0x210 };
#define OTHER_A 0x000002
#define OTHER_B 0xFFFFFD

#define NUM_OPS (int)(sizeof(ops) / sizeof(ops[0]))
#define NUM_VARIANTS (int)(sizeof(variants) / sizeof(variants[0]))
#define NUM_OTHER (int)(sizeof(otherOps) / sizeof(otherOps[0]))
#define A_VALUE 0x000081
#define B_VALUE 0x000005

static const s32 fronts[16] = {
	1, 2, -1, -2, 0x7FFFFF, -0x800000, 0x123456, -0x123456, 0xFF, 0xFF00, 0x80, 0x8000, 5, -5, 0x3F, 0x20,
};
static const s32 backs[16] = {
	3, -1, 2, 0x7FFFFF, 0x7FFFFF, -0x800000, 0x654321, 0x0F0F0F, 0xFF, 0xFF7F, 0x80, -0x100, -7, 1, 0x400000, 0xC3,
};

// r[1 + n * 17]: the wait's polls (to see it finished), then the 16 words.
static void Run(volatile u32 *r, int n, u32 descriptor, u32 a, u32 b) {
	volatile u32 *base0 = BASE_BUF(0);
	volatile u32 *top0 = TOP_BUF(0);
	for (int i = 0; i < 16; i++) {
		top0[i] = fronts[i];
		base0[32 + i] = backs[i];
		base0[i] = 0x777777;
	}
	DMAC(8) = 3;
	asm volatile("sync");
	MeClearDatapath();
	DP(ICN_TOP) = 0;
	DP(ICN_WRITE) = 0;
	DP(ICN_BASE) = 0x4440;
	DP(SWEN) = 0;
	DP(FU_PRIMARY(0)) = MUX(SEL_TOP(0), SEL_BASE(0)) | descriptor;
	DP(FU_PRIMARY_A(0)) = a;
	DP(FU_PRIMARY_B(0)) = b;
	DP(AGU(0, TOP, MODE)) = 0x84000000;
	DP(AGU(0, TOP, COUNT)) = 0x00010000 | 15;
	DP(AGU(0, BASE, MODE)) = 0x84000000 | 32;
	DP(AGU(0, BASE, COUNT)) = 0x00010000 | 15;
	DP(AGU(0, WRITE, MODE)) = 0x84000000 | (6 << 16);
	DP(AGU(0, WRITE, COUNT)) = 0x00010000 | 15;
	DMAC(8) = 0x18;
	asm volatile("sync");
	volatile u32 *out = r + 1 + n * 17;
	out[0] = MeWaitStatus(0x800);
	for (int i = 0; i < 16; i++)
		out[1 + i] = base0[i];
}

static void MeMain(volatile u32 *r) {
	PROGRESS(10);
	MeVmeClocks();
	DMAC(0) |= 0x80;
	DMAC(4) |= 0x10;
	for (int n = 0; n < NUM_OPS; n++) {
		PROGRESS(100 + n);
		Run(r, n, OPCODE(ops[n]), A_VALUE, B_VALUE);
	}
	for (int n = 0; n < NUM_VARIANTS; n++) {
		PROGRESS(300 + n);
		Run(r, NUM_OPS + n, OPCODE(variants[n][0]) | variants[n][1], A_VALUE, B_VALUE);
	}
	for (int n = 0; n < NUM_OTHER; n++) {
		PROGRESS(400 + n);
		Run(r, NUM_OPS + NUM_VARIANTS + n, OPCODE(otherOps[n]), OTHER_A, OTHER_B);
	}
	PROGRESS(ME_DONE);
	while (1) {
		continue;
	}
}

static void PrintRun(const u32 *w, const char *title) {
	if (w[0] >= 200000) {
		printf("%s: timed out\n", title);
		return;
	}
	PrintWords(title, w + 1, 16);
}

int main(int argc, char **argv) {
	static u32 r[RESULT_WORDS];
	int reached = RunOnMe(&MeMain, r, 5000);
	printf("Reached the ME function: %s, finished: %s\n", reached ? "yes" : "no", r[0] == ME_DONE ? "yes" : "no");
	if (r[0] != ME_DONE) {
		printf("Stopped at progress %d\n", (int)r[0]);
	}
	printf("A %06x, B %06x\n", A_VALUE, B_VALUE);
	PrintWords("Front (top 0)", (const u32 *)fronts, 16);
	PrintWords("Back (base 0 [32..])", (const u32 *)backs, 16);
	char title[64];
	for (int n = 0; n < NUM_OPS; n++) {
		snprintf(title, sizeof(title), "Opcode %03x", ops[n]);
		PrintRun(r + 1 + n * 17, title);
	}
	for (int n = 0; n < NUM_VARIANTS; n++) {
		const u32 low = variants[n][1];
		snprintf(title, sizeof(title), "Opcode %03x, sat %d, round %d, k %d", (int)variants[n][0], (int)(low >> 7), (int)((low >> 6) & 1), (int)(low & 0x3F));
		PrintRun(r + 1 + (NUM_OPS + n) * 17, title);
	}
	printf("A %06x, B %06x\n", OTHER_A, OTHER_B);
	for (int n = 0; n < NUM_OTHER; n++) {
		snprintf(title, sizeof(title), "Opcode %03x", otherOps[n]);
		PrintRun(r + 1 + (NUM_OPS + NUM_VARIANTS + n) * 17, title);
	}
	return 0;
}
