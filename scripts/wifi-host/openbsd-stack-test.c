/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026 R5 Operating System Contributors
 */

/*!	Runs the OpenBSD Wi-Fi stack (openbsd_wlan, the one under the Intel
	drivers) on a PC with frames made by this program. The stack and the mbuf
	code are the files of the build, compiled with AddressSanitizer and UBSan;
	only the kernel below them is replaced, by openbsd-stack-kernel.c.

	Every frame ends at the end of its buffer, so one byte read too far is
	found. Run it with scripts/test-wifi-openbsd.sh.
*/


#include <sys/param.h>
#include <sys/systm.h>
#include <sys/mbuf.h>
#include <sys/malloc.h>
#include <sys/socket.h>
#include <sys/sockio.h>
#include <sys/endian.h>
#include <sys/task.h>
#include <sys/timeout.h>

#include <net/if.h>
#include <net/if_media.h>
#include <netinet/in.h>
#include <netinet/if_ether.h>

#include <net80211/ieee80211_var.h>
#include <net80211/ieee80211_priv.h>

#undef malloc
#undef free
#undef printf

extern void* host_malloc(size_t size) __asm__("malloc");
extern void* host_calloc(size_t count, size_t size) __asm__("calloc");
extern void host_free(void* data) __asm__("free");
extern int host_printf(const char* format, ...) __asm__("printf");
extern int host_vprintf(const char* format, __builtin_va_list args)
	__asm__("vprintf");
extern int host_atoi(const char* text) __asm__("atoi");
extern int host_strcmp(const char* a, const char* b) __asm__("strcmp");
extern void host_exit(int status) __asm__("exit");
extern void host_abort(void) __asm__("abort");
extern long host_time(long* time) __asm__("time");

status_t init_mbufs(void);
// not in a header of the stack
struct mbuf* ieee80211_input_hwdecrypt(struct ieee80211com* ic,
	struct ieee80211_node* node, struct mbuf* m, struct ieee80211_rxinfo* info);
void run_timers(int chance);
void take_timer(struct callout* timer);
void take_any_timer(void);
bool run_taken_timer(void);
uint32_t random_number(void);


#define CHECK(condition) \
	do { \
		if (!(condition)) { \
			host_printf("FAIL %s:%d: %s\n", __func__, __LINE__, #condition); \
			sFailures++; \
		} else \
			sChecks++; \
	} while (0)


struct frame {
	uint8_t	data[2048];
	int		length;
};

struct host_node {
	struct ieee80211_node	node;
};

static struct ieee80211com* sIC;
static int sFailures;
static int sChecks;
static int sSetKeyError;
static int sAggregateError;
static int sRequests;
static bool sRequestHadHE;
static uint64_t sRandom = 0x9e3779b97f4a7c15ULL;

static const uint8_t kStation[6] = { 0x02, 0x52, 0x35, 0, 0, 1 };
static const uint8_t kAccessPoint[6] = { 0x02, 0x52, 0x35, 0, 0, 2 };
static const uint8_t kOther[6] = { 0x02, 0x52, 0x35, 0, 0, 3 };
static const uint8_t kBroadcast[6] = { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff };


uint32_t
random_number(void)
{
	sRandom ^= sRandom << 13;
	sRandom ^= sRandom >> 7;
	sRandom ^= sRandom << 17;
	return (uint32_t)(sRandom >> 16);
}


// #pragma mark - frames


static void
add(struct frame* frame, const void* data, int length)
{
	// A frame without a payload.
	if (data == NULL)
		return;
	memcpy(frame->data + frame->length, data, length);
	frame->length += length;
}


static void
add_bytes(struct frame* frame, int count, ...)
{
	__builtin_va_list args;
	__builtin_va_start(args, count);
	while (count-- > 0)
		frame->data[frame->length++] = (uint8_t)__builtin_va_arg(args, int);
	__builtin_va_end(args);
}


static void
start(struct frame* frame, int type, int subtype, int direction,
	const uint8_t* to, const uint8_t* from, const uint8_t* third, int sequence)
{
	frame->length = 0;
	add_bytes(frame, 4, type | subtype, direction, 0, 0);
	add(frame, to, 6);
	add(frame, from, 6);
	add(frame, third, 6);
	add_bytes(frame, 2, (sequence & 0xf) << 4, (sequence >> 4) & 0xff);
}


static void
management(struct frame* frame, int subtype, const uint8_t* to, int sequence)
{
	start(frame, IEEE80211_FC0_TYPE_MGT, subtype, 0, to, kAccessPoint,
		kAccessPoint, sequence);
}


// An HE capabilities element. phy0 has the width bits, ppe the PPE header or
// -1. cut bytes are left off its end.
static void
he_capabilities(struct frame* frame, int phy0, int ppe, int cut)
{
	int at = frame->length;
	add_bytes(frame, 3, 255, 0, 35);
	add_bytes(frame, 6, 0x0d, 0x01, 0x08, 0x9a, 0x40, 0x10);
	add_bytes(frame, 11, phy0, 0x70, 0x4c, 0x89, 0x7f,
		0x01, ppe >= 0 ? 0x80 : 0, 0, 0, 0, 0);
	add_bytes(frame, 4, 0xfa, 0xff, 0xfa, 0xff);
	if ((phy0 & 0x08) != 0)
		add_bytes(frame, 4, 0xf5, 0xff, 0xf5, 0xff);
	if ((phy0 & 0x10) != 0)
		add_bytes(frame, 4, 0xf0, 0xff, 0xf0, 0xff);
	if (ppe >= 0) {
		int streams = (ppe & 7) + 1, units = 0, i;
		for (i = 3; i < 7; i++)
			units += (ppe >> i) & 1;
		add_bytes(frame, 1, ppe);
		for (i = 1; i < (7 + 6 * streams * units + 7) / 8; i++)
			add_bytes(frame, 1, 0x1c);
	}
	frame->length -= cut;
	frame->data[at + 1] = frame->length - at - 2;
}


static void
ht_elements(struct frame* frame, int channel)
{
	add_bytes(frame, 28, 45, 26, 0xef, 0x09, 0x17, 0xff, 0xff, 0, 0, 0, 0, 0,
		0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0);
	add_bytes(frame, 24, 61, 22, channel, 0x05, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
		0, 0, 0, 0, 0, 0, 0, 0, 0);
}


static void
vht_elements(struct frame* frame, int width, int center0, int center1)
{
	add_bytes(frame, 14, 191, 12, 0xb6, 0x79, 0x89, 0x33, 0xfa, 0xff, 0x0c, 0x03,
		0xfa, 0xff, 0x0c, 0x03);
	add_bytes(frame, 7, 192, 5, width, center0, center1, 0, 0);
}


static void
common_elements(struct frame* frame, int channel)
{
	add_bytes(frame, 7, 0, 5, 'r', '5', 'l', 'a', 'b');
	add_bytes(frame, 10, 1, 8, 0x8c, 0x12, 0x98, 0x24, 0xb0, 0x48, 0x60, 0x6c);
	add_bytes(frame, 3, 3, 1, channel);
	add_bytes(frame, 22, 48, 20, 1, 0, 0, 0x0f, 0xac, 4, 1, 0, 0, 0x0f, 0xac, 4,
		1, 0, 0, 0x0f, 0xac, 2, 0, 0);
	add_bytes(frame, 26, 221, 24, 0, 0x50, 0xf2, 2, 1, 1, 0x80, 0, 3, 0xa4, 0, 0,
		0x27, 0xa4, 0, 0, 0x42, 0x43, 0x5e, 0, 0x62, 0x32, 0x2f, 0);
}


static void
beacon_head(struct frame* frame, int subtype)
{
	management(frame, subtype, subtype == IEEE80211_FC0_SUBTYPE_BEACON
		? kBroadcast : kStation, random_number() & 0xfff);
	add_bytes(frame, 12, 1, 2, 3, 4, 5, 6, 7, 8, 100, 0, 0x11, 0);
}


static void
full_beacon(struct frame* frame, int subtype)
{
	beacon_head(frame, subtype);
	common_elements(frame, 36);
	ht_elements(frame, 36);
	vht_elements(frame, 1, 42, 50);
	he_capabilities(frame, 0x0c, 0x79, 0);
	add_bytes(frame, 9, 255, 7, 36, 0, 0, 0, 1, 0xfa, 0xff);
}


static void
association_response(struct frame* frame, bool he)
{
	management(frame, IEEE80211_FC0_SUBTYPE_ASSOC_RESP, kStation, 9);
	add_bytes(frame, 6, 0x11, 0, 0, 0, 0x01, 0xc0);
	add_bytes(frame, 10, 1, 8, 0x8c, 0x12, 0x98, 0x24, 0xb0, 0x48, 0x60, 0x6c);
	ht_elements(frame, 36);
	vht_elements(frame, 1, 42, 50);
	if (he) {
		he_capabilities(frame, 0x0c, -1, 0);
		add_bytes(frame, 9, 255, 7, 36, 0, 0, 0, 1, 0xfa, 0xff);
	}
}


static void
data_frame(struct frame* frame, int tid, int sequence, bool aggregate,
	int etherType, const void* payload, int length)
{
	start(frame, IEEE80211_FC0_TYPE_DATA, IEEE80211_FC0_SUBTYPE_QOS,
		IEEE80211_FC1_DIR_FROMDS, kStation, kAccessPoint, kOther, sequence);
	add_bytes(frame, 2, tid | (aggregate ? 0x80 : 0), 0);
	if (!aggregate) {
		add_bytes(frame, 8, 0xaa, 0xaa, 3, 0, 0, 0, etherType >> 8,
			etherType & 0xff);
	}
	add(frame, payload, length);
}


static void
add_subframe(struct frame* frame, const uint8_t* to, int claimed, int real)
{
	add(frame, to, 6);
	add(frame, kOther, 6);
	add_bytes(frame, 2, claimed >> 8, claimed & 0xff);
	add_bytes(frame, 8, 0xaa, 0xaa, 3, 0, 0, 0, 0x08, 0);
	while (real-- > 8)
		add_bytes(frame, 1, 0x55);
	while ((frame->length - 26) % 4 != 0)
		add_bytes(frame, 1, 0);
}


// A group key message (WPA, TKIP) with a correct MIC for an all zero key.
static void
group_key_frame(struct frame* frame, int sequence, uint8_t replay)
{
	struct ieee80211_eapol_key key;
	uint8_t kck[16] = {}, body[sizeof(key) + 32] = {};
	memset(&key, 0, sizeof(key));
	key.version = 1;
	key.type = 3;
	key.desc = 254;
	*(uint16_t*)key.info = htobe16(1 | EAPOL_KEY_KEYMIC | EAPOL_KEY_KEYACK
		| EAPOL_KEY_SECURE | (1 << EAPOL_KEY_WPA_KID_SHIFT));
	*(uint16_t*)key.keylen = htobe16(32);
	*(uint16_t*)key.paylen = htobe16(32);
	*(uint16_t*)key.len = htobe16(sizeof(body) - 4);
	key.replaycnt[7] = replay;
	memcpy(body, &key, sizeof(key));
	ieee80211_eapol_key_mic((struct ieee80211_eapol_key*)body, kck);
	data_frame(frame, 0, sequence, false, 0x888e, body, sizeof(body));
}


// #pragma mark - the station


static int
set_key(struct ieee80211com* ic, struct ieee80211_node* node,
	struct ieee80211_key* key)
{
	return sSetKeyError;
}


static void
delete_key(struct ieee80211com* ic, struct ieee80211_node* node,
	struct ieee80211_key* key)
{
}


static int
rx_aggregate(struct ieee80211com* ic, struct ieee80211_node* node, uint8_t tid)
{
	return sAggregateError;
}


static int
background_scan(struct ieee80211com* ic)
{
	return 0;
}


static int
media_change(struct ifnet* ifp)
{
	return 0;
}


static struct ieee80211_node*
node_alloc(struct ieee80211com* ic)
{
	return host_calloc(1, sizeof(struct host_node));
}


// Whether the last association request had HE capabilities.
static void
look_at_request(struct mbuf* m)
{
	const uint8_t* data = mtod(m, const uint8_t*);
	int type = data[0] & 0xfc, at = 24 + 4;
	if (type != IEEE80211_FC0_SUBTYPE_ASSOC_REQ
		&& type != IEEE80211_FC0_SUBTYPE_REASSOC_REQ)
		return;
	if (type == IEEE80211_FC0_SUBTYPE_REASSOC_REQ)
		at += 6;
	CHECK(m->m_len == m->m_pkthdr.len);
	sRequests++;
	sRequestHadHE = false;
	for (; at + 2 < m->m_len; at += 2 + data[at + 1]) {
		if (data[at] == 255 && data[at + 2] == 35) {
			// as long as its width bits say, and no PPE thresholds
			CHECK(data[at + 1] == 1 + 6 + 11 + 4
				+ ((data[at + 9] & 0x08) != 0 ? 4 : 0));
			// the 2.4 GHz bit is not for this band
			CHECK((data[at + 9] & 0x02) == 0);
			sRequestHadHE = true;
		}
	}
	CHECK(at == m->m_len);
}


static void
drain(void)
{
	struct mbuf_queue* queues[] = { &sIC->ic_mgtq, &sIC->ic_pwrsaveq };
	struct mbuf* m;
	int i;
	for (i = 0; i < 2; i++) {
		while ((m = mq_dequeue(queues[i])) != NULL) {
			struct ieee80211_node* node = m->m_pkthdr.ph_cookie;
			if (i == 0)
				look_at_request(m);
			if (node != NULL)
				ieee80211_release_node(sIC, node);
			m_freem(m);
		}
	}
}


static void
receive(const struct frame* frame, uint32_t flags)
{
	struct ieee80211_rxinfo info = {};
	struct mbuf_list list = MBUF_LIST_INITIALIZER();
	struct ieee80211_node* node;
	struct mbuf* m;

	// a driver drops these itself
	if (frame->length < (int)sizeof(struct ieee80211_frame_min))
		return;

	m = m_gethdr(M_DONTWAIT, MT_DATA);
	m_clget(m, M_DONTWAIT);
	m->m_data = m->m_ext.ext_buf + MCLBYTES - frame->length;
	memcpy(m->m_data, frame->data, frame->length);
	m->m_len = m->m_pkthdr.len = frame->length;

	info.rxi_flags = flags;
	info.rxi_rssi = 50;
	info.rxi_chan = 36;
	node = ieee80211_find_rxnode(sIC, mtod(m, struct ieee80211_frame*));
	ieee80211_inputm(&sIC->ic_if, m, node, &info, &list);
	ieee80211_release_node(sIC, node);
	if_input(&sIC->ic_if, &list);
	drain();
}


static void
make_station(void)
{
	static struct ieee80211com* ic;
	struct ifnet* ifp;
	int i;

	ic = host_calloc(1, sizeof(*ic));
	sIC = ic;
	ifp = &ic->ic_if;
	strlcpy(ifp->if_xname, "test", IFNAMSIZ);
	ifp->if_softc = ic;
	ifp->if_flags = IFF_UP | IFF_DRV_RUNNING;
	ic->ic_phytype = IEEE80211_T_OFDM;
	ic->ic_opmode = IEEE80211_M_STA;
	ic->ic_state = IEEE80211_S_INIT;
	memcpy(ic->ic_myaddr, kStation, 6);
	ic->ic_caps = IEEE80211_C_QOS | IEEE80211_C_RSN | IEEE80211_C_WEP
		| IEEE80211_C_SHSLOT | IEEE80211_C_SHPREAMBLE | IEEE80211_C_MFP
		| IEEE80211_C_PMGT | IEEE80211_C_SCANALL | IEEE80211_C_SCANALLBAND;
	ic->ic_htcaps = IEEE80211_HTCAP_SGI20 | IEEE80211_HTCAP_CBW20_40;
	ic->ic_sup_mcs[0] = ic->ic_sup_mcs[1] = 0xff;
	ic->ic_vhtcaps = 0x338001b6 | (1 << 2);
	ic->ic_vht_rxmcs = ic->ic_vht_txmcs = 0xfffa;
	ic->ic_he_phy_cap[0] = 0x0c;
	ic->ic_he_rxmcs_80 = ic->ic_he_txmcs_80 = 0xfffa;
	ic->ic_he_rxmcs_160 = ic->ic_he_txmcs_160 = 0xfffa;
	ic->ic_sup_rates[IEEE80211_MODE_11A] = ieee80211_std_rateset_11a;
	ic->ic_sup_rates[IEEE80211_MODE_11B] = ieee80211_std_rateset_11b;
	ic->ic_sup_rates[IEEE80211_MODE_11G] = ieee80211_std_rateset_11g;
	for (i = 1; i <= 13; i++) {
		ic->ic_channels[i].ic_freq = ieee80211_ieee2mhz(i, IEEE80211_CHAN_2GHZ);
		ic->ic_channels[i].ic_flags = IEEE80211_CHAN_CCK | IEEE80211_CHAN_OFDM
			| IEEE80211_CHAN_DYN | IEEE80211_CHAN_2GHZ | IEEE80211_CHAN_HT;
		ic->ic_channels[i].ic_xflags = IEEE80211_CHANX_HE;
	}
	for (i = 36; i <= 64; i += 4) {
		ic->ic_channels[i].ic_freq = ieee80211_ieee2mhz(i, IEEE80211_CHAN_5GHZ);
		ic->ic_channels[i].ic_flags = IEEE80211_CHAN_A | IEEE80211_CHAN_HT
			| IEEE80211_CHAN_40MHZ | IEEE80211_CHAN_VHT;
		ic->ic_channels[i].ic_xflags = IEEE80211_CHANX_80MHZ
			| IEEE80211_CHANX_160MHZ | IEEE80211_CHANX_HE;
	}
	ic->ic_ibss_chan = &ic->ic_channels[36];
	ic->ic_max_rssi = 100;
	ieee80211_ifattach(ifp);
	ic->ic_node_alloc = node_alloc;
	ic->ic_set_key = set_key;
	ic->ic_delete_key = delete_key;
	ic->ic_ampdu_rx_start = rx_aggregate;
	ic->ic_bgscan_start = background_scan;
	ieee80211_media_init(ifp, media_change, ieee80211_media_status);
	ic->ic_flags |= IEEE80211_F_HTON | IEEE80211_F_VHTON | IEEE80211_F_HEON
		| IEEE80211_F_QOS;
}


static void
to_state(enum ieee80211_state state, bool secure)
{
	struct ieee80211_node* bss;
	struct ieee80211_node* node;
	struct frame frame;

	sSetKeyError = 0;
	ieee80211_new_state(sIC, IEEE80211_S_INIT, -1);
	drain();
	sIC->ic_flags &= ~IEEE80211_F_RSNON;
	// forget earlier joins that these tests did not finish
	memset(sIC->ic_he_joins, 0, sizeof(sIC->ic_he_joins));
	if (state == IEEE80211_S_INIT)
		return;
	// a driver tunes its card before it scans
	sIC->ic_bss->ni_chan = &sIC->ic_channels[36];
	ieee80211_new_state(sIC, IEEE80211_S_SCAN, -1);
	drain();
	if (state == IEEE80211_S_SCAN)
		return;

	// join the access point as after a real scan
	full_beacon(&frame, IEEE80211_FC0_SUBTYPE_BEACON);
	receive(&frame, 0);
	node = ieee80211_find_node(sIC, kAccessPoint);
	if (node == NULL) {
		host_printf("FAIL: the access point was not found\n");
		sFailures++;
		return;
	}
	ieee80211_node_join_bss(sIC, node);
	drain();
	bss = sIC->ic_bss;
	bss->ni_replaycnt = 0;
	if (sIC->ic_state != IEEE80211_S_AUTH) {
		host_printf("FAIL: the station does not join\n");
		sFailures++;
		return;
	}
	if (state == IEEE80211_S_AUTH)
		return;
	ieee80211_new_state(sIC, IEEE80211_S_ASSOC, -1);
	drain();
	if (state == IEEE80211_S_ASSOC)
		return;
	association_response(&frame, true);
	receive(&frame, 0);
	if (sIC->ic_state != IEEE80211_S_RUN) {
		host_printf("FAIL: the station did not associate\n");
		sFailures++;
	}
	if (secure) {
		sIC->ic_flags |= IEEE80211_F_RSNON;
		bss->ni_rsnprotos = IEEE80211_PROTO_WPA;
		bss->ni_rsnakms = IEEE80211_AKM_PSK;
		bss->ni_rsncipher = bss->ni_rsngroupcipher = IEEE80211_CIPHER_TKIP;
		bss->ni_rsn_supp_state = RSNA_SUPP_PTKDONE;
		bss->ni_port_valid = 1;
		memset(&bss->ni_ptk, 0, sizeof(bss->ni_ptk));
	}
}


static void
agree_block_ack(int tid, int window, int first)
{
	struct frame frame;
	management(&frame, IEEE80211_FC0_SUBTYPE_ACTION, kStation, 7);
	add_bytes(&frame, 9, 3, 0, 5, 0x02 | (tid << 2) | ((window & 3) << 6),
		window >> 2, 0, 0, (first & 0xf) << 4, first >> 4);
	receive(&frame, 0);
}


// #pragma mark - tests


static struct ieee80211_node*
scan_node(void)
{
	return ieee80211_find_node(sIC, kAccessPoint);
}


static void
test_he_elements(void)
{
	static const int kWidths[] = { 0x04, 0x0c, 0x1c };
	struct ieee80211_node* node;
	struct frame frame;
	int i, cut, ppe, before;

	for (i = 0; i < 3; i++) {
		to_state(IEEE80211_S_SCAN, false);
		beacon_head(&frame, IEEE80211_FC0_SUBTYPE_BEACON);
		common_elements(&frame, 36);
		he_capabilities(&frame, kWidths[i], 0x79, 0);
		receive(&frame, 0);
		node = scan_node();
		CHECK(node != NULL && (node->ni_flags & IEEE80211_NODE_HECAP) != 0);
		CHECK(node != NULL && node->ni_he_rxmcs_80 == 0xfffa);
		CHECK(node != NULL
			&& node->ni_he_rxmcs_160 == (i > 0 ? 0xfff5 : 0));
		CHECK(node != NULL
			&& node->ni_he_rxmcs_80p80 == (i > 1 ? 0xfff0 : 0));
		CHECK(node != NULL && node->ni_hecaps_ie_len > 20);

		// an access point that was updated and no longer has it
		beacon_head(&frame, IEEE80211_FC0_SUBTYPE_BEACON);
		common_elements(&frame, 36);
		receive(&frame, 0);
		node = scan_node();
		CHECK(node != NULL && (node->ni_flags & IEEE80211_NODE_HECAP) == 0);
	}

	// one byte less each time: never accepted, never read past the end
	for (i = 0; i < 3; i++) {
		int fixed = 6 + 11 + 4 * (i + 1);
		for (cut = 1; cut <= fixed + 1; cut++) {
			to_state(IEEE80211_S_SCAN, false);
			beacon_head(&frame, IEEE80211_FC0_SUBTYPE_BEACON);
			common_elements(&frame, 36);
			before = frame.length;
			he_capabilities(&frame, kWidths[i], -1, cut);
			receive(&frame, 0);
			node = scan_node();
			CHECK(node != NULL && (node->ni_flags & IEEE80211_NODE_HECAP) == 0);
			// the element says more than the frame has
			frame.data[before + 1] = 200;
			receive(&frame, 0);
		}
	}

	// every PPE header, whole and one byte short
	for (ppe = 0; ppe < 128; ppe++) {
		for (cut = 0; cut < 2; cut++) {
			to_state(IEEE80211_S_SCAN, false);
			beacon_head(&frame, IEEE80211_FC0_SUBTYPE_BEACON);
			common_elements(&frame, 36);
			he_capabilities(&frame, 0x04, ppe, cut);
			receive(&frame, 0);
			node = scan_node();
			CHECK(node != NULL
				&& ((node->ni_flags & IEEE80211_NODE_HECAP) != 0)
					== (cut == 0 && (ppe >> 3) != 0));
		}
	}

	// HE operation, too short and whole
	for (i = 1; i <= 7; i++) {
		beacon_head(&frame, IEEE80211_FC0_SUBTYPE_BEACON);
		common_elements(&frame, 36);
		add_bytes(&frame, 2, 255, i);
		for (cut = 0; cut < i; cut++)
			add_bytes(&frame, 1, cut == 0 ? 36 : 0x11 * cut);
		receive(&frame, 0);
	}
	add_bytes(&frame, 2, 255, 0);
	receive(&frame, 0);
}


static void
test_association(void)
{
	struct frame frame;
	struct ieee80211_node* bss;

	to_state(IEEE80211_S_RUN, false);
	bss = sIC->ic_bss;
	CHECK((bss->ni_flags & IEEE80211_NODE_HE) != 0);
	CHECK((bss->ni_flags & IEEE80211_NODE_VHT) != 0);
	CHECK(sIC->ic_curmode == IEEE80211_MODE_11AX);
	CHECK(bss->ni_associd == 0xc001);

	// a wrong basic service set does not end the association
	start(&frame, IEEE80211_FC0_TYPE_MGT, IEEE80211_FC0_SUBTYPE_DEAUTH, 0,
		kStation, kOther, kOther, 1);
	add_bytes(&frame, 2, 1, 0);
	receive(&frame, 0);
	CHECK(sIC->ic_state == IEEE80211_S_RUN);

	management(&frame, IEEE80211_FC0_SUBTYPE_DEAUTH, kStation, 2);
	add_bytes(&frame, 2, 1, 0);
	receive(&frame, 0);
	CHECK(sIC->ic_state != IEEE80211_S_RUN);

	// without HE elements the network is an 802.11ac network
	to_state(IEEE80211_S_ASSOC, false);
	ieee80211_clear_hecaps(sIC->ic_bss);
	association_response(&frame, false);
	receive(&frame, 0);
	CHECK(sIC->ic_state == IEEE80211_S_RUN);
	CHECK((sIC->ic_bss->ni_flags & IEEE80211_NODE_HE) == 0);
	CHECK(sIC->ic_curmode == IEEE80211_MODE_11AC);
}


// Joins the access point as heard in beacon, up to the association request.
static struct ieee80211_node*
join(const struct frame* beacon)
{
	struct ieee80211_node* node;

	ieee80211_new_state(sIC, IEEE80211_S_INIT, -1);
	drain();
	sIC->ic_bss->ni_chan = &sIC->ic_channels[36];
	ieee80211_new_state(sIC, IEEE80211_S_SCAN, -1);
	drain();
	receive(beacon, 0);
	node = scan_node();
	CHECK(node != NULL);
	if (node == NULL)
		return sIC->ic_bss;
	ieee80211_node_join_bss(sIC, node);
	drain();
	CHECK(sIC->ic_state == IEEE80211_S_AUTH);
	sRequests = 0;
	ieee80211_new_state(sIC, IEEE80211_S_ASSOC, -1);
	drain();
	CHECK(sRequests == 1);
	return sIC->ic_bss;
}


static void
plain_beacon(struct frame* frame)
{
	beacon_head(frame, IEEE80211_FC0_SUBTYPE_BEACON);
	common_elements(frame, 36);
	ht_elements(frame, 36);
	vht_elements(frame, 1, 42, 50);
}


static void
test_he_answer(void)
{
	static const int kWidths[] = { 0x04, 0x0c, 0x1c };
	struct ieee80211_node* bss;
	struct frame frame, plain, with;
	int i, cut, before;

	plain_beacon(&plain);
	full_beacon(&with, IEEE80211_FC0_SUBTYPE_BEACON);

	// The beacon has HE and the answer has not: no HE.
	to_state(IEEE80211_S_INIT, false);
	bss = join(&with);
	CHECK(sRequestHadHE);
	CHECK(bss->ni_he_basic_mcs == 0xfffa);
	association_response(&frame, false);
	receive(&frame, 0);
	CHECK(sIC->ic_state == IEEE80211_S_RUN);
	CHECK((bss->ni_flags & (IEEE80211_NODE_HE | IEEE80211_NODE_HECAP)) == 0);
	CHECK((bss->ni_flags & IEEE80211_NODE_VHT) != 0);
	CHECK(sIC->ic_curmode == IEEE80211_MODE_11AC);

	// a whole element, and one that is a byte shorter each time
	for (i = 0; i < 3; i++) {
		for (cut = 0; cut <= 6 + 11 + 4 * (i + 1) + 1; cut++) {
			int claim;
			for (claim = 0; claim < 2; claim++) {
				to_state(IEEE80211_S_INIT, false);
				bss = join(&with);
				association_response(&frame, false);
				before = frame.length;
				he_capabilities(&frame, kWidths[i], -1, cut);
				if (claim != 0)
					frame.data[before + 1] = 200;
				receive(&frame, 0);
				CHECK((sIC->ic_state == IEEE80211_S_RUN
					&& (bss->ni_flags & IEEE80211_NODE_HE) != 0)
						== (cut == 0 && claim == 0));
				CHECK((bss->ni_flags & IEEE80211_NODE_HECAP) == 0
					|| cut == 0);
			}
		}
	}

	// An access point without HE gets no HE request, and HE in its answer
	// all the same is not used.
	to_state(IEEE80211_S_INIT, false);
	bss = join(&plain);
	CHECK(!sRequestHadHE);
	association_response(&frame, true);
	receive(&frame, 0);
	CHECK(sIC->ic_state == IEEE80211_S_RUN);
	CHECK((bss->ni_flags & IEEE80211_NODE_HE) == 0);

	// It gets HE: on the next join, and not under a running link.
	receive(&with, 0);
	CHECK((bss->ni_flags & IEEE80211_NODE_HE) == 0);
	bss = join(&with);
	CHECK(sRequestHadHE);
	association_response(&frame, true);
	receive(&frame, 0);
	CHECK((bss->ni_flags & IEEE80211_NODE_HE) != 0);
	CHECK(sIC->ic_curmode == IEEE80211_MODE_11AX);

	// and loses it again
	receive(&plain, 0);
	CHECK((bss->ni_flags & IEEE80211_NODE_HE) != 0);
	bss = join(&plain);
	CHECK(!sRequestHadHE);
	association_response(&frame, false);
	receive(&frame, 0);
	CHECK((bss->ni_flags & IEEE80211_NODE_HE) == 0);
	CHECK(sIC->ic_curmode == IEEE80211_MODE_11AC);
}


static void
test_he_width(void)
{
	static const struct {
		int		phy0;		// of the access point
		int		vhtWidth, center0, center1;
		bool	above;		// the network has a second 20 MHz channel
		int		expected;
	} kCases[] = {
		{ 0x0c, 1, 42, 50, true, 160 },
		{ 0x0c, 1, 42, 0, true, 80 },
		{ 0x0c, 0, 0, 0, true, 40 },
		{ 0x0c, 0, 0, 0, false, 20 },
		{ 0x04, 1, 42, 50, true, 80 },
		{ 0x04, 0, 0, 0, true, 40 },
		{ 0x00, 1, 42, 50, true, 20 },
		// the bit for 40 MHz in the other band
		{ 0x02, 1, 42, 0, true, 20 },
	};
	struct ieee80211_node* bss;
	struct frame frame;
	unsigned i;

	for (i = 0; i < sizeof(kCases) / sizeof(kCases[0]); i++) {
		int at;
		to_state(IEEE80211_S_ASSOC, false);
		bss = sIC->ic_bss;
		management(&frame, IEEE80211_FC0_SUBTYPE_ASSOC_RESP, kStation, 9);
		add_bytes(&frame, 6, 0x11, 0, 0, 0, 0x01, 0xc0);
		add_bytes(&frame, 10, 1, 8, 0x8c, 0x12, 0x98, 0x24, 0xb0, 0x48, 0x60,
			0x6c);
		at = frame.length;
		ht_elements(&frame, 36);
		if (!kCases[i].above)
			frame.data[at + 28 + 3] = 0;
		vht_elements(&frame, kCases[i].vhtWidth, kCases[i].center0,
			kCases[i].center1);
		he_capabilities(&frame, kCases[i].phy0, -1, 0);
		receive(&frame, 0);
		CHECK(sIC->ic_state == IEEE80211_S_RUN);
		CHECK((bss->ni_flags & IEEE80211_NODE_HE) != 0);
		if (ieee80211_node_he_width(bss) != kCases[i].expected)
			host_printf("case %u: %d MHz\n", i, ieee80211_node_he_width(bss));
		CHECK(ieee80211_node_he_width(bss) == kCases[i].expected);
	}

	// 2.4 GHz has a bit of its own
	to_state(IEEE80211_S_RUN, false);
	bss = sIC->ic_bss;
	bss->ni_chan = &sIC->ic_channels[1];
	bss->ni_vht_chan_width = IEEE80211_VHTOP0_CHAN_WIDTH_HT;
	bss->ni_he_phy_cap[0] = 0x0c;
	CHECK(ieee80211_node_he_width(bss) == 20);
	bss->ni_chan = &sIC->ic_channels[36];
}


// The way back to Wi-Fi 5 when a join with HE gives no link.
static void
test_he_fallback(void)
{
	struct ieee80211_node* bss;
	struct frame frame, with;
	int i, round;

	full_beacon(&with, IEEE80211_FC0_SUBTYPE_BEACON);
	to_state(IEEE80211_S_INIT, false);

	// No answer at all: with, with, without, and then again with HE.
	for (round = 0; round < 2; round++) {
		join(&with);
		CHECK(sRequestHadHE);
		join(&with);
		CHECK(sRequestHadHE);
		join(&with);
		CHECK(!sRequestHadHE);
	}

	// Without HE it works, so it stays like that for this access point.
	for (i = 0; i < 3; i++) {
		association_response(&frame, false);
		receive(&frame, 0);
		CHECK(sIC->ic_state == IEEE80211_S_RUN);
		CHECK((sIC->ic_bss->ni_flags & IEEE80211_NODE_HE) == 0);
		CHECK((sIC->ic_bss->ni_flags & IEEE80211_NODE_VHT) != 0);
		CHECK(sIC->ic_curmode == IEEE80211_MODE_11AC);
		join(&with);
		CHECK(!sRequestHadHE);
	}
	association_response(&frame, true);
	receive(&frame, 0);
	CHECK((sIC->ic_bss->ni_flags & IEEE80211_NODE_HE) == 0);

	// An hour later HE gets another chance.
	for (i = 0; i < IEEE80211_HE_JOIN_APS; i++)
		sIC->ic_he_joins[i].hj_time -= IEEE80211_HE_JOIN_FORGET + 1;
	bss = join(&with);
	CHECK(sRequestHadHE);
	association_response(&frame, true);
	receive(&frame, 0);
	CHECK((bss->ni_flags & IEEE80211_NODE_HE) != 0);

	// A link clears the count: any number of joins that work keep HE.
	for (i = 0; i < 5; i++) {
		bss = join(&with);
		CHECK(sRequestHadHE);
		association_response(&frame, true);
		receive(&frame, 0);
		CHECK((bss->ni_flags & IEEE80211_NODE_HE) != 0);
	}

	// The card stops while it uses HE: the next join is without.
	ieee80211_he_join_failed(sIC);
	bss = join(&with);
	CHECK(!sRequestHadHE);
	association_response(&frame, false);
	receive(&frame, 0);
	CHECK(sIC->ic_state == IEEE80211_S_RUN);

	// With WPA the association is not the link yet, the keys are.
	to_state(IEEE80211_S_INIT, false);
	for (i = 0; i < 3; i++) {
		bss = join(&with);
		CHECK(sRequestHadHE == (i < 2));
		sIC->ic_flags |= IEEE80211_F_RSNON;
		association_response(&frame, sRequestHadHE);
		receive(&frame, 0);
		CHECK(sIC->ic_state == IEEE80211_S_RUN);
		if (i < 2)
			sIC->ic_flags &= ~IEEE80211_F_RSNON;
	}
	ieee80211_set_link_state(sIC, LINK_STATE_UP);
	sIC->ic_flags &= ~IEEE80211_F_RSNON;
	join(&with);
	CHECK(!sRequestHadHE);

	// More access points than places: the oldest one is forgotten.
	to_state(IEEE80211_S_INIT, false);
	join(&with);
	join(&with);
	for (i = 0; i < IEEE80211_HE_JOIN_APS; i++) {
		struct ieee80211_node other = *sIC->ic_bss;
		other.ni_bssid[5] = 100 + i;
		ieee80211_he_join_start(sIC, &other);
		CHECK((other.ni_flags & IEEE80211_NODE_HEOFF) == 0);
		// the test takes no time, so make the others newer
		sIC->ic_he_joins[(i + 1) % IEEE80211_HE_JOIN_APS].hj_time += i + 1;
	}
	join(&with);
	CHECK(sRequestHadHE);
	to_state(IEEE80211_S_INIT, false);
}


int gReceived;
int gLastValue;
bool gInOrder;


static void
test_reorder(void)
{
	struct frame frame;
	int i;

	to_state(IEEE80211_S_RUN, false);
	agree_block_ack(0, 32, 0);
	CHECK(sIC->ic_bss->ni_rx_ba[0].ba_state == IEEE80211_BA_AGREED);
	gReceived = 0;
	gLastValue = -1;
	gInOrder = true;
	for (i = 0; i < 64; i++) {
		// 3, 2, 1, 0, 7, 6, 5, 4 and so on
		uint8_t payload[20] = {};
		payload[0] = i ^ 3;
		data_frame(&frame, 0, i ^ 3, false, 0x0800, payload, sizeof(payload));
		receive(&frame, 0);
	}
	CHECK(gReceived == 64);
	CHECK(gInOrder);
}


// A frame in the reorder buffer ends the association while the buffer is
// being emptied. The frames behind it are gone then.
static void
test_disassociation_in_reorder(void)
{
	struct frame frame;
	uint8_t payload[20] = {};
	int kind, i;

	for (kind = 0; kind < 3; kind++) {
		to_state(IEEE80211_S_RUN, true);
		agree_block_ack(0, 32, 0);
		CHECK(sIC->ic_bss->ni_rx_ba[0].ba_state == IEEE80211_BA_AGREED);
		group_key_frame(&frame, 1, 1);
		receive(&frame, 0);
		for (i = 2; i < 8; i++) {
			data_frame(&frame, 0, i, false, 0x0800, payload, sizeof(payload));
			receive(&frame, 0);
		}
		CHECK(sIC->ic_state == IEEE80211_S_RUN);
		sSetKeyError = ENOMEM;
		if (kind == 0) {
			// the missing frame
			data_frame(&frame, 0, 0, false, 0x0800, payload, sizeof(payload));
		} else if (kind == 1) {
			// a block ack request that moves the window
			start(&frame, IEEE80211_FC0_TYPE_CTL, IEEE80211_FC0_SUBTYPE_BAR, 0,
				kStation, kAccessPoint, kAccessPoint, 0);
			frame.length = 16;
			add_bytes(&frame, 4, 0x04, 0, (6 & 0xf) << 4, 0);
		} else {
			// a frame just after the window
			data_frame(&frame, 0, 36, false, 0x0800, payload, sizeof(payload));
		}
		receive(&frame, 0);
		CHECK(sIC->ic_state != IEEE80211_S_RUN);
		// the agreement ended with the connection, so its timer must not run
		CHECK(sIC->ic_bss->ni_rx_ba[0].ba_state == IEEE80211_BA_INIT);
		CHECK(!timeout_pending(&sIC->ic_bss->ni_rx_ba[0].ba_gap_to));
	}
}


// Leaves frame 0 out, so the gap timer runs for the frames behind it.
static void
wait_for_a_frame(void)
{
	struct frame frame;
	uint8_t payload[20] = {};
	int i;
	for (i = 1; i < 6; i++) {
		data_frame(&frame, 0, i, false, 0x0800, payload, sizeof(payload));
		receive(&frame, 0);
	}
}


// A timer is due, but the code that ends the agreement has the lock first. The
// timer is not pending any more, and must not run after that.
static void
test_due_timers(void)
{
	int kind;

	for (kind = 0; kind < 5; kind++) {
		struct ieee80211_node* bss;
		struct ieee80211_rx_ba* ba;
		struct frame frame;

		to_state(IEEE80211_S_RUN, false);
		bss = sIC->ic_bss;
		ba = &bss->ni_rx_ba[0];
		if (kind == 4) {
			// the driver is still busy with the request
			sAggregateError = EBUSY;
			agree_block_ack(0, 32, 0);
			sAggregateError = 0;
			CHECK(ba->ba_state == IEEE80211_BA_REQUESTED);
		} else {
			agree_block_ack(0, 32, 0);
			CHECK(ba->ba_state == IEEE80211_BA_AGREED);
		}
		wait_for_a_frame();
		CHECK(timeout_pending(&ba->ba_gap_to));
		take_timer(&ba->ba_gap_to.c);
		CHECK(!timeout_pending(&ba->ba_gap_to));

		switch (kind) {
			case 0:
				// nothing in between: it runs, and lets the frames go
				gReceived = 0;
				CHECK(run_taken_timer());
				CHECK(gReceived == 5);
				continue;
			case 1:
				ieee80211_ba_del(bss);
				break;
			case 2:
			{
				// joining another network writes over the node, and the timer
				struct ieee80211_node* other
					= ieee80211_find_node(sIC, kAccessPoint);
				CHECK(other != NULL && other != bss);
				if (other != NULL)
					(*sIC->ic_node_copy)(sIC, bss, other);
				break;
			}
			case 3:
				management(&frame, IEEE80211_FC0_SUBTYPE_ACTION, kStation, 8);
				add_bytes(&frame, 6, 3, 2, 0, 0x08, 1, 0);
				receive(&frame, 0);
				break;
			case 4:
				ieee80211_addba_req_refuse(sIC, bss, 0);
				break;
		}
		CHECK(ba->ba_state == IEEE80211_BA_INIT);
		CHECK(ba->ba_buf == NULL);
		gReceived = 0;
		// after a copy it may still be called, and then does nothing
		CHECK(run_taken_timer() == (kind == 2));
		CHECK(gReceived == 0);
	}
}


static void
test_aggregates(void)
{
	static const uint8_t kSnapHeader[40] = { 0xaa, 0xaa, 3, 0, 0, 0, 8, 0,
		0x45, 0, 0, 0x40, 0, 0x20 };
	struct frame frame;
	int claimed, real;

	to_state(IEEE80211_S_RUN, false);
	gReceived = 0;
	data_frame(&frame, 1, 1, true, 0, NULL, 0);
	add_subframe(&frame, kStation, 40, 40);
	add_subframe(&frame, kStation, 60, 60);
	add_subframe(&frame, kStation, 28, 28);
	receive(&frame, 0);
	CHECK(gReceived == 3);

	for (real = 8; real < 40; real++) {
		for (claimed = 0; claimed < 100; claimed++) {
			data_frame(&frame, 1, real * 100 + claimed, true, 0, NULL, 0);
			add_subframe(&frame, kStation, 20, 20);
			add_subframe(&frame, kStation, claimed, real);
			receive(&frame, 0);
		}
	}
	// a first subframe that starts as an RFC 1042 header (FragAttacks)
	data_frame(&frame, 1, 2, true, 0, kSnapHeader, sizeof(kSnapHeader));
	gReceived = 0;
	receive(&frame, 0);
	CHECK(gReceived == 0);
}


static void
test_hardware_decryption(void)
{
	struct ieee80211_rxinfo info = {};
	struct ieee80211_key* key;
	struct frame frame;
	struct mbuf* m;
	int pass;

	to_state(IEEE80211_S_RUN, true);
	key = &sIC->ic_bss->ni_pairwise_key;
	memset(key, 0, sizeof(*key));
	key->k_cipher = IEEE80211_CIPHER_CCMP;
	key->k_len = 16;
	sIC->ic_bss->ni_flags |= IEEE80211_NODE_RXPROT;
	ieee80211_set_key(sIC, sIC->ic_bss, key);
	// the second time the packet number is old: a replay
	for (pass = 0; pass < 2; pass++) {
		data_frame(&frame, 0, 5, false, 0x0800, "payload", 8);
		memmove(frame.data + 34, frame.data + 26, frame.length - 26);
		memcpy(frame.data + 26, "\x05\0\0\x20\0\0\0\0", 8);
		frame.length += 8;
		frame.data[1] |= IEEE80211_FC1_PROTECTED;
		m = m_gethdr(M_DONTWAIT, MT_DATA);
		m_clget(m, M_DONTWAIT);
		memcpy(mtod(m, void*), frame.data, frame.length);
		m->m_len = m->m_pkthdr.len = frame.length;
		m = ieee80211_input_hwdecrypt(sIC, sIC->ic_bss, m, &info);
		CHECK((m != NULL) == (pass == 0));
		m_freem(m);
	}
	ieee80211_delete_key(sIC, sIC->ic_bss, key);
}


static void
test_known_networks(void)
{
	struct ieee80211_join join = {};
	int i, pass, error = 0;

	to_state(IEEE80211_S_INIT, false);
	for (pass = 0; pass < 2; pass++) {
		for (i = 0; i < 40; i++) {
			memset(&join, 0, sizeof(join));
			join.i_len = 5;
			memcpy(join.i_nwid, "home0", 5);
			join.i_nwid[4] = '0' + i;
			join.i_flags = IEEE80211_JOIN_WPA | IEEE80211_JOIN_WPAPSK;
			join.i_wpaparams.i_enabled = 1;
			join.i_wpaparams.i_protos = IEEE80211_WPA_PROTO_WPA2;
			// the second time: an existing network with wrong ciphers
			join.i_wpaparams.i_groupcipher = pass == 0
				? IEEE80211_WPA_CIPHER_CCMP : 0xff;
			join.i_wpaparams.i_ciphers = IEEE80211_WPA_CIPHER_CCMP;
			join.i_wpaparams.i_akms = IEEE80211_WPA_AKM_PSK;
			join.i_wpapsk.i_enabled = 1;
			error = ieee80211_add_ess(sIC, &join);
		}
	}
	(void)error;
	// every entry is still there and can be read
	i = 0;
	{
		struct ieee80211_ess* ess;
		TAILQ_FOREACH(ess, &sIC->ic_ess, ess_next) {
			CHECK(ess->esslen == 5 && memcmp(ess->essid, "home", 4) == 0);
			i++;
		}
	}
	CHECK(i > 0);
	ieee80211_del_ess(sIC, NULL, 0, 1);
}


static void
test_vht_width(void)
{
	static const struct {
		int		width, center0, center1;
		int		primary;
		bool	allow160;
		int		expected, expectedCenter;
	} kCases[] = {
		{ 0, 0, 0, 36, true, 0, 0 },
		{ 1, 42, 0, 36, true, 1, 42 },
		{ 1, 42, 50, 36, true, 2, 50 },
		{ 1, 42, 50, 36, false, 1, 42 },
		{ 1, 42, 255, 36, true, 1, 42 },
		// the old way to announce 160 MHz
		{ 2, 50, 0, 36, true, 2, 50 },
		{ 2, 50, 0, 36, false, 1, 42 },
		{ 2, 50, 0, 60, false, 1, 58 },
		{ 9, 42, 0, 36, true, 2, 50 },	// not valid: the beacon's width stays
	};
	struct frame frame;
	unsigned i;

	for (i = 0; i < sizeof(kCases) / sizeof(kCases[0]); i++) {
		struct ieee80211_node* bss;
		int width = 0;
		to_state(IEEE80211_S_ASSOC, false);
		management(&frame, IEEE80211_FC0_SUBTYPE_ASSOC_RESP, kStation, 9);
		add_bytes(&frame, 6, 0x11, 0, 0, 0, 0x01, 0xc0);
		add_bytes(&frame, 10, 1, 8, 0x8c, 0x12, 0x98, 0x24, 0xb0, 0x48, 0x60,
			0x6c);
		ht_elements(&frame, kCases[i].primary);
		vht_elements(&frame, kCases[i].width, kCases[i].center0,
			kCases[i].center1);
		if (!kCases[i].allow160)
			sIC->ic_channels[36].ic_xflags &= ~IEEE80211_CHANX_160MHZ;
		receive(&frame, 0);
		sIC->ic_channels[36].ic_xflags |= IEEE80211_CHANX_160MHZ;
		bss = sIC->ic_bss;
		CHECK(sIC->ic_state == IEEE80211_S_RUN);
		if (ieee80211_node_supports_vht_chan80(bss))
			width = 1;
		if (ieee80211_node_supports_vht_chan160(bss))
			width = 2;
		CHECK(width == kCases[i].expected);
		CHECK(bss->ni_vht_chan_center_freq_idx0 == kCases[i].expectedCenter);
	}
}


static void
test_rates(void)
{
	// IEEE 802.11ax-2021 27.5 and 802.11ac tables, in kbit/s
	CHECK(ieee80211_haiku_mcs_kbps(4, 11, 2, 80, 8) / 100 == 12009);
	CHECK(ieee80211_haiku_mcs_kbps(4, 11, 2, 160, 8) / 100 == 24019);
	CHECK(ieee80211_haiku_mcs_kbps(4, 0, 1, 20, 8) / 100 == 86);
	CHECK(ieee80211_haiku_mcs_kbps(3, 9, 2, 80, 4) / 100 == 8666);
	CHECK(ieee80211_haiku_mcs_kbps(3, 9, 2, 160, 4) / 100 == 17333);
	CHECK(ieee80211_haiku_mcs_kbps(2, 7, 1, 20, 4) / 100 == 722);
	CHECK(ieee80211_haiku_mcs_kbps(3, 10, 1, 80, 4) == 0);
	CHECK(ieee80211_haiku_mcs_kbps(4, 12, 1, 80, 8) == 0);
	CHECK(ieee80211_haiku_mcs_kbps(4, 5, 9, 80, 8) == 0);
	CHECK(ieee80211_haiku_mcs_kbps(4, 5, 1, 60, 8) == 0);
}


static void
fuzz(int seconds)
{
	long end = host_time(NULL) + seconds;
	uint64_t frames = 0;
	struct frame frame;
	int i, count;

	while (host_time(NULL) < end) {
		static const enum ieee80211_state kStates[] = { IEEE80211_S_SCAN,
			IEEE80211_S_AUTH, IEEE80211_S_ASSOC, IEEE80211_S_RUN,
			IEEE80211_S_RUN };
		int which = random_number() % 5;
		to_state(kStates[which], which == 4);
		if (which >= 3)
			agree_block_ack(0, 32, 0);
		for (i = 0; i < 60; i++) {
			switch (random_number() % 10) {
				case 0:
					full_beacon(&frame, IEEE80211_FC0_SUBTYPE_BEACON);
					break;
				case 1:
					full_beacon(&frame, IEEE80211_FC0_SUBTYPE_PROBE_RESP);
					break;
				case 2:
					association_response(&frame, true);
					break;
				case 3:
					management(&frame, IEEE80211_FC0_SUBTYPE_AUTH, kStation, i);
					add_bytes(&frame, 6, 0, 0, 2, 0, 0, 0);
					break;
				case 4:
					management(&frame, IEEE80211_FC0_SUBTYPE_ACTION, kStation, i);
					add_bytes(&frame, 9, random_number() % 9,
						random_number() % 4, 5, 2, 8, 0, 0, i << 4, 0);
					break;
				case 5:
				case 6:
					data_frame(&frame, 0, random_number() % 80, false, 0x0800,
						"0123456789abcdef", 16);
					break;
				case 7:
					data_frame(&frame, 0, random_number() % 80, true, 0, NULL, 0);
					for (count = random_number() % 5; count > 0; count--) {
						int length = 8 + random_number() % 200;
						add_subframe(&frame, kStation, length, length);
					}
					break;
				case 8:
					group_key_frame(&frame, random_number() % 80, i);
					if (random_number() % 4 == 0)
						sSetKeyError = ENOMEM;
					break;
				case 9:
					start(&frame, IEEE80211_FC0_TYPE_CTL,
						IEEE80211_FC0_SUBTYPE_BAR, 0, kStation, kAccessPoint,
						kAccessPoint, 0);
					frame.length = 16;
					add_bytes(&frame, 4, 4, 0, random_number() & 0xff,
						random_number() & 1);
					break;
			}
			for (count = random_number() % 6; count > 0; count--) {
				// mostly behind the addresses, so the frame is not dropped
				int at = random_number() % 8 == 0
					? random_number() % frame.length
					: 22 + random_number() % (frame.length > 22
						? frame.length - 22 : 1);
				if (at < frame.length) {
					static const uint8_t kValues[] = { 0, 1, 2, 0x7f, 0x80,
						0xfe, 0xff };
					frame.data[at] = random_number() % 2 == 0
						? kValues[random_number() % 7] : random_number();
				}
			}
			if (random_number() % 4 == 0)
				frame.length = 1 + random_number() % frame.length;
			receive(&frame, 0);
			frames++;
			if (random_number() % 32 == 0)
				run_timers(2);
			else if (random_number() % 4 == 0) {
				// one timer is due, and the next frame has the lock first
				run_taken_timer();
				take_any_timer();
			}
			drain();
		}
	}
	host_printf("fuzz: %llu frames in %d s, no memory error\n",
		(unsigned long long)frames, seconds);
}


int
main(int argc, char** argv)
{
	static const struct {
		const char*	name;
		void		(*run)(void);
	} kTests[] = {
		{ "he", test_he_elements },
		{ "association", test_association },
		{ "width", test_vht_width },
		{ "he answer", test_he_answer },
		{ "he width", test_he_width },
		{ "he fallback", test_he_fallback },
		{ "reorder", test_reorder },
		{ "disassociation", test_disassociation_in_reorder },
		{ "timers", test_due_timers },
		{ "aggregates", test_aggregates },
		{ "decryption", test_hardware_decryption },
		{ "networks", test_known_networks },
		{ "rates", test_rates },
	};
	unsigned i;

	init_mbufs();
	make_station();
	for (i = 0; i < sizeof(kTests) / sizeof(kTests[0]); i++) {
		if (argc > 1 && host_strcmp(argv[1], "all") != 0
			&& host_strcmp(argv[1], kTests[i].name) != 0)
			continue;
		int failures = sFailures;
		kTests[i].run();
		host_printf("%s: %s\n", kTests[i].name,
			sFailures == failures ? "ok" : "FAILED");
	}
	if (argc > 2) {
		if (host_strcmp(argv[1], "fuzz") == 0 || host_strcmp(argv[1], "all") == 0) {
			sRandom += argc > 3 ? host_atoi(argv[3]) * 7919 : 0;
			fuzz(host_atoi(argv[2]));
		}
	}
	host_printf("%d checks passed, %d failed\n", sChecks, sFailures);
	host_exit(sFailures == 0 ? 0 : 1);
	return 0;
}
