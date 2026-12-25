/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Sleep in Deskbar (docs/POWER.md, section 6): the item under Restart, and the
 * notifications of the power service. The service runs as root; Deskbar runs as
 * the person, so it has their language and their notification server.
 */
#ifndef SLEEP_ITEMS_H
#define SLEEP_ITEMS_H


class BMenu;
class BMessage;


namespace R5Deskbar {


// "Sleep" (kSuspendSystem), only when this computer can sleep. The caller sets
// the target.
void			AddSleepItem(BMenu* menu, bool enabled = true);
// What kSuspendSystem does. When the computer stays awake, the power service
// sends the reason, which becomes a notification.
void			GoToSleep();
// be_app gets kMsgPowerChanged from now on
void			WatchSleep();
// kMsgPowerChanged: shows the notification when it is one of the two about
// sleep
void			ShowSleepNotice(const BMessage* message);


}	// namespace R5Deskbar


#endif	// SLEEP_ITEMS_H
