/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 */
#ifndef _R5_ABOUT_PANEL_H
#define _R5_ABOUT_PANEL_H


#include <Window.h>


namespace BAppearanceKit {


// A program's About window in the look of About R5: a document card
// (BCard, B_CARD_DOCUMENT) with the program's icon, its name at twice the
// body size (the first word bold, the rest plain), "Version x.y • Part of
// R5 Operating System" from the program's version resource, and a line on
// what it is; under it a card of label and value cells, two to a row (the
// licence, the copyright, the credits). Theme colours; glass behind the
// cards in the GPU mode. Not Haiku's BAboutWindow, which keeps its own look
// and name. First user: Device Manager; Writan is the second.
class BAboutPanel : public BWindow {
public:
								// appName is shown and in the title
								// ("About <appName>"); signature finds the
								// icon and the version.
								BAboutPanel(const char* appName,
									const char* signature);
	virtual						~BAboutPanel();

			// The one line under the version.
			void				SetDescription(const char* description);
			// A cell: the label in the text colour over a muted value.
			void				AddInfo(const char* label, const char* value);

	virtual	void				Show();

			// Added 25 Dec 2026. The words after the version, in place of
			// "Part of R5 Operating System": a program someone else made,
			// such as BeShare, says "Enhanced for R5 Operating System".
			// version: for a version the resource cannot hold ("3.04.r5.1");
			// NULL takes the one from the resource.
			void				SetVersionNote(const char* note,
									const char* version = NULL);

private:
			struct Data;

	virtual	void				_ReservedAboutPanel1();
	virtual	void				_ReservedAboutPanel2();
	virtual	void				_ReservedAboutPanel3();
	virtual	void				_ReservedAboutPanel4();

								BAboutPanel(const BAboutPanel&);
			BAboutPanel&		operator=(const BAboutPanel&);

			Data*				fData;
			uint32				_reserved[4];
};


}	// namespace BAppearanceKit


#endif	// _R5_ABOUT_PANEL_H
