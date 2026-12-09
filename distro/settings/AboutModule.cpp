/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * About R5 overview page in Settings (issue #4720).
 */


#include "SettingsFont.h"
#include "SettingsModule.h"

#include <ActionCard.h>
#include <Bitmap.h>
#include <Card.h>
#include <Catalog.h>
#include <Entry.h>
#include <Font.h>
#include <GridView.h>
#include <GroupLayout.h>
#include <LayoutBuilder.h>
#include <Message.h>
#include <MessageRunner.h>
#include <OS.h>
#include <R5Icons.h>
#include <R5Pebble.h>
#include <R5UI.h>
#include <Roster.h>
#include <String.h>
#include <Window.h>
#include <WindowEffects.h>

#include <system/r5_os_version.h>

#include <math.h>
#include <new>
#include <string.h>

#include "about_icons.inc"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Settings: About"


static const uint32 kMsgOpenWhatsNew = 'r5wn';
static const uint32 kMsgOpenCredits = 'r5cr';
static const uint32 kMsgOpenLicenses = 'r5li';
static const uint32 kMsgOpenGitHub = 'r5gh';
static const uint32 kMsgAnimTick = 'r5at';

static const char* kGitHubURL = "https://github.com/r5-operating-system/r5os";
static const char* kWebPositiveSignature = "application/x-vnd.Haiku-WebPositive";

static const bigtime_t kFadeDuration = 700000;		// 0.7 s
static const bigtime_t kTickInterval = 16667;		// ~60 fps


static float
unit()
{
	return be_plain_font->Size() / 13.0f;
}


static const char*
architecture_name()
{
#if defined(__x86_64__)
	return "AMD64";
#elif defined(__aarch64__)
	return "ARM64";
#elif defined(__riscv)
	return "RISC-V 64";
#else
	return "64-bit";
#endif
}


static BString
kernel_line()
{
	system_info info;
	if (get_system_info(&info) != B_OK)
		return BString(B_TRANSLATE("Kernel"));
	const char* name = info.kernel_name;
	if (strncmp(name, "kernel_", 7) == 0)
		name += 7;
	BString text(B_TRANSLATE("Kernel %name%"));
	text.ReplaceFirst("%name%", name);
	if (info.kernel_build_date[0] != '\0') {
		text << ", ";
		text << info.kernel_build_date;
		if (info.kernel_build_time[0] != '\0') {
			text << " ";
			text << info.kernel_build_time;
		}
	}
	return text;
}


// Low BCard header: the R5 pebble on the left (R5Pebble.h, the one pebble
// source; it fades in over 0.7 s, then stands still), "R5 Operating System",
// "Version ... • Arch • Build N", and the small Kernel line underneath.
class AboutHeaderCard : public BAppearanceKit::BCard {
public:
								AboutHeaderCard();
	virtual						~AboutHeaderCard();
	virtual	void				AttachedToWindow();
	virtual	void				DetachedFromWindow();
	virtual	void				Show();
	virtual	void				Hide();
	virtual	void				Draw(BRect updateRect);
	virtual	void				MessageReceived(BMessage* message);
	virtual	BSize				MinSize();
	virtual	BSize				MaxSize();
	virtual	BSize				PreferredSize();

private:
			void				_StartAnimation();
			void				_StopAnimation();
			BRect				_PebbleRect() const;
			void				_DrawPebble(BRect rect);
			float				_Height() const;

			BMessageRunner*		fRunner;
			bigtime_t			fStartTime;
			bool				fAnimDone;
			BString				fVersionLine;
			BString				fKernelLine;
			BBitmap*			fPebble;
			float				fPebbleSide;
			BBitmap*			fFaded;
};


AboutHeaderCard::AboutHeaderCard()
	:
	BCard("about-header", BAppearanceKit::B_CARD_DOCUMENT),
	fRunner(NULL),
	fStartTime(0),
	fAnimDone(false),
	fPebble(NULL),
	fPebbleSide(0),
	fFaded(NULL)
{
	SetLayout(NULL);
	SetFlags(Flags() | B_WILL_DRAW | B_FULL_UPDATE_ON_RESIZE);

	fVersionLine.SetToFormat("Version %s • %s • Build %d",
		R5_OS_VERSION, architecture_name(), (int)R5_OS_BUILD);
	fKernelLine = kernel_line();
	SetExplicitAlignment(BAlignment(B_ALIGN_USE_FULL_WIDTH, B_ALIGN_TOP));
}


AboutHeaderCard::~AboutHeaderCard()
{
	_StopAnimation();
	delete fPebble;
	delete fFaded;
}


void
AboutHeaderCard::AttachedToWindow()
{
	BCard::AttachedToWindow();
	if (!IsHidden())
		_StartAnimation();
}


void
AboutHeaderCard::DetachedFromWindow()
{
	_StopAnimation();
	BCard::DetachedFromWindow();
}


void
AboutHeaderCard::Show()
{
	BCard::Show();
	_StartAnimation();
}


void
AboutHeaderCard::Hide()
{
	_StopAnimation();
	BCard::Hide();
}


void
AboutHeaderCard::_StartAnimation()
{
	_StopAnimation();
	if ((BAppearanceKit::window_effects()
			& BAppearanceKit::B_WINDOW_ANIMATIONS) == 0) {
		fAnimDone = true;
		Invalidate(_PebbleRect());
		return;
	}
	fAnimDone = false;
	fStartTime = system_time();
	BMessage tick(kMsgAnimTick);
	fRunner = new(std::nothrow) BMessageRunner(BMessenger(this), &tick,
		kTickInterval);
	Invalidate(_PebbleRect());
}


void
AboutHeaderCard::_StopAnimation()
{
	delete fRunner;
	fRunner = NULL;
}


BRect
AboutHeaderCard::_PebbleRect() const
{
	float u = unit();
	float padX = roundf(u * 16.0f);
	float side = roundf(u * 50.0f);
	float top = floorf((Bounds().Height() + 1.0f - side) * 0.5f);
	return BRect(padX, top, padX + side - 1.0f, top + side - 1.0f);
}


void
AboutHeaderCard::_DrawPebble(BRect rect)
{
	// The one pebble (R5Pebble.h), drawn 1:1 at whole pixels, never scaled.
	// Its only movement is a fade (owner, 9 Dec 2026): the faded copy keeps
	// the pebble's own alpha, scaled.
	float side = rect.Width() + 1.0f;
	uint8 alpha = 255;
	if (!fAnimDone && fRunner != NULL) {
		bigtime_t elapsed = system_time() - fStartTime;
		if (elapsed < 0)
			elapsed = 0;
		if (elapsed < kFadeDuration) {
			float t = (float)elapsed / (float)kFadeDuration;
			float eased = 1.0f - powf(1.0f - t, 3.0f);
			alpha = (uint8)roundf(255.0f * eased);
		}
	}
	if (alpha == 0)
		return;

	float drawn = floorf(side + 0.5f);
	if (fPebble == NULL || fPebbleSide != drawn) {
		delete fPebble;
		fPebble = r5_pebble_bitmap(drawn);
		fPebbleSide = drawn;
	}
	if (fPebble == NULL)
		return;

	const BBitmap* bitmap = fPebble;
	if (alpha < 255) {
		if (fFaded == NULL || fFaded->Bounds() != fPebble->Bounds()) {
			delete fFaded;
			fFaded = new(std::nothrow) BBitmap(fPebble->Bounds(), 0, B_RGBA32);
		}
		if (fFaded != NULL && fFaded->InitCheck() == B_OK
			&& fFaded->BitsLength() == fPebble->BitsLength()) {
			const uint8* source = (const uint8*)fPebble->Bits();
			uint8* target = (uint8*)fFaded->Bits();
			int32 length = fPebble->BitsLength();
			for (int32 i = 0; i + 3 < length; i += 4) {
				target[i] = source[i];
				target[i + 1] = source[i + 1];
				target[i + 2] = source[i + 2];
				target[i + 3] = (uint8)((source[i + 3] * alpha + 127) / 255);
			}
			bitmap = fFaded;
		}
	}

	BRect bounds = bitmap->Bounds();
	BPoint where(floorf(rect.left + (side - (bounds.Width() + 1)) / 2),
		floorf(rect.top + (side - (bounds.Height() + 1)) / 2));
	PushState();
	SetDrawingMode(B_OP_ALPHA);
	SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);
	DrawBitmap(bitmap, where);
	PopState();
}


float
AboutHeaderCard::_Height() const
{
	float u = unit();
	BFont titleFont(be_bold_font);
	titleFont.SetSize(u * 20.0f);
	BFont versionFont(be_plain_font);
	versionFont.SetSize(u * 12.5f);
	BFont kernelFont(be_plain_font);
	kernelFont.SetSize(u * 11.0f);
	font_height th, vh, kh;
	titleFont.GetHeight(&th);
	versionFont.GetHeight(&vh);
	kernelFont.GetHeight(&kh);
	float textHeight = (th.ascent + th.descent) + u * 3.0f
		+ (vh.ascent + vh.descent) + u * 2.0f
		+ (kh.ascent + kh.descent);
	float iconHeight = roundf(u * 50.0f);
	float body = textHeight > iconHeight ? textHeight : iconHeight;
	return ceilf(body + u * 14.0f * 2.0f);
}


BSize
AboutHeaderCard::MinSize()
{
	return BSize(280, _Height());
}


BSize
AboutHeaderCard::MaxSize()
{
	return BSize(B_SIZE_UNLIMITED, _Height());
}


BSize
AboutHeaderCard::PreferredSize()
{
	return MinSize();
}


void
AboutHeaderCard::MessageReceived(BMessage* message)
{
	if (message->what == kMsgAnimTick) {
		bigtime_t elapsed = system_time() - fStartTime;
		if (elapsed >= kFadeDuration) {
			fAnimDone = true;
			_StopAnimation();
		}
		Invalidate(_PebbleRect());
		return;
	}
	if (message->what == B_FONTS_UPDATED || message->what == B_COLORS_UPDATED) {
		delete fPebble;
		fPebble = NULL;
		InvalidateLayout();
		Invalidate();
	}
	BCard::MessageReceived(message);
}


void
AboutHeaderCard::Draw(BRect updateRect)
{
	BCard::Draw(updateRect);
	_DrawPebble(_PebbleRect());

	float u = unit();
	float padX = roundf(u * 16.0f);
	float iconSide = roundf(u * 50.0f);
	float left = padX + iconSide + roundf(u * 16.0f);
	float room = Bounds().right - padX - left;
	if (room < u * 20.0f)
		room = u * 20.0f;

	BFont boldTitle(be_bold_font);
	boldTitle.SetSize(u * 20.0f);
	BFont plainTitle(be_plain_font);
	plainTitle.SetSize(u * 20.0f);
	BFont versionFont(be_plain_font);
	versionFont.SetSize(u * 12.5f);
	BFont kernelFont(be_plain_font);
	kernelFont.SetSize(u * 11.0f);

	font_height th, vh, kh;
	boldTitle.GetHeight(&th);
	versionFont.GetHeight(&vh);
	kernelFont.GetHeight(&kh);

	float block = (th.ascent + th.descent) + u * 3.0f
		+ (vh.ascent + vh.descent) + u * 2.0f
		+ (kh.ascent + kh.descent);
	float y = floorf((Bounds().Height() + 1.0f - block) * 0.5f) + th.ascent;

	rgb_color docBg = ui_color(B_DOCUMENT_BACKGROUND_COLOR);
	rgb_color docText = ui_color(B_DOCUMENT_TEXT_COLOR);

	SetFont(&boldTitle);
	SetHighColor(docText);
	const char* r5 = "R5";
	DrawString(r5, BPoint(left, y));
	float r5Width = boldTitle.StringWidth(r5);

	SetFont(&plainTitle);
	DrawString(" Operating System", BPoint(left + r5Width, y));

	y += th.descent + u * 3.0f + vh.ascent;
	BString version(fVersionLine);
	versionFont.TruncateString(&version, B_TRUNCATE_END, room);
	SetFont(&versionFont);
	SetHighColor(mix_color(docBg, docText, 175));
	DrawString(version.String(), BPoint(left, y));

	y += vh.descent + u * 2.0f + kh.ascent;
	BString kernel(fKernelLine);
	kernelFont.TruncateString(&kernel, B_TRUNCATE_END, room);
	SetFont(&kernelFont);
	SetHighColor(mix_color(docBg, docText, 140));
	DrawString(kernel.String(), BPoint(left, y));

	SetFont(be_plain_font);
}


class AboutOverviewView : public BView {
public:
								AboutOverviewView(SettingsContext* context);
	virtual	void				AttachedToWindow();
	virtual	void				MessageReceived(BMessage* message);

private:
			void				_ReloadIcons();

			SettingsContext*	fContext;
			AboutHeaderCard*	fHeader;
			BAppearanceKit::BActionCard* fWhatsNew;
			BAppearanceKit::BActionCard* fCredits;
			BAppearanceKit::BActionCard* fLicenses;
			BAppearanceKit::BActionCard* fGitHub;
};


AboutOverviewView::AboutOverviewView(SettingsContext* context)
	:
	BView("about-overview", 0),
	fContext(context),
	fHeader(NULL),
	fWhatsNew(NULL),
	fCredits(NULL),
	fLicenses(NULL),
	fGitHub(NULL)
{
	SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	float u = unit();

	fHeader = new AboutHeaderCard();

	fWhatsNew = new BAppearanceKit::BActionCard("whatsnew",
		new BMessage(kMsgOpenWhatsNew));
	fWhatsNew->SetTitle(B_TRANSLATE("What's new"));
	fWhatsNew->SetSummary(B_TRANSLATE("Changes in each build"));

	fCredits = new BAppearanceKit::BActionCard("credits",
		new BMessage(kMsgOpenCredits));
	fCredits->SetTitle(B_TRANSLATE("Credits"));
	fCredits->SetSummary(B_TRANSLATE("The people who made R5"));

	fLicenses = new BAppearanceKit::BActionCard("licenses",
		new BMessage(kMsgOpenLicenses));
	fLicenses->SetTitle(B_TRANSLATE("License info"));
	fLicenses->SetSummary(B_TRANSLATE("Licenses of the parts in R5"));

	fGitHub = new BAppearanceKit::BActionCard("github",
		new BMessage(kMsgOpenGitHub));
	fGitHub->SetTitle(B_TRANSLATE("GitHub \xe2\x86\x97"));
	fGitHub->SetSummary(B_TRANSLATE("Source code, issues and plans"));

	_ReloadIcons();

	BGridView* grid = new BGridView(u * 10.0f, u * 10.0f);
	grid->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	grid->GridLayout()->SetRowWeight(0, 1.0f);
	grid->GridLayout()->SetRowWeight(1, 1.0f);
	grid->GridLayout()->AddView(fWhatsNew, 0, 0);
	grid->GridLayout()->AddView(fCredits, 1, 0);
	grid->GridLayout()->AddView(fLicenses, 0, 1);
	grid->GridLayout()->AddView(fGitHub, 1, 1);

	// As on Home: the two card rows share the free height down to the
	// bottom of the page. When the window is too small, the page
	// scrollbar takes over. No glue under the grid.
	BLayoutBuilder::Group<>(this, B_VERTICAL, u * 10.0f)
		.Add(fHeader, 0.0f)
		.Add(grid, 1.0f);
}


void
AboutOverviewView::_ReloadIcons()
{
	float side = roundf(unit() * 44.0f);

	BBitmap* newsIcon = r5_vector_icon_bitmap(kIconNewsFeed,
		sizeof(kIconNewsFeed), side);
	if (fWhatsNew != NULL)
		fWhatsNew->SetIcon(newsIcon);
	delete newsIcon;

	BBitmap* creditsIcon = r5_vector_icon_bitmap(kIconFolderPeople,
		sizeof(kIconFolderPeople), side);
	if (fCredits != NULL)
		fCredits->SetIcon(creditsIcon);
	delete creditsIcon;

	BBitmap* licensesIcon = r5_vector_icon_bitmap(kIconScroll,
		sizeof(kIconScroll), side);
	if (fLicenses != NULL)
		fLicenses->SetIcon(licensesIcon);
	delete licensesIcon;

	BBitmap* githubIcon = r5_mime_icon_bitmap(kWebPositiveSignature, side);
	if (fGitHub != NULL)
		fGitHub->SetIcon(githubIcon);
	delete githubIcon;
}


void
AboutOverviewView::AttachedToWindow()
{
	BView::AttachedToWindow();
	if (fWhatsNew != NULL)
		fWhatsNew->SetTarget(this);
	if (fCredits != NULL)
		fCredits->SetTarget(this);
	if (fLicenses != NULL)
		fLicenses->SetTarget(this);
	if (fGitHub != NULL)
		fGitHub->SetTarget(this);
}


void
AboutOverviewView::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgOpenWhatsNew:
			if (fContext != NULL)
				fContext->OpenPage("whatsnew");
			break;
		case kMsgOpenCredits:
			if (fContext != NULL)
				fContext->OpenPage("credits");
			break;
		case kMsgOpenLicenses:
			if (fContext != NULL)
				fContext->OpenPage("licenses");
			break;
		case kMsgOpenGitHub: {
			entry_ref ref;
			if (get_ref_for_path("/bin/open", &ref) == B_OK) {
				const char* args[] = { kGitHubURL, NULL };
				be_roster->Launch(&ref, 1, args);
			}
			break;
		}
		case B_FONTS_UPDATED:
			_ReloadIcons();
			BView::MessageReceived(message);
			break;
		default:
			BView::MessageReceived(message);
			break;
	}
}


class AboutModule : public SettingsModule {
public:
	virtual	const char*			Identifier() const { return "about"; }
	virtual	const char*			Name() const { return B_TRANSLATE("About R5"); }
	virtual	const char*			Category() const { return "about"; }
	virtual	const char*			Description() const
		{ return B_TRANSLATE("Version and build of this system"); }
	virtual	const char*			Keywords() const
		{ return B_TRANSLATE_COMMENT(
			"about r5 version build kernel operating system github",
			"Search words, separated by spaces. Keep the English words and add "
			"words in your language."); }
	virtual	bool				CanSave() const { return false; }

	virtual	BView*				CreateView(SettingsContext* context,
									BRect frame)
	{
		(void)frame;
		return new AboutOverviewView(context);
	}

	virtual	status_t			LoadSettings(SettingsContext*) { return B_OK; }
	virtual	status_t			SaveSettings(SettingsContext*) { return B_OK; }
	virtual	status_t			RevertSettings(SettingsContext*) { return B_OK; }
};


extern "C" _EXPORT int32
settings_api_version()
{
	return kSettingsApiVersion;
}


extern "C" _EXPORT SettingsModule*
instantiate_settings_module()
{
	return new AboutModule();
}
