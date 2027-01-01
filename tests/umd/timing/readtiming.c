// Times reads from the UMD, as a block device (umd0:, sizes and positions in sectors) and through
// the file system (disc0:, in bytes), and from the flash and the memory stick to compare. Timing
// probe, not a pass/fail test. Needs a game disc of 900 MB or more in the drive.
//
// Results on a PSP on 6.61, with a 1.6 GB disc (two runs agree, except where a range is given):
// - umd0: and disc0: take the same time for the same number of bytes.
// - Long reads from the UMD run at 1.4 MB/s at sector 20000, 1.5 at 60000 and 1.6 near the end.
// - Short reads that follow on from the last one take about 4ms plus 0.55ms per sector (3 MB/s at 32
//   sectors), presumably from what the drive has read ahead. So does reading the same place again.
// - Skipping ahead, then reading one sector: 64 sectors 150ms, 256 250ms, 1024 300ms, 4096 630ms,
//   16384 to 131072 0.85 to 1.25s.
// - Opening a file: disc0: 1.2ms (190ms the first time), flash0: 0.3 to 1.3ms, ms0: 10.5ms.
// - Opening a file that does not exist: flash0: 0.3 to 1.3ms, but 7ms in vsh/resource, which has many
//   files. ms0: 10.5 to 12.5ms. sceIoGetstat takes about as long as an open.
// - Reading from flash0: 3.7 MB/s. From ms0: 16.6 MB/s (depends on the card).
// - A read past the end of a file only takes as long as what's there: asking for 1 MB of a 472 byte
//   file costs the same as asking for 1 KB.
#include <common.h>

#include <pspkernel.h>
#include <pspiofilemgr.h>
#include <pspumd.h>

#include <stdio.h>
#include <string.h>
#include <malloc.h>

// The test harness echoes stdout to the debug screen.
extern unsigned int HAS_DISPLAY;

#define SECTOR 2048
#define BUF_SECTORS 512
#define BUF_SIZE (BUF_SECTORS * SECTOR)
#define REPEATS 3
#define MS_FILE "ms0:/__readtiming.bin"

static u8 *g_buf;
static int g_discSectors;

static u32 now() {
	return sceKernelGetSystemTimeLow();
}

static void printRow(const char *name, int bytes, int result, const u32 *us) {
	u32 best = us[0];
	int i;
	printf("%-30s %8d %08x ", name, bytes, result);
	for (i = 0; i < REPEATS; i++) {
		printf(" %7u", (unsigned int)us[i]);
		if (us[i] < best) {
			best = us[i];
		}
	}
	// Bytes per ms is KB/s, in units of 1000.
	printf("  %6u KB/s\n", best ? (unsigned int)((u64)bytes * 1000 / best) : 0);
}

// Reads one after another, each starting where the last one ended, after a read that gets the
// head there. unit is what sizes and positions count in: 1 for bytes, SECTOR for sectors.
static void sequential(const char *dev, int fd, int startSector, int unit) {
	static const int sizes[] = { 1, 2, 4, 8, 16, 32, 64, 128, 256, 512 };
	int pos = startSector;
	int i, r;
	for (i = 0; i < ARRAY_SIZE(sizes); i++) {
		char name[64];
		u32 us[REPEATS];
		int result = 0;
		const int count = sizes[i] * (SECTOR / unit);
		sceIoLseek32(fd, pos * (SECTOR / unit), PSP_SEEK_SET);
		sceIoRead(fd, g_buf, 32 * (SECTOR / unit));
		pos += 32;
		for (r = 0; r < REPEATS; r++) {
			const u32 t = now();
			result = sceIoRead(fd, g_buf, count);
			us[r] = now() - t;
			pos += sizes[i];
		}
		snprintf(name, sizeof(name), "%s seq %d sectors", dev, sizes[i]);
		printRow(name, sizes[i] * SECTOR, result, us);
	}
}

static void same(const char *dev, int fd, int sector, int sectors, int unit) {
	char name[64];
	u32 us[REPEATS];
	int r, result = 0;
	for (r = 0; r < REPEATS; r++) {
		sceIoLseek32(fd, sector * (SECTOR / unit), PSP_SEEK_SET);
		const u32 t = now();
		result = sceIoRead(fd, g_buf, sectors * (SECTOR / unit));
		us[r] = now() - t;
	}
	snprintf(name, sizeof(name), "%s same %d sectors", dev, sectors);
	printRow(name, sectors * SECTOR, result, us);
}

// One sector, after moving the head a distance away from where the previous read ended.
static void seeks(int fd) {
	static const int distances[] = { 16, 64, 256, 1024, 4096, 16384, 65536, 131072 };
	int i, r;
	for (i = 0; i < ARRAY_SIZE(distances); i++) {
		char name[64];
		u32 us[REPEATS];
		int result = 0;
		for (r = 0; r < REPEATS; r++) {
			// Far from the places before, so the drive hasn't read ahead to it.
			const int base = 100000 + (i * REPEATS + r) * 8192;
			sceIoLseek32(fd, base, PSP_SEEK_SET);
			sceIoRead(fd, g_buf, 16);
			sceIoLseek32(fd, base + 16 + distances[i], PSP_SEEK_SET);
			const u32 t = now();
			result = sceIoRead(fd, g_buf, 1);
			us[r] = now() - t;
		}
		snprintf(name, sizeof(name), "umd seek %d, 1 sector", distances[i]);
		printRow(name, SECTOR, result, us);
	}
}

// Reads from the start of a file, asking for count bytes however long it is.
static void file(const char *path, int count) {
	char name[64];
	u32 openUs[REPEATS], us[REPEATS];
	int r, result = 0;
	for (r = 0; r < REPEATS; r++) {
		u32 t = now();
		const int fd = sceIoOpen(path, PSP_O_RDONLY, 0);
		openUs[r] = now() - t;
		if (fd < 0) {
			printf("%s: open failed %08x\n", path, fd);
			return;
		}
		t = now();
		result = sceIoRead(fd, g_buf, count);
		us[r] = now() - t;
		sceIoClose(fd);
	}
	printRow(path, 0, 0, openUs);
	snprintf(name, sizeof(name), "  read, asked %d", count);
	printRow(name, result > 0 ? result : 0, result, us);
}

// Opens each file for the first time since boot (if nothing else has), then twice more. Then sceIoGetstat.
static void opens() {
	static const char *const paths[] = {
		"flash0:/font/ltn1.pgf",
		"flash0:/font/ltn5.pgf",
		"flash0:/font/kr0.pgf",
		"flash0:/vsh/resource/topmenu_plugin.rco",
		"flash0:/vsh/resource/opening_plugin.rco",
		"flash0:/vsh/module/opening_plugin.prx",
		"flash0:/kd/mpeg_vsh.prx",
		"flash0:/kd/libpsmfplayer.prx",
		"flash0:/missing.bin",
		"flash0:/font/missing.pgf",
		"flash0:/vsh/resource/missing.rco",
		"ms0:/missing.bin",
		"ms0:/PSP/GAME/missing.bin",
	};
	int i, r;
	printf("opens and sceIoGetstat\n");
	for (i = 0; i < ARRAY_SIZE(paths); i++) {
		SceIoStat stat;
		u32 us[REPEATS], statUs;
		int fd = 0, statResult;
		for (r = 0; r < REPEATS; r++) {
			const u32 t = now();
			fd = sceIoOpen(paths[i], PSP_O_RDONLY, 0);
			us[r] = now() - t;
			if (fd >= 0) {
				sceIoClose(fd);
			}
		}
		statUs = now();
		statResult = sceIoGetstat(paths[i], &stat);
		statUs = now() - statUs;
		printf("%-42s %08x  %6u %6u %6u  stat %08x %6u\n", paths[i], fd >= 0 ? 0 : fd, (unsigned int)us[0], (unsigned int)us[1], (unsigned int)us[2], statResult, (unsigned int)statUs);
	}
}

static int activate() {
	int result;
	printf("sceUmdCheckMedium: %d\n", sceUmdCheckMedium());
	if (!sceUmdCheckMedium()) {
		return 0;
	}
	result = sceUmdActivate(1, "disc0:");
	printf("sceUmdActivate: %08x\n", result);
	result = sceUmdWaitDriveStatWithTimer(PSP_UMD_READY, 8000000);
	printf("wait for ready: %08x, stat %02x\n", result, sceUmdGetDriveStat());
	return result >= 0;
}

static void testUmd() {
	static const char *const devices[] = { "umd0:", "umd1:", "umd:" };
	char path[64];
	int i, fd = -1, lbnFd;
	u32 t;
	for (i = 0; i < ARRAY_SIZE(devices); i++) {
		int test;
		t = now();
		test = sceIoOpen(devices[i], PSP_O_RDONLY, 0);
		t = now() - t;
		printf("open %s: %s %08x, %u us\n", devices[i], test >= 0 ? "ok" : "failed", test >= 0 ? 0 : test, (unsigned int)t);
		if (test >= 0) {
			if (fd < 0) {
				fd = test;
			} else {
				sceIoClose(test);
			}
		}
	}
	if (fd < 0) {
		return;
	}

	t = now();
	i = sceIoLseek32(fd, 16, PSP_SEEK_SET);
	printf("seek to 16: %d\n", i);
	i = sceIoRead(fd, g_buf, 1);
	// The volume's size is in the primary volume descriptor.
	memcpy(&g_discSectors, g_buf + 80, 4);
	printf("read 1: %08x in %u us, %.5s, %d sectors\n", i, (unsigned int)(now() - t), g_buf + 1, g_discSectors);
	if (i != 1 || g_discSectors < 450000) {
		printf("not a sector read, or the disc is too small\n");
		sceIoClose(fd);
		return;
	}

	sequential("umd0", fd, 20000, SECTOR);
	// Further out, for a speed that depends on the radius.
	sequential("umd0 far", fd, g_discSectors - 8192, SECTOR);
	same("umd0", fd, 40000, 1, SECTOR);
	same("umd0", fd, 40100, 32, SECTOR);
	same("umd0", fd, 40200, 256, SECTOR);
	seeks(fd);
	sceIoClose(fd);

	snprintf(path, sizeof(path), "disc0:/sce_lbn0x%x_size0x%x", 60000, 8192 * SECTOR);
	t = now();
	lbnFd = sceIoOpen(path, PSP_O_RDONLY, 0);
	printf("open %s: %s, %u us\n", path, lbnFd >= 0 ? "ok" : "failed", (unsigned int)(now() - t));
	if (lbnFd >= 0) {
		sequential("disc0", lbnFd, 0, 1);
		sceIoClose(lbnFd);
	}
	file("disc0:/PSP_GAME/PARAM.SFO", 1024);
	file("disc0:/PSP_GAME/PARAM.SFO", BUF_SIZE);
}

static void testMs() {
	int fd = sceIoOpen(MS_FILE, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
	if (fd < 0) {
		printf("%s: create failed %08x\n", MS_FILE, fd);
		return;
	}
	memset(g_buf, 0x5A, BUF_SIZE);
	const u32 t = now();
	const int written = sceIoWrite(fd, g_buf, BUF_SIZE);
	printf("ms0 write %d: %u us\n", written, (unsigned int)(now() - t));
	sceIoClose(fd);
	file(MS_FILE, 2048);
	file(MS_FILE, 65536);
	file(MS_FILE, BUF_SIZE);
	sceIoRemove(MS_FILE);
}

int main(int argc, char *argv[]) {
	HAS_DISPLAY = 0;
	g_buf = memalign(64, BUF_SIZE);

	printf("%-30s %8s %8s  %7s %7s %7s\n", "", "bytes", "result", "us", "us", "us");
	opens();
	if (activate()) {
		testUmd();
	} else {
		printf("no disc\n");
	}
	file("flash0:/font/jpn0.pgf", 2048);
	file("flash0:/font/jpn0.pgf", 65536);
	file("flash0:/font/jpn0.pgf", BUF_SIZE);
	testMs();

	free(g_buf);
	return 0;
}
