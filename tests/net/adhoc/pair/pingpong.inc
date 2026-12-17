// Round trip times for PDP and PTP messages of a few sizes. One side sends, the other sends the
// message straight back, both polling with a non-blocking receive every 100 us, so the times are the
// network's (and the stacks'), not the game's. Lockstep games (Fate/Unlimited Codes, Bleach 7) step
// once per message, so how long this takes on a PSP decides how fast they run.
// Not a regression test: it prints times. Built as pingpong_host and pingpong_client.

#include "pair.h"
#include "../timing.h"

#define PDP_PORT 0x5700
#define PTP_PORT 0x5701
#define ROUNDS 100
#define MAX_SIZE 1024

static u8 buf[MAX_SIZE];
static const int sizes[] = { 32, 512, 1024 };

static int pdpRecv(int sock, int size) {
	AdhocMac mac;
	u16 port;
	int len = size;
	return sceNetAdhocPdpRecv(sock, &mac, &port, buf, &len, 0, 1) == 0 && len > 0;
}

// PTP is a stream: a receive can return part of a message, so collect a whole one.
static int ptpHave = 0;

static int ptpRecv(int sock, int size) {
	int len = size - ptpHave;
	if (sceNetAdhocPtpRecv(sock, buf + ptpHave, &len, 0, 1) != 0 || len <= 0) {
		return 0;
	}
	ptpHave += len;
	if (ptpHave < size) {
		return 0;
	}
	ptpHave = 0;
	return 1;
}

static int ptpSendBlocked = 0;

// Until the whole message is out (a non-blocking send can take part of it, or none).
static void ptpSend(int sock, int size) {
	int sent = 0;
	u64 start = timeNow();
	while (sent < size && timeNow() - start < 200000) {
		int len = size - sent;
		int result = sceNetAdhocPtpSend(sock, buf + sent, &len, 0, 1);
		if (result == 0 && len > 0) {
			sent += len;
		} else {
			ptpSendBlocked++;
			sceKernelDelayThread(100);
		}
	}
}

// The host measures; the client echoes. A PDP message that doesn't come back in 200 ms counts as lost
// and the host sends another.
static void pingPong(int pdp, int sock, int size) {
	Samples s = { 0 };
	int lost = 0;
	for (int round = 0; round < ROUNDS; ++round) {
#if HOST
		// Numbered, so that the late answer to a lost PDP message isn't taken for this one's.
		int seq = size * 1000 + round;
		memcpy(buf, &seq, sizeof(seq));
		u64 sentAt = timeNow();
		if (pdp) {
			sceNetAdhocPdpSend(sock, &peerMac, PDP_PORT, buf, size, 0, 1);
		} else {
			ptpSend(sock, size);
		}
		int answered = 0;
		while (timeNow() - sentAt <= 200000) {
			if (pdp ? pdpRecv(sock, size) : ptpRecv(sock, size)) {
				int got;
				memcpy(&got, buf, sizeof(got));
				if (got == seq) {
					answered = 1;
					break;
				}
				continue;
			}
			sceKernelDelayThread(100);
		}
		if (!answered) {
			lost++;
		} else {
			sampleAdd(&s, timeNow() - sentAt);
		}
#else
		u64 waitStart = timeNow();
		while (!(pdp ? pdpRecv(sock, size) : ptpRecv(sock, size))) {
			if (timeNow() - waitStart > 1000000) {
				break;
			}
			sceKernelDelayThread(100);
		}
		if (pdp) {
			sceNetAdhocPdpSend(sock, &peerMac, PDP_PORT, buf, size, 0, 1);
		} else {
			ptpSend(sock, size);
		}
#endif
	}
#if HOST
	char title[64];
	snprintf(title, sizeof(title), "%s, %d bytes, round trip", pdp ? "PDP" : "PTP", size);
	samplePrint(title, &s);
	if (lost) {
		printf("  (%d lost)\n", lost);
	}
#endif
	if (ptpSendBlocked) {
		printf("  (a send didn't go out at once %d times)\n", ptpSendBlocked);
		ptpSendBlocked = 0;
	}
	// Let anything late arrive and throw it away.
	sceKernelDelayThread(300000);
	while (pdp ? pdpRecv(sock, MAX_SIZE) : ptpRecv(sock, MAX_SIZE)) {
	}
	ptpHave = 0;
}

int main(int argc, char *argv[]) {
	if (!pairStartup()) {
		pairShutdown();
		return 1;
	}
	memset(buf, 0x55, sizeof(buf));

	int pdp = sceNetAdhocPdpCreate(&localMac, PDP_PORT, 0x2000, 0);
	printf("PdpCreate: %s\n", pdp > 0 ? "ok" : "failed");
	int step = 1;
	for (int i = 0; i < (int)(sizeof(sizes) / sizeof(sizes[0])); ++i) {
		pairSync(step++);
		pingPong(1, pdp, sizes[i]);
	}
	sceNetAdhocPdpDelete(pdp, 0);

#if HOST
	int listener = sceNetAdhocPtpListen(&localMac, PTP_PORT, 8192, 200000, 25, 1, 0);
	pairSync(step++);
	int ptp = sceNetAdhocPtpAccept(listener, NULL, NULL, 5000000, 0);
#else
	pairSync(step++);
	int ptp = sceNetAdhocPtpOpen(&localMac, 0, &peerMac, PTP_PORT, 8192, 200000, 25, 0);
	sceNetAdhocPtpConnect(ptp, 5000000, 0);
#endif
	printf("PTP: %s\n", ptp > 0 ? "connected" : "failed");
	for (int i = 0; i < (int)(sizeof(sizes) / sizeof(sizes[0])); ++i) {
		pairSync(step++);
		pingPong(0, ptp, sizes[i]);
	}
	pairSync(step++);
	sceNetAdhocPtpClose(ptp, 0);
#if HOST
	sceNetAdhocPtpClose(listener, 0);
#endif
	pairShutdown();
	return 0;
}
