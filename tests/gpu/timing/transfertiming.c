// Times GE block transfers across the things that could change the cost: which memories they go
// between, the pixel size, the rectangle's shape, strides and alignment. Timing probe, not a
// pass/fail test.
//
// Motivation: God of War: Ghost of Sparta streams textures with 3.6 to 3.9 MB of block transfers
// from RAM to VRAM every frame, mostly 128 pixels wide at 32 bits, from 1 to 495 rows high. It waits for
// the GE before flipping, so the time they take decides if it runs at 30 or 60 fps.
//
// Results on a PSP-2000 on 6.61, at 333/166. At 222/111 everything takes 1.51 to 1.54 times as long.
// (If it says 333 when asked for 222, look for a fixed CPU clock in the custom firmware's settings.)
// - A cost per transfer, and one per started burst of four 16-byte units in each row. 32 and 16-bit
//   pixels cost the same.
//     ram->vram   1.13us + 0.24us per burst (a 512x256 32-bit copy takes 1.95ms)
//     vram->vram  0.16us + 0.18us
//     vram->ram   0.59us + 0.14us
//     ram->ram    0.88us + 0.34us
// - So a row that isn't aligned to 16 bytes can take a burst more: 10% for 128 32-bit pixels, 63% for 16.
//   From RAM only the source's alignment matters. From VRAM the destination's does too.
// - vram->vram also varies by 5-15% with how far apart the two are.
#include <common.h>

#include <pspkernel.h>
#include <pspge.h>
#include <psppower.h>

#include <stdio.h>
#include <string.h>
#include <malloc.h>

// The test harness echoes stdout to the debug screen, which is in VRAM.
extern unsigned int HAS_DISPLAY;

enum { RAM, VRAM };

typedef struct {
	const char *name;
	int src;
	int dst;
	int bpp;
	int w;
	int h;
	int srcStride;  // In pixels, a multiple of 8.
	int dstStride;
	int srcX;
	int dstX;
	int total;  // Bytes to copy. 0 = TOTAL_BYTES
	int dstOffset;  // Added to the destination address, in bytes.
} Config;

#define TOTAL_BYTES (512 * 1024)
#define AREA_BYTES (1024 * 1024)

static const Config configs[] = {
	// Which memories.
	{ "ram->vram 32bit 512x256", RAM, VRAM, 4, 512, 256, 512, 512 },
	{ "vram->ram 32bit 512x256", VRAM, RAM, 4, 512, 256, 512, 512 },
	{ "vram->vram 32bit 512x256", VRAM, VRAM, 4, 512, 256, 512, 512 },
	{ "ram->ram 32bit 512x256", RAM, RAM, 4, 512, 256, 512, 512 },
	{ "ram->vram 16bit 512x512", RAM, VRAM, 2, 512, 512, 512, 512 },
	{ "vram->ram 16bit 512x512", VRAM, RAM, 2, 512, 512, 512, 512 },
	{ "vram->vram 16bit 512x512", VRAM, VRAM, 2, 512, 512, 512, 512 },
	{ "ram->ram 16bit 512x512", RAM, RAM, 2, 512, 512, 512, 512 },
	// Shapes, packed. 128 wide is what Ghost of Sparta uses.
	{ "ram->vram 32bit 128x512", RAM, VRAM, 4, 128, 512, 128, 128 },
	{ "ram->vram 32bit 128x256", RAM, VRAM, 4, 128, 256, 128, 128 },
	{ "ram->vram 32bit 128x64", RAM, VRAM, 4, 128, 64, 128, 128 },
	{ "ram->vram 32bit 128x16", RAM, VRAM, 4, 128, 16, 128, 128 },
	{ "ram->vram 32bit 128x4", RAM, VRAM, 4, 128, 4, 128, 128 },
	{ "ram->vram 32bit 128x2", RAM, VRAM, 4, 128, 2, 128, 128 },
	{ "ram->vram 32bit 128x1", RAM, VRAM, 4, 128, 1, 128, 128 },
	{ "ram->vram 32bit 64x64", RAM, VRAM, 4, 64, 64, 64, 64 },
	{ "ram->vram 32bit 32x32", RAM, VRAM, 4, 32, 32, 32, 32 },
	{ "ram->vram 32bit 16x16", RAM, VRAM, 4, 16, 16, 16, 16 },
	{ "ram->vram 32bit 8x64", RAM, VRAM, 4, 8, 64, 8, 8 },
	{ "ram->vram 16bit 128x256", RAM, VRAM, 2, 128, 256, 128, 128 },
	{ "ram->vram 16bit 32x32", RAM, VRAM, 2, 32, 32, 32, 32 },
	{ "vram->vram 32bit 128x256", VRAM, VRAM, 4, 128, 256, 128, 128 },
	{ "vram->vram 32bit 32x32", VRAM, VRAM, 4, 32, 32, 32, 32 },
	// Not packed.
	{ "ram->vram 32bit 128x256 to stride 512", RAM, VRAM, 4, 128, 256, 128, 512 },
	{ "ram->vram 32bit 128x256 from stride 512", RAM, VRAM, 4, 128, 256, 512, 128 },
	{ "ram->vram 32bit 32x256 both strides 512", RAM, VRAM, 4, 32, 256, 512, 512 },
	{ "ram->vram 32bit 4x256 both strides 512", RAM, VRAM, 4, 4, 256, 512, 512, 0, 0, 128 * 1024 },
	{ "ram->vram 32bit 1x256 both strides 512", RAM, VRAM, 4, 1, 256, 512, 512, 0, 0, 32 * 1024 },
	// Source and destination rows not on 16 bytes, by the same amount and by different ones.
	{ "ram->vram 32bit 128x256 x+1 both", RAM, VRAM, 4, 128, 256, 512, 512, 1, 1 },
	{ "ram->vram 32bit 128x256 x+1 src", RAM, VRAM, 4, 128, 256, 512, 512, 1, 0 },
	{ "ram->vram 32bit 128x256 x+1 dst", RAM, VRAM, 4, 128, 256, 512, 512, 0, 1 },
	// The cost per row, by width.
	{ "ram->vram 32bit 8x256 both strides 512", RAM, VRAM, 4, 8, 256, 512, 512, 0, 0, 256 * 1024 },
	{ "ram->vram 32bit 16x256 both strides 512", RAM, VRAM, 4, 16, 256, 512, 512 },
	{ "ram->vram 32bit 64x256 both strides 512", RAM, VRAM, 4, 64, 256, 512, 512 },
	{ "ram->vram 32bit 256x256 both strides 512", RAM, VRAM, 4, 256, 256, 512, 512 },
	{ "vram->vram 32bit 4x256 both strides 512", VRAM, VRAM, 4, 4, 256, 512, 512, 0, 0, 128 * 1024 },
	{ "vram->vram 32bit 32x256 both strides 512", VRAM, VRAM, 4, 32, 256, 512, 512 },
	{ "vram->ram 32bit 4x256 both strides 512", VRAM, RAM, 4, 4, 256, 512, 512, 0, 0, 128 * 1024 },
	{ "vram->ram 32bit 32x256 both strides 512", VRAM, RAM, 4, 32, 256, 512, 512 },
	{ "ram->ram 32bit 4x256 both strides 512", RAM, RAM, 4, 4, 256, 512, 512, 0, 0, 128 * 1024 },
	{ "ram->ram 32bit 32x256 both strides 512", RAM, RAM, 4, 32, 256, 512, 512 },
	// The cost per transfer in the other directions.
	{ "vram->vram 32bit 128x1", VRAM, VRAM, 4, 128, 1, 128, 128 },
	{ "vram->ram 32bit 128x1", VRAM, RAM, 4, 128, 1, 128, 128 },
	{ "ram->ram 32bit 128x1", RAM, RAM, 4, 128, 1, 128, 128 },
	// Offsets within a row, 128x256 with both strides 512. 4 pixels are 16 bytes.
	{ "ram->vram 32bit 128x256 src x+0 dst x+0", RAM, VRAM, 4, 128, 256, 512, 512, 0, 0 },
	{ "ram->vram 32bit 128x256 src x+1 dst x+0", RAM, VRAM, 4, 128, 256, 512, 512, 1, 0 },
	{ "ram->vram 32bit 128x256 src x+2 dst x+0", RAM, VRAM, 4, 128, 256, 512, 512, 2, 0 },
	{ "ram->vram 32bit 128x256 src x+3 dst x+0", RAM, VRAM, 4, 128, 256, 512, 512, 3, 0 },
	{ "ram->vram 32bit 128x256 src x+4 dst x+0", RAM, VRAM, 4, 128, 256, 512, 512, 4, 0 },
	{ "ram->vram 32bit 128x256 src x+8 dst x+0", RAM, VRAM, 4, 128, 256, 512, 512, 8, 0 },
	{ "ram->vram 32bit 128x256 src x+12 dst x+0", RAM, VRAM, 4, 128, 256, 512, 512, 12, 0 },
	{ "ram->vram 32bit 128x256 src x+16 dst x+0", RAM, VRAM, 4, 128, 256, 512, 512, 16, 0 },
	{ "ram->vram 32bit 128x256 src x+0 dst x+1", RAM, VRAM, 4, 128, 256, 512, 512, 0, 1 },
	{ "ram->vram 32bit 128x256 src x+0 dst x+2", RAM, VRAM, 4, 128, 256, 512, 512, 0, 2 },
	{ "ram->vram 32bit 128x256 src x+0 dst x+3", RAM, VRAM, 4, 128, 256, 512, 512, 0, 3 },
	{ "ram->vram 32bit 128x256 src x+0 dst x+4", RAM, VRAM, 4, 128, 256, 512, 512, 0, 4 },
	{ "ram->vram 32bit 128x256 src x+0 dst x+8", RAM, VRAM, 4, 128, 256, 512, 512, 0, 8 },
	{ "ram->vram 32bit 128x256 src x+0 dst x+12", RAM, VRAM, 4, 128, 256, 512, 512, 0, 12 },
	{ "ram->vram 32bit 128x256 src x+0 dst x+16", RAM, VRAM, 4, 128, 256, 512, 512, 0, 16 },
	{ "ram->vram 32bit 128x256 src x+1 dst x+1", RAM, VRAM, 4, 128, 256, 512, 512, 1, 1 },
	{ "ram->vram 32bit 128x256 src x+2 dst x+1", RAM, VRAM, 4, 128, 256, 512, 512, 2, 1 },
	{ "ram->vram 32bit 128x256 src x+1 dst x+2", RAM, VRAM, 4, 128, 256, 512, 512, 1, 2 },
	{ "ram->vram 32bit 128x256 src x+4 dst x+4", RAM, VRAM, 4, 128, 256, 512, 512, 4, 4 },
	{ "ram->vram 32bit 128x256 src x+8 dst x+8", RAM, VRAM, 4, 128, 256, 512, 512, 8, 8 },
	{ "vram->vram 32bit 128x256 src x+0 dst x+0", VRAM, VRAM, 4, 128, 256, 512, 512, 0, 0 },
	{ "vram->vram 32bit 128x256 src x+1 dst x+0", VRAM, VRAM, 4, 128, 256, 512, 512, 1, 0 },
	{ "vram->vram 32bit 128x256 src x+4 dst x+0", VRAM, VRAM, 4, 128, 256, 512, 512, 4, 0 },
	{ "vram->vram 32bit 128x256 src x+8 dst x+0", VRAM, VRAM, 4, 128, 256, 512, 512, 8, 0 },
	{ "vram->vram 32bit 128x256 src x+0 dst x+1", VRAM, VRAM, 4, 128, 256, 512, 512, 0, 1 },
	{ "vram->vram 32bit 128x256 src x+0 dst x+4", VRAM, VRAM, 4, 128, 256, 512, 512, 0, 4 },
	{ "vram->vram 32bit 128x256 src x+0 dst x+8", VRAM, VRAM, 4, 128, 256, 512, 512, 0, 8 },
	{ "vram->vram 32bit 128x256 src x+1 dst x+1", VRAM, VRAM, 4, 128, 256, 512, 512, 1, 1 },
	{ "vram->vram 32bit 128x256 src x+4 dst x+4", VRAM, VRAM, 4, 128, 256, 512, 512, 4, 4 },
	{ "vram->ram 32bit 128x256 src x+0 dst x+0", VRAM, RAM, 4, 128, 256, 512, 512, 0, 0 },
	{ "vram->ram 32bit 128x256 src x+1 dst x+0", VRAM, RAM, 4, 128, 256, 512, 512, 1, 0 },
	{ "vram->ram 32bit 128x256 src x+4 dst x+0", VRAM, RAM, 4, 128, 256, 512, 512, 4, 0 },
	{ "vram->ram 32bit 128x256 src x+8 dst x+0", VRAM, RAM, 4, 128, 256, 512, 512, 8, 0 },
	{ "vram->ram 32bit 128x256 src x+0 dst x+1", VRAM, RAM, 4, 128, 256, 512, 512, 0, 1 },
	{ "vram->ram 32bit 128x256 src x+0 dst x+4", VRAM, RAM, 4, 128, 256, 512, 512, 0, 4 },
	{ "vram->ram 32bit 128x256 src x+0 dst x+8", VRAM, RAM, 4, 128, 256, 512, 512, 0, 8 },
	{ "vram->ram 32bit 128x256 src x+1 dst x+1", VRAM, RAM, 4, 128, 256, 512, 512, 1, 1 },
	{ "vram->ram 32bit 128x256 src x+4 dst x+4", VRAM, RAM, 4, 128, 256, 512, 512, 4, 4 },
	// The same for small ones, where the ends of the rows matter more.
	{ "ram->vram 32bit 16x256 src x+0 dst x+0", RAM, VRAM, 4, 16, 256, 512, 512, 0, 0 },
	{ "ram->vram 32bit 16x256 src x+1 dst x+0", RAM, VRAM, 4, 16, 256, 512, 512, 1, 0 },
	{ "ram->vram 32bit 16x256 src x+4 dst x+0", RAM, VRAM, 4, 16, 256, 512, 512, 4, 0 },
	{ "ram->vram 32bit 16x256 src x+8 dst x+0", RAM, VRAM, 4, 16, 256, 512, 512, 8, 0 },
	{ "ram->vram 32bit 16x256 src x+0 dst x+1", RAM, VRAM, 4, 16, 256, 512, 512, 0, 1 },
	{ "ram->vram 32bit 16x256 src x+0 dst x+4", RAM, VRAM, 4, 16, 256, 512, 512, 0, 4 },
	{ "ram->vram 32bit 16x256 src x+0 dst x+8", RAM, VRAM, 4, 16, 256, 512, 512, 0, 8 },
	{ "ram->vram 32bit 16x256 src x+1 dst x+1", RAM, VRAM, 4, 16, 256, 512, 512, 1, 1 },
	// How far apart they are in VRAM, in case it's divided into banks.
	{ "vram->vram 32bit 128x256 dst +0x10", VRAM, VRAM, 4, 128, 256, 128, 128, 0, 0, 0, 0x10 },
	{ "vram->vram 32bit 128x256 dst +0x40", VRAM, VRAM, 4, 128, 256, 128, 128, 0, 0, 0, 0x40 },
	{ "vram->vram 32bit 128x256 dst +0x200", VRAM, VRAM, 4, 128, 256, 128, 128, 0, 0, 0, 0x200 },
	{ "vram->vram 32bit 128x256 dst +0x800", VRAM, VRAM, 4, 128, 256, 128, 128, 0, 0, 0, 0x800 },
	{ "vram->vram 32bit 128x256 dst +0x1000", VRAM, VRAM, 4, 128, 256, 128, 128, 0, 0, 0, 0x1000 },
	{ "vram->vram 32bit 128x256 dst +0x2000", VRAM, VRAM, 4, 128, 256, 128, 128, 0, 0, 0, 0x2000 },
	{ "vram->vram 32bit 128x256 dst +0x4000", VRAM, VRAM, 4, 128, 256, 128, 128, 0, 0, 0, 0x4000 },
	{ "vram->vram 32bit 128x256 dst +0x8000", VRAM, VRAM, 4, 128, 256, 128, 128, 0, 0, 0, 0x8000 },
	{ "vram->vram 32bit 128x256 dst +0x10000", VRAM, VRAM, 4, 128, 256, 128, 128, 0, 0, 0, 0x10000 },
	// Does it scale with the size?
	{ "ram->vram 32bit 512x256 x4", RAM, VRAM, 4, 512, 256, 512, 512, 0, 0, 2048 * 1024 },
	{ "ram->vram 32bit 128x1 once", RAM, VRAM, 4, 128, 1, 128, 128, 0, 0, 512 },
};

#define REPEATS 8

// Up to 2048 transfers of 8 commands, and the end.
static u32 __attribute__((aligned(64))) g_list[2048 * 8 + 16];
static u8 *g_ram[2];

static u32 areaAddr(int mem, int isDst) {
	if (mem == VRAM) {
		return 0x04000000 + (isDst ? AREA_BYTES : 0);
	}
	return (u32)g_ram[isDst] & 0x0FFFFFFF;
}

// Returns the number of transfers.
static int buildList(const Config *c) {
	const int size = c->w * c->h * c->bpp;
	const int count = c->total ? c->total / size : TOTAL_BYTES / size;
	// The memory each one spans. They go through the area one after another, like uploads of separate textures.
	const int srcSpan = c->srcStride * c->h * c->bpp;
	const int dstSpan = c->dstStride * c->h * c->bpp;
	// The offset rows reach past the end of the last span, so leave one out.
	const int srcSlots = AREA_BYTES / srcSpan - (c->srcX ? 1 : 0);
	const int dstSlots = AREA_BYTES / dstSpan - (c->dstX || c->dstOffset ? 1 : 0);
	// Uncached.
	u32 *p = (u32 *)((u32)g_list | 0x40000000);
	int i;
	for (i = 0; i < count; i++) {
		const u32 src = areaAddr(c->src, 0) + (i % srcSlots) * srcSpan;
		const u32 dst = areaAddr(c->dst, 1) + c->dstOffset + (i % dstSlots) * dstSpan;
		*p++ = 0xB2000000 | (src & 0x00FFFFFF);
		*p++ = 0xB3000000 | ((src >> 8) & 0x00FF0000) | c->srcStride;
		*p++ = 0xB4000000 | (dst & 0x00FFFFFF);
		*p++ = 0xB5000000 | ((dst >> 8) & 0x00FF0000) | c->dstStride;
		*p++ = 0xEB000000 | c->srcX;
		*p++ = 0xEC000000 | c->dstX;
		*p++ = 0xEE000000 | ((c->h - 1) << 10) | (c->w - 1);
		*p++ = 0xEA000000 | (c->bpp == 4 ? 1 : 0);
	}
	*p++ = 0x0F000000;  // FINISH
	*p++ = 0x0C000000;  // END
	return count;
}

static int runList() {
	const u32 t0 = sceKernelGetSystemTimeLow();
	const int id = sceGeListEnQueue((void *)((u32)g_list & 0x0FFFFFFF), NULL, -1, NULL);
	if (id < 0) {
		return id;
	}
	sceGeListSync(id, 0);
	return (int)(sceKernelGetSystemTimeLow() - t0);
}

static void measure(int *minUs, int *avgUs) {
	int sum = 0, r;
	*minUs = 0x7FFFFFFF;
	runList();  // Warm up.
	for (r = 0; r < REPEATS; r++) {
		const int us = runList();
		sum += us;
		if (us < *minUs) {
			*minUs = us;
		}
	}
	*avgUs = sum / REPEATS;
}

int main(int argc, char *argv[]) {
	HAS_DISPLAY = 0;

	int i, k, c, minUs, avgUs;
	for (i = 0; i < 2; i++) {
		g_ram[i] = memalign(64, AREA_BYTES);
	}
	for (i = 0; i < AREA_BYTES; i++) {
		g_ram[0][i] = (u8)((i * 2654435761u) >> 24);
	}
	memset(g_ram[1], 0, AREA_BYTES);
	sceKernelDcacheWritebackInvalidateAll();

	static const int clocks[2][3] = { { 222, 222, 111 }, { 333, 333, 166 } };
	for (k = 0; k < 2; k++) {
		const int result = scePowerSetClockFrequency(clocks[k][0], clocks[k][1], clocks[k][2]);
		sceKernelDelayThread(50000);
		printf("clocks: asked for %d/%d (%08x), cpu %d, bus %d\n", clocks[k][0], clocks[k][2], result, scePowerGetCpuClockFrequencyInt(), scePowerGetBusClockFrequencyInt());
		printf("%-44s %6s %8s %8s %8s\n", "config", "count", "bytes", "min us", "avg us");

		((u32 *)((u32)g_list | 0x40000000))[0] = 0x0F000000;
		((u32 *)((u32)g_list | 0x40000000))[1] = 0x0C000000;
		measure(&minUs, &avgUs);
		printf("%-44s %6d %8d %8d %8d\n", "empty list", 0, 0, minUs, avgUs);

		for (c = 0; c < ARRAY_SIZE(configs); c++) {
			const Config *cfg = &configs[c];
			const int count = buildList(cfg);
			measure(&minUs, &avgUs);
			printf("%-44s %6d %8d %8d %8d\n", cfg->name, count, count * cfg->w * cfg->h * cfg->bpp, minUs, avgUs);
		}

		// Check that the copies do happen: the first configuration again, with a cleared destination.
		buildList(&configs[0]);
		memset((void *)(0x44000000 + AREA_BYTES), 0, TOTAL_BYTES);
		runList();
		printf("copied: %s\n", memcmp((void *)(0x44000000 + AREA_BYTES), g_ram[0], TOTAL_BYTES) == 0 ? "ok" : "WRONG");
	}
	scePowerSetClockFrequency(222, 222, 111);

	free(g_ram[0]);
	free(g_ram[1]);
	return 0;
}
