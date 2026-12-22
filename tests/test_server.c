// SPDX-License-Identifier: BSD-3-Clause
#include <assert.h>
#include <errno.h>
#include <sys/socket.h>
#include <sys/wait.h>

static ssize_t test_send(int fd, const void *buf, size_t len, int flags);
static int test_accept(int fd, struct sockaddr *addr, socklen_t *length);

#define main bcu_cli_main
#define send test_send
#define accept test_accept
#define build_device_linkedlist_smart test_build_device_linkedlist_smart
#define free_device_linkedlist_backward test_free_device_linkedlist_backward
#include "../bcu.c"
#undef free_device_linkedlist_backward
#undef build_device_linkedlist_smart
#undef accept
#undef send
#undef main

static int send_limit, send_error, send_calls;
static int capture_clients, capture_reverse_current;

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

static int test_accept(int fd, struct sockaddr *addr, socklen_t *length)
{
	int socket = accept(fd, addr, length);

	if (socket >= 0)
		capture_clients++;
	return socket;
}

static int capture_transfer(void *bus, int addr, const unsigned char *tx,
			    int tx_len, unsigned char *rx, int rx_len)
{
	(void)bus;
	(void)tx;
	(void)tx_len;
	if (addr == 0x11)
		return -1;
	assert(addr == 0x10);
	if (rx_len) {
		assert(rx_len == 16);
		memset(rx, 0, rx_len);
		if (capture_reverse_current) {
			rx[0] = 0x02; /* 0.25 V */
			rx[8] = 0xf0; /* -12.5 mV, bipolar */
		} else {
			rx[0] = 0x08; /* VBUS is 1 V. */
			rx[8] = capture_clients == 1 ? 0 : 0x80; /* 0 or 50 mV across 100 mOhm. */
		}
	}
	return 0;
}

static struct i2c_device capture_bus = {.i2c_transfer = capture_transfer};

void *test_build_device_linkedlist_smart(void **head, char *path,
					void *old_head, char *old_path)
{
	assert(!old_head && !old_path && !strcmp(path, "/mock-bus"));
	return *head = &capture_bus;
}

void test_free_device_linkedlist_backward(struct device *device)
{
	assert(!device || device == &capture_bus.device);
}

static struct mapping server_mappings[] = {
	{.name = "RAIL", .type = power, .initinfo = 240,
	 .path = "/mock-bus/pac1934{group=1;sensor=1;addr=0x10;rsense1=100;rsense2=100}"},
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
	assert(client.sent == 3 && client.output.len > client.sent);
	assert(core.pavg_server_data_size[0] == 0);

	send_error = EAGAIN;
	assert(server_send_response(&client) == SERVER_CLIENT_CONTINUE);
	send_error = EINTR;
	assert(server_send_response(&client) == SERVER_CLIENT_CONTINUE);
	assert(client.sent == 3 && client.output.len > client.sent);
	set_window(&core, 22, 1); /* A sample taken while the reply was pending. */
	send_error = ECONNRESET;
	assert(server_send_response(&client) == SERVER_CLIENT_ERROR);
	server_close_client(&client, &core);
	assert(core.pavg_server[0] == 0 && core.pavg_server_data_size[0] == 0);
	assert(!client.output.data);

	set_window(&core, 14, 3);
	assert(server_queue_data(&client, &core) == 0);
	client.send_deadline = 0;
	calls = send_calls;
	assert(server_send_response(&client) == SERVER_CLIENT_ERROR);
	assert(send_calls == calls);
	server_close_client(&client, &core);
	assert(core.pavg_server[0] == 0 && core.pavg_server_data_size[0] == 0);

	set_window(&core, 14, 3);
	assert(server_queue_data(&client, &core) == 0);
	client.send_deadline = sample_time_us() + SERVER_SEND_TIMEOUT_US;
	set_window(&core, 8, 1);
	send_error = 0;
	calls = send_calls;
	while (client.output.len)
		assert(server_send_response(&client) == SERVER_CLIENT_CONTINUE);
	assert(send_calls > calls + 1 && client.sent == 0);
	assert(core.pavg_server[0] == 8 && core.pavg_server_data_size[0] == 1);
	server_close_client(&client, &core);
	assert(core.pavg_server[0] == 0 && core.pavg_server_data_size[0] == 0);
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
	assert(core.pavg_server[0] == 0 && core.pavg_server_data_size[0] == 0);
}

static void test_graceful_shutdown(void)
{
	int sockets[2], status;
	pid_t child;
	char byte;

	assert(socketpair(AF_UNIX, SOCK_STREAM, 0, sockets) == 0);
	assert(send(sockets[0], "r", 1, 0) == 1);
	child = fork();
	assert(child >= 0);
	if (!child) {
		alarm(3);
		assert(close(sockets[0]) == 0);
		assert(recv(sockets[1], &byte, 1, 0) == 1 && byte == 'r');
		assert(recv(sockets[1], &byte, 1, 0) == 0);
		assert(send(sockets[1], "x", 1, 0) == 1 && close(sockets[1]) == 0);
		_exit(EXIT_SUCCESS);
	}
	assert(close(sockets[1]) == 0);
	server_shutdown_client(sockets[0], 3000);
	assert(recv(sockets[0], &byte, 1, MSG_DONTWAIT) == 0);
	assert(close(sockets[0]) == 0 && waitpid(child, &status, 0) == child);
	assert(WIFEXITED(status) && WEXITSTATUS(status) == 0);

	/* A peer that keeps its write side open cannot block server exit. */
	assert(socketpair(AF_UNIX, SOCK_STREAM, 0, sockets) == 0);
	server_shutdown_client(sockets[0], 10);
	assert(recv(sockets[1], &byte, 1, MSG_DONTWAIT) == 0);
	assert(close(sockets[0]) == 0 && close(sockets[1]) == 0);
}

static int test_listen_loopback(struct sockaddr_in *address)
{
	socklen_t length = sizeof(*address);
	int listener = socket(AF_INET, SOCK_STREAM, 0);
	int reuse = 0;
	socklen_t reuse_size = sizeof(reuse);

	assert(listener >= 0);
	address->sin_family = AF_INET;
	address->sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	address->sin_port = 0;
	assert(server_configure_listener(listener) == 0);
	assert(getsockopt(listener, SOL_SOCKET, SO_REUSEADDR, &reuse, &reuse_size) == 0);
	assert(reuse);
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

static double request_power(int socket)
{
	const char request[] = "data request";
	char reply[128];
	size_t len = 0;
	int fields = 0;
	double power;

	assert(send(socket, request, sizeof(request) - 1, 0) == sizeof(request) - 1);
	while (fields < 2 && len < sizeof(reply) - 1) {
		ssize_t n = recv(socket, reply + len, sizeof(reply) - 1 - len, 0);

		assert(n > 0);
		for (ssize_t i = 0; i < n; i++)
			fields += reply[len + i] == ';';
		len += (size_t)n;
	}
	assert(fields == 2 && memchr(reply, 'T', len));
	reply[len] = '\0';
	assert(sscanf(strchr(reply, ';') + 1, "RAIL:%lf;", &power) == 1);
	return power;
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
	assert(fgets(line, sizeof(line), file) && !strcmp(line, "time(ms),RAIL voltage(V),RAIL current(mA)\n"));
	*last_time = 0;
	while (fgets(line, sizeof(line), file)) {
		char *end;
		unsigned long time_ms = strtoul(line, &end, 10);

		/* A second header or a reset time base is not a sample row. */
		assert(end != line && *end == ',' && time_ms >= *last_time);
		*last_time = time_ms;
		count++;
	}
	assert(!ferror(file) && fclose(file) == 0);
	return count;
}

static void test_reverse_current(void)
{
	struct mapping mappings[] = {
		{"RAIL", power, "/mock-bus/pac1934{group=1;sensor=1;addr=0x10;rsense1=10;rsense2=0}", 1},
		{0},
	};
	struct board_info board = {.mappings = mappings};
	struct options_setting options = {.use_bipolar = 1, .pmt = 1};
	struct server_client client = {.socket = SERVER_INVALID_SOCKET};
	struct sample_core core;
	char row[80];
	FILE *file = tmpfile();

	assert(file);
	capture_reverse_current = 1;
	assert(sample_core_init(&core, &options, &board, false) == 0);
	assert(sample_core_read(&core) == 0);
	assert(server_queue_data(&client, &core) == 0);
	assert(strstr(client.output.data, "RAIL:-328.125000;"));
	sample_dump_row(&core, file);
	rewind(file);
	assert(fgets(row, sizeof(row), file));
	assert(strstr(row, ",0.262500,-1250.000000,-328.125000\n"));

	core.filter_disconnected_rails = 1;
	assert(sample_core_read(&core) == 0);
	assert(core.vnow[0] == 0 && core.cnow[0] == 0 && core.pnow[0] == 0);

	capture_reverse_current = 0;
	assert(fclose(file) == 0);
	server_close_client(&client, &core);
	sample_core_free(&core);
}

static void test_capture_lifecycle(int quit)
{
	struct sockaddr_in address = {0};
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
		status = server_capture(listener, ntohs(address.sin_port), &options, &server_board);
		server_close_socket(listener);
		_exit(status ? EXIT_FAILURE : EXIT_SUCCESS);
	}
	assert(close(listener) == 0);

	socket = test_connect(&address);
	assert(request_power(socket) == 0);
	assert(shutdown(socket, SHUT_WR) == 0);
	expect_socket_end(socket);
	rows_before = read_dump_rows(options.dumpname, &before_time);
	assert(rows_before > 0);

	socket = test_connect(&address);
	/* The previous client left samples in its window before disconnect. */
	assert(fabs(request_power(socket) - 475.0) < 1e-6);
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

static void test_network_capture_skips_hidden_group_pac(void)
{
	struct mapping mappings[] = {
		server_mappings[0],
		{"HIDDEN", power, "/mock-bus/pac1934{group=2;sensor=2;addr=0x11;rsense1=20}", 0},
		{0},
	};
	struct board_power_group groups[] = {{"total", "RAIL,HIDDEN"}, {0}};
	struct board_info board = {.mappings = mappings, .power_groups = groups};
	struct sockaddr_in address = {0};
	struct options_setting options = {0};
	int listener = test_listen_loopback(&address);
	int client, status;
	pid_t child = fork();

	assert(child >= 0);
	if (!child) {
		alarm(8);
		status = server_capture(listener, ntohs(address.sin_port), &options, &board);
		server_close_socket(listener);
		_exit(status ? EXIT_FAILURE : EXIT_SUCCESS);
	}
	assert(close(listener) == 0);
	client = test_connect(&address);
	assert(request_power(client) == 0);
	assert(send(client, "quit", 4, 0) == 4);
	expect_socket_end(client);
	assert(waitpid(child, &status, 0) == child);
	assert(WIFEXITED(status) && WEXITSTATUS(status) == EXIT_SUCCESS);
}

int main(void)
{
	test_request_stream();
	test_unsupported_request();
	test_pending_response();
	test_closed_peer();
	test_graceful_shutdown();
	test_reverse_current();
	test_capture_lifecycle(1);
	test_capture_lifecycle(0);
	test_network_capture_skips_hidden_group_pac();
	puts("Server protocol and capture lifecycle tests passed.");
	return 0;
}
