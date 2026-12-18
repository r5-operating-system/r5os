/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The type of Cortex's node-set files. MediaRoutingView asks for it when a
 * file is dropped on it; it was defined in RouteApp.cpp, which is not built
 * since Cortex became a launcher of Media's Routing page (issue #5680). A
 * dropped node-set file goes to the application as B_REFS_RECEIVED, as
 * before; Media does not open it.
 */


#include "RouteApp.h"


__USE_CORTEX_NAMESPACE


BMimeType RouteApp::s_nodeSetType("text/x-vnd.Cortex.NodeSet");
