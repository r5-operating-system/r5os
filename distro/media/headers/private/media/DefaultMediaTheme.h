/*
 * Copyright 2003-2007, Axel Dörfler, axeld@pinc-software.de. All rights reserved.
 * Distributed under the terms of the MIT License.
 */
#ifndef DEFAULT_MEDIA_THEME_H
#define DEFAULT_MEDIA_THEME_H


#include <MediaTheme.h>

class BParameterGroup;


namespace BPrivate {

class DefaultMediaTheme : public BMediaTheme {
public:
		DefaultMediaTheme();

		virtual	BControl* MakeControlFor(BParameter* parameter);

		static BControl* MakeViewFor(BParameter* parameter);
			// this is also called by the BMediaTheme::MakeFallbackViewFor()
			// method - that's why it's a static.

protected:
		virtual	BView* MakeViewFor(BParameterWeb* web, const BRect* hintRect = NULL);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
public:
		// R5 (issue #5680): the view of one parameter group, without the
		// tab view and scroll view that MakeViewFor(BParameterWeb*) puts
		// round each group. Media shows the groups of a sound card under
		// its own tabs. NULL for a hidden group.
		BView* MakeGroupView(BParameterGroup& group)
			{ return MakeViewFor(group); }
// SPDX-SnippetEnd


private:
		BView* MakeViewFor(BParameterGroup& group);
		BView* MakeSelfHostingViewFor(BParameter& parameter);
};

}	// namespace BPrivate

#endif	/* DEFAULT_MEDIA_THEME_H */
