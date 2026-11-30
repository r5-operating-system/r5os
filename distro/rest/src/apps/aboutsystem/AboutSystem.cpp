/*
 * Copyright 2005-2025 Haiku, Inc. All rights reserved.
 * Distributed under the terms of the MIT license.
 *
 * Authors:
 *		Augustin Cavalier <waddlesplash>
 *		DarkWyrm <bpmagic@columbus.rr.com>
 *		René Gollent
 *		John Scipione, jscipione@gmail.com
 *		Wim van der Meer <WPJvanderMeer@gmail.com>
 */

/*
 * R5OS modifications in this file are MIT, like the original work. They are
 * wrapped in SPDX-Snippet markers. The copyright and license notice above still
 * cover the original work.
 */



#include <ctype.h>
#include <stdio.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include <string.h>
// SPDX-SnippetEnd
#include <time.h>
#include <unistd.h>

#include <algorithm>
#include <map>
#include <string>

#include <AboutWindow.h>
#include <AppDefs.h>
#include <AppFileInfo.h>
#include <Application.h>
#include <Bitmap.h>
#include <Card.h>
#include <ColorConversion.h>
#include <ControlLook.h>
#include <DateTimeFormat.h>
#include <Dragger.h>
#include <DurationFormat.h>
#include <File.h>
#include <FindDirectory.h>
#include <Font.h>
#include <GridView.h>
#include <GroupView.h>
#include <fs_attr.h>
#include <LayoutBuilder.h>
#include <MessageRunner.h>
#include <Messenger.h>
#include <NumberFormat.h>
#include <ObjectList.h>
#include <OS.h>
#include <Path.h>
#include <PathFinder.h>
#include <PopUpMenu.h>
#include <Resources.h>
#include <ScrollView.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include <TabView.h>
// SPDX-SnippetEnd
#include <String.h>
#include <StringFormat.h>
#include <StringList.h>
#include <StringView.h>
#include <TextView.h>
#include <TranslationUtils.h>
#include <TranslatorFormats.h>
#include <View.h>
#include <ViewPrivate.h>
#include <Volume.h>
#include <VolumeRoster.h>
#include <Window.h>
#include <WindowPrivate.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include <IconUtils.h>
#include <R5UI.h>
#include <WindowEffects.h>
#include <math.h>
// SPDX-SnippetEnd

#include <AppMisc.h>
#include <AutoDeleter.h>
#include <AutoDeleterPosix.h>
#include <cpu_type.h>
#include <parsedate.h>
#include <system_revision.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include <r5_os_version.h>
// SPDX-SnippetEnd

#include <Catalog.h>
#include <Language.h>
#include <Locale.h>
#include <LocaleRoster.h>

#include "HyperTextActions.h"
#include "HyperTextView.h"
#include "Utilities.h"

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include "AboutContent.h"
#include "r5_pebble.inc"
// SPDX-SnippetEnd

#include "Credits.h"


#ifndef LINE_MAX
#define LINE_MAX 2048
#endif


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "AboutWindow"


static const char* kSignature = "application/x-vnd.Haiku-About";

static const float kWindowWidth = 500.0f;
static const float kWindowHeight = 300.0f;

static const float kSysInfoMinWidth = 163.0f;
static const float kSysInfoMinHeight = 193.0f;

static const float kDraggerMargin = 6.0f;

static const int32 kMsgScrollCreditsView = 'mviv';

static int ignored_pages(system_info*);
static int max_pages(system_info*);
static int max_and_ignored_pages(system_info*);
static int used_pages(system_info*);

static const rgb_color kIdealHaikuGreen = { 42, 131, 36, 255 };
static const rgb_color kIdealHaikuOrange = { 255, 69, 0, 255 };
static const rgb_color kIdealHaikuYellow = { 255, 176, 0, 255 };
static const rgb_color kIdealBeOSBlue = { 0, 0, 200, 255 };
static const rgb_color kIdealBeOSRed = { 200, 0, 0, 255 };
static const rgb_color kBlack = { 0, 0, 0, 255 };
static const rgb_color kWhite = { 255, 255, 255, 255 };


//	#pragma mark - class definitions


class AboutApp : public BApplication {
public:
							AboutApp();
			void			MessageReceived(BMessage* message);
};


class AboutView;

class AboutWindow : public BWindow {
public:
							AboutWindow();

	virtual	bool			QuitRequested();

			AboutView*		fAboutView;
};


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
class R5MarkView : public BView {
public:
							R5MarkView();
	virtual					~R5MarkView();

	virtual	void			Draw(BRect updateRect);
	virtual	void			AttachedToWindow();
			void			ApplySize();

private:
			BBitmap*		fLogo;
};


class R5Header : public BAppearanceKit::BCard {
public:
							R5Header();

	virtual	void			AttachedToWindow();
	virtual	void			MessageReceived(BMessage* message);

private:
			void			_ApplyFonts();

			R5MarkView*		fMark;
			BStringView*	fTitle;
			BStringView*	fOperating;
			BStringView*	fVersion;
};
// SPDX-SnippetEnd


class CropView : public BView {
public:
							CropView(BView* target, int32 left, int32 top,
								int32 right, int32 bottom);
	virtual					~CropView();

	virtual	BSize			MinSize();
	virtual	BSize			MaxSize();

	virtual void			DoLayout();

private:
			BView*			fTarget;
			int32			fCropLeft;
			int32			fCropTop;
			int32			fCropRight;
			int32			fCropBottom;
};


class SysInfoDragger : public BDragger {
public:
							SysInfoDragger(BView* target);

	virtual	void			MessageReceived(BMessage* message);

private:
			BView*			fTarget;
};


class SysInfoView : public BAppearanceKit::BCard {
public:
							SysInfoView();
	virtual					~SysInfoView();

	virtual	status_t		Archive(BMessage* archive, bool deep = true) const;
	static	BArchivable*	Instantiate(BMessage* archive);

	virtual	void			AllAttached();
	virtual	void			AttachedToWindow();
	virtual	void			Draw(BRect);
	virtual void			MessageReceived(BMessage* message);
	virtual void			Pulse();

			void			CacheInitialSize();

			float			MinWidth() const { return fCachedMinWidth; };
			float			MinHeight() const { return fCachedMinHeight; };

private:
			void			_UpdateColors();
			bool			_IsReplicant() const;
			bool			_OnDesktop() const;
			void			_ResizeBy(float, float);
			void			_ResizeTo(float, float);

			BStringView*	_CreateLabel(const char*, const char*);
			void			_UpdateLabel(BStringView*);
			BStringView*	_CreateSubtext(const char*, const char*);
			void			_UpdateSubtext(BStringView*);
			void			_UpdateText(BTextView*);
			void			_CreateDragger();

			float			_BaseWidth();
			float			_BaseHeight();

			BString			_GetOSVersion();
			BString			_GetABIVersion();
			BString			_GetCPUCount(system_info*);
			BString			_GetCPUInfo();
			BString			_GetCPUFrequency();
			BString			_GetRamSize(system_info*);
			BString			_GetRamUsage(system_info*);
			BString			_GetKernelDateTime(system_info*);
			BString			_GetUptime();

			float			_UptimeHeight();

private:
			BStringView*	fVersionLabelView;
			BStringView*	fVersionInfoView;
			BStringView*	fCPULabelView;
			BStringView*	fCPUInfoView;
			BStringView*	fMemSizeView;
			BStringView*	fMemUsageView;
			BStringView*	fKernelDateTimeView;
			BTextView*		fUptimeView;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			BStringView*	fBuildView;
// SPDX-SnippetEnd

			BDragger*		fDragger;

			BNumberFormat	fNumberFormat;

			float			fCachedBaseWidth;
			float			fCachedMinWidth;
			float			fCachedBaseHeight;
			float			fCachedMinHeight;

	static const uint8		kLabelCount = 5;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	static const uint8		kSubtextCount = 7;
// SPDX-SnippetEnd
};


class AboutView : public BView {
public:
							AboutView();
							~AboutView();

	virtual void			AttachedToWindow();
	virtual void			Pulse();
	virtual void			MessageReceived(BMessage* message);
	virtual void			MouseDown(BPoint where);

			void			AddCopyrightEntry(const char* name,
								const char* text,
								const StringVector& licenses,
								const StringVector& sources,
								const char* url);
			void			AddCopyrightEntry(const char* name,
								const char* text, const char* url = NULL);
			void			PickRandomHaiku();

private:
	typedef std::map<std::string, PackageCredit*> PackageCreditMap;

			void			_CreateScrollRunner();
			BView*			_CreateLogoView();
			SysInfoView*	_CreateSysInfoView();
			CropView*		_CreateCreditsView();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			BView*			_CreateInfoTabs();
			void			_FillWhatsNew();
			void			_FillLicenses();
// SPDX-SnippetEnd
			status_t		_GetLicensePath(const char* license,
								BPath& path);
			void			_AddCopyrightsFromAttribute();
			void			_AddPackageCredit(const PackageCredit& package);
			void			_AddPackageCreditEntries();


private:
			BView*			fLogoView;
			SysInfoView*	fSysInfoView;
			HyperTextView*	fCreditsView;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			HyperTextView*	fWhatsNewView;
			HyperTextView*	fLicensesView;
			BTabView*		fTabView;
// SPDX-SnippetEnd

			bigtime_t		fLastActionTime;
			BMessageRunner*	fScrollRunner;

			float			fCachedMinWidth;
			float			fCachedMinHeight;

			PackageCreditMap fPackageCredits;

private:
			rgb_color		fTextColor;
			rgb_color		fLinkColor;
			rgb_color		fHaikuOrangeColor;
			rgb_color		fHaikuGreenColor;
			rgb_color		fHaikuYellowColor;
			rgb_color		fBeOSRedColor;
			rgb_color		fBeOSBlueColor;
};


//	#pragma mark - AboutApp


AboutApp::AboutApp()
	:
	BApplication(kSignature)
{
	B_TRANSLATE_MARK_SYSTEM_NAME_VOID("AboutSystem");

	AboutWindow* window = new(std::nothrow) AboutWindow();
	if (window != NULL)
		window->Show();
}


void
AboutApp::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case B_SILENT_RELAUNCH:
			WindowAt(0)->Activate();
			break;
	}

	BApplication::MessageReceived(message);
}


//	#pragma mark - AboutWindow


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
static float r5_about_width();
// SPDX-SnippetEnd


AboutWindow::AboutWindow()
	:
	BWindow(BRect(0, 0, kWindowWidth, kWindowHeight),
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		B_TRANSLATE("About R5"), B_TITLED_WINDOW,
// SPDX-SnippetEnd
		B_AUTO_UPDATE_SIZE_LIMITS | B_NOT_ZOOMABLE)
{
	SetLayout(new BGroupLayout(B_VERTICAL, 0));

	fAboutView = new AboutView();
	AddChild(fAboutView);

	UpdateSizeLimits();

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// Open at the mockup width. The layout max stays unlimited, so the
	// window can grow and shrink on both axes.
	float mockupWidth = r5_about_width();
	float height = Bounds().Height();
	if (mockupWidth * 0.618f > height)
		height = mockupWidth * 0.618f;
	ResizeTo(mockupWidth, height);
// SPDX-SnippetEnd

	CenterOnScreen();
}


bool
AboutWindow::QuitRequested()
{
	be_app->PostMessage(B_QUIT_REQUESTED);
	return true;
}


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "AboutView"


//	#pragma mark - LogoView


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
static const char*
r5_arch_name()
{
	const char* archName = B_HAIKU_ABI_NAME;
	if (strcmp(archName, "x86_64") == 0)
		return "AMD64";
	if (strcmp(archName, "aarch64") == 0)
		return "ARM64";
	if (strcmp(archName, "riscv64") == 0)
		return "RISC-V 64";
	return archName;
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
static void
r5_make_transparent(BView* view)
{
	if (view == NULL)
		return;
	view->SetViewColor(B_TRANSPARENT_COLOR);
	view->SetFlags(view->Flags() | B_TRANSPARENT_BACKGROUND);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
static void
r5_glass_children(BView* parent)
{
	for (int32 index = 0; index < parent->CountChildren(); index++) {
		BView* view = parent->ChildAt(index);
		if (view == NULL || dynamic_cast<BDragger*>(view) != NULL)
			continue;
		view->SetFlags(view->Flags() | B_TRANSPARENT_BACKGROUND);
		view->SetViewColor(B_TRANSPARENT_COLOR);
		view->SetLowColor(blend_color(B_TRANSPARENT_COLOR,
			view->HighColor(), 192));
		view->SetDrawingMode(B_OP_ALPHA);
		view->SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_COMPOSITE);
		r5_glass_children(view);
	}
}
// SPDX-SnippetEnd


static void
r5_allow_wide(BView* view)
{
	if (view == NULL)
		return;
	view->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
}


// The mockup window is 540 wide at 12 pt. That is the window, not the
// content inside the big insets.
static float
r5_about_width()
{
	return be_plain_font->Size() * 45.0f;
}


static float
r5_about_content_width()
{
	float inset = be_control_look->ComposeSpacing(B_USE_BIG_SPACING);
	return r5_about_width() - 2.0f * inset;
}


static void
r5_color_named(BView* root, const char* name, rgb_color color)
{
	BView* view = root->FindView(name);
	if (view != NULL)
		view->SetHighColor(color);
}


static void
r5_color_system_info(BView* root, rgb_color text)
{
	rgb_color muted = tint_color(text, B_DARKEN_2_TINT);
	const char* labels[] = {
		"cpulabel", "memlabel", "kernellabel", "uptimelabel", NULL
	};
	const char* values[] = {
		"cputext", "ramusagetext", "kerneltext", NULL
	};
	for (int32 index = 0; labels[index] != NULL; index++)
		r5_color_named(root, labels[index], text);
	for (int32 index = 0; values[index] != NULL; index++)
		r5_color_named(root, values[index], muted);
	BTextView* uptime = dynamic_cast<BTextView*>(root->FindView("uptimetext"));
	if (uptime != NULL)
		uptime->SetFontAndColor(NULL, 0, &muted);
}


static BGroupView*
r5_info_cell(BView* label, BView* value)
{
	BGroupView* cell = new BGroupView(B_VERTICAL, 0);
	r5_make_transparent(cell);
	r5_make_transparent(label);
	r5_make_transparent(value);
	BLayoutBuilder::Group<>(cell)
		.Add(label)
		.Add(value);
	return cell;
}


R5MarkView::R5MarkView()
	:
	BView("r5-mark", B_WILL_DRAW | B_FULL_UPDATE_ON_RESIZE),
	fLogo(NULL)
{
	r5_make_transparent(this);
}


R5MarkView::~R5MarkView()
{
	delete fLogo;
}


void
R5MarkView::Draw(BRect updateRect)
{
	(void)updateRect;
	if (fLogo == NULL)
		return;
	r5_draw_bitmap_1to1(this, fLogo, Bounds());
}


void
R5MarkView::AttachedToWindow()
{
	BView::AttachedToWindow();
	ApplySize();
}


void
R5MarkView::ApplySize()
{
	int32 side = (int32)roundf(be_plain_font->Size() * 4.0f);
	if (side < 16)
		side = 16;
	if (fLogo == NULL || fLogo->Bounds().IntegerWidth() + 1 != side) {
		delete fLogo;
		fLogo = new(std::nothrow) BBitmap(BRect(0, 0, side - 1, side - 1),
			B_RGBA32);
		if (fLogo != NULL && (fLogo->InitCheck() != B_OK
			|| BIconUtils::GetVectorIcon(kR5Pebble, sizeof(kR5Pebble), fLogo)
				!= B_OK)) {
			delete fLogo;
			fLogo = NULL;
		}
	}
	SetExplicitMinSize(BSize(side - 1, side - 1));
	SetExplicitMaxSize(BSize(side - 1, side - 1));
	Invalidate();
}


R5Header::R5Header()
	:
	BAppearanceKit::BCard("logo", BAppearanceKit::B_CARD_DOCUMENT,
		B_HORIZONTAL),
	fMark(NULL),
	fTitle(NULL),
	fOperating(NULL),
	fVersion(NULL)
{
	fMark = new R5MarkView();
	fTitle = new BStringView("r5-title", "R5");
	fOperating = new BStringView("r5-operating", "Operating System");
	BString version;
	version.SetToFormat("Version %s • %s", R5_OS_VERSION, r5_arch_name());
	fVersion = new BStringView("r5-version", version);
	r5_make_transparent(fTitle);
	r5_make_transparent(fOperating);
	r5_make_transparent(fVersion);
	r5_allow_wide(fTitle);
	r5_allow_wide(fOperating);
	r5_allow_wide(fVersion);

	BGroupView* line = new BGroupView(B_HORIZONTAL, B_USE_SMALL_SPACING);
	r5_make_transparent(line);
	BLayoutBuilder::Group<>(line)
		.Add(fTitle, 0.0f)
		.Add(fOperating, 0.0f)
		.AddGlue();

	BGroupView* text = new BGroupView(B_VERTICAL, B_USE_SMALL_SPACING);
	r5_make_transparent(text);
	BLayoutBuilder::Group<>(text)
		.Add(line)
		.Add(fVersion);

	BLayoutBuilder::Group<>((BGroupLayout*)GetLayout())
		.Add(fMark)
		.Add(text);
	_ApplyFonts();
}


void
R5Header::AttachedToWindow()
{
	BView::AttachedToWindow();
	_ApplyFonts();
}


void
R5Header::MessageReceived(BMessage* message)
{
	if (message->what == B_FONTS_UPDATED || message->what == B_COLORS_UPDATED)
		_ApplyFonts();
	BCard::MessageReceived(message);
}


void
R5Header::_ApplyFonts()
{
	float size = be_plain_font->Size();
	BFont title(be_bold_font);
	title.SetSize(size * 2.0f);
	fTitle->SetFont(&title, B_FONT_FAMILY_AND_STYLE | B_FONT_SIZE);
	BFont operating(be_plain_font);
	operating.SetSize(size * 2.0f);
	fOperating->SetFont(&operating, B_FONT_FAMILY_AND_STYLE | B_FONT_SIZE);
	fVersion->SetFont(be_plain_font, B_FONT_FAMILY_AND_STYLE);

	rgb_color text = ui_color(B_DOCUMENT_TEXT_COLOR);
	fTitle->SetHighColor(text);
	fOperating->SetHighColor(text);
	fVersion->SetHighColor(tint_color(text, B_DARKEN_2_TINT));
	if (fMark != NULL)
		fMark->ApplySize();
}
// SPDX-SnippetEnd


//	#pragma mark - CropView


CropView::CropView(BView* target, int32 left, int32 top, int32 right,
	int32 bottom)
	:
	BView("crop view", 0),
	fTarget(target),
	fCropLeft(left),
	fCropTop(top),
	fCropRight(right),
	fCropBottom(bottom)
{
	AddChild(target);
}


CropView::~CropView()
{
}


BSize
CropView::MinSize()
{
	if (fTarget == NULL)
		return BSize();

	BSize size = fTarget->MinSize();
	if (size.width != B_SIZE_UNSET)
		size.width -= fCropLeft + fCropRight;
	if (size.height != B_SIZE_UNSET)
		size.height -= fCropTop + fCropBottom;

	return size;
}


BSize
CropView::MaxSize()
{
	if (fTarget == NULL)
		return BSize();

	BSize size = fTarget->MaxSize();
	if (size.width != B_SIZE_UNSET)
		size.width -= fCropLeft + fCropRight;
	if (size.height != B_SIZE_UNSET)
		size.height -= fCropTop + fCropBottom;

	return size;
}


void
CropView::DoLayout()
{
	BView::DoLayout();

	if (fTarget == NULL)
		return;

	fTarget->MoveTo(-fCropLeft, -fCropTop);
	fTarget->ResizeTo(Bounds().Width() + fCropLeft + fCropRight,
		Bounds().Height() + fCropTop + fCropBottom);
}


//	#pragma mark - SysInfoDragger


SysInfoDragger::SysInfoDragger(BView* target)
	:
	BDragger(BRect(0, 0, 7, 7), target, B_FOLLOW_RIGHT | B_FOLLOW_BOTTOM),
	fTarget(target)
{
}


void
SysInfoDragger::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case _SHOW_DRAG_HANDLES_:
			if (fTarget != NULL)
				fTarget->Invalidate();
		default:
			BDragger::MessageReceived(message);
			break;
	}
}


//	#pragma mark - SysInfoView


SysInfoView::SysInfoView()
	:
	BAppearanceKit::BCard("AboutSystem", BAppearanceKit::B_CARD_PANEL),
	fVersionLabelView(NULL),
	fVersionInfoView(NULL),
	fCPULabelView(NULL),
	fCPUInfoView(NULL),
	fMemSizeView(NULL),
	fMemUsageView(NULL),
	fKernelDateTimeView(NULL),
	fUptimeView(NULL),
	fBuildView(NULL),
	fDragger(NULL),
	fCachedBaseWidth(kSysInfoMinWidth),
	fCachedMinWidth(kSysInfoMinWidth),
	fCachedBaseHeight(kSysInfoMinHeight),
	fCachedMinHeight(kSysInfoMinHeight)
{
	SetFlags(Flags() | B_PULSE_NEEDED);

	// Begin construction of system information controls.
	system_info sysInfo;
	get_system_info(&sysInfo);

	// Create all the various labels for system infomation.

	// OS Version / ABI
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	fVersionLabelView = _CreateLabel("oslabel",
		B_TRANSLATE("R5 Operating System"));
	fVersionInfoView = _CreateSubtext("ostext", _GetOSVersion());
	BStringView* abiView = _CreateSubtext("abitext", _GetABIVersion());
// SPDX-SnippetEnd

	// CPU count, type and clock speed
	fCPULabelView = _CreateLabel("cpulabel", _GetCPUCount(&sysInfo));
	fCPUInfoView = _CreateSubtext("cputext", _GetCPUInfo());

	// Memory size and usage
	fMemSizeView = _CreateLabel("memlabel", _GetRamSize(&sysInfo));
	fMemUsageView = _CreateSubtext("ramusagetext", _GetRamUsage(&sysInfo));

	// Kernel build time/date
	BStringView* kernelLabel = _CreateLabel("kernellabel", B_TRANSLATE("Kernel:"));
	fKernelDateTimeView = _CreateSubtext("kerneltext", _GetKernelDateTime(&sysInfo));

	// Uptime
	BStringView* uptimeLabel = _CreateLabel("uptimelabel", B_TRANSLATE("Time running:"));
	fUptimeView = new BTextView("uptimetext");
	fUptimeView->SetText(_GetUptime());
	_UpdateText(fUptimeView);
	r5_allow_wide(fUptimeView);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	BString buildLine;
	buildLine.SetToFormat(B_TRANSLATE_COMMENT("Build %" B_PRId32,
		"Build line under the system information, e.g. Build 10001"),
		(int32)R5_OS_BUILD);
	fBuildView = new BStringView("buildtext", buildLine);
	_UpdateSubtext(fBuildView);
	BFont buildFont(be_plain_font);
	buildFont.SetSize(be_plain_font->Size() * 0.85f);
	fBuildView->SetFont(&buildFont, B_FONT_FAMILY_AND_STYLE | B_FONT_SIZE);
// SPDX-SnippetEnd

	// Processors and kernel on the left, memory and time on the right.
	BGridView* grid = new BGridView(B_USE_BIG_SPACING, B_USE_BIG_SPACING);
	r5_make_transparent(grid);
	BLayoutBuilder::Grid<>((BGridLayout*)grid->GetLayout())
		.Add(r5_info_cell(fCPULabelView, fCPUInfoView), 0, 0)
		.Add(r5_info_cell(fMemSizeView, fMemUsageView), 1, 0)
		.Add(r5_info_cell(kernelLabel, fKernelDateTimeView), 0, 1)
		.Add(r5_info_cell(uptimeLabel, fUptimeView), 1, 1)
		.SetColumnWeight(0, 1.0f)
		.SetColumnWeight(1, 1.0f);

	BLayoutBuilder::Group<>((BGroupLayout*)GetLayout())
		.Add(fVersionLabelView)
		.Add(fVersionInfoView)
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		.Add(abiView)
		.Add(grid)
		.Add(fBuildView);
// SPDX-SnippetEnd

	_CreateDragger();
}


SysInfoView::~SysInfoView()
{
}


status_t
SysInfoView::Archive(BMessage* archive, bool deep) const
{
	// DO NOT record inherited class members
	status_t result = B_OK;

	// record app signature for replicant add-on loading
	if (result == B_OK)
		result = archive->AddString("add_on", kSignature);

	// record class last
	if (result == B_OK)
		result = archive->AddString("class", "SysInfoView");

	return result;
}


BArchivable*
SysInfoView::Instantiate(BMessage* archive)
{
	if (!validate_instantiation(archive, "SysInfoView"))
		return NULL;

	return new SysInfoView();
}


void
SysInfoView::AllAttached()
{
	BView::AllAttached();

	_UpdateColors();
}


void
SysInfoView::AttachedToWindow()
{
	BView::AttachedToWindow();

	Window()->SetPulseRate(500000);
	if (!_IsReplicant()) {
		fVersionLabelView->Hide();
		fVersionInfoView->Hide();
		BView* abiView = FindView("abitext");
		if (abiView != NULL)
			abiView->Hide();
		if (fDragger != NULL)
			fDragger->Hide();
	}
	DoLayout();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// In the About window the panel is frosted glass (see Draw). A child's
	// AttachedToWindow runs after its parent's, so this view is set here.
	if (!_IsReplicant() && !_OnDesktop())
		BAppearanceKit::set_view_glass(this, true);
// SPDX-SnippetEnd

	if (_IsReplicant()) {
		// if we are a replicant the parent view doesn't do this for us
		CacheInitialSize();
		// add extra height for dragger: fixed, and insets: font-dependent
		float draggerHeight = fDragger->Bounds().Height() + kDraggerMargin * 2;
		float insets = be_control_look->DefaultLabelSpacing() * 2;
		ResizeTo(fCachedMinWidth, fCachedMinHeight + draggerHeight + insets);
	}
}


void
SysInfoView::CacheInitialSize()
{
	fCachedBaseWidth = _BaseWidth();
	float insets = be_control_look->DefaultLabelSpacing() * 2;

	// increase min width based on some potentially wide string views
	fCachedMinWidth = ceilf(std::max(fCachedBaseWidth,
		fVersionLabelView->StringWidth(fVersionLabelView->Text()) + insets));
	fCachedMinWidth = ceilf(std::max(fCachedMinWidth,
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		fVersionInfoView->StringWidth(fVersionInfoView->Text()) + insets));
	fCachedMinWidth = ceilf(std::max(fCachedMinWidth,
// SPDX-SnippetEnd
		fCPUInfoView->StringWidth(fCPUInfoView->Text()) + insets));
	fCachedMinWidth = ceilf(std::max(fCachedMinWidth,
		fMemSizeView->StringWidth(fMemSizeView->Text()) + insets));

	// width is fixed, height can grow in Pulse()
	fCachedBaseHeight = _BaseHeight();

	// determine initial line count using current font
	float lineCount = ceilf(be_plain_font->StringWidth(fUptimeView->Text())
		/ (fCachedMinWidth - insets));
	float uptimeHeight = fUptimeView->LineHeight(0) * lineCount;
	fCachedMinHeight = fCachedBaseHeight + uptimeHeight;
	if (GetLayout() != NULL) {
		BSize layoutSize = GetLayout()->MinSize();
		if (layoutSize.width > fCachedMinWidth)
			fCachedMinWidth = layoutSize.width;
		if (layoutSize.height > 0)
			fCachedMinHeight = layoutSize.height;
	}

	// set view limits
	float maxWidth = _IsReplicant() ? fCachedMinWidth : B_SIZE_UNLIMITED;
	SetExplicitMinSize(BSize(fCachedMinWidth, B_SIZE_UNSET));
	SetExplicitMaxSize(BSize(maxWidth,
		_IsReplicant() ? fCachedMinHeight : B_SIZE_UNSET));
	fUptimeView->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED,
		fUptimeView->LineHeight(0)));
}


void
SysInfoView::Draw(BRect updateRect)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// In the About window the panel is frosted glass (GPU mode): its face
	// is drawn half transparent over the blur. In the CPU mode the view
	// colour is erased first, so it looks as before.
	if (!_IsReplicant() && !_OnDesktop()) {
		BRect bounds = Bounds();
		float radius = be_plain_font->Size() * 0.25f;
		rgb_color face = tint_color(ui_color(B_PANEL_BACKGROUND_COLOR),
			B_DARKEN_1_TINT);
		rgb_color border = tint_color(ui_color(B_PANEL_BACKGROUND_COLOR),
			B_DARKEN_2_TINT);
		face.alpha = 110;
		border.alpha = 170;
		PushState();
		SetDrawingMode(B_OP_ALPHA);
		SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_COMPOSITE);
		SetHighColor(face);
		FillRoundRect(bounds, radius, radius);
		SetHighColor(border);
		StrokeRoundRect(bounds, radius, radius);
		PopState();
		return;
	}
// SPDX-SnippetEnd
	BAppearanceKit::BCard::Draw(updateRect);

	// stroke a line around the view
	if (_IsReplicant() && fDragger != NULL && fDragger->AreDraggersDrawn())
		StrokeRect(Bounds());
}


void
SysInfoView::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case B_COLORS_UPDATED:
			if (_OnDesktop())
				break;

			if (message->HasColor(ui_color_name(B_PANEL_BACKGROUND_COLOR))
				|| message->HasColor(ui_color_name(B_PANEL_TEXT_COLOR))) {
				_UpdateColors();
				Invalidate();
			}
			break;

		case B_WORKSPACE_ACTIVATED:
			if (_OnDesktop()) {
				_UpdateColors();
				Invalidate();
			}
			break;

		default:
			BView::MessageReceived(message);
			break;
	}
}


void
SysInfoView::Pulse()
{
	system_info sysInfo;
	get_system_info(&sysInfo);

	fMemUsageView->SetText(_GetRamUsage(&sysInfo));
	fUptimeView->SetText(_GetUptime());

	float newHeight = fCachedBaseHeight + _UptimeHeight();
	_ResizeBy(0, newHeight - fCachedMinHeight);
	fCachedMinHeight = newHeight;

	float maxWidth = _IsReplicant() ? fCachedMinWidth : B_SIZE_UNLIMITED;
	SetExplicitMinSize(BSize(fCachedMinWidth, B_SIZE_UNSET));
	SetExplicitMaxSize(BSize(maxWidth, fCachedMinHeight));
}


void
SysInfoView::_UpdateColors()
{
	if (_OnDesktop()) {
		rgb_color textColor = (Parent()->ViewColor().Brightness()
			<= ui_color(B_DESKTOP_COLOR).Brightness() ? kWhite : kBlack);

		SetDrawingMode(B_OP_ALPHA);
		SetFlags(Flags() | B_TRANSPARENT_BACKGROUND);
		SetViewColor(B_TRANSPARENT_COLOR);
		SetLowColor(blend_color(B_TRANSPARENT_COLOR, textColor, 192));
		SetHighColor(textColor);

		BLayout* layout = GetLayout();
		int32 itemCount = layout->CountItems() - 2;
			// leave out dragger and uptime
		for (int32 index = 0; index < itemCount; index++) {
			BView* view = layout->ItemAt(index)->View();
			if (view == NULL)
				continue;

			view->SetDrawingMode(B_OP_ALPHA);
			view->SetFlags(view->Flags() | B_TRANSPARENT_BACKGROUND);
			view->SetViewColor(B_TRANSPARENT_COLOR);
			view->SetLowColor(blend_color(B_TRANSPARENT_COLOR, textColor, 192));
			view->SetHighColor(textColor);
		}

		fUptimeView->SetDrawingMode(B_OP_ALPHA);
		fUptimeView->SetFlags(fUptimeView->Flags() | B_TRANSPARENT_BACKGROUND);
		fUptimeView->SetViewColor(B_TRANSPARENT_COLOR);
		fUptimeView->SetLowColor(blend_color(B_TRANSPARENT_COLOR, textColor, 192));
		fUptimeView->SetFontAndColor(NULL, 0, &textColor);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		r5_color_system_info(this, textColor);
		if (fBuildView != NULL) {
			rgb_color buildColor = tint_color(textColor, B_LIGHTEN_1_TINT);
			fBuildView->SetDrawingMode(B_OP_ALPHA);
			fBuildView->SetFlags(fBuildView->Flags() | B_TRANSPARENT_BACKGROUND);
			fBuildView->SetViewColor(B_TRANSPARENT_COLOR);
			fBuildView->SetLowColor(blend_color(B_TRANSPARENT_COLOR,
				buildColor, 192));
			fBuildView->SetHighColor(buildColor);
		}
// SPDX-SnippetEnd
	} else {
		rgb_color textColor = ui_color(B_PANEL_TEXT_COLOR);
		r5_make_transparent(fUptimeView);
		fUptimeView->SetDrawingMode(B_OP_ALPHA);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		r5_color_system_info(this, textColor);
		if (fBuildView != NULL)
			fBuildView->SetHighColor(tint_color(textColor, B_LIGHTEN_1_TINT));
		// The panel is glass in the About window (see Draw). Its children
		// draw with alpha, as on the desktop, so no label erases a gray
		// box onto the glass; in the CPU mode that looks as before.
		if (!_IsReplicant())
			r5_glass_children(this);
// SPDX-SnippetEnd
	}
}


bool
SysInfoView::_IsReplicant() const
{
	return dynamic_cast<AboutWindow*>(Window()) == NULL;
}


bool
SysInfoView::_OnDesktop() const
{
	return Window() != NULL
		&& Window()->Look() == kDesktopWindowLook
		&& Window()->Feel() == kDesktopWindowFeel;
}


void
SysInfoView::_ResizeBy(float widthChange, float heightChange)
{
	if (!_IsReplicant() || (widthChange == 0 && heightChange == 0))
		return;

	ResizeBy(widthChange, heightChange);
	MoveBy(-widthChange, -heightChange);
}


void
SysInfoView::_ResizeTo(float width, float height)
{
	_ResizeBy(width - Bounds().Width(), height - Bounds().Height());
}


BStringView*
SysInfoView::_CreateLabel(const char* name, const char* text)
{
	BStringView* label = new BStringView(name, text);
	_UpdateLabel(label);

	return label;
}


void
SysInfoView::_UpdateLabel(BStringView* label)
{
	label->SetExplicitAlignment(BAlignment(B_ALIGN_LEFT,
		B_ALIGN_VERTICAL_UNSET));
	label->SetFont(be_bold_font, B_FONT_FAMILY_AND_STYLE);
	r5_make_transparent(label);
	r5_allow_wide(label);
}


BStringView*
SysInfoView::_CreateSubtext(const char* name, const char* text)
{
	BStringView* subtext = new BStringView(name, text);
	_UpdateSubtext(subtext);

	return subtext;
}


void
SysInfoView::_UpdateSubtext(BStringView* subtext)
{
	subtext->SetExplicitAlignment(BAlignment(B_ALIGN_LEFT,
		B_ALIGN_VERTICAL_UNSET));
	subtext->SetFont(be_plain_font, B_FONT_FAMILY_AND_STYLE);
	r5_make_transparent(subtext);
	r5_allow_wide(subtext);
}


void
SysInfoView::_UpdateText(BTextView* textView)
{
	textView->SetExplicitAlignment(BAlignment(B_ALIGN_LEFT, B_ALIGN_TOP));
	textView->SetFontAndColor(be_plain_font, B_FONT_FAMILY_AND_STYLE);
	textView->SetColorSpace(B_RGBA32);
	textView->MakeResizable(false);
	textView->MakeEditable(false);
	textView->MakeSelectable(false);
	textView->SetWordWrap(true);
	textView->SetDoesUndo(false);
	textView->SetInsets(0, 0, 0, 0);
}


void
SysInfoView::_CreateDragger()
{
	// create replicant dragger and add it as the new child 0
	fDragger = new SysInfoDragger(this);
	BPopUpMenu* popUp = new BPopUpMenu("Shelf", false, false, B_ITEMS_IN_COLUMN);
	popUp->AddItem(new BMenuItem(B_TRANSLATE("Remove replicant"),
		new BMessage(kDeleteReplicant)));
	fDragger->SetPopUp(popUp);
	AddChild(fDragger, ChildAt(0));
}


float
SysInfoView::_BaseWidth()
{
	// based on font size
	return be_plain_font->StringWidth("M") * 24;
}


float
SysInfoView::_BaseHeight()
{
	// based on line heights
	font_height plainFH;
	be_plain_font->GetHeight(&plainFH);
	font_height boldFH;
	be_bold_font->GetHeight(&boldFH);

	uint8 labels = kLabelCount;
	uint8 subtexts = kSubtextCount;
	if (Window() != NULL && !_IsReplicant()) {
		labels -= 1;
		subtexts -= 2;
	}
	return ceilf(((boldFH.ascent + boldFH.descent) * labels
		+ (plainFH.ascent + plainFH.descent) * subtexts
		+ be_control_look->DefaultLabelSpacing() * labels));
}


BString
SysInfoView::_GetOSVersion()
{
	BString revision;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#ifndef HAIKU_DISTRO_COMPATIBILITY_OFFICIAL
	revision.SetToFormat(
		B_TRANSLATE_COMMENT("Version %s • %s",
			"Version line, e.g. Version 2026.1-dev • AMD64"),
		R5_OS_VERSION, r5_arch_name());
	return revision;
#else
// SPDX-SnippetEnd
	const char* hrev = __get_haiku_revision();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	if (hrev != NULL) {
// SPDX-SnippetEnd
		revision.SetToFormat(B_TRANSLATE_COMMENT("Version: %s",
			"Version: R1 or hrev99999"), hrev);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	} else
// SPDX-SnippetEnd
		revision = B_TRANSLATE("Version:");
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#endif
// SPDX-SnippetEnd

	return revision;
}


BString
SysInfoView::_GetABIVersion()
{
	BString abiVersion;

	// the version is stored in the BEOS:APP_VERSION attribute of libbe.so
	BPath path;
	if (find_directory(B_BEOS_LIB_DIRECTORY, &path) == B_OK) {
		path.Append("libbe.so");

		BAppFileInfo appFileInfo;
		version_info versionInfo;
		BFile file;
		if (file.SetTo(path.Path(), B_READ_ONLY) == B_OK
			&& appFileInfo.SetTo(&file) == B_OK
			&& appFileInfo.GetVersionInfo(&versionInfo,
				B_APP_VERSION_KIND) == B_OK
			&& versionInfo.short_info[0] != '\0')
			abiVersion = versionInfo.short_info;
	}

	if (abiVersion.IsEmpty())
		abiVersion = B_TRANSLATE("Unknown");

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// Package ABI stays x86_64. About shows the name used for the target.
	const char* archName = B_HAIKU_ABI_NAME;
	if (strcmp(archName, "x86_64") == 0)
		archName = "AMD64";
	else if (strcmp(archName, "aarch64") == 0)
		archName = "ARM64";
	else if (strcmp(archName, "riscv64") == 0)
		archName = "RISC-V 64";
	abiVersion << " (" << archName << ")";
// SPDX-SnippetEnd

	return abiVersion;
}


BString
SysInfoView::_GetCPUCount(system_info* sysInfo)
{
	static BStringFormat format(B_TRANSLATE_COMMENT(
		"{0, plural, one{Processor:} other{# Processors:}}",
		"\"Processor:\" or \"2 Processors:\""));

	BString processorLabel;
	format.Format(processorLabel, sysInfo->cpu_count);
	return processorLabel;
}


BString
SysInfoView::_GetCPUInfo()
{
	uint32 topologyNodeCount = 0;
	cpu_topology_node_info* topology = NULL;

	get_cpu_topology_info(NULL, &topologyNodeCount);
	if (topologyNodeCount != 0)
		topology = new cpu_topology_node_info[topologyNodeCount];
	get_cpu_topology_info(topology, &topologyNodeCount);

	enum cpu_platform platform = B_CPU_UNKNOWN;
	enum cpu_vendor cpuVendor = B_CPU_VENDOR_UNKNOWN;
	uint32 cpuModel = 0;

	for (uint32 i = 0; i < topologyNodeCount; i++) {
		switch (topology[i].type) {
			case B_TOPOLOGY_ROOT:
				platform = topology[i].data.root.platform;
				break;

			case B_TOPOLOGY_PACKAGE:
				cpuVendor = topology[i].data.package.vendor;
				break;

			case B_TOPOLOGY_CORE:
				cpuModel = topology[i].data.core.model;
				break;

			default:
				break;
		}
	}

	delete[] topology;

	BString cpuType;
	cpuType << get_cpu_vendor_string(cpuVendor) << " "
		<< get_cpu_model_string(platform, cpuVendor, cpuModel)
		<< " @ " << _GetCPUFrequency();

	return cpuType;
}


BString
SysInfoView::_GetCPUFrequency()
{
	BString clockSpeed;

	long int frequency = get_rounded_cpu_speed();
	if (frequency < 1000) {
		clockSpeed.SetToFormat(B_TRANSLATE_COMMENT("%ld MHz",
			"750 Mhz (CPU clock speed)"), frequency);
	}
	else {
		clockSpeed.SetToFormat(B_TRANSLATE_COMMENT("%.2f GHz",
			"3.49 Ghz (CPU clock speed)"), frequency / 1000.0f);
	}

	return clockSpeed;
}


BString
SysInfoView::_GetRamSize(system_info* sysInfo)
{
	BString ramSize;
	ramSize.SetToFormat(B_TRANSLATE_COMMENT("%d MiB Memory:",
		"2048 MiB Memory:"), max_and_ignored_pages(sysInfo));

	return ramSize;
}


BString
SysInfoView::_GetRamUsage(system_info* sysInfo)
{
	BString ramUsage;
	BString data;
	double usedMemoryPercent = double(sysInfo->used_pages) / sysInfo->max_pages;
	status_t status = fNumberFormat.FormatPercent(data, usedMemoryPercent);

	if (status == B_OK) {
		ramUsage.SetToFormat(B_TRANSLATE_COMMENT("%d MiB used (%s)",
			"326 MiB used (16%)"), used_pages(sysInfo), data.String());
	} else {
		ramUsage.SetToFormat(B_TRANSLATE_COMMENT("%d MiB used (%d%%)",
			"326 MiB used (16%)"), used_pages(sysInfo), (int)(100 * usedMemoryPercent));
	}

	return ramUsage;
}


BString
SysInfoView::_GetKernelDateTime(system_info* sysInfo)
{
	BString kernelDateTime;

	BString buildDateTime;
	buildDateTime << sysInfo->kernel_build_date << " " << sysInfo->kernel_build_time;

	time_t buildDateTimeStamp = parsedate(buildDateTime, -1);

	if (buildDateTimeStamp > 0) {
		if (BDateTimeFormat().Format(kernelDateTime, buildDateTimeStamp,
			B_LONG_DATE_FORMAT, B_MEDIUM_TIME_FORMAT) != B_OK)
			kernelDateTime.SetTo(buildDateTime);
	} else
		kernelDateTime.SetTo(buildDateTime);

	return kernelDateTime;
}


BString
SysInfoView::_GetUptime()
{
	BDurationFormat formatter;
	BString uptimeText;

	bigtime_t uptime = system_time();
	bigtime_t now = (bigtime_t)time(NULL) * 1000000;
	formatter.Format(uptimeText, now - uptime, now);

	return uptimeText;
}


float
SysInfoView::_UptimeHeight()
{
	return fUptimeView->LineHeight(0) * fUptimeView->CountLines();
}


//	#pragma mark - AboutView


AboutView::AboutView()
	:
	BView("aboutview", B_WILL_DRAW | B_PULSE_NEEDED),
	fLogoView(NULL),
	fSysInfoView(NULL),
	fCreditsView(NULL),
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	fWhatsNewView(NULL),
	fLicensesView(NULL),
	fTabView(NULL),
// SPDX-SnippetEnd
	fLastActionTime(system_time()),
	fScrollRunner(NULL),
	fCachedMinWidth(kSysInfoMinWidth),
	fCachedMinHeight(kSysInfoMinHeight)
{
	SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNLIMITED));

	// Assign the colors, sadly this does not respect live color updates
	fTextColor = ui_color(B_DOCUMENT_TEXT_COLOR);
	fLinkColor = ui_color(B_LINK_TEXT_COLOR);
	fHaikuOrangeColor = mix_color(fTextColor, kIdealHaikuOrange, 191);
	fHaikuGreenColor = mix_color(fTextColor, kIdealHaikuGreen, 191);
	fHaikuYellowColor = mix_color(fTextColor, kIdealHaikuYellow, 191);
	fBeOSRedColor = mix_color(fTextColor, kIdealBeOSRed, 191);
	fBeOSBlueColor = mix_color(fTextColor, kIdealBeOSBlue, 191);

	SetLayout(new BGroupLayout(B_VERTICAL, B_USE_BIG_SPACING));
	BLayoutBuilder::Group<>((BGroupLayout*)GetLayout())
		.SetInsets(B_USE_BIG_SPACING)
		.Add(_CreateLogoView(), 0.0f)
		.Add(_CreateSysInfoView(), 0.0f)
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		.Add(_CreateInfoTabs())
// SPDX-SnippetEnd
		.End();
}


AboutView::~AboutView()
{
	for (PackageCreditMap::iterator it = fPackageCredits.begin();
		it != fPackageCredits.end(); it++) {

		delete it->second;
	}

	delete fScrollRunner;
	delete fCreditsView;
	delete fSysInfoView;
	delete fLogoView;
}


void
AboutView::AttachedToWindow()
{
	BView::AttachedToWindow();

	fSysInfoView->CacheInitialSize();

	float headerHeight = fLogoView->MinSize().height;
	float infoWidth = fSysInfoView->MinWidth();
	fCachedMinWidth = std::max(infoWidth, fLogoView->MinSize().width);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	fCachedMinWidth = std::max(fCachedMinWidth, r5_about_content_width());
// SPDX-SnippetEnd
	float tabHeight = 180.0f;
	fCachedMinHeight = headerHeight + fSysInfoView->MinHeight() + tabHeight;
	if (fTabView != NULL)
		fTabView->SetExplicitMinSize(BSize(fCachedMinWidth, tabHeight));

	SetEventMask(B_POINTER_EVENTS);
	DoLayout();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// Frosted glass behind the window when the windows are composed on
	// the GPU; the system information sets its own. The header and the tabs stay
	// opaque, so the text there stays easy to read.
	BAppearanceKit::set_view_glass(this, true);
// SPDX-SnippetEnd
}


void
AboutView::MouseDown(BPoint where)
{
	BRect rect(92, 26, 105, 31);
	if (rect.Contains(where))
		BMessenger(this).SendMessage('eegg');

	if (Bounds().Contains(where)) {
		fLastActionTime = system_time();
		delete fScrollRunner;
		fScrollRunner = NULL;
	}
}


void
AboutView::Pulse()
{
	float tabHeight = 180.0f;
	float newHeight = fLogoView->MinSize().height + fSysInfoView->MinHeight()
		+ tabHeight;
	if (newHeight != fCachedMinHeight) {
		if (fTabView != NULL)
			fTabView->SetExplicitMinSize(BSize(fCachedMinWidth, tabHeight));
		fCachedMinHeight = newHeight;
	}

	if (fScrollRunner == NULL && system_time() > fLastActionTime + 10000000)
		_CreateScrollRunner();
}


void
AboutView::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case B_COLORS_UPDATED:
			if (message->HasColor(ui_color_name(B_DOCUMENT_TEXT_COLOR))
				|| message->HasColor(ui_color_name(B_LINK_TEXT_COLOR))) {
				rgb_color newTextColor = ui_color(B_DOCUMENT_TEXT_COLOR);
				rgb_color newLinkColor = ui_color(B_LINK_TEXT_COLOR);
				rgb_color newOrangeColor = mix_color(newTextColor, kIdealHaikuOrange, 191);
				rgb_color newGreenColor = mix_color(newTextColor, kIdealHaikuGreen, 191);
				rgb_color newYellowColor = mix_color(newTextColor, kIdealHaikuYellow, 191);
				rgb_color newRedColor = mix_color(newTextColor, kIdealBeOSRed, 191);
				rgb_color newBlueColor = mix_color(newTextColor, kIdealBeOSBlue, 191);

				BTextView* styledViews[] = { fCreditsView, fWhatsNewView,
					fLicensesView };
				for (size_t v = 0; v < sizeof(styledViews) / sizeof(styledViews[0]); v++) {
					if (styledViews[v] == NULL)
						continue;
					text_run_array* runArray = styledViews[v]->RunArray(0, INT32_MAX);
					if (runArray == NULL)
						continue;
					for (int32 i = 0; i < runArray->count; i++) {
						if (runArray->runs[i].color == fTextColor)
							runArray->runs[i].color = newTextColor;
						else if (runArray->runs[i].color == fLinkColor)
							runArray->runs[i].color = newLinkColor;
						else if (runArray->runs[i].color == fHaikuOrangeColor
							|| runArray->runs[i].color == kIdealHaikuOrange)
							runArray->runs[i].color = newOrangeColor;
						else if (runArray->runs[i].color == fHaikuGreenColor
							|| runArray->runs[i].color == kIdealHaikuGreen)
							runArray->runs[i].color = newGreenColor;
						else if (runArray->runs[i].color == fHaikuYellowColor
							|| runArray->runs[i].color == kIdealHaikuYellow)
							runArray->runs[i].color = newYellowColor;
						else if (runArray->runs[i].color == fBeOSRedColor
							|| runArray->runs[i].color == kIdealBeOSRed)
							runArray->runs[i].color = newRedColor;
						else if (runArray->runs[i].color == fBeOSBlueColor
							|| runArray->runs[i].color == kIdealBeOSBlue)
							runArray->runs[i].color = newBlueColor;
					}
					styledViews[v]->SetRunArray(0, INT32_MAX, runArray);
					styledViews[v]->FreeRunArray(runArray);
				}

				fTextColor = newTextColor;
				fLinkColor = newLinkColor;
				fHaikuOrangeColor = newOrangeColor;
				fHaikuGreenColor = newGreenColor;
				fHaikuYellowColor = newYellowColor;
				fBeOSRedColor = newRedColor;
				fBeOSBlueColor = newBlueColor;
			}
			break;

		case kMsgScrollCreditsView:
		{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			if (fTabView != NULL && fTabView->Selection() != 0)
				break;
// SPDX-SnippetEnd
			BScrollBar* scrollBar = fCreditsView->ScrollBar(B_VERTICAL);
			if (scrollBar == NULL)
				break;
			float min;
			float max;
			scrollBar->GetRange(&min, &max);
			if (scrollBar->Value() < max)
				fCreditsView->ScrollBy(0, 1);

			break;
		}

		case 'eegg':
		{
			printf("Easter egg\n");
			PickRandomHaiku();
			break;
		}

		default:
			BView::MessageReceived(message);
			break;
	}
}


void
AboutView::AddCopyrightEntry(const char* name, const char* text,
	const char* url)
{
	AddCopyrightEntry(name, text, StringVector(), StringVector(), url);
}


void
AboutView::AddCopyrightEntry(const char* name, const char* text,
	const StringVector& licenses, const StringVector& sources,
	const char* url)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	HyperTextView* views[] = { fCreditsView, fLicensesView };
	int32 viewCount = fLicensesView != NULL ? 2 : 1;
	for (int32 viewIndex = 0; viewIndex < viewCount; viewIndex++) {
		HyperTextView* view = views[viewIndex];
		if (view == NULL)
			continue;
		BFont font(be_bold_font);
		//font.SetSize(be_bold_font->Size());
		font.SetFace(B_BOLD_FACE | B_ITALIC_FACE);
	
		view->SetFontAndColor(&font, B_FONT_ALL, &fHaikuYellowColor);
		view->Insert(name);
		view->Insert("\n");
		view->SetFontAndColor(be_plain_font, B_FONT_ALL, &fTextColor);
		view->Insert(text);
		view->Insert("\n");
	
		if (licenses.CountStrings() > 0) {
			if (licenses.CountStrings() > 1)
				view->Insert(B_TRANSLATE("Licenses: "));
			else
				view->Insert(B_TRANSLATE("License: "));
	
			for (int32 i = 0; i < licenses.CountStrings(); i++) {
				const char* license = licenses.StringAt(i);
	
				if (i > 0)
					view->Insert(", ");
	
				BString licenseName;
				BString licenseURL;
				parse_named_url(license, licenseName, licenseURL);
	
				BPath licensePath;
				if (_GetLicensePath(licenseURL, licensePath) == B_OK) {
					view->InsertHyperText(B_TRANSLATE_NOCOLLECT(licenseName),
						new OpenFileAction(licensePath.Path()));
				} else
					view->Insert(licenseName);
			}
	
			view->Insert("\n");
// SPDX-SnippetEnd
		}
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	
		if (sources.CountStrings() > 0) {
			view->Insert(B_TRANSLATE("Source Code: "));
	
			for (int32 i = 0; i < sources.CountStrings(); i++) {
				const char* source = sources.StringAt(i);
	
				if (i > 0)
					view->Insert(", ");
	
				BString urlName;
				BString urlAddress;
				parse_named_url(source, urlName, urlAddress);
	
				view->SetFontAndColor(be_plain_font, B_FONT_ALL,
					&fLinkColor);
				view->InsertHyperText(urlName,
					new URLAction(urlAddress));
			}
	
			view->Insert("\n");
		}
	
		if (url) {
// SPDX-SnippetEnd
			BString urlName;
			BString urlAddress;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			parse_named_url(url, urlName, urlAddress);
	
			view->SetFontAndColor(be_plain_font, B_FONT_ALL,
// SPDX-SnippetEnd
				&fLinkColor);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			view->InsertHyperText(urlName,
// SPDX-SnippetEnd
				new URLAction(urlAddress));
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			view->Insert("\n");
// SPDX-SnippetEnd
		}
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		view->Insert("\n");
		}
// SPDX-SnippetEnd
}


void
AboutView::PickRandomHaiku()
{
	BPath path;
	if (find_directory(B_SYSTEM_DATA_DIRECTORY, &path) != B_OK)
		path = "/system/data";
	path.Append("fortunes");
	path.Append("Haiku");

	BFile fortunes(path.Path(), B_READ_ONLY);
	struct stat st;
	if (fortunes.InitCheck() < B_OK)
		return;
	if (fortunes.GetStat(&st) < B_OK)
		return;

	char* buff = (char*)malloc((size_t)st.st_size + 1);
	if (buff == NULL)
		return;

	buff[(size_t)st.st_size] = '\0';
	BList haikuList;
	if (fortunes.Read(buff, (size_t)st.st_size) == (ssize_t)st.st_size) {
		char* p = buff;
		while (p && *p) {
			char* e = strchr(p, '%');
			BString* s = new BString(p, e ? (e - p) : -1);
			haikuList.AddItem(s);
			p = e;
			if (p && (*p == '%'))
				p++;
			if (p && (*p == '\n'))
				p++;
		}
	}
	free(buff);

	if (haikuList.CountItems() < 1)
		return;

	BString* s = (BString*)haikuList.ItemAt(rand() % haikuList.CountItems());
	BFont font(be_bold_font);
	font.SetSize(be_bold_font->Size());
	font.SetFace(B_BOLD_FACE | B_ITALIC_FACE);
	fCreditsView->SelectAll();
	fCreditsView->Delete();
	fCreditsView->SetFontAndColor(&font, B_FONT_ALL, &fTextColor);
	fCreditsView->Insert(s->String());
	fCreditsView->Insert("\n");
	while ((s = (BString*)haikuList.RemoveItem((int32)0)))
		delete s;
}


void
AboutView::_CreateScrollRunner()
{
#if 0
	BMessage scroll(kMsgScrollCreditsView);
	fScrollRunner = new(std::nothrow) BMessageRunner(this, &scroll, 25000, -1);
#endif
}


BView*
AboutView::_CreateLogoView()
{
	fLogoView = new(std::nothrow) R5Header();

	return fLogoView;
}


SysInfoView*
AboutView::_CreateSysInfoView()
{
	fSysInfoView = new(std::nothrow) SysInfoView();

	return fSysInfoView;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
BView*
AboutView::_CreateInfoTabs()
{
	fLicensesView = new HyperTextView("licenses");
	fLicensesView->SetFlags(fLicensesView->Flags() | B_FRAME_EVENTS);
	fLicensesView->SetStylable(true);
	fLicensesView->MakeEditable(false);
	fLicensesView->SetWordWrap(true);
	fLicensesView->SetInsets(8, 8, 8, 8);
	fLicensesView->SetViewUIColor(B_DOCUMENT_BACKGROUND_COLOR);
	_FillLicenses();

	CropView* credits = _CreateCreditsView();

	fWhatsNewView = new HyperTextView("whatsnew");
	fWhatsNewView->SetFlags(fWhatsNewView->Flags() | B_FRAME_EVENTS);
	fWhatsNewView->SetStylable(true);
	fWhatsNewView->MakeEditable(false);
	fWhatsNewView->SetWordWrap(true);
	fWhatsNewView->SetInsets(8, 8, 8, 8);
	fWhatsNewView->SetViewUIColor(B_DOCUMENT_BACKGROUND_COLOR);
	_FillWhatsNew();

	BScrollView* newsScroller = new BScrollView("whatsNewScroller",
		fWhatsNewView, B_WILL_DRAW | B_FRAME_EVENTS, false, true,
		B_PLAIN_BORDER);

	fTabView = new BTabView("aboutTabs", B_WIDTH_FROM_LABEL);
	fTabView->SetViewColor(B_TRANSPARENT_COLOR);
	fTabView->SetLowUIColor(B_PANEL_BACKGROUND_COLOR);
	fTabView->AddTab(newsScroller);
	fTabView->TabAt(0)->SetLabel(B_TRANSLATE("What's new"));
	fTabView->AddTab(credits);
	fTabView->TabAt(1)->SetLabel(B_TRANSLATE("Credits"));

	BScrollView* licenseScroller = new BScrollView("licenseScroller",
		fLicensesView, B_WILL_DRAW | B_FRAME_EVENTS, false, true,
		B_PLAIN_BORDER);
	fTabView->AddTab(licenseScroller);
	fTabView->TabAt(2)->SetLabel(B_TRANSLATE("Licenses"));
	return fTabView;
}


void
AboutView::_FillWhatsNew()
{
	R5About::TextColors colors = {
		fTextColor, fLinkColor, fHaikuOrangeColor, fHaikuGreenColor,
		fHaikuYellowColor, fBeOSRedColor, fBeOSBlueColor
	};
	R5About::FillWhatsNew(fWhatsNewView, colors);
}


void
AboutView::_FillLicenses()
{
	R5About::TextColors colors = {
		fTextColor, fLinkColor, fHaikuOrangeColor, fHaikuGreenColor,
		fHaikuYellowColor, fBeOSRedColor, fBeOSBlueColor
	};
	R5About::FillLicenses(fLicensesView, colors);
}

// SPDX-SnippetEnd
CropView*
AboutView::_CreateCreditsView()
{
	// Begin construction of the credits view
	fCreditsView = new HyperTextView("credits");
	fCreditsView->SetFlags(fCreditsView->Flags() | B_FRAME_EVENTS);
	fCreditsView->SetStylable(true);
	fCreditsView->MakeEditable(false);
	fCreditsView->SetWordWrap(true);
	fCreditsView->SetInsets(5, 5, 5, 5);
	fCreditsView->SetViewUIColor(B_DOCUMENT_BACKGROUND_COLOR);

	BScrollView* creditsScroller = new BScrollView("creditsScroller",
		fCreditsView, B_WILL_DRAW | B_FRAME_EVENTS, false, true,
		B_PLAIN_BORDER);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	R5About::TextColors colors = {
		fTextColor, fLinkColor, fHaikuOrangeColor, fHaikuGreenColor,
		fHaikuYellowColor, fBeOSRedColor, fBeOSBlueColor
	};
	R5About::FillCredits(fCreditsView, colors, false, true);
// SPDX-SnippetEnd

	return new CropView(creditsScroller, 0, 1, 1, 1);
}


status_t
AboutView::_GetLicensePath(const char* license, BPath& path)
{
	BPathFinder pathFinder;
	BStringList paths;
	struct stat st;

	status_t error = pathFinder.FindPaths(B_FIND_PATH_DATA_DIRECTORY,
		"licenses", paths);

	for (int i = 0; i < paths.CountStrings(); ++i) {
		if (error == B_OK && path.SetTo(paths.StringAt(i)) == B_OK
			&& path.Append(license) == B_OK
			&& lstat(path.Path(), &st) == 0) {
			return B_OK;
		}
	}

	path.Unset();
	return B_ENTRY_NOT_FOUND;
}


void
AboutView::_AddCopyrightsFromAttribute()
{
#ifdef __HAIKU__
	// open the app executable file
	char appPath[B_PATH_NAME_LENGTH];
	int appFD;
	if (BPrivate::get_app_path(appPath) != B_OK
		|| (appFD = open(appPath, O_RDONLY)) < 0) {
		return;
	}

	// open the attribute
	int attrFD = fs_fopen_attr(appFD, "COPYRIGHTS", B_STRING_TYPE, O_RDONLY);
	close(appFD);
	if (attrFD < 0)
		return;

	// attach it to a FILE
	FileCloser attrFile(fdopen(attrFD, "r"));
	if (!attrFile.IsSet()) {
		close(attrFD);
		return;
	}

	// read and parse the copyrights
	BMessage package;
	BString fieldName;
	BString fieldValue;
	char lineBuffer[LINE_MAX];
	while (char* line
		= fgets(lineBuffer, sizeof(lineBuffer), attrFile.Get())) {
		// chop off line break
		size_t lineLen = strlen(line);
		if (lineLen > 0 && line[lineLen - 1] == '\n')
			line[--lineLen] = '\0';

		// flush previous field, if a new field begins, otherwise append
		if (lineLen == 0 || !isspace(line[0])) {
			// new field -- flush the previous one
			if (fieldName.Length() > 0) {
				fieldValue = trim_string(fieldValue.String(),
					fieldValue.Length());
				package.AddString(fieldName.String(), fieldValue);
				fieldName = "";
			}
		} else if (fieldName.Length() > 0) {
			// append to current field
			fieldValue += line;
			continue;
		} else {
			// bogus line -- ignore
			continue;
		}

		if (lineLen == 0)
			continue;

		// parse new field
		char* colon = strchr(line, ':');
		if (colon == NULL) {
			// bogus line -- ignore
			continue;
		}

		fieldName.SetTo(line, colon - line);
		fieldName = trim_string(line, colon - line);
		if (fieldName.Length() == 0) {
			// invalid field name
			continue;
		}

		fieldValue = colon + 1;

		if (fieldName == "Package") {
			// flush the current package
			_AddPackageCredit(PackageCredit(package));
			package.MakeEmpty();
		}
	}

	// flush current package
	_AddPackageCredit(PackageCredit(package));
#endif
}


void
AboutView::_AddPackageCreditEntries()
{
	// sort the packages case-insensitively
	PackageCredit* packages[fPackageCredits.size()];
	int32 count = 0;
	for (PackageCreditMap::iterator it = fPackageCredits.begin();
			it != fPackageCredits.end(); ++it) {
		packages[count++] = it->second;
	}

	if (count > 1) {
		std::sort(packages, packages + count,
			&PackageCredit::NameLessInsensitive);
	}

	// add the credits
	BString text;
	for (int32 i = 0; i < count; i++) {
		PackageCredit* package = packages[i];

		text.SetTo(package->CopyrightAt(0));
		int32 count = package->CountCopyrights();
		for (int32 i = 1; i < count; i++)
			text << "\n" << package->CopyrightAt(i);

		AddCopyrightEntry(package->PackageName(), text.String(),
			package->Licenses(), package->Sources(), package->URL());
	}
}


void
AboutView::_AddPackageCredit(const PackageCredit& package)
{
	if (!package.IsValid())
		return;

	PackageCreditMap::iterator it = fPackageCredits.find(package.PackageName());
	if (it != fPackageCredits.end()) {
		// If the new package credit isn't "better" than the old one, ignore it.
		PackageCredit* oldPackage = it->second;
		if (!package.IsBetterThan(*oldPackage))
			return;

		// replace the old credit
		fPackageCredits.erase(it);
		delete oldPackage;
	}

	fPackageCredits[package.PackageName()] = new PackageCredit(package);
}


//	#pragma mark - static functions


static int
ignored_pages(system_info* sysInfo)
{
	return (int)round(sysInfo->ignored_pages * B_PAGE_SIZE / 1048576.0);
}


static int
max_pages(system_info* sysInfo)
{
	return (int)round(sysInfo->max_pages * B_PAGE_SIZE / 1048576.0);
}


static int
max_and_ignored_pages(system_info* sysInfo)
{
	return max_pages(sysInfo) + ignored_pages(sysInfo);
}


static int
used_pages(system_info* sysInfo)
{
	return (int)round(sysInfo->used_pages * B_PAGE_SIZE / 1048576.0);
}


//	#pragma mark - main


int
main()
{
	AboutApp app;
	app.Run();

	return 0;
}
