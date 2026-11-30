/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * IPP over TLS (ipps://), for printers that only print that way.
 */
#ifndef IPP_TLS_H
#define IPP_TLS_H


class SocketLayer;


// Connects to host:port with TLS. A printer's certificate is almost always
// one it made itself, so it is accepted (as CUPS does for a printer on the
// local network). NULL when the connection failed; "error" then says why.
SocketLayer*	ipp_tls_connect(const char* host, int port, char* error,
					int errorSize);


#endif	// IPP_TLS_H
