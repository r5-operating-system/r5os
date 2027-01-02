/*
 * SPDX-FileCopyrightText: 2026-2027 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef PROBLEM_REPORTS_H
#define PROBLEM_REPORTS_H


#include <Window.h>

struct Report;


// Puts the report on the clipboard and opens a new issue for R5 on GitHub,
// where the person pastes it. Nothing is sent from here.
void	report_a_problem(const Report& report, const BString& text);
// The text that leaves the computer when a person chooses so, without the
// names of people, folders and networks.
BString	text_without_names(const BString& text);
void	show_error(const char* text, status_t status);


#endif	// PROBLEM_REPORTS_H
