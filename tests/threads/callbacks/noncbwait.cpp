#include "shared.h"

#include <pspctrl.h>
#include <pspge.h>
#include <psputils.h>

// A callback notified while its thread is in a wait that doesn't take callbacks (a plain semaphore
// wait, a ctrl read, a GE list or draw sync) doesn't run during that wait, only at the next point
// that processes callbacks.

static int hits = 0;
static SceUID cb = -1;
static SceUID sema = -1;
static int listId = -1;
static unsigned int __attribute__((aligned(16))) listMem[16];
static volatile unsigned int *list;

static int callbackFunc(int arg1, int arg2, void *arg) {
	hits++;
	checkpoint("    callback ran");
	return 0;
}

enum Release {
	RELEASE_NONE,
	RELEASE_SEMA,
	RELEASE_STALL,
};

static Release release;
static bool notify;
// The notifier doesn't print: main preempts it as soon as the wait ends.
static int notifyResult;
static int releaseResult;
static SceUID notifier = -1;

// Higher priority than main, and starts after main is in its wait: a GE sync on a stalled list
// doesn't give lower priority threads a turn.
static int notifierFunc(SceSize argSize, void *argp) {
	sceKernelDelayThread(1000);
	if (notify) {
		notifyResult = sceKernelNotifyCallback(cb, 1);
	}
	if (release == RELEASE_SEMA) {
		releaseResult = sceKernelSignalSema(sema, 1);
	} else if (release == RELEASE_STALL) {
		releaseResult = sceGeListUpdateStallAddr(listId, (void *)(list + 2)) >= 0 ? 0 : -1;
	}
	return 0;
}

static void startNotifier(bool n, Release r) {
	notify = n;
	release = r;
	notifyResult = -1;
	releaseResult = -1;
	notifier = sceKernelCreateThread("notifier", &notifierFunc, sceKernelGetThreadCurrentPriority() - 2, 0x1000, 0, NULL);
	sceKernelStartThread(notifier, 0, NULL);
}

static void finish(const char *title) {
	// Callbacks that ran during the wait are counted before anything here can process them.
	int during = hits;
	sceKernelWaitThreadEnd(notifier, NULL);
	sceKernelDeleteThread(notifier);
	if (notify) {
		checkpoint("  notify from the other thread: %08x", notifyResult);
	}
	if (release != RELEASE_NONE) {
		checkpoint("  release: %08x", releaseResult);
	}
	checkpoint("  %s, callback ran %d times during the wait", title, during);
	checkpoint("  check: %08x", sceKernelCheckCallback());
	hits = 0;
}

static void enqueueStalled() {
	list[0] = 0x0F000000;  // FINISH
	list[1] = 0x0C000000;  // END
	listId = sceGeListEnQueue((void *)list, (void *)list, -1, NULL);
}

extern "C" int main(int argc, char *argv[]) {
	list =(volatile unsigned int *)((unsigned int)listMem | 0x40000000);
	sceKernelDcacheWritebackInvalidateAll();
	cb = sceKernelCreateCallback("cb", &callbackFunc, NULL);
	sema = sceKernelCreateSema("sema", 0, 0, 1, NULL);
	sceCtrlSetSamplingCycle(0);
	sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);

	checkpointNext("Semaphore wait:");
	startNotifier(true, RELEASE_SEMA);
	checkpoint("  wait: %08x", sceKernelWaitSema(sema, 1, NULL));
	finish("semaphore");

	checkpointNext("Ctrl read:");
	SceCtrlData pad;
	// Read the current sample, so the next read waits for a new one.
	sceCtrlReadBufferPositive(&pad, 1);
	startNotifier(true, RELEASE_NONE);
	checkpoint("  read: %08x", sceCtrlReadBufferPositive(&pad, 1));
	finish("ctrl read");

	checkpointNext("GE list sync:");
	enqueueStalled();
	checkpoint("  enqueued: %s", listId >= 0 ? "OK" : "failed");
	startNotifier(true, RELEASE_STALL);
	checkpoint("  sync: %08x", sceGeListSync(listId, 0));
	finish("GE list sync");

	checkpointNext("GE draw sync:");
	enqueueStalled();
	checkpoint("  enqueued: %s", listId >= 0 ? "OK" : "failed");
	startNotifier(true, RELEASE_STALL);
	checkpoint("  sync: %08x", sceGeDrawSync(0));
	finish("GE draw sync");

	checkpointNext("Notified by itself before a GE draw sync:");
	checkpoint("  notify: %08x", sceKernelNotifyCallback(cb, 2));
	enqueueStalled();
	checkpoint("  enqueued: %s", listId >= 0 ? "OK" : "failed");
	startNotifier(false, RELEASE_STALL);
	checkpoint("  sync: %08x", sceGeDrawSync(0));
	finish("GE draw sync");

	sceKernelDeleteSema(sema);
	sceKernelDeleteCallback(cb);
	return 0;
}
