/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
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


#include "MainWindow.h"
#include "MessageWindow.h"
#include "Sendan.h"

#include <AboutPanel.h>
#include <Application.h>
#include <Bitmap.h>
#include <Catalog.h>
#include <File.h>
#include <FindDirectory.h>
#include <IconUtils.h>
#include <Path.h>
#include <Resources.h>
#include <Roster.h>

#include <math.h>
#include <new>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "SendanApp"


const char* kSendanSignature = "application/x-vnd.R5-Sendan";


BBitmap*
sendan_mail_icon(int32 id, float side)
{
	// Haiku Mail's TMailWindow::_RetrieveVectorIcon(), from this
	// program's own resources.
	BResources* resources = BApplication::AppResources();
	if (resources == NULL)
		return NULL;
	size_t size = 0;
	const void* data = resources->LoadResource(B_VECTOR_ICON_TYPE, id,
		&size);
	if (data == NULL)
		return NULL;
	int32 pixels = (int32)roundf(side);
	BBitmap* bitmap = new(std::nothrow) BBitmap(
		BRect(0, 0, pixels - 1, pixels - 1), B_RGBA32);
	if (bitmap == NULL || bitmap->InitCheck() != B_OK
		|| BIconUtils::GetVectorIcon(static_cast<const uint8*>(data), size,
			bitmap) != B_OK) {
		delete bitmap;
		return NULL;
	}
	return bitmap;
}


class SendanApp : public BApplication {
public:
	SendanApp()
		:
		BApplication(kSendanSignature),
		fWindow(NULL)
	{
	}

	virtual void ReadyToRun()
	{
		BMessage settings;
		BPath path;
		if (find_directory(B_USER_SETTINGS_DIRECTORY, &path) == B_OK
			&& path.Append("Sendan") == B_OK) {
			BFile file(path.Path(), B_READ_ONLY);
			if (file.InitCheck() == B_OK)
				settings.Unflatten(&file);
		}
		fWindow = new MainWindow(settings);
		fWindow->Show();
	}

	virtual void RefsReceived(BMessage* message)
	{
		entry_ref ref;
		for (int32 i = 0; message->FindRef("refs", i, &ref) == B_OK; i++)
			(new MessageWindow(ref))->Show();
	}

	virtual void AboutRequested()
	{
		BAppearanceKit::BAboutPanel* about
			= new BAppearanceKit::BAboutPanel(
				B_TRANSLATE_SYSTEM_NAME("Sendan"), kSendanSignature);
		about->SetDescription(B_TRANSLATE("Mail for R5."));
		about->Show();
	}

private:
	MainWindow*	fWindow;
};


int
main()
{
	SendanApp app;
	app.Run();
	return 0;
}
