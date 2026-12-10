/*
 * Frames of our own, out and in.
 *
 * A frame does not travel on the ring. What travels is a sixty-four byte
 * description of it - half telling the radio how to send it, half saying
 * where it is - and the card fetches the frame from the address that
 * description carries.
 *
 * Coming the other way, every frame arrives behind a description of itself
 * whose length depends on which parts it chose to include, so where the frame
 * proper begins has to be worked out rather than assumed.
 *
 * Distributed under the terms of the MIT License.
 */

#include <sys/param.h>
#include <sys/systm.h>
#include <sys/bus.h>
#include <sys/kernel.h>
#include <sys/lock.h>
#include <sys/malloc.h>
#include <sys/mbuf.h>
#include <sys/mutex.h>
#include <sys/rman.h>
#include <sys/socket.h>

#include <machine/bus.h>

#include <net/if.h>
#include <net/if_var.h>
#include <net/if_media.h>

#include <net80211/ieee80211_var.h>
#include <net80211/ieee80211_proto.h>

#include "if_mtkvar.h"


static uint32_t
mtk_rd32(const uint8_t* from)
{
	return from[0] | ((uint32_t)from[1] << 8) | ((uint32_t)from[2] << 16)
		| ((uint32_t)from[3] << 24);
}


static void
mtk_wr32(uint8_t* where, uint32_t value)
{
	where[0] = value & 0xff;
	where[1] = (value >> 8) & 0xff;
	where[2] = (value >> 16) & 0xff;
	where[3] = (value >> 24) & 0xff;
}


/* The rate a frame with no rate history goes at: the lowest the band has,
 * as Linux picks for this family (mt76_connac2_mac_tx_rate_val, the first
 * basic rate) - CCK 1 Mbit/s low, OFDM 6 Mbit/s high.
 */
static uint32_t
mtk_fixed_rate(struct mtk_softc* sc)
{
	struct ieee80211com* ic = &sc->sc_ic;

	if (ic->ic_curchan != NULL && IEEE80211_IS_CHAN_5GHZ(ic->ic_curchan))
		return (MTK_PHY_TYPE_OFDM << MTK_TX_RATE_MODE_SHIFT) | 11;

	return (MTK_PHY_TYPE_CCK << MTK_TX_RATE_MODE_SHIFT) | 0;
}


/* Which station entry a frame goes out through: the access point's, once the
 * firmware has a record of it and the frame is addressed to it, and our own
 * interface's for everything else (mt792x_tx).
 */
static uint16_t
mtk_tx_wcid(struct mtk_softc* sc, const struct ieee80211_frame* frame)
{
	if (sc->sc_ap_added
		&& IEEE80211_ADDR_EQ(frame->i_addr1, sc->sc_ap_bssid))
		return MTK_WCID_AP;

	return sc->sc_dev_added ? MTK_WCID_OWN : MTK_WCID_GLOBAL;
}


/* The description that goes ahead of a frame, as mt76_connac2_mac_write_txwi
 * writes it for an 802.11 frame with no hardware key:
 *
 * - management and control frames on the ALTX0 queue, data on the queue of
 *   its access category (numbered the part's way, not the stack's);
 * - the header's own length and the frame's own type, not a management
 *   frame's regardless;
 * - addressed to the station entry the frame is for, from our own address;
 * - a fixed rate for all but data to the access point, whose rate the
 *   firmware chooses from the rates in the station record it was given.
 */
/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 * Stick 54: after a join that followed a Disconnect, the access point
 * acknowledged every frame and DHCP still got no answer. One line per frame
 * for the first few large data frames each way: addresses, sequence number,
 * whether it is protected, and the CCMP key id and packet number from its
 * header. No payload.
 */
static void
mtk_log_frame(struct mtk_softc* sc, const char* way, const uint8_t* wh,
	size_t length, uint32_t wcid, uint32_t txd2, uint32_t pid)
{
	size_t header = ieee80211_anyhdrsize(__DECONST(void*, wh));
	int protect = (wh[1] & IEEE80211_FC1_PROTECTED) != 0;
	const uint8_t* iv = wh + header;
	uint16_t seq = (uint16_t)((wh[22] | (wh[23] << 8)) >> 4);
	unsigned long long pn = 0;

	if (protect && length >= header + 8) {
		pn = (unsigned long long)iv[0] | ((unsigned long long)iv[1] << 8)
			| ((unsigned long long)iv[4] << 16)
			| ((unsigned long long)iv[5] << 24)
			| ((unsigned long long)iv[6] << 32)
			| ((unsigned long long)iv[7] << 40);
	}
	device_printf(sc->sc_dev, "%s frame: fc %02x%02x, %zu bytes, seq %u,"
		" addr1 %02x:%02x:%02x:%02x:%02x:%02x"
		" addr2 %02x:%02x:%02x:%02x:%02x:%02x"
		" addr3 %02x:%02x:%02x:%02x:%02x:%02x, %s key id %d pn %llu,"
		" station %u, txd2 %#x, pid %#x\n", way, wh[0], wh[1], length, seq,
		wh[4], wh[5], wh[6], wh[7], wh[8], wh[9],
		wh[10], wh[11], wh[12], wh[13], wh[14], wh[15],
		wh[16], wh[17], wh[18], wh[19], wh[20], wh[21],
		protect ? "protected," : "open,",
		protect && length >= header + 4 ? iv[3] >> 6 : -1, pn,
		(unsigned)wcid, (unsigned)txd2, (unsigned)pid);
}
/* SPDX-SnippetEnd */


static void
mtk_write_txd(struct mtk_softc* sc, uint8_t* txd,
	const struct ieee80211_frame* frame, size_t length, int ac)
{
	uint8_t type = (frame->i_fc[0] & IEEE80211_FC0_TYPE_MASK)
		>> IEEE80211_FC0_TYPE_SHIFT;
	uint8_t subtype = (frame->i_fc[0] & IEEE80211_FC0_SUBTYPE_MASK)
		>> IEEE80211_FC0_SUBTYPE_SHIFT;
	int multicast = IEEE80211_IS_MULTICAST(frame->i_addr1);
	int data = type == (IEEE80211_FC0_TYPE_DATA >> IEEE80211_FC0_TYPE_SHIFT);
	uint32_t queue, headerLength, tid = 0;
	int fixed;

	/* The part's queues by access category: background, best effort,
	 * video, voice - not the stack's order, which starts at best effort.
	 */
	static const uint8_t lmac[4] = {
		[WME_AC_BE] = 1, [WME_AC_BK] = 0, [WME_AC_VI] = 2, [WME_AC_VO] = 3
	};

	headerLength = ieee80211_anyhdrsize(frame);
	if (data) {
		if (ac < 0 || ac > 3)
			ac = WME_AC_BE;
		queue = MTK_LMAC_AC00 + lmac[ac];
		if (IEEE80211_QOS_HAS_SEQ(frame)) {
			const uint8_t* qos = ieee80211_getqos(__DECONST(void*, frame));
			tid = qos[0] & IEEE80211_QOS_TID;
		}
	} else
		queue = MTK_LMAC_ALTX0;

	mtk_wr32(txd, ((uint32_t)queue << 25)
		| ((uint32_t)MTK_TX_TYPE_CT << 23)
		| (uint32_t)(length + MTK_TXD_HEADER));
	mtk_wr32(txd + 4, MTK_TXD1_LONG_FORMAT
		| ((uint32_t)sc->sc_omac << 24)
		| ((tid & 0x7) << 20)
		| ((uint32_t)MTK_HDR_FORMAT_802_11 << 16)
		| (((headerLength / 2) & 0x1f) << 11)
		| (mtk_tx_wcid(sc, frame) & 0x3ff));

	/* Management, control, group frames and the 4-way handshake at a
	 * fixed basic rate. EAPOL is ethertype 0x888E behind the LLC header.
	 * There is no transmit block-ack session, so every frame tells the
	 * firmware not to wait for one. A later session must clear that bit
	 * only for frames that belong to it.
	 */
	fixed = !data || multicast;
	if (data && length >= headerLength + 8) {
		const uint8_t* llc = (const uint8_t*)frame + headerLength;

		if (llc[0] == 0xaa && llc[1] == 0xaa && llc[2] == 0x03
			&& llc[6] == 0x88 && llc[7] == 0x8e)
			fixed = 1;
	}
	mtk_wr32(txd + 8, (fixed ? MTK_TXD2_FIX_RATE | MTK_TXD2_HTC_VLD : 0)
		| (multicast ? MTK_TXD2_MULTICAST : 0)
		| ((uint32_t)(type & 0x3) << 4) | (subtype & 0xf));
	mtk_wr32(txd + 12, MTK_TXD3_BA_DISABLE | ((uint32_t)15 << 11));
	if (fixed)
		mtk_wr32(txd + 24, MTK_TXD6_FIXED_BW | (mtk_fixed_rate(sc) << 16));
	/* R5 (MIT): a status for every data frame to the access point, as
	 * mt76 asks for frames it tracks, so the log can say whether the
	 * access point acknowledged them (mtk_note_txs).
	 */
	if (data && !multicast && mtk_tx_wcid(sc, frame) == MTK_WCID_AP) {
		uint32_t pid = MTK_TXS_PID_AP;

		/* The first three frames the size of a DHCP message after a
		 * join get a pid of their own, so their status is logged too.
		 */
		if (length >= 300 && sc->sc_txlog_left > 0) {
			pid += (uint32_t)(4 - sc->sc_txlog_left);
			sc->sc_txlog_left--;
			mtk_log_frame(sc, "tx", (const uint8_t*)frame, length,
				mtk_tx_wcid(sc, frame), mtk_rd32(txd + 8), pid);
		}
		mtk_wr32(txd + 20, MTK_TXD5_TX_STATUS_HOST | pid);
	}
	mtk_wr32(txd + 28, ((uint32_t)(type & 0x3) << 20)
		| ((uint32_t)(subtype & 0xf) << 16));
}


/* Hand one frame to the card. The description is built in the slot that
 * matches where we are on the ring, so nothing is overwritten while the card
 * is still reading it.
 */
static int mtk_send_frame_locked(struct mtk_softc*, struct mbuf*);


int
mtk_send_frame(struct mtk_softc* sc, struct mbuf* m)
{
	int error;

	mtx_lock(&sc->sc_txmtx);
	error = mtk_send_frame_locked(sc, m);
	mtx_unlock(&sc->sc_txmtx);

	return error;
}


static int
mtk_send_frame_locked(struct mtk_softc* sc, struct mbuf* m)
{
	struct mtk_ring* ring = &sc->sc_txq;
	struct ieee80211_frame* frame;
	uint8_t* slot;
	uint8_t* where;
	bus_addr_t slotPhysical;
	uint32_t* desc;
	uint16_t next, token;
	size_t length = m->m_pkthdr.len;

	if (length < MTK_MGMT_HEADER || length > MTK_TXBUF_SIZE - MTK_TXD_SIZE)
		return EINVAL;

	/* The slot must be empty, not just its descriptor fetched. A frame
	 * whose report never comes is given up on after a second, so a lost
	 * report costs a slot for a while rather than the ring for ever.
	 */
	if (sc->sc_txbusy[ring->head] != 0) {
		if ((int)(ticks - sc->sc_txbusy[ring->head]) < hz) {
			sc->sc_txfull++;
/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */
			if (sc->sc_txfull == 1 || (sc->sc_txfull % 256) == 0) {
				device_printf(sc->sc_dev, "tx slot %u busy (full %u, stale %u,"
					" sent %u, done %u, head %u, tail %u, dma %u)\n",
					ring->head, sc->sc_txfull, sc->sc_txstale,
					sc->sc_sent, sc->sc_txdone, ring->head, ring->tail,
					mtk_read(sc, ring->regs + MTK_RING_DMA_INDEX));
			}
/* SPDX-SnippetEnd */
			return ENOBUFS;
		}
		sc->sc_txstale++;
/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */
		if (sc->sc_txstale == 1 || (sc->sc_txstale % 64) == 0) {
			device_printf(sc->sc_dev, "tx slot %u timed out without TX_FREE"
				" (stale %u, full %u, sent %u, done %u)\n",
				ring->head, sc->sc_txstale, sc->sc_txfull,
				sc->sc_sent, sc->sc_txdone);
		}
/* SPDX-SnippetEnd */
		sc->sc_txbusy[ring->head] = 0;
	}

	next = (ring->head + 1) % ring->count;
	if (next == ring->tail) {
		/* Let the card catch up before deciding the ring is full. */
		uint32_t at = mtk_read(sc, ring->regs + MTK_RING_DMA_INDEX);
		if (at < ring->count)
			ring->tail = at;
		if (next == ring->tail) {
/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */
			sc->sc_txfull++;
			if (sc->sc_txfull == 1 || (sc->sc_txfull % 256) == 0) {
				device_printf(sc->sc_dev, "tx ring full (head %u, tail %u,"
					" dma %u, sent %u, done %u)\n",
					ring->head, ring->tail, at, sc->sc_sent, sc->sc_txdone);
			}
/* SPDX-SnippetEnd */
			return ENOBUFS;
		}
	}

	slot = (uint8_t*)sc->sc_txbuf.addr + (size_t)ring->head * MTK_TXBUF_SIZE;
	slotPhysical = sc->sc_txbuf.paddr + (bus_addr_t)ring->head * MTK_TXBUF_SIZE;

	m_copydata(m, 0, length, (caddr_t)(slot + MTK_TXD_SIZE));
	frame = (struct ieee80211_frame*)(slot + MTK_TXD_SIZE);

	memset(slot, 0, MTK_TXD_SIZE);
	mtk_write_txd(sc, slot, frame, length, M_WME_GETAC(m));

	/* And where the frame is: immediately behind its description. */
	where = slot + MTK_TXD_HEADER;
	memset(where, 0, MTK_TXD_HEADER);

	/* The token is the slot, which makes it unique among the frames the
	 * part has: a slot is not used again until its token comes back.
	 */
	token = ring->head;
	where[0] = token & 0xff;
	where[1] = (token >> 8) | 0x80;
	sc->sc_txbusy[ring->head] = ticks != 0 ? ticks : 1;

	mtk_wr32(where + 8, (uint32_t)(slotPhysical + MTK_TXD_SIZE));
	where[12] = length & 0xff;
	where[13] = (length >> 8) | 0x80;

	desc = (uint32_t*)ring->desc.addr;
	desc[ring->head * 4 + 0] = (uint32_t)slotPhysical;
	desc[ring->head * 4 + 2] = 0;
	desc[ring->head * 4 + 3] = 0;
	wmb();
	desc[ring->head * 4 + 1] = ((uint32_t)MTK_TXD_SIZE << MTK_DMA_CTL_LEN_SHIFT)
		| MTK_DMA_CTL_LAST_SEC0;

	ring->head = next;
	wmb();
	mtk_write(sc, ring->regs + MTK_RING_CPU_INDEX, ring->head);

	return 0;
}


/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 * A transmit-status record is eight words. The rate is the low 14 bits of
 * the first. A record that was not acknowledged is ignored.
 */
static uint32_t
mtk_legacy_kbps(int mode, int index)
{
	static const uint32_t cck[4] = { 1000, 2000, 5500, 11000 };
	static const struct {
		uint8_t index;
		uint16_t kbps;
	} ofdm[] = {
		{ 11, 6000 }, { 15, 9000 }, { 10, 12000 }, { 14, 18000 },
		{ 9, 24000 }, { 13, 36000 }, { 8, 48000 }, { 12, 54000 },
	};
	size_t i;

	if (mode == 0) {
		if (index < 0 || index > 3)
			return 0;
		return cck[index];
	}
	for (i = 0; i < sizeof(ofdm) / sizeof(ofdm[0]); i++) {
		if (ofdm[i].index == index)
			return ofdm[i].kbps;
	}
	return 0;
}


static uint32_t
mtk_ht_kbps(int mcs, int width)
{
	static const uint32_t ht20[8] = {
		6500, 13000, 19500, 26000, 39000, 52000, 58500, 65000
	};
	static const uint32_t ht40[8] = {
		13500, 27000, 40500, 54000, 81000, 108000, 121500, 135000
	};

	if (mcs < 0 || mcs > 7)
		return 0;
	return width >= 40 ? ht40[mcs] : ht20[mcs];
}


/* One stream, 0.8 µs guard. Used only to report the last transmit rate. */
static uint32_t
mtk_he_kbps(int mcs, int width)
{
	static const uint32_t he20[12] = {
		8600, 17200, 25800, 34400, 51600, 68800,
		77400, 86000, 103200, 114700, 129000, 143400
	};
	static const uint32_t he40[12] = {
		17200, 34400, 51600, 68800, 103200, 137600,
		154900, 172100, 206500, 229400, 258100, 286800
	};
	static const uint32_t he80[12] = {
		36000, 72100, 108100, 144100, 216200, 288200,
		324300, 360300, 432400, 480400, 540400, 600500
	};

	if (mcs < 0 || mcs > 11)
		return 0;
	if (width >= 80)
		return he80[mcs];
	if (width >= 40)
		return he40[mcs];
	return he20[mcs];
}


static uint32_t
mtk_vht_kbps(int mcs, int width)
{
	static const uint32_t vht20[10] = {
		6500, 13000, 19500, 26000, 39000, 52000, 58500, 65000, 78000, 0
	};
	static const uint32_t vht40[10] = {
		13500, 27000, 40500, 54000, 81000, 108000, 121500, 135000,
		162000, 180000
	};
	static const uint32_t vht80[10] = {
		29300, 58500, 87800, 117000, 175500, 234000, 263300, 292500,
		351000, 390000
	};

	if (mcs < 0 || mcs > 9)
		return 0;
	if (width >= 80)
		return vht80[mcs];
	if (width >= 40)
		return vht40[mcs];
	return vht20[mcs];
}


static void
mtk_note_txs(struct mtk_softc* sc, const uint8_t* data, size_t got)
{
	size_t at;

	for (at = 8; at + 32 <= got; at += 32) {
		uint32_t word = mtk_rd32(data + at);
		uint32_t rate, mode, index, nss, kbps;
		int width, kit;

		/* R5 (MIT): acknowledged or not, for the frames to the access
		 * point (MT_TXS2_WCID, MT_TXS3_PID).
		 */
		uint32_t pid = mtk_rd32(data + at + 12) >> 24;

		if (((mtk_rd32(data + at + 8) >> 16) & 0x3ff) == MTK_WCID_AP
			&& (pid & ~3u) == MTK_TXS_PID_AP) {
			if (pid != MTK_TXS_PID_AP) {
				device_printf(sc->sc_dev, "tx status of pid %#x: %s,"
					" rate %#x, sequence %u\n", (unsigned)pid,
					(word & (7u << 16)) == 0 ? "acked"
						: (word & MTK_TXS0_ACK_TIMEOUT) != 0 ? "no ack"
						: "not sent", (unsigned)(word & 0x3fff),
					(unsigned)(mtk_rd32(data + at + 4) >> 20));
			}
			sc->sc_txs_rate = word & ((1u << 14) - 1);
			if ((word & MTK_TXS0_ACK_TIMEOUT) != 0)
				sc->sc_txs_noack++;
			else if ((word & MTK_TXS0_RTS_TIMEOUT) != 0)
				sc->sc_txs_rts++;
			else if ((word & MTK_TXS0_QUEUE_TIMEOUT) != 0)
				sc->sc_txs_queue++;
			else
				sc->sc_txs_ok++;
		}

		if (((word >> 23) & 0x3) > 1)
			continue;
		if ((word & (7u << 16)) != 0)
			continue;

		rate = word & 0x3fff;
		mode = (rate >> 6) & 0xf;
		width = 20 << ((word >> 29) & 0x3);
		if (mode == 2 || mode == 3) {
			index = rate & 0x3f;
			/* HT MCS stops at 31 (four streams). */
			if (index > 31)
				continue;
			nss = index / 8 + 1;
			index %= 8;
			kit = 2;
			kbps = mtk_ht_kbps((int)index, width) * nss;
		} else if (mode == 4 || (mode >= 8 && mode <= 11)) {
			index = rate & 0xf;
			nss = ((rate >> 10) & 0x7) + 1;
			/* 4 is VHT. 8 through 11 are the HE modes. */
			kit = mode >= 8 ? 4 : 3;
			kbps = (mode >= 8 ? mtk_he_kbps((int)index, width)
				: mtk_vht_kbps((int)index, width)) * nss;
		} else if (mode <= 1) {
			index = rate & 0x3f;
			nss = 1;
			kit = 1;
			kbps = mtk_legacy_kbps((int)mode, (int)index);
		} else
			continue;
		if (kbps == 0 || nss == 0 || nss > 8)
			continue;

		sc->sc_tx_kbps = kbps;
		sc->sc_tx_mode = (uint8_t)kit;
		sc->sc_tx_mcs = (uint8_t)index;
		sc->sc_tx_nss = (uint8_t)nss;
		sc->sc_tx_width = (uint16_t)width;
	}
}
/* SPDX-SnippetEnd */


/* One frame off the air, handed up to the stack that knows what to do with
 * it. Everything about what it means is decided there.
 */
void
mtk_receive_frame(struct mtk_softc* sc, const uint8_t* data, size_t got,
	int which, int slot)
{
	struct ieee80211com* ic = &sc->sc_ic;
	struct mbuf* m;
	uint32_t word0, word1, word2, word3, type;
	struct ieee80211_rx_stats rxs;
	size_t at, length;
	int dbm = MTK_NOISE_FLOOR + MTK_RSSI / 2;
	uint8_t channel;

	if (got < 8)
		return;
	word0 = mtk_rd32(data);
	type = (word0 >> 27) & 0x1f;

	if (type == MTK_RX_TYPE_TXS) {
		mtk_note_txs(sc, data, got);
		return;
	}

	/* Frames the part has finished sending (mt7921_mac_tx_free): after
	 * eight bytes of header, one word per frame naming its token, with
	 * words that start another station's run of them in between.
	 */
	if (type == MTK_RX_TYPE_SENT) {
		uint32_t count = (word0 >> 16) & 0x3ff, i = 0;
/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 * Connac2 TX_FREE v3 (ver == 4 in word1 bits 18:16) carries the MSDU token
 * in bits 14:0 and marks header words with bit 30 in addition to pair bit 31.
 */
		uint32_t ver = (mtk_rd32(data + 4) >> 16) & 0x7;

		for (at = 8; i < count && at + 4 <= got; at += 4) {
			uint32_t info = mtk_rd32(data + at);
			uint32_t msdu;

			if ((info & (1u << 31)) != 0)
				continue;		/* another station's run */
			if (ver == 4 && (info & (1u << 30)) != 0)
				continue;		/* v3 header word */
			i++;
			msdu = ver == 4 ? (info & 0x7fff) : ((info >> 16) & 0x7fff);
			if (msdu < MTK_TX_RING_COUNT)
				sc->sc_txbusy[msdu] = 0;
			sc->sc_txdone++;
		}
/* SPDX-SnippetEnd */
		return;
	}

	/* Answers can be shorter than any frame, so only the event header is
	 * required here; frames are measured once they are known to be frames.
	 */
	if (got < MTK_MCU_RXD_SIZE)
		return;

	word1 = mtk_rd32(data + 4);
	word2 = mtk_rd32(data + 8);
	word3 = mtk_rd32(data + 12);

	if (which >= 0 && which < 3)
		sc->sc_raw[which]++;

	/* An ordinary frame, or one the part has handed over dressed as
	 * something it said itself.
	 */
	if (type != MTK_RX_TYPE_NORMAL && type != MTK_RX_TYPE_NORMAL_MCU) {
		/* What the part says unprompted, for the first few dozen events:
		 * event id, sequence number, option byte and length, and which
		 * ring. Not the answers to commands, which the command reports,
		 * nor the end of every sweep, nor the data ring's continuation
		 * buffers - the second half of a frame too long for one buffer,
		 * whose first bytes are payload that only looks like a header.
		 */
		if (got >= MTK_MCU_RXD_SIZE && sc->sc_events_shown < 40
				&& which != 0
				&& (type != MTK_RX_TYPE_EVENT
					|| (((word0 >> 16) & 0xf) != 1
						&& data[0x1d] != sc->sc_seq
						&& data[0x1c] != MTK_MCU_EVENT_SCAN_DONE))) {
			sc->sc_events_shown++;
			MTK_DEBUG(sc, "type %u flag %u on ring %d: eid %#x"
				" seq %u option %#x ext %#x len %zu (waiting for seq %u)\n",
				type, (word0 >> 16) & 0xf, which, data[0x1c], data[0x1d],
				data[0x1e], data[0x20], got, sc->sc_seq);
		}

		if (type != MTK_RX_TYPE_EVENT || ((word0 >> 16) & 0xf) != 1) {
			/* The end of a sweep is said unprompted, and may carry
			 * the sequence number of the command that started it -
			 * so it is recognised by what it is before it can be
			 * mistaken for the answer to some later command.
			 */
			/* The grant of a remain-on-channel: a unified event,
			 * unsolicited, whose body starts four bytes into the
			 * payload (mt7921_mcu_uni_roc_event).
			 */
			if (type == MTK_RX_TYPE_EVENT && got >= MTK_MCU_RXD_SIZE + 12
					&& data[0x1c] == MTK_MCU_UNI_EVENT_ROC
					&& (data[0x1e] & MTK_MCU_UNI_UNSOLICITED) != 0) {
				const uint8_t* grant = data + MTK_MCU_RXD_SIZE + 4;

				MTK_DEBUG(sc, "channel %u held for token %u"
					" (ours %u), status %u\n", grant[7], grant[5],
					sc->sc_roc_token, grant[6]);
				if (grant[5] == sc->sc_roc_token)
					sc->sc_roc_granted = 1;
				return;
			}

			if (type == MTK_RX_TYPE_EVENT && got >= MTK_MCU_RXD_SIZE
					&& data[0x1c] == MTK_MCU_EVENT_SCAN_DONE) {
				sc->sc_scan_done = 1;
				taskqueue_enqueue(sc->sc_tq, &sc->sc_work);
				return;
			}

			/* Not air, so it may be the answer a command is waiting for.
			 * Leave it where that command will find it rather than
			 * letting the command race us for the ring. Only an event
			 * can be one: transmit-done notices and transmit status
			 * arrive on the same rings, in another layout, and a byte
			 * of theirs that happens to equal the sequence number is
			 * not an answer.
			 */
			if (type == MTK_RX_TYPE_EVENT && got >= MTK_MCU_RXD_SIZE
					&& data[0x1d] == sc->sc_seq
					&& sc->sc_replyready == 0) {
				size_t keep = got > sizeof(sc->sc_reply)
					? sizeof(sc->sc_reply) : got;

				memcpy(sc->sc_reply, data, keep);
				sc->sc_replylen = keep;
				wmb();
				sc->sc_replyready = 1;
				return;
			}

			/* Refusing a frame and never saying so is how a driver hides
			 * the one kind it needs. Record which types get refused.
			 */
			sc->sc_dropped++;
			sc->sc_typemask |= 1u << type;
			return;
		}
	}
	if (got < 64 || (word1 & MTK_RXD1_FCS_ERROR) != 0)
		return;

	at = MTK_RXD_FIXED;
	if ((word1 & MTK_RXD1_GROUP_4) != 0)
		at += 16;
	if ((word1 & MTK_RXD1_GROUP_1) != 0)
		at += 16;
	if ((word1 & MTK_RXD1_GROUP_2) != 0)
		at += 8;
	if ((word1 & MTK_RXD1_GROUP_3) != 0) {
		/* The first of the receive vectors carries the signal as heard
		 * by each aerial (RCPI, in half decibels above -110 dBm).
		 */
		if (at + 8 <= got) {
			uint32_t rcpi = mtk_rd32(data + at + 4) & 0xff;

			if (rcpi != 0 && rcpi != 0xff)
				dbm = ((int)rcpi - 220) / 2;
		}
		at += 8;
		if ((word1 & MTK_RXD1_GROUP_5) != 0)
			at += 72;
	}
	at += 2 * ((word2 >> 14) & 0x3);

	if (at + MTK_MGMT_HEADER > got)
		return;

	length = got - at;

	/* A beacon or probe response is kept by the stack as a list of
	 * information elements, and every scan afterwards walks that list. If
	 * the frame was cut short, the walk runs off the end of it - which is
	 * not the stack's mistake to make, it is ours for handing over
	 * something that does not describe itself properly. Check the elements
	 * fit inside the frame before letting it go any further.
	 */
	{
		uint8_t kind = (data + at)[0];

		if ((kind & 0x0c) == 0x00
				&& ((kind & 0xf0) == 0x80 || (kind & 0xf0) == 0x50)) {
			size_t ie = MTK_MGMT_HEADER + 12;	/* fixed fields */

			while (ie + 2 <= length) {
				size_t next = ie + 2 + (data + at)[ie + 1];

				if (next > length)
					break;
				ie = next;
			}

			if (ie != length) {
				sc->sc_ragged++;
				return;
			}
		}
	}

	m = m_get2(length, M_NOWAIT, MT_DATA, M_PKTHDR);
	if (m == NULL)
		return;

	memcpy(mtod(m, void*), data + at, length);
	m->m_pkthdr.len = m->m_len = length;

	/* Which frames actually arrive is the question the scan list cannot
	 * answer, so count them here by what the air says they are.
	 */
	{
		const uint8_t* wh = data + at;
		uint8_t fc = wh[0];

		if ((fc & 0x0c) == 0x00) {
			sc->sc_mgmt++;
			sc->sc_subtype[(fc >> 4) & 0xf]++;
		} else if ((fc & 0x0c) == 0x08) {
			sc->sc_data++;
			/* R5 (MIT): unicast to us, and protected, for the counts
			 * after a join (mtk_tx_counters).
			 */
			if (length >= 10 && (wh[4] & 0x01) == 0)
				sc->sc_data_ucast++;
			if ((wh[1] & 0x40) != 0)
				sc->sc_data_prot++;
			/* R5 (MIT): unicast data to us, and group data the size of
			 * a DHCP answer, after a join; with the node the stack will
			 * hand it to (ieee80211_find_rxnode, as input_mimo_all
			 * does), whether that is the network's node, and its key.
			 */
			if (sc->sc_rxlog_left > 0 && length >= 24
				&& ((wh[4] & 0x01) == 0 || length >= 300)) {
				struct ieee80211vap* vap
					= TAILQ_FIRST(&sc->sc_ic.ic_vaps);
				struct ieee80211_node* rxni = ieee80211_find_rxnode(
					&sc->sc_ic, (const struct ieee80211_frame_min*)wh);

				sc->sc_rxlog_left--;
				mtk_log_frame(sc, "rx", wh, length, 0, 0, 0);
				device_printf(sc->sc_dev, "rx frame node: %s, %s, the"
					" network's node: %s\n",
					rxni == NULL ? "none" : "found",
					rxni != NULL && ieee80211_node_is_authorized(rxni)
						? "authorized" : "not authorized",
					rxni != NULL && vap != NULL && rxni == vap->iv_bss
						? "yes" : "no");
				/* R5 (MIT): the key ieee80211_crypto_decap() picks for
				 * this frame, by its own test: a group frame, or a node
				 * whose own key has the "none" cipher, uses the network
				 * key named by the key id; any other uses the node's own.
				 * Its index, flags and cipher (3 is CCMP, 6 is none).
				 */
				if (rxni != NULL && vap != NULL
					&& (wh[1] & IEEE80211_FC1_PROTECTED) != 0) {
					size_t header = ieee80211_anyhdrsize(
						__DECONST(void*, wh));
					int keyid = length >= header + 4
						? wh[header + 3] >> 6 : 0;
					int group = (wh[4] & 0x01) != 0
						|| IEEE80211_KEY_UNDEFINED(&rxni->ni_ucastkey);
					const struct ieee80211_key* k = group
						? &vap->iv_nw_keys[keyid] : &rxni->ni_ucastkey;

					device_printf(sc->sc_dev, "rx frame key: decap uses"
						" %s key %d: index %u, rx index %u, flags %#x,"
						" cipher %d\n", group ? "network" : "own",
						group ? keyid : 0, (unsigned)k->wk_keyix,
						(unsigned)k->wk_rxkeyix, (unsigned)k->wk_flags,
						k->wk_cipher != NULL
							? (int)k->wk_cipher->ic_cipher : -1);
				}
				if (rxni != NULL)
					ieee80211_free_node(rxni);
			}
		} else
			sc->sc_ctrl++;

		/* Naming a subtype that never arrives proves nothing, so print
		 * every one of them and let the numbers say which is missing.
		 */
		/* Per ring, because the two carry different things and a shared
		 * budget only ever shows the busier one.
		 */
		if (which >= 0 && which < 3 && sc->sc_shown[which] < 4) {
			sc->sc_shown[which]++;
			MTK_DEBUG(sc, "ring %d slot %d: rxd %08x %08x %08x,"
				" %zu bytes at %zu: %02x %02x %02x %02x %02x %02x %02x %02x"
				" %02x %02x %02x %02x %02x %02x %02x %02x\n",
				which, slot, word0, word1, word2, length, at,
				wh[0], wh[1], wh[2], wh[3], wh[4], wh[5], wh[6], wh[7],
				wh[8], wh[9], wh[10], wh[11], wh[12], wh[13], wh[14], wh[15]);
		}

		if (++sc->sc_received % 500 == 0) {
			MTK_DEBUG(sc, "rings %u/%u/%u; %u beacons,"
				" %u probe resp; dropped %u of types"
				" %#x, %u ragged; in: %u mgmt, %u data, %u ctrl;"
				" subtypes %u %u %u %u %u %u %u %u %u %u %u %u"
				" %u %u %u %u\n",
				sc->sc_raw[0], sc->sc_raw[1], sc->sc_raw[2],
				sc->sc_subtype[8], sc->sc_subtype[5],
				sc->sc_dropped, sc->sc_typemask, sc->sc_ragged,
				sc->sc_mgmt, sc->sc_data, sc->sc_ctrl,
				sc->sc_subtype[0], sc->sc_subtype[1], sc->sc_subtype[2],
				sc->sc_subtype[3], sc->sc_subtype[4], sc->sc_subtype[5],
				sc->sc_subtype[6], sc->sc_subtype[7], sc->sc_subtype[8],
				sc->sc_subtype[9], sc->sc_subtype[10], sc->sc_subtype[11],
				sc->sc_subtype[12], sc->sc_subtype[13], sc->sc_subtype[14],
				sc->sc_subtype[15]);
			MTK_DEBUG(sc, "out: %u sent, %u reported done,"
				" %u given up on, %u refused for want of a slot\n",
				sc->sc_sent, sc->sc_txdone, sc->sc_txstale, sc->sc_txfull);
		}
	}

	/* Which channel it was heard on, from the descriptor itself: the part
	 * sweeps the band on its own, so where the stack thinks the radio is
	 * says nothing about where a frame came from.
	 *
	 * And the signal, which the stack wants counted upwards from the noise
	 * floor in half decibels rather than as a negative dBm: anything under
	 * STA_RSSI_MIN it refuses to associate with, so a plausible-looking
	 * -30 once made every network in earshot unusable.
	 */
	memset(&rxs, 0, sizeof(rxs));
	rxs.r_flags = IEEE80211_R_NF | IEEE80211_R_RSSI;
	rxs.c_nf = MTK_NOISE_FLOOR;
	if (dbm < MTK_NOISE_FLOOR)
		dbm = MTK_NOISE_FLOOR;
	rxs.c_rssi = (dbm - MTK_NOISE_FLOOR) * 2;

	channel = (word3 >> 8) & 0xff;
	if (channel != 0 && channel <= 14) {
		rxs.r_flags |= IEEE80211_R_FREQ | IEEE80211_R_IEEE | IEEE80211_R_BAND;
		rxs.c_ieee = channel;
		rxs.c_band = IEEE80211_CHAN_2GHZ;
		rxs.c_freq = ieee80211_ieee2mhz(channel, IEEE80211_CHAN_2GHZ);
	} else if (channel > 14 && channel <= 180) {
		rxs.r_flags |= IEEE80211_R_FREQ | IEEE80211_R_IEEE | IEEE80211_R_BAND;
		rxs.c_ieee = channel;
		rxs.c_band = IEEE80211_CHAN_5GHZ;
		rxs.c_freq = ieee80211_ieee2mhz(channel, IEEE80211_CHAN_5GHZ);
	}

	if (sc->sc_stack == 0) {
		m_freem(m);
		return;
	}
	if (!ieee80211_add_rx_params(m, &rxs)) {
		m_freem(m);
		return;
	}
	ieee80211_input_mimo_all(ic, m);
}


/* Everything the rings hold. */
void
mtk_receive(struct mtk_softc* sc)
{
	struct mtk_ring* rings[3];
	uint8_t* frame = sc->sc_frame;
	int r;

	rings[0] = &sc->sc_dataq;
	rings[1] = &sc->sc_lateq;

	/* The part announces networks on the ring it also answers commands on.
	 * Draining only the data rings leaves every beacon sitting there, which
	 * looks exactly like a radio that cannot hear them. mtk_tick skips this
	 * entirely while a command is in flight, so no reply is taken here.
	 */
	rings[2] = &sc->sc_eventq;

	for (r = 0; r < 3; r++) {
		struct mtk_ring* ring = rings[r];
		uint32_t* desc = (uint32_t*)ring->desc.addr;
		int guard;

		if (ring->count == 0)
			continue;

		for (guard = 0; guard < ring->count; guard++) {
			uint32_t control;
			size_t got;

			if ((desc[ring->tail * 4 + 1] & MTK_DMA_CTL_DMA_DONE) == 0)
				break;

			rmb();
			control = desc[ring->tail * 4 + 1];
			got = (control & MTK_DMA_CTL_LEN_MASK) >> MTK_DMA_CTL_LEN_SHIFT;
			if (got > MTK_RX_BUFFER_SIZE)
				got = MTK_RX_BUFFER_SIZE;

			memcpy(frame, (const uint8_t*)ring->buffers.addr
				+ (size_t)ring->tail * MTK_RX_BUFFER_SIZE, got);

			/* Give the descriptor back before looking at what was in
			 * it, so the card is never waiting on us.
			 */
			desc[ring->tail * 4 + 2] = 0;
			desc[ring->tail * 4 + 3] = 0;
			wmb();
			desc[ring->tail * 4 + 1] = (uint32_t)MTK_RX_BUFFER_SIZE
				<< MTK_DMA_CTL_LEN_SHIFT;

			ring->head = ring->tail;
			ring->tail = (ring->tail + 1) % ring->count;

			wmb();
			mtk_write(sc, ring->regs + MTK_RING_CPU_INDEX, ring->head);

			/* A frame too long for one buffer goes on into the next
			 * ones, and only the last is marked. None is wanted here -
			 * every frame this driver takes fits - and the later
			 * buffers have no description of their own at all, so
			 * their first bytes only look like one.
			 */
			if (sc->sc_rxpartial[r] != 0
					|| (control & MTK_DMA_CTL_LAST_SEC0) == 0) {
				sc->sc_rxpartial[r]
					= (control & MTK_DMA_CTL_LAST_SEC0) == 0;
				continue;
			}

			mtk_receive_frame(sc, frame, got, r, (int)ring->head);
		}
	}
}
