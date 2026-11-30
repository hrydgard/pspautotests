// What sceNetAdhocPtpSend writes back to *len when it doesn't send everything: a non-blocking send
// into a full buffer, a send bigger than the buffer, a blocking send that times out, and sends and
// receives after the peer has closed. Games add *len to their position whatever the result (Phantasy
// Star Portable 2 Infinity does on WOULD_BLOCK and TIMEOUT), so the receiver checks that the stream
// the sender counted is the stream that arrived. 8K buffers on both sides; the host receives.
// Built as ptpsendlen_host and ptpsendlen_client.

#include "pair.h"

#define PTP_PORT 0x5A00
#define PDP_PORT 0x1A00
#define BUFSIZE 0x2000

static u8 buf[24576];
static int pdp = -1;

// Byte i of every stream the client sends.
static inline u8 pattern(u32 i) {
	return (u8)(i * 7 + (i >> 9));
}

#if !HOST
static const char *sizeName(int bytes, int asked) {
	if (bytes == asked)
		return "all of it";
	if (bytes == 0)
		return "0";
	if (bytes < 0)
		return "negative";
	if (bytes > asked)
		return "more than asked";
	if (bytes == BUFSIZE)
		return "exactly the buffer size";
	if (bytes < 1024)
		return "under 1K";
	if (bytes < 4096)
		return "1K-4K";
	if (bytes < BUFSIZE)
		return "4K-8K";
	if (bytes < 16384)
		return "8K-16K";
	return "16K or more";
}
#endif

#if HOST
// Reads until nothing comes for 1 s or the connection ends, checking the pattern. Returns the result
// that ended it.
static int drain(int id, u32 *pos, int *bad) {
	while (1) {
		int len = sizeof(buf);
		int result = sceNetAdhocPtpRecv(id, buf, &len, 1000000, 0);
		if (result < 0) {
			return result;
		}
		for (int k = 0; k < len; ++k) {
			if (buf[k] != pattern(*pos + k)) {
				(*bad)++;
			}
		}
		*pos += len;
	}
}

// The client says how much it counted as sent, over PDP.
static u32 senderTotal() {
	u32 total = 0xFFFFFFFF;
	AdhocMac mac;
	u16 port;
	int len = sizeof(total);
	if (sceNetAdhocPdpRecv(pdp, &mac, &port, &total, &len, 3000000, 0) != 0 || len != 4) {
		return 0xFFFFFFFF;
	}
	// The client sends it several times.
	u32 more;
	len = sizeof(more);
	while (sceNetAdhocPdpRecv(pdp, &mac, &port, &more, &len, 200000, 0) == 0) {
		len = sizeof(more);
	}
	return total;
}

static void checkStream(int id, const char *title) {
	u32 pos = 0;
	int bad = 0;
	int result = drain(id, &pos, &bad);
	u32 total = senderTotal();
	printf("  %s: ended with %08x, pattern %s, %s\n", title, result, bad == 0 ? "intact" : "broken",
		total == 0xFFFFFFFF ? "sender's count didn't arrive" : (total == pos ? "matches what the sender counted" : (pos < total ? "less than the sender counted" : "more than the sender counted")));
}
#else
static u32 sent = 0;

// Sends `want` bytes of the stream from where it is, adding *len to the position like a game does.
static int sendStream(int id, int want, int timeout, int flag, int *len) {
	for (int k = 0; k < want; ++k) {
		buf[k] = pattern(sent + k);
	}
	*len = want;
	int result = sceNetAdhocPtpSend(id, buf, len, timeout, flag);
	if (*len > 0 && *len <= want) {
		sent += *len;
	}
	return result;
}

static void tellTotal() {
	for (int i = 0; i < 5; ++i) {
		sceNetAdhocPdpSend(pdp, &peerMac, PDP_PORT, &sent, sizeof(sent), 0, 1);
		sceKernelDelayThread(20000);
	}
}

static void printSend(const char *title, int result, int len, int asked) {
	printf("  %s: %08x, len %s\n", title, result, sizeName(len, asked));
}
#endif

#if HOST
static int listenAndAccept(int port, int step) {
	int listener = sceNetAdhocPtpListen(&localMac, port, BUFSIZE, 200000, 5, 1, 0);
	pairSync(step);
	int id = sceNetAdhocPtpAccept(listener, NULL, NULL, 5000000, 0);
	printf("  Accept: %s\n", id > 0 ? "ok" : "failed");
	sceNetAdhocPtpClose(listener, 0);
	return id;
}
#else
static int openAndConnect(int port, int step) {
	pairSync(step);
	int id = sceNetAdhocPtpOpen(&localMac, port, &peerMac, port, BUFSIZE, 200000, 5, 0);
	printf("  Connect: %08x\n", sceNetAdhocPtpConnect(id, 5000000, 0));
	sent = 0;
	return id;
}
#endif

// Fills the connection with 1000-byte non-blocking sends while the host doesn't read, then tries
// more on the full buffer.
static void testFull() {
	printf("\nNon-blocking sends into a full buffer:\n");
#if HOST
	int id = listenAndAccept(PTP_PORT, 1);
	pairSync(2);
	// The client fills it now.
	pairSync(3);
	checkStream(id, "Stream");
	pairSync(4);
	sceNetAdhocPtpClose(id, 0);
#else
	int id = openAndConnect(PTP_PORT, 1);
	pairSync(2);
	int zero = 0, partial = 0, unchanged = 0, other = 0, blocks = 0;
	int result = 0, len = 0;
	for (int i = 0; i < 100 && blocks < 10; ++i) {
		result = sendStream(id, 1000, 0, 1, &len);
		if (result == 0) {
			continue;
		}
		if (result != (int)0x80410709) {
			break;
		}
		blocks++;
		if (len == 0)
			zero++;
		else if (len == 1000)
			unchanged++;
		else if (len > 0 && len < 1000)
			partial++;
		else
			other++;
		sceKernelDelayThread(50000);
	}
	printf("  Stopped with %08x after sending %s\n", result, sizeName(sent, 1 << 30));
	printf("  WOULD_BLOCK len: 0 %s, part %s, unchanged %s, other %s\n", zero ? "seen" : "never",
		partial ? "seen" : "never", unchanged ? "seen" : "never", other ? "seen" : "never");
	result = sendStream(id, 4000, 0, 1, &len);
	printSend("Non-blocking 4000", result, len, 4000);
	result = sendStream(id, 4000, 200000, 0, &len);
	printSend("Blocking 4000, 200 ms", result, len, 4000);
	pairSync(3);
	tellTotal();
	pairSync(4);
	sceNetAdhocPtpClose(id, 0);
#endif
}

// One send bigger than the whole buffer, on a fresh connection, without and with blocking.
static void testBig() {
	printf("\nSends bigger than the buffer:\n");
#if HOST
	int id = listenAndAccept(PTP_PORT + 1, 10);
	pairSync(11);
	// The client sends 20000 without blocking, then the rest with a 300 ms timeout.
	pairSync(12);
	// Then 20000 blocking while this reads.
	checkStream(id, "Stream");
	pairSync(13);
	sceNetAdhocPtpClose(id, 0);
#else
	int id = openAndConnect(PTP_PORT + 1, 10);
	pairSync(11);
	int len;
	int result = sendStream(id, 20000, 0, 1, &len);
	printSend("Non-blocking 20000", result, len, 20000);
	int rest = 20000 - (len > 0 && len <= 20000 ? len : 0);
	if (rest > 0) {
		result = sendStream(id, rest, 300000, 0, &len);
		printSend("Blocking, the rest, 300 ms", result, len, rest);
	}
	pairSync(12);
	result = sendStream(id, 20000, 5000000, 0, &len);
	printSend("Blocking 20000 while the host reads, 5 s", result, len, 20000);
	sceKernelDelayThread(300000);
	tellTotal();
	pairSync(13);
	sceNetAdhocPtpClose(id, 0);
#endif
}

// The host closes with data of its own unread by the client and the client's data unread by it.
static void testClosed() {
	printf("\nAfter the peer closes:\n");
#if HOST
	int id = listenAndAccept(PTP_PORT + 2, 20);
	int len = 3000;
	memset(buf, 0x77, len);
	printf("  Send 3000: %08x\n", sceNetAdhocPtpSend(id, buf, &len, 1000000, 0));
	sceNetAdhocPtpFlush(id, 1000000, 0);
	pairSync(21);
	printf("  Close: %08x\n", sceNetAdhocPtpClose(id, 0));
	pairSync(22);
	pairSync(23);
#else
	int id = openAndConnect(PTP_PORT + 2, 20);
	pairSync(21);
	pairSync(22);
	sceKernelDelayThread(500000);
	int len = 1000;
	int result = sceNetAdhocPtpRecv(id, buf, &len, 1000000, 0);
	printf("  Recv 1000: %08x, len %s\n", result, sizeName(len, 1000));
	len = sizeof(buf);
	result = sceNetAdhocPtpRecv(id, buf, &len, 1000000, 0);
	printf("  Recv the rest: %08x, len %s\n", result, len == 2000 ? "2000" : sizeName(len, sizeof(buf)));
	len = 1000;
	result = sceNetAdhocPtpRecv(id, buf, &len, 0, 1);
	printf("  Recv, nothing left, non-blocking: %08x, len %s\n", result, sizeName(len, 1000));
	len = 1000;
	result = sceNetAdhocPtpRecv(id, buf, &len, 200000, 0);
	printf("  Recv, nothing left, 200 ms: %08x, len %s\n", result, sizeName(len, 1000));
	result = sendStream(id, 1000, 0, 1, &len);
	printSend("Non-blocking send 1000", result, len, 1000);
	result = sendStream(id, 1000, 200000, 0, &len);
	printSend("Blocking send 1000, 200 ms", result, len, 1000);
	pairSync(23);
	sceNetAdhocPtpClose(id, 0);
#endif
}

// Both sides open with a buffer size of 0, which PtpOpen and PtpListen accept.
static void testZero() {
	printf("\nBuffer size 0:\n");
#if HOST
	int listener = sceNetAdhocPtpListen(&localMac, PTP_PORT + 3, 0, 200000, 5, 1, 0);
	pairSync(30);
	int id = sceNetAdhocPtpAccept(listener, NULL, NULL, 5000000, 0);
	printf("  Accept: %s\n", id > 0 ? "ok" : "failed");
	sceNetAdhocPtpClose(listener, 0);
	pairSync(31);
	// The client sends now, then waits while this reads.
	pairSync(32);
	checkStream(id, "Stream");
	pairSync(33);
	sceNetAdhocPtpClose(id, 0);
#else
	pairSync(30);
	int id = sceNetAdhocPtpOpen(&localMac, PTP_PORT + 3, &peerMac, PTP_PORT + 3, 0, 200000, 5, 0);
	printf("  Connect: %08x\n", sceNetAdhocPtpConnect(id, 5000000, 0));
	sent = 0;
	pairSync(31);
	int len;
	int result = sendStream(id, 100, 0, 1, &len);
	printSend("Non-blocking 100", result, len, 100);
	result = sendStream(id, 4000, 0, 1, &len);
	printSend("Non-blocking 4000", result, len, 4000);
	result = sendStream(id, 100, 300000, 0, &len);
	printSend("Blocking 100, 300 ms", result, len, 100);
	pairSync(32);
	sceKernelDelayThread(300000);
	tellTotal();
	pairSync(33);
	sceNetAdhocPtpClose(id, 0);
#endif
}

int main(int argc, char *argv[]) {
	if (!pairStartup()) {
		pairShutdown();
		return 1;
	}
	pdp = sceNetAdhocPdpCreate(&localMac, PDP_PORT, 0x1000, 0);
	testFull();
	testBig();
	testClosed();
	testZero();
	sceNetAdhocPdpDelete(pdp, 0);
	pairShutdown();
	return 0;
}
