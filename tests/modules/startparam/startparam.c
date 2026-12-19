// How sceKernelStartModule and sceKernelStopModule use a module's own module_start_thread_parameter
// and module_stop_thread_parameter exports (count, priority, stack size, attr): which values are
// used, which are refused, and how a SceKernelSMOption combines with them. A game EBOOT's
// module_start_thread_parameter sets up its main thread the same way.

#include <common.h>
#include <sys/param.h>
#include <sys/unistd.h>
#include <pspkernel.h>
#include <pspmodulemgr.h>
#include <string.h>

#include "shared.h"

static char cwd[MAXPATHLEN];
static Results results;

static const char *stackRegion(unsigned int addr) {
	addr &= 0x1FFFFFFF;
	if (addr < 0x08400000) {
		return "kernel";
	}
	if (addr < 0x08800000) {
		return "volatile";
	}
	return "user";
}

static void printRecord(const char *label, const ThreadRecord *rec) {
	if (rec->called == 0) {
		printf("    %s thread: didn't run\n", label);
	} else if (rec->called < 0) {
		printf("    %s thread: couldn't refer to itself\n", label);
	} else {
		printf("    %s thread: stack=%08x attr=%08x priority=%02x in %s memory\n", label, rec->stackSize, rec->attr, rec->priority, stackRegion(rec->stack));
	}
}

static SceKernelSMOption *makeOption(SceKernelSMOption *opt, SceSize stacksize, int priority) {
	memset(opt, 0, sizeof(*opt));
	opt->size = sizeof(*opt);
	opt->stacksize = stacksize;
	opt->priority = priority;
	return opt;
}

static void printResult(const char *label, int result) {
	if (result >= 0) {
		printf("  %s: OK\n", label);
	} else {
		printf("  %s: %08x\n", label, result);
	}
}

static void testStartStop(const char *title, const char *child, SceKernelSMOption *startOpt, SceKernelSMOption *stopOpt) {
	char path[MAXPATHLEN + 64];
	memset(&results, 0, sizeof(results));
	Results *ptr = &results;
	int status = 0;

	snprintf(path, sizeof(path), "%s/child_%s.prx", cwd, child);
	printf("%s:\n", title);
	SceUID mod = sceKernelLoadModule(path, 0, NULL);
	if (mod < 0) {
		printf("  load failed: %08x\n", mod);
		return;
	}

	int result = sceKernelStartModule(mod, sizeof(ptr), &ptr, &status, startOpt);
	printResult("start", result);
	printRecord("start", &results.start);
	if (result >= 0) {
		result = sceKernelStopModule(mod, sizeof(ptr), &ptr, &status, stopOpt);
		printResult("stop", result);
		if (result < 0) {
			SceKernelSMOption opt;
			result = sceKernelStopModule(mod, sizeof(ptr), &ptr, &status, makeOption(&opt, 0x2000, 0x20));
			printResult("stop with stack 0x2000, priority 0x20", result);
		}
		printRecord("stop", &results.stop);
	}

	result = sceKernelUnloadModule(mod);
	if (result < 0) {
		printf("  unload failed: %08x\n", result);
	}
}

static void testChild(const char *title, const char *child) {
	testStartStop(title, child, NULL, NULL);
}

int main(int argc, char *argv[]) {
	SceKernelSMOption opt;

	getcwd(cwd, MAXPATHLEN);

	checkpointNext("Defaults:");
	testChild("No parameter export", "none");
	testChild("All zero", "zero");
	testChild("Priority 0, stack 0x2000", "prio00");

	checkpointNext("Start stack size:");
	testChild("Stack 0", "stack0");
	testChild("Stack 0x1", "stack1");
	testChild("Stack 0x100", "stack100");
	testChild("Stack 0x1FF", "stack1ff");
	testChild("Stack 0x200", "stack200");
	testChild("Stack 0x201", "stack201");
	testChild("Stack 0x2000", "stack2000");
	testChild("Stack 0x10000000", "stackbig");

	checkpointNext("Start priority:");
	testChild("Priority 0x01", "prio01");
	testChild("Priority 0x07", "prio07");
	testChild("Priority 0x08", "prio08");
	testChild("Priority 0x77", "prio77");
	testChild("Priority 0x78", "prio78");
	testChild("Priority 0x80", "prio80");

	checkpointNext("Start attr:");
	testChild("Attr VFPU", "attrvfpu");
	testChild("Attr user", "attruser");
	testChild("Attr kernel", "attrkernel");
	testChild("Attr 0x00000001", "attr1");

	checkpointNext("Options over the export:");
	testStartStop("Stack 0x100, option stack 0x2000", "stack100", makeOption(&opt, 0x2000, 0), NULL);
	testStartStop("Stack 0x100, option priority 0x30", "stack100", makeOption(&opt, 0, 0x30), NULL);
	testStartStop("Priority 0x80, option priority 0x30", "prio80", makeOption(&opt, 0, 0x30), NULL);

	checkpointNext("Stop parameters:");
	testChild("Stop stack 0x100, priority 0x20", "stopstack100");
	testChild("Stop stack 0x2000, priority 0x31, VFPU", "stopstack2000");
	testChild("Stop priority 0x80", "stopprio80");
	testChild("Start and stop stack 0x100, priority 0x20", "bothsmall");
	{
		SceKernelSMOption stopOpt;
		testStartStop("Stop stack 0x100, stop option stack 0x2000", "stopstack100", NULL, makeOption(&stopOpt, 0x2000, 0));
	}

	checkpointNext("Count:");
	testChild("Count 0, stack 0x2000, priority 0x30, VFPU", "count0ok");
	testChild("Count 0, stack 0x100, priority 0x30, VFPU", "count0");
	testChild("Count 1, stack 0x2000, priority 0x30, VFPU", "count1");
	testChild("Count 2, stack 0x2000, priority 0x30, VFPU", "count2");
	testChild("Count 4, stack 0x2000, priority 0x30, VFPU", "count4");
	testChild("Count 1, stack 0x100, priority 0x30", "count1small");

	checkpointNext("Negative values:");
	testChild("Stack 0x80000000", "stack80000000");
	testChild("Stack 0xFFFFFF01", "stackffffff01");
	testChild("Stack 0xFFFFFFFF", "stackmax");
	testChild("Priority 0xFFFFFFFF, stack 0x2000", "priomax");
	testChild("Attr 0xFFFFFFFF, stack 0x2000", "attrmax");

	return 0;
}
