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
	std::string	version;		// "2026.1 Alpha 1", or "2026.1" without a name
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

/*!	What r5_release_download() and r5_release_verify() still write into
	\a folder: the .xz and the image, without what is there of this release.
*/
int64_t	r5_release_bytes_to_come(const ReleaseInfo& info,
			const std::string& folder);

/*!	Downloads the release's three files into \a folder, each continuing
	where an earlier download of the same release stopped (HTTP ranges);
	files of another release in \a folder are deleted first. The partial file
	is checked only when it is complete (r5_release_verify()).
*/
int		r5_release_download(const ReleaseInfo& info, const std::string& folder,
			const ProgressFunction& progress, std::string& error);

/*!	Checks SHA256SUMS in \a folder against SHA256SUMS.sig with the R5
	release key (Ed25519, built into the program), then \a file against
	SHA256SUMS: the .xz, which is unpacked into \a workFolder and checked
	again, or an .iso already unpacked.

	On success \a imagePath is the checked image, always in \a workFolder:
	an .iso from elsewhere is copied there while it is hashed, so that nobody
	can change it between this check and the install. Only files in
	\a workFolder are ever deleted, not the person's own.
*/
int		r5_release_verify(const std::string& folder, const std::string& file,
			const std::string& workFolder, std::string& imagePath,
			const ProgressFunction& progress, std::string& error);

/*!	The size of the image in \a path, a file of the person's own: of an .iso
	the file's own size, of an .iso.xz what it is unpacked. Needs no internet
	and checks nothing else. Returns 0, or 1 with \a error in words.
*/
int		r5_file_image_bytes(const std::string& path, int64_t& imageBytes,
			std::string& error);


#endif	// R5_SETUP_DOWNLOAD_H
