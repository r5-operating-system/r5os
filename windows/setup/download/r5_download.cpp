/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */

/*!	R5Setup.exe --tool download: getting R5 (WINDOWS-SETUP.md, section 4).

	download release              the newest release and the image's size
	download get <folder>         downloads it into the folder (continuing
	                              an earlier download), checks and unpacks it
	download verify <folder> <file> [<work folder>]
	                              checks a file the person already has, with
	                              SHA256SUMS and SHA256SUMS.sig in <folder>;
	                              the image comes in the work folder (else
	                              in <folder>)

	Lines: R5_RELEASE_TAG, R5_RELEASE_VERSION, R5_RELEASE_BUILD,
	R5_IMAGE_XZ_BYTES, R5_IMAGE_BYTES, "R5_PROGRESS <step> <done> <total>"
	and R5_IMAGE=<path of the checked image>.
*/

#include "Download.h"

#include <stdio.h>
#include <string.h>


namespace {

void
print_info(const ReleaseInfo& info)
{
	printf("R5_RELEASE_TAG=%s\nR5_RELEASE_VERSION=%s\nR5_RELEASE_BUILD=%s\n"
		"R5_IMAGE_XZ_BYTES=%lld\nR5_IMAGE_BYTES=%lld\n", info.tag.c_str(),
		info.version.c_str(), info.build.c_str(), (long long)info.xzBytes,
		(long long)info.imageBytes);
}


void
progress(const char* step, int64_t done, int64_t total)
{
	// About every 1 %, so the window's bar moves without a flood of lines.
	static const char* sStep = NULL;
	static int64_t sShown = -1;
	int64_t percent = total > 0 ? done * 1000 / total : 0;
	if (step == sStep && percent == sShown)
		return;
	sStep = step;
	sShown = percent;
	printf("R5_PROGRESS %s %lld %lld\n", step, (long long)done,
		(long long)total);
}


int
usage(const char* name)
{
	fprintf(stderr, "Usage: %s release [<folder>]\n"
		"       %s get <folder>\n"
		"       %s verify <folder> <file> [<work folder>]\n"
		"       %s size <file>\n", name, name, name, name);
	return 2;
}

}	// namespace


int
main(int argc, char** argv)
{
	if (argc < 2)
		return usage(argv[0]);
	std::string error;
	if (strcmp(argv[1], "release") == 0 && argc <= 3) {
		ReleaseInfo info;
		if (r5_release_latest(info, error) != 0) {
			fprintf(stderr, "%s\n", error.c_str());
			return 1;
		}
		print_info(info);
		if (argc == 3) {
			printf("R5_BYTES_TO_COME=%lld\n",
				(long long)r5_release_bytes_to_come(info, argv[2]));
		}
		return 0;
	}
	if (strcmp(argv[1], "get") == 0 && argc == 3) {
		ReleaseInfo info;
		std::string folder = argv[2];
		std::string image;
		if (r5_release_latest(info, error) != 0
			|| r5_release_download(info, folder, progress, error) != 0
			|| r5_release_verify(folder, folder + "\\" + R5_IMAGE_XZ_NAME,
				folder, image, progress, error) != 0) {
			fprintf(stderr, "%s\n", error.c_str());
			return 1;
		}
		print_info(info);
		printf("R5_IMAGE=%s\n", image.c_str());
		return 0;
	}
	if (strcmp(argv[1], "size") == 0 && argc == 3) {
		int64_t imageBytes;
		if (r5_file_image_bytes(argv[2], imageBytes, error) != 0) {
			fprintf(stderr, "%s\n", error.c_str());
			return 1;
		}
		printf("R5_IMAGE_BYTES=%lld\n", (long long)imageBytes);
		return 0;
	}
	if (strcmp(argv[1], "verify") == 0 && (argc == 4 || argc == 5)) {
		std::string image;
		if (r5_release_verify(argv[2], argv[3], argv[argc == 5 ? 4 : 2],
				image, progress, error) != 0) {
			fprintf(stderr, "%s\n", error.c_str());
			return 1;
		}
		printf("R5_IMAGE=%s\n", image.c_str());
		return 0;
	}
	return usage(argv[0]);
}
