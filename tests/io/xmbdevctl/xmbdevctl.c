// Devctls the XMB sends that PPSSPP reported as unimplemented:
// - ef0: 0x02425818, the free space query, on the PSP Go's internal storage. Run on a PSP that
//   isn't a Go.
// - fatms0: 0x0241D813, a memory stick driver call that sysconf_plugin and update_plugin make
//   through vshbridge.
// - flashfat0: / flashfat1: 0x00005802, which lfatfs.prx handles as a flush (registry.prx sends it
//   after writing).
// usbpspcm: 0x03415001 / 0x03415002 aren't here: the device only appears once
// sceUsbStart("USBPSPCommunicationDriver") succeeds, and with PSPLink on the bus it returns 80243006.
#include <common.h>

#include <pspiofilemgr.h>

static int devctl(const char *dev, unsigned int cmd, void *arg, int len) {
	return sceIoDevctl(dev, cmd, arg, len, NULL, 0);
}

int main(int argc, char *argv[]) {
	unsigned int sizes[5] = { 0, 0, 0, 0, 0 };
	void *sizesPtr = sizes;

	printf("Free space (0x02425818)\n");
	printf("ef0: %08x\n", devctl("ef0:", 0x02425818, &sizesPtr, 4));
	printf("ms0: %08x\n", devctl("ms0:", 0x02425818, &sizesPtr, 4));

	printf("\nfatms0: 0x0241D813\n");
	const char *empty = "";
	printf("User mode: %08x\n", devctl("fatms0:", 0x0241D813, &empty, 4));

	printf("\nFlush (0x00005802)\n");
	printf("flashfat0: %08x\n", devctl("flashfat0:", 0x00005802, NULL, 0));
	printf("flashfat1: %08x\n", devctl("flashfat1:", 0x00005802, NULL, 0));
	printf("flashfat1, with an argument: %08x\n", devctl("flashfat1:", 0x00005802, sizes, 4));
	return 0;
}
