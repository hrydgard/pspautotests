// Runs a C function on the Media Engine. The main CPU puts a bootstrap at 0xBFC00040 (what Sony's
// me_wrapper bootstrap does: the RAM size, bus clocks, cache invalidation, the VME control setup),
// releases the ME, and the bootstrap calls the function through its uncached address, so neither
// CPU's caches matter. The function may only use its argument and the stack, which is in the ME's
// eDRAM. Afterwards the ME goes back to Sony's firmware, the way mcidclan's MIST restarts it.
#include "harness.h"

#define BOOT_ARG_RAMSIZE 0xBFC001EC
#define BOOT_ARG_ENTRY 0xBFC001F0
#define BOOT_ARG_RESULTS 0xBFC001F4
#define BOOT_ARG_SP 0xBFC001F8
#define BOOT_PROGRESS 0xBFC001FC

extern u32 me_stub[];
extern u32 me_stub_end[];

asm(
	".set push\n"
	".set noreorder\n"
	".set noat\n"
	".global me_stub\n"
	".global me_stub_end\n"
	"me_stub:\n"
	"lui $8, 0xBFC0\n"
	"lw $9, 0x1EC($8)\n"
	"lui $11, 0xBC10\n"
	"sw $9, 0x40($11)\n"
	"li $9, 7\n"
	"sw $9, 0x50($11)\n"
	"li $9, -1\n"
	"sw $9, 0x4($11)\n"
	"sync\n"
	".word 0x401A8000\n"  // mfc0 k0, Config
	".word 0x4080E000\n"  // mtc0 zero, TagLo
	".word 0x4080E800\n"  // mtc0 zero, TagHi
	".word 0x7F481240\n"  // ext t0, k0, 9, 3
	".word 0x24190800\n"  // li t9, 0x800
	".word 0x0119D804\n"  // sllv k1, t9, t0
	".word 0x237BFFC0\n"  // addi k1, k1, -0x40
	".word 0x1760FFFE\n"  // bnez k1, -2
	".word 0xBF610000\n"  // cache 1, 0(k1)
	".word 0x7F481180\n"  // ext t0, k0, 6, 3
	".word 0x0119D804\n"  // sllv k1, t9, t0
	".word 0x237BFFC0\n"  // addi k1, k1, -0x40
	".word 0x1760FFFE\n"  // bnez k1, -2
	".word 0xBF710000\n"  // cache 0x11, 0(k1)
	".word 0x40806800\n"  // mtc0 zero, Cause
	".word 0x3C1A2000\n"  // lui k0, 0x2000
	".word 0x409A6000\n"  // mtc0 k0, Status
	// The cache loops used t0.
	"lui $8, 0xBFC0\n"
	"li $9, 1\n"
	"sw $9, 0x1FC($8)\n"
	"lui $26, 0xBCC0\n"
	"li $9, 1\n"
	"sw $9, 0x10($26)\n"
	"1:\n"
	"lw $10, 0x10($26)\n"
	"andi $10, $10, 1\n"
	"beq $10, $9, 1b\n"
	"nop\n"
	"li $9, 1\n"
	"sw $9, 0x70($26)\n"
	"li $9, 8\n"
	"sw $9, 0x30($26)\n"
	"li $9, 2\n"
	"sw $9, 0x40($26)\n"
	"li $9, 2\n"
	"sw $9, 0x1FC($8)\n"
	"lw $29, 0x1F8($8)\n"
	"lw $4, 0x1F4($8)\n"
	"lw $9, 0x1F0($8)\n"
	"jr $9\n"
	"nop\n"
	"me_stub_end:\n"
	".set pop\n"
);

static u32 results[RESULT_WORDS] __attribute__((aligned(64)));
ProgressMark g_progressMarks[32];
int g_progressMarkCount;

int RunOnMe(MeFunc func, u32 *out, int timeoutMs) {
	u32 bootstrap[0xD4 / 4];
	for (int i = 0; i < ARRAY_SIZE(bootstrap); ++i) {
		bootstrap[i] = ((volatile u32 *)0xBFC00040)[i];
	}

	for (int i = 0; i < RESULT_WORDS; ++i) {
		results[i] = 0;
	}
	sceKernelDcacheWritebackInvalidateAll();
	volatile u32 *r = (volatile u32 *)(0xA0000000 | ((u32)results & 0x1FFFFFFF));

	volatile u32 *dest = (volatile u32 *)0xBFC00040;
	for (u32 *src = me_stub; src < me_stub_end; ++src) {
		*dest++ = *src;
	}
	HW(BOOT_ARG_RAMSIZE) = HW(0xBC100040) & 3;
	HW(BOOT_ARG_ENTRY) = 0xA0000000 | ((u32)func & 0x1FFFFFFF);
	HW(BOOT_ARG_RESULTS) = (u32)r;
	// The top of the PSP-1000's 2 MB of ME eDRAM, uncached.
	HW(BOOT_ARG_SP) = 0xA01FFF00;
	HW(BOOT_PROGRESS) = 0;
	sceKernelDcacheWritebackInvalidateAll();
	sceKernelIcacheInvalidateAll();

	// Reset the ME and the VME, and let them go.
	HW(0xBC10004C) = 0x14;
	asm volatile("sync");
	HW(0xBC10004C) = 0;
	asm volatile("sync");

	g_progressMarkCount = 0;
	u32 last = 0xFFFFFFFF;
	const u32 start = sceKernelGetSystemTimeLow();
	while (sceKernelGetSystemTimeLow() - start < (u32)timeoutMs * 1000) {
		const u32 progress = r[0];
		if (progress != last && g_progressMarkCount < 32) {
			g_progressMarks[g_progressMarkCount].progress = progress;
			g_progressMarks[g_progressMarkCount].time = sceKernelGetSystemTimeLow();
			g_progressMarkCount++;
			last = progress;
		}
		if (progress == ME_DONE)
			break;
		sceKernelDelayThread(100);
	}
	for (int i = 0; i < RESULT_WORDS; ++i) {
		out[i] = r[i];
	}
	int reached = HW(BOOT_PROGRESS) == 2;
	if (!reached) {
		printf("The bootstrap stopped at step %d\n", (int)HW(BOOT_PROGRESS));
	}

	// Without Sony's ME code at 0x88300000 (an emulator without the firmware) there's nothing to
	// give it back to: hold it in reset.
	if (HW(0x88300000) == 0) {
		HW(0xBC10004C) |= 4;
		asm volatile("sync");
		return reached;
	}

	// Give the ME back to Sony's firmware: its bootstrap with a0 outside the firmware's image
	// makes it resume from sleep, restoring nothing (0x71C = 0) into the eDRAM.
	volatile u32 *boot = (volatile u32 *)0xBFC00000;
	for (int i = 0; i < ARRAY_SIZE(bootstrap); ++i) {
		boot[0x40 / 4 + i] = bootstrap[i];
	}
	boot[(0x40 + 0x24) / 4] = 0x3C048840;  // lui a0, 0x8840
	boot[(0x40 + 0x28) / 4] = 0;
	boot[0x71C / 4] = 0;
	boot[0x704 / 4] = 0x1F;
	boot[0x700 / 4] = 0;
	sceKernelDcacheWritebackInvalidateAll();
	HW(0xBC10004C) |= 0x34;
	asm volatile("sync");
	HW(0xBC10004C) = 0;
	asm volatile("sync");
	int resumed = 0;
	for (int i = 0; i < 100 && !resumed; ++i) {
		resumed = boot[0x700 / 4] == 0xFFFFFFFC;
		sceKernelDelayThread(1000);
	}
	if (!resumed) {
		printf("Sony's ME firmware didn't resume\n");
	}
	return reached;
}

void PrintWords(const char *title, const u32 *w, int count) {
	printf("%s:", title);
	for (int i = 0; i < count; ++i) {
		printf("%s%08x", (i % 8) == 0 ? "\n  " : " ", (unsigned)w[i]);
	}
	printf("\n");
}
