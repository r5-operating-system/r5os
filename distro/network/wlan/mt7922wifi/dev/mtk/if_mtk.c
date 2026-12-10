/*
 * MediaTek MT7922 wireless.
 *
 * This is the same hardware knowledge as the native driver beside it, in the
 * shape the wireless stack wants: a device that probes and attaches, so that
 * net80211 can be told about it and the things above net80211 - the ones that
 * already know how to join a network and keep a key - can drive it.
 *
 * Distributed under the terms of the MIT License.
 */

#include <sys/param.h>
#include <sys/systm.h>
#include <sys/bus.h>
#include <sys/kernel.h>
#include <sys/lock.h>
#include <sys/malloc.h>
#include <sys/module.h>
#include <sys/mutex.h>
#include <sys/rman.h>
#include <sys/socket.h>
#include <sys/taskqueue.h>

#include <machine/bus.h>

#include <driver_settings.h>
#include <SupportDefs.h>

#include <dev/pci/pcireg.h>
#include <dev/pci/pcivar.h>

#include <net/if.h>
#include <net/if_var.h>
#include <net/if_media.h>

#include <net80211/ieee80211_var.h>
#include <net80211/ieee80211_ratectl.h>
#include <net80211/ieee80211_scan.h>
#include <net80211/ieee80211_he.h>

#include "if_mtkvar.h"


/* Blocks of the chip that appear at a fixed place in the window, needing no
 * window to be aimed. That the register which hands over ownership is one of
 * these is what makes it reachable before anything else is.
 */
struct mtk_fixed {
	uint32_t	physical;
	uint32_t	mapped;
	uint32_t	size;
};

static void mtk_tick(void* arg);
static void mtk_work(void* arg, int pending);
static void mtk_rxwork(void* arg, int pending);
static void mtk_ba_queue(struct mtk_softc* sc, int tid, int winsize, int ssn,
	int enable);


/* Linux's table for this family (mt7921/pci.c, __mt7921_reg_addr), entry for
 * entry. Everything the driver touches above the first megabyte is either
 * here or in one of the three ranges the L1 window is for; nothing else is
 * ever sent through the window.
 */
static const struct mtk_fixed mtk_fixed_map[] = {
	{ 0x820d0000, 0x30000, 0x10000 },	/* WF_LMAC_TOP (WF_WTBLON) */
	{ 0x820ed000, 0x24800, 0x00800 },	/* BN0 WF_MIB */
	{ 0x820e4000, 0x21000, 0x00400 },	/* BN0 WF_TMAC */
	{ 0x820e7000, 0x21e00, 0x00200 },	/* BN0 WF_DMA */
	{ 0x820eb000, 0x24200, 0x00400 },	/* BN0 WF_LPON */
	{ 0x820e2000, 0x20800, 0x00400 },	/* BN0 WF_AGG */
	{ 0x820e3000, 0x20c00, 0x00400 },	/* BN0 WF_ARB */
	{ 0x820e5000, 0x21400, 0x00800 },	/* BN0 WF_RMAC */
	{ 0x00400000, 0x80000, 0x10000 },	/* WF_MCU_SYSRAM */
	{ 0x00410000, 0x90000, 0x10000 },	/* WF_MCU_SYSRAM (configure) */
	{ 0x40000000, 0x70000, 0x10000 },	/* WF_UMAC_SYSRAM */
	{ 0x54000000, 0x02000, 0x01000 },	/* WFDMA PCIE0 MCU DMA0 */
	{ 0x55000000, 0x03000, 0x01000 },	/* WFDMA PCIE0 MCU DMA1 */
	{ 0x58000000, 0x06000, 0x01000 },	/* WFDMA PCIE1 MCU DMA0 */
	{ 0x59000000, 0x07000, 0x01000 },	/* WFDMA PCIE1 MCU DMA1 */
	{ 0x7c000000, 0xf0000, 0x10000 },	/* CONN_INFRA */
	{ 0x7c020000, 0xd0000, 0x10000 },	/* CONN_INFRA, WFDMA */
	{ 0x7c060000, 0xe0000, 0x10000 },	/* CONN_INFRA, conn_host_csr_top */
	{ 0x80020000, 0xb0000, 0x10000 },	/* WF_TOP_MISC_OFF */
	{ 0x81020000, 0xc0000, 0x10000 },	/* WF_TOP_MISC_ON */
	{ 0x820c0000, 0x08000, 0x04000 },	/* WF_UMAC_TOP (PLE) */
	{ 0x820c8000, 0x0c000, 0x02000 },	/* WF_UMAC_TOP (PSE) */
	{ 0x820cc000, 0x0e000, 0x01000 },	/* WF_UMAC_TOP (PP) */
	{ 0x820cd000, 0x0f000, 0x01000 },	/* WF_MDP_TOP */
	{ 0x74030000, 0x10000, 0x10000 },	/* PCIE_MAC_IREG */
	{ 0x820ce000, 0x21c00, 0x00200 },	/* WF_LMAC_TOP (WF_SEC) */
	{ 0x820cf000, 0x22000, 0x01000 },	/* WF_LMAC_TOP (WF_PF) */
	{ 0x820e0000, 0x20000, 0x00400 },	/* BN0 WF_CFG */
	{ 0x820e1000, 0x20400, 0x00200 },	/* BN0 WF_TRB */
	{ 0x820e9000, 0x23400, 0x00200 },	/* BN0 WF_WTBLOFF */
	{ 0x820ea000, 0x24000, 0x00200 },	/* BN0 WF_ETBF */
	{ 0x820ec000, 0x24600, 0x00200 },	/* BN0 WF_INT */
	{ 0x820f0000, 0xa0000, 0x00400 },	/* BN1 WF_CFG */
	{ 0x820f1000, 0xa0600, 0x00200 },	/* BN1 WF_TRB */
	{ 0x820f2000, 0xa0800, 0x00400 },	/* BN1 WF_AGG */
	{ 0x820f3000, 0xa0c00, 0x00400 },	/* BN1 WF_ARB */
	{ 0x820f4000, 0xa1000, 0x00400 },	/* BN1 WF_TMAC */
	{ 0x820f5000, 0xa1400, 0x00800 },	/* BN1 WF_RMAC */
	{ 0x820f7000, 0xa1e00, 0x00200 },	/* BN1 WF_DMA */
	{ 0x820f9000, 0xa3400, 0x00200 },	/* BN1 WF_WTBLOFF */
	{ 0x820fa000, 0xa4000, 0x00200 },	/* BN1 WF_ETBF */
	{ 0x820fb000, 0xa4200, 0x00400 },	/* BN1 WF_LPON */
	{ 0x820fc000, 0xa4600, 0x00200 },	/* BN1 WF_INT */
	{ 0x820fd000, 0xa4800, 0x00800 },	/* BN1 WF_MIB */
};

/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */
static const struct mtk_part {
	uint16_t	vendor;
	uint16_t	device;
	const char*	name;
	const char*	patch;
	const char*	ram;
} mtk_parts[] = {
	{ MTK_VENDOR_MEDIATEK, 0x7922, "MediaTek MT7922 802.11ax",
		"WIFI_MT7922_patch_mcu_1_1_hdr.bin", "WIFI_RAM_CODE_MT7922_1.bin" },
	{ MTK_VENDOR_MEDIATEK, 0x7961, "MediaTek MT7921 802.11ax",
		"WIFI_MT7961_patch_mcu_1_2_hdr.bin", "WIFI_RAM_CODE_MT7961_1.bin" },
	{ MTK_VENDOR_MEDIATEK, 0x0616, "MediaTek MT7922 802.11ax",
		"WIFI_MT7922_patch_mcu_1_1_hdr.bin", "WIFI_RAM_CODE_MT7922_1.bin" },
	{ 0, 0, NULL, NULL, NULL }
};
/* SPDX-SnippetEnd */


static uint32_t
mtk_raw_read(struct mtk_softc* sc, uint32_t offset)
{
	/* R5 (MIT): nothing is read once the register window is released. */
	if (sc->sc_gone)
		return 0xffffffff;
	return bus_space_read_4(sc->sc_st, sc->sc_sh, offset);
}


static void
mtk_raw_write(struct mtk_softc* sc, uint32_t offset, uint32_t value)
{
	/* R5 (MIT): nothing is written once the register window is released. */
	if (sc->sc_gone)
		return;
	bus_space_write_4(sc->sc_st, sc->sc_sh, offset, value);
}


/* Where in the window an address of the chip's can be reached, aiming the
 * window if that is what it takes.
 */
static uint32_t
mtk_translate(struct mtk_softc* sc, uint32_t address)
{
	uint32_t control;
	int i;

	if (address < MTK_DIRECT_LIMIT)
		return address;

	for (i = 0; i < (int)nitems(mtk_fixed_map); i++) {
		uint32_t offset;

		if (address < mtk_fixed_map[i].physical)
			continue;
		offset = address - mtk_fixed_map[i].physical;
		if (offset >= mtk_fixed_map[i].size)
			continue;

		return mtk_fixed_map[i].mapped + offset;
	}

	/* The window is for these three ranges and nothing else. Aiming it
	 * anywhere else is not something the part is known to survive, so an
	 * address with no place here is refused, as Linux refuses it, and the
	 * harmless register at offset zero is read instead.
	 */
	if (!((address >= 0x18000000 && address < 0x18c00000)
			|| (address >= 0x70000000 && address < 0x78000000)
			|| (address >= 0x7c000000 && address < 0x7c400000))) {
		if (sc->sc_badaddr++ < 8) {
			device_printf(sc->sc_dev, "no way to reach %#x; not trying\n",
				address);
		}
		return 0;
	}

	control = mtk_raw_read(sc, MTK_HIF_REMAP_L1);
	control = (control & ~MTK_HIF_REMAP_L1_MASK) | (address >> 16);
	mtk_raw_write(sc, MTK_HIF_REMAP_L1, control);

	/* The write that moves the window is posted, and reading through one
	 * that has not finished moving reads the old one.
	 */
	(void)mtk_raw_read(sc, MTK_HIF_REMAP_L1);

	return MTK_HIF_REMAP_BASE_L1 + (address & 0xffff);
}


uint32_t
mtk_read(struct mtk_softc* sc, uint32_t address)
{
	uint32_t value;

	MTK_LOCK(sc);
	value = mtk_raw_read(sc, mtk_translate(sc, address));
	MTK_UNLOCK(sc);

	return value;
}


void
mtk_write(struct mtk_softc* sc, uint32_t address, uint32_t value)
{
	MTK_LOCK(sc);
	mtk_raw_write(sc, mtk_translate(sc, address), value);
	MTK_UNLOCK(sc);
}


static int
mtk_poll(struct mtk_softc* sc, uint32_t address, uint32_t mask, uint32_t want,
	int milliseconds)
{
	int i;

	for (i = 0; i <= milliseconds; i++) {
		if ((mtk_read(sc, address) & mask) == want)
			return 1;
		DELAY(1000);
	}

	return 0;
}


/* Take the registers from the chip's own firmware. The chip is first pushed
 * into firmware-own whatever state it was found in, so what follows is a
 * handover from a known place rather than a guess about where it started.
 */
static int
mtk_take_ownership(struct mtk_softc* sc)
{
	int i;

	for (i = 0; i < 10; i++) {
		mtk_write(sc, MTK_CONN_ON_LPCTL, MTK_LPCTL_SET_OWN);
		if (mtk_poll(sc, MTK_CONN_ON_LPCTL, MTK_LPCTL_OWN_SYNC,
				MTK_LPCTL_OWN_SYNC, 50)) {
			break;
		}
	}
	if (i == 10) {
		device_printf(sc->sc_dev,
			"the firmware would not take its registers back\n");
		return ETIMEDOUT;
	}

	for (i = 0; i < 10; i++) {
		mtk_write(sc, MTK_CONN_ON_LPCTL, MTK_LPCTL_CLR_OWN);

		/* A link allowed to sleep needs a moment before it answers. */
		DELAY(3000);

		if (mtk_poll(sc, MTK_CONN_ON_LPCTL, MTK_LPCTL_OWN_SYNC, 0, 50)) {
			sc->sc_owned = 1;
			return 0;
		}
	}

	device_printf(sc->sc_dev,
		"the firmware would not hand its registers over\n");
	return ETIMEDOUT;
}


/* Check we still have the registers before touching any of them. The chip's
 * firmware can take them back - a reconfiguration puts the vap through
 * ieee80211_init, and the first command after that is where the machine
 * stops. A command sent to a part that is not listening never completes:
 * the read waiting on it does not fail, it simply never returns, which
 * stops the processor with interrupts off and the whole machine with it.
 *
 * This register is safe to read at any time. It sits in the fixed part of
 * the map, on the host side of the interface, so it answers whether or not
 * the rest of the chip is awake - which is exactly what makes it usable as
 * the thing to ask first.
 */
static int
mtk_ensure_owned(struct mtk_softc* sc)
{
	int i;

	if ((mtk_read(sc, MTK_CONN_ON_LPCTL) & MTK_LPCTL_OWN_SYNC) == 0)
		return 0;

	device_printf(sc->sc_dev, "the firmware has taken its registers back;"
		" asking for them again\n");

	for (i = 0; i < 10; i++) {
		mtk_write(sc, MTK_CONN_ON_LPCTL, MTK_LPCTL_CLR_OWN);
		DELAY(3000);
		if (mtk_poll(sc, MTK_CONN_ON_LPCTL, MTK_LPCTL_OWN_SYNC, 0, 50)) {
			device_printf(sc->sc_dev, "and has them back\n");
			return 0;
		}
	}

	device_printf(sc->sc_dev, "it will not hand them over\n");
	return ETIMEDOUT;
}


static int
mtk_wfsys_reset(struct mtk_softc* sc)
{
	uint32_t value = mtk_read(sc, MTK_WFSYS_SW_RST);

	mtk_write(sc, MTK_WFSYS_SW_RST, value & ~MTK_WFSYS_SW_RST_B);
	DELAY(50000);
	mtk_write(sc, MTK_WFSYS_SW_RST, value | MTK_WFSYS_SW_RST_B);

	if (!mtk_poll(sc, MTK_WFSYS_SW_RST, MTK_WFSYS_SW_INIT_DONE,
			MTK_WFSYS_SW_INIT_DONE, 500)) {
		device_printf(sc->sc_dev, "the Wi-Fi half did not come out of"
			" reset\n");
		return ETIMEDOUT;
	}

	return 0;
}


static void
mtk_release_ownership(struct mtk_softc* sc)
{
	int i;

	if (!sc->sc_owned)
		return;

	for (i = 0; i < 10; i++) {
		mtk_write(sc, MTK_CONN_ON_LPCTL, MTK_LPCTL_SET_OWN);
		if (mtk_poll(sc, MTK_CONN_ON_LPCTL, MTK_LPCTL_OWN_SYNC,
				MTK_LPCTL_OWN_SYNC, 50)) {
			break;
		}
	}

	sc->sc_owned = 0;
}


/* The channels this part will work on: every 20 MHz channel of both bands.
 * Which of them may actually be used is decided above this driver. The part
 * sweeps them all in one go and says on each frame which channel it heard
 * it on, so there is no longer any reason to keep the list short.
 *
 * HT and VHT are added only when the settings say so and the card's own
 * capability event said it has them. max_bw is 0, 1, 2, 3 for 20, 40, 80
 * and 160 MHz, the order of that byte in the event.
 */
/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */
static int
mtk_ht_on(const struct mtk_softc* sc)
{
	return sc->sc_ht_vht != 0 && sc->sc_phy_ht != 0;
}


static int
mtk_he_on(const struct mtk_softc* sc)
{
	return mtk_ht_on(sc) && sc->sc_he != 0 && sc->sc_phy_he != 0;
}


static void
mtk_getradiocaps(struct ieee80211com* ic, int maxchans, int* nchans,
	struct ieee80211_channel chans[])
{
	struct mtk_softc* sc = ic->ic_softc;
	uint8_t bands[IEEE80211_MODE_BYTES];
	int flags = 0;

	memset(bands, 0, sizeof(bands));
	setbit(bands, IEEE80211_MODE_11B);
	setbit(bands, IEEE80211_MODE_11G);
	if (mtk_ht_on(sc))
		setbit(bands, IEEE80211_MODE_11NG);
	ieee80211_add_channel_list_2ghz(chans, maxchans, nchans,
		mtk_channels_2ghz, MTK_CHANNELS_2GHZ, bands, flags);

	memset(bands, 0, sizeof(bands));
	setbit(bands, IEEE80211_MODE_11A);
	flags = 0;
	if (mtk_ht_on(sc)) {
		setbit(bands, IEEE80211_MODE_11NA);
		if (sc->sc_phy_vht != 0)
			setbit(bands, IEEE80211_MODE_VHT_5GHZ);
	}
	ieee80211_add_channel_list_5ghz(chans, maxchans, nchans,
		mtk_channels_5ghz, MTK_CHANNELS_5GHZ, bands, flags);
}


/* Two bits per stream: 2 means MCS 0-9, 3 means the stream is absent. */
static uint16_t
mtk_vht_mcs_map(int streams)
{
	uint16_t map = 0xffff;
	int i;

	if (streams < 1)
		streams = 1;
	if (streams > 8)
		streams = 8;
	for (i = 0; i < streams; i++)
		map = (uint16_t)((map & ~(3u << (2 * i))) | (2u << (2 * i)));
	return map;
}


/* The same two bits per stream. For HE, 2 means MCS 0-11. */
static uint16_t
mtk_he_mcs_map(int streams)
{
	return mtk_vht_mcs_map(streams);
}


static void
mtk_apply_phy(struct mtk_softc* sc)
{
	struct ieee80211com* ic = &sc->sc_ic;

	int streams = sc->sc_streams;

	ic->ic_htcaps = 0;
	memset(&ic->ic_vht_cap, 0, sizeof(ic->ic_vht_cap));
	ic->ic_flags_ext &= ~IEEE80211_FEXT_VHT;
	/* An empty RX MCS set is illegal. The card's count is capped at
	 * four, which is as far as the stack's MCS writer goes.
	 */
	if (streams < 1)
		streams = 1;
	if (streams > 4)
		streams = 4;
	ic->ic_txstream = streams;
	ic->ic_rxstream = streams;
	if (mtk_ht_on(sc)) {
		ic->ic_htcaps = IEEE80211_HTCAP_SHORTGI20
			| IEEE80211_HTC_HT
			| IEEE80211_HTC_AMPDU;
		/* The radio is programmed at 20 MHz. Advertising 40 MHz here
		 * makes the access point send at a width the part is not on.
		 */
		if (sc->sc_phy_rx_ldpc != 0)
			ic->ic_htcaps |= IEEE80211_HTCAP_LDPC | IEEE80211_HTC_TXLDPC;
		if (sc->sc_phy_rx_stbc != 0)
			ic->ic_htcaps |= IEEE80211_HTCAP_RXSTBC_1STREAM;
		if (sc->sc_phy_vht != 0) {
			/* vht_vattach returns immediately unless this is set. */
			ic->ic_flags_ext |= IEEE80211_FEXT_VHT;
			if (sc->sc_phy_rx_ldpc != 0)
				ic->ic_vht_cap.vht_cap_info |= IEEE80211_VHTCAP_RXLDPC;
			if (sc->sc_phy_rx_stbc != 0)
				ic->ic_vht_cap.vht_cap_info |= IEEE80211_VHTCAP_RXSTBC_1;
			ic->ic_vht_cap.supp_mcs.rx_mcs_map = mtk_vht_mcs_map(sc->sc_streams);
			ic->ic_vht_cap.supp_mcs.tx_mcs_map = ic->ic_vht_cap.supp_mcs.rx_mcs_map;
		}
		device_printf(sc->sc_dev, "ht/vht on, %d streams, bandwidth step %d\n",
			sc->sc_streams, sc->sc_phy_bw);
	} else
		device_printf(sc->sc_dev, "ht/vht off\n");

	ic->ic_nchans = 0;
	mtk_getradiocaps(ic, IEEE80211_CHAN_MAX, &ic->ic_nchans, ic->ic_channels);

	ieee80211_he_clear(ic);
	sc->sc_he_phy0 = 0;
	sc->sc_he_tx_mcs = 0xffff;
	if (mtk_he_on(sc)) {
		uint8_t mac[6];
		uint8_t phy[11];
		uint16_t map = mtk_he_mcs_map(sc->sc_streams);
		int i;

		memset(mac, 0, sizeof(mac));
		memset(phy, 0, sizeof(phy));
		mac[0] = IEEE80211_HE_MAC_CAP0_HTC_HE;
		phy[0] = IEEE80211_HE_PHY_CAP0_CHANNEL_WIDTH_SET_RU_MAPPING_IN_2G
			| IEEE80211_HE_PHY_CAP0_CHANNEL_WIDTH_SET_RU_MAPPING_IN_5G;
		/* Width stays 20 MHz until the radio is programmed wider. */
		if (sc->sc_phy_rx_ldpc != 0)
			phy[1] |= IEEE80211_HE_PHY_CAP1_LDPC_CODING_IN_PAYLOAD;
		if (sc->sc_phy_rx_stbc != 0)
			phy[2] |= IEEE80211_HE_PHY_CAP2_STBC_RX_UNDER_80MHZ;
		sc->sc_he_phy0 = phy[0];
		sc->sc_he_tx_mcs = map;
		ieee80211_he_set(ic, mac, phy, map, map);
		for (i = 0; i < ic->ic_nchans; i++) {
			if ((ic->ic_channels[i].ic_flags & IEEE80211_CHAN_HT) != 0)
				ic->ic_channels[i].ic_flags |= IEEE80211_CHAN_HE;
		}
		setbit(ic->ic_modecaps, IEEE80211_MODE_HE_2GHZ);
		setbit(ic->ic_modecaps, IEEE80211_MODE_HE_5GHZ);
		device_printf(sc->sc_dev, "he on, %d streams\n", sc->sc_streams);
	} else if (sc->sc_he != 0 && sc->sc_ht_vht == 0)
		device_printf(sc->sc_dev, "he off until ht_vht is on\n");
	else if (sc->sc_he != 0)
		device_printf(sc->sc_dev, "he off, the card did not report it\n");
}
/* SPDX-SnippetEnd */


/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 * Stick 52: every join after a leave got its keys and then no DHCP answer.
 * These counts, since the last join, say whether unicast frames reach the
 * driver at all, and if they do, where the stack drops them.
 */
static void
mtk_tx_counters(struct mtk_softc* sc, const char* when)
{
	struct ieee80211vap* vap = TAILQ_FIRST(&sc->sc_ic.ic_vaps);

	device_printf(sc->sc_dev, "%s: since the join: data in %u (unicast %u,"
		" protected %u), management in %u, sent %u; all: txdone %u, txstale"
		" %u, txfull %u, dropped %u\n", when,
		sc->sc_data - sc->sc_watch_base[0],
		sc->sc_data_ucast - sc->sc_watch_base[1],
		sc->sc_data_prot - sc->sc_watch_base[2],
		sc->sc_mgmt - sc->sc_watch_base[4],
		sc->sc_sent - sc->sc_watch_base[3],
		sc->sc_txdone, sc->sc_txstale, sc->sc_txfull, sc->sc_dropped);
	device_printf(sc->sc_dev, "%s: to the access point since the join: acked"
		" %u, no ack %u, rts failed %u, queue timeout %u; last rate %#x\n",
		when, sc->sc_txs_ok - sc->sc_watch_base[5],
		sc->sc_txs_noack - sc->sc_watch_base[6],
		sc->sc_txs_rts - sc->sc_watch_base[7],
		sc->sc_txs_queue - sc->sc_watch_base[8], sc->sc_txs_rate);
	if (vap == NULL)
		return;
	device_printf(sc->sc_dev, "%s: stack drops: wepfail %u, decap %u, dup %u,"
		" ccmp replay %u, ccmp mic %u, unencrypted %u, wrong bss %u,"
		" ampdu oor %u, ampdu drop %u\n", when,
		vap->iv_stats.is_rx_wepfail, vap->iv_stats.is_rx_decap,
		vap->iv_stats.is_rx_dup, vap->iv_stats.is_rx_ccmpreplay,
		vap->iv_stats.is_rx_ccmpmic, vap->iv_stats.is_rx_unencrypted,
		vap->iv_stats.is_rx_wrongbss, vap->iv_stats.is_ampdu_rx_oor,
		vap->iv_stats.is_ampdu_rx_drop);
	device_printf(sc->sc_dev, "%s: more drops: bad key id %u, unauthorized"
		" %u, no privacy %u, not associated %u, wrong direction %u, too short"
		" %u, demic %u, management %u, no node %u\n", when,
		vap->iv_stats.is_rx_badkeyid, vap->iv_stats.is_rx_unauth,
		vap->iv_stats.is_rx_noprivacy, vap->iv_stats.is_rx_notassoc,
		vap->iv_stats.is_rx_wrongdir, vap->iv_stats.is_rx_tooshort,
		vap->iv_stats.is_rx_demicfail, vap->iv_stats.is_rx_mgtdiscard,
		vap->iv_stats.is_rx_nodealloc);
}


/* R5 (MIT): how many nodes in the station table carry the access point's
 * address. More than one, and a frame from it can reach a node without the
 * new key.
 */
struct mtk_node_count {
	const uint8_t*	address;
	int		count;
};


static void
mtk_count_node(void* arg, struct ieee80211_node* ni)
{
	struct mtk_node_count* counter = arg;

	if (IEEE80211_ADDR_EQ(ni->ni_macaddr, counter->address))
		counter->count++;
}
/* SPDX-SnippetEnd */


/* Tell the firmware the access point is gone: its station entry and the
 * network record, and any remain-on-channel still held. Both are named by
 * the address the access point was added under, not by whatever node the
 * stack now has: moving to another access point of the same network
 * replaces the node first, and an entry never removed is one the firmware
 * refuses to add again (status 0x10003) for every join after.
 */
static void
mtk_join_teardown(struct mtk_softc* sc)
{
	mtk_roc_abort(sc);

	/* R5 (MIT): a block-ack change still queued for the old access point
	 * must not reach the firmware after the next join.
	 */
	mtx_lock(&sc->sc_bamtx);
	memset(sc->sc_ba, 0, sizeof(sc->sc_ba));
	mtx_unlock(&sc->sc_bamtx);

	if (sc->sc_ap_added) {
		/* R5 (MIT): the order of mt76 on a disconnect - receive block
		 * ack off (RX_STOP), the station record off, its counters
		 * cleared, the network record off (mt7921_mac_sta_remove), then
		 * our own entry with no access point (bss_info_changed ASSOC).
		 */
		mtk_tx_counters(sc, "leave");
		mtk_sta_ba_all_off(sc);
		sc->sc_ap_added = 0;
		mtk_sta_remove(sc, MTK_WCID_AP, sc->sc_ap_bssid);
		mtk_wtbl_clear(sc, MTK_WCID_AP);
		mtk_bss_update(sc, NULL, 0);
		mtk_sta_update(sc, NULL, MTK_WCID_OWN, MTK_STA_STATE_ASSOC, 1, 1);
		device_printf(sc->sc_dev, "leave: station %u removed, own entry"
			" %u reset\n", MTK_WCID_AP, MTK_WCID_OWN);
		sc->sc_watch_until = 0;
		sc->sc_ap_aid = 0;
		sc->sc_ap_qos = 0;
	}
	memset(sc->sc_ccmp, 0, sizeof(sc->sc_ccmp));
	sc->sc_ccmp_len = 0;
	memset(sc->sc_igtk, 0, sizeof(sc->sc_igtk));
	sc->sc_igtk_len = 0;
	sc->sc_igtk_ipn = 0;
	sc->sc_tx_kbps = 0;
	sc->sc_tx_mode = 0;
	sc->sc_tx_mcs = 0;
	sc->sc_tx_nss = 0;
	sc->sc_tx_width = 0;
}


/* Before the first frame to a network: a record of the access point, and
 * the radio held on its channel (mt7921_mac_sta_add, mgd_prepare_tx).
 */
static int
mtk_join_prepare(struct mtk_softc* sc, struct ieee80211_node* ni)
{
	int error;

/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 * Stick 51: with ht_vht on, the join stopped here with EINVAL and no line
 * said why. Each stop now says it.
 */
	if (ni == NULL) {
		device_printf(sc->sc_dev, "join: no node for the network\n");
		return EINVAL;
	}
	if (ni->ni_chan == NULL || ni->ni_chan == IEEE80211_CHAN_ANYC) {
		struct ieee80211_channel* bss = sc->sc_ic.ic_bsschan;

		device_printf(sc->sc_dev, "join: the node has no channel (%s);"
			" network channel %u, flags %#x\n",
			ni->ni_chan == NULL ? "none" : "any",
			bss != NULL && bss != IEEE80211_CHAN_ANYC
				? ieee80211_chan2ieee(&sc->sc_ic, bss) : 0,
			bss != NULL && bss != IEEE80211_CHAN_ANYC ? bss->ic_flags : 0);
		return EINVAL;
	}
	device_printf(sc->sc_dev, "join: channel %u, flags %#x, node flags %#x\n",
		ieee80211_chan2ieee(&sc->sc_ic, ni->ni_chan), ni->ni_chan->ic_flags,
		ni->ni_flags);
/* SPDX-SnippetEnd */

	if (mtk_ensure_owned(sc) != 0) {
		/* R5 (MIT): say it, as the other stops in the join do. */
		device_printf(sc->sc_dev, "join: the driver does not own the card\n");
		return EIO;
	}
	mtk_keep_awake(sc);

	if (sc->sc_hwscanning != 0) {
		mtk_cancel_scan(sc);
		sc->sc_hwscanning = 0;
	}

	if (sc->sc_ap_added && !IEEE80211_ADDR_EQ(sc->sc_ap_bssid, ni->ni_bssid))
		mtk_join_teardown(sc);

	/* What the part says during a join is worth seeing each time. */
	if (sc->sc_events_shown > 20)
		sc->sc_events_shown = 20;

	if (!sc->sc_ap_added) {
		mtk_wtbl_clear(sc, MTK_WCID_AP);
		error = mtk_sta_update(sc, ni, MTK_WCID_AP, MTK_STA_STATE_NONE, 1, 1);
		/* R5 (MIT): the add, with its table entry, beside the leave. */
		device_printf(sc->sc_dev, "join: station %u added: %d\n",
			MTK_WCID_AP, error);
		if (error != 0)
			return error;
		IEEE80211_ADDR_COPY(sc->sc_ap_bssid, ni->ni_bssid);
		sc->sc_ap_added = 1;
	}

	/* SAE commit and confirm are sent after this returns. A one-second
	 * stay ended before a slow access point answered.
	 */
	return mtk_roc(sc, ni->ni_chan, 4000);
}


/* The association is accepted: the network record with its channel, the
 * access point's record as associated, and our own entry's
 * (mt7921_mac_sta_event ASSOC, bss_info_changed ASSOC, mgd_complete_tx).
 */
static int
mtk_join_finish(struct mtk_softc* sc, struct ieee80211_node* ni)
{
	int error;

	error = mtk_bss_update(sc, ni, 1);
	if (error == 0) {
		mtk_wtbl_clear(sc, MTK_WCID_AP);
		error = mtk_sta_update(sc, ni, MTK_WCID_AP, MTK_STA_STATE_ASSOC, 1,
			0);
	}
	if (error == 0)
		error = mtk_sta_update(sc, NULL, MTK_WCID_OWN, MTK_STA_STATE_ASSOC, 1,
			1);

	mtk_roc_abort(sc);

	/* R5 (MIT): which records the firmware got, and counts every five
	 * seconds for half a minute, the time DHCP takes to give up once.
	 */
	device_printf(sc->sc_dev, "join: station %u associated (aid %u, qos %u),"
		" own entry %u: %d\n", MTK_WCID_AP, sc->sc_ap_aid, sc->sc_ap_qos,
		MTK_WCID_OWN, error);
	sc->sc_watch_base[0] = sc->sc_data;
	sc->sc_watch_base[1] = sc->sc_data_ucast;
	sc->sc_watch_base[2] = sc->sc_data_prot;
	sc->sc_watch_base[3] = sc->sc_sent;
	sc->sc_watch_base[4] = sc->sc_mgmt;
	sc->sc_watch_base[5] = sc->sc_txs_ok;
	sc->sc_watch_base[6] = sc->sc_txs_noack;
	sc->sc_watch_base[7] = sc->sc_txs_rts;
	sc->sc_watch_base[8] = sc->sc_txs_queue;
	sc->sc_watch_next = ticks + 5 * hz;
	sc->sc_watch_until = ticks + 30 * hz;
	sc->sc_txlog_left = 3;
	sc->sc_rxlog_left = 10;
	{
		struct ieee80211vap* vap = TAILQ_FIRST(&sc->sc_ic.ic_vaps);
		struct mtk_node_count counter = { ni->ni_macaddr, 0 };

		ieee80211_iterate_nodes(&sc->sc_ic.ic_sta, mtk_count_node, &counter);
		device_printf(sc->sc_dev, "join: %d node(s) for the access point,"
			" the network's node %s\n", counter.count,
			vap != NULL && vap->iv_bss == ni ? "is this one" : "is another");
	}
	return error;
}


/* State changes are where the firmware has to be told about the network,
 * before the stack sends the frame the new state calls for. That takes
 * commands, which wait, so the stack's lock is let go meanwhile, as the
 * FreeBSD drivers for firmware-driven cards do (iwm_newstate); this runs
 * on the stack's own task queue, not on the thread every driver shares.
 */
static int
mtk_newstate(struct ieee80211vap* vap, enum ieee80211_state state, int arg)
{
	struct mtk_vap* mvp = MTK_VAP(vap);
	struct ieee80211com* ic = vap->iv_ic;
	struct mtk_softc* sc = ic->ic_softc;
	enum ieee80211_state old = vap->iv_state;
	struct ieee80211_node* ni = vap->iv_bss;
	int error = 0;
	/* SPDX-SnippetBegin
	 * SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	 * SPDX-License-Identifier: MIT
	 * The join runs after the lock is let go. A later state can free the
	 * node (WPA3 replaces it while SAE is still joining) and the next
	 * mtk_sta_update then reads ni_chan from a dead pointer.
	 */
	if (ni != NULL)
		ieee80211_ref_node(ni);
	/* SPDX-SnippetEnd */

	/* The stack can queue a transition from INIT to a later state: a
	 * deauthentication queued (INIT) while a join is under way, and then the
	 * access point's answer to that join (ASSOC). sta_newstate calls it
	 * invalid and does nothing, which leaves the interface in ASSOC with no
	 * join in progress and no timer to end it - on the workstation, for good.
	 * Scan instead: its end hands the choice back to the supplicant. Our
	 * commands run with the stack's lock let go, which makes the window
	 * wider under load than it would be otherwise. INIT to AUTH is left
	 * alone: sta_newstate takes that one (it sends the authentication).
	 */
	if (vap->iv_opmode == IEEE80211_M_STA && old == IEEE80211_S_INIT
		&& (state == IEEE80211_S_ASSOC || state == IEEE80211_S_RUN)) {
		device_printf(sc->sc_dev, "state INIT -> %s is not a transition;"
			" scanning instead\n", ieee80211_state_name[state]);
		state = IEEE80211_S_SCAN;
		arg = 0;
	}

	MTK_DEBUG(sc, "state %s -> %s\n",
		ieee80211_state_name[old], ieee80211_state_name[state]);

	IEEE80211_UNLOCK(ic);

	/* R5 (MIT), stick 52: while the driver detaches, the stack still walks
	 * its vaps to INIT on this task queue; that must not reach the card.
	 */
	if (sc->sc_detaching == 0)
	switch (state) {
		case IEEE80211_S_INIT:
		case IEEE80211_S_SCAN:
/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 * A join is given MTK_JOIN_TIMEOUT seconds, then the stack goes back to scan.
 */
			sc->sc_joining = 0;
			sc->sc_join_giveup = 0;
/* SPDX-SnippetEnd */
			if (old >= IEEE80211_S_AUTH)
				mtk_join_teardown(sc);
			break;

		case IEEE80211_S_AUTH:
		case IEEE80211_S_ASSOC:
			if (old == IEEE80211_S_RUN)
				mtk_join_teardown(sc);
/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */
			if (sc->sc_joining == 0) {
				sc->sc_joining = 1;
				sc->sc_join_at = ticks;
				sc->sc_join_giveup = 0;
			}
/* SPDX-SnippetEnd */
			error = mtk_join_prepare(sc, ni);
			break;

		case IEEE80211_S_RUN:
/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */
			sc->sc_joining = 0;
			sc->sc_join_giveup = 0;
/* SPDX-SnippetEnd */
			if (vap->iv_opmode == IEEE80211_M_STA)
				error = mtk_join_finish(sc, ni);
			break;

		default:
			break;
	}

	if (error != 0) {
		/* SPDX-SnippetBegin
		 * SPDX-SnippetCopyrightText: 2026 R5OS Contributors
		 * SPDX-License-Identifier: MIT
		 * B_TIMED_OUT is the in-flight MCU wait after a local deauth
		 * aborted AUTH or ASSOC. It is not a separate firmware fault.
		 */
		device_printf(sc->sc_dev, "the firmware was not ready for %s: %d%s\n",
			ieee80211_state_name[state], error,
			error == B_TIMED_OUT ? " (timed out)" : "");
		/* SPDX-SnippetEnd */
	}

	IEEE80211_LOCK(ic);

	/* A failure is reported and the stack carries on regardless: it has
	 * its own timeouts for a join that goes nowhere, and a state machine
	 * refused here tends to stay stuck.
	 */
	error = mvp->newstate(vap, state, arg);

	/* SPDX-SnippetBegin
	 * SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	 * SPDX-License-Identifier: MIT
	 */
	if (ni != NULL)
		ieee80211_free_node(ni);
	/* SPDX-SnippetEnd */

	MTK_DEBUG(sc, "state %s settled (%d)\n",
		ieee80211_state_name[state], error);

	return error;
}


/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 * mt76 keeps its own reorder buffer and also tells the firmware
 * (mt7921_ampdu_action, mt7921/main.c, BSD-3-Clause-Clear). The reorder
 * here is net80211's. The wrapper only forwards the session.
 */
static int
mtk_ampdu_rx_start(struct ieee80211_node* ni, struct ieee80211_rx_ampdu* rap,
	int baparamset, int batimeout, int baseqctl)
{
	struct mtk_softc* sc = ni->ni_ic->ic_softc;
	int error = 0;
	int tid = (baparamset & IEEE80211_BAPS_TID) >> IEEE80211_BAPS_TID_S;

	if (sc->sc_ampdu_rx_start != NULL)
		error = sc->sc_ampdu_rx_start(ni, rap, baparamset, batimeout,
			baseqctl);
	/* rxa_start is the sequence, already shifted. The raw baseqctl is
	 * not. A window of 0 is not a session.
	 */
	if (error == 0 && sc->sc_ht_vht != 0 && rap->rxa_wnd != 0)
		mtk_ba_queue(sc, tid, rap->rxa_wnd, rap->rxa_start, 1);
	return error;
}


static void
mtk_ampdu_rx_stop(struct ieee80211_node* ni, struct ieee80211_rx_ampdu* rap)
{
	struct mtk_softc* sc = ni->ni_ic->ic_softc;
	/* The stack stops every TID when a node is cleaned up, also when no
	 * session ever ran, and before the station exists in the firmware (stick
	 * 51: 16 refused commands per join). Only a running session is told.
	 */
	int running = rap != NULL
		&& (rap->rxa_flags & IEEE80211_AGGR_RUNNING) != 0;

	if (sc->sc_ampdu_rx_stop != NULL)
		sc->sc_ampdu_rx_stop(ni, rap);
	if (sc->sc_ht_vht != 0 && running && sc->sc_ap_added) {
		int tid = (int)(rap - ni->ni_rx_ampdu);

		if (tid >= 0 && tid < IEEE80211_TID_SIZE)
			mtk_ba_queue(sc, tid, 0, 0, 0);
	}
}
/* SPDX-SnippetEnd */


/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 * Remember a pairwise CCMP key so an IGTK update can send it beside the
 * integrity key. A group key is also CCMP and must not replace it: the
 * integrity update sends this buffer as pairwise key 0. The bytes are not
 * written to the log. Returning the previous result leaves encryption in
 * the stack.
 */
static int
mtk_key_set(struct ieee80211vap* vap, const struct ieee80211_key* key)
{
	struct mtk_softc* sc = vap->iv_ic->ic_softc;

	/* R5 (MIT): which key the stack installs, never its bytes. The
	 * stack keeps encryption; the firmware sees no key but the IGTK.
	 */
	if (key != NULL)
		device_printf(sc->sc_dev, "key: %s key %u, cipher %d, length %u,"
			" flags %#x, station %u\n",
			(key->wk_flags & IEEE80211_KEY_GROUP) != 0 ? "group" : "pairwise",
			(unsigned)key->wk_keyix,
			key->wk_cipher != NULL ? (int)key->wk_cipher->ic_cipher : -1,
			(unsigned)key->wk_keylen, (unsigned)key->wk_flags,
			(key->wk_flags & IEEE80211_KEY_GROUP) != 0 ? 0 : MTK_WCID_AP);

	if (key != NULL && key->wk_cipher != NULL
		&& key->wk_cipher->ic_cipher == IEEE80211_CIPHER_AES_CCM
		&& key->wk_keylen == 16
		&& (key->wk_flags & IEEE80211_KEY_GROUP) == 0) {
		memcpy(sc->sc_ccmp, key->wk_key, 16);
		sc->sc_ccmp_len = 16;
	}
	if (sc->sc_key_set == NULL || sc->sc_key_set == mtk_key_set)
		return 1;
	return sc->sc_key_set(vap, key);
}
/* SPDX-SnippetEnd */


static struct ieee80211vap*
mtk_vap_create(struct ieee80211com* ic, const char name[IFNAMSIZ], int unit,
	enum ieee80211_opmode opmode, int flags,
	const uint8_t bssid[IEEE80211_ADDR_LEN],
	const uint8_t mac[IEEE80211_ADDR_LEN])
{
	struct mtk_vap* mvp;
	struct ieee80211vap* vap;

	if (!TAILQ_EMPTY(&ic->ic_vaps))
		return NULL;		/* one at a time is enough for now */

	mvp = malloc(sizeof(struct mtk_vap), M_80211_VAP, M_WAITOK | M_ZERO);
	vap = &mvp->vap;

	if (ieee80211_vap_setup(ic, vap, name, unit, opmode, flags, bssid) != 0) {
		free(mvp, M_80211_VAP);
		return NULL;
	}

	/* Only what a state change says, and nothing per frame or per scan
	 * entry. The stack prints those a character at a time, and the flood
	 * blocks the thread writing it while it holds the stack's own lock -
	 * which stops every card in the machine, not just this one.
	 */
	vap->iv_debug = ((struct mtk_softc*)ic->ic_softc)->sc_debug
		? IEEE80211_MSG_STATE | IEEE80211_MSG_AUTH | IEEE80211_MSG_ASSOC : 0;

	/* The firmware sweeps the band and probes on its own; the stack is
	 * not to step through channels or send probe requests of its own.
	 */
	vap->iv_flags_ext |= IEEE80211_FEXT_SCAN_OFFLOAD;

	/* Watch the comings and goings, but let the stack decide them. */
	mvp->newstate = vap->iv_newstate;
	vap->iv_newstate = mtk_newstate;

	/* Pick a rate control scheme. Joining a network calls through
	 * vap->iv_rate->ir_node_init, which without this is a null pointer:
	 * the stack faults the moment it settles on a network to join, taking
	 * its own lock down with it. Every other card's driver does this here.
	 */
	ieee80211_ratectl_init(vap);

	ieee80211_vap_attach(vap, ieee80211_media_change, ieee80211_media_status,
		mac);
	ic->ic_opmode = opmode;

	/* SPDX-SnippetBegin
	 * SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	 * SPDX-License-Identifier: MIT
	 */
	((struct mtk_softc*)ic->ic_softc)->sc_key_set = vap->iv_key_set;
	vap->iv_key_set = mtk_key_set;
	/* SPDX-SnippetEnd */

	/* The stack's own reorder stays in place. These wrappers only tell
	 * the firmware about the block-ack session the stack just opened.
	 */
	if (ic->ic_ampdu_rx_start != mtk_ampdu_rx_start) {
		((struct mtk_softc*)ic->ic_softc)->sc_ampdu_rx_start
			= ic->ic_ampdu_rx_start;
		((struct mtk_softc*)ic->ic_softc)->sc_ampdu_rx_stop
			= ic->ic_ampdu_rx_stop;
		ic->ic_ampdu_rx_start = mtk_ampdu_rx_start;
		ic->ic_ampdu_rx_stop = mtk_ampdu_rx_stop;
	}

	return vap;
}


static void
mtk_vap_delete(struct ieee80211vap* vap)
{
	struct mtk_vap* mvp = MTK_VAP(vap);

	ieee80211_vap_detach(vap);
	free(mvp, M_80211_VAP);
}


/* Everything from here down is where the hardware work already done beside
 * this driver gets connected. Until it is, each says what was asked of it so
 * the order the stack asks in can be seen.
 */
static void
mtk_parent(struct ieee80211com* ic)
{
	struct mtk_softc* sc = ic->ic_softc;
	int wanted = ic->ic_nrunning > 0;

	/* R5 (MIT): the driver is going away; detach stops the card itself. */
	if (sc->sc_detaching) {
		sc->sc_running = 0;
		return;
	}
	if (wanted == sc->sc_running)
		return;

	MTK_DEBUG(sc, "asked to be %s\n", wanted ? "up" : "down");
	sc->sc_running = wanted;

	if (wanted) {
		sc->sc_draining = 1;
		callout_reset(&sc->sc_poll, hz / 100, mtk_tick, sc);

		/* Not from here. This runs as the stack's parent task, and the
		 * stack waits for that task to finish while holding the very
		 * lock ieee80211_start_all wants. Doing it inline stops the
		 * whole stack, which takes the wired card down with it.
		 */
		sc->sc_startall = 1;
		taskqueue_enqueue(sc->sc_tq, &sc->sc_work);
	} else {
		sc->sc_draining = 0;
		sc->sc_startall = 0;
		callout_stop(&sc->sc_poll);
		MTK_DEBUG(sc, "%u interrupts, %u frames in, %u out,"
			" %u refused\n", sc->sc_interrupts, sc->sc_received,
			sc->sc_sent, sc->sc_refused);
	}
}


/* The stack's scan is the firmware's sweep: one sweep per scan, asked for
 * from our own thread, and the scan ends when the part says the sweep is
 * done (mtk_work, on MTK_MCU_EVENT_SCAN_DONE).
 */
static void
mtk_scan_start(struct ieee80211com* ic)
{
	struct mtk_softc* sc = ic->ic_softc;

	sc->sc_scanning = 1;
	sc->sc_want_scan = 1;
	if (++sc->sc_scan_starts % 10 == 1) {
		MTK_DEBUG(sc, "the stack has begun %u scans and"
			" finished %u\n", sc->sc_scan_starts, sc->sc_scan_ends);
	}
	taskqueue_enqueue(sc->sc_tq, &sc->sc_work);
}


static void
mtk_scan_end(struct ieee80211com* ic)
{
	struct mtk_softc* sc = ic->ic_softc;

	sc->sc_scanning = 0;
	sc->sc_want_scan = 0;
	sc->sc_scan_ends++;

	/* The stack is done with it even if the part is not, as when a scan
	 * is cancelled: tell the part too, or it carries on sweeping while
	 * the stack tries to talk to whatever it picked.
	 */
	if (sc->sc_hwscanning != 0) {
		sc->sc_want_cancel = 1;
		taskqueue_enqueue(sc->sc_tq, &sc->sc_work);
	}
}


/* The stack steps through its channel list even while the firmware does the
 * scanning; those steps mean nothing to the part and must not reach it.
 */
static void
mtk_scan_curchan(struct ieee80211_scan_state* ss, unsigned long maxdwell)
{
}


static void
mtk_scan_mindwell(struct ieee80211_scan_state* ss)
{
}


static void
mtk_set_channel(struct ieee80211com* ic)
{
	struct mtk_softc* sc = ic->ic_softc;

	/* Recorded, not done. During a scan the channel is the sweep's; after
	 * one it is the channel of the network being joined, which is set up
	 * with the rest of that network when the stack moves to it.
	 */
	if ((ic->ic_flags & IEEE80211_F_SCAN) == 0)
		sc->sc_want_channel = ieee80211_chan2ieee(ic, ic->ic_curchan);
}


static void
mtk_updateslot(struct ieee80211com* ic)
{
}


/* The stack calls this whenever the network's WME parameters change - and
 * the first time is the moment it settles on a network to join. Unlike most
 * of its callbacks this one is called without checking it is set
 * (vap_update_wme), so a driver that says it does WME and leaves it unset
 * jumps through a null pointer into the debugger on every join. With no
 * screen to see the debugger on, that looked exactly like the machine
 * freezing, which is how it was reported for a week.
 *
 * The firmware keeps its own default EDCA parameters for now; programming
 * them (MCU SET_EDCA_PARMS, mt7921_mcu_set_tx) can follow.
 */
static int
mtk_wme_update(struct ieee80211com* ic)
{
	return 0;
}


/* Who owns what, which the two ways in differ on and which getting wrong
 * frees kernel memory twice:
 *
 * - A frame we accept is ours, and so is the node reference that came with
 *   it. The frame is copied onto the ring at once, so it is finished with
 *   there and then, and ieee80211_tx_complete gives both back - which is
 *   also what runs the stack's own completion callbacks, the ones its
 *   authentication and association timeouts hang off.
 * - A frame we refuse through ic_transmit is still the stack's: it reads
 *   the node out of it and frees both itself (ieee80211_parent_xmitpkt).
 * - A frame we refuse through ic_raw_xmit is ours to free, but the node is
 *   not: ieee80211_raw_output lets go of it.
 *
 * This driver used to free the frame and the node on every path, which on
 * a full ring meant each probe request of a scan freed its node twice.
 */
/* The stack marks a frame protected and leaves protecting it to the driver
 * (ieee80211_crypto_encap): the security header and, with the cipher done in
 * software as it is here - the part is given no keys - the encryption and
 * its MIC. A frame sent marked but not protected is one the access point
 * throws away, which after the four-way handshake is every frame: the link
 * came up, the network's broadcasts arrived, and nothing we sent did.
 */
static int
mtk_encap(struct ieee80211_node* ni, struct mbuf* m)
{
	const struct ieee80211_frame* wh
		= mtod(m, const struct ieee80211_frame*);

	if ((wh->i_fc[1] & IEEE80211_FC1_PROTECTED) == 0)
		return 0;

	return ieee80211_crypto_encap(ni, m) != NULL ? 0 : ENOBUFS;
}


static int
mtk_transmit(struct ieee80211com* ic, struct mbuf* m)
{
	struct mtk_softc* sc = ic->ic_softc;
	struct ieee80211_node* ni = (struct ieee80211_node*)m->m_pkthdr.rcvif;
	int error = mtk_encap(ni, m);

	if (error == 0)
		error = mtk_send_frame(sc, m);
	if (error != 0) {
		sc->sc_refused++;
		return error;
	}

	sc->sc_sent++;
	ieee80211_tx_complete(ni, m, 0);
	return 0;
}


static int
mtk_raw_xmit(struct ieee80211_node* ni, struct mbuf* m,
	const struct ieee80211_bpf_params* params)
{
	struct mtk_softc* sc = ni->ni_ic->ic_softc;
	int error = mtk_encap(ni, m);

	if (error == 0)
		error = mtk_send_frame(sc, m);
	if (error != 0) {
		sc->sc_refused++;
		m_freem(m);
		return error;
	}

	sc->sc_sent++;
	ieee80211_tx_complete(ni, m, 0);
	return 0;
}


/* A safety net, not the intended path: the rings are known to fill whether
 * or not the card raises a line, so this keeps frames moving while the
 * counters say which of the two actually did the work.
 */
/* Draining, on a thread of its own. */
static void
mtk_rxwork(void* arg, int pending)
{
	struct mtk_softc* sc = arg;

	sc->sc_beat++;

	/* A command waiting for its answer reads the rings itself. */
	if (mtx_trylock(&sc->sc_rxmtx) == 0)
		return;
	mtk_receive(sc);
	mtx_unlock(&sc->sc_rxmtx);
}


/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 * The receive path already holds sc_rxmtx. mtk_sta_ba waits for a reply
 * and takes that lock again, which is not recursive. Remember the change
 * and let mtk_work send it.
 */
static void
mtk_ba_queue(struct mtk_softc* sc, int tid, int winsize, int ssn, int enable)
{
	if (sc->sc_detaching != 0 || tid < 0 || tid > 7)
		return;

	mtx_lock(&sc->sc_bamtx);
	sc->sc_ba[tid].winsize = (uint16_t)winsize;
	sc->sc_ba[tid].ssn = (uint16_t)ssn;
	sc->sc_ba[tid].enable = enable ? 1 : 0;
	sc->sc_ba[tid].pending = 1;
	mtx_unlock(&sc->sc_bamtx);
	if (sc->sc_tq != NULL)
		taskqueue_enqueue(sc->sc_tq, &sc->sc_work);
}


static void
mtk_ba_drain(struct mtk_softc* sc)
{
	struct mtk_ba_job job[8];
	int tid;

	mtx_lock(&sc->sc_bamtx);
	memcpy(job, sc->sc_ba, sizeof(job));
	memset(sc->sc_ba, 0, sizeof(sc->sc_ba));
	mtx_unlock(&sc->sc_bamtx);

	if (sc->sc_detaching != 0 || sc->sc_gone != 0)
		return;
	for (tid = 0; tid < 8; tid++) {
		int error;

		if (job[tid].pending == 0)
			continue;
		error = mtk_sta_ba(sc, MTK_WCID_AP, tid, job[tid].winsize,
			job[tid].ssn, job[tid].enable, 0);
		/* The firmware refused the session. Drop it in the stack too,
		 * or it will reorder frames the part is not keeping.
		 */
		if (error != 0 && job[tid].enable != 0
			&& sc->sc_ampdu_rx_stop != NULL) {
			struct ieee80211vap* vap;
			struct ieee80211_node* ni = NULL;

			/* The station can leave while this thread runs. Hold a
			 * reference taken under the com lock. The reorder buffer
			 * is also touched from the receive thread, which holds
			 * sc_rxmtx, so the stop takes that lock too. No DELBA
			 * is sent: the firmware already refused the session.
			 */
			IEEE80211_LOCK(&sc->sc_ic);
			vap = TAILQ_FIRST(&sc->sc_ic.ic_vaps);
			if (vap != NULL && vap->iv_bss != NULL)
				ni = ieee80211_ref_node(vap->iv_bss);
			IEEE80211_UNLOCK(&sc->sc_ic);
			if (ni != NULL) {
				mtx_lock(&sc->sc_rxmtx);
				sc->sc_ampdu_rx_stop(ni, &ni->ni_rx_ampdu[tid]);
				mtx_unlock(&sc->sc_rxmtx);
				ieee80211_free_node(ni);
			}
		}
	}
}
/* SPDX-SnippetEnd */


/* Our own thread: the one place allowed to wait for the part. */
static void
mtk_work(void* arg, int pending)
{
	struct mtk_softc* sc = arg;
	struct ieee80211com* ic = &sc->sc_ic;

	/* Before anything that can return early. A block-ack reply takes
	 * sc_rxmtx, which the receive path may still hold when it queued us,
	 * so this runs only after that path has dropped the lock.
	 */
	mtk_ba_drain(sc);

	if (sc->sc_startall != 0) {
		sc->sc_startall = 0;

		/* Our address has to exist in the firmware before anything is
		 * done on its behalf, scanning included (mt7921_add_interface).
		 */
		/* Whether answers get through at all once the receive thread
		 * owns the rings: a command known to be answered, asked again.
		 */
		MTK_DEBUG(sc, "asking something with a known answer:"
			" %d\n", mtk_probe_reply(sc));

		if (!sc->sc_dev_added) {
			mtk_keep_awake(sc);
			if (mtk_dev_add(sc, 1) == 0)
				sc->sc_dev_added = 1;
		}

		ieee80211_start_all(ic);
	}

	/* Only after a state change, which is the one place the firmware
	 * might have taken the registers back. It never has, but it is the
	 * right thing to ask before a command and it costs one direct read of
	 * a register that always answers.
	 */
	if (sc->sc_want_awake != 0) {
		sc->sc_want_awake = 0;
		if (mtk_ensure_owned(sc) != 0)
			return;
		mtk_keep_awake(sc);
	}

	if (sc->sc_want_cancel != 0) {
		sc->sc_want_cancel = 0;
		if (sc->sc_hwscanning != 0) {
			mtk_cancel_scan(sc);
			sc->sc_hwscanning = 0;
		}
	}

	/* The sweep is over, one way or another: end the stack's scan, which
	 * is what lets it pick a network. Taking its lock is fine here - this
	 * thread is ours and holds nothing the stack waits on.
	 */
	if (sc->sc_scan_done != 0) {
		struct ieee80211vap* vap = TAILQ_FIRST(&ic->ic_vaps);

		sc->sc_scan_done = 0;
		sc->sc_hwscanning = 0;
		if (sc->sc_scanning != 0 && vap != NULL)
			ieee80211_scan_done(vap);
	}

/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */
	/* A join that never reaches RUN is not left holding the stack. */
	if (sc->sc_join_giveup != 0) {
		struct ieee80211vap* vap = TAILQ_FIRST(&ic->ic_vaps);

		sc->sc_join_giveup = 0;
		sc->sc_joining = 0;
		if (vap != NULL && (vap->iv_state == IEEE80211_S_AUTH
				|| vap->iv_state == IEEE80211_S_ASSOC)) {
			device_printf(sc->sc_dev, "join gave up after %d s;"
				" not connected\n", MTK_JOIN_TIMEOUT);
			ieee80211_new_state(vap, IEEE80211_S_SCAN, 0);
		}
	}
/* SPDX-SnippetEnd */

	if (sc->sc_want_scan != 0 && sc->sc_hwscanning == 0) {
		sc->sc_want_scan = 0;
		if (sc->sc_scanning != 0) {
			if (mtk_hw_scan(sc) == 0) {
				sc->sc_hwscanning = 1;
				sc->sc_hwscan_at = ticks;
			} else {
				device_printf(sc->sc_dev, "the part would not sweep\n");
				sc->sc_scan_done = 1;
				taskqueue_enqueue(sc->sc_tq, &sc->sc_work);
			}
		}
	}
}


static void
mtk_tick(void* arg)
{
	struct mtk_softc* sc = arg;

	/* Draining the rings is cheap and must happen at a steady rate, so it
	 * stays here. It sends no commands and waits for nothing, so it cannot
	 * stall the thread this shares with every other compat driver.
	 *
	 * Commands go to our own thread instead. They were once enqueued from
	 * here every tick, but a task already queued is not queued twice, so
	 * every tick that landed during a nineteen-channel sweep was lost and
	 * the rings overran.
	 */
	taskqueue_enqueue(sc->sc_rxtq, &sc->sc_rxwork);

	/* A sweep the part never reports finished must not leave the stack
	 * scanning for ever.
	 */
	if (sc->sc_hwscanning != 0 && sc->sc_scan_done == 0
		&& (int)(ticks - sc->sc_hwscan_at) > MTK_HW_SCAN_TIMEOUT * hz) {
		device_printf(sc->sc_dev, "the sweep never said it was done\n");
		sc->sc_scan_done = 1;
		taskqueue_enqueue(sc->sc_tq, &sc->sc_work);
	}

/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */
	if (sc->sc_joining != 0 && sc->sc_join_giveup == 0
		&& (int)(ticks - sc->sc_join_at) > MTK_JOIN_TIMEOUT * hz) {
		sc->sc_join_giveup = 1;
		taskqueue_enqueue(sc->sc_tq, &sc->sc_work);
	}

	sc->sc_tick_total++;
	if (sc->sc_received == sc->sc_last_rx_seen
		&& sc->sc_sent == sc->sc_last_tx_seen
		&& sc->sc_hwscanning == 0 && sc->sc_joining == 0) {
		sc->sc_tick_empty++;
		if (sc->sc_idle_ticks < 100)
			sc->sc_idle_ticks++;
	} else {
		sc->sc_last_rx_seen = sc->sc_received;
		sc->sc_last_tx_seen = sc->sc_sent;
		sc->sc_idle_ticks = 0;
	}

	/* R5 (MIT): the counts after a join, see mtk_tx_counters. */
	if (sc->sc_watch_until != 0
		&& (int)(ticks - sc->sc_watch_next) >= 0) {
		mtk_tx_counters(sc, "join");
		sc->sc_watch_next = ticks + 5 * hz;
		if ((int)(ticks - sc->sc_watch_until) >= 0)
			sc->sc_watch_until = 0;
	}

	if (sc->sc_tick_total % 3000 == 0) {
		MTK_DEBUG(sc, "rx tick stats: total %u empty %u rx %u intr %u\n",
			sc->sc_tick_total, sc->sc_tick_empty, sc->sc_received,
			sc->sc_interrupts);
	}

	/* Back off from 10 ms to 50 ms when idle with no RX/TX and no scan/join;
	 * mtk_intr() resets sc_idle_ticks and drains immediately on traffic. */
	int next_ticks = (sc->sc_idle_ticks >= 20) ? (hz / 20) : (hz / 100);
	callout_reset(&sc->sc_poll, next_ticks, mtk_tick, sc);
/* SPDX-SnippetEnd */
}


/* The card says when it has something. Everything it has is taken at once,
 * because leaving any of it is how a ring stops moving.
 */
static void
mtk_intr(void* arg)
{
	struct mtk_softc* sc = arg;
	uint32_t status;

	status = mtk_read(sc, MTK_WFDMA0_HOST_INT_STA);
	if (status == 0)
		return;

	if (sc->sc_interrupts++ == 0)
		device_printf(sc->sc_dev, "the card is talking to us (%#x)\n", status);

	sc->sc_idle_ticks = 0;
	mtk_write(sc, MTK_WFDMA0_HOST_INT_STA, status);

	/* One reader at a time: a command waiting for its answer drains the
	 * rings itself, and so does the receive thread.
	 */
	if (mtx_trylock(&sc->sc_rxmtx) == 0)
		return;
	mtk_receive(sc);
	mtx_unlock(&sc->sc_rxmtx);
}


/* Whether to take the card during boot. By default yes, like any driver.
 * The driver settings can say otherwise:
 *
 *   attach_at_boot false        leave the card alone for the first two
 *                               minutes; `rescan mt7922wifi` brings it in
 *   attach_at_boot_until <time> attach during boot only until that time
 *                               (seconds since 1970), and not after it
 *
 * The second is for trying boot-time attachment where nothing but the power
 * switch can reach the machine: if the boot never finishes, the first boot
 * after the deadline leaves the card alone and comes up.
 */
static int
mtk_boot_allowed(void)
{
	void* settings;
	bool allowed = true;

	if (ticks >= 120 * hz)
		return 1;

	settings = load_driver_settings("mt7922wifi");
	if (settings != NULL) {
		const char* until;

		allowed = get_driver_boolean_parameter(settings, "attach_at_boot",
			true, true);
		until = get_driver_parameter(settings, "attach_at_boot_until", NULL,
			NULL);
		if (allowed && until != NULL) {
			uint64_t deadline = 0;

			for (; *until >= '0' && *until <= '9'; until++)
				deadline = deadline * 10 + (*until - '0');
			if ((uint64_t)real_time_clock() >= deadline)
				allowed = false;
		}
		unload_driver_settings(settings);
	}

	return allowed;
}


static int
mtk_probe(device_t dev)
{
	const struct mtk_part* part;

	if (!mtk_boot_allowed()) {
		device_printf(dev, "not attaching during boot; `rescan mt7922wifi`"
			" once it is up\n");
		return ENXIO;
	}

	for (part = mtk_parts; part->name != NULL; part++) {
		if (pci_get_vendor(dev) == part->vendor
			&& pci_get_device(dev) == part->device) {
			device_set_desc(dev, part->name);
			return BUS_PROBE_DEFAULT;
		}
	}

	return ENXIO;
}


/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */
static int
mtk_ioctl(struct ieee80211com* ic, u_long cmd, void* data)
{
	struct mtk_softc* sc = ic->ic_softc;
	struct ieee80211_haiku_tx_rate* rate = data;

	if (cmd == IEEE80211_IOC_HAIKU_IGTK
		|| cmd == IEEE80211_IOC_HAIKU_IGTK_PN) {
		const struct ieee80211_haiku_igtk* g = data;
		uint64_t ipn = 0;

		if (cmd == IEEE80211_IOC_HAIKU_IGTK_PN) {
			const struct ieee80211_haiku_igtk_pn* pn = data;

			if (pn == NULL)
				return EINVAL;
			g = (const struct ieee80211_haiku_igtk*)pn;
			ipn = pn->i_ipn;
		}
		if (g == NULL || g->i_keylen != 16
			|| (g->i_keyix != 4 && g->i_keyix != 5))
			return EINVAL;
		memcpy(sc->sc_igtk, g->i_key, 16);
		sc->sc_igtk_id = g->i_keyix;
		sc->sc_igtk_len = 16;
		sc->sc_igtk_ipn = ipn;
		return mtk_sta_igtk(sc);
	}

	if (cmd == IEEE80211_IOC_HAIKU_LINK) {
		struct ieee80211_haiku_link* link = data;
		struct ieee80211vap* vap;
		struct ieee80211_node* ni;
		struct ieee80211_channel* channel;

		if (link == NULL)
			return EINVAL;
		memset(link, 0, sizeof(*link));
		vap = TAILQ_FIRST(&ic->ic_vaps);
		if (vap == NULL || (vap->iv_state != IEEE80211_S_RUN
			&& vap->iv_state != IEEE80211_S_SLEEP))
			return 0;
		ni = vap != NULL ? vap->iv_bss : NULL;
		/* net80211 marks the node from the access point's beacon, also
		 * when this driver keeps the mode off. Only a mode that is on here
		 * counts; else the rate the firmware reported decides.
		 */
		if (ni != NULL && mtk_he_on(sc)
			&& (ni->ni_flags & IEEE80211_NODE_HE) != 0)
			link->i_standard = 6;
		else if (ni != NULL && mtk_ht_on(sc)
			&& (ni->ni_flags & IEEE80211_NODE_VHT) != 0)
			link->i_standard = 5;
		else if (ni != NULL && mtk_ht_on(sc)
			&& (ni->ni_flags & IEEE80211_NODE_HT) != 0)
			link->i_standard = 4;
		else if (sc->sc_tx_mode == 4)
			link->i_standard = 6;
		else if (sc->sc_tx_mode == 3)
			link->i_standard = 5;
		else if (sc->sc_tx_mode == 2)
			link->i_standard = 4;
		link->i_width = sc->sc_tx_width;
		channel = ni != NULL ? ni->ni_chan : NULL;
		if (link->i_width == 0 && channel != NULL
			&& channel != IEEE80211_CHAN_ANYC) {
			if (IEEE80211_IS_CHAN_VHT160(channel))
				link->i_width = 160;
			else if (IEEE80211_IS_CHAN_VHT80(channel))
				link->i_width = 80;
			else if (IEEE80211_IS_CHAN_HT40(channel)
				|| IEEE80211_IS_CHAN_VHT40(channel))
				link->i_width = 40;
			else if ((channel->ic_flags & IEEE80211_CHAN_HT) != 0
				|| (channel->ic_flags & IEEE80211_CHAN_VHT) != 0)
				link->i_width = 20;
		}
		link->i_streams = sc->sc_tx_nss;
		return 0;
	}

	if (cmd != IEEE80211_IOC_HAIKU_TX_RATE || rate == NULL)
		return ENOTTY;

	memset(rate, 0, sizeof(*rate));
	rate->i_kbps = sc->sc_tx_kbps;
	rate->i_mode = sc->sc_tx_mode;
	rate->i_mcs = sc->sc_tx_mcs;
	rate->i_nss = sc->sc_tx_nss;
	rate->i_width = sc->sc_tx_width;
	rate->i_guard_interval = sc->sc_tx_kbps != 0 ? 8 : 0;
	return 0;
}
/* SPDX-SnippetEnd */


static int
mtk_attach(device_t dev)
{
	struct mtk_softc* sc = device_get_softc(dev);
	struct ieee80211com* ic = &sc->sc_ic;
	int error, rid;

	sc->sc_dev = dev;
/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */
	for (const struct mtk_part* part = mtk_parts; part->name != NULL; part++) {
		if (pci_get_vendor(dev) == part->vendor
			&& pci_get_device(dev) == part->device) {
			sc->sc_patch_name = part->patch;
			sc->sc_ram_name = part->ram;
			break;
		}
	}
	if (sc->sc_patch_name == NULL)
		return ENXIO;
	device_printf(dev, "firmware %s, %s\n", sc->sc_patch_name,
		sc->sc_ram_name);
/* SPDX-SnippetEnd */
	mtx_init(&sc->sc_cmdmtx, "mtk commands", MTX_NETWORK_LOCK, MTX_DEF);
	mtx_init(&sc->sc_txmtx, "mtk transmit", MTX_NETWORK_LOCK, MTX_DEF);
	mtx_init(&sc->sc_rxmtx, "mtk receive", MTX_NETWORK_LOCK, MTX_DEF);
	mtx_init(&sc->sc_bamtx, "mtk block ack", MTX_NETWORK_LOCK, MTX_DEF);
	callout_init(&sc->sc_poll, 1);
	sc->sc_tq = taskqueue_create_fast("mtk_taskq", M_NOWAIT,
		taskqueue_thread_enqueue, &sc->sc_tq);
	taskqueue_start_threads(&sc->sc_tq, 1, PI_NET, "%s taskq",
		device_get_nameunit(dev));
	TASK_INIT(&sc->sc_work, 0, mtk_work, sc);

	sc->sc_rxtq = taskqueue_create_fast("mtk_rxq", M_NOWAIT,
		taskqueue_thread_enqueue, &sc->sc_rxtq);
	taskqueue_start_threads(&sc->sc_rxtq, 1, PI_NET, "%s rxq",
		device_get_nameunit(dev));
	TASK_INIT(&sc->sc_rxwork, 0, mtk_rxwork, sc);
	mtx_init(&sc->sc_mtx, device_get_nameunit(dev), MTX_NETWORK_LOCK,
		MTX_DEF);

	/* A device nobody has claimed is left switched off. */
	pci_enable_busmaster(dev);

	rid = PCIR_BAR(0);
	sc->sc_mem = bus_alloc_resource_any(dev, SYS_RES_MEMORY, &rid,
		RF_ACTIVE);
	if (sc->sc_mem == NULL) {
		device_printf(dev, "cannot reach the card's registers\n");
		error = ENXIO;
		goto fail;
	}

	/* Wi-Fi 4, 5 and 6 are on by default since 1 Dec 2026 (owner, after
	 * stick 56 joined a Wi-Fi 6 router with "he on"; issue #4668).
	 * "ht_vht false" or "he false" in the mt7922wifi settings turns one off. */
	sc->sc_ht_vht = 1;
	sc->sc_he = 1;
	{
		void* settings = load_driver_settings("mt7922wifi");

		if (settings != NULL) {
			sc->sc_debug = get_driver_boolean_parameter(settings, "debug",
				false, true);
			/* An absent key leaves HT, VHT and HE on. */
			sc->sc_ht_vht = get_driver_boolean_parameter(settings,
				"ht_vht", true, true) ? 1 : 0;
			sc->sc_he = get_driver_boolean_parameter(settings,
				"he", true, true) ? 1 : 0;
			unload_driver_settings(settings);
		}
	}

	sc->sc_st = rman_get_bustag(sc->sc_mem);
	sc->sc_sh = rman_get_bushandle(sc->sc_mem);

	/* Nothing may be read through the window until the registers are ours;
	 * reading one before that does not return at all.
	 */
	error = mtk_take_ownership(sc);
	if (error != 0)
		goto fail;

	sc->sc_chipid = mtk_read(sc, MTK_HW_CHIPID) & 0xffff;
	sc->sc_rev = mtk_read(sc, MTK_HW_REV);

	device_printf(dev, "MT%04x, revision %#x\n", sc->sc_chipid,
		sc->sc_rev & 0xff);

	/* Start the Wi-Fi half from its reset, as Linux does at every probe
	 * (mt792x_wfsys_reset): the card is powered in standby, so whatever
	 * the last boot left running in it is still running now. This does
	 * not disturb the Bluetooth half.
	 */
	error = mtk_wfsys_reset(sc);
	if (error != 0)
		goto fail;

	/* Until the firmware says what address this radio answers to, one is
	 * made up from the part itself, marked as locally chosen. The real one
	 * replaces it below.
	 */
	sc->sc_macaddr[0] = 0x02;
	sc->sc_macaddr[1] = 0x00;
	sc->sc_macaddr[2] = (sc->sc_chipid >> 8) & 0xff;
	sc->sc_macaddr[3] = sc->sc_chipid & 0xff;
	sc->sc_macaddr[4] = (sc->sc_rev >> 8) & 0xff;
	sc->sc_macaddr[5] = sc->sc_rev & 0xff;

	ic->ic_softc = sc;
	ic->ic_name = device_get_nameunit(dev);
	ic->ic_opmode = IEEE80211_M_STA;
	ic->ic_phytype = IEEE80211_T_OFDM;

	ic->ic_caps = IEEE80211_C_STA
		| IEEE80211_C_SHPREAMBLE
		| IEEE80211_C_SHSLOT
		| IEEE80211_C_WPA
		| IEEE80211_C_WME
		| IEEE80211_C_MFP;

	IEEE80211_ADDR_COPY(ic->ic_macaddr, sc->sc_macaddr);

	/* The card's own report has to exist before the stack is attached.
	 * ifattach reads the channel list and the HT and VHT capability.
	 * Building those afterwards leaves 11a/b/g only, and a channel
	 * pointer into an array that was then rebuilt.
	 */
	error = mtk_dma_setup(sc);
	if (error != 0)
		goto fail;

	error = mtk_firmware_start(sc);
	if (error != 0)
		goto fail;

	ic->ic_getradiocaps = mtk_getradiocaps;
	mtk_apply_phy(sc);
	IEEE80211_ADDR_COPY(ic->ic_macaddr, sc->sc_macaddr);

	ieee80211_ifattach(ic);
	sc->sc_stack = 1;
	ic->ic_scan_start = mtk_scan_start;
	ic->ic_scan_end = mtk_scan_end;
	ic->ic_set_channel = mtk_set_channel;
	ic->ic_scan_curchan = mtk_scan_curchan;
	ic->ic_scan_mindwell = mtk_scan_mindwell;
	ic->ic_updateslot = mtk_updateslot;
	ic->ic_wme.wme_update = mtk_wme_update;
	ic->ic_raw_xmit = mtk_raw_xmit;
	ic->ic_transmit = mtk_transmit;
	ic->ic_parent = mtk_parent;
	ic->ic_vap_create = mtk_vap_create;
	ic->ic_vap_delete = mtk_vap_delete;
	ic->ic_ioctl = mtk_ioctl;

	error = mtk_radio_init(sc);
	if (error != 0)
		goto fail;

	/* Our address, told to the firmware while nothing else is using the
	 * rings - the way the native driver did it, where it was answered.
	 */
	mtk_keep_awake(sc);
	if (mtk_dev_add(sc, 1) == 0)
		sc->sc_dev_added = 1;

	/* Now that the card will say when it has something, listen for it. */
	rid = 0;
	sc->sc_irq = bus_alloc_resource_any(dev, SYS_RES_IRQ, &rid,
		RF_ACTIVE | RF_SHAREABLE);
	if (sc->sc_irq == NULL) {
		device_printf(dev, "the card has no way to get our attention\n");
		error = ENXIO;
		goto fail;
	}

	error = bus_setup_intr(dev, sc->sc_irq, INTR_TYPE_NET | INTR_MPSAFE,
		NULL, mtk_intr, sc, &sc->sc_ih);
	if (error != 0) {
		device_printf(dev, "cannot listen for it: %d\n", error);
		goto fail;
	}

	IEEE80211_ADDR_COPY(ic->ic_macaddr, sc->sc_macaddr);

	device_printf(dev, "attached to the wireless stack\n");

	/* Next: the transfer rings and the firmware, behind these. */
	return 0;

fail:
	if (sc->sc_mem != NULL) {
		bus_release_resource(dev, SYS_RES_MEMORY, PCIR_BAR(0), sc->sc_mem);
		sc->sc_mem = NULL;
	}
	mtx_destroy(&sc->sc_cmdmtx);
	mtx_destroy(&sc->sc_txmtx);
	mtx_destroy(&sc->sc_rxmtx);
	mtx_destroy(&sc->sc_bamtx);
	mtx_destroy(&sc->sc_mtx);
	return error;
}


static int
mtk_detach(device_t dev)
{
	struct mtk_softc* sc = device_get_softc(dev);

	/* R5 (MIT): from here the stack's tasks leave the card alone. */
	sc->sc_stack = 0;
	sc->sc_detaching = 1;

	if (sc->sc_ic.ic_softc == sc)
		ieee80211_ifdetach(&sc->sc_ic);

	callout_drain(&sc->sc_poll);
	if (sc->sc_tq != NULL) {
		taskqueue_drain(sc->sc_tq, &sc->sc_work);
		taskqueue_free(sc->sc_tq);
		sc->sc_tq = NULL;
	}
	if (sc->sc_rxtq != NULL) {
		taskqueue_drain(sc->sc_rxtq, &sc->sc_rxwork);
		taskqueue_free(sc->sc_rxtq);
		sc->sc_rxtq = NULL;
	}

	if (sc->sc_ih != NULL) {
		bus_teardown_intr(dev, sc->sc_irq, sc->sc_ih);
		sc->sc_ih = NULL;
	}
	if (sc->sc_irq != NULL) {
		bus_release_resource(dev, SYS_RES_IRQ, 0, sc->sc_irq);
		sc->sc_irq = NULL;
	}

	mtk_dma_teardown(sc);

	if (sc->sc_mem != NULL) {
		mtk_release_ownership(sc);
		/* R5 (MIT): a task the stack still runs must not reach the window. */
		sc->sc_gone = 1;
		bus_release_resource(dev, SYS_RES_MEMORY, PCIR_BAR(0), sc->sc_mem);
		sc->sc_mem = NULL;
	}

	mtx_destroy(&sc->sc_cmdmtx);
	mtx_destroy(&sc->sc_txmtx);
	mtx_destroy(&sc->sc_rxmtx);
	mtx_destroy(&sc->sc_bamtx);
	mtx_destroy(&sc->sc_mtx);
	return 0;
}


static device_method_t mtk_methods[] = {
	DEVMETHOD(device_probe,		mtk_probe),
	DEVMETHOD(device_attach,	mtk_attach),
	DEVMETHOD(device_detach,	mtk_detach),

	DEVMETHOD_END
};

static driver_t mtk_driver = {
	"mtk",
	mtk_methods,
	sizeof(struct mtk_softc)
};

DRIVER_MODULE(mtk, pci, mtk_driver, NULL, NULL);
