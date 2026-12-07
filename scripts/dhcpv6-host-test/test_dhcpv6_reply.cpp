/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Host test for DHCPv6Client::_HandleReply() and _BuildSolicit(): crafted
 * Advertise and Reply packets against the real distro/network/DHCPv6Client.cpp,
 * compiled with the stand-ins in stub/. Run scripts/dhcpv6-host-test/run.sh.
 */
#include "DHCPv6Client.cpp"
#include <arpa/inet.h>
#include <set>

std::vector<BMessage> gSent;
std::vector<in6_addr> gAdded;
int gRemoved = 0;
static int gFailed = 0;
static void expect(bool ok, const char* name) { printf("%s %s\n", ok ? "ok  " : "FAIL", name); if (!ok) gFailed++; }

static const uint8 kMac[6] = {0x52, 0x54, 0x00, 0x12, 0x34, 0x56};
struct Packet {
	std::vector<uint8> b;
	Packet(uint8 type, uint32 xid) { b = {type, uint8(xid >> 16), uint8(xid >> 8), uint8(xid)}; }
	Packet& opt(uint16 code, const std::vector<uint8>& data, int lengthDelta = 0) {
		uint16 len = data.size() + lengthDelta;
		b.push_back(code >> 8); b.push_back(code & 0xff); b.push_back(len >> 8); b.push_back(len & 0xff);
		b.insert(b.end(), data.begin(), data.end()); return *this; }
};
static std::vector<uint8> duid(const uint8* mac) { std::vector<uint8> d = {0, 3, 0, 1}; d.insert(d.end(), mac, mac + 6); return d; }
static std::vector<uint8> serverDuid() { return {0, 1, 0, 1, 1, 2, 3, 4, 0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff}; }
static void put32(std::vector<uint8>& v, uint32 x) { for (int s = 24; s >= 0; s -= 8) v.push_back(x >> s); }
static std::vector<uint8> a6(const char* t) { in6_addr a; inet_pton(AF_INET6, t, &a); return std::vector<uint8>(a.s6_addr, a.s6_addr + 16); }
static std::vector<uint8> iaNa(const char* addr, uint32 pref, uint32 valid, uint32 t1 = 100, uint32 t2 = 160) {
	std::vector<uint8> ia = {0x00, 0x12, 0x34, 0x56}; put32(ia, t1); put32(ia, t2);
	std::vector<uint8> ad = a6(addr); put32(ad, pref); put32(ad, valid);
	ia.push_back(0); ia.push_back(5); ia.push_back(0); ia.push_back(24);
	ia.insert(ia.end(), ad.begin(), ad.end()); return ia; }
static std::vector<uint8> cat(std::initializer_list<std::vector<uint8> > l) { std::vector<uint8> r; for (auto& v : l) r.insert(r.end(), v.begin(), v.end()); return r; }

static DHCPv6Client* fresh(uint8 exchange) {
	gSent.clear(); gAdded.clear(); gRemoved = 0;
	DHCPv6Client* c = new DHCPv6Client(BMessenger(), "/dev/net/test/0");
	c->fExchange = exchange;
	return c;
}
static status_t run(DHCPv6Client* c, Packet& p) { return c->_HandleReply(p.b.data(), p.b.size(), 2); }
static int nameservers() { int n = 0; for (auto& m : gSent) for (auto& s : m.strings) if (s.first == "nameserver") n++; return n; }

int main() {
	{ DHCPv6Client* c = fresh(kSolicit);
	  Packet p(kAdvertise, c->fTransaction); p.opt(kOptClientId, duid(kMac)).opt(kOptServerId, serverDuid()).opt(kOptIaNa, iaNa("2001:db8::10", 300, 600));
	  expect(run(c, p) == kGotAdvertise && c->fHaveOffer, "valid Advertise is taken"); }
	{ DHCPv6Client* c = fresh(kRequest);
	  Packet p(kReply, c->fTransaction); p.opt(kOptClientId, duid(kMac)).opt(kOptServerId, serverDuid()).opt(kOptIaNa, iaNa("2001:db8::10", 300, 600)).opt(kOptDnsServers, a6("2001:db8::53"));
	  status_t s = run(c, p);
	  expect(s == B_OK && c->fInstalled && gAdded.size() == 1 && nameservers() == 1, "valid Reply installs address and DNS"); }
	{ DHCPv6Client* c = fresh(kSolicit);
	  Packet p(kAdvertise, c->fTransaction ^ 1); p.opt(kOptClientId, duid(kMac)).opt(kOptServerId, serverDuid()).opt(kOptIaNa, iaNa("2001:db8::10", 300, 600));
	  expect(run(c, p) == kIgnored, "wrong transaction ID ignored"); }
	{ DHCPv6Client* c = fresh(kSolicit);
	  Packet p(kAdvertise, c->fTransaction); p.opt(kOptClientId, duid(kMac)).opt(kOptIaNa, iaNa("2001:db8::10", 300, 600));
	  expect(run(c, p) == kIgnored && !c->fHaveOffer, "Advertise without server ID ignored"); }
	{ DHCPv6Client* c = fresh(kRequest);
	  Packet p(kReply, c->fTransaction); p.opt(kOptServerId, serverDuid()).opt(kOptIaNa, iaNa("2001:db8::10", 300, 600)).opt(kOptDnsServers, a6("2001:db8::53"));
	  expect(run(c, p) == kIgnored && gAdded.empty() && gSent.empty(), "Reply without client ID ignored (no address, no DNS)"); }
	{ DHCPv6Client* c = fresh(kRequest);
	  uint8 other[6] = {0x52, 0x54, 0x00, 0x99, 0x99, 0x99};
	  Packet p(kReply, c->fTransaction); p.opt(kOptClientId, duid(other)).opt(kOptServerId, serverDuid()).opt(kOptIaNa, iaNa("2001:db8::10", 300, 600));
	  expect(run(c, p) == kIgnored && gAdded.empty(), "Reply for another client ID ignored"); }
	{ DHCPv6Client* c = fresh(kRequest);
	  Packet p(kReply, c->fTransaction); p.opt(kOptClientId, duid(kMac)).opt(kOptServerId, serverDuid()).opt(kOptIaNa, iaNa("2001:db8::10", 300, 600));
	  p.b.push_back(0); p.b.push_back(23); p.b.push_back(0); p.b.push_back(32); p.b.push_back(1);
	  expect(run(c, p) == kIgnored && gAdded.empty(), "truncated last option drops the packet"); }
	{ DHCPv6Client* c = fresh(kRequest);
	  Packet p(kReply, c->fTransaction); p.opt(kOptClientId, duid(kMac)).opt(kOptServerId, serverDuid()).opt(kOptIaNa, iaNa("ff02::1", 300, 600));
	  expect(run(c, p) == B_BAD_VALUE && gAdded.empty(), "multicast IA address refused"); }
	{ DHCPv6Client* c = fresh(kRequest);
	  Packet p(kReply, c->fTransaction); p.opt(kOptClientId, duid(kMac)).opt(kOptServerId, serverDuid()).opt(kOptIaNa, iaNa("fe80::10", 300, 600));
	  expect(run(c, p) == B_BAD_VALUE && gAdded.empty(), "link-local IA address refused"); }
	{ DHCPv6Client* c = fresh(kRequest);
	  Packet p(kReply, c->fTransaction); p.opt(kOptClientId, duid(kMac)).opt(kOptServerId, serverDuid()).opt(kOptIaNa, iaNa("2001:db8::10", 900, 600));
	  expect(run(c, p) == B_BAD_VALUE && gAdded.empty(), "preferred > valid refused"); }
	{ DHCPv6Client* c = fresh(kRequest);
	  Packet p(kReply, c->fTransaction); p.opt(kOptClientId, duid(kMac)).opt(kOptServerId, serverDuid()).opt(kOptStatusCode, {0}).opt(kOptIaNa, iaNa("2001:db8::10", 300, 600));
	  expect(run(c, p) == B_ERROR && gAdded.empty(), "1-byte status option counts as failure"); }
	{ DHCPv6Client* c = fresh(kInformationRequest);
	  Packet p(kReply, c->fTransaction); p.opt(kOptClientId, duid(kMac)).opt(kOptServerId, serverDuid())
	   .opt(kOptDnsServers, cat({a6("::"), a6("::1"), a6("ff02::fb"), a6("::ffff:10.0.0.1"), a6("fe80::1"), a6("2001:db8::53")}));
	  status_t s = run(c, p);
	  expect(s == B_OK && nameservers() == 2, "DNS: ::, ::1, multicast, v4-mapped dropped; link-local and global kept"); }
	{ DHCPv6Client* c = fresh(kRebind);
	  Packet p(kReply, c->fTransaction); p.opt(kOptClientId, duid(kMac)).opt(kOptServerId, serverDuid()).opt(kOptIaNa, iaNa("2001:db8::10", 300, 600));
	  expect(run(c, p) == B_OK && c->fInstalled, "Rebind Reply from any server still accepted"); }
	{ DHCPv6Client* c = fresh(kSolicit);
	  uint8 out[256]; ssize_t n = c->_BuildSolicit(out, sizeof(out), kSolicit);
	  std::vector<uint8> want = duid(kMac);
	  bool found = n > 14 && out[4] == 0 && out[5] == 1 && out[7] == 10 && memcmp(out + 8, want.data(), 10) == 0;
	  expect(found, "Solicit carries the DUID the reply check expects"); }

	{ std::set<uint32> ids; bool inRange = true;
	  for (int i = 0; i < 1000; i++) { uint32 t = random_transaction_id(); inRange &= t <= 0xffffff; ids.insert(t); }
	  expect(inRange && ids.size() > 990, "transaction IDs: 24 bits, not sequential"); }

	printf("%d failed\n", gFailed);
	return gFailed != 0;
}
