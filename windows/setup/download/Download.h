/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef R5_SETUP_DOWNLOAD_H
#define R5_SETUP_DOWNLOAD_H


#include <stdint.h>

#include <functional>
#include <string>


/*!	Getting R5 (docs/design/WINDOWS-SETUP.md, section 4): the release's own
	files on GitHub Releases, the same file people write to a stick.
*/

#define R5_IMAGE_XZ_NAME	"r5-os-anyboot-x86_64.iso.xz"
#define R5_IMAGE_NAME		"r5-os-anyboot-x86_64.iso"
#define R5_SUMS_NAME		"SHA256SUMS"
#define R5_SUMS_SIG_NAME	"SHA256SUMS.sig"


struct ReleaseInfo {
	std::string	tag;			// "r5-2026.1-alpha1-build10102"
	std::string	version;		// "2026.1"
	std::string	build;			// "10102"
	int64_t		xzBytes;		// the .iso.xz
	int64_t		imageBytes;		// the image, from the .xz's own index
};


// Progress: bytes done of total, for the step named.
typedef std::function<void(const char* step, int64_t done, int64_t total)>
	ProgressFunction;


/*!	The newest release that is not a pre-release: where GitHub's
	releases/latest page leads (no API call, so no rate limit), and the
	image's size from the end of its .xz, read with two small ranges.
	Returns 0, or 1 with \a error in words.
*/
int		r5_release_latest(ReleaseInfo& info, std::string& error);

/*!	Downloads the release's three files into \a folder, each continuing
	where an earlier download of the same release stopped (HTTP ranges);
	files of another release in \a folder are deleted first. The partial file
	is checked only when it is complete (r5_release_verify()).
*/
int		r5_release_download(const ReleaseInfo& info, const std::string& folder,
			const ProgressFunction& progress, std::string& error);

/*!	Checks SHA256SUMS against SHA256SUMS.sig with the R5 release key
	(Ed25519, built into the program), the .xz against SHA256SUMS, unpacks
	it next to itself and checks the image too. A file that fails is
	deleted. \a xzPath may be an .iso already unpacked (then only that is
	checked). On success \a imagePath is the checked image.
*/
int		r5_release_verify(const std::string& folder, const std::string& xzPath,
			std::string& imagePath, const ProgressFunction& progress,
			std::string& error);


#endif	// R5_SETUP_DOWNLOAD_H
