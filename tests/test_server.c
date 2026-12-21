// SPDX-License-Identifier: BSD-3-Clause
#include <assert.h>
#include <errno.h>
#include <sys/socket.h>
#include <sys/wait.h>

static ssize_t test_send(int fd, const void *buf, size_t len, int flags);

#define main bcu_cli_main
#define send test_send
#include "../bcu.c"
#undef send
#undef main

static int send_limit, send_error, send_calls;

static ssize_t test_send(int fd, const void *buf, size_t len, int flags)
{
	if (fd != SERVER_INVALID_SOCKET)
		return send(fd, buf, len, flags);

	send_calls++;
	if (send_error) {
		errno = send_error;
		return -1;
	}
	return (size_t)send_limit < len ? send_limit : (ssize_t)len;
}

static struct mapping server_mappings[] = {
	{.name = "RAIL", .type = power, .initinfo = 240},
	{.name = NULL},
};

static struct board_info server_board = {.mappings = server_mappings};

static void set_window(struct sample_core *core, double value, double count)
{
	core->pavg_server[0] = value;
	core->pavg_server_data_size[0] = count;
}

static void expect_reply(int socket, const char *expected)
{
	char data[128];
	size_t used = 0;

	while (used < sizeof(data) - 1) {
		ssize_t n = recv(socket, data + used, sizeof(data) - 1 - used, MSG_DONTWAIT);

		assert(n > 0);
		used += (size_t)n;
		data[used] = '\0';
		if (strstr(data, expected))
			return;
	}
	assert(0);
}

static void test_request_stream(void)
{
	struct sample_core core = {.board = &server_board};
	struct server_client client = {0};
	int sockets[2];
	const char first[] = "data req";
	const char rest[] = "uest\r\ndata requestquit";
	char byte;

	assert(socketpair(AF_UNIX, SOCK_STREAM, 0, sockets) == 0);
	client.socket = sockets[0];
	assert(server_configure_client(client.socket) == 0);
	sample_build_show_order(&core);
	set_window(&core, 12.5, 1);

	assert(send(sockets[1], first, sizeof(first) - 1, 0) == sizeof(first) - 1);
	assert(server_service_client(&client, &core) == SERVER_CLIENT_CONTINUE);
	assert(core.pavg_server[0] == 12.5);
	assert(recv(sockets[1], &byte, 1, MSG_DONTWAIT) < 0 && server_socket_try_again(errno));

	assert(send(sockets[1], rest, sizeof(rest) - 1, 0) == sizeof(rest) - 1);
	assert(server_service_client(&client, &core) == SERVER_CLIENT_CONTINUE);
	expect_reply(sockets[1], "RAIL:12.500000;");
	assert(core.pavg_server_data_size[0] == 0);
	set_window(&core, 18, 1);
	assert(server_service_client(&client, &core) == SERVER_CLIENT_CONTINUE);
	expect_reply(sockets[1], "RAIL:18.000000;");
	assert(server_service_client(&client, &core) == SERVER_CLIENT_QUIT);

	server_close_client(&client, &core);
	assert(close(sockets[1]) == 0);
}

static void test_unsupported_request(void)
{
	struct sample_core core = {0};
	struct server_client client = {0};
	int sockets[2];
	const char request[] = "quit extra\r\nquit";

	assert(socketpair(AF_UNIX, SOCK_STREAM, 0, sockets) == 0);
	client.socket = sockets[0];
	assert(server_configure_client(client.socket) == 0);
	assert(send(sockets[1], request, sizeof(request), 0) == sizeof(request));
	assert(server_service_client(&client, &core) == SERVER_CLIENT_CONTINUE);
	expect_reply(sockets[1], "Unsupported request!");
	assert(server_service_client(&client, &core) == SERVER_CLIENT_QUIT);
	server_close_client(&client, &core);
	assert(close(sockets[1]) == 0);
}

static void test_pending_response(void)
{
	struct sample_core core = {.board = &server_board};
	struct server_client client = {.socket = SERVER_INVALID_SOCKET};
	int calls;

	sample_build_show_order(&core);
	set_window(&core, 10, 2);
	assert(server_queue_data(&client, &core) == 0);
	client.send_deadline = sample_time_us() + SERVER_SEND_TIMEOUT_US;
	send_limit = 3;
	assert(server_send_response(&client) == SERVER_CLIENT_CONTINUE);
	assert(client.sent == 3 && client.data_pending);

	send_error = EAGAIN;
	assert(server_send_response(&client) == SERVER_CLIENT_CONTINUE);
	send_error = EINTR;
	assert(server_send_response(&client) == SERVER_CLIENT_CONTINUE);
	assert(client.sent == 3 && client.data_pending);
	set_window(&core, 22, 1); /* A sample taken while the reply was pending. */
	send_error = ECONNRESET;
	assert(server_send_response(&client) == SERVER_CLIENT_ERROR);
	server_close_client(&client, &core);
	assert(fabs(core.pavg_server[0] - 14) < 1e-12 && core.pavg_server_data_size[0] == 3);
	assert(!client.data_pending && !client.output.data);

	assert(server_queue_data(&client, &core) == 0);
	client.send_deadline = 0;
	calls = send_calls;
	assert(server_send_response(&client) == SERVER_CLIENT_ERROR);
	assert(send_calls == calls);
	server_close_client(&client, &core);
	assert(fabs(core.pavg_server[0] - 14) < 1e-12 && core.pavg_server_data_size[0] == 3);

	assert(server_queue_data(&client, &core) == 0);
	client.send_deadline = sample_time_us() + SERVER_SEND_TIMEOUT_US;
	set_window(&core, 8, 1);
	send_error = 0;
	calls = send_calls;
	while (client.output.len)
		assert(server_send_response(&client) == SERVER_CLIENT_CONTINUE);
	assert(send_calls > calls + 1 && !client.data_pending);
	server_close_client(&client, &core);
	assert(core.pavg_server[0] == 8 && core.pavg_server_data_size[0] == 1);
}

static void test_closed_peer(void)
{
	struct sample_core core = {.board = &server_board};
	struct server_client client = {0};
	int sockets[2];

	assert(socketpair(AF_UNIX, SOCK_STREAM, 0, sockets) == 0);
	client.socket = sockets[0];
	assert(server_configure_client(client.socket) == 0);
	sample_build_show_order(&core);
	set_window(&core, 10, 1);
	assert(close(sockets[1]) == 0);
	assert(server_service_client(&client, &core) == SERVER_CLIENT_EOF);
	assert(server_queue_data(&client, &core) == 0);
	client.send_deadline = sample_time_us() + SERVER_SEND_TIMEOUT_US;
	assert(server_send_response(&client) == SERVER_CLIENT_ERROR);
	server_close_client(&client, &core);
	assert(core.pavg_server[0] == 10 && core.pavg_server_data_size[0] == 1);
}

static int test_listen_loopback(struct sockaddr_in *address)
{
	socklen_t length = sizeof(*address);
	int listener = socket(AF_INET, SOCK_STREAM, 0);

	assert(listener >= 0);
	address->sin_family = AF_INET;
	address->sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	address->sin_port = 0;
	assert(server_set_nonblocking(listener) == 0);
	assert(bind(listener, (struct sockaddr *)address, length) == 0);
	assert(getsockname(listener, (struct sockaddr *)address, &length) == 0);
	assert(listen(listener, 2) == 0);
	return listener;
}

static int test_connect(const struct sockaddr_in *address)
{
	struct timeval timeout = {.tv_sec = 3};
	int client = socket(AF_INET, SOCK_STREAM, 0);

	assert(client >= 0);
	assert(setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout)) == 0);
	assert(connect(client, (const struct sockaddr *)address, sizeof(*address)) == 0);
	return client;
}

static void request_timestamp(int socket)
{
	const char request[] = "data request";
	char reply[64];
	size_t len = 0;

	assert(send(socket, request, sizeof(request) - 1, 0) == sizeof(request) - 1);
	while (len < sizeof(reply)) {
		ssize_t n = recv(socket, reply + len, sizeof(reply) - len, 0);

		assert(n > 0);
		len += (size_t)n;
		if (memchr(reply, ';', len)) {
			assert(memchr(reply, 'T', len));
			return;
		}
	}
	assert(!"timestamp response lacks the semicolon");
}

static void expect_socket_end(int socket)
{
	char data;

	assert(recv(socket, &data, sizeof(data), 0) == 0);
	assert(close(socket) == 0);
}

static size_t read_dump_rows(const char *path, unsigned long *last_time)
{
	FILE *file = fopen(path, "r");
	char line[64];
	size_t count = 0;

	assert(file);
	assert(fgets(line, sizeof(line), file) && !strcmp(line, "time(ms)\n"));
	*last_time = 0;
	while (fgets(line, sizeof(line), file)) {
		char *end;
		unsigned long time_ms = strtoul(line, &end, 10);

		/* A second header or a reset time base is not a sample row. */
		assert(end != line && !strcmp(end, "\n") && time_ms >= *last_time);
		*last_time = time_ms;
		count++;
	}
	assert(!ferror(file) && fclose(file) == 0);
	return count;
}

static void test_capture_lifecycle(int quit)
{
	struct sockaddr_in address = {0};
	struct mapping no_mappings[] = {{.name = NULL}};
	struct board_info board = {.mappings = no_mappings};
	struct options_setting options = {
		.dump = 1,
		.dumpname = quit ? "server-quit.csv" : "server-sigint.csv",
	};
	unsigned long before_time, after_time;
	size_t rows_before;
	int listener, socket, status;
	pid_t child;
	FILE *file;

	assert(getenv("HOME") && !strcmp(getenv("HOME"), "."));
	file = fopen(options.dumpname, "wx");
	assert(file && fclose(file) == 0);
	listener = test_listen_loopback(&address);
	child = fork();
	assert(child >= 0);
	if (!child) {
		alarm(8);
		status = server_capture(listener, ntohs(address.sin_port), &options, &board);
		server_close_socket(listener);
		_exit(status ? EXIT_FAILURE : EXIT_SUCCESS);
	}
	assert(close(listener) == 0);

	socket = test_connect(&address);
	request_timestamp(socket);
	assert(shutdown(socket, SHUT_WR) == 0);
	expect_socket_end(socket);
	rows_before = read_dump_rows(options.dumpname, &before_time);
	assert(rows_before > 0);

	socket = test_connect(&address);
	request_timestamp(socket);
	if (quit) {
		assert(send(socket, "quit", 4, 0) == 4);
		expect_socket_end(socket);
	} else {
		assert(shutdown(socket, SHUT_WR) == 0);
		expect_socket_end(socket);
		assert(kill(child, SIGINT) == 0);
	}
	assert(waitpid(child, &status, 0) == child);
	assert(WIFEXITED(status) && WEXITSTATUS(status) == 0);
	assert(read_dump_rows(options.dumpname, &after_time) > rows_before);
	assert(after_time > before_time);
}

int main(void)
{
	test_request_stream();
	test_unsupported_request();
	test_pending_response();
	test_closed_peer();
	test_capture_lifecycle(1);
	test_capture_lifecycle(0);
	puts("Server protocol and capture lifecycle tests passed.");
	return 0;
}
