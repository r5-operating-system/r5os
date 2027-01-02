/*
 * SPDX-FileCopyrightText: 2026-2027 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef SAVE_REPORT_H
#define SAVE_REPORT_H


// "ProblemReports --save <team> <thread> <reason> [--always] [--open]", which
// debug_server starts as the person whose program stopped. It lets the
// Debugger write its report, puts R5's own lines around it, and ends the
// program. "--always" saves also when the person turned reports off, "--open"
// shows the report afterwards.
int	save_report_of_team(int argc, char** argv);


#endif	// SAVE_REPORT_H
