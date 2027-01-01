/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The update channel: the channel file, the HTTPS client and the signed
 * list (docs/design/X1-TEST-UPDATER.md, "Transport and trust" and
 * "What travels and how it is applied").
 */
#ifndef CHANNEL_H
#define CHANNEL_H


#include <ObjectList.h>
#include <String.h>
#include <StringList.h>
#include <SupportDefs.h>


class BDataIO;


static const size_t kSHA256Size = 32;
static const off_t kMaxListSize = 1024 * 1024;
static const off_t kMaxSignatureSize = 64;


struct ChannelSettings {
			BString				url;
				// "https://host[:port][/path]", without a slash at the end
			bool				pinned;
				// true: the server must show exactly certificate (the test
				// channel's self-signed one). false ("trust": "ca", the
				// product channel on GitHub Pages): the server's certificate
				// must pass the normal checks against the system's CA
				// certificates. Either way the list is trusted only through
				// its Ed25519 signature.
			BString				certificate;
				// the server's certificate, PEM; empty when !pinned
			uint8				publicKey[32];
				// signs channel.json
			bool				test;
				// the test channel: logs are sent after each start
			bigtime_t			interval;
			int32				keepStates;
};


struct ChannelPackage {
			BString				name;
			BString				file;
			off_t				size;
			uint8				sha256[kSHA256Size];
			int32				since;
				// the first channel build that has this package; 0 when
				// the list does not say
			BStringList			provides;
			BStringList			requires_;
				// the lines of the package's own info
};


struct ChannelList {
								ChannelList();

			int32				build;
			BString				buildId;
			BString				version;
			BString				packagesPath;
				// where the packages are, below the channel URL: "packages"
				// (the default), or "builds/<build>/packages" when one site
				// holds several builds
			bool				loaderChanged;
			bool				hasLoader;
			uint8				loaderSha256[kSHA256Size];
				// the EFI loader haiku_loader.efi of this build (step 3);
				// absent in lists from before 8 Dec 2026
			bool				hasRequirements;
				// every package says what it provides and requires; not in
				// lists from before 28 Dec 2026
			BObjectList<ChannelPackage, true> packages;
};


// Reads R5_UPDATE_CHANNEL_FILE. B_ENTRY_NOT_FOUND when there is none;
// B_NOT_ALLOWED when it is not a regular file owned by uid 0 that group and
// others cannot write; B_BAD_DATA when a field is missing or wrong.
status_t	load_channel_settings(ChannelSettings& settings, BString& error);
// The same for another file with the same rules (R5_UPDATE_CHANNEL_OFF_FILE,
// a channel that was switched off; 13 Dec 2026).
status_t	load_channel_settings(const char* path, ChannelSettings& settings,
				BString& error);


// HTTPS to the channel server. In a pinned channel a response counts only
// when the server showed exactly the pinned certificate: the pinned
// certificate is self-signed, so OpenSSL always reports it to the listener,
// which compares it; a certificate that passes the normal checks is not the
// pinned one and is refused as well. In a CA channel a response counts only
// when the certificate passed the normal checks (chain to a system CA
// certificate, host name); the listener refuses every failure.
class ChannelClient {
public:
								ChannelClient(const ChannelSettings& settings);

			status_t			InitCheck() const;

			status_t			Get(const char* path, BDataIO* output,
									off_t maxSize, BString& error);
			status_t			Post(const char* path, const void* data,
									size_t size, const char* const* headers,
									int32 headerCount, BString& error);

private:
			status_t			_Run(const char* method, const char* path,
									BDataIO* output, off_t maxSize,
									const void* data, size_t size,
									const char* const* headers,
									int32 headerCount, BString& error);

			status_t			fInitStatus;
			BString				fBaseUrl;
			bool				fPinned;
			BString				fPinnedText;
};


// Fetches channel.json and channel.sig, checks the signature with the
// channel's public key and reads the list. Nothing in the list is used when
// the signature does not match (B_NOT_ALLOWED).
status_t	fetch_channel_list(ChannelClient& client,
				const ChannelSettings& settings, ChannelList& list,
				BString& error);


// Lower-case hex of size bytes.
BString		hex_string(const uint8* data, size_t size);
// Exactly size bytes of hex; false otherwise.
bool		parse_hex(const char* text, uint8* data, size_t size);


#endif	// CHANNEL_H
