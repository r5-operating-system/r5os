/*
 * Copyright 2006-2010, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Axel Dörfler, axeld@pinc-software.de
 */

/*
 * R5OS modifications in this file are MIT, like the original work. They are
 * wrapped in SPDX-Snippet markers. The copyright and license notice above still
 * cover the original work.
 */



#include "domains.h"
#include "interfaces.h"
#include "routes.h"
#include "stack_private.h"
#include "utility.h"

#include <net_device.h>
#include <NetUtilities.h>

#include <lock.h>
#include <util/AutoLock.h>

#include <KernelExport.h>
#include <kernel.h>

#include <net/if_dl.h>
#include <net/route.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include <netinet6/in6.h>

static bool r5_ipv6_unspecified(const in6_addr& address);
static bool r5_ipv6_loopback(const in6_addr& address);
// SPDX-SnippetEnd
#include <new>
#include <stdlib.h>
#include <string.h>
#include <sys/sockio.h>


//#define TRACE_ROUTES
#ifdef TRACE_ROUTES
#	define TRACE(x...) dprintf(STACK_DEBUG_PREFIX x)
#else
#	define TRACE(x...) ;
#endif


net_route_private::net_route_private()
{
	destination = mask = gateway = NULL;
}


net_route_private::~net_route_private()
{
	free(destination);
	free(mask);
	free(gateway);
}


//	#pragma mark - private functions


static status_t
user_copy_address(const sockaddr* from, sockaddr** to)
{
	if (from == NULL) {
		*to = NULL;
		return B_OK;
	}

	sockaddr address;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-License-Identifier: MIT
	if (check_request_buffer(from, sizeof(struct sockaddr)) != B_OK
		|| user_memcpy(&address, from, sizeof(struct sockaddr)) < B_OK)
		return B_BAD_ADDRESS;
	if (address.sa_len < 2)
		return B_BAD_VALUE;

	*to = (sockaddr*)malloc(max_c(address.sa_len, sizeof(struct sockaddr)));
	// SPDX-SnippetEnd
	if (*to == NULL)
		return B_NO_MEMORY;

	if (address.sa_len > sizeof(struct sockaddr)) {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 jmgasper
		// SPDX-License-Identifier: MIT
		if (check_request_buffer(from, address.sa_len) != B_OK
			|| user_memcpy(*to, from, address.sa_len) < B_OK) {
			free(*to);
			*to = NULL;
			return B_BAD_ADDRESS;
		}
		// SPDX-SnippetEnd
	} else
		memcpy(*to, &address, address.sa_len);

	return B_OK;
}


static status_t
user_copy_address(const sockaddr* from, sockaddr_storage* to)
{
	if (from == NULL)
		return B_BAD_ADDRESS;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-License-Identifier: MIT
	if (check_request_buffer(from, sizeof(sockaddr)) != B_OK
		|| user_memcpy(to, from, sizeof(sockaddr)) < B_OK)
		return B_BAD_ADDRESS;
	// SPDX-SnippetEnd

	if (to->ss_len > sizeof(sockaddr)) {
		if (to->ss_len > sizeof(sockaddr_storage))
			return B_BAD_VALUE;
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 jmgasper
		// SPDX-License-Identifier: MIT
		if (check_request_buffer(from, to->ss_len) != B_OK
			|| user_memcpy(to, from, to->ss_len) < B_OK)
			return B_BAD_ADDRESS;
		// SPDX-SnippetEnd
	}

	return B_OK;
}


static net_route_private*
find_route(struct net_domain* _domain, const net_route* description)
{
	struct net_domain_private* domain = (net_domain_private*)_domain;
	RouteList::Iterator iterator = domain->routes.GetIterator();

	while (iterator.HasNext()) {
		net_route_private* route = iterator.Next();

		if ((route->flags & RTF_DEFAULT) != 0
			&& (description->flags & RTF_DEFAULT) != 0) {
			// there can only be one default route per interface address family
			// TODO: check this better
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			if (route->interface_address == description->interface_address
				|| (route->interface_address != NULL
					&& description->interface_address != NULL
					&& route->interface_address->interface
						== description->interface_address->interface))
// SPDX-SnippetEnd
				return route;

			continue;
		}

		if ((route->flags & (RTF_GATEWAY | RTF_HOST | RTF_LOCAL | RTF_DEFAULT))
				== (description->flags
					& (RTF_GATEWAY | RTF_HOST | RTF_LOCAL | RTF_DEFAULT))
			&& domain->address_module->equal_masked_addresses(
				route->destination, description->destination, description->mask)
			&& domain->address_module->equal_addresses(route->mask,
				description->mask)
			&& domain->address_module->equal_addresses(route->gateway,
				description->gateway)
			&& (description->interface_address == NULL
				|| description->interface_address == route->interface_address))
			return route;
	}

	return NULL;
}


static net_route_private*
find_route(net_domain* _domain, const sockaddr* address)
{
	net_domain_private* domain = (net_domain_private*)_domain;

	// find last matching route

	RouteList::Iterator iterator = domain->routes.GetIterator();
	net_route_private* candidate = NULL;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	net_route_private* defaultRoute = NULL;
// SPDX-SnippetEnd

	TRACE("test address %s for routes...\n",
		AddressString(domain, address).Data());

	// TODO: alternate equal default routes

	while (iterator.HasNext()) {
		net_route_private* route = iterator.Next();

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		bool matched = false;
// SPDX-SnippetEnd
		if (route->mask) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			sockaddr_storage maskedAddress;
			if (domain->address_module->mask_address(address, route->mask,
					(sockaddr*)&maskedAddress) == B_OK
				&& domain->address_module->equal_addresses(
					(sockaddr*)&maskedAddress, route->destination))
				matched = true;
			else if (domain->address_module->equal_masked_addresses(address,
					route->destination, route->mask))
				matched = true;
		} else if (domain->address_module->equal_addresses(address,
// SPDX-SnippetEnd
				route->destination))
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			matched = true;

		if (!matched)
// SPDX-SnippetEnd
			continue;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT

		if ((route->flags & RTF_DEFAULT) != 0) {
			if (defaultRoute == NULL)
				defaultRoute = route;
			continue;
		}
// SPDX-SnippetEnd

		// neglect routes that point to devices that have no link
		if ((route->interface_address->interface->device->flags & IFF_LINK)
				== 0) {
			if (candidate == NULL) {
				TRACE("  found candidate: %s, flags %lx\n", AddressString(
					domain, route->destination).Data(), route->flags);
				candidate = route;
			}
			continue;
		}

		TRACE("  found route: %s, flags %lx\n",
			AddressString(domain, route->destination).Data(), route->flags);

		return route;
	}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	if (candidate != NULL)
		return candidate;
	if (defaultRoute != NULL
		&& (defaultRoute->interface_address->interface->device->flags
			& IFF_LINK) == 0) {
		if (candidate == NULL)
			return defaultRoute;
	} else if (defaultRoute != NULL)
		return defaultRoute;
// SPDX-SnippetEnd
	return candidate;
}


static void
put_route_internal(struct net_domain_private* domain, net_route* _route)
{
	ASSERT_LOCKED_RECURSIVE(&domain->lock);

	net_route_private* route = (net_route_private*)_route;
	if (route == NULL || atomic_add(&route->ref_count, -1) != 1)
		return;

	// delete route - it must already have been removed at this point
	if (route->interface_address != NULL)
		((InterfaceAddress*)route->interface_address)->ReleaseReference();

	delete route;
}


static struct net_route*
get_route_internal(struct net_domain_private* domain,
	const struct sockaddr* address)
{
	ASSERT_LOCKED_RECURSIVE(&domain->lock);
	net_route_private* route = NULL;

	if (address->sa_family == AF_LINK) {
		// special address to find an interface directly
		RouteList::Iterator iterator = domain->routes.GetIterator();
		const sockaddr_dl* link = (const sockaddr_dl*)address;

		while (iterator.HasNext()) {
			route = iterator.Next();

			net_device* device = route->interface_address->interface->device;

			if ((link->sdl_nlen > 0
					&& !strncmp(device->name, (const char*)link->sdl_data,
							IF_NAMESIZE))
				|| (link->sdl_nlen == 0 && link->sdl_alen > 0
					&& !memcmp(LLADDR(link), device->address.data,
							device->address.length)))
				break;
		}
	} else
		route = find_route(domain, address);

	if (route != NULL && atomic_add(&route->ref_count, 1) == 0) {
		// route has been deleted already
		route = NULL;
	}

	return route;
}


static void
update_route_infos(struct net_domain_private* domain)
{
	ASSERT_LOCKED_RECURSIVE(&domain->lock);
	RouteInfoList::Iterator iterator = domain->route_infos.GetIterator();

	while (iterator.HasNext()) {
		net_route_info* info = iterator.Next();

		put_route_internal(domain, info->route);
		info->route = get_route_internal(domain, &info->address);
	}
}


static sockaddr*
copy_address(UserBuffer& buffer, sockaddr* address)
{
	if (address == NULL)
		return NULL;

	return (sockaddr*)buffer.Push(address, address->sa_len);
}


static status_t
fill_route_entry(route_entry* target, void* _buffer, size_t bufferSize,
	net_route* route)
{
	UserBuffer buffer(((uint8*)_buffer) + sizeof(route_entry),
		bufferSize - sizeof(route_entry));

	target->destination = copy_address(buffer, route->destination);
	target->mask = copy_address(buffer, route->mask);
	target->gateway = copy_address(buffer, route->gateway);
	target->source = copy_address(buffer, route->interface_address->local);
	target->flags = route->flags;
	target->mtu = route->mtu;

	return buffer.Status();
}


//	#pragma mark - exported functions


/*!	Determines the size of a buffer large enough to contain the whole
	routing table.
*/
uint32
route_table_size(net_domain_private* domain)
{
	RecursiveLocker locker(domain->lock);
	uint32 size = 0;

	RouteList::Iterator iterator = domain->routes.GetIterator();
	while (iterator.HasNext()) {
		net_route_private* route = iterator.Next();
		size += IF_NAMESIZE + sizeof(route_entry);

		if (route->destination)
			size += route->destination->sa_len;
		if (route->mask)
			size += route->mask->sa_len;
		if (route->gateway)
			size += route->gateway->sa_len;
	}

	return size;
}


/*!	Dumps a list of all routes into the supplied userland buffer.
	If the routes don't fit into the buffer, an error (\c ENOBUFS) is
	returned.
*/
status_t
list_routes(net_domain_private* domain, void* buffer, size_t size)
{
	RecursiveLocker _(domain->lock);

	RouteList::Iterator iterator = domain->routes.GetIterator();
	const size_t kBaseSize = IF_NAMESIZE + sizeof(route_entry);
	size_t spaceLeft = size;

	sockaddr zeros;
	memset(&zeros, 0, sizeof(sockaddr));
	zeros.sa_family = domain->family;
	zeros.sa_len = sizeof(sockaddr);

	while (iterator.HasNext()) {
		net_route* route = iterator.Next();

		size = kBaseSize;

		sockaddr* destination = NULL;
		sockaddr* mask = NULL;
		sockaddr* gateway = NULL;
		uint8* next = (uint8*)buffer + size;

		if (route->destination != NULL) {
			destination = (sockaddr*)next;
			next += route->destination->sa_len;
			size += route->destination->sa_len;
		}
		if (route->mask != NULL) {
			mask = (sockaddr*)next;
			next += route->mask->sa_len;
			size += route->mask->sa_len;
		}
		if (route->gateway != NULL) {
			gateway = (sockaddr*)next;
			next += route->gateway->sa_len;
			size += route->gateway->sa_len;
		}

		if (spaceLeft < size)
			return ENOBUFS;

		ifreq request;
		memset(&request, 0, sizeof(request));

		strlcpy(request.ifr_name, route->interface_address->interface->name,
			IF_NAMESIZE);
		request.ifr_route.destination = destination;
		request.ifr_route.mask = mask;
		request.ifr_route.gateway = gateway;
		request.ifr_route.mtu = route->mtu;
		request.ifr_route.flags = route->flags;

		// copy data into userland buffer
		if (user_memcpy(buffer, &request, kBaseSize) < B_OK
			|| (route->destination != NULL
				&& user_memcpy(request.ifr_route.destination,
					route->destination, route->destination->sa_len) < B_OK)
			|| (route->mask != NULL && user_memcpy(request.ifr_route.mask,
					route->mask, route->mask->sa_len) < B_OK)
			|| (route->gateway != NULL && user_memcpy(request.ifr_route.gateway,
					route->gateway, route->gateway->sa_len) < B_OK))
			return B_BAD_ADDRESS;

		buffer = (void*)next;
		spaceLeft -= size;
	}

	return B_OK;
}


status_t
control_routes(struct net_interface* _interface, net_domain* domain,
	int32 option, void* argument, size_t length)
{
	TRACE("control_routes(interface %p, domain %p, option %" B_PRId32 ")\n",
		_interface, domain, option);
	Interface* interface = (Interface*)_interface;

	if (geteuid() != 0)
		return B_NOT_ALLOWED;

	switch (option) {
		case SIOCADDRT:
		case SIOCDELRT:
		{
			// add or remove a route
			if (length != sizeof(struct ifreq))
				return B_BAD_VALUE;

			route_entry entry;
			if (user_memcpy(&entry, &((ifreq*)argument)->ifr_route,
					sizeof(route_entry)) != B_OK)
				return B_BAD_ADDRESS;
			if (IS_USER_ADDRESS(argument)) {
				if (entry.destination != NULL && !IS_USER_ADDRESS(entry.destination))
					return B_BAD_ADDRESS;
				if (entry.mask != NULL && !IS_USER_ADDRESS(entry.mask))
					return B_BAD_ADDRESS;
				if (entry.gateway != NULL && !IS_USER_ADDRESS(entry.gateway))
					return B_BAD_ADDRESS;
			}

			net_route_private route;
			status_t status;
			if ((status = user_copy_address(entry.destination,
					&route.destination)) != B_OK
				|| (status = user_copy_address(entry.mask, &route.mask)) != B_OK
				|| (status = user_copy_address(entry.gateway, &route.gateway))
					!= B_OK)
				return status;

			InterfaceAddress* address
				= interface->FirstForFamily(domain->family);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			if (domain->family == AF_INET6 && address != NULL) {
				RecursiveLocker addressLocker(interface->Lock());
				size_t count = interface->CountAddresses();
				InterfaceAddress* nonTentative = NULL;
				for (size_t i = 0; i < count; i++) {
					InterfaceAddress* candidate = interface->AddressAt(i);
					if (candidate == NULL)
						continue;
					if (candidate->local != NULL
						&& candidate->local->sa_family == AF_INET6
						&& (candidate->flags & IFAF_TENTATIVE) == 0) {
						const sockaddr_in6* local
							= (const sockaddr_in6*)candidate->local;
						if (!IN6_IS_ADDR_LINKLOCAL(&local->sin6_addr)
							&& !r5_ipv6_unspecified(local->sin6_addr)
							&& !r5_ipv6_loopback(local->sin6_addr)
							&& !IN6_IS_ADDR_MULTICAST(&local->sin6_addr)) {
							if (nonTentative != NULL)
								nonTentative->ReleaseReference();
							address->ReleaseReference();
							address = candidate;
							nonTentative = NULL;
							break;
						}
						if (nonTentative == NULL) {
							nonTentative = candidate;
							continue;
						}
					}
					candidate->ReleaseReference();
				}
				if (nonTentative != NULL) {
					if ((address->flags & IFAF_TENTATIVE) != 0) {
						address->ReleaseReference();
						address = nonTentative;
					} else
						nonTentative->ReleaseReference();
				}
			}
// SPDX-SnippetEnd

			route.mtu = entry.mtu;
			route.flags = entry.flags;
			route.interface_address = address;

			if (option == SIOCADDRT)
				status = add_route(domain, &route);
			else
				status = remove_route(domain, &route);

			if (address != NULL)
				address->ReleaseReference();
			return status;
		}
	}
	return B_BAD_VALUE;
}


status_t
add_route(struct net_domain* _domain, const struct net_route* newRoute)
{
	struct net_domain_private* domain = (net_domain_private*)_domain;

	TRACE("add route to domain %s: dest %s, mask %s, gw %s, flags %lx\n",
		domain->name,
		AddressString(domain, newRoute->destination
			? newRoute->destination : NULL).Data(),
		AddressString(domain, newRoute->mask ? newRoute->mask : NULL).Data(),
		AddressString(domain, newRoute->gateway
			? newRoute->gateway : NULL).Data(),
		newRoute->flags);

	if (domain == NULL || newRoute == NULL
		|| newRoute->interface_address == NULL
		|| ((newRoute->flags & RTF_HOST) != 0 && newRoute->mask != NULL)
		|| ((newRoute->flags & RTF_DEFAULT) == 0
			&& newRoute->destination == NULL)
		|| ((newRoute->flags & RTF_GATEWAY) != 0 && newRoute->gateway == NULL)
		|| !domain->address_module->check_mask(newRoute->mask))
		return B_BAD_VALUE;

	RecursiveLocker _(domain->lock);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Whoever removes an interface or an address marks it first, and removes
	// its routes after that, with this lock.
	InterfaceAddress* address = (InterfaceAddress*)newRoute->interface_address;
	if (address->IsDetached()
		|| ((Interface*)address->interface)->IsRemoved())
		return B_DEVICE_NOT_FOUND;

	// SPDX-SnippetEnd
	net_route_private* route = find_route(domain, newRoute);
	if (route != NULL)
		return B_FILE_EXISTS;

	route = new (std::nothrow) net_route_private;
	if (route == NULL)
		return B_NO_MEMORY;

	if (domain->address_module->copy_address(newRoute->destination,
			&route->destination, (newRoute->flags & RTF_DEFAULT) != 0,
			newRoute->mask) != B_OK
		|| domain->address_module->copy_address(newRoute->mask, &route->mask,
			(newRoute->flags & RTF_DEFAULT) != 0, NULL) != B_OK
		|| domain->address_module->copy_address(newRoute->gateway,
			&route->gateway, false, NULL) != B_OK) {
		delete route;
		return B_NO_MEMORY;
	}

	route->flags = newRoute->flags;
	route->interface_address = newRoute->interface_address;
	((InterfaceAddress*)route->interface_address)->AcquireReference();
	route->mtu = 0;
	route->ref_count = 1;

	// Insert the route sorted by completeness of its mask

	RouteList::Iterator iterator = domain->routes.GetIterator();
	net_route_private* before = NULL;

	while ((before = iterator.Next()) != NULL) {
		// if the before mask is less specific than the one of the route,
		// we can insert it before that route.
		if (domain->address_module->first_mask_bit(before->mask)
				> domain->address_module->first_mask_bit(route->mask))
			break;

		if ((route->flags & RTF_DEFAULT) != 0
			&& (before->flags & RTF_DEFAULT) != 0) {
			// both routes are equal - let the link speed decide the
			// order
			if (before->interface_address->interface->device->link_speed
					< route->interface_address->interface->device->link_speed)
				break;
		}
	}

	domain->routes.InsertBefore(before, route);
	update_route_infos(domain);

	return B_OK;
}


status_t
remove_route(struct net_domain* _domain, const struct net_route* removeRoute)
{
	struct net_domain_private* domain = (net_domain_private*)_domain;

	TRACE("remove route from domain %s: dest %s, mask %s, gw %s, flags %lx\n",
		domain->name,
		AddressString(domain, removeRoute->destination
			? removeRoute->destination : NULL).Data(),
		AddressString(domain, removeRoute->mask
			? removeRoute->mask : NULL).Data(),
		AddressString(domain, removeRoute->gateway
			? removeRoute->gateway : NULL).Data(),
		removeRoute->flags);

	RecursiveLocker locker(domain->lock);

	net_route_private* route = find_route(domain, removeRoute);
	if (route == NULL)
		return B_ENTRY_NOT_FOUND;

	domain->routes.Remove(route);

	put_route_internal(domain, route);
	update_route_infos(domain);

	return B_OK;
}


status_t
get_route_information(struct net_domain* _domain, void* value, size_t length)
{
	struct net_domain_private* domain = (net_domain_private*)_domain;

	if (length < sizeof(route_entry))
		return B_BAD_VALUE;

	route_entry entry;
	if (user_memcpy(&entry, value, sizeof(route_entry)) < B_OK)
		return B_BAD_ADDRESS;

	sockaddr_storage destination;
	status_t status = user_copy_address(entry.destination, &destination);
	if (status != B_OK)
		return status;

	RecursiveLocker locker(domain->lock);

	net_route_private* route = find_route(domain, (sockaddr*)&destination);
	if (route == NULL)
		return B_ENTRY_NOT_FOUND;

	status = fill_route_entry(&entry, value, length, route);
	if (status != B_OK)
		return status;

	return user_memcpy(value, &entry, sizeof(route_entry));
}


void
invalidate_routes(net_domain* _domain, net_interface* interface)
{
	net_domain_private* domain = (net_domain_private*)_domain;
	RecursiveLocker locker(domain->lock);

	TRACE("invalidate_routes(%i, %s)\n", domain->family, interface->name);

	RouteList::Iterator iterator = domain->routes.GetIterator();
	while (iterator.HasNext()) {
		net_route* route = iterator.Next();

		if (route->interface_address->interface == interface)
			remove_route(domain, route);
	}
}


void
invalidate_routes(InterfaceAddress* address)
{
	net_domain_private* domain = (net_domain_private*)address->domain;

	TRACE("invalidate_routes(%s)\n",
		AddressString(domain, address->local).Data());

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// An IPv6 default or gateway route is bound to a global address when the
	// interface has one. When that address goes (lifetime end, renumbering)
	// the route moves to another address on the same interface instead of
	// going with it: a global one if there is one, else the link-local one.
	// The replacement is looked up before the domain lock is taken, because
	// the interface lock comes first everywhere else.
	InterfaceAddress* replacement = NULL;
	Interface* interface = (Interface*)address->interface;
	if (domain->family == AF_INET6 && interface != NULL) {
		for (size_t index = 0;; index++) {
			InterfaceAddress* candidate = interface->AddressAt(index);
			if (candidate == NULL)
				break;
			bool usable = candidate != address
				&& candidate->domain == address->domain
				&& candidate->local != NULL
				&& candidate->local->sa_family == AF_INET6;
			const sockaddr_in6* local = usable
				? (const sockaddr_in6*)candidate->local : NULL;
			// The IN6_IS_ADDR_UNSPECIFIED and _LOOPBACK macros need
			// in6addr_any, which the kernel does not have.
			if (usable && (r5_ipv6_unspecified(local->sin6_addr)
					|| r5_ipv6_loopback(local->sin6_addr)
					|| IN6_IS_ADDR_MULTICAST(&local->sin6_addr)))
				usable = false;
			bool better = usable && (replacement == NULL
				|| (IN6_IS_ADDR_LINKLOCAL(&((const sockaddr_in6*)
						replacement->local)->sin6_addr)
					&& !IN6_IS_ADDR_LINKLOCAL(&local->sin6_addr)));
			if (better) {
				if (replacement != NULL)
					replacement->ReleaseReference();
				replacement = candidate;
			} else
				candidate->ReleaseReference();
		}
	}
// SPDX-SnippetEnd

	RecursiveLocker locker(domain->lock);

	RouteList::Iterator iterator = domain->routes.GetIterator();
	while (iterator.HasNext()) {
		net_route* route = iterator.Next();

		if (route->interface_address != address)
			continue;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		if (replacement != NULL && !replacement->IsDetached()
			&& (route->flags & (RTF_GATEWAY | RTF_DEFAULT)) != 0
			&& (route->flags & (RTF_LOCAL | RTF_HOST)) == 0) {
			replacement->AcquireReference();
			route->interface_address = replacement;
			address->ReleaseReference();
			continue;
		}
// SPDX-SnippetEnd
		remove_route(domain, route);
	}
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	locker.Unlock();
	if (replacement != NULL)
		replacement->ReleaseReference();
// SPDX-SnippetEnd
}


struct net_route*
get_route(struct net_domain* _domain, const struct sockaddr* address)
{
	struct net_domain_private* domain = (net_domain_private*)_domain;
	RecursiveLocker locker(domain->lock);

	return get_route_internal(domain, address);
}


status_t
get_device_route(struct net_domain* domain, uint32 index, net_route** _route)
{
	Interface* interface = get_interface_for_device(domain, index);
	if (interface == NULL)
		return ENETUNREACH;

	net_route_private* route
		= &interface->DomainDatalink(domain->family)->direct_route;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The route is a part of the interface: the reference to its address keeps
	// the interface alive until put_route().
	((InterfaceAddress*)route->interface_address)->AcquireReference();
	// SPDX-SnippetEnd
	*_route = route;

	interface->ReleaseReference();
	return B_OK;
}


status_t
get_buffer_route(net_domain* _domain, net_buffer* buffer, net_route** _route)
{
	net_domain_private* domain = (net_domain_private*)_domain;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// This locks the address table, so it must come before the domain is
	// locked: update_interface_address() adds and removes routes with the
	// address table locked.
	InterfaceAddress* localDest = get_interface_address(buffer->destination);
	// SPDX-SnippetEnd

	RecursiveLocker _(domain->lock);

	net_route* route = get_route_internal(domain, buffer->destination);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (route == NULL && localDest != NULL)
		localDest->ReleaseReference();

	// SPDX-SnippetEnd
	if (route == NULL)
		return ENETUNREACH;

	status_t status = B_OK;
	sockaddr* source = buffer->source;

	// TODO: we are quite relaxed in the address checking here
	// as we might proceed with source = INADDR_ANY.

	if (route->interface_address != NULL
		&& route->interface_address->local != NULL) {
		status = domain->address_module->update_to(source,
			route->interface_address->local);
	}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	if (status == B_OK && localDest != NULL && localDest->local != NULL
		&& domain->address_module->is_empty_address(source, false)) {
		uint16 port = domain->address_module->get_port(source);
		status = domain->address_module->set_to(source, localDest->local);
		if (status == B_OK)
			domain->address_module->set_port(source, port);
		localDest->ReleaseReference();
	} else if (localDest != NULL)
		localDest->ReleaseReference();

// SPDX-SnippetEnd
	if (status != B_OK)
		put_route_internal(domain, route);
	else
		*_route = route;

	return status;
}


void
put_route(struct net_domain* _domain, net_route* route)
{
	struct net_domain_private* domain = (net_domain_private*)_domain;
	if (domain == NULL || route == NULL)
		return;

	RecursiveLocker locker(domain->lock);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	InterfaceAddress* address = (InterfaceAddress*)route->interface_address;
	if (address != NULL && (address->flags & IFAF_DIRECT_ADDRESS) != 0) {
		// from get_device_route()
		address->ReleaseReference();
		return;
	}

	// SPDX-SnippetEnd
	put_route_internal(domain, (net_route*)route);
}


status_t
register_route_info(struct net_domain* _domain, struct net_route_info* info)
{
	struct net_domain_private* domain = (net_domain_private*)_domain;
	RecursiveLocker locker(domain->lock);

	domain->route_infos.Add(info);
	info->route = get_route_internal(domain, &info->address);

	return B_OK;
}


status_t
unregister_route_info(struct net_domain* _domain, struct net_route_info* info)
{
	struct net_domain_private* domain = (net_domain_private*)_domain;
	RecursiveLocker locker(domain->lock);

	domain->route_infos.Remove(info);
	if (info->route != NULL)
		put_route_internal(domain, info->route);

	return B_OK;
}


status_t
update_route_info(struct net_domain* _domain, struct net_route_info* info)
{
	struct net_domain_private* domain = (net_domain_private*)_domain;
	RecursiveLocker locker(domain->lock);

	put_route_internal(domain, info->route);
	info->route = get_route_internal(domain, &info->address);
	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
static bool
r5_ipv6_unspecified(const in6_addr& address)
{
	for (int i = 0; i < 16; i++) {
		if (address.s6_addr[i] != 0)
			return false;
	}
	return true;
}


static bool
r5_ipv6_loopback(const in6_addr& address)
{
	for (int i = 0; i < 15; i++) {
		if (address.s6_addr[i] != 0)
			return false;
	}
	return address.s6_addr[15] == 1;
}


static bool
r5_ipv6_source_needs_upgrade(const sockaddr* address)
{
	if (address == NULL || address->sa_family != AF_INET6)
		return true;

	const sockaddr_in6* in6 = (const sockaddr_in6*)address;
	return IN6_IS_ADDR_LINKLOCAL(&in6->sin6_addr)
		|| r5_ipv6_unspecified(in6->sin6_addr)
		|| r5_ipv6_loopback(in6->sin6_addr)
		|| IN6_IS_ADDR_MULTICAST(&in6->sin6_addr);
}


void
r5_rebind_ipv6_offlink_routes(Interface* interface, net_domain_private* domain,
	InterfaceAddress* source)
{
	if (interface == NULL || domain == NULL || source == NULL
		|| source->local == NULL || domain->family != AF_INET6
		|| (source->flags & IFAF_TENTATIVE) != 0)
		return;
	if (r5_ipv6_source_needs_upgrade(source->local))
		return;

	RecursiveLocker _(domain->lock);
	RouteList::Iterator iterator = domain->routes.GetIterator();
	while (net_route_private* route = iterator.Next()) {
		if (route->interface_address == NULL
			|| route->interface_address->interface != interface)
			continue;
		if ((route->flags & (RTF_GATEWAY | RTF_DEFAULT)) == 0)
			continue;
		if ((route->flags & (RTF_LOCAL | RTF_HOST)) != 0)
			continue;
		if (!r5_ipv6_source_needs_upgrade(route->interface_address->local))
			continue;

		InterfaceAddress* previous
			= (InterfaceAddress*)route->interface_address;
		source->AcquireReference();
		route->interface_address = source;
		previous->ReleaseReference();
	}
}
// SPDX-SnippetEnd

