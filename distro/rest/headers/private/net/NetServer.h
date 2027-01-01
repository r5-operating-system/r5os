/*
 * Copyright 2006-2015, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Axel Dörfler, axeld@pinc-software.de
 */

/*
 * R5 Operating System modifications in this file are MIT, like the original
 * work. They are wrapped in SPDX-Snippet markers. The copyright and license
 * notice above still cover the original work.
 */
#ifndef _NET_SERVER_H
#define _NET_SERVER_H


#define kNetServerSignature		"application/x-vnd.haiku-net_server"

#define kMsgConfigureInterface		'COif'
#define kMsgAutoConfigureFailed		'COaf'
#define kMsgConfigureResolver		'COrs'
#define kMsgCountPersistentNetworks	'CPnw'
#define kMsgGetPersistentNetwork	'GPnw'
#define kMsgAddPersistentNetwork	'APnw'
#define kMsgRemovePersistentNetwork	'RPnw'
#define kMsgJoinNetwork				'JNnw'
#define kMsgLeaveNetwork			'LVnw'
#define kMsgAutoJoinNetwork			'AJnw'
#define kMsgIsServiceRunning		'IRsv'

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// A program that shows which services run sends one of the first two with a
// BMessenger "messenger". It gets the third after net_server has started or
// stopped services, and when a service ends by itself. A change of the
// settings file is too early to ask kMsgIsServiceRunning: net_server reads the
// file at the same moment.
#define kMsgStartWatchingServices	'WSsv'
#define kMsgStopWatchingServices	'WXsv'
#define kMsgServicesChanged			'CHsv'

// Turns the network card "device" on or off ("up", a bool), on the admin port.
// The kernel lets only root do that. On, it also takes "disabled" out of the
// settings of the card and sets it up as they say. The reply has "status".
#define kMsgSetInterfaceUp			'UPif'
// SPDX-SnippetEnd


#endif	// _NET_SERVER_H
