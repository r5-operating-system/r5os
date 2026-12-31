/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	Host test of the small web server that a TV gets a film from
	(docs/design/CHROMECAST.md): what it gives, to whom, and when it stops. Run
	by scripts/quality/host-tests.py --only scripts.
*/


#include "CastFileServer.cpp"

#include <vector>


static const char* kSecret = "00112233445566778899aabbccddeeff";
static const char* kPictureSecret = "ffeeddccbbaa99887766554433221100";
static int sFailed = 0;


static void
check(bool ok, const char* what)
{
	printf("%s %s\n", ok ? "ok  " : "FAIL", what);
	if (!ok)
		sFailed++;
}


static int
make_file(size_t size)
{
	char path[] = "/tmp/cast-file-XXXXXX";
	const int file = mkstemp(path);
	if (file < 0)
		abort();
	unlink(path);
	std::string data(size, '\0');
	for (size_t i = 0; i < size; i++)
		data[i] = (char)(i * 31 + (i >> 8));
	if (write(file, data.data(), size) != (ssize_t)size)
		abort();
	return file;
}


static int
connect_to(const std::string& url, const char* from = "127.0.0.1")
{
	unsigned port = 0;
	if (sscanf(url.c_str(), "http://127.0.0.1:%u/", &port) != 1)
		abort();
	const int client = socket(AF_INET, SOCK_STREAM, 0);
	struct sockaddr_in address;
	memset(&address, 0, sizeof(address));
	address.sin_family = AF_INET;
	address.sin_addr.s_addr = inet_addr(from);
	if (bind(client, (struct sockaddr*)&address, sizeof(address)) != 0)
		abort();
	address.sin_addr.s_addr = inet_addr("127.0.0.1");
	address.sin_port = htons((uint16_t)port);
	if (connect(client, (struct sockaddr*)&address, sizeof(address)) != 0)
		abort();
	return client;
}


static std::string
read_all(int client)
{
	std::string answer;
	char buffer[4096];
	ssize_t got;
	while ((got = recv(client, buffer, sizeof(buffer), 0)) > 0)
		answer.append(buffer, (size_t)got);
	close(client);
	return answer;
}


static std::string
ask(const std::string& url, const std::string& request,
	const char* from = "127.0.0.1")
{
	const int client = connect_to(url, from);
	// The server may have closed it already.
	send(client, request.data(), request.size(), MSG_NOSIGNAL);
	return read_all(client);
}


static std::string
get(const std::string& path, const std::string& more = "",
	const char* method = "GET")
{
	return std::string(method) + " " + path + " HTTP/1.1\r\nHost: r5\r\n" + more
		+ "\r\n";
}


static bool
has(const std::string& answer, const char* text)
{
	const size_t end = answer.find("\r\n\r\n");
	return answer.substr(0, end + 2).find(text) != std::string::npos;
}


static std::string
body(const std::string& answer)
{
	const size_t end = answer.find("\r\n\r\n");
	return end == std::string::npos ? "" : answer.substr(end + 4);
}


int
main()
{
	const in_addr_t local = inet_addr("127.0.0.1");
	const size_t kSize = 200000;
	std::string data(kSize, '\0');
	for (size_t i = 0; i < kSize; i++)
		data[i] = (char)(i * 31 + (i >> 8));

	CastFileServer server;
	check(server.Start(INADDR_ANY, local) != 0, "does not listen everywhere");
	check(server.Start(local, INADDR_ANY) != 0, "does not serve everybody");
	check(server.Start(local, local, 700000) == 0, "starts");
	check(server.FileURL().empty(), "no address without a file");
	check(server.SetFile(make_file(kSize), "video/mp4", kSecret) == 0,
		"takes a file");
	server.SetPicture("a picture", "image/png", kPictureSecret);
	const std::string url = server.FileURL();
	const std::string path = std::string("/") + kSecret;
	check(url.size() > path.size()
		&& url.compare(url.size() - path.size(), path.size(), path) == 0,
		"the address ends in the secret");

	std::string answer = ask(url, get(path));
	check(has(answer, "HTTP/1.1 200 OK\r\n")
		&& has(answer, "Content-Type: video/mp4\r\n")
		&& has(answer, "Content-Length: 200000\r\n")
		&& has(answer, "Accept-Ranges: bytes\r\n") && body(answer) == data,
		"the whole file");
	check(server.BytesSent() == (int64_t)kSize, "counts the bytes");
	answer = ask(url, get(path, "", "HEAD"));
	check(has(answer, "Content-Length: 200000\r\n") && body(answer).empty(),
		"HEAD has no body");
	answer = ask(url, get(std::string("/") + kPictureSecret));
	check(has(answer, "Content-Type: image/png\r\n")
		&& body(answer) == "a picture", "the picture");

	answer = ask(url, get(path, "Range: bytes=100-199\r\n"));
	check(has(answer, "HTTP/1.1 206 Partial Content\r\n")
		&& has(answer, "Content-Range: bytes 100-199/200000\r\n")
		&& body(answer) == data.substr(100, 100), "a range");
	answer = ask(url, get(path, "range:bytes=199990-\r\n"));
	check(has(answer, "206") && body(answer) == data.substr(199990),
		"from a place to the end");
	answer = ask(url, get(path, "Range: bytes=-1\r\n"));
	check(has(answer, "Content-Range: bytes 199999-199999/200000\r\n")
		&& body(answer) == data.substr(199999), "the last byte");
	answer = ask(url, get(path, "Range: bytes=199999-999999999\r\n"));
	check(has(answer, "206") && body(answer).size() == 1,
		"a range that goes past the end is cut off");
	answer = ask(url, get(path, "Range: bytes=200000-\r\n"));
	check(has(answer, "416") && has(answer, "bytes */200000")
		&& body(answer).empty(), "past the end");
	answer = ask(url, get(path, "Range: bytes=-0\r\n"));
	check(has(answer, "416"), "the last 0 bytes");
	const char* const kOdd[] = {"Range: bytes=0-1,5-6\r\n",
		"Range: bytes=9-5\r\n", "Range: bytes=x-\r\n", "Range: bytes=-\r\n",
		"Range: lines=1-2\r\n", "Range: bytes=99999999999999999999-\r\n"};
	for (const char* odd : kOdd) {
		answer = ask(url, get(path, odd));
		check(has(answer, "200 OK") && body(answer).size() == kSize, odd);
	}

	check(has(ask(url, get("/")), "404"), "no list of files");
	check(has(ask(url, get("/00112233445566778899aabbccddeefe")), "404"),
		"a wrong secret");
	check(has(ask(url, get(path + "/../../etc/passwd")), "404"),
		"no other path");
	check(has(ask(url, get(path, "", "PUT")), "405"), "no writing");
	check(has(ask(url, "GET\r\n\r\n"), "400"), "a broken request");
	check(ask(url, get(path + std::string(9000, 'x'))).empty(),
		"a request that is too long gets no answer");
	check(ask(url, get(path), "127.0.0.2").empty(),
		"somebody else gets no answer");

	int64_t start = now();
	check(ask(url, "GET / HTTP/1.1\r\n").empty() && now() - start < 3000000,
		"half a request ends after a while");

	// A TV that reads slowly keeps its connection, and new ones still work.
	server.SetFile(make_file(8 * 1000 * 1000), "video/mp4", kSecret);
	std::vector<int> slow;
	for (int i = 0; i < kCastMaxConnections; i++) {
		slow.push_back(connect_to(url));
		const std::string request = get(path);
		send(slow[i], request.data(), request.size(), MSG_NOSIGNAL);
		usleep(20000);
	}
	usleep(1000000);
	bool answered = false;
	for (int i = 0; i < 5 && !answered; i++) {
		answered = has(ask(url, get(path, "Range: bytes=0-0\r\n")), "206");
		usleep(300000);
	}
	check(answered, "a new connection takes the place of the slowest");
	check(read_all(slow.back()).size() > 8 * 1000 * 1000,
		"a slow reader still gets everything");
	slow.pop_back();

	server.SetFile(make_file(10), "video/mp4",
		"abcdefabcdefabcdefabcdefabcdefab");
	check(has(ask(url, get(path)), "404"), "the last file is gone");
	check(server.BytesSent() == 0, "counts again from 0");

	start = now();
	server.Stop();
	check(now() - start < 2000000, "stops at once");
	for (int client : slow)
		close(client);
	const int client = socket(AF_INET, SOCK_STREAM, 0);
	struct sockaddr_in address;
	memset(&address, 0, sizeof(address));
	address.sin_family = AF_INET;
	address.sin_addr.s_addr = local;
	unsigned port = 0;
	sscanf(url.c_str(), "http://127.0.0.1:%u/", &port);
	address.sin_port = htons((uint16_t)port);
	check(connect(client, (struct sockaddr*)&address, sizeof(address)) != 0,
		"nobody listens after that");
	close(client);
	check(server.Start(local, local) == 0, "starts again");
	check(server.SetFile(open("/", O_RDONLY), "video/mp4", kSecret) != 0,
		"a folder is no file");

	printf("%d failed\n", sFailed);
	return sFailed == 0 ? 0 : 1;
}
