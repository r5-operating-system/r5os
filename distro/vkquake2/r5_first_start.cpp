/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * First-start window for vkQuake2 on R5, built with libr5ui (BAppearanceKit)
 * and libr5icons.
 */
#include "r5_first_start.h"
#include "r5_platform.h"

#include <ActionCard.h>
#include <Application.h>
#include <Bitmap.h>
#include <Button.h>
#include <Directory.h>
#include <Entry.h>
#include <FilePanel.h>
#include <FindDirectory.h>
#include <Font.h>
#include <LayoutBuilder.h>
#include <Message.h>
#include <Messenger.h>
#include <OS.h>
#include <PageHeader.h>
#include <Path.h>
#include <R5Icons.h>
#include <StatusBar.h>
#include <String.h>
#include <StringView.h>
#include <Window.h>
#include <WindowEffects.h>
#include <image.h>

#include <dirent.h>
#include <errno.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

static const uint32 kMsgDataReady     = 'q2rd';
static const uint32 kMsgDataCancelled = 'q2cn';
static const uint32 kMsgDownloadDemo  = 'q2dl';
static const uint32 kMsgChooseOwn     = 'q2ow';
static const uint32 kMsgDirPicked     = 'q2dp';
static const uint32 kMsgCancel        = 'q2cx';
static const uint32 kMsgProgress      = 'q2pg';
static const uint32 kMsgDownloadDone  = 'q2dd';

/* A label on the glass window. Its own view colour would draw an opaque
 * band; a real view colour is filled with alpha 0 while the view is glass,
 * so each Draw starts clear (as in libr5wifi's WiFiConnectWindow). The view
 * must be attached and its window locked. */
static void
setup_glass_view(BView* view)
{
	if (view == NULL)
		return;
	view->SetFlags(view->Flags() & ~B_TRANSPARENT_BACKGROUND);
	view->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	view->SetLowUIColor(B_PANEL_BACKGROUND_COLOR);
	view->SetDrawingMode(B_OP_COPY);
	if (view->Window() != NULL)
		BAppearanceKit::set_view_glass(view, true);
}

/* BStatusBar::Draw() fills everything around the bar with the low colour
 * in B_OP_COPY, which is opaque on the glass. With a low colour of alpha 0
 * in B_OP_ALPHA that fill leaves the glass as it is; the label and the bar
 * are drawn over it. In the CPU mode app_server erases the view with its
 * view colour first, so the result is the same panel as before. */
class GlassStatusBar : public BStatusBar {
public:
	GlassStatusBar(const char* name, const char* label)
		: BStatusBar(name, label, "")
	{
	}

	virtual void Draw(BRect updateRect)
	{
		rgb_color low = ui_color(B_PANEL_BACKGROUND_COLOR);
		low.alpha = 0;
		SetLowColor(low);
		SetDrawingMode(B_OP_ALPHA);
		SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_COMPOSITE);
		BStatusBar::Draw(updateRect);
	}
};

static const char* kDemoUrlPrimary =
	"https://ftp.gwdg.de/pub/misc/ftp.idsoftware.com/idstuff/quake2/q2-314-demo-x86.exe";
static const char* kDemoUrlFallback =
	"http://deponie.yamagi.org/quake2/idstuff/q2-314-demo-x86.exe";
static const char* kDemoExpectedSha256 =
	"7ace5a43983f10d6bdc9d9b6e17a1032ba6223118d389bd170df89b945a04a1e";
static const off_t kDemoExpectedBytes = 39015499;

/* Compact FIPS 180-4 SHA-256 implementation (MIT). */
namespace {

struct Sha256Ctx {
	uint32_t state[8];
	uint64_t bitlen;
	uint8_t  buf[64];
	size_t   buflen;
};

static const uint32_t kSha256K[64] = {
	0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
	0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
	0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
	0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
	0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
	0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
	0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
	0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2
};

static inline uint32_t
rotr32(uint32_t x, uint32_t n)
{
	return (x >> n) | (x << (32 - n));
}

static void
sha256_transform(Sha256Ctx* ctx, const uint8_t block[64])
{
	uint32_t w[64];
	for (int i = 0; i < 16; i++) {
		w[i] = ((uint32_t)block[i * 4] << 24)
			| ((uint32_t)block[i * 4 + 1] << 16)
			| ((uint32_t)block[i * 4 + 2] << 8)
			| (uint32_t)block[i * 4 + 3];
	}
	for (int i = 16; i < 64; i++) {
		uint32_t s0 = rotr32(w[i - 15], 7) ^ rotr32(w[i - 15], 18) ^ (w[i - 15] >> 3);
		uint32_t s1 = rotr32(w[i - 2], 17) ^ rotr32(w[i - 2], 19) ^ (w[i - 2] >> 10);
		w[i] = w[i - 16] + s0 + w[i - 7] + s1;
	}

	uint32_t a = ctx->state[0], b = ctx->state[1], c = ctx->state[2], d = ctx->state[3];
	uint32_t e = ctx->state[4], f = ctx->state[5], g = ctx->state[6], h = ctx->state[7];
	for (int i = 0; i < 64; i++) {
		uint32_t S1 = rotr32(e, 6) ^ rotr32(e, 11) ^ rotr32(e, 25);
		uint32_t ch = (e & f) ^ ((~e) & g);
		uint32_t temp1 = h + S1 + ch + kSha256K[i] + w[i];
		uint32_t S0 = rotr32(a, 2) ^ rotr32(a, 13) ^ rotr32(a, 22);
		uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
		uint32_t temp2 = S0 + maj;
		h = g; g = f; f = e; e = d + temp1;
		d = c; c = b; b = a; a = temp1 + temp2;
	}
	ctx->state[0] += a; ctx->state[1] += b; ctx->state[2] += c; ctx->state[3] += d;
	ctx->state[4] += e; ctx->state[5] += f; ctx->state[6] += g; ctx->state[7] += h;
}

static void
sha256_init(Sha256Ctx* ctx)
{
	ctx->state[0] = 0x6a09e667; ctx->state[1] = 0xbb67ae85;
	ctx->state[2] = 0x3c6ef372; ctx->state[3] = 0xa54ff53a;
	ctx->state[4] = 0x510e527f; ctx->state[5] = 0x9b05688c;
	ctx->state[6] = 0x1f83d9ab; ctx->state[7] = 0x5be0cd19;
	ctx->bitlen = 0;
	ctx->buflen = 0;
}

static void
sha256_update(Sha256Ctx* ctx, const uint8_t* data, size_t len)
{
	for (size_t i = 0; i < len; i++) {
		ctx->buf[ctx->buflen++] = data[i];
		if (ctx->buflen == 64) {
			sha256_transform(ctx, ctx->buf);
			ctx->bitlen += 512;
			ctx->buflen = 0;
		}
	}
}

static void
sha256_final_hex(Sha256Ctx* ctx, char outHex[65])
{
	uint64_t totalBits = ctx->bitlen + ctx->buflen * 8;
	ctx->buf[ctx->buflen++] = 0x80;
	if (ctx->buflen > 56) {
		while (ctx->buflen < 64)
			ctx->buf[ctx->buflen++] = 0;
		sha256_transform(ctx, ctx->buf);
		ctx->buflen = 0;
	}
	while (ctx->buflen < 56)
		ctx->buf[ctx->buflen++] = 0;
	for (int i = 7; i >= 0; i--)
		ctx->buf[56 + (7 - i)] = (uint8_t)(totalBits >> (i * 8));
	sha256_transform(ctx, ctx->buf);

	static const char kHex[] = "0123456789abcdef";
	for (int i = 0; i < 8; i++) {
		for (int j = 0; j < 8; j++)
			outHex[i * 8 + j] = kHex[(ctx->state[i] >> ((7 - j) * 4)) & 0xf];
	}
	outHex[64] = '\0';
}

static bool
sha256_file(const char* path, char outHex[65])
{
	FILE* f = fopen(path, "rb");
	if (f == NULL)
		return false;
	Sha256Ctx ctx;
	sha256_init(&ctx);
	uint8_t buf[32768];
	size_t n;
	while ((n = fread(buf, 1, sizeof(buf), f)) > 0)
		sha256_update(&ctx, buf, n);
	bool ok = !ferror(f);
	fclose(f);
	if (!ok)
		return false;
	sha256_final_hex(&ctx, outHex);
	return true;
}

static bool
dir_has_pak0(const char* dirPath)
{
	DIR* d = opendir(dirPath);
	if (d == NULL)
		return false;
	bool found = false;
	struct dirent* ent;
	while ((ent = readdir(d)) != NULL) {
		if (strcasecmp(ent->d_name, "pak0.pak") == 0) {
			found = true;
			break;
		}
	}
	closedir(d);
	return found;
}

static bool
resolve_user_baseq2(const char* chosenDir, BString& outBaseq2)
{
	if (chosenDir == NULL || chosenDir[0] == '\0')
		return false;
	if (dir_has_pak0(chosenDir)) {
		outBaseq2 = chosenDir;
		return true;
	}
	BString sub(chosenDir);
	sub << "/baseq2";
	if (dir_has_pak0(sub.String())) {
		outBaseq2 = sub;
		return true;
	}
	return false;
}

static BString
get_settings_root()
{
	char dir[512];
	if (r5_get_settings_dir(dir, sizeof(dir)))
		return BString(dir);
	return BString("/boot/home/config/settings/vkQuake2");
}

static bool
setup_cddir_link(const BString& settingsRoot, const BString& userBaseq2,
	BString& outCddir)
{
	BString linkParent(settingsRoot);
	linkParent << "/cddir_link";
	create_directory(linkParent.String(), 0755);

	BString linkPath(linkParent);
	linkPath << "/baseq2";
	unlink(linkPath.String());
	if (symlink(userBaseq2.String(), linkPath.String()) != 0)
		return false;

	BString writableBaseq2(settingsRoot);
	writableBaseq2 << "/baseq2";
	create_directory(writableBaseq2.String(), 0755);

	outCddir = linkParent;
	return true;
}

static bool
save_user_datadir(const BString& settingsRoot, const BString& userBaseq2)
{
	BString cfgPath(settingsRoot);
	cfgPath << "/datadir.txt";
	FILE* f = fopen(cfgPath.String(), "w");
	if (f == NULL)
		return false;
	fprintf(f, "%s\n", userBaseq2.String());
	fclose(f);
	return true;
}

static BString
get_app_binary_path()
{
	image_info info;
	int32 cookie = 0;
	while (get_next_image_info(B_CURRENT_TEAM, &cookie, &info) == B_OK) {
		if (info.type == B_APP_IMAGE)
			return BString(info.name);
	}
	return BString();
}

} /* anonymous namespace */

bool
r5_find_existing_game_data(BString& outBasedir, BString& outCddir)
{
	BString root = get_settings_root();
	BString cfgPath(root);
	cfgPath << "/datadir.txt";

	/* 1. Check saved "Use my own Quake II" folder first. */
	FILE* f = fopen(cfgPath.String(), "r");
	if (f != NULL) {
		char line[512];
		if (fgets(line, sizeof(line), f) != NULL) {
			size_t len = strlen(line);
			while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r'))
				line[--len] = '\0';
			BString resolved;
			if (resolve_user_baseq2(line, resolved)
				&& setup_cddir_link(root, resolved, outCddir)) {
				fclose(f);
				outBasedir = root;
				return true;
			}
		}
		fclose(f);
	}

	/* 2. Check downloaded demo in <settings>/vkQuake2/baseq2/pak0.pak. */
	BString demoBaseq2(root);
	demoBaseq2 << "/baseq2";
	if (dir_has_pak0(demoBaseq2.String())) {
		outBasedir = root;
		outCddir.Truncate(0);
		return true;
	}

	return false;
}

class FirstStartWindow : public BWindow {
public:
	FirstStartWindow()
		: BWindow(BRect(0, 0, 520, 380), "vkQuake2",
			B_TITLED_WINDOW,
			B_NOT_RESIZABLE | B_NOT_ZOOMABLE | B_AUTO_UPDATE_SIZE_LIMITS),
		  fDownloadCard(NULL),
		  fOwnCard(NULL),
		  fStatusBar(NULL),
		  fStatusView(NULL),
		  fCancelButton(NULL),
		  fFilePanel(NULL),
		  fWorkerThread(-1),
		  fBusy(false),
		  fCompleted(false)
	{
		BAppearanceKit::set_window_glass(this, true);

		BAppearanceKit::BPageHeader* header =
			new BAppearanceKit::BPageHeader("header");
		header->SetEyebrow("Vulkan Demo");
		header->SetTitle("vkQuake2");
		header->SetSubtitle("Choose game data to start playing.");

		float iconSide = be_plain_font->Size() / 13.0f * 48.0f;
		BString appPath = get_app_binary_path();
		if (appPath.Length() > 0) {
			BBitmap* icon = r5_file_icon_bitmap(appPath.String(), iconSide);
			if (icon != NULL) {
				header->SetIcon(icon);
				delete icon;
			}
		}

		fDownloadCard = new BAppearanceKit::BActionCard("download",
			new BMessage(kMsgDownloadDemo));
		fDownloadCard->SetTitle("Download the demo");
		fDownloadCard->SetSummary(
			"Fetch the official Quake II demo (37 MB), verify its SHA-256, "
			"and unpack only the game data.");
		fDownloadCard->AddTag("Recommended");
		fDownloadCard->AddTag("Free demo");
		fDownloadCard->SetExplicitMinSize(BSize(440, B_SIZE_UNSET));

		fOwnCard = new BAppearanceKit::BActionCard("own",
			new BMessage(kMsgChooseOwn));
		fOwnCard->SetTitle("Use my own Quake II");
		fOwnCard->SetSummary(
			"Choose your own baseq2 folder, for example from Steam or GOG.");
		fOwnCard->AddTag("Full game or demo");
		fOwnCard->SetExplicitMinSize(BSize(440, B_SIZE_UNSET));

		// BActionCard keeps room for an icon at the left: fill it with the
		// Haiku package and folder icons, at the size the card draws them.
		float cardIconSide = roundf(be_plain_font->Size() / 13.0f * 44.0f);
		_SetCardIcon(fDownloadCard, "application/x-vnd.haiku-package",
			cardIconSide);
		_SetCardIcon(fOwnCard, "application/x-vnd.Be-directory", cardIconSide);

		fStatusBar = new GlassStatusBar("progress", "Downloading demo...");
		fStatusBar->SetMaxValue(100.0f);
		fStatusBar->Hide();

		fStatusView = new BStringView("status", "");
		fStatusView->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
		// An empty status line drew a gray band on the glass; it is shown
		// only while it has text (_SetStatus()).
		fStatusView->Hide();

		fCancelButton = new BButton("cancel", "Cancel", new BMessage(kMsgCancel));

		BLayoutBuilder::Group<>(this, B_VERTICAL, B_USE_DEFAULT_SPACING)
			.SetInsets(B_USE_WINDOW_INSETS)
			.Add(header)
			.Add(fDownloadCard)
			.Add(fOwnCard)
			.Add(fStatusBar)
			.Add(fStatusView)
			.AddGroup(B_HORIZONTAL)
				.AddGlue()
				.Add(fCancelButton)
			.End();

		setup_glass_view(fStatusBar);
		setup_glass_view(fStatusView);

		_FitHeight();
		CenterOnScreen();
	}

	virtual ~FirstStartWindow()
	{
		delete fFilePanel;
		fFilePanel = NULL;
	}

	virtual bool QuitRequested()
	{
		if (fBusy)
			return false;
		if (!fCompleted && be_app != NULL)
			be_app->PostMessage(kMsgDataCancelled);
		return true;
	}

	virtual void MessageReceived(BMessage* message)
	{
		switch (message->what) {
			case kMsgDownloadDemo:
				if (!fBusy)
					_StartDownload();
				break;

			case kMsgChooseOwn:
				if (!fBusy)
					_OpenFolderPicker();
				break;

			case kMsgDirPicked: {
				entry_ref ref;
				if (message->FindRef("refs", &ref) == B_OK) {
					BPath path(&ref);
					_HandleChosenFolder(path.Path());
				}
				break;
			}

			case kMsgProgress: {
				float pct = message->GetFloat("percent", 0.0f);
				const char* label = message->GetString("label", "");
				const char* text = message->GetString("text", "");
				fStatusBar->Reset(label, "");
				fStatusBar->Update(pct);
				_SetStatus(text);
				break;
			}

			case kMsgDownloadDone: {
				bool ok = message->GetBool("ok", false);
				const char* err = message->GetString("error", "");
				fBusy = false;
				fWorkerThread = -1;
				fCancelButton->SetEnabled(true);
				if (ok) {
					BString root = get_settings_root();
					_FinishWithData(root, BString());
				} else {
					_ShowStatusBar(false);
					_SetStatus(err);
				}
				break;
			}

			case kMsgCancel:
				if (!fBusy)
					PostMessage(B_QUIT_REQUESTED);
				break;

			default:
				BWindow::MessageReceived(message);
				break;
		}
	}

private:
	static void _SetCardIcon(BAppearanceKit::BActionCard* card,
		const char* mimeType, float side)
	{
		BBitmap* icon = r5_mime_icon_bitmap(mimeType, side);
		if (icon != NULL) {
			card->SetIcon(icon);
			delete icon;
		}
	}

	void _SetStatus(const char* text)
	{
		fStatusView->SetText(text);
		bool empty = text == NULL || text[0] == '\0';
		if (empty && !fStatusView->IsHidden())
			fStatusView->Hide();
		else if (!empty && fStatusView->IsHidden())
			fStatusView->Show();
		_FitHeight();
	}

	void _ShowStatusBar(bool show)
	{
		if (show && fStatusBar->IsHidden())
			fStatusBar->Show();
		else if (!show && !fStatusBar->IsHidden())
			fStatusBar->Hide();
		_FitHeight();
	}

	// The window is not resizable by the person; it follows its layout, so
	// the Cancel button stays inside while the status lines show.
	void _FitHeight()
	{
		if (GetLayout() == NULL)
			return;
		BSize preferred = GetLayout()->PreferredSize();
		float height = ceilf(preferred.height);
		if (height > 0 && fabsf(Bounds().Height() - height) >= 1.0f)
			ResizeTo(Bounds().Width(), height);
	}

	void _OpenFolderPicker()
	{
		if (fFilePanel == NULL) {
			fFilePanel = new BFilePanel(B_OPEN_PANEL, new BMessenger(this),
				NULL, B_DIRECTORY_NODE, false, new BMessage(kMsgDirPicked));
			fFilePanel->Window()->SetTitle("Select Quake II or baseq2 folder");
		}
		fFilePanel->Show();
	}

	void _HandleChosenFolder(const char* folderPath)
	{
		BString resolved;
		if (!resolve_user_baseq2(folderPath, resolved)) {
			BString msg("No pak0.pak found in ");
			msg << folderPath << " (select baseq2 or its parent folder).";
			_SetStatus(msg.String());
			return;
		}
		BString root = get_settings_root();
		BString cddir;
		if (!setup_cddir_link(root, resolved, cddir)
			|| !save_user_datadir(root, resolved)) {
			_SetStatus("Could not save folder setting.");
			return;
		}
		_FinishWithData(root, cddir);
	}

	void _FinishWithData(const BString& basedir, const BString& cddir)
	{
		fCompleted = true;
		BMessage ready(kMsgDataReady);
		ready.AddString("basedir", basedir);
		ready.AddString("cddir", cddir);
		if (be_app != NULL)
			be_app->PostMessage(&ready);
		PostMessage(B_QUIT_REQUESTED);
	}

	void _StartDownload()
	{
		fBusy = true;
		fCancelButton->SetEnabled(false);
		fStatusBar->Reset("Downloading demo...", "");
		_ShowStatusBar(true);
		_SetStatus("Connecting to official Quake II demo mirror...");

		BMessenger* target = new BMessenger(this);
		fWorkerThread = spawn_thread(_DownloadThread, "vkq2_download",
			B_NORMAL_PRIORITY, target);
		if (fWorkerThread < 0) {
			delete target;
			fBusy = false;
			fCancelButton->SetEnabled(true);
			_ShowStatusBar(false);
			_SetStatus("Could not start download thread.");
			return;
		}
		resume_thread(fWorkerThread);
	}

	static void _PostProgress(BMessenger* target, float pct,
		const char* label, const char* text)
	{
		BMessage msg(kMsgProgress);
		msg.AddFloat("percent", pct);
		msg.AddString("label", label);
		msg.AddString("text", text);
		target->SendMessage(&msg);
	}

	static void _PostDone(BMessenger* target, bool ok, const char* error)
	{
		BMessage msg(kMsgDownloadDone);
		msg.AddBool("ok", ok);
		if (error != NULL)
			msg.AddString("error", error);
		target->SendMessage(&msg);
	}

	static bool _RunCurl(const char* url, const char* outFile, BMessenger* target)
	{
		pid_t pid = fork();
		if (pid < 0)
			return false;
		if (pid == 0) {
			execl("/bin/curl", "curl", "-fsSL", "--connect-timeout", "20",
				"--max-time", "300", "-o", outFile, url, (char*)NULL);
			_exit(127);
		}
		int status = 0;
		while (waitpid(pid, &status, WNOHANG) == 0) {
			struct stat st;
			if (stat(outFile, &st) == 0 && st.st_size > 0) {
				float pct = (float)st.st_size * 80.0f / (float)kDemoExpectedBytes;
				if (pct > 80.0f)
					pct = 80.0f;
				char text[128];
				snprintf(text, sizeof(text), "Downloaded %.1f / %.1f MB...",
					(double)st.st_size / (1024.0 * 1024.0),
					(double)kDemoExpectedBytes / (1024.0 * 1024.0));
				_PostProgress(target, pct, "Downloading demo...", text);
			}
			snooze(250000);
		}
		return WIFEXITED(status) && WEXITSTATUS(status) == 0;
	}

	static int32 _DownloadThread(void* cookie)
	{
		BMessenger* target = static_cast<BMessenger*>(cookie);
		BString root = get_settings_root();
		BString tmpExe(root);
		tmpExe << "/q2-314-demo-x86.exe.part";
		BString tmpUnpack(root);
		tmpUnpack << "/tmp_unpack";
		BString destBaseq2(root);
		destBaseq2 << "/baseq2";

		unlink(tmpExe.String());

		const char* envUrl = getenv("VKQ2_DEMO_URL");
		const char* urls[2] = {
			(envUrl != NULL && envUrl[0] != '\0') ? envUrl : kDemoUrlPrimary,
			kDemoUrlFallback
		};

		bool downloaded = false;
		for (int i = 0; i < 2; i++) {
			if (i == 1 && envUrl != NULL && envUrl[0] != '\0')
				break;
			if (_RunCurl(urls[i], tmpExe.String(), target)) {
				downloaded = true;
				break;
			}
			unlink(tmpExe.String());
		}
		if (!downloaded) {
			_PostDone(target, false,
				"Download failed. Check your network connection and try again.");
			delete target;
			return 1;
		}

		_PostProgress(target, 85.0f, "Verifying SHA-256...",
			"Checking downloaded demo archive...");
		char actualHex[65];
		if (!sha256_file(tmpExe.String(), actualHex)
			|| strcasecmp(actualHex, kDemoExpectedSha256) != 0) {
			unlink(tmpExe.String());
			_PostDone(target, false,
				"SHA-256 verification failed. The downloaded file was removed.");
			delete target;
			return 1;
		}

		_PostProgress(target, 92.0f, "Unpacking game data...",
			"Extracting baseq2 data into your settings folder...");
		create_directory(tmpUnpack.String(), 0755);
		create_directory(destBaseq2.String(), 0755);

		/* q2-314-demo-x86.exe is a ZIP SFX archive containing Install/Data/baseq2/...
		 * Extract only Install/Data/baseq2/* (no Windows executables or DLLs). */
		BString cmd;
		cmd << "rm -rf '" << tmpUnpack << "' && mkdir -p '" << tmpUnpack << "' '"
			<< destBaseq2 << "' && unzip -C -o -qq '" << tmpExe
			<< "' 'Install/Data/baseq2/*' -d '" << tmpUnpack << "' ; "
			<< "if [ -d '" << tmpUnpack << "/Install/Data/baseq2' ]; then "
			<< "rm -f '" << tmpUnpack << "/Install/Data/baseq2/'*.dll '"
			<< tmpUnpack << "/Install/Data/baseq2/'*.exe ; "
			<< "cp -a '" << tmpUnpack << "/Install/Data/baseq2/.' '"
			<< destBaseq2 << "/' ; fi ; "
			<< "rm -rf '" << tmpUnpack << "'";
		system(cmd.String());
		unlink(tmpExe.String());

		if (!dir_has_pak0(destBaseq2.String())) {
			_PostDone(target, false,
				"Could not unpack baseq2/pak0.pak from the demo archive.");
			delete target;
			return 1;
		}

		_PostProgress(target, 100.0f, "Ready", "Starting vkQuake2...");
		_PostDone(target, true, NULL);
		delete target;
		return 0;
	}

	BAppearanceKit::BActionCard*	fDownloadCard;
	BAppearanceKit::BActionCard*	fOwnCard;
	BStatusBar*						fStatusBar;
	BStringView*					fStatusView;
	BButton*						fCancelButton;
	BFilePanel*						fFilePanel;
	thread_id						fWorkerThread;
	bool							fBusy;
	bool							fCompleted;
};

bool
r5_run_first_start_dialog(BString& outBasedir, BString& outCddir)
{
	(void)outBasedir;
	(void)outCddir;
	FirstStartWindow* win = new FirstStartWindow();
	win->Show();
	return true;
}
