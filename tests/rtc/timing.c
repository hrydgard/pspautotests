// How long the clock reads take, in nanoseconds per call, at 222 and 333 MHz. Games that wait by
// polling sceRtcGetCurrentTick in a loop (Asphalt: Urban GT 2 calls it 350,000 times a second) loop
// as many times as this lets them. A measurement, not a regression test: the numbers vary a little
// from run to run.

#include <common.h>
#include <psprtc.h>
#include <psppower.h>
#include <pspthreadman.h>

#define CALLS 20000

static u64 Now(void) {
	return sceKernelGetSystemTimeWide();
}

static void Measure(const char *name, int which) {
	u64 tick;
	ScePspDateTime t;
	int i;
	u64 start = Now();
	for (i = 0; i < CALLS; i++) {
		switch (which) {
		case 0: break;
		case 1: sceRtcGetCurrentTick(&tick); break;
		case 2: sceKernelGetSystemTimeWide(); break;
		case 3: sceKernelGetSystemTimeLow(); break;
		case 4: sceRtcGetCurrentClockLocalTime(&t); break;
		}
	}
	u64 end = Now();
	checkpoint("%-32s %5d ns per call", name, (int)((end - start) * 1000 / CALLS));
}

static void MeasureAll(int cpu, int bus) {
	scePowerSetClockFrequency(cpu, cpu, bus);
	checkpoint("CPU %d MHz, bus %d MHz", scePowerGetCpuClockFrequencyInt(), scePowerGetBusClockFrequencyInt());
	Measure("empty loop", 0);
	Measure("sceRtcGetCurrentTick", 1);
	Measure("sceKernelGetSystemTimeWide", 2);
	Measure("sceKernelGetSystemTimeLow", 3);
	Measure("sceRtcGetCurrentClockLocalTime", 4);
}

int main(int argc, char *argv[]) {
	MeasureAll(222, 111);
	MeasureAll(333, 166);
	scePowerSetClockFrequency(222, 222, 111);
	return 0;
}
