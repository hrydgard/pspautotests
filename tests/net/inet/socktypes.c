// Which socket types sceNetInetSocket takes, and what the type 10 socket is that UNO (a minis game)
// talks to its own CPU players over, through loopback: what SO_TYPE says, whether it connects to TCP,
// and where a recv stops.

#include "inet.h"

static u8 buf[256];

static void tryType(int type, int protocol) {
	char title[64];
	snprintf(title, sizeof(title), "  Type %d, protocol %d", type, protocol);
	int s = sceNetInetSocket(INET_AF_INET, type, protocol);
	if (s < 0) {
		printf("%s: %d, errno %d\n", title, s, sceNetInetGetErrno());
		return;
	}
	int value = -1;
	int len = sizeof(value);
	int result = sceNetInetGetsockopt(s, INET_SOL_SOCKET, INET_SO_TYPE, &value, &len);
	printf("%s: a socket, SO_TYPE %d (%d)\n", title, value, result);
	sceNetInetClose(s);
}

static int recvPrint(const char *title, int s, int len) {
	memset(buf, 0, sizeof(buf));
	int ready = inetWait(s, 0, 1000);
	int result = sceNetInetRecv(s, buf, len, INET_MSG_DONTWAIT);
	if (result < 0) {
		printf("%s: %d, ready %d, errno %d\n", title, result, ready, sceNetInetGetErrno());
	} else {
		printf("%s: %d, first byte %02x\n", title, result, buf[0]);
	}
	return result;
}

// A listener of listenType on port, and a client of clientType connecting to it over loopback.
static void testPair(const char *title, int listenType, int clientType, u16 port) {
	printf("\n%s:\n", title);
	int listener = sceNetInetSocket(INET_AF_INET, listenType, 0);
	int client = sceNetInetSocket(INET_AF_INET, clientType, 0);
	if (listener < 0 || client < 0) {
		printf("  socket: %d, %d\n", listener, client);
		return;
	}
	InetAddr addr = inetMakeAddr(LOOPBACK, port);
	inetPrint("  bind", sceNetInetBind(listener, &addr, sizeof(addr)));
	inetPrint("  listen", sceNetInetListen(listener, 4));
	// Non-blocking, so a connect that never completes doesn't hang the test.
	int nbio = 1;
	sceNetInetSetsockopt(client, INET_SOL_SOCKET, INET_SO_NBIO, &nbio, sizeof(nbio));
	sceNetInetSetsockopt(listener, INET_SOL_SOCKET, INET_SO_NBIO, &nbio, sizeof(nbio));
	inetPrint("  connect", sceNetInetConnect(client, &addr, sizeof(addr)));
	int writable = inetWait(client, 1, 1000);
	int err = -1;
	int errLen = sizeof(err);
	sceNetInetGetsockopt(client, INET_SOL_SOCKET, INET_SO_ERROR, &err, &errLen);
	printf("  writable within 1s: %d, SO_ERROR %d\n", writable, err);
	int server = sceNetInetAccept(listener, NULL, NULL);
	if (server < 0) {
		inetPrint("  accept", server);
	} else {
		int value = -1;
		int len = sizeof(value);
		sceNetInetGetsockopt(server, INET_SOL_SOCKET, INET_SO_TYPE, &value, &len);
		printf("  accept: a socket, SO_TYPE %d\n", value);
		nbio = 0;
		sceNetInetSetsockopt(client, INET_SOL_SOCKET, INET_SO_NBIO, &nbio, sizeof(nbio));

		for (int i = 0; i < 200; ++i) {
			buf[i] = (u8)(i + 1);
		}
		inetPrint("  send 10", sceNetInetSend(client, buf, 10, 0));
		inetPrint("  send 10 more", sceNetInetSend(client, buf + 10, 10, 0));
		sceKernelDelayThread(100000);
		recvPrint("  server recv 256", server, 256);
		recvPrint("  server recv 256 again", server, 256);
		recvPrint("  server recv with nothing there", server, 256);
		for (int i = 0; i < 200; ++i) {
			buf[i] = (u8)(i + 1);
		}
		inetPrint("  send 100", sceNetInetSend(client, buf, 100, 0));
		sceKernelDelayThread(100000);
		recvPrint("  server recv 30", server, 30);
		recvPrint("  server recv 256", server, 256);
		inetPrint("  server send 6", sceNetInetSend(server, buf, 6, 0));
		recvPrint("  client recv 256", client, 256);
		sceNetInetClose(server);
		recvPrint("  client recv after the server closed", client, 256);
	}
	sceNetInetClose(client);
	sceNetInetClose(listener);
}

int main(int argc, char *argv[]) {
	if (!inetStartup()) {
		return 1;
	}

	printf("socket:\n");
	for (int type = 0; type <= 12; ++type) {
		// Type 6 makes a socket too (SO_TYPE 6), but what it does isn't tested yet.
		if (type != 6) {
			tryType(type, 0);
		}
	}
	tryType(10, INET_IPPROTO_TCP);
	tryType(10, INET_IPPROTO_UDP);

	testPair("Type 10 listener, type 10 client", 10, 10, 24600);
	testPair("TCP listener, type 10 client", INET_SOCK_STREAM, 10, 24601);
	testPair("Type 10 listener, TCP client", 10, INET_SOCK_STREAM, 24602);

	inetShutdown();
	return 0;
}
