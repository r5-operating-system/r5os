/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 * R5OS AirPlay receiver: classic RAOP (AirPlay 1) audio plus AirPlay 2
 * advertisement/info. Pair-Setup/PTP of full AirPlay 2 is not implemented.
 *
 * RTSP/RAOP flow follows Shairport (James Laird / Mike Brady, MIT).
 */

#include "AirPlayCrypto.h"
#include "AirPlayMessages.h"
#include "AirPlayPlayer.h"
#include "AirPlayRequest.h"
#include "AirPlaySender.h"

#include "AirPlayLog.h"

#include <Application.h>
#include <Autolock.h>
#include <Message.h>
#include <Locker.h>
#include <Looper.h>
#include <NetworkInterface.h>
#include <NetworkRoster.h>
#include <OS.h>
#include <R5Admin.h>
#include <String.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <arpa/inet.h>
#include <net/if.h>
#include <net/if_dl.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>


static const uint16 kAirPlayPort = 7000;
// How long a sender may take to read an answer, in seconds.
static const time_t kSendTimeout = 10;
// How often to try for the port, once a second, after the desktop came on the
// screen. The person who was there before may still have it.
static const int kListenTries = 30;
// Login tells the programs of a session whether its desktop is on the screen
// (LoginApp::_NotifySessionVisible()).
static const uint32 kMsgSessionVisible = 'r5sv';


struct Session {
	AirPlayPlayer	player;
	uint8_t			aesKey[16];
	uint8_t			aesIv[16];
	int32			fmtp[12];
	bool			haveKey;
	int				rtpSock;
	int				ctlSock;
	uint16			rtpPort;
	uint16			ctlPort;
	thread_id		rtpThread;
	volatile bool	running;
	// The thread of the connection that this session belongs to, or -1
	thread_id		owner;
	int64			lastSound;
};


static Session gSession;
static BLocker gSessionLock("airplay-session");
static AirPlaySender gSender;
// The address of the speaker that gets the sound. The sender thread writes it.
static BLocker gSendHostLock("airplay-send-host");
static BString gSendHost;
static AirPlayClients gClients;
// Whether this person's desktop is on the screen
static int32 gVisible = 1;
// Wakes listen_thread()
static int gWakePipe[2] = { -1, -1 };


static int
sdp_attr(const char* body, const char* key, char* out, size_t cap)
{
	char needle[64];
	const char* p;

	snprintf(needle, sizeof(needle), "a=%s:", key);
	p = strstr(body, needle);
	if (p == NULL)
		return -1;
	p += strlen(needle);
	size_t n = 0;
	while (p[n] != '\0' && p[n] != '\r' && p[n] != '\n' && n + 1 < cap)
		n++;
	memcpy(out, p, n);
	out[n] = '\0';
	return 0;
}


static bool
first_mac(uint8_t mac[6])
{
	BNetworkRoster& roster = BNetworkRoster::Default();
	BNetworkInterface interface;
	uint32 cookie = 0;

	memset(mac, 0, 6);
	while (roster.GetNextInterface(&cookie, interface) == B_OK) {
		if ((interface.Flags() & IFF_LOOPBACK) != 0)
			continue;
		BNetworkAddress hw;
		if (interface.GetHardwareAddress(hw) != B_OK)
			continue;
		const sockaddr_dl* dl = reinterpret_cast<const sockaddr_dl*>(
			&hw.SockAddr());
		if (dl->sdl_family != AF_LINK || dl->sdl_alen != 6)
			continue;
		memcpy(mac, LLADDR(dl), 6);
		return true;
	}
	mac[0] = 0x02;
	mac[5] = 0x05;
	return false;
}


static int
bind_udp()
{
	int sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
	struct sockaddr_in addr;
	if (sock < 0)
		return -1;
	memset(&addr, 0, sizeof(addr));
	addr.sin_len = sizeof(addr);
	addr.sin_family = AF_INET;
	addr.sin_addr.s_addr = htonl(INADDR_ANY);
	if (bind(sock, (struct sockaddr*)&addr, sizeof(addr)) < 0) {
		close(sock);
		return -1;
	}
	return sock;
}


static uint16
udp_port(int sock)
{
	struct sockaddr_in addr;
	socklen_t len = sizeof(addr);
	if (getsockname(sock, (struct sockaddr*)&addr, &len) != 0)
		return 0;
	return ntohs(addr.sin_port);
}


static int32
rtp_thread(void* data)
{
	Session* session = (Session*)data;
	uint8_t buf[2048];

	while (session->running) {
		struct pollfd pfd;
		pfd.fd = session->rtpSock;
		pfd.events = POLLIN;
		if (poll(&pfd, 1, 250) <= 0)
			continue;
		ssize_t n = recv(session->rtpSock, buf, sizeof(buf), 0);
		if (n > 12) {
			atomic_set64(&session->lastSound, airplay_now());
			session->player.PushRtpPayload(buf, (int)n);
		}
	}
	return 0;
}


static void
write_all(int sock, const char* data)
{
	size_t n = strlen(data);
	send(sock, data, n, 0);
}


static void
rtsp_reply(int sock, int code, const char* cseq, const char* extra,
	const char* body)
{
	char buf[2048];
	const char* text = code == 200 ? "OK" : (code == 404 ? "Not Found"
		: (code == 403 ? "Forbidden" : (code == 400 ? "Bad Request"
		: "Error")));
	int bodyLen = body != NULL ? (int)strlen(body) : 0;

	snprintf(buf, sizeof(buf),
		"RTSP/1.0 %d %s\r\nCSeq: %s\r\nServer: R5OS/AirPlay\r\n"
		"Session: 1\r\n%sContent-Length: %d\r\n\r\n%s",
		code, text, cseq != NULL && cseq[0] ? cseq : "1",
		extra != NULL ? extra : "", bodyLen, body != NULL ? body : "");
	write_all(sock, buf);
}


static void
http_reply(int sock, int code, const char* ctype, const char* body)
{
	char hdr[256];
	int bodyLen = body != NULL ? (int)strlen(body) : 0;
	const char* text = code == 200 ? "OK" : "Forbidden";
	snprintf(hdr, sizeof(hdr),
		"HTTP/1.1 %d %s\r\nContent-Type: %s\r\nContent-Length: %d\r\n"
		"Server: R5OS/AirPlay\r\nConnection: close\r\n\r\n",
		code, text, ctype, bodyLen);
	write_all(sock, hdr);
	if (body != NULL)
		write_all(sock, body);
}


static void
handle_info(int sock)
{
	uint8_t mac[6];
	char body[1024];
	char deviceid[24];
	char name[128];

	first_mac(mac);
	snprintf(deviceid, sizeof(deviceid), "%02X:%02X:%02X:%02X:%02X:%02X",
		mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
	if (gethostname(name, sizeof(name)) != 0)
		strlcpy(name, "R5OS", sizeof(name));

	snprintf(body, sizeof(body),
		"<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
		"<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" "
		"\"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
		"<plist version=\"1.0\"><dict>\n"
		"<key>deviceid</key><string>%s</string>\n"
		"<key>features</key><integer>%d</integer>\n"
		"<key>model</key><string>R5OS1,1</string>\n"
		"<key>name</key><string>%s</string>\n"
		"<key>pw</key><false/>\n"
		"<key>srcvers</key><string>220.68</string>\n"
		"<key>vv</key><integer>2</integer>\n"
		"<key>statusFlags</key><integer>4</integer>\n"
		"<key>protocolVersion</key><string>1.1</string>\n"
		"</dict></plist>\n",
		deviceid, 0x4A7FFFF7, name);
	http_reply(sock, 200, "text/x-apple-plist+xml", body);
}


static void
apple_challenge(int sock, const char* challenge, char* extra, size_t cap)
{
	uint8_t chal[16];
	uint8_t signedBuf[256];
	// The challenge (16 bytes), the local address (4 or 16) and the MAC (6).
	uint8_t payload[16 + 16 + 6];
	uint8_t mac[6];
	char b64[400];
	struct sockaddr_storage local;
	socklen_t localLen = sizeof(local);
	int nchal;
	int nsign;
	int poff = 0;

	// An AirPlay 1 challenge is 16 bytes (Shairport refuses more). A longer
	// one decoded to 64 bytes, and the address and MAC were written past
	// payload (N1 of the network audit, Dec 2026). r5_b64_decode() returns
	// -1 when the input does not fit chal.
	nchal = r5_b64_decode(challenge, chal, (int)sizeof(chal));
	if (nchal <= 0 || nchal > (int)sizeof(chal))
		return;
	memcpy(payload, chal, (size_t)nchal);
	poff = nchal;
	if (getsockname(sock, (struct sockaddr*)&local, &localLen) == 0) {
		if (local.ss_family == AF_INET) {
			struct sockaddr_in* sin = (struct sockaddr_in*)&local;
			memcpy(payload + poff, &sin->sin_addr, 4);
			poff += 4;
		} else if (local.ss_family == AF_INET6) {
			struct sockaddr_in6* sin6 = (struct sockaddr_in6*)&local;
			memcpy(payload + poff, &sin6->sin6_addr, 16);
			poff += 16;
		}
	}
	first_mac(mac);
	memcpy(payload + poff, mac, 6);
	poff += 6;
	// Signed: all of it, at least 32 bytes (as Shairport); over IPv6 that
	// is 38, which a fixed 32 cut short.
	while (poff < 32)
		payload[poff++] = 0;
	nsign = r5_rsa_pkcs1_sign(payload, poff, signedBuf,
		(int)sizeof(signedBuf));
	if (nsign <= 0)
		return;
	if (r5_b64_encode(signedBuf, nsign, b64, (int)sizeof(b64)) < 0)
		return;
	snprintf(extra, cap, "Apple-Response: %s\r\n", b64);
}


// gSessionLock held. Ends the RTP thread before its socket or the player
// changes: a second RECORD, a SETUP or a TEARDOWN from any connection used
// to free the decoder while the old thread still decoded into it (N3 of
// the network audit, Dec 2026). The thread polls every 250 ms and never
// takes gSessionLock, so the wait is short and cannot deadlock.
static void
stop_rtp_locked()
{
	gSession.running = false;
	if (gSession.rtpThread >= 0) {
		wait_for_thread(gSession.rtpThread, NULL);
		gSession.rtpThread = -1;
	}
}


// gSessionLock held.
static void
end_session_locked()
{
	stop_rtp_locked();
	gSession.player.Stop();
	if (gSession.rtpSock >= 0) {
		close(gSession.rtpSock);
		gSession.rtpSock = -1;
	}
	if (gSession.ctlSock >= 0) {
		close(gSession.ctlSock);
		gSession.ctlSock = -1;
	}
	gSession.owner = -1;
}


static int64_t
last_sound(void* /*cookie*/)
{
	gSessionLock.Lock();
	const int64_t last = gSession.running
		&& gSession.owner == find_thread(NULL)
		? atomic_get64(&gSession.lastSound) : 0;
	gSessionLock.Unlock();
	return last;
}


static void
handle_announce(int sock, const char* cseq, const char* body, char* extra)
{
	char keyB64[512];
	char ivB64[64];
	char fmtpLine[128];
	uint8_t rsaBuf[256];
	int nkey;
	int i;

	gSessionLock.Lock();
	gSession.haveKey = false;
	memset(gSession.fmtp, 0, sizeof(gSession.fmtp));
	gSession.fmtp[1] = 352;
	gSession.fmtp[3] = 16;
	gSession.fmtp[11] = 44100;

	if (sdp_attr(body, "rsaaeskey", keyB64, sizeof(keyB64)) == 0) {
		nkey = r5_b64_decode(keyB64, rsaBuf, (int)sizeof(rsaBuf));
		if (nkey > 0) {
			uint8_t plain[256];
			int np = r5_rsa_oaep_decrypt(rsaBuf, nkey, plain, (int)sizeof(plain));
			if (np >= 16) {
				memcpy(gSession.aesKey, plain, 16);
				gSession.haveKey = true;
			}
		}
	}
	if (sdp_attr(body, "aesiv", ivB64, sizeof(ivB64)) == 0) {
		r5_b64_decode(ivB64, gSession.aesIv, 16);
	}
	if (sdp_attr(body, "fmtp", fmtpLine, sizeof(fmtpLine)) == 0) {
		char* p = fmtpLine;
		for (i = 0; i < 12; i++) {
			gSession.fmtp[i] = (int32)strtol(p, &p, 10);
			while (*p == ' ')
				p++;
			if (*p == '\0')
				break;
		}
	}
	gSessionLock.Unlock();
	rtsp_reply(sock, 200, cseq, extra, NULL);
}


static void
handle_setup(int sock, const char* cseq, char* extra)
{
	char more[256];
	uint16 rtpPort;
	uint16 ctlPort;

	gSessionLock.Lock();
	end_session_locked();
	gSession.owner = find_thread(NULL);
	gSession.rtpSock = bind_udp();
	gSession.ctlSock = bind_udp();
	gSession.rtpPort = udp_port(gSession.rtpSock);
	gSession.ctlPort = udp_port(gSession.ctlSock);
	rtpPort = gSession.rtpPort;
	ctlPort = gSession.ctlPort;
	gSessionLock.Unlock();

	snprintf(more, sizeof(more),
		"%sTransport: RTP/AVP/UDP;unicast;mode=record;server_port=%u;"
		"control_port=%u;timing_port=%u\r\n",
		extra != NULL ? extra : "",
		rtpPort, ctlPort, ctlPort);
	rtsp_reply(sock, 200, cseq, more, NULL);
}


static void
handle_record(int sock, const char* cseq, char* extra)
{
	char more[128];

	gSessionLock.Lock();
	// Not when the desktop just left the screen: SetClosed() ends this
	// connection, but the request may have been read before that.
	if (gClients.IsClosed()) {
		gSessionLock.Unlock();
		rtsp_reply(sock, 403, cseq, extra, NULL);
		return;
	}
	stop_rtp_locked();
	gSession.owner = find_thread(NULL);
	atomic_set64(&gSession.lastSound, airplay_now());
	status_t status = gSession.player.Configure(gSession.fmtp,
		gSession.aesKey, gSession.aesIv, gSession.haveKey);
	if (status != B_OK || gSession.rtpSock < 0) {
		gSessionLock.Unlock();
		rtsp_reply(sock, 400, cseq, extra, NULL);
		return;
	}
	gSession.player.Start();
	gSession.running = true;
	gSession.rtpThread = spawn_thread(rtp_thread, "airplay-rtp",
		B_NORMAL_PRIORITY, &gSession);
	if (gSession.rtpThread >= 0)
		resume_thread(gSession.rtpThread);
	else
		gSession.running = false;
	gSessionLock.Unlock();

	snprintf(more, sizeof(more), "%sAudio-Latency: 11025\r\n",
		extra != NULL ? extra : "");
	rtsp_reply(sock, 200, cseq, more, NULL);
}


static void
handle_teardown(int sock, const char* cseq, char* extra)
{
	gSessionLock.Lock();
	end_session_locked();
	gSessionLock.Unlock();
	rtsp_reply(sock, 200, cseq, extra, NULL);
}


static void
handle_set_parameter(int sock, const char* cseq, const char* body, char* extra)
{
	if (body != NULL && strncmp(body, "volume:", 7) == 0) {
		float db = (float)atof(body + 7);
		// Under the lock: RECORD and TEARDOWN delete the sound player.
		gSessionLock.Lock();
		gSession.player.SetVolumeDb(db);
		gSessionLock.Unlock();
	}
	rtsp_reply(sock, 200, cseq, extra, NULL);
}


static int32
client_thread(void* data)
{
	int sock = (int)(addr_t)data;
	char req[8192];
	char* body = NULL;
	char cseq[32];
	char challenge[128];
	char extra[512];

	for (;;) {
		bool http = false;
		bool done = false;

		if (airplay_read_request(sock, req, sizeof(req), &body, last_sound,
				NULL) < 0) {
			break;
		}

		airplay_header_value(req, "CSeq", cseq, sizeof(cseq));
		extra[0] = '\0';
		if (airplay_header_value(req, "Apple-Challenge", challenge,
				sizeof(challenge)) == 0)
			apple_challenge(sock, challenge, extra, sizeof(extra));

		if (strncmp(req, "GET /info", 9) == 0
			|| strncmp(req, "POST /info", 10) == 0) {
			handle_info(sock);
			http = true;
		} else if (strncmp(req, "POST /pair-setup", 16) == 0
			|| strncmp(req, "POST /pair-verify", 17) == 0) {
			http_reply(sock, 403, "text/plain",
				"AirPlay 2 pairing is not implemented; use AirPlay 1 / RAOP.\n");
			http = true;
		} else if (strncmp(req, "OPTIONS", 7) == 0) {
			char more[256];
			snprintf(more, sizeof(more),
				"%sPublic: ANNOUNCE, SETUP, RECORD, PAUSE, FLUSH, TEARDOWN, "
				"SET_PARAMETER, GET_PARAMETER, OPTIONS\r\n", extra);
			rtsp_reply(sock, 200, cseq, more, NULL);
		} else if (strncmp(req, "ANNOUNCE", 8) == 0) {
			handle_announce(sock, cseq, body != NULL ? body : "", extra);
		} else if (strncmp(req, "SETUP", 5) == 0) {
			handle_setup(sock, cseq, extra);
		} else if (strncmp(req, "RECORD", 6) == 0) {
			handle_record(sock, cseq, extra);
		} else if (strncmp(req, "TEARDOWN", 8) == 0) {
			handle_teardown(sock, cseq, extra);
			done = true;
		} else if (strncmp(req, "FLUSH", 5) == 0
			|| strncmp(req, "PAUSE", 5) == 0) {
			rtsp_reply(sock, 200, cseq, extra, NULL);
		} else if (strncmp(req, "SET_PARAMETER", 13) == 0) {
			handle_set_parameter(sock, cseq, body, extra);
		} else if (strncmp(req, "GET_PARAMETER", 13) == 0) {
			rtsp_reply(sock, 200, cseq, extra, "volume: 0.000000\r\n");
		} else {
			rtsp_reply(sock, 404, cseq, extra, NULL);
		}

		if (http || done)
			break;
	}

	// The sound ends with its connection, also without a TEARDOWN.
	gSessionLock.Lock();
	if (gSession.owner == find_thread(NULL))
		end_session_locked();
	gSessionLock.Unlock();

	gClients.RemoveAndClose(sock);
	return 0;
}


static int
listen_tcp(int family, uint16 port)
{
	int sock = socket(family, SOCK_STREAM, 0);
	int reuse = 1;
	int only = 1;

	if (sock < 0)
		return -1;
	setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));
	if (family == AF_INET6)
		setsockopt(sock, IPPROTO_IPV6, IPV6_V6ONLY, &only, sizeof(only));

	if (family == AF_INET) {
		struct sockaddr_in addr;
		memset(&addr, 0, sizeof(addr));
		addr.sin_len = sizeof(addr);
		addr.sin_family = AF_INET;
		addr.sin_port = htons(port);
		if (bind(sock, (struct sockaddr*)&addr, sizeof(addr)) < 0
			|| listen(sock, 8) < 0) {
			close(sock);
			return -1;
		}
	} else {
		struct sockaddr_in6 addr;
		memset(&addr, 0, sizeof(addr));
		addr.sin6_len = sizeof(addr);
		addr.sin6_family = AF_INET6;
		addr.sin6_port = htons(port);
		if (bind(sock, (struct sockaddr*)&addr, sizeof(addr)) < 0
			|| listen(sock, 8) < 0) {
			close(sock);
			return -1;
		}
	}
	return sock;
}


static void
accept_client(int listener)
{
	int client = accept(listener, NULL, NULL);
	if (client < 0)
		return;

	struct timeval timeout;
	timeout.tv_sec = kSendTimeout;
	timeout.tv_usec = 0;
	setsockopt(client, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));

	if (!gClients.Add(client)) {
		close(client);
		return;
	}
	thread_id thread = spawn_thread(client_thread, "airplay-client",
		B_NORMAL_PRIORITY, (void*)(addr_t)client);
	if (thread < 0 || resume_thread(thread) != B_OK)
		gClients.RemoveAndClose(client);
}


/*!	Receives only while this person's desktop is on the screen. Everybody who
	is signed in has a server of their own, and there is one port: the one on
	the screen has it.
*/
static int32
listen_thread(void*)
{
	int listeners[2] = { -1, -1 };
	const int families[2] = { AF_INET, AF_INET6 };
	port_id listens = -1;
	int tries = 0;

	for (;;) {
		const bool visible = atomic_get(&gVisible) != 0;
		if (visible) {
			gClients.SetClosed(false);
			for (int i = 0; i < 2; i++) {
				if (listeners[i] >= 0 || tries >= kListenTries)
					continue;
				listeners[i] = listen_tcp(families[i], kAirPlayPort);
				if (listeners[i] >= 0) {
					fprintf(stderr, "airplay_server: listening on TCP %u, "
						"IPv%d\n", kAirPlayPort, i == 0 ? 4 : 6);
				}
			}
			tries++;
		} else {
			for (int i = 0; i < 2; i++) {
				if (listeners[i] >= 0)
					close(listeners[i]);
				listeners[i] = -1;
			}
			// Ends every connection, and with it the sound.
			gClients.SetClosed(true);
		}

		const bool canConnect = listeners[0] >= 0 || listeners[1] >= 0;
		if (canConnect && listens < 0)
			listens = create_port(1, kAirPlayListenPort);
		else if (!canConnect && listens >= 0) {
			delete_port(listens);
			listens = -1;
		}

		struct pollfd descriptors[3];
		int count = 0;
		descriptors[count].fd = gWakePipe[0];
		descriptors[count++].events = POLLIN;
		for (int i = 0; i < 2; i++) {
			if (listeners[i] < 0)
				continue;
			descriptors[count].fd = listeners[i];
			descriptors[count++].events = POLLIN;
		}
		const bool again = visible && tries < kListenTries
			&& (listeners[0] < 0 || listeners[1] < 0);
		const int ready = poll(descriptors, count, again ? 1000 : -1);
		if (ready < 0 && errno != EINTR)
			snooze(1000000);
		if (ready <= 0)
			continue;

		if ((descriptors[0].revents & POLLIN) != 0) {
			char wake[16];
			read(gWakePipe[0], wake, sizeof(wake));
			tries = 0;
			continue;
		}
		for (int i = 1; i < count; i++) {
			if ((descriptors[i].revents & POLLIN) != 0)
				accept_client(descriptors[i].fd);
		}
	}
}


/*!	Sends the sound of this computer to a speaker. Not in the application's own
	thread: that one has to answer Login at once, and a speaker that is gone can
	take a minute.
*/
class SendLooper : public BLooper {
public:
	SendLooper()
		:
		BLooper("airplay-send")
	{
	}

	virtual void MessageReceived(BMessage* message)
	{
		switch (message->what) {
			case kMsgAirPlayPlayTo:
			{
				// What is sent is the sound of the whole computer: that of
				// the person on the screen.
				if (atomic_get(&gVisible) == 0)
					break;
				const char* host = NULL;
				int32 port = 0;
				int32 ipv4 = 0;
				message->FindString("host", &host);
				message->FindInt32("port", &port);
				message->FindInt32("ipv4", &ipv4);
				if (host != NULL && port > 0) {
					const status_t status = gSender.Start(host, (uint16)port,
						(uint32)ipv4);
					BAutolock _(gSendHostLock);
					gSendHost = status == B_OK ? host : "";
				}
				break;
			}
			case kMsgAirPlayStopSend:
			{
				gSender.Stop();
				BAutolock _(gSendHostLock);
				gSendHost = "";
				break;
			}
			default:
				BLooper::MessageReceived(message);
				break;
		}
	}
};


class AirPlayApp : public BApplication {
public:
	AirPlayApp()
		:
		BApplication(kAirPlaySignature),
		fSender(new SendLooper()),
		fAdminPort(-1)
	{
		fSender->Run();
	}

	virtual ~AirPlayApp()
	{
		if (fAdminPort >= 0)
			r5_admin_port_stop(fAdminPort);
	}

	virtual void ReadyToRun()
	{
		r5_airplay_log("server", "ReadyToRun");
		if (r5_admin_port_start("r5 airplay admin", _AdminRequest, NULL,
				&fAdminPort) != B_OK) {
			fAdminPort = -1;
		}
		thread_id listen = spawn_thread(listen_thread, "airplay-listen",
			B_NORMAL_PRIORITY, NULL);
		if (listen >= 0)
			resume_thread(listen);
	}

	virtual void MessageReceived(BMessage* message)
	{
		switch (message->what) {
			case R5_ADMIN_PORT_REQUEST:
				r5_admin_port_reply(message, fAdminPort);
				break;
			case kMsgAirPlayPlayTo:
			case kMsgAirPlayStopSend:
				fSender->PostMessage(message);
				break;
			case kMsgAirPlayGetStatus:
			{
				BMessage reply(B_REPLY);
				BAutolock _(gSendHostLock);
				if (gSender.IsSending() && !gSendHost.IsEmpty())
					reply.AddString("host", gSendHost);
				message->SendReply(&reply, (BHandler*)NULL, 0);
				break;
			}
			default:
				BApplication::MessageReceived(message);
				break;
		}
	}

private:
	static void _AdminRequest(BMessage* request, const r5_admin_sender& sender,
		BMessage* reply, void* /*cookie*/)
	{
		if (sender.uid != 0) {
			reply->AddInt32("error", B_PERMISSION_DENIED);
			return;
		}
		if (request->what != kMsgSessionVisible) {
			reply->AddInt32("error", B_BAD_VALUE);
			return;
		}

		const bool visible = request->GetBool("visible", true);
		atomic_set(&gVisible, visible ? 1 : 0);
		write(gWakePipe[1], "", 1);
		if (!visible)
			be_app->PostMessage(kMsgAirPlayStopSend);
		reply->AddInt32("error", B_OK);
	}

private:
			SendLooper*			fSender;
			port_id				fAdminPort;
};


int
main()
{
	// A sender that is gone must not end the server.
	signal(SIGPIPE, SIG_IGN);

	gSession.rtpSock = -1;
	gSession.ctlSock = -1;
	gSession.rtpThread = -1;
	gSession.running = false;
	gSession.owner = -1;

	if (pipe(gWakePipe) != 0) {
		fprintf(stderr, "airplay_server: no pipe: %s\n", strerror(errno));
		return 1;
	}
	fcntl(gWakePipe[0], F_SETFL, O_NONBLOCK);
	fcntl(gWakePipe[1], F_SETFL, O_NONBLOCK);

	AirPlayApp app;
	app.Run();
	return 0;
}
