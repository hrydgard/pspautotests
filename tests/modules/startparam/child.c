// A user module whose module_start and module_stop record the thread they run on. Each build
// declares different module_start_thread_parameter / module_stop_thread_parameter exports:
// START_PARAM and STOP_PARAM are the four words (count, priority, stack size, attr).

#include <pspkernel.h>
#include <pspthreadman.h>

#include "shared.h"

PSP_MODULE_INFO("startparamchild", 0, 1, 1);

#ifdef START_PARAM
unsigned int module_start_thread_parameter[4] = { START_PARAM };
#endif
#ifdef STOP_PARAM
unsigned int module_stop_thread_parameter[4] = { STOP_PARAM };
#endif

static void record(ThreadRecord *rec) {
	SceKernelThreadInfo info;
	info.size = sizeof(info);
	if (sceKernelReferThreadStatus(sceKernelGetThreadId(), &info) < 0) {
		rec->called = -1;
		return;
	}
	rec->called = 1;
	rec->stackSize = info.stackSize;
	rec->attr = info.attr;
	rec->priority = info.currentPriority;
	rec->stack = (unsigned int)info.stack;
}

int module_start(SceSize args, void *argp) {
	if (args == sizeof(Results *)) {
		record(&(*(Results **)argp)->start);
	}
	return 0;
}

int module_stop(SceSize args, void *argp) {
	if (args == sizeof(Results *)) {
		record(&(*(Results **)argp)->stop);
	}
	return 0;
}
