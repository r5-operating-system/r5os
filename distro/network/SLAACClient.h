/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef SLAAC_CLIENT_H
#define SLAAC_CLIENT_H


#include "AutoconfigClient.h"
#include "RdnssList.h"

#include <Locker.h>
#include <NetworkInterface.h>
#include <OS.h>

#include <atomic>
#include <netinet/in.h>


class DHCPv6Client;


class SLAACClient : public AutoconfigClient {
public:
								SLAACClient(BMessenger target,
									const char* device);
	virtual						~SLAACClient();

	virtual	status_t			Start();

			void				SetDHCPv6Client(DHCPv6Client* client);

private:
			struct RouterRecord {
				sockaddr_in6	address;
				bigtime_t		validUntil;
					// end of the default-router lifetime; 0 when the
					// router is not a default router (lifetime 0)
				bigtime_t		flagsUntil;
					// how long its M and O flags count
				int8			preference;
				bool			managed;
				bool			other;
				bool			inUse;
			};

			struct PrefixRecord {
				in6_addr		prefix;
				in6_addr		address;
				bigtime_t		validUntil;
				uint8			length;
				bool			haveAddress;
				bool			onLink;
				bool			inUse;
			};

	static	status_t			_Thread(void* data);
			status_t			_Run();
			status_t			_EnsureLinkLocal(BNetworkInterface& interface);
			status_t			_BindAndJoin(int socket, uint32 ifIndex);
			status_t			_SendSolicit(int socket, uint32 ifIndex);
			status_t			_ApplyAdvert(const uint8* buffer, ssize_t bytes,
									const sockaddr_in6& from, uint32 ifIndex,
									int hopLimit);
			status_t			_ApplyDefaultRoute(const sockaddr_in6& from,
									uint32 ifIndex);
			void				_ApplyResolver();
			void				_WithdrawResolver(const in6_addr& server);
			void				_SendResolver(BMessage& resolver);
			void				_ExpireResolvers();
			void				_BuildSlaacAddress(const in6_addr& prefix,
									in6_addr& out, uint8 dadCounter) const;
			BString				_ToString(const in6_addr& address) const;
			bool				_Stopped() const;
			void				_Wake();
			void				_ExpirePrefixes();
			void				_PublishRouterFlags();
			void				_WithdrawPrefix(PrefixRecord& record);
			status_t			_ApplyPrefix(const in6_addr& prefix,
									uint8 length, uint8 flags, uint32 valid,
									uint32 ifIndex);
			void				_RemoveDefaultRoute(const char* why);
			int					_FindRouter(const sockaddr_in6& router) const;
			int					_BestRouter() const;
			void				_UpdateRouter(const sockaddr_in6& router,
									uint16 lifetime, uint8 flags, uint32 ifIndex);
				// also keeps the router's M and O flags
			void				_ExpireRouters();
			void				_SelectDefaultRouter(uint32 ifIndex,
									const char* why);

			thread_id			fThread;
			int					fSocket;
			int					fWakeRead;
			int					fWakeWrite;
			std::atomic<int32>	fStop;
			BLocker				fDHCPv6Lock;
			DHCPv6Client*		fDHCPv6Client;
				// both guarded by fDHCPv6Lock, with fPublishedRaFlags
			uint8				fMAC[6];
			uint8				fPrivacyKey[32];
			bool				fHavePrivacyKey;
			bool				fHaveMAC;
			bool				fHaveDefaultRoute;
			sockaddr_in6		fDefaultGateway;
			RouterRecord		fRouters[8];
			PrefixRecord		fPrefixes[8];
			RdnssList			fNameservers;
			int32				fPublishedRaFlags;
};


#endif	// SLAAC_CLIENT_H
