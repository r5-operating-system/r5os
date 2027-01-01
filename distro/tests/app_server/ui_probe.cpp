/*
 * Copyright 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * ui_probe: what a QEMU guest script cannot read with hey.
 *
 *   ui_probe modifiers         prints "modifiers 0x<hex>", the value of
 *                              modifiers() (Caps Lock 0x8, Num Lock 0x20)
 *   ui_probe windows SIGNATURE prints one line per window of that running
 *                              application that is on screen, and then
 *                              "visible <n>"; menu windows count too
 *                              (hey's "count Window" leaves them out)
 *   ui_probe windows SIGNATURE all
 *                              the same, and its hidden windows too, each
 *                              with its show/hide level ("hidden <n>")
 *
 * Used by scripts/keymap-numlock-guest.sh, scripts/lock-key-repeat-guest.sh
 * and scripts/deskbar-menu-key-guest.sh.
 */


#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <AppFileInfo.h>
#include <Application.h>
#include <File.h>
#include <InterfaceDefs.h>
#include <Roster.h>
#include <image.h>

#include <WindowInfo.h>


/*!	Marks this program a background application before its BApplication
	registers, so Deskbar does not list it: a new row changed Deskbar's
	height in the middle of the menu key check (round 12).
*/
static void
make_background_app()
{
	image_info image;
	int32 cookie = 0;
	while (get_next_image_info(B_CURRENT_TEAM, &cookie, &image) == B_OK) {
		if (image.type != B_APP_IMAGE)
			continue;
		BFile file(image.name, B_READ_WRITE);
		BAppFileInfo info(&file);
		if (info.InitCheck() == B_OK)
			info.SetAppFlags(B_BACKGROUND_APP | B_MULTIPLE_LAUNCH);
		return;
	}
}


static int
list_windows(const char* signature, bool all)
{
	make_background_app();
	BApplication app("application/x-vnd.R5-ui-probe");

	app_info info;
	if (be_roster->GetAppInfo(signature, &info) != B_OK) {
		printf("no running application %s\n", signature);
		return 2;
	}

	int32 count = 0;
	int32* tokens = get_token_list(info.team, &count);
	if (tokens == NULL) {
		printf("no window list for team %" B_PRId32 "\n", info.team);
		return 2;
	}

	int32 visible = 0;
	for (int32 i = 0; i < count; i++) {
		client_window_info* window = get_window_info(tokens[i]);
		if (window == NULL)
			continue;
		bool shown = window->show_hide_level <= 0 && !window->is_mini;
		if (shown)
			visible++;
		if (shown || all) {
			printf("%s %" B_PRId32 " level %" B_PRId32 " feel %" B_PRIu32
				" frame %" B_PRId32 ",%" B_PRId32 ",%" B_PRId32 ",%" B_PRId32
				" %s\n", shown ? "window" : "hidden", window->server_token,
				window->show_hide_level, window->feel, window->window_left,
				window->window_top, window->window_right,
				window->window_bottom, window->name);
		}
		free(window);
	}
	free(tokens);

	printf("visible %" B_PRId32 "\n", visible);
	return 0;
}


int
main(int argc, char** argv)
{
	if (argc == 2 && strcmp(argv[1], "modifiers") == 0) {
		printf("modifiers 0x%08" B_PRIx32 "\n", modifiers());
		return 0;
	}
	if (argc == 3 && strcmp(argv[1], "windows") == 0)
		return list_windows(argv[2], false);
	if (argc == 4 && strcmp(argv[1], "windows") == 0
		&& strcmp(argv[3], "all") == 0) {
		return list_windows(argv[2], true);
	}

	fprintf(stderr, "usage: ui_probe modifiers | windows SIGNATURE [all]\n");
	return 1;
}
