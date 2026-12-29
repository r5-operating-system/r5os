/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	r5-state: R5 Setup's journal and its RunOnce entry (SetupState.h,
	docs/design/WINDOWS-SETUP.md, section 5). The window does these calls
	itself; this program is for the test and for the steps on their own.

	r5-state begin <program RunOnce starts> <its arguments>
	r5-state download	(the folder for the download)
	r5-state step <3 to 9>
	r5-state show
	r5-state resume		(RunOnce started R5 Setup: the entry back)
	r5-state done
	r5-state complete <R5 Setup program>
						(what is left of an install at step 9)
	r5-state register <R5 Setup program> <bytes of the two partitions>
	r5-state unregister
*/


#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "SetupState.h"
#include "UninstallEntry.h"


int
main(int argc, char** argv)
{
	if (argc < 2) {
		fprintf(stderr, "Usage: %s begin <program> <arguments> | download | "
			"step <n> | show | resume | done | complete <program> | "
			"register <program> <bytes> | unregister\n", argv[0]);
		return 2;
	}
	if (strcmp(argv[1], "register") == 0 && argc == 4) {
		std::string error;
		if (r5_uninstall_register(argv[2], strtoull(argv[3], NULL, 10),
				error) != 0) {
			fprintf(stderr, "%s\n", error.c_str());
			return 1;
		}
		printf("R5 is in Installed apps; R5 Setup is %s\n",
			r5_uninstall_program().c_str());
		return 0;
	}
	if (strcmp(argv[1], "unregister") == 0 && argc == 2) {
		std::string error;
		if (r5_uninstall_unregister(error) != 0) {
			fprintf(stderr, "%s\n", error.c_str());
			return 1;
		}
		printf("R5 is no longer in Installed apps\n");
		return 0;
	}
	SetupState state;
	if (state.InitCheck() < 0) {
		fprintf(stderr, "%s\n", state.LastError().c_str());
		return 1;
	}

	int status = 0;
	if (strcmp(argv[1], "begin") == 0 && argc == 4) {
		status = state.Begin(argv[2], argv[3]);
		if (status == 0)
			printf("Journal begun in %s\n", SetupState::Folder().c_str());
	} else if (strcmp(argv[1], "download") == 0 && argc == 2) {
		status = state.PrepareDownloadFolder();
		if (status == 0) {
			printf("Download folder %s\n",
				SetupState::DownloadFolder().c_str());
		}
	} else if (strcmp(argv[1], "step") == 0 && argc == 3) {
		status = state.SetStep(atoi(argv[2]));
		if (status == 0)
			printf("Journal at step %d\n", state.Step());
	} else if (strcmp(argv[1], "show") == 0 && argc == 2) {
		printf("R5_STATE=%s\n", state.InitCheck() == 0 ? "yes" : "no");
		printf("R5_STATE_STEP=%d\n", state.Step());
		printf("R5_STATE_FOLDER=%s\n", SetupState::Folder().c_str());
		printf("R5_ROOM_JOURNAL=%s\n", SetupState::RoomJournal().c_str());
		printf("R5_START_JOURNAL=%s\n", SetupState::StartJournal().c_str());
		printf("R5_REMOVE_JOURNAL=%s\n",
			SetupState::RemovalJournal().c_str());
		printf("R5_UNINSTALL_PROGRAM=%s\n", r5_uninstall_program().c_str());
		printf("R5_STATE_RESUME=%s\n", state.HasResume() ? "yes" : "no");
		printf("R5_UNINSTALL_ENTRY=%s\n",
			r5_uninstall_registered() ? "yes" : "no");
	} else if (strcmp(argv[1], "resume") == 0 && argc == 2) {
		if (state.InitCheck() != 0) {
			printf("No install in the journal\n");
			return 0;
		}
		status = state.KeepResume();
	} else if (strcmp(argv[1], "complete") == 0 && argc == 3) {
		bool listed;
		status = state.Complete(argv[2], listed);
		if (status == 0)
			printf("The install is complete\n");
	} else if (strcmp(argv[1], "done") == 0 && argc == 2) {
		status = state.Finish();
		if (status == 0)
			printf("Journal and RunOnce entry removed\n");
	} else {
		fprintf(stderr, "Usage: %s begin <program> <arguments> | download | "
			"step <n> | show | resume | done | complete <program> | "
			"register <program> <bytes> | unregister\n", argv[0]);
		return 2;
	}
	if (status != 0) {
		fprintf(stderr, "%s\n", state.LastError().c_str());
		return 1;
	}
	return 0;
}
