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
// one it made itself, so it cannot be checked against a certificate
// authority. Instead the printer is trusted on first use: the first
// certificate it shows is kept on its folder (R5_PSRV_PRINTER_ATTR_CERT).
// Every certificate of the chain that no authority vouches for must be the
// kept one; a different one is refused and kept as
// R5_PSRV_PRINTER_ATTR_CERT_NEW until an administrator trusts it in
// Settings > Printers. Without a folder (a printer that is being added)
// the certificate is accepted and nothing is kept. NULL when the
// connection failed; "error" then says why.
SocketLayer*	ipp_tls_connect(const char* host, int port,
					const char* printerFolder, char* error, int errorSize);


#endif	// IPP_TLS_H
