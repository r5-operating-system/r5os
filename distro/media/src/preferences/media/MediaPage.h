/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * One page of Media's window (issue #5680). The window calls Shown() and
 * Hidden() when the page comes and goes, so a page polls levels only while
 * it is seen, and Revert() and Defaults() for the buttons under the page.
 */
#ifndef MEDIA_PAGE_H
#define MEDIA_PAGE_H


#include <GroupView.h>


class MediaPage : public BGroupView {
public:
								MediaPage(const char* name)
									:
									BGroupView(name, B_VERTICAL,
										B_USE_DEFAULT_SPACING)
								{
								}

	virtual	void				Shown() {}
	virtual	void				Hidden() {}
	// The media services started again, or stopped: nodes, webs and
	// connections the page holds are gone.
	virtual	void				MediaServicesChanged(bool running) {}

	// The values from when the window was opened, applied again.
	virtual	bool				CanRevert() const { return false; }
	virtual	void				Revert() {}
	// The factory setup, applied. Only a page that has one.
	virtual	bool				HasDefaults() const { return false; }
	virtual	void				Defaults() {}
};


#endif	// MEDIA_PAGE_H
