/*
 * Firmware for MediaTek Bluetooth radios.
 *
 * Distributed under the terms of the MIT License.
 */
#ifndef _H2MEDIATEK_H_
#define _H2MEDIATEK_H_

#include "h2generic.h"

/* Put a MediaTek radio in a state where it will answer Bluetooth commands.
 *
 * Returns B_OK for a device this has nothing to do with, so it can be called
 * for anything that turns up.
 */
status_t mediatek_setup(bt_usb_dev* bdev);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
/* Read a firmware file from data/firmware/h2generic (non-packaged first).
 * The caller frees *_image. Also used by the Realtek loader (h2realtek.cpp).
 */
status_t h2_firmware_load(const char* name, uint8** _image, size_t* _size);
// SPDX-SnippetEnd

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/* Set in bt_usb_dev::driver_info by mediatek_setup() for a radio it made
 * ready. The bits below it are btHCI_transport.h's. */
#define H2_MEDIATEK_RADIO	(1 << 7)

/* True for a packet on the ACL endpoint that MediaTek firmware sends for
 * itself (a log, or a memory dump when it has stopped), which is no link's
 * data; the caller drops it. Linux: btmtk_usb_recv_acl(). */
bool mediatek_diagnostic_acl(bt_usb_dev* bdev, const uint8* data,
	size_t length);

/* True for the Command Complete of vendor command 0xFC5D, which Linux drops
 * (btmtk_recv_event()). */
bool mediatek_filtered_event(bt_usb_dev* bdev, const uint8* data,
	size_t length);
// SPDX-SnippetEnd

#endif /* _H2MEDIATEK_H_ */
