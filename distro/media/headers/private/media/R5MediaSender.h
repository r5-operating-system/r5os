/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Who sent the node message being handled (root services audit R16).
 * BMediaNode::WaitForMessage() reads each message on a node's control port
 * together with the sender the kernel names (docs/KERNEL.md, "Ports"), and
 * keeps that sender for the thread while the message is handled. Private
 * to libmedia and the media add-ons: not part of the Media Kit API.
 */
#ifndef _R5_MEDIA_SENDER_H
#define _R5_MEDIA_SENDER_H


#include <sys/types.h>


namespace BPrivate {
namespace media {


// The uid that sent the node message this thread is handling, or
// (uid_t)-1 outside a message read by BMediaNode::WaitForMessage() (a call
// from inside the node's own team).
uid_t	message_sender_uid();

// True when the sender may change a device that everyone shares: always in
// a team that is not media_addon_server (the node belongs to that program),
// outside a message, and for uid 0; otherwise only for the person whose
// desktop is shown (media_addon_server's "r5_active_audio_uid" slot, which
// Sign in sets). A hidden desktop keeps its own playback and connections.
bool	message_sender_is_shown();


}	// namespace media
}	// namespace BPrivate


#endif	// _R5_MEDIA_SENDER_H
