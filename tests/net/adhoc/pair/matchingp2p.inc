// Ending a P2P matching session between two consoles: either side cancelling its partner, and what
// each side sees afterwards; whether they can pair up again; whether the cancelled side still gets a
// BYE when the other stops soon after; a console timing out a partner that is still there (its
// keepalives come too slowly); and whether a peer known only from its hellos times out when it goes
// quiet. "Host" is the side that accepts the request. Built as matchingp2p_host and matchingp2p_client.
//
// Some of this depends on which console has which role: with the 6.61 PSP as host and the 6.60 one as
// client, the client got no LEAVE when the host cancelled, and the host never timed out the slow
// client; the other way round, both happened (once). So those print "at most one". The same goes for
// a console that stops without having paired: the 6.60 PSP sent the other a BYE, the 6.61 one didn't,
// so that isn't tested here.

#include "pairmatching.h"

#define MATCHING_PORT 0x3800

static int countFromPeerSince(int event, int from) {
	int count = 0;
	for (int i = from; i < mNumEvents; ++i) {
		if (mEvents[i].event == event && mEvents[i].fromPeer) {
			count++;
		}
	}
	return count;
}

static const char *atMostOne(int count) {
	return count <= 1 ? "at most one" : "two or more";
}

// The events since `from`, without hellos and LEAVEs, at most ten of them.
static void printOtherEvents(int from) {
	printf("  Events, without hellos and LEAVEs:");
	int shown = 0;
	for (int i = from; i < mNumEvents; ++i) {
		if (mEvents[i].event == 1 || mEvents[i].event == 3) {
			continue;
		}
		if (shown == 10) {
			printf(" ...");
			break;
		}
		printf(" %d", mEvents[i].event);
		if (!mEvents[i].fromPeer) {
			printf("(not from peer)");
		}
		shown++;
	}
	printf("\n");
}

static int memberCount(int id) {
	int size = 0;
	sceNetAdhocMatchingGetMembers(id, &size, NULL);
	return size / 12;
}

// Waits up to timeoutMs for a hello from the peer since `from` (the handler folds a run of them into
// one, so `from` should be before the run started).
static int waitHello(int from, int timeoutMs) {
	for (int i = 0; i <= timeoutMs / 10; ++i) {
		if (countFromPeerSince(1, from) > 0) {
			return 1;
		}
		sceKernelDelayThread(10000);
	}
	return 0;
}

// The client asks, the host accepts.
static void establish(int id, int timeoutMs) {
#if HOST
	printf("  Got REQUEST: %s\n", waitMatching(2, 0, timeoutMs) >= 0 ? "yes" : "no");
	printf("  SelectTarget: %08x\n", sceNetAdhocMatchingSelectTarget(id, &peerMac, 0, NULL));
#else
	printf("  Got HELLO: %s\n", waitHello(0, timeoutMs) ? "yes" : "no");
	printf("  SelectTarget: %08x\n", sceNetAdhocMatchingSelectTarget(id, &peerMac, 0, NULL));
#endif
	printf("  Got ESTABLISHED: %s\n", waitMatching(7, 0, 5000) >= 0 ? "yes" : "no");
}

static void cancelRound(int r, int hostCancels) {
	printf("\n%s cancels its partner:\n", hostCancels ? "Host" : "Client");
	mNumEvents = 0;
	// Keepalive 200 ms, 5 tries: a partner that's still listed would time out after 1 s.
	int id = sceNetAdhocMatchingCreate(3, 2, MATCHING_PORT + r, 2048, 200000, 200000, 5, 200000, &matchingHandler);
	printf("  Create: %s\n", id > 0 ? "ok" : "failed");
	pairSync(10 * r + 1);
	printf("  Start: %08x\n", sceNetAdhocMatchingStart(id, 0x30, 0x2000, 0x30, 0x2000, 0, NULL));
	establish(id, 5000);
	pairSync(10 * r + 2);

	int mark = mNumEvents;
	if (hostCancels == HOST) {
		printf("  CancelTarget: %08x\n", sceNetAdhocMatchingCancelTarget(id, &peerMac));
	}
	// Three times the timeout.
	sceKernelDelayThread(3000000);
	printOtherEvents(mark);
	printf("  LEAVEs: %s\n", atMostOne(countFromPeerSince(3, mark)));
	printf("  HELLOs from the peer since: %s\n", countFromPeerSince(1, mark) > 0 ? "some" : "none");
	printf("  Members: %d\n", memberCount(id));
	pairSync(10 * r + 3);

	// Whether the request or the hellos get there first varies, so only the outcome is printed.
	int again = mNumEvents;
#if HOST
	waitMatching(2, again, 5000);
	sceNetAdhocMatchingSelectTarget(id, &peerMac, 0, NULL);
#else
	waitHello(mark, 5000);
	sceNetAdhocMatchingSelectTarget(id, &peerMac, 0, NULL);
#endif
	printf("  Paired up again: %s\n", waitMatching(7, again, 10000) >= 0 ? "yes" : "no");
	pairSync(10 * r + 4);
	printf("  Members: %d\n", memberCount(id));
	// Don't let one side's Stop (and its BYE) reach the other before it has looked.
	pairSync(10 * r + 5);
	sceNetAdhocMatchingStop(id);
	sceNetAdhocMatchingDelete(id);
	sceKernelDelayThread(500000);
}

// The host cancels, and stops a little later. Hellos every 5 s, so that the host isn't heard from in
// between unless it says something.
static void stopAfterCancel(int r) {
	printf("\nHost cancels, then stops:\n");
	mNumEvents = 0;
	int id = sceNetAdhocMatchingCreate(3, 2, MATCHING_PORT + r, 2048, 5000000, 200000, 5, 200000, &matchingHandler);
	printf("  Create: %s\n", id > 0 ? "ok" : "failed");
	pairSync(10 * r + 1);
	printf("  Start: %08x\n", sceNetAdhocMatchingStart(id, 0x30, 0x2000, 0x30, 0x2000, 0, NULL));
	establish(id, 12000);
	pairSync(10 * r + 2);
	int mark = mNumEvents;
#if HOST
	printf("  CancelTarget: %08x\n", sceNetAdhocMatchingCancelTarget(id, &peerMac));
	// Stopping 300 ms after the cancel, the BYE didn't always arrive.
	sceKernelDelayThread(2000000);
	pairSync(10 * r + 3);
	printf("  Stop: %08x\n", sceNetAdhocMatchingStop(id));
	pairSync(10 * r + 4);
	printOtherEvents(mark);
#else
	pairSync(10 * r + 3);
	printf("  Got BYE: %s\n", waitMatching(10, mark, 3000) >= 0 ? "yes" : "no");
	pairSync(10 * r + 4);
	printOtherEvents(mark);
	printf("  Members: %d\n", memberCount(id));
	sceNetAdhocMatchingStop(id);
#endif
	pairSync(10 * r + 5);
	sceNetAdhocMatchingDelete(id);
	sceKernelDelayThread(500000);
}

// The host gives up on a partner after 3 x 200 ms of silence, and the client only sends a keepalive
// every 3 s; the client would wait 5 x 3 s for the host, which sends one every 200 ms.
static void slowPartner(int r) {
	printf("\nHost times out a partner that's still there:\n");
	mNumEvents = 0;
#if HOST
	int id = sceNetAdhocMatchingCreate(3, 2, MATCHING_PORT + r, 2048, 200000, 200000, 3, 200000, &matchingHandler);
#else
	int id = sceNetAdhocMatchingCreate(3, 2, MATCHING_PORT + r, 2048, 200000, 3000000, 5, 200000, &matchingHandler);
#endif
	printf("  Create: %s\n", id > 0 ? "ok" : "failed");
	pairSync(10 * r + 1);
	printf("  Start: %08x\n", sceNetAdhocMatchingStart(id, 0x30, 0x2000, 0x30, 0x2000, 0, NULL));
	establish(id, 5000);
	sceKernelDelayThread(6000000);
	pairSync(10 * r + 2);
	int timeouts = countFromPeerSince(8, 0);
	int leaves = countFromPeerSince(3, 0);
	printf("  TIMEOUTs: %s\n", atMostOne(timeouts));
	printf("  LEAVEs: %s\n", atMostOne(leaves));
	int members = memberCount(id);
	printf("  Members: %s\n", members == (timeouts + leaves > 0 ? 1 : 2) ? "1 after a TIMEOUT or LEAVE, else 2" : "something else");
	pairSync(10 * r + 3);
	sceNetAdhocMatchingStop(id);
	sceNetAdhocMatchingDelete(id);
	sceKernelDelayThread(500000);
}

// The client sends hellos and keepalives only every 20 s, so the host hears its first hello and then
// nothing; the host would time out a partner after 3 x 200 ms.
static void quietPeer(int r) {
	printf("\nA peer known only from its hellos goes quiet:\n");
	mNumEvents = 0;
#if HOST
	int id = sceNetAdhocMatchingCreate(3, 2, MATCHING_PORT + r, 2048, 200000, 200000, 3, 200000, &matchingHandler);
#else
	int id = sceNetAdhocMatchingCreate(3, 2, MATCHING_PORT + r, 2048, 20000000, 20000000, 5, 200000, &matchingHandler);
#endif
	printf("  Create: %s\n", id > 0 ? "ok" : "failed");
	// The host first, so that it's there for the client's first hello.
#if HOST
	printf("  Start: %08x\n", sceNetAdhocMatchingStart(id, 0x30, 0x2000, 0x30, 0x2000, 0, NULL));
#endif
	pairSync(10 * r + 1);
#if !HOST
	printf("  Start: %08x\n", sceNetAdhocMatchingStart(id, 0x30, 0x2000, 0x30, 0x2000, 0, NULL));
#else
	printf("  Got HELLO: %s\n", waitHello(0, 3000) ? "yes" : "no");
	sceKernelDelayThread(3000000);
	printf("  TIMEOUTs: %d\n", countFromPeerSince(8, 0));
	printOtherEvents(0);
#endif
	pairSync(10 * r + 2);
	sceNetAdhocMatchingStop(id);
	sceNetAdhocMatchingDelete(id);
	sceKernelDelayThread(500000);
}

int main(int argc, char *argv[]) {
	if (!pairStartup()) {
		pairShutdown();
		return 1;
	}
	sceNetAdhocMatchingInit(0x20000);
	cancelRound(1, 1);
	cancelRound(2, 0);
	stopAfterCancel(3);
	slowPartner(4);
	quietPeer(5);
	sceNetAdhocMatchingTerm();
	pairShutdown();
	return 0;
}
