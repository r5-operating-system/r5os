/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef R5_CAST_FILE_SERVER_H
#define R5_CAST_FILE_SERVER_H


#include <netinet/in.h>
#include <pthread.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

#include <string>


// Hands one file and one picture to one TV (docs/design/CHROMECAST.md,
// "Safety"). This part needs only POSIX, so scripts/test-cast-file-server.cpp
// runs it on a PC. All times are in microseconds.


static const int kCastMaxConnections = 8;
static const size_t kCastMaxRequest = 8192;
// From the connection to the last byte of the request.
static const int64_t kCastRequestTimeout = 10 * 1000000LL;


class CastFileServer {
public:
								CastFileServer();
								~CastFileServer();

	// Listens on "local", on a port that the system chooses, and talks only to
	// "peer". Both in network order. 0, or an errno.
			int					Start(in_addr_t local, in_addr_t peer,
									int64_t requestTimeout
										= kCastRequestTimeout);
	// Ends every connection and waits for them.
			void				Stop();

	// The film, song or picture. The server owns "file" from here on, also when
	// this fails. "secret" is the only path that gives it: letters and digits,
	// made anew for each file. What still reads the last file is ended.
			int					SetFile(int file, const char* type,
									const std::string& secret);
	// The picture that the TV shows first.
			void				SetPicture(const std::string& data,
									const char* type,
									const std::string& secret);

			std::string			FileURL();
			std::string			PictureURL();

	// How many bytes of the file the TV took. It tells whether it reached us.
			int64_t				BytesSent();

private:
	struct Item;
	struct Connection {
				int				socket;
				int64_t			progress;
				Item*			item;
	};

	struct Range {
				int64_t			from;
				int64_t			to;
				bool			partial;
				bool			possible;
	};

	static	void*				_ListenEntry(void* self);
	static	void*				_ClientEntry(void* data);
			void				_Listen();
			void				_Serve(int slot);
			bool				_ReadRequest(int slot, std::string& _request);
			bool				_Send(int slot, const char* data, size_t size);
			void				_Answer(int slot, const char* status,
									const std::string& more = "");
			void				_SendItem(int slot, Item* item, bool head,
									const std::string& range);
			Item*				_Find(int slot, const std::string& path);
			void				_Progress(int slot, int64_t sent, bool file);
			bool				_Stopped(int slot);
			void				_DropItem(Item*& item);
	static	void				_Release(Item* item);
	static	Range				_ParseRange(const std::string& text,
									int64_t size);
			std::string			_URL(const Item* item);

			pthread_mutex_t		fLock;
			pthread_cond_t		fChanged;
			pthread_t			fThread;
			bool				fRunning;
			bool				fStopping;
			int					fListener;
			in_addr_t			fLocal;
			in_addr_t			fPeer;
			uint16_t			fPort;
			int64_t				fRequestTimeout;
			Connection			fConnections[kCastMaxConnections];
			Item*				fFile;
			Item*				fPicture;
			int64_t				fSent;
};


#endif	// R5_CAST_FILE_SERVER_H
