#!/bin/bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Host test of BNetworkRoute::GetRoutes() while the route table changes between
# its two requests (issue #4838). The real NetworkRoute.cpp runs against a small
# stand-in for the network stack. Takes a few seconds.
# Another source file to test can be given as the first argument.
set -eu
root=$(cd "$(dirname "$0")/.." && pwd)
source=${1:-$root/distro/rest/src/kits/network/libnetapi/NetworkRoute.cpp}
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
mkdir -p "$out/include/net" "$out/include/sys"

cat > "$out/include/sys/sockio.h" <<'END'
#define SIOCGRTSIZE		8926
#define SIOCGRTTABLE	8927
END
cat > "$out/include/net/if.h" <<'END'
#pragma once
#include <stdint.h>
#include <sys/types.h>

#define IF_NAMESIZE		32
#define AF_UNSPEC		0
#define AF_INET			1
#define SOCK_DGRAM		1
#define RTF_DEFAULT		0x80

struct sockaddr { uint8_t sa_len; uint8_t sa_family; uint8_t sa_data[14]; };
struct sockaddr_storage { uint8_t ss_len; uint8_t ss_family; char pad[126]; };
struct route_entry {
	sockaddr*	destination;
	sockaddr*	mask;
	sockaddr*	gateway;
	sockaddr*	source;
	uint32_t	flags;
	uint32_t	mtu;
};
struct ifreq { char ifr_name[IF_NAMESIZE]; route_entry ifr_route; };
struct ifconf { int ifc_len; union { void* ifc_buf; int ifc_value; }; };

int socket(int family, int type, int protocol);
int ioctl(int fd, unsigned long op, ...);
END
cat > "$out/include/AutoDeleter.h" <<'END'
#pragma once
#include <stdlib.h>
struct MemoryDeleter {
	MemoryDeleter(void* memory = NULL) : fMemory(memory) {}
	~MemoryDeleter() { free(fMemory); }
	void SetTo(void* memory) { free(fMemory); fMemory = memory; }
	bool IsSet() const { return fMemory != NULL; }
	void* Get() const { return fMemory; }
	void* fMemory;
};
struct FileDescriptorCloser {
	FileDescriptorCloser(int fd) : fFD(fd) {}
	bool IsSet() const { return fFD >= 0; }
	int Get() const { return fFD; }
	int fFD;
};
END
cat > "$out/include/NetworkRoute.h" <<'END'
#pragma once
#include <errno.h>
#include <new>
#include <vector>
#include <net/if.h>
typedef int32_t status_t;
typedef int32_t int32;
typedef uint32_t uint32;
typedef uint8_t uint8;
typedef uintptr_t addr_t;
enum { B_OK = 0, B_NO_MEMORY = -1, B_BAD_VALUE = -2, B_ENTRY_NOT_FOUND = -3 };
template<class T, bool Owning> struct BObjectList {
	BObjectList(int32 = 20) {}
	~BObjectList() { for (T* item : fItems) delete item; }
	bool AddItem(T* item) { fItems.push_back(item); return true; }
	int32 CountItems() const { return (int32)fItems.size(); }
	T* ItemAt(int32 index) const { return fItems[index]; }
	std::vector<T*> fItems;
};
END
# the class itself, as the public header has it
cat >> "$out/include/NetworkRoute.h" <<'END'
class BNetworkRoute {
public:
	BNetworkRoute();
	~BNetworkRoute();
	status_t SetTo(const BNetworkRoute& other);
	status_t SetTo(const route_entry& routeEntry);
	void Adopt(BNetworkRoute& other);
	const route_entry& RouteEntry() const;
	const sockaddr* Destination() const;
	status_t SetDestination(const sockaddr& destination);
	void UnsetDestination();
	const sockaddr* Mask() const;
	status_t SetMask(const sockaddr& mask);
	void UnsetMask();
	const sockaddr* Gateway() const;
	status_t SetGateway(const sockaddr& gateway);
	void UnsetGateway();
	const sockaddr* Source() const;
	status_t SetSource(const sockaddr& source);
	void UnsetSource();
	uint32 Flags() const;
	void SetFlags(uint32 flags);
	uint32 MTU() const;
	void SetMTU(uint32 mtu);
	int AddressFamily() const;
	static status_t GetDefaultRoute(int, const char*, BNetworkRoute&);
	static status_t GetDefaultGateway(int, const char*, sockaddr&);
	static status_t GetRoutes(int, BObjectList<BNetworkRoute, true>&);
	static status_t GetRoutes(int, const char*,
		BObjectList<BNetworkRoute, true>&);
	static status_t GetRoutes(int, const char*, uint32,
		BObjectList<BNetworkRoute, true>&);
private:
	BNetworkRoute(const BNetworkRoute& other);
	status_t _AllocateAndSetAddress(const sockaddr& from, sockaddr*& to);
	void _FreeAndUnsetAddress(sockaddr*& address);
	route_entry fRouteEntry;
};
END

cat > "$out/test.cpp" <<'END'
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/sockio.h>
#include <NetworkRoute.h>

// The table: routes now, and after each time the size was asked.
static int sRoutes;
static int sChange;
static int sSizeRequests;
static bool sAddOnce;
static const int kRecord = IF_NAMESIZE + sizeof(route_entry)
	+ 2 * sizeof(sockaddr);

int socket(int, int, int) { return 3; }

int
ioctl(int, unsigned long op, ...)
{
	va_list args;
	va_start(args, op);
	ifconf* config = va_arg(args, ifconf*);
	va_end(args);
	if (op == SIOCGRTSIZE) {
		config->ifc_value = sRoutes * kRecord;
		sRoutes += sChange;
		sSizeRequests++;
		if (sAddOnce)
			sChange = 0;
		return 0;
	}
	// as list_routes() in the network stack: fills what there is, and does
	// not say how much that was
	char* buffer = (char*)config->ifc_buf;
	int left = config->ifc_len;
	for (int i = 0; i < sRoutes; i++) {
		if (left < kRecord) {
			errno = ENOBUFS;
			return -1;
		}
		ifreq request;
		memset(&request, 0, sizeof(request));
		snprintf(request.ifr_name, IF_NAMESIZE, "/dev/net/test/0");
		sockaddr address = { sizeof(sockaddr), AF_INET, {} };
		sockaddr* next = (sockaddr*)(buffer + sizeof(ifreq));
		request.ifr_route.destination = next;
		request.ifr_route.gateway = next + 1;
		request.ifr_route.flags = i == 0 ? RTF_DEFAULT : 0;
		memcpy(next, &address, sizeof(address));
		memcpy(next + 1, &address, sizeof(address));
		memcpy(buffer, &request, sizeof(request));
		buffer += kRecord;
		left -= kRecord;
	}
	return 0;
}

static int sFailed;

static void
check(const char* name, int routes, int change, status_t expected, int count)
{
	sRoutes = routes;
	sChange = change;
	sSizeRequests = 0;
	BObjectList<BNetworkRoute, true> list;
	status_t status = BNetworkRoute::GetRoutes(AF_INET, list);
	bool ok = status == expected && list.CountItems() == count
		&& sSizeRequests <= 5;
	printf("%s: %s (status %d, %d routes)\n", ok ? "PASS" : "FAIL", name,
		(int)status, (int)list.CountItems());
	if (!ok)
		sFailed++;
}

int
main()
{
	check("nothing changes", 4, 0, B_OK, 4);
	check("no routes", 0, 0, B_OK, 0);
	check("one route goes away", 4, -1, B_OK, 3);
	check("all routes go away", 3, -3, B_OK, 0);
	check("routes keep coming", 3, 1, ENOBUFS, 0);

	sAddOnce = true;
	check("one route is added", 2, 1, B_OK, 3);
	sAddOnce = false;

	sockaddr_storage gateway;
	sRoutes = 2;
	sChange = -1;
	status_t status = BNetworkRoute::GetDefaultGateway(AF_INET,
		"/dev/net/test/0", (sockaddr&)gateway);
	printf("%s: gateway while a route goes away\n",
		status == B_OK ? "PASS" : "FAIL");
	if (status != B_OK)
		sFailed++;
	return sFailed != 0;
}
END
g++ -std=c++17 -g -fsanitize=address,undefined -Wall -Wno-multichar \
	-I"$out/include" -o "$out/test" "$out/test.cpp" "$source"
# fresh heap memory holds rubbish, as it can on the real system
ASAN_OPTIONS=max_malloc_fill_size=65536:malloc_fill_byte=190 "$out/test"
