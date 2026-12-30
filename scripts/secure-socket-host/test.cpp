/*
 * Copyright 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * set_expected_peer() of SecureSocket.cpp with the real OpenSSL: TLS handshakes
 * in memory, with certificates made here. Which certificate does a host get
 * past, and what is sent to the server as its name?
 */

#include <stdint.h>
#include <stdio.h>
#include <string>

#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/ssl.h>
#include <openssl/x509v3.h>

typedef int32_t int32;


// the few calls of BString that are used
class BString {
public:
	BString(const char* string) : fString(string) {}
	const char* String() const { return fString.c_str(); }
	int32 Length() const { return fString.length(); }
	bool StartsWith(const char* s) const { return fString.rfind(s, 0) == 0; }
	bool EndsWith(const char* s) const
	{
		std::string end(s);
		return fString.length() >= end.length() && fString.compare(
			fString.length() - end.length(), end.length(), end) == 0;
	}
	int32 FindFirst(char c) const
	{
		size_t at = fString.find(c);
		return at == std::string::npos ? -1 : (int32)at;
	}
	BString& Remove(int32 from, int32 length)
	{
		// BString does nothing here for an offset past its end
		if (from >= 0 && from < Length())
			fString.erase(from, length);
		return *this;
	}
	BString& Truncate(int32 length)
	{
		if (length < Length())
			fString.resize(length);
		return *this;
	}

private:
	std::string fString;
};


#include "tested.h"


static EVP_PKEY* sKey;


static X509*
make_certificate(const char* commonName, const char* names)
{
	X509* certificate = X509_new();
	X509_set_version(certificate, 2);
	ASN1_INTEGER_set(X509_get_serialNumber(certificate), 1);
	X509_gmtime_adj(X509_getm_notBefore(certificate), -86400);
	X509_gmtime_adj(X509_getm_notAfter(certificate), 86400);
	X509_set_pubkey(certificate, sKey);
	X509_NAME* subject = X509_get_subject_name(certificate);
	X509_NAME_add_entry_by_txt(subject, "CN", MBSTRING_ASC,
		(const unsigned char*)commonName, -1, -1, 0);
	X509_set_issuer_name(certificate, subject);
	if (names != NULL) {
		X509_EXTENSION* extension = X509V3_EXT_conf_nid(NULL, NULL,
			NID_subject_alt_name, names);
		X509_add_ext(certificate, extension, -1);
		X509_EXTENSION_free(extension);
	}
	X509_sign(certificate, sKey, EVP_sha256());
	return certificate;
}


static bool
test(const char* host, const char* commonName, const char* names,
	bool expected, const char* expectedName)
{
	X509* certificate = make_certificate(commonName, names);
	SSL_CTX* serverContext = SSL_CTX_new(TLS_server_method());
	SSL_CTX_use_certificate(serverContext, certificate);
	SSL_CTX_use_PrivateKey(serverContext, sKey);
	SSL_CTX* clientContext = SSL_CTX_new(TLS_client_method());
	SSL_CTX_set_verify(clientContext, SSL_VERIFY_PEER, NULL);
	X509_STORE_add_cert(SSL_CTX_get_cert_store(clientContext), certificate);

	SSL* server = SSL_new(serverContext);
	SSL* client = SSL_new(clientContext);
	BIO* serverSide;
	BIO* clientSide;
	BIO_new_bio_pair(&serverSide, 0, &clientSide, 0);
	SSL_set_bio(server, serverSide, serverSide);
	SSL_set_bio(client, clientSide, clientSide);
	SSL_set_accept_state(server);
	SSL_set_connect_state(client);

	ERR_clear_error();
	bool ok = set_expected_peer(client, host);
	// something left here would be taken for an error of the connection
	bool clean = ERR_peek_error() == 0;

	std::string sentName;
	bool connected = false;
	for (int i = 0; ok && i < 20 && !connected; i++) {
		int clientResult = SSL_do_handshake(client);
		int serverResult = SSL_do_handshake(server);
		const char* name = SSL_get_servername(server, TLSEXT_NAMETYPE_host_name);
		if (name != NULL)
			sentName = name;
		connected = clientResult == 1 && serverResult == 1;
	}
	ERR_clear_error();

	bool passed = connected == expected && clean
		&& sentName == (expectedName != NULL ? expectedName : "");
	printf("%s: %s, certificate %s (%s): %s, name sent: \"%s\"\n",
		passed ? "ok" : "FAIL", host, names != NULL ? names : "without names",
		commonName, connected ? "accepted" : "refused", sentName.c_str());

	SSL_free(client);
	SSL_free(server);
	SSL_CTX_free(clientContext);
	SSL_CTX_free(serverContext);
	X509_free(certificate);
	return passed;
}


int
main()
{
	sKey = EVP_EC_gen("P-256");

	const struct {
		const char* host;
		const char* commonName;
		const char* names;
		bool expected;
		const char* sentName;
	} kTests[] = {
		// an address in the certificate
		{"192.0.2.1", "router", "IP:192.0.2.1", true, NULL},
		{"192.0.2.1", "router", "DNS:router.example,IP:192.0.2.1", true, NULL},
		{"192.0.2.1", "router", "IP:192.0.2.2", false, NULL},
		{"2001:db8::1", "router", "IP:2001:db8::1", true, NULL},
		{"[2001:db8::1]", "router", "IP:2001:db8::1", true, NULL},
		{"2001:db8:0:0::1", "router", "IP:2001:db8::1", true, NULL},
		{"fe80::1%2", "router", "IP:fe80::1", true, NULL},
		{"[fe80::1%/dev/net/ipro1000/0]", "router", "IP:fe80::1", true, NULL},
		{"[2001:db8::2]", "router", "IP:2001:db8::1", false, NULL},
		// an address only as a name: refused
		{"192.0.2.1", "192.0.2.1", "DNS:192.0.2.1", false, NULL},
		{"192.0.2.1", "192.0.2.1", NULL, false, NULL},
		// names, as before
		{"r5.example", "r5.example", "DNS:r5.example", true, "r5.example"},
		{"r5.example", "r5.example", NULL, true, "r5.example"},
		{"www.r5.example", "x", "DNS:*.r5.example", true, "www.r5.example"},
		{"r5.example", "x", "DNS:other.example", false, "r5.example"},
		{"r5.example", "x", "IP:192.0.2.1", false, "r5.example"},
		// names that look like an address
		{"192.0.2.1.nip.example", "x", "IP:192.0.2.1", false,
			"192.0.2.1.nip.example"},
		{"192.0.2.1.nip.example", "x", "DNS:192.0.2.1.nip.example", true,
			"192.0.2.1.nip.example"},
		{"192.0.2", "x", "IP:192.0.0.2", false, "192.0.2"},
		{"[]", "x", "IP:192.0.2.1", false, "[]"},
		// getaddrinfo() reads this as .8: OpenSSL must not take it for .10
		{"192.0.2.010", "x", "IP:192.0.2.10", false, "192.0.2.010"},
		{"192.0.2.010", "x", "IP:192.0.2.8", false, "192.0.2.010"},
	};

	int failures = 0;
	for (const auto& entry : kTests) {
		if (!test(entry.host, entry.commonName, entry.names, entry.expected,
				entry.sentName)) {
			failures++;
		}
	}
	EVP_PKEY_free(sKey);
	printf("%d failures\n", failures);
	return failures == 0 ? 0 : 1;
}
