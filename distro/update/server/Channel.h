/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The update channel: the channel file, the pinned HTTPS client and the
 * signed list (docs/design/X1-TEST-UPDATER.md, "Transport and trust" and
 * "What travels and how it is applied").
 */
#ifndef CHANNEL_H
#define CHANNEL_H


#include <ObjectList.h>
#include <String.h>
#include <SupportDefs.h>


class BDataIO;


static const size_t kSHA256Size = 32;
static const off_t kMaxListSize = 1024 * 1024;
static const off_t kMaxSignatureSize = 64;


struct ChannelSettings {
			BString				url;
				// "https://host:port", without a slash at the end
			BString				certificate;
				// the server's certificate, PEM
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
};


struct ChannelList {
								ChannelList();

			int32				build;
			BString				buildId;
			BString				version;
			bool				loaderChanged;
			bool				hasLoader;
			uint8				loaderSha256[kSHA256Size];
				// the EFI loader haiku_loader.efi of this build (step 3);
				// absent in lists from before 8 Dec 2026
			BObjectList<ChannelPackage, true> packages;
};


// Reads R5_UPDATE_CHANNEL_FILE. B_ENTRY_NOT_FOUND when there is none;
// B_NOT_ALLOWED when it is not a regular file owned by uid 0 that group and
// others cannot write; B_BAD_DATA when a field is missing or wrong.
status_t	load_channel_settings(ChannelSettings& settings, BString& error);


// HTTPS to the channel server. A response counts only when the server showed
// exactly the pinned certificate: the pinned certificate is self-signed, so
// OpenSSL always reports it to the listener, which compares it; a
// certificate that passes the normal checks is not the pinned one and is
// refused as well.
class PinnedClient {
public:
								PinnedClient(const ChannelSettings& settings);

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
			BString				fPinnedText;
};


// Fetches channel.json and channel.sig, checks the signature with the
// channel's public key and reads the list. Nothing in the list is used when
// the signature does not match (B_NOT_ALLOWED).
status_t	fetch_channel_list(PinnedClient& client,
				const ChannelSettings& settings, ChannelList& list,
				BString& error);


// Lower-case hex of size bytes.
BString		hex_string(const uint8* data, size_t size);
// Exactly size bytes of hex; false otherwise.
bool		parse_hex(const char* text, uint8* data, size_t size);


#endif	// CHANNEL_H
