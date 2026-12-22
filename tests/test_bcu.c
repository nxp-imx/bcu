// SPDX-License-Identifier: BSD-3-Clause
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
/* Include the CLI to exercise internal helpers without exporting test APIs. */
#define main bcu_cli_main
#define build_device_linkedlist_forward test_build_device_linkedlist_forward
#define build_device_linkedlist_smart test_build_device_linkedlist_smart
#define free_device_linkedlist_backward test_free_device_linkedlist_backward
#define ft4232h_i2c_remove_all test_ft4232h_i2c_remove_all
#define ft_list_devices test_ft_list_devices
#define bcu_eeprom_checkboard test_bcu_eeprom_checkboard
#define clock_gettime test_clock_gettime
#define msleep test_msleep
#define us_sleep test_us_sleep
#include "../bcu.c"
#undef main
#undef build_device_linkedlist_forward
#undef build_device_linkedlist_smart
#undef free_device_linkedlist_backward
#undef ft4232h_i2c_remove_all
#undef ft_list_devices
#undef bcu_eeprom_checkboard
#undef clock_gettime
#undef msleep
#undef us_sleep

#include <assert.h>
#include <sys/wait.h>

/* The CLI inclusion renames the declarations used by its mocks. */
void *build_device_linkedlist_forward(void **head, char *path);
void *build_device_linkedlist_smart(void **head, char *path, void *old_head, char *old_path);

static struct eeprom_device mock_eeprom;
static int mock_build_fails;
static int mock_build_calls;
static int mock_probe_status;
static int mock_boot_reads, mock_boot_writes, mock_boot_status;
static int mock_id_count, mock_id_matches[2], mock_device_lists;
static int mock_list_mode = LIST_DEVICE_MODE_OUTPUT;
static int mock_close_channel_b;
static const char *const mock_ids[] = {"1-2.1", "1-2.2"};
static const struct ftdi_eeprom_user_area *mock_id_identity;

static uint64_t mock_clock, mock_sleep;
static int mock_path_changes, mock_io_us, mock_read_fail;
static int mock_refreshes, mock_reads, mock_temp_reads, mock_gpio_reads;
static int mock_temp_fail;
static int mock_monitor_stop_after;
static int mock_sr_level, mock_srd_level;
static int mock_gpio_writes, mock_gpio_read_status, mock_gpio_write_status;
static const uint16_t *mock_vsense;
static const char *mock_path;

struct mock_gpio_route {
	const char *path;
	struct gpio_device *gpio;
};

static const struct mock_gpio_route *mock_gpio_routes;

struct mock_sample_bus {
	struct i2c_device device;
	uint64_t last_refresh[2]; /* 0x10 and 0x11 on this bus */
	int route;
};

static int mock_sample_transfer(void *bus, int addr, const unsigned char *tx,
				int tx_len, unsigned char *rx, int rx_len)
{
	struct mock_sample_bus *mock = bus;
	int device = addr - 0x10;

	assert(device == 0 || (device == 1 && mock->route == 0));
	assert(mock_clock >= mock->last_refresh[device] + PAC1934_REFRESH_DELAY_US);
	mock_clock += mock_io_us;
	if (rx_len) {
		assert(tx_len == 1 && tx[0] == PAC1934_REG_VBUS1_AVG_ADDR && rx_len == 16);
		assert(mock->last_refresh[device] && mock_refreshes > mock_reads);
		if (mock_read_fail) {
			mock_read_fail--;
			return -1;
		}
		memset(rx, 0, rx_len);
		for (int i = 0; i < MAX_PAC193X_CHANNELS; i++) {
			uint16_t sense = mock_vsense ? mock_vsense[i] :
					 (mock->route + 1 + 2 * device) * 4096 * (i + 1);

			rx[2 * i] = 8 * (i + 1);
			rx[8 + 2 * i] = sense >> 8;
			rx[9 + 2 * i] = sense;
		}
		mock_reads++;
	} else if (tx_len == 1) {
		assert(tx[0] == 0);
		mock->last_refresh[device] = mock_clock;
		mock_refreshes++;
	} else {
		assert(tx_len == 2 &&
		       (tx[0] == PAC1934_REG_NEG_PWR_ADDR || tx[0] == PAC1934_REG_CHANNEL_DIS_AND_SMBUS_ADDR));
	}
	return 0;
}

static int mock_sample_gpio_read(void *gpio_device, unsigned char *value)
{
	(void)gpio_device;
	mock_gpio_reads++;
	if (mock_gpio_read_status)
		return mock_gpio_read_status;
	*value = strcmp(mock_path, "/mock-srd") == 0 ? mock_srd_level : mock_sr_level;
	return 0;
}

static int mock_sample_gpio_write(void *gpio_device, unsigned char value)
{
	(void)gpio_device;
	if (mock_gpio_write_status)
		return mock_gpio_write_status;
	mock_gpio_writes++;
	if (strcmp(mock_path, "/mock-srd") == 0) {
		mock_srd_level = value != 0;
	} else {
		mock_sr_level = value != 0;
	}
	return 0;
}

static float mock_sample_temp_read(void *temp)
{
	(void)temp;
	assert(strcmp(mock_path, "/mock-temp") == 0);
	mock_temp_reads++;
	return mock_temp_fail ? NAN : mock_temp_reads == 1 ? 24.5f : 25.5f;
}

static struct mock_sample_bus mock_buses[] = {
	{.device.i2c_transfer = mock_sample_transfer, .route = 0},
	{.device.i2c_transfer = mock_sample_transfer, .route = 1},
};
static struct gpio_device mock_sr = {
	.gpio_get_output = mock_sample_gpio_read,
	.gpio_write = mock_sample_gpio_write,
	.active_level = 1,
};
static struct temp_device mock_temp = {.temp_read = mock_sample_temp_read, .poll_interval_us = 100000};

int test_clock_gettime(clockid_t id, struct timespec *time)
{
	assert(id == CLOCK_MONOTONIC);
	time->tv_sec = mock_clock / 1000000;
	time->tv_nsec = (mock_clock % 1000000) * 1000;
	return 0;
}

void test_us_sleep(int duration)
{
	mock_clock += duration;
	mock_sleep += duration;
}

void test_msleep(int duration)
{
	test_us_sleep(duration * 1000);
	if (mock_monitor_stop_after && --mock_monitor_stop_after == 0)
		raise(SIGINT);
}

void *test_build_device_linkedlist_smart(void **head, char *path, void *old_head, char *old_path)
{
	assert(old_head ? old_path && strcmp(old_path, mock_path) == 0 : !old_path);
	assert(!old_path || strcmp(old_path, path) != 0);
	mock_path_changes++;
	mock_path = path;
	if (strcmp(path, "/mock-bus0") == 0) {
		*head = &mock_buses[0];
	} else if (strcmp(path, "/mock-bus1") == 0) {
		*head = &mock_buses[1];
	} else if (strcmp(path, "/mock-sr") == 0 || strcmp(path, "/mock-srd") == 0) {
		*head = &mock_sr;
	} else {
		assert(strcmp(path, "/mock-temp") == 0);
		*head = &mock_temp;
	}
	return *head;
}

void *test_build_device_linkedlist_forward(void **head, char *path)
{
	mock_build_calls++;
	if (!mock_build_fails) {
		for (const struct mock_gpio_route *r = mock_gpio_routes; r && r->path; r++) {
			if (!strcmp(path, r->path))
				return *head = r->gpio;
		}
	}
	*head = mock_build_fails ? NULL : &mock_eeprom;
	return *head;
}

void test_free_device_linkedlist_backward(struct device *device)
{
	for (const struct mock_gpio_route *r = mock_gpio_routes; r && r->path; r++) {
		if (device == &r->gpio->device)
			return;
	}
	assert(device == NULL || device == (struct device *)&mock_eeprom ||
	       device == &mock_buses[0].device.device || device == &mock_buses[1].device.device ||
	       device == &mock_sr.device || device == &mock_temp.device);
	mock_path = NULL;
}

void test_ft4232h_i2c_remove_all(int close_channel_b)
{
	mock_close_channel_b = close_channel_b;
}

int test_ft_list_devices(char ids[][MAX_LOCATION_ID_LENGTH], int *count, int mode)
{
	assert(mode == mock_list_mode);
	mock_device_lists++;
	if (mock_id_count < 0) {
		*count = 0;
		return -1;
	}
	*count = mock_id_count;
	for (int i = 0; i < *count; i++)
		strcpy(ids[i], mock_ids[i]);
	return 0;
}

int test_bcu_eeprom_checkboard(struct eeprom_device *device,
			     struct ftdi_eeprom_user_area *data)
{
	assert(device == &mock_eeprom);
	assert(data != NULL);
	if (mock_id_count) {
		for (int i = 0; i < mock_id_count; i++) {
			if (strcmp(GV_LOCATION_ID, mock_ids[i]) != 0)
				continue;
			if (mock_id_matches[i] < 0)
				return mock_id_matches[i];
			return mock_id_matches[i] && data == mock_id_identity ?
			       0 : BCU_EEPROM_MODEL_MISMATCH;
		}
		assert(0);
	}
	return mock_probe_status;
}

static void test_board_lookup(void)
{
	char unknown[] = "zzzz";
	char partial[] = "imx943evk19";
	char long_name[256];

	assert(get_board("imx943obx") != NULL);
	assert(get_board("") == NULL);
	assert(get_board(unknown) == NULL);
	assert(get_board(partial) == NULL);
	memset(long_name, 'z', sizeof(long_name) - 1);
	long_name[sizeof(long_name) - 1] = '\0';
	assert(get_board(long_name) == NULL);
}

static void test_mapping_path_replacement(void)
{
	struct mapping mappings[] = { {.name = "rail"}, {0} };
	struct board_info board = {.mappings = mappings};
	char long_path[MAX_PATH_LENGTH + 1];
	char *saved;

	assert(set_path("/old", "rail", &board) == 0);
	assert(set_path(mappings[0].path, "rail", &board) == 0);
	assert(!strcmp(mappings[0].path, "/old"));
	assert(set_path("/new", "rail", &board) == 0);
	saved = mappings[0].path;
	memset(long_path, 'x', sizeof(long_path) - 1);
	long_path[sizeof(long_path) - 1] = '\0';
	assert(set_path(long_path, "rail", &board) < 0);
	assert(set_path("/other", "missing", &board) < 0);
	assert(mappings[0].path == saved && !strcmp(saved, "/new"));
	free(saved);
}

static int parse_test_option(const char *prefix, size_t length, int board_id)
{
	struct options_setting setting = {0};
	char argument[MAX_PATH_LENGTH + 32];
	char *argv[] = {"bcu", "init", argument, NULL};
	size_t prefix_length = strlen(prefix);

	assert(prefix_length + length < sizeof(argument));
	memcpy(argument, prefix, prefix_length);
	memset(argument + prefix_length, 'x', length);
	argument[prefix_length + length] = '\0';
	if (length == 2 && (!strcmp(prefix, "-brev=") || !strcmp(prefix, "-srev=")))
		memcpy(argument + prefix_length, "A1", 2);
	set_options_default(&setting);
	strcpy(setting.board, "imx943obx");
	GV_LOCATION_ID[0] = '\0';
	if (board_id)
	{
		return parse_board_id_options(3, argv, &setting);
	}
	return parse_options(argv[1], 3, argv, &setting);
}

static void test_options_defaults(void)
{
	struct options_setting setting = {
		.active_low = 1,
		.eeprom_usr_sn = 123,
		.eeprom_ftdi_sn = "123456",
		.eeprom_board_rev = "A1",
		.eeprom_soc_rev = "B2",
		.no_release_pins = 1,
	};

	set_options_default(&setting);
	assert(!setting.active_low && !setting.no_release_pins);
	assert(setting.eeprom_usr_sn == -1 && !setting.eeprom_ftdi_sn);
	assert(!setting.eeprom_board_rev[0] && !setting.eeprom_soc_rev[0]);
	assert(setting.boot_mode_hex == -1 && setting.eeprom_cfg_addr == -1);
	assert(setting.use_bipolar && setting.use_no_skip && !setting.dumpname);
	for (int i = 0; i < MAX_BOOT_CONFIG_BYTE; i++)
		assert(setting.boot_config_hex[i] == -1);
}

static void test_option_string_bounds(void)
{
	assert(parse_test_option("-board=", 99, 1) >= 0);
	assert(parse_test_option("-board=", 100, 1) == -1);
	assert(parse_test_option("-id=", MAX_LOCATION_ID_LENGTH - 1, 1) >= 0);
	assert(parse_test_option("-id=", MAX_LOCATION_ID_LENGTH, 1) == -1);
	assert(parse_test_option("-id=", MAX_LOCATION_ID_LENGTH - 1, 0) == 0);
	assert(parse_test_option("-id=", MAX_LOCATION_ID_LENGTH, 0) == -1);
	assert(parse_test_option("-path=", MAX_PATH_LENGTH - 1, 0) == 0);
	assert(parse_test_option("-path=", MAX_PATH_LENGTH, 0) == -1);
	assert(parse_test_option("-brev=", 2, 0) == 0);
	assert(parse_test_option("-brev=", 3, 0) == -1);
	assert(parse_test_option("-srev=", 2, 0) == 0);
	assert(parse_test_option("-srev=", 3, 0) == -1);
	GV_LOCATION_ID[0] = '\0';
}

static void test_optional_board_eeprom(void)
{
	struct mapping mappings[] = {
		{"eeprom", bcu_eeprom, "/mock", 0},
		{NULL, 0, NULL, 0},
	};
	struct ftdi_eeprom_user_area data = {0};
	struct board_info board = {.mappings = mappings, .eeprom_data = &data};
	int statuses[] = {0, -1, AT24_EEPROM_ADDRESS_NACK,
			  BCU_EEPROM_REV_MISMATCH, BCU_EEPROM_MODEL_MISMATCH,
			  BCU_EEPROM_INVALID, FTDI_EEPROM_NOT_PROGRAMMED};

	mock_build_calls = 0;
	assert(check_board_eeprom(get_board("imx93qsb"), 1) == 0);
	assert(check_board_eeprom(get_board("imx8ulpwatchuwb"), 1) == 0);
	assert(check_board_eeprom(get_board("imx93qsb"), 0) == -1);
	assert(mock_build_calls == 0);
	for (size_t i = 0; i < sizeof(statuses) / sizeof(statuses[0]); i++)
	{
		mock_probe_status = statuses[i];
		assert(check_board_eeprom(&board, 1) == statuses[i]);
		assert(check_board_eeprom(&board, 0) == (!statuses[i] ? 0 : statuses[i] == -1 ? -2 : -1));
	}
	mock_build_fails = 1;
	assert(check_board_eeprom(&board, 1) == -2);
	assert(check_board_eeprom(&board, 0) == -2);
	mock_build_fails = 0;
}

static void test_board_identity_validation(void)
{
	struct options_setting setting = {0};

	strcpy(setting.board, "imx91qsb");
	mock_probe_status = BCU_EEPROM_MODEL_MISMATCH;
	assert(validate_board_identity(&setting, NO_USE_AUTO_FIND) < 0);
	mock_probe_status = BCU_EEPROM_REV_MISMATCH;
	assert(validate_board_identity(&setting, NO_USE_AUTO_FIND) < 0);
	mock_probe_status = -1;
	assert(validate_board_identity(&setting, NO_USE_AUTO_FIND) < 0);
	mock_probe_status = BCU_EEPROM_INVALID;
	assert(validate_board_identity(&setting, NO_USE_AUTO_FIND) == 0);
	assert(validate_board_identity(&setting, NO_BOARD) < 0);
	mock_probe_status = FTDI_EEPROM_NOT_PROGRAMMED;
	assert(validate_board_identity(&setting, NO_USE_AUTO_FIND) == 0);
	assert(validate_board_identity(&setting, NO_BOARD) < 0);
	mock_probe_status = 0;
	assert(validate_board_identity(&setting, NO_BOARD) == 0);
}

static void test_auto_board_selection(void)
{
	struct options_setting setting = {0};

	strcpy(setting.board, "imx91qsb");
	assert(select_auto_board(&setting, NO_ID) < 0);
	mock_id_identity = get_board(setting.board)->eeprom_data;
	mock_id_count = 2;
	assert(select_auto_board(&setting, NO_ID) < 0);
	assert(GV_LOCATION_ID[0] == '\0');
	mock_id_matches[0] = 1;
	assert(select_auto_board(&setting, NO_ID) == 0);
	assert(strcmp(GV_LOCATION_ID, mock_ids[0]) == 0);
	mock_id_matches[1] = 1;
	assert(select_auto_board(&setting, NO_ID) < 0);
	assert(GV_LOCATION_ID[0] == '\0');
	mock_id_matches[1] = -1; /* A transport failure cannot rule out a match. */
	assert(select_auto_board(&setting, NO_ID) < 0);
	assert(GV_LOCATION_ID[0] == '\0');
	assert(strcmp(setting.board, "imx91qsb") == 0);
	strcpy(setting.board, "imx8mpevk");
	assert(select_auto_board(&setting, NO_ID) < 0);
	assert(GV_LOCATION_ID[0] == '\0');
	assert(select_auto_board(&setting, NO_BOARD_AND_ID) < 0);
	mock_id_count = 1;
	assert(select_auto_board(&setting, NO_ID) == 0);
	assert(strcmp(GV_LOCATION_ID, mock_ids[0]) == 0);
	setting.board[0] = '\0';
	mock_id_matches[0] = 0;
	assert(select_auto_board(&setting, NO_BOARD) < 0);
	assert(setting.board[0] == '\0');
	mock_id_matches[0] = 1;
	assert(select_auto_board(&setting, NO_BOARD_AND_ID) == 0);
	assert(strcmp(setting.board, "imx91qsb") == 0);

	mock_id_count = 0;
	GV_LOCATION_ID[0] = '\0';
}

static void test_auto_board_at24_probe(void)
{
	struct options_setting setting = {0};
	struct board_info *board = get_board("imx8dxlevk");

	assert(board && get_mapping_type("at24cxx", board) == bcu_eeprom);
	strcpy(setting.board, board->name);
	mock_id_identity = board->eeprom_data;
	mock_id_count = 2;
	mock_id_matches[0] = AT24_EEPROM_ADDRESS_NACK;
	mock_id_matches[1] = 1;
	assert(select_auto_board(&setting, NO_ID) == 0);
	assert(!strcmp(GV_LOCATION_ID, mock_ids[1]));

	/* Neither a transport error nor a NACK after the address rules it out. */
	mock_id_matches[0] = -1;
	assert(select_auto_board(&setting, NO_ID) < 0 && !GV_LOCATION_ID[0]);
	mock_id_matches[0] = I2C_NACK;
	assert(select_auto_board(&setting, NO_ID) < 0 && !GV_LOCATION_ID[0]);
	mock_id_count = 0;
}

static void test_lsftdi_auto(void)
{
	struct options_setting setting = {.auto_find_board = 1};
	char *argv[] = {"bcu", "lsftdi", "-auto", NULL};
	const struct {
		int count, first, second, result;
		const char *output;
	} cases[] = {
		{2, BCU_EEPROM_INVALID, 1, EXIT_SUCCESS,
		 "Unidentified FTDI device on location_id=1-2.1 (no matching EEPROM identity)\n"
		 "Auto recognized the board imx943evk19b1 on location_id=1-2.2\n"
		 "done\n"},
		{2, AT24_EEPROM_ADDRESS_NACK, BCU_EEPROM_MODEL_MISMATCH, EXIT_SUCCESS,
		 "Unidentified FTDI device on location_id=1-2.1 (no matching EEPROM identity)\n"
		 "Unidentified FTDI device on location_id=1-2.2 (no matching EEPROM identity)\n"
		 "done\n"},
		{2, -1, 1, EXIT_SUCCESS,
		 "Unidentified FTDI device on location_id=1-2.1 (EEPROM probe failed)\n"
		 "Auto recognized the board imx943evk19b1 on location_id=1-2.2\n"
		 "done\n"},
		{0, 0, 0, EXIT_SUCCESS, "No FTDI devices found.\ndone\n"},
		{-1, 0, 0, EXIT_FAILURE, ""},
	};
	int saved_stdout = dup(STDOUT_FILENO);

	assert(saved_stdout >= 0 && fflush(stdout) == 0);
	mock_id_identity = get_board("imx943evk19b1")->eeprom_data;
	for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
		FILE *output = tmpfile();
		char text[512];
		size_t len;

		assert(output && dup2(fileno(output), STDOUT_FILENO) == STDOUT_FILENO);
		mock_id_count = cases[i].count;
		mock_id_matches[0] = cases[i].first;
		mock_id_matches[1] = cases[i].second;
		assert(run_command(find_command("lsftdi"), &setting, 3, argv) == cases[i].result);
		assert(!setting.board[0] && fflush(stdout) == 0);
		assert(dup2(saved_stdout, STDOUT_FILENO) == STDOUT_FILENO);
		rewind(output);
		len = fread(text, 1, sizeof(text) - 1, output);
		text[len] = '\0';
		assert(feof(output) && !strcmp(text, cases[i].output));
		assert(fclose(output) == 0);
	}
	assert(close(saved_stdout) == 0);
	mock_id_count = 0;
	GV_LOCATION_ID[0] = '\0';
}

static void test_parameter_strings(void)
{
	const char *invalid[] = {
		"x{addr}", "x{addr;foo=7}", "x{addr=7", "x{addr=;}",
		"x{ addr = ;}", "x{ other_addr =7;}", "x{addr2=7;}", "", NULL,
	};
	char result[8];
	char path[80] = "/pac1934{group2=5;group=1;rsense1=10;rsense2=20;}";
	char original[sizeof(path)];
	char large[sizeof(path)];

	for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); i++)
	{
		strcpy(result, "stale");
		assert(extract_parameter_string(invalid[i], "addr", result,
						sizeof(result)) == -1);
		assert(result[0] == '\0');
	}
	assert(extract_parameter_value(path, "group") == 1);
	assert(extract_parameter_value(path, "group2") == 5);
	assert(extract_parameter_value("x{addr=0x20;}", "addr") == 32);
	assert(extract_parameter_value("x{ channel =1; pin_bitmask = 0x10 }", "channel") == 1);
	assert(extract_parameter_value("x{ channel =1; pin_bitmask = 0x10 }", "pin_bitmask") == 16);
	assert(extract_parameter_value("pca6416a{port=;}", "port") == -1);
	assert(extract_parameter_string("x{addr=12345678;}", "addr", result,
					sizeof(result)) == -1);
	assert(extract_parameter_string("x{addr=7;}", "addr", result, 0) == -1);
	assert(update_parameter_string(path, sizeof(path), "group", "100") == 0);
	assert(strstr(path, "group2=5;group=100;") != NULL);
	assert(update_parameter_string(path, sizeof(path), "group", "2") == 0);
	assert(strstr(path, "group2=5;group=2;") != NULL);
	strcpy(original, path);
	memset(large, '1', sizeof(large) - 1);
	large[sizeof(large) - 1] = '\0';
	assert(update_parameter_string(path, sizeof(path), "group", large) == -1);
	assert(strcmp(path, original) == 0);
	assert(update_parameter_string(path, sizeof(path), "absent", "2") == -1);
	strcpy(path, "x{ other_addr =7; addr = 0x10 }");
	assert(update_parameter_string(path, sizeof(path), "addr", "2") == 0);
	assert(!strcmp(path, "x{ other_addr =7; addr = 2}"));
	strcpy(path, "x{addr}");
	assert(update_parameter_string(path, sizeof(path), "addr", "2") == -1);
	strcpy(path, "x{addr=7");
	assert(update_parameter_string(path, sizeof(path), "addr", "2") == -1);
}

static void test_chip_specification_lookup(void)
{
	char spec[MAX_PATH_LENGTH];
	char small[16];
	char long_path[MAX_PATH_LENGTH + 8];
	char path[] =
		"/ft4232h_i2c{channel=1}/pca9548{channel=0;addr=0x70}"
		"/pac1934{group=1;sensor=1;addr=0x10;rsense1=10;rsense2=20;}";

	assert(get_chip_specification_by_chipname(path, spec, sizeof(spec),
						  "pac1934") == 0);
	assert(strncmp(spec, "pac1934{", 8) == 0);
	assert(get_chip_specification_by_chipname(
		       "/ft4232h_i2c{channel=1}/pca9548{channel=0;addr=0x70}",
		       spec, sizeof(spec), "pac1934") == -1);
	assert(spec[0] == '\0');
	assert(get_chip_specification_by_chipname("", spec, sizeof(spec),
						  "pac1934") == -1);
	assert(get_chip_specification_by_chipname("/", spec, sizeof(spec),
						  "pac1934") == -1);
	assert(get_chip_specification_by_chipname(
		       "/ft4232h_i2c{channel=1}", small, sizeof(small),
		       "ft4232h_i2c") == -1);
	memset(long_path, '/', sizeof(long_path) - 1);
	long_path[sizeof(long_path) - 1] = '\0';
	assert(get_chip_specification_by_chipname(long_path, spec, sizeof(spec),
						  "pac1934") == -1);
}

static int released_paths;

static int count_path_release(void *device)
{
	assert(device);
	released_paths++;
	return 0;
}

static void test_device_path_reuse(void)
{
	char root[] = "/ft4232h_i2c{channel=0}";
	char branch[] = "/ft4232h_i2c{channel=0}//pct2075{addr=0x48}";
	char bad_branch[] = "/ft4232h_i2c{channel=0}/ft4232h_gpio{channel=0;pin_bitmask=1}";
	char long_path[MAX_PATH_LENGTH + 1];
	char many_segments[MAX_PATH_LENGTH - 1];
	void *head = NULL;
	struct device *first, *last;

	first = head = calloc(1, sizeof(struct i2c_device));
	assert(first);
	last = build_device_linkedlist_smart(&head, branch, head, root);
	assert(last && head == first && first->child == last && last->parent == first);
	assert(build_device_linkedlist_smart(&head, root, head, branch) == first);
	assert(head == first && !first->child);

	first->free = count_path_release;
	assert(!build_device_linkedlist_smart(&head, bad_branch, head, NULL));
	assert(!head && released_paths == 1);
	first = head = calloc(1, sizeof(struct i2c_device));
	assert(first);
	first->free = count_path_release;
	memset(long_path, 'x', sizeof(long_path) - 1);
	long_path[sizeof(long_path) - 1] = '\0';
	assert(!build_device_linkedlist_smart(&head, long_path, head, root));
	assert(!head && released_paths == 2);

	first = head = calloc(1, sizeof(struct i2c_device));
	assert(first);
	first->free = count_path_release;
	for (size_t i = 0; i + 1 < sizeof(many_segments); i += 2) {
		many_segments[i] = 'x';
		many_segments[i + 1] = '/';
	}
	many_segments[sizeof(many_segments) - 1] = '\0';
	assert(!build_device_linkedlist_smart(&head, root, head, many_segments));
	assert(!head && released_paths == 3);
}

static void test_device_path_types(void)
{
	struct options_setting setting;
	char *named[] = {"bcu", "set_gpio", "93lcx6", "1", NULL};
	char wrong_endpoint[] = "/ft4232h_i2c{channel=0}/pct2075{addr=0x48}";
	char wrong_parent[] = "/ft4232h_gpio{channel=0;pin_bitmask=1}/pca6408a{addr=0x20}";
	char *custom[] = {"bcu", "get_level", "-path=/pct2075{addr=0x48}", NULL};
	void *head = NULL;

	set_options_default(&setting);
	strcpy(setting.board, "bench_imx6ull");
	mock_build_calls = 0;
	assert(parse_options(named[1], 4, named, &setting) < 0);
	strcpy(setting.gpio_name, "93lcx6");
	setting.output_state = 1;
	assert(set_gpio(&setting) < 0 && get_gpio_level(&setting) < 0);
	strcpy(setting.path, wrong_endpoint);
	assert(set_gpio(&setting) < 0 && get_gpio_level(&setting) < 0);
	assert(!open_sensor(&setting, "ptc", DEVICE_PTC));
	strcpy(setting.path, wrong_parent);
	assert(get_gpio_level(&setting) < 0 && !mock_build_calls);
	assert(parse_options(custom[1], 3, custom, &setting) < 0);
	assert(!build_device_linkedlist_forward(&head, wrong_parent) && !head);
	assert(!build_device_linkedlist_smart(&head, wrong_parent, NULL, NULL) && !head);

	for (int index = 0; index < num_of_boards; index++) {
		for (const struct mapping *entry = board_list[index].mappings; entry->name; entry++) {
			const enum device_kind kinds[] = {
				[power] = DEVICE_POWER, [gpio] = DEVICE_GPIO, [temperature] = DEVICE_TEMP,
				[ptc] = DEVICE_PTC, [bcu_eeprom] = DEVICE_EEPROM,
				[ftdi_eeprom] = DEVICE_EEPROM, [boot_eeprom] = DEVICE_EEPROM,
			};

			assert(validate_device_path(entry->path, kinds[entry->type]) == 0);
		}
	}
}

static void test_custom_boot_config(void)
{
	struct options_setting setting = {0};
	char value[] = " 0x10 , 32 , 0377 ";
	char *argv_missing[] = {"bcu", "set_boot_mode", "custom", NULL};
	char *argv_value[] = {"bcu", "set_boot_mode", "custom", value, NULL};
	char *const invalid[] = {
		"", " ", "0x", "0x100", "-1", "+1", "12junk", "999999999999999999999999999",
		",1", "1,", "1, ,2", "1,,3", "1 2", "1,2junk",
	};
	char many[2 * MAX_BOOT_CONFIG_BYTE + 2];

	set_options_default(&setting);
	strcpy(setting.board, "s32n79rdb");
	assert(parse_options("set_boot_mode", 3, argv_missing, &setting) == -1);
	assert(parse_board_id_options(3, argv_missing, &setting) == -1);

	set_options_default(&setting);
	strcpy(setting.board, "s32n79rdb");
	assert(parse_options("set_boot_mode", 4, argv_value, &setting) == 0);
	assert(setting.boot_config_hex_size == 3);
	assert(setting.boot_config_hex[0] == 0x10);
	assert(setting.boot_config_hex[1] == 0x20);
	assert(setting.boot_config_hex[2] == 0xff);
	assert(strcmp(value, " 0x10 , 32 , 0377 ") == 0);
	for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); i++) {
		argv_value[3] = invalid[i];
		assert(parse_board_id_options(4, argv_value, &setting) == -1);
		assert(parse_options("set_boot_mode", 4, argv_value, &setting) == -1);
		assert(setting.boot_config_hex_size == 3 && setting.boot_config_hex[0] == 0x10);
	}
	for (int i = 0; i < MAX_BOOT_CONFIG_BYTE; i++) {
		many[2 * i] = '1';
		many[2 * i + 1] = ',';
	}
	many[2 * MAX_BOOT_CONFIG_BYTE - 1] = '\0';
	argv_value[3] = many;
	assert(parse_options("set_boot_mode", 4, argv_value, &setting) == 0);
	assert(setting.boot_config_hex_size == MAX_BOOT_CONFIG_BYTE);
	many[2 * MAX_BOOT_CONFIG_BYTE - 1] = ',';
	many[2 * MAX_BOOT_CONFIG_BYTE] = '1';
	many[2 * MAX_BOOT_CONFIG_BYTE + 1] = '\0';
	assert(parse_options("set_boot_mode", 4, argv_value, &setting) == -1);
}

static void test_boot_config_lookup(void)
{
	struct boot_mode modes[] = {{"a", 1}, {"b", 1}, {"c", 2}, {0}};
	struct boot_config configs[] = {{"a", {0}, 0}, {"b", {1}, 0}, {0}};
	struct board_info board = {
		.boot_modes = modes,
		.boot_configs = configs,
		.boot_cfg_byte_num = 1,
	};
	int bytes[] = {1};

	assert(get_boot_config_name_from_hex(&board, bytes, 1) == configs[1].name);
	assert(!get_boot_config_name_from_hex(&board, bytes, 2));
	configs[1].name = "other";
	assert(!get_boot_config_name_from_hex(&board, bytes, 1));
	board.boot_configs = NULL;
	assert(!get_boot_config_name_from_hex(&board, bytes, 1));
}

static void test_boot_numeric_options(void)
{
	struct options_setting setting = {0};
	char *argv[] = {"bcu", "set_boot_mode", NULL, NULL};
	char *const invalid[] = {
		"-boothex=", "-boothex=0x", "-boothex=0x100", "-boothex=frog", "-boothex=-1",
		"-bootbin=", "-bootbin=0b", "-bootbin=102", "-bootbin=100000000", "-bootbin=0b001!",
		"-cfg_addr=", "-cfg_addr=0x", "-cfg_addr=0x100", "-cfg_addr=12junk", "-cfg_addr=-1",
	};

	set_options_default(&setting);
	strcpy(setting.board, "s32n79rdb");
	for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); i++) {
		argv[2] = invalid[i];
		assert(parse_board_id_options(3, argv, &setting) == -1);
		assert(parse_options(argv[1], 3, argv, &setting) == -1);
		assert(setting.boot_mode_hex == -1 && setting.eeprom_cfg_addr == -1);
	}
	argv[2] = "-boothex=0xFF";
	assert(parse_options(argv[1], 3, argv, &setting) == 0 && setting.boot_mode_hex == 0xff);
	argv[2] = "-bootbin=0b10";
	assert(parse_options(argv[1], 3, argv, &setting) == 0 && setting.boot_mode_hex == 2);
	argv[2] = "-bootbin=000";
	assert(parse_options(argv[1], 3, argv, &setting) == 0 && setting.boot_mode_hex == 0);
	argv[2] = "-cfg_addr=0x12";
	assert(parse_options(argv[1], 3, argv, &setting) == 0 && setting.eeprom_cfg_addr == 18);
	argv[2] = "-cfg_addr=12";
	assert(parse_options(argv[1], 3, argv, &setting) == 0 && setting.eeprom_cfg_addr == 12);
}

static void test_timing_options(void)
{
	struct options_setting setting = {0};
	char *argv[] = {"bcu", "monitor", NULL, NULL};
	char *const invalid[] = {
		"-hold=", "-hold=-1", "-hold=2147483648", "-hold=10ms", "-delay=500.5", "-delay=-1",
		"-hold=+", "-hold=++1", "-delay=+ 1", "-delay=+2147483648",
		"-hz=", "-hz=0", "-hz=-1", "-hz=nan", "-hz=inf", "-hz=1e-100", "-hz=10 Hz",
	};

	set_options_default(&setting);
	strcpy(setting.board, "s32n79rdb");
	for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); i++) {
		argv[2] = invalid[i];
		assert(parse_options(argv[1], 3, argv, &setting) < 0);
		assert(setting.hold == 0 && setting.delay == 0 && setting.refreshms == 0);
	}
	argv[2] = "-hold=2500000";
	assert(parse_options(argv[1], 3, argv, &setting) == 0 && setting.hold == 2500000);
	argv[2] = "-delay=500";
	assert(parse_options(argv[1], 3, argv, &setting) == 0 && setting.delay == 500);
	argv[2] = "-hold=+50";
	assert(parse_options(argv[1], 3, argv, &setting) == 0 && setting.hold == 50);
	argv[2] = "-delay=+0";
	assert(parse_options(argv[1], 3, argv, &setting) == 0 && setting.delay == 0);
	argv[2] = "-hz=12.5";
	assert(parse_options(argv[1], 3, argv, &setting) == 0 && setting.refreshms == 80);
}

static void test_ptc_temperature_option(void)
{
	struct options_setting setting = {0};
	char *argv[] = {"bcu", "ptc_set_curr_temp", NULL, NULL};
	char *const invalid[] = {
		"-ptc_temp", "-ptc_target=25", "-ptc_temp=", "-ptc_temp=nan",
		"-ptc_temp=99999999999999999999999", "-ptc_temp=25C",
	};

	set_options_default(&setting);
	strcpy(setting.board, "imx943obx");
	for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); i++) {
		argv[2] = invalid[i];
		assert(parse_options(argv[1], 3, argv, &setting) < 0);
		assert(setting.ptc_temp == -100);
	}
	argv[2] = "-ptc_temp=25";
	assert(parse_options(argv[1], 3, argv, &setting) == 0 && setting.ptc_temp == 25);
	argv[2] = "-ptc_temp=25.5";
	assert(parse_options(argv[1], 3, argv, &setting) == 0 && setting.ptc_temp == 25);
}

static void test_boot_request_limits(void)
{
	struct options_setting setting = {0};
	int calls = mock_build_calls;

	set_options_default(&setting);
	strcpy(setting.board, "s32n79rdb");
	assert(validate_boot_request("reset", &setting) == 0);
	assert(validate_boot_request("set_boot_mode", &setting) < 0);
	setting.boot_mode_hex = 0;
	setting.eeprom_cfg_addr = 108; /* The 20-byte preset ends at byte 127. */
	assert(validate_boot_request("reset", &setting) == 0);
	assert(validate_boot_request("get_boot_mode", &setting) < 0);
	setting.eeprom_cfg_addr++;
	assert(validate_boot_request("reset", &setting) < 0);
	assert(set_boot_mode(&setting) < 0 && mock_build_calls == calls);
	setting.boot_mode_hex = 3; /* custom */
	setting.eeprom_cfg_addr = 127;
	assert(validate_boot_request("init", &setting) < 0);
	setting.boot_config_hex_size = 1;
	setting.boot_config_hex[0] = 0xff;
	assert(validate_boot_request("init", &setting) == 0);
	setting.boot_config_hex_size++;
	setting.boot_config_hex[1] = 0;
	assert(validate_boot_request("init", &setting) < 0);

	set_options_default(&setting);
	strcpy(setting.board, "imx91qsb");
	setting.boot_mode_hex = 0x0f;
	assert(validate_boot_request("set_boot_mode", &setting) == 0);
	setting.boot_mode_hex = 0x10;
	assert(validate_boot_request("set_boot_mode", &setting) < 0);
	assert(set_boot_mode(&setting) < 0 && mock_build_calls == calls);
	setting.boot_mode_hex = 0;
	setting.eeprom_cfg_addr = 0;
	assert(validate_boot_request("set_boot_mode", &setting) < 0);
	assert(mock_build_calls == calls);
}

static void test_monitor_boot_input(void)
{
	FILE *input = tmpfile();

	assert(input);
	fputs("\n\r\n12\n14\n15\n-1\n1junk\n1 2\n \n2147483648\n", input);
	for (int i = 0; i < 80; i++)
		fputc('1', input);
	fputs("\n2\n", input);
	fputc('\0', input);
	fputs("\n3", input); /* Do not act on an unterminated line at EOF. */
	rewind(input);
	assert(monitor_boot_input(input, 15) == MONITOR_BOOT_SWITCH);
	assert(monitor_boot_input(input, 15) == MONITOR_BOOT_SWITCH);
	assert(monitor_boot_input(input, 15) == 12);
	assert(monitor_boot_input(input, 15) == 14);
	for (int i = 0; i < 7; i++)
		assert(monitor_boot_input(input, 15) == MONITOR_BOOT_CANCEL);
	assert(monitor_boot_input(input, 15) == 2);
	assert(monitor_boot_input(input, 15) == MONITOR_BOOT_CANCEL);
	assert(monitor_boot_input(input, 15) == MONITOR_BOOT_CANCEL);
	assert(!feof(input) && !ferror(input));
	/* Add more input without seeking or resetting the stream state. */
	assert(pwrite(fileno(input), "4\n", 2, ftello(input)) == 2);
	assert(monitor_boot_input(input, 15) == 4);
	assert(fclose(input) == 0);
}

static void test_monitor_reset_options(void)
{
	struct options_setting setting = {0}, reset_setting;
	struct board_info *board = get_board("s32n79rdb");

	assert(board);
	strcpy(setting.board, board->name);
	setting.boot_mode_hex = 3;
	setting.boot_config_hex_size = 1;
	setting.boot_config_hex[0] = 0xff;
	setting.eeprom_cfg_addr = 127;
	assert(monitor_reset_options(&reset_setting, board, &setting, MONITOR_BOOT_SWITCH, 4) == 0);
	assert(reset_setting.boot_mode_hex == -1 && reset_setting.boot_config_hex[0] == -1);
	assert(monitor_reset_options(&reset_setting, board, &setting, 1, 4) == 0);
	assert(reset_setting.boot_mode_hex == 1 && reset_setting.eeprom_cfg_addr == -1);
	assert(reset_setting.boot_config_hex_size == 0);
	assert(setting.boot_mode_hex == 3 && setting.eeprom_cfg_addr == 127);
	assert(monitor_reset_options(&reset_setting, board, &setting, 3, 4) < 0);
	assert(monitor_reset_options(&reset_setting, board, &setting, 4, 4) < 0);
	assert(monitor_reset_options(&reset_setting, board, &setting, MONITOR_BOOT_CANCEL, 4) < 0);
}

static int mock_boot_read(void *device, unsigned char *data, unsigned int address,
			  int size, unsigned char *serial)
{
	assert(device == &mock_eeprom && address == 0 && size == 20 && !serial);
	mock_boot_reads++;
	if (!mock_boot_status) {
		memset(data, 0, size);
		data[0] = 0x60; /* MMC boot configuration. */
	}
	return mock_boot_status;
}

static int mock_boot_write(void *device, unsigned char *data, unsigned int address,
			   int size, unsigned char *serial)
{
	assert(device == &mock_eeprom && address == 0 && size == 20 && !serial);
	assert(data[0] == 0x60);
	mock_boot_writes++;
	return mock_boot_status;
}

static void test_boot_eeprom_errors(void)
{
	struct options_setting setting = {0};

	set_options_default(&setting);
	strcpy(setting.board, "s32n79rdb");
	setting.boot_mode_hex = 0;
	mock_eeprom.eeprom_read = mock_boot_read;
	mock_eeprom.eeprom_write = mock_boot_write;
	mock_build_fails = 1;
	assert(set_boot_mode(&setting) < 0 && get_boot_mode(&setting) < 0);
	assert(mock_boot_reads == 0 && mock_boot_writes == 0);
	mock_build_fails = 0;
	mock_boot_status = -1;
	assert(get_boot_mode(&setting) < 0 && mock_boot_reads == 1);
	assert(initialize(&setting, RESET_NOW) < 0 && mock_boot_writes == 1);
	mock_boot_status = 0;
	assert(get_boot_mode(&setting) == 0 && mock_boot_reads == 2);
	assert(set_boot_mode(&setting) == 0 && mock_boot_writes == 2);
	mock_eeprom.eeprom_read = NULL;
	mock_eeprom.eeprom_write = NULL;
}

static int mock_init_values[4];
static size_t mock_init_writes;

static int mock_init_gpio_write(void *gpio, unsigned char value)
{
	struct gpio_device *pin = gpio;

	assert(mock_init_writes < sizeof(mock_init_values) / sizeof(mock_init_values[0]));
	mock_init_values[mock_init_writes++] = (pin->pin_bitmask << 8) | value;
	return 0;
}

static void test_initialize_sparse_gpio_groups(void)
{
	struct options_setting setting = {0};
	struct board_info *board = get_board("imx8dxl_obx");
	struct mapping *saved = board->mappings;
	struct mapping mappings[] = {
		{"late", gpio, "/ft4232h_gpio{channel=0;pin_bitmask=4}", 0xf1},
		{"first", gpio, "/ft4232h_gpio{channel=0;pin_bitmask=1}", 0x20},
		{"never", gpio, "/unused", 0x01},
		{"second", gpio, "/ft4232h_gpio{channel=0;pin_bitmask=2}", 0x21},
		{0},
	};
	struct gpio_device pins[] = {
		{.gpio_write = mock_init_gpio_write, .pin_bitmask = 4},
		{.gpio_write = mock_init_gpio_write, .pin_bitmask = 1},
		{.gpio_write = mock_init_gpio_write, .pin_bitmask = 2},
	};
	struct mock_gpio_route routes[] = {
		{mappings[0].path, &pins[0]}, {mappings[1].path, &pins[1]},
		{mappings[3].path, &pins[2]}, {0},
	};
	const int expected[] = {0x100, 0x2ff, 0x4ff};

	set_options_default(&setting);
	strcpy(setting.board, board->name);
	board->mappings = mappings;
	mock_gpio_routes = routes;
	mock_init_writes = 0;
	assert(initialize(&setting, INIT_WITHOUT_BOOTMODE) == 0);
	assert(mock_init_writes == sizeof(expected) / sizeof(expected[0]));
	assert(!memcmp(mock_init_values, expected, sizeof(expected)));
	mock_gpio_routes = NULL;
	board->mappings = saved;
}

static int mock_boot_gpio_status;

static int mock_boot_gpio_read(void *gpio, unsigned char *value)
{
	struct gpio_device *pin = gpio;

	if (pin->pin_bitmask == 0x0f) {
		*value = 0x09;
		return mock_boot_gpio_status;
	}
	*value = pin->pin_bitmask;
	return 0;
}

static void test_boot_gpio_raw_read(void)
{
	struct options_setting setting = {0};
	struct board_info *board = get_board("imx8mpevk");
	struct gpio_device select = {.gpio_read = mock_boot_gpio_read, .pin_bitmask = 0x01};
	struct gpio_device mode = {.gpio_read = mock_boot_gpio_read, .pin_bitmask = 0x0f};
	char select_path[MAX_PATH_LENGTH], mode_path[MAX_PATH_LENGTH];
	struct mock_gpio_route routes[] = {{select_path, &select}, {mode_path, &mode}, {0}};
	char *argv[] = {"bcu", "get_boot_mode", NULL};

	assert(board && !get_boot_mode_name_from_hex(board, 0x09));
	set_options_default(&setting);
	strcpy(setting.board, board->name);
	assert(get_path(select_path, "remote_en", board) >= 0);
	assert(get_path(mode_path, "boot_mode", board) >= 0);
	mock_gpio_routes = routes;
	assert(run_command(find_command("get_boot_mode"), &setting, 2, argv) == EXIT_SUCCESS);
	mock_boot_gpio_status = -1;
	assert(run_command(find_command("get_boot_mode"), &setting, 2, argv) == EXIT_FAILURE);
	mock_boot_gpio_status = 0;
	mock_gpio_routes = NULL;
}

static int mock_identity_reads, mock_identity_writes, mock_erase_status;
static int mock_identity_read_status, mock_identity_write_status;
static struct ftdi_eeprom_user_area mock_identity_data;
static unsigned char mock_identity_serial[BCU_FTDI_EEPROM_SN_LEN];

static int mock_identity_read(void *device, unsigned char *data, unsigned int address,
			      int size, unsigned char *serial)
{
	(void)device;
	assert(address == BCU_FTDI_EEPROM_UAREA_SADDR && size == BCU_FTDI_EEPROM_USE_LEN);
	mock_identity_reads++;
	if (!mock_identity_read_status) {
		memcpy(data, &mock_identity_data, sizeof(mock_identity_data));
		memcpy(serial, mock_identity_serial, sizeof(mock_identity_serial));
	}
	return mock_identity_read_status;
}

static int mock_identity_write(void *device, unsigned char *data, unsigned int address,
			       int size, unsigned char *serial)
{
	(void)device;
	assert(address == BCU_FTDI_EEPROM_UAREA_SADDR && size == BCU_FTDI_EEPROM_USE_LEN && serial);
	mock_identity_writes++;
	memcpy(&mock_identity_data, data, sizeof(mock_identity_data));
	memcpy(mock_identity_serial, serial, sizeof(mock_identity_serial));
	return mock_identity_write_status;
}

static int mock_identity_erase(void *device)
{
	assert(device == &mock_eeprom);
	return mock_erase_status;
}

static void test_command_errors(void)
{
	struct options_setting setting = {0};
	struct ftdi_eeprom_user_area template = {.config_flag = 1};
	struct board_info board = {.eeprom_data = &template};
	char *eeprom_argv[] = {"bcu", "eeprom", NULL};
	char *gpio_argv[] = {"bcu", "set_gpio", NULL};

	set_options_default(&setting);
	strcpy(setting.board, "imx91qsb");
	setting.eeprom_function = PARSER_EEPROM_ERASE;
	mock_eeprom.eeprom_erase = mock_identity_erase;
	mock_erase_status = 4;
	assert(run_command(find_command("eeprom"), &setting, 2, eeprom_argv) == EXIT_FAILURE);
	mock_erase_status = 0;
	assert(run_command(find_command("eeprom"), &setting, 2, eeprom_argv) == EXIT_SUCCESS);

	mock_eeprom.eeprom_read = mock_identity_read;
	mock_eeprom.eeprom_write = mock_identity_write;
	setting.eeprom_function = PARSER_EEPROM_WRITE_DEFAULT;
	setting.eeprom_usr_sn = 1;
	mock_identity_write_status = 4;
	assert(eeprom_operation(&setting, &board, &mock_eeprom) == 4);
	assert(mock_identity_writes == 1 && mock_identity_reads == 0);
	mock_eeprom.eeprom_read = NULL;
	mock_eeprom.eeprom_write = NULL;
	mock_eeprom.eeprom_erase = NULL;

	mock_build_fails = 1;
	strcpy(setting.gpio_name, "reset");
	setting.output_state = 1;
	assert(run_command(find_command("set_gpio"), &setting, 2, gpio_argv) == EXIT_FAILURE);
	mock_build_fails = 0;
}

static void test_eeprom_default_overrides(void)
{
	struct options_setting setting;
	struct ftdi_eeprom_user_area template = {.config_flag = 1, .sn = 42};
	struct ftdi_eeprom_user_area expected;
	struct board_info board = {.eeprom_data = &template};
	struct eeprom_device device = {.eeprom_write = mock_identity_write, .eeprom_read = mock_identity_read};
	char *options[] = {"bcu", "eeprom", "-w_ftdi_sn=AB1234", "-w", "-sn=0",
			   "-brev=O9", "-srev=B2", NULL};
	char *invalid[] = {"-sn=-1", "-wsn=65536", "-wsn=2junk", "-brev=P1", "-srev=Aa",
			   "-w_ftdi_sn=AB12345", "-w_ftdi_sn=xyz"};
	struct {
		char *option;
		int operation;
		const char *usb_serial;
	} updates[] = {
		{"-wsn=123", PARSER_EEPROM_UPDATE_USER_SN, "AB1234"},
		{"-w_ftdi_sn=CD5678", PARSER_EEPROM_UPDATE_FTDI_SN, "CD5678"},
	};

	set_options_default(&setting);
	strcpy(setting.board, "imx91qsb");
	assert(parse_options("eeprom", 7, options, &setting) == 0);
	assert(setting.eeprom_function == PARSER_EEPROM_WRITE_DEFAULT);
	mock_identity_write_status = mock_identity_read_status = 0;
	mock_identity_writes = mock_identity_reads = 0;
	assert(eeprom_operation(&setting, &board, &device) == 0);
	assert(mock_identity_writes == 1 && mock_identity_reads == 2);
	assert(mock_identity_data.sn == 0x0101 && mock_identity_data.board_rev_c == 15 &&
	       mock_identity_data.board_rev_n == 10 && mock_identity_data.soc_rev_c == 2 &&
	       mock_identity_data.soc_rev_n == 3 && !strcmp((char *)mock_identity_serial, "AB1234"));
	assert(template.sn == 42 && template.board_rev_c == 0);

	expected = mock_identity_data;
	expected.sn = 123 + 0x0101;
	for (size_t index = 0; index < sizeof(updates) / sizeof(updates[0]); index++) {
		char *args[] = {"bcu", "eeprom", updates[index].option, "-w", NULL};

		set_options_default(&setting);
		strcpy(setting.board, "imx91qsb");
		assert(parse_options("eeprom", 4, args, &setting) == 0);
		assert(setting.eeprom_function == PARSER_EEPROM_WRITE_DEFAULT);

		args[2] = "-w";
		args[3] = updates[index].option;
		assert(parse_options("eeprom", 4, args, &setting) == 0);
		assert(setting.eeprom_function == updates[index].operation);
		mock_identity_writes = mock_identity_reads = 0;
		assert(eeprom_operation(&setting, &board, &device) == 0);
		assert(mock_identity_writes == 1 && mock_identity_reads == 3);
		assert(!memcmp(&mock_identity_data, &expected, sizeof(expected)));
		assert(!strcmp((char *)mock_identity_serial, updates[index].usb_serial));
	}
	for (size_t index = 0; index < sizeof(invalid) / sizeof(invalid[0]); index++) {
		char *args[] = {"bcu", "eeprom", "-w", invalid[index], NULL};

		assert(parse_options("eeprom", 4, args, &setting) < 0);
	}
}

static int pulse_calls, pulse_fail;

static int mock_pulse_write(void *gpio, unsigned char value)
{
	(void)gpio;
	assert(value == (pulse_calls == 0 ? 0x00 : 0xff));
	return ++pulse_calls == pulse_fail ? -1 : 0;
}

static void test_pulse_errors(void)
{
	struct gpio_device gpio = {.gpio_write = mock_pulse_write};

	for (pulse_fail = 1; pulse_fail <= 2; pulse_fail++) {
		pulse_calls = 0;
		assert(pulse_gpio(&gpio, 0xff, 1) != 0);
		assert(pulse_calls == 2);
	}
}

static struct {
	int values[3];
	uint64_t time_us[3];
	int errors[3];
	int calls;
} reset_trace;

static int mock_reset_write(void *gpio, unsigned char value)
{
	struct gpio_device *pin = gpio;
	int slot = reset_trace.calls++;

	assert(slot < 3);
	reset_trace.values[slot] = (pin->pin_bitmask << 8) | value;
	reset_trace.time_us[slot] = mock_clock;
	return reset_trace.errors[slot];
}

static void test_reset_boot_switch(void)
{
	struct options_setting setting;
	struct board_info *board = get_board("imx8dxl_obx");
	struct mapping *saved = board->mappings;
	struct mapping mappings[] = {
		{"bootmode_sel", gpio, "/ft4232h_gpio{channel=0;pin_bitmask=2}", 0x00},
		{"reset", gpio, "/ft4232h_gpio{channel=0;pin_bitmask=1}", 0x01},
		{"remote_en", gpio, "/ft4232h_gpio{channel=0;pin_bitmask=4}", 0x01},
		{0},
	};
	struct gpio_device pins[] = {
		{.gpio_write = mock_reset_write, .pin_bitmask = 2},
		{.gpio_write = mock_reset_write, .pin_bitmask = 1},
		{.gpio_write = mock_reset_write, .pin_bitmask = 4},
	};
	struct mock_gpio_route routes[] = {
		{mappings[0].path, &pins[0]}, {mappings[1].path, &pins[1]},
		{mappings[2].path, &pins[2]}, {0},
	};

	set_options_default(&setting);
	strcpy(setting.board, board->name);
	setting.delay = 2;
	setting.hold = 40;
	mock_gpio_routes = routes;
	for (int remote_only = 0; remote_only <= 1; remote_only++) {
		uint64_t start = mock_clock;

		board->mappings = mappings + remote_only;
		reset_trace.calls = 0;
		assert(!reset(&setting) && reset_trace.calls == 3);
		assert(reset_trace.values[0] == 0x100 && reset_trace.values[2] == 0x1ff);
		assert(reset_trace.values[1] == (remote_only ? 0x400 : 0x2ff));
		assert(reset_trace.time_us[0] == start + 2000);
		assert(reset_trace.time_us[1] == start + 42000);
		assert(reset_trace.time_us[2] == start + 52000);
	}
	setting.boot_mode_hex = 0;
	reset_trace.calls = 0;
	assert(!reset(&setting) && reset_trace.calls == 2);
	assert(reset_trace.values[0] == 0x100 && reset_trace.values[1] == 0x1ff);
	assert(reset_trace.time_us[1] - reset_trace.time_us[0] == 40000);

	setting.boot_mode_hex = -1;
	for (int fail_at = 0; fail_at < 3; fail_at++) {
		int calls = fail_at == 0 ? 2 : 3;

		memset(&reset_trace, 0, sizeof(reset_trace));
		reset_trace.errors[calls - 1] = -1;
		reset_trace.errors[fail_at] = -2;
		assert(reset(&setting) == -2 && reset_trace.calls == calls);
		assert(reset_trace.values[0] == 0x100 && reset_trace.values[calls - 1] == 0x1ff);
	}
	mock_gpio_routes = NULL;
	board->mappings = saved;
}

static void test_onoff_without_remote_enable(void)
{
	struct options_setting setting = {0};
	struct gpio_device onoff_pin = {.gpio_write = mock_init_gpio_write, .pin_bitmask = 1};
	struct gpio_device reset_pin = {.gpio_write = mock_init_gpio_write, .pin_bitmask = 2};
	struct board_info *board = get_board("bench_imx6ull");
	char onoff_path[MAX_PATH_LENGTH], reset_path[MAX_PATH_LENGTH];
	struct mock_gpio_route routes[] = {{onoff_path, &onoff_pin}, {reset_path, &reset_pin}, {0}};
	char *argv[] = {"bcu", "onoff", NULL};
	const int expected[] = {0x2ff, 0x1ff, 0x100, 0x1ff};

	set_options_default(&setting);
	strcpy(setting.board, board->name);
	assert(get_gpio_id("remote_en", board) < 0);
	assert(get_path(onoff_path, "onoff", board) >= 0);
	assert(get_path(reset_path, "reset", board) >= 0);
	mock_gpio_routes = routes;
	mock_init_writes = 0;
	assert(run_command(find_command("onoff"), &setting, 2, argv) == EXIT_SUCCESS);
	assert(mock_init_writes == sizeof(expected) / sizeof(expected[0]));
	assert(!memcmp(mock_init_values, expected, sizeof(expected)));
	mock_gpio_routes = NULL;
}

static void test_monitor_without_board_controls(void)
{
	struct options_setting setting = {0};
	const char input[] = "5\n6:123\n";
	int saved_stdin, pipefd[2], pending;

	set_options_default(&setting);
	strcpy(setting.board, "imx8mpddr4");
	saved_stdin = dup(STDIN_FILENO);
	assert(saved_stdin >= 0 && pipe(pipefd) == 0);
	assert(write(pipefd[1], input, sizeof(input) - 1) == sizeof(input) - 1);
	assert(close(pipefd[1]) == 0);
	assert(dup2(pipefd[0], STDIN_FILENO) == STDIN_FILENO);
	assert(close(pipefd[0]) == 0);
	GV_MONITOR_TERMINATED = 0;
	mock_monitor_stop_after = 5;
	assert(monitor(&setting) == 0 && !mock_monitor_stop_after);
	assert(ioctl(STDIN_FILENO, FIONREAD, &pending) == 0 && pending == 0);
	GV_MONITOR_TERMINATED = 0;
	assert(dup2(saved_stdin, STDIN_FILENO) == STDIN_FILENO);
	assert(close(saved_stdin) == 0);
	clearerr(stdin);
}

static void test_monitor_dump_close_failure(void)
{
	struct options_setting setting = {.dump = 1, .nodisplay = 1, .dumpname = "/dev/full"};

	strcpy(setting.board, "imx8mpddr4");
	GV_MONITOR_TERMINATED = 0;
	mock_monitor_stop_after = 1;
	assert(monitor(&setting) < 0 && !mock_monitor_stop_after);
	GV_MONITOR_TERMINATED = 0;
}

static void strip_monitor_vt(char *text)
{
	char *plain = text;

	for (; *text; text++) {
		if (text[0] == '\x1b' && text[1] == '[') {
			text += 2 + strspn(text + 2, "0123456789;");
			assert(*text && strchr("HJKm", *text));
		} else {
			*plain++ = *text;
		}
	}
	*plain = '\0';
}

static void assert_monitor_columns(const char *heading, const char *row, int count)
{
	const char *h = heading, *r = row;

	for (int i = 0; i < count; i++) {
		h = strchr(h, '|');
		r = strchr(r, '|');
		assert(h && r && h - heading == r - row);
		h++;
		r++;
	}
	assert(!strchr(r, '|'));
}

static void test_monitor_layout(void)
{
	struct board_info *val_board = get_board("val_board_11");
	struct mapping mappings[] = {
		{"an_intentionally_long_rail_name", power, "", 1},
		{"fixed", power, "", 2},
		{"hidden", power, "", 3},
		{0},
	};
	struct board_info board = {.name = "val_board_11", .mappings = mappings};
	struct options_setting setting = {.temperature = 1};
	struct sample_core core = {
		.setting = &setting, .board = &board, .dump_rails = {0, 1, 2}, .num_dump_rails = 3,
		.vnow = {1.25, 2.50}, .cnow = {-1234567.89, 15.0}, .pnow = {12345678.9, 37.5},
		.stats = {{.pavg = 25.0}, {.pavg = 37.5}}, .sr_level = {0, -1, -1},
		.cur_range = {250.0, 1000.0}, .unused_range = {10000.0}, .degrees = 24.5f,
		.groups = {{.name = "long_group_name_to_clip", .sum = 12.3456,
			    .member_list = "rail1,rail2,rail3,rail4,rail5,rail6,rail7,rail8,rail9,rail10,rail11"}},
		.num_of_groups = 1,
	};
	struct output_buffer frame = {0};
	const struct { int width, units, extrema; } cases[] = {
		{80, 0, 0}, {80, 1, 0}, {111, 0, 1}, {124, 1, 2}, {136, 1, 3}, {162, 2, 3}, {200, 1, 3},
	};

	assert(val_board);
	for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
		int width = cases[i].width;
		int name_width = width == 80 ? get_max_power_name_length(val_board) : 25;
		char *lines[10], *save;
		int count = 0, extrema = 0;

		setting.use_rms = i % 2;
		core.range_control = cases[i].units;
		core.range_level[0] = cases[i].units ? 0x11 : RAIL_RANGE_MA;
		core.range_level[1] = cases[i].units == 2 ? RAIL_RANGE_UA : RAIL_RANGE_MA;
		frame.len = 0;
		assert(monitor_render_tables(&frame, &core, width, name_width, 6));
		assert(strstr(frame.data, g_vt_green) && strstr(frame.data, g_vt_back_enable));
		strip_monitor_vt(frame.data);
		for (char *line = strtok_r(frame.data, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
			assert(strlen(line) < (size_t)width && count < 10);
			lines[count++] = line;
		}
		assert(count == 10); /* Two visible rails, one group, three rules. */
		assert(strstr(lines[0], "|Voltage(V)") && strstr(lines[0], "|Current(mA)/"));
		assert_monitor_columns(lines[1], lines[0], 4);
		assert_monitor_columns(lines[1], lines[3], 5);
		assert_monitor_columns(lines[1], lines[4], 4);
		assert_monitor_columns(lines[7], lines[6], 1);
		assert_monitor_columns(lines[7], lines[9], 2);
		assert(strspn(lines[2], "-") == (size_t)width - 1);
		assert(strstr(lines[1], setting.use_rms ? "rms" : "avg"));
		for (const char *max = lines[1]; (max = strstr(max, "max")) != NULL; max += 3) {
			extrema++;
		}
		assert(extrema == cases[i].extrema);
		assert(lines[3][0] == 'A' && (lines[3][2] == '*') == (cases[i].units != 0));
		assert(strstr(lines[3], "|1.25") && strstr(lines[3], "|[ ]10000.00") && strstr(lines[3], "|[*]250.00"));
		assert(!strstr(lines[3], mappings[0].name) && !strstr(lines[9], core.groups[0].name));
		assert(strstr(lines[9], core.range_control ? "|12.3456" : "|12.35"));
		if (width == 80) {
			assert(strstr(lines[3], "|-1e+06") && strstr(lines[9], "..."));
		} else if (width == 200) {
			assert(strstr(lines[9], core.groups[0].member_list));
		}
	}

	frame.len = 0;
	core.range_control = 2;
	assert(!monitor_render_tables(&frame, &core, 161, 25, 6));
	assert(strstr(frame.data, "at least 162 characters wide"));
	frame.len = 0;
	assert(!monitor_render_tables(&frame, &core, 0, 25, 6));
	assert(strstr(frame.data, "current width: 0"));

	frame.len = 0;
	monitor_render_status(&frame, &core, 80, 10010, 800, 100, 6);
	strip_monitor_vt(frame.data);
	assert(strstr(frame.data, "Board: val_board_11\nSoC Temp: 24.500"));
	assert(strstr(frame.data, "Avg:10.010s      MinMax:800ms"));
	assert(strstr(frame.data, "\n                Display freq: 10.00Hz      Total sampling times: 6\n"));

	setting.temperature = 0;
	frame.len = 0;
	monitor_render_status(&frame, &core, 80, 10010, 800, 100, 6);
	strip_monitor_vt(frame.data);
	assert(strstr(frame.data, "Board: val_board_11\nCapture time:"));
	output_buffer_free(&frame);
}

static void test_exit_pin_name_bounds(void)
{
	struct board_info *board = get_board("s32n79rdb");
	struct options_setting options = {.board = "s32n79rdb"};
	char name[MAX_MAPPING_NAME_LENGTH + 1];
	struct gpio_state_on_exit pins[] = {{name, 0}, {0}};
	struct gpio_state_on_exit *saved;
	int calls = mock_build_calls;

	assert(board && board->gpio_on_exit);
	saved = board->gpio_on_exit;
	memset(name, 'x', sizeof(name) - 1);
	name[sizeof(name) - 1] = '\0';
	board->gpio_on_exit = pins;
	assert(release_pins_before_exit(&options) < 0 && mock_build_calls == calls);
	options.no_release_pins = 1;
	assert(release_pins_before_exit(&options) == 0 && mock_build_calls == calls);
	board->gpio_on_exit = saved;
}

static void test_group_member_mapping_index(void)
{
	struct mapping mappings[] = {
		{"gpio", gpio, "", 0},
		{"rail1", power, "", 0},
		{"rail2", power, "", 0},
		{NULL, 0, NULL, 0},
	};
	struct board_power_group power_groups[] = {
		{"all", "rail2"},
		{NULL, NULL},
	};
	struct board_info board = {
		.mappings = mappings,
		.power_groups = power_groups,
	};
	struct group groups[1] = {0};
	char name[MAX_MAPPING_NAME_LENGTH + 1];
	char members[sizeof("rail2,") * (MAX_NUMBER_OF_POWER + 1)];
	size_t offset = 0;

	assert(parse_groups(groups, &board) == 1);
	assert(groups[0].num_of_members == 1);
	assert(groups[0].member_index[0] == 2);
	memset(name, 'x', sizeof(name) - 1);
	name[sizeof(name) - 1] = '\0';
	power_groups[0].group_name = name;
	assert(parse_groups(groups, &board) == -1);
	name[sizeof(name) - 2] = '\0';

	for (int i = 0; i < MAX_NUMBER_OF_POWER; i++) {
		memcpy(members + offset, "rail2,", sizeof("rail2,") - 1);
		offset += sizeof("rail2,") - 1;
	}
	members[offset] = '\0';
	power_groups[0].group_string = members;
	assert(parse_groups(groups, &board) == 1);
	assert(groups[0].num_of_members == MAX_NUMBER_OF_POWER);
	memcpy(members + offset, "rail2", sizeof("rail2"));
	assert(parse_groups(groups, &board) == -1);
}

static void test_version_compare(void)
{
	char long_version[64];
	const char *versions[][3] = {
		{"1.1.132", "1.1.134", "-1"},
		{"1.1.132-2-g9c58a7b", "1.1.132", "0"},
		{"1.1.125+build.1", "1.1.125", "0"},
		{"1.1.125-rc.2", "1.1.125+build.1", "0"},
		{"1.1.125.1", "1.1.125", "1"},
		{"1.2.0", "1.2", "0"},
		{"1.2", "1.10", "-1"},
		{"1.02", "1.2", "0"},
		{"1.1.132-2-g9c58a7b", "1.1.133", "-1"},
		{"", "", "0"},
	};

	for (size_t i = 0; i < sizeof(versions) / sizeof(versions[0]); i++)
	{
		int expected = atoi(versions[i][2]);

		assert(compare_version(versions[i][0], versions[i][1]) == expected);
	}
	strcpy(long_version, "1.");
	memset(long_version + 2, '9', 50);
	long_version[52] = '\0';
	assert(compare_version(long_version, "1.2") > 0);
	assert(compare_version("1.2", long_version) < 0);
}

static void test_board_table(void)
{
	char path[MAX_PATH_LENGTH], spec[MAX_PATH_LENGTH];
	struct board_info *board;
	int count = get_board_numer();

	assert(count == num_of_boards);
	assert(count > 0);
	for (int i = 0; i < count; i++)
	{
		board = get_board_by_id(i);
		assert(board != NULL);
		assert(board->name != NULL && board->name[0] != '\0');
		assert(get_board(board->name) == board);
		assert(board->mappings != NULL);
		assert(board->boot_modes != NULL);
		for (int j = 0; board->mappings[j].name != NULL; j++)
		{
			struct mapping *mapping = &board->mappings[j];

			assert(mapping->name[0] != '\0');
			assert(mapping->path != NULL && mapping->path[0] != '\0');
			assert(mapping->type >= power && mapping->type < invalid_mapping);
			if (mapping->type == power) {
				assert(get_item_location(mapping->name, board) == j);
			}
		}
		for (int k = 0; k < i; k++)
			assert(strcmp(board->name, board_list[k].name) != 0);
		if (board->eeprom_data)
		{
			int found = 0;

			for (int k = 0; ftdi_eeprom_field[k].definition != NULL; k++)
			{
				if (ftdi_eeprom_field[k].field == ftdi_eeprom_board_id &&
				    ftdi_eeprom_field[k].code == board->eeprom_data->board_id)
				{
					found = 1;
					break;
				}
			}
			assert(found);
		}
	}
	assert(get_board_by_id(count) == NULL);
	board = get_board("imx8dxlevk");
	assert(board != NULL);
	assert(get_path(path, "boot_mode", board) >= 0);
	assert(get_path(path, "missing_gpio", board) == -1);
	board = get_board("imx8dxl_ddr3_evk");
	assert(board != NULL);
	assert(get_path(path, "testmod_sel", board) >= 0);
	assert(get_chip_specification_by_chipname(path, spec, sizeof(spec), "pca6416a") == 0);
	assert(extract_parameter_value(spec, "port") == 0);
	assert(get_boot_mode_offset(0) == -1);
	assert(get_boot_mode_offset(0x38) == 3);
	assert(get_boot_mode_offset(0x80) == 7);
}

static FILE *start_val_board_11_config(char *path)
{
	FILE *file = fopen(path, "w");

	assert(file != NULL);
	fputs("config_version: " GIT_VERSION "\nboardname: val_board_11\nmappings:\n", file);
	return file;
}

static void save_rail_mappings(const struct mapping *mappings, struct mapping *saved, size_t count)
{
	for (size_t i = 0; i < count; i++) {
		size_t length = strlen(mappings[i].path) + 1;

		saved[i] = mappings[i];
		saved[i].path = malloc(length);
		assert(saved[i].path != NULL);
		memcpy(saved[i].path, mappings[i].path, length);
	}
}

static void restore_rail_mappings(struct mapping *mappings,
				  const struct mapping *saved, size_t count)
{
	for (size_t i = 0; i < count; i++) {
		free(mappings[i].path);
		mappings[i] = saved[i];
	}
}

static void test_val_board_11_config(void)
{
	enum { RAIL_COUNT = 16 };
	struct board_info *board = get_board("val_board_11");
	struct options_setting options = {0};
	struct mapping saved[RAIL_COUNT];
	struct board_power_group *saved_groups;
	struct group group;
	char path[128] = {0};
	FILE *file;

	assert(board != NULL);
	assert(getenv("HOME") && strcmp(getenv("HOME"), ".") == 0);
	assert(get_yaml_file_path(path, sizeof(path)) == 0);
	/* Don't overwrite any existing config if invoked outside the runner. */
	assert(fopen(path, "r") == NULL);
	save_rail_mappings(board->mappings, saved, RAIL_COUNT);
	saved_groups = board->power_groups;

	writeConf();
	assert(readConf(board->name, &options) == 0);
	for (int i = 0; i < RAIL_COUNT; i++) {
		assert(board->mappings[i].type == power);
		assert(board->mappings[i].initinfo == i + 1);
		assert(extract_parameter_value(board->mappings[i].path, "addr") == 0x10 + i);
	}
	restore_rail_mappings(board->mappings, saved, RAIL_COUNT);
	board->power_groups = saved_groups;

	/* Reproduce the old writer's repeated keys, with distinct user settings. */
	save_rail_mappings(board->mappings, saved, RAIL_COUNT);
	file = start_val_board_11_config(path);
	for (int i = 0; i < RAIL_COUNT; i++) {
		fprintf(file, "    - J%d_Rail: { rsense1: %d, rsense2: 0, show_id: %d }\n",
			i % 4 + 1, 100 + i, RAIL_COUNT - i);
	}
	fputs("groups:\n    - first_rails: \"J1_Rail,J4_Rail\"\n", file);
	assert(fclose(file) == 0);
	assert(readConf(board->name, &options) == 0);
	for (int i = 0; i < RAIL_COUNT; i++) {
		assert(board->mappings[i].initinfo == RAIL_COUNT - i);
		assert(extract_parameter_value(board->mappings[i].path, "rsense1") == 100 + i);
	}
	assert(parse_groups(&group, board) == 1);
	assert(group.num_of_members == 2 && group.member_index[0] == 0 && group.member_index[1] == 3);
	assert(board->power_groups == board->config_power_groups);
	assert(readConf(board->name, &options) == 0);
	assert(parse_groups(&group, board) == 1 && group.num_of_members == 2);
	file = start_val_board_11_config(path);
	fputs("groups: []\n", file);
	assert(fclose(file) == 0);
	assert(readConf(board->name, &options) == 0);
	assert(!board->power_groups && !board->config_power_groups);
	board->power_groups = saved_groups;
	restore_rail_mappings(board->mappings, saved, RAIL_COUNT);

	save_rail_mappings(board->mappings, saved, RAIL_COUNT);
	file = start_val_board_11_config(path);
	fputs("    - J1_Rail: { show_id: 1 }\n"
	      "    - J1_Rail_14: { show_id: 2 }\n", file);
	assert(fclose(file) == 0);
	assert(readConf(board->name, &options) == 0);
	assert(board->mappings[0].initinfo == 1 && board->mappings[4].initinfo == 2);
	restore_rail_mappings(board->mappings, saved, RAIL_COUNT);

	file = start_val_board_11_config(path);
	fputs("    - J1_Rail: { show_id: 1 }\n"
	      "    - J1_Rail_14: { show_id: 2 }\n"
	      "    - J1_Rail: { show_id: 3 }\n", file);
	assert(fclose(file) == 0);
	assert(readConf(board->name, &options) == -2);
	assert(board->mappings[0].initinfo == 0 && board->mappings[4].initinfo == 0);
}

static void test_config_missing_board(void)
{
	struct options_setting options = {0};
	struct board_info *selected = get_board("imx93evk11b1");
	struct board_info *sibling = get_board("imx91evk11");
	struct sample_core core = {.board = selected};
	char path[MAX_PATH_LENGTH];
	FILE *file;
	int rails = 0;

	assert(selected && sibling && selected->mappings == sibling->mappings);
	assert(get_yaml_file_path(path, sizeof(path)) == 0);
	file = fopen(path, "w");
	assert(file);
	fputs("config_version: " GIT_VERSION "\nboardname: imx91evk11\nmappings: []\n", file);
	assert(fclose(file) == 0);
	assert(readConf(selected->name, &options) == 0);
	sample_build_show_order(&core);
	for (int index = 0; selected->mappings[index].name; index++) {
		if (selected->mappings[index].type != power)
			continue;
		assert(lookup_power_index(core.showid_index, index + 1) == index);
		assert(get_power_show_id(sibling, index) == 0);
		rails++;
	}
	assert(rails && core.num_dump_rails == rails);
	file = fopen(path, "w");
	assert(file);
	fprintf(file, "config_version: %s\nboardname: %s\nmappings:\n"
		"    - %s: { show_id: 0 }\n", GIT_VERSION, selected->name, selected->mappings[0].name);
	assert(fclose(file) == 0);
	assert(readConf(selected->name, &options) == 0);
	sample_build_show_order(&core);
	assert(!selected->use_default_show_ids && !core.num_dump_rails);
}

static void test_config_validation(void)
{
	static const char *const invalid[] = {
		"    - @ invalid\n",
		"    - J2_Rail: { rsense1: [1, 2 }\n",
		"    - J2_Rail: { rsense1: 2tail }\n",
		"    - J2_Rail: { rsense1: 0 }\n",
		"    - J2_Rail: { rsense1: + }\n",
		"    - J2_Rail: { rsense2: -1 }\n",
		"    - J2_Rail: { rsense2: ++1 }\n",
		"    - J2_Rail: { rsense2: 99999999999999999999999 }\n",
		"    - J2_Rail: { rsense2: 1, rsense2: 2 }\n",
		"    - J2_Rail: { rsense3: 1 }\n",
		"    - J2_Rail: { show_id: 256 }\n",
		"    - J2_Rail: { show_id: +0x2 }\n",
		"    - J2_Rail: { show_id: 2 }\n",
		"---\nwrong: second document\n",
	};
	struct board_info *board = get_board("val_board_11");
	struct options_setting options = { .rangefixed = 1 };
	struct board_power_group *groups;
	struct mapping saved[4];
	char path[MAX_PATH_LENGTH], prefix[100];
	char *original_path;
	int primary, secondary;
	FILE *file;

	assert(board && get_yaml_file_path(path, sizeof(path)) == 0);
	groups = board->power_groups;
	original_path = board->mappings[0].path;
	for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); i++) {
		file = fopen(path, "w");
		assert(file);
		fputs("config_version: " GIT_VERSION "\n"
		      "boardname: val_board_11\n"
		      "israngefixed: 1\n"
		      "groups: [{ changed: J1_Rail }]\n"
		      "mappings:\n"
		      "    - J1_Rail: { show_id: 2, rsense1: 51 }\n", file);
		fputs(invalid[i], file);
		assert(fclose(file) == 0);
		assert(readConf(board->name, &options) == -2);
		assert(board->mappings[0].path == original_path);
		assert(board->mappings[0].initinfo == 0);
		assert(board->power_groups == groups);
		assert(options.rangefixed == 1);
	}
	file = start_val_board_11_config(path);
	fputs("    - J1_Rail: { rsense1: 51, show_id: 2 }\n"
	      "groups: [{ changed: J1_Rail }, { broken: unknown_rail }]\n", file);
	assert(fclose(file) == 0);
	assert(readConf(board->name, &options) == -2);
	assert(board->mappings[0].path == original_path && board->mappings[0].initinfo == 0);
	assert(board->power_groups == groups);

	/* A compatible version is accepted without replacing text in the file. */
	save_rail_mappings(board->mappings, saved, 4);
	primary = extract_parameter_value(saved[2].path, "rsense1");
	secondary = extract_parameter_value(saved[1].path, "rsense2");
	file = fopen(path, "w");
	assert(file);
	fputs("config_version: bcu_1.2.1+build.2\n"
	      "boardname: imx8mpevk\n"
	      "mappings: []\n"
	      "groups:\n"
	      "boardname: val_board_11\n"
	      "mappings:\n"
	      "    - J1_Rail: { rsense2: +0x16, show_id: +255, rsense1: +11 }\n"
	      "    - J2_Rail: { rsense1: 2147483647 }\n"
	      "    - J3_Rail: { rsense2: +0 }\n"
	      "    - J4_Rail: { show_id: 2 }\n"
	      "groups: []\n", file);
	assert(fclose(file) == 0);
	assert(readConf(board->name, &options) == 0);
	assert(board->mappings[0].initinfo == 255 && board->mappings[3].initinfo == 2);
	assert(board->mappings[1].initinfo == 0 && board->mappings[2].initinfo == 0);
	assert(extract_parameter_value(board->mappings[0].path, "rsense1") == 11);
	assert(extract_parameter_value(board->mappings[0].path, "rsense2") == 22);
	assert(extract_parameter_value(board->mappings[1].path, "rsense1") == INT_MAX);
	assert(extract_parameter_value(board->mappings[1].path, "rsense2") == secondary);
	assert(extract_parameter_value(board->mappings[2].path, "rsense1") == primary);
	assert(extract_parameter_value(board->mappings[2].path, "rsense2") == 0);
	assert(board->power_groups == NULL && options.rangefixed == 1);
	board->power_groups = groups;
	restore_rail_mappings(board->mappings, saved, 4);
	file = fopen(path, "r");
	assert(file && fgets(prefix, sizeof(prefix), file));
	assert(strcmp(prefix, "config_version: bcu_1.2.1+build.2\n") == 0);
	assert(fclose(file) == 0);

	file = fopen(path, "w");
	assert(file);
	fputs("config_version: x\n", file);
	assert(fclose(file) == 0);
	assert(readConf(board->name, &options) == -2);
	file = fopen(path, "w");
	assert(file);
	fputs("config_version: bcu_1.1.125\n", file);
	assert(fclose(file) == 0);
	assert(readConf(board->name, &options) == -3);
	file = fopen(path, "w");
	assert(file);
	fputs("config_version: bcu_1.1.125+build.1\n"
	      "boardname: val_board_11\n"
	      "mappings: []\n", file);
	assert(fclose(file) == 0);
	assert(readConf(board->name, &options) == -3);
}

static int close_enough(double a, double b)
{
	return fabs(a - b) < 1e-6;
}

static void test_rail_range(void)
{
	double current;

	current = 5.0;
	assert(rail_range_update(0x11, 0, 0.5, &current) == 0x10);
	assert(current == 5.0);

	current = 5.0;
	assert(rail_range_update(0x00, 2, 10.0, &current) == 0x01);
	assert(current == 5000.0);

	current = 5.0;
	assert(rail_range_update(0x11, 1, 999.0, &current) == 0x11);
	assert(current == 5000.0);

	current = 5.0;
	assert(rail_range_update(0x11, 1, 1000.0, &current) == 0x10);
	assert(current == 5.0);

	current = 5.0;
	assert(rail_range_update(0x00, 1, 0.5, &current) == 0x01);
	assert(current == 5000.0);

	current = 5.0;
	assert(rail_range_update(0x00, 1, 2.0, &current) == 0x00);
	assert(current == 5.0);
}

static void test_rail_stats(void)
{
	struct rail_stats stats;

	rail_stats_init(&stats);
	rail_stats_update(&stats, 1.0, 2.0, 2.0, 0x00, 0);
	assert(close_enough(stats.vmin, 1.0));
	assert(close_enough(stats.vmax, 1.0));
	assert(close_enough(stats.vavg, 1.0));
	assert(close_enough(stats.cmin, 2.0));
	assert(close_enough(stats.cmax, 2.0));
	assert(close_enough(stats.cavg, 2.0));
	assert(close_enough(stats.pmin, 2.0));
	assert(close_enough(stats.pmax, 2.0));
	assert(close_enough(stats.pavg, 2.0));
	assert(stats.data_size == 1);

	rail_stats_update(&stats, 3.0, 4.0, 12.0, 0x00, 0);
	assert(close_enough(stats.vmin, 1.0));
	assert(close_enough(stats.vmax, 3.0));
	assert(close_enough(stats.vavg, 2.0));
	assert(close_enough(stats.cmin, 2.0));
	assert(close_enough(stats.cmax, 4.0));
	assert(close_enough(stats.cavg, 3.0));
	assert(close_enough(stats.pmin, 2.0));
	assert(close_enough(stats.pmax, 12.0));
	assert(close_enough(stats.pavg, 7.0));
	assert(stats.data_size == 2);

	/* mA to uA switch scales accumulated statistics by 1000. */
	rail_stats_update(&stats, 3.0, 4000.0, 12000.0, 0x01, 0);
	assert(close_enough(stats.cmin, 2000.0));
	assert(close_enough(stats.cmax, 4000.0));
	assert(close_enough(stats.cavg, (2.0 * 3000.0 + 4000.0) / 3.0));
	assert(close_enough(stats.pmin, 2000.0));
	assert(close_enough(stats.pmax, 12000.0));
	assert(close_enough(stats.pavg, (2.0 * 7000.0 + 12000.0) / 3.0));
	assert(stats.data_size == 3);

	/* uA to mA switch scales accumulated statistics back by 1000. */
	rail_stats_update(&stats, 3.0, 3.0, 9.0, 0x10, 0);
	assert(close_enough(stats.cmin, 2.0));
	assert(close_enough(stats.cmax, 4.0));
	assert(close_enough(stats.cavg, (3.0 * (10000.0 / 3.0) / 1000.0 + 3.0) / 4.0));
	assert(close_enough(stats.pavg, (3.0 * ((2.0 * 7000.0 + 12000.0) / 3.0) / 1000.0 + 9.0) / 4.0));
	assert(stats.data_size == 4);

	/* RMS uses the accumulated mean square of the current. */
	rail_stats_init(&stats);
	rail_stats_update(&stats, 1.0, 2.0, 2.0, 0x00, 1);
	rail_stats_update(&stats, 3.0, 4.0, 12.0, 0x00, 1);
	assert(close_enough(stats.cavg, sqrt((4.0 + 16.0) / 2.0)));
	assert(close_enough(stats.pavg, stats.cavg * stats.vavg));
}

static void test_sample_extrema_reset(void)
{
	struct sample_core core = {.active_rails = {0}, .num_active_rails = 1, .num_of_groups = 1};
	struct rail_stats *stats = &core.stats[0];
	struct group *group = &core.groups[0];

	rail_stats_init(stats);
	groups_init(group, 1);
	rail_stats_update(stats, 2, -200000, -400000, RAIL_RANGE_UA, 0);
	group_stats_update(group, -400);
	assert(stats->cmin == -200000 && stats->cmax == -200000 && stats->pmax == -400000);
	assert(group->min == -400 && group->max == -400);
	reset_sample_statistics(&core, RESET_SAMPLE_AVG);
	rail_stats_update(stats, 2, -300000, -600000, 0x11, 0);
	group_stats_update(group, -600);
	assert(stats->data_size == 1 && stats->cavg == -300000 && stats->cmax == -200000);
	assert(group->avg_data_size == 1 && group->avg == -600 && group->max == -400);
	reset_sample_statistics(&core, RESET_SAMPLE_MINMAX);
	rail_stats_update(stats, 2, 200000, 400000, 0x11, 0);
	group_stats_update(group, 400000);
	assert(stats->data_size == 2 && stats->cavg == -50000);
	assert(stats->cmin == 200000 && stats->pmin == 400000 && stats->cmax == 200000);
	assert(group->avg_data_size == 2 && group->avg == 199700);
	assert(group->min == 400000 && group->max == 400000);
}

static void test_sample_plan_on_all_boards(void)
{
	struct options_setting setting = {0};

	for (int b = 0; b < num_of_boards; b++) {
		struct board_info *board = get_board_by_id(b);
		struct sample_core core = {.setting = &setting, .board = board};
		unsigned char saved[MAX_NUMBER_OF_MAPPING];
		int i, rails = 0;

		for (i = 0; board->mappings[i].name; i++) {
			assert(i < MAX_NUMBER_OF_MAPPING);
			saved[i] = board->mappings[i].initinfo;
			if (board->mappings[i].type == power) {
				/* Match the show_id written in the default configuration. */
				board->mappings[i].initinfo = i + 1;
				rails++;
			}
		}
		assert(sample_build_plan(&core) == 0);
		assert(core.num_active_rails == rails);
		assert(!rails || core.num_pacs > 0);
		/* Includes the groups with different addresses on imx8mpddr4 and imx91qsb. */
		for (int r = 0; r < core.num_active_rails; r++) {
			int index = core.active_rails[r];
			struct sample_channel *primary = &core.rails[index].sense[0];
			char *path = board->mappings[index].path;
			char *leaf = strrchr(path, '/');
			struct sample_pac *pac;

			assert(leaf && primary->pac_index >= 0 && primary->pac_index < core.num_pacs);
			pac = &core.pacs[primary->pac_index];
			assert(strlen(pac->bus_path) == (size_t)(leaf - path));
			assert(strncmp(pac->bus_path, path, leaf - path) == 0);
			assert(pac->device->power_get_addr(pac->device) == extract_parameter_value(leaf + 1, "addr"));
			assert(primary->sensor == extract_parameter_value(leaf + 1, "sensor") - 1);
		}
		while (i-- > 0) {
			board->mappings[i].initinfo = saved[i];
		}
		sample_core_free(&core);
	}
}

static void test_sample_alternate_group_validation(void)
{
	char rail_path[128];
	struct mapping mappings[] = {
		{"rail", power, rail_path, 1},
		{"hidden1", power, "/mock-bus0/pac1934{group=7;sensor=1;addr=0x10;rsense1=20}", 0},
		{"hidden2", power, "/mock-bus1/pac1934{group=7;sensor=1;addr=0x10;rsense1=20}", 0},
		{NULL, 0, NULL, 0},
	};
	struct board_info board = {.mappings = mappings};
	struct options_setting setting = {0};
	/* Ambiguous route, absent group, and invalid explicit values. */
	const char *const groups[] = {
		"group2=7", "group2=8", "group2=-1", "group2=", " group2 = -1", " group2 = ",
	};

	for (size_t i = 0; i < sizeof(groups) / sizeof(groups[0]); i++) {
		struct sample_core core = {.setting = &setting, .board = &board};

		snprintf(rail_path, sizeof(rail_path),
			 "/mock-bus0/pac1934{group=1;sensor=1;addr=0x11;rsense1=10;%s;rsense2=20}",
			 groups[i]);
		assert(sample_build_plan(&core) < 0);
		sample_core_free(&core);
	}
}

static void expect_csv_line(FILE *file, const char *expected)
{
	char line[256];

	assert(fgets(line, sizeof(line), file));
	assert(strcmp(line, expected) == 0);
}

static void test_sample_csv(void)
{
	struct mapping mappings[] = {
		{"late", power, "", UCHAR_MAX},
		{"hidden", power, "", 0},
		{"not_a_rail", gpio, "", 1},
		{"early", power, "", 7},
		{NULL, 0, NULL, 0},
	};
	struct board_info board = {.mappings = mappings};
	struct options_setting setting = {.temperature = 1, .dump_statistics = 1, .use_rms = 1};
	struct sample_core core = {.setting = &setting, .board = &board, .num_of_groups = 1, .start = 1};
	int terminated = GV_MONITOR_TERMINATED;
	uint64_t time = mock_clock;
	FILE *file = tmpfile();

	assert(file);
	sample_build_show_order(&core);
	assert(core.num_dump_rails == 2 && core.dump_rails[0] == 3 && core.dump_rails[1] == 0);
	assert(monitor_range_key(7) == 'G' && monitor_range_key(UCHAR_MAX) == ' ');
	assert(monitor_range_rail(&core, 'G') == 3 && monitor_range_rail(&core, 'A') == -1);
	strcpy(core.groups[0].name, "CPU,\"clusters\"");
	core.groups[0].sum = 5.5;
	core.groups[0].avg = 6.0;
	core.groups[0].max = 7.0;
	core.groups[0].min = 5.0;
	core.degrees = 24.5f;
	core.vnow[3] = 5.0;
	core.cnow_fwrite[3] = 1.0;
	core.pnow_fwrite[3] = 5.0;
	core.stats[3] = (struct rail_stats){.vavg = 5, .vmin = 4, .vmax = 6, .cavg = 1, .cmin = 0.5, .cmax = 1.5};
	core.vnow[0] = 2.0;
	core.cnow_fwrite[0] = 0.25;
	core.pnow_fwrite[0] = 0.5;
	core.range_level[0] = RAIL_RANGE_UA;
	core.stats[0] = (struct rail_stats){.vavg = 2, .vmin = 1, .vmax = 3, .cavg = 250, .cmin = 100, .cmax = 400};
	mock_clock = 3000;
	GV_MONITOR_TERMINATED = 1;

	sample_dump_header(&core, file);
	sample_dump_row(&core, file);
	sample_dump_summary(&core, file);
	rewind(file);
	expect_csv_line(file, "time(ms),early voltage(V),early current(mA),late voltage(V),"
			      "late current(mA),\"CPU,\"\"clusters\"\" Power(mW)\",Temperature (°C)\n");
	expect_csv_line(file, "2,5.000000,1.000000,2.000000,0.250000,5.500000,24.500\n");
	expect_csv_line(file, "AVG(RMS for current),5.000000,1.000000,2.000000,0.250000,6.000000,\n");
	expect_csv_line(file, "MAX,6.000000,1.500000,3.000000,0.400000,7.000000,\n");
	expect_csv_line(file, "MIN,4.000000,0.500000,1.000000,0.100000,5.000000,\n");
	assert(fgetc(file) == EOF);
	assert(fclose(file) == 0);

	file = tmpfile();
	assert(file);
	setting.pmt = 1;
	setting.temperature = 0;
	sample_dump_header(&core, file);
	sample_dump_row(&core, file);
	sample_dump_summary(&core, file);
	rewind(file);
	expect_csv_line(file, "time(ms),early voltage(V),early current(mA),early power(mW),late voltage(V),"
			      "late current(mA),late power(mW),\"CPU,\"\"clusters\"\" Power(mW)\"\n");
	expect_csv_line(file, "2,5.000000,1.000000,5.000000,2.000000,0.250000,0.500000,5.500000\n");
	assert(fgetc(file) == EOF);
	assert(fclose(file) == 0);
	core.active_rails[0] = 3;
	core.num_active_rails = 1;
	reset_sample_statistics(&core, RESET_SAMPLE_AVG | RESET_SAMPLE_MINMAX);
	assert(core.stats[3].cavg == 0 && core.stats[3].cmax == 0);
	assert(core.stats[0].cavg == 250 && core.stats[0].cmax == 400);
	assert(core.groups[0].avg == 0 && core.groups[0].max == 0);
	mock_clock = time;
	GV_MONITOR_TERMINATED = terminated;
}

static void test_sample_capture(void)
{
	struct mapping mappings[] = {
		{"rail", power, "/mock-bus0/pac1934{group=1;sensor=1;addr=0x11;rsense1=10;group2=7;sensor2=2;rsense2=100}", 1},
		{"alias", power, "/mock-bus0/pac1934{group=3;sensor=1;addr=0x10;rsense1=20;rsense2=40}", 2},
		{"repeated_group", power, "/mock-bus0/pac1934{group=1;sensor=2;addr=0x10;rsense1=30;sensor2=4;rsense2=50}", 3},
		{"hidden_alt", power, "/mock-bus1/pac1934{group=7;sensor=1;addr=0x10;rsense1=20;rsense2=0}", 0},
		{"hidden_same_pac", power, "/mock-bus1/pac1934{group=7;sensor=3;addr=0x10;rsense1=20;rsense2=0}", 0},
		{"SR_rail", gpio, "/mock-sr", 0},
		{"SRD_rail", gpio, "/mock-srd", 0},
		{"SR_repeated_group", gpio, "/mock-sr", 0},
		{"temp", temperature, "/mock-temp", 0},
		{NULL, 0, NULL, 0},
	};
	struct board_info board = {.mappings = mappings};
	struct options_setting setting = {0};
	struct sample_core core;

	setting.temperature = 1;
	setting.use_hwfilter = 1;
	mock_clock = 1000000;
	mock_io_us = 100;
	mock_sr_level = mock_srd_level = 1;
	assert(sample_core_init(&core, &setting, &board, false) == 0);
	assert(core.num_pacs == 3 && core.num_active_pacs == 2);
	int shared = core.rails[1].sense[0].pac_index;
	assert(core.rails[2].sense[0].pac_index == shared);
	assert(core.rails[0].sense[0].pac_index != shared);
	assert(core.rails[0].sense[1].pac_index != shared);
	assert(core.rails[2].sense[1].pac_index == shared);
	assert(mock_refreshes == 2);
	assert(sample_core_read(&core) == 0);
	assert(mock_reads == 2 && mock_temp_reads == 1 && core.degrees == 24.5f);
	assert(core.temp_next_read == mock_clock + 100000);
	assert(close_enough(core.cnow_fwrite[0], 1875.0));
	assert(close_enough(core.cnow_fwrite[1], 312.5));
	assert(close_enough(core.cnow_fwrite[2], 12500.0 / 30));

	mock_path_changes = 0;
	assert(sample_core_read(&core) == 0);
	assert(mock_path_changes == 1 && mock_reads == 4);
	assert(mock_temp_reads == 1 && core.degrees == 24.5f);

	/* A shared shunt changes both rails: one uses a hidden PAC via group2,
	 * while the one without group2 stays on its own PAC despite the group collision.
	 */
	assert(sample_toggle_range(&core, 0) == 0);
	assert(sample_core_read(&core) == 0);
	assert(core.num_active_pacs == 2 && mock_reads == 6 && mock_gpio_reads == 8);
	assert(close_enough(core.cnow_fwrite[0], 250.0));
	assert(close_enough(core.cnow_fwrite[1], 312.5));
	assert(close_enough(core.cnow_fwrite[2], 500.0));
	assert(core.stats[3].data_size == 0 && core.stats[4].data_size == 0);

	/* Slow enough I/O hides the refresh delay; no fixed per-frame sleep. */
	mock_sleep = 0;
	mock_io_us = 1200;
	assert(sample_core_read(&core) == 0 && mock_sleep == 0);
	assert(core.stats[0].data_size == 4);

	/* A recovered read failure still discards the frame, not its retry delay. */
	mock_read_fail = 1;
	assert(sample_core_read(&core) == 1);
	assert(mock_sleep == 1000 && core.stats[0].data_size == 4);
	assert(sample_core_read(&core) == 0 && core.stats[0].data_size == 5);
	mock_temp_fail = 1;
	mock_clock = core.temp_next_read;
	assert(sample_core_read(&core) < 0 && core.stats[0].data_size == 5);
	assert(mock_temp_reads == 2 && core.degrees == 24.5f);
	mock_temp_fail = 0;
	assert(sample_core_read(&core) == 0 && core.stats[0].data_size == 6);
	assert(mock_temp_reads == 3 && core.degrees == 25.5f);
	sample_core_free(&core);
}

static void test_sample_hidden_group_member(void)
{
	struct mapping mappings[] = {
		{"visible", power, "/mock-bus0/pac1934{group=1;sensor=1;addr=0x10;rsense1=10}", 1},
		{"hidden_member", power, "/mock-bus1/pac1934{group=2;sensor=2;addr=0x10;rsense1=20}", 0},
		{"hidden_unused", power, "/mock-bus0/pac1934{group=3;sensor=1;addr=0x11;rsense1=30}", 0},
		{0},
	};
	struct board_power_group groups[] = {{"total", "visible,hidden_member"}, {0}};
	struct board_info board = {.mappings = mappings, .power_groups = groups};
	struct options_setting setting = {.use_hwfilter = 1};
	struct server_client client = {0};
	struct sample_core core;
	FILE *file = tmpfile();

	mock_clock += 1000000;
	assert(file && sample_core_init(&core, &setting, &board, true) == 0);
	assert(core.num_active_pacs == 2 && core.num_active_rails == 2 && core.num_dump_rails == 1);
	core.range_control = 2;
	assert(sample_core_read(&core) == 0);
	assert(core.pnow_fwrite[1] != 0 && core.stats[2].data_size == 0);
	assert(close_enough(core.groups[0].sum, core.pnow_fwrite[0] + core.pnow_fwrite[1]));
	sample_dump_header(&core, file);
	rewind(file);
	expect_csv_line(file, "time(ms),visible voltage(V),visible current(mA),total Power(mW)\n");
	assert(fclose(file) == 0);
	assert(server_queue_data(&client, &core) == 0);
	assert(strstr(client.output.data, ";visible:") && !strstr(client.output.data, ";hidden_"));
	output_buffer_free(&client.output);
	sample_core_free(&core);
}

static void mock_range_currents(uint16_t sense[], double first, double second)
{
	/* Two bipolar channels per rail, with 10 and 100 mOhm shunts. */
	sense[0] = lround(first * 10 * 32768 / 100000);
	sense[1] = lround(first * 100 * 32768 / 100000);
	sense[2] = lround(second * 10 * 32768 / 100000);
	sense[3] = lround(second * 100 * 32768 / 100000);
}

static void test_sample_autorange(void)
{
	struct mapping mappings[] = {
		{"first", power, "/mock-bus0/pac1934{group=1;sensor=1;addr=0x10;rsense1=10;sensor2=2;rsense2=100}", 1},
		{"second", power, "/mock-bus0/pac1934{group=1;sensor=3;addr=0x10;rsense1=10;sensor2=4;rsense2=100}", 2},
		{"SR_first", gpio, "/mock-sr", 0},
		{"SR_second", gpio, "/mock-sr", 0},
		{"SRD_second", gpio, "/mock-srd", 0},
		{NULL, 0, NULL, 0},
	};
	struct board_info board = {.mappings = mappings};
	struct options_setting setting = {
		.autoranging = 1, .nodisplay = 1, .use_hwfilter = 1, .use_bipolar = 1,
	};
	struct sample_core core;
	uint16_t sense[MAX_PAC193X_CHANNELS] = {0};
	int reads;
	double count;

	mock_vsense = sense;
	mock_sr_level = mock_srd_level = 1;
	mock_gpio_writes = 0;
	mock_clock += 1000000;
	assert(sample_core_init(&core, &setting, &board, false) == 0);
	assert(core.num_range_pins == 2 && core.sr_level[0] == 1 && core.sr_level[1] == 1);
	core.range_control = 2; /* Presentation in uA must not affect decisions. */
	reads = mock_gpio_reads;

	/* A shared rail still in the dead band must block a switch to narrow. */
	mock_range_currents(sense, -700, 900);
	assert(sample_core_read(&core) == 0);
	assert(!core.reset_flag && mock_gpio_writes == 0 && mock_gpio_reads == reads);

	/* Once both fit the narrow range, flip each physical pin only once. */
	mock_range_currents(sense, -700, 700);
	sense[1] = 0; /* Distinguish the not-yet-active alternate from this frame. */
	assert(sample_core_read(&core) == 0);
	assert(core.reset_flag && mock_gpio_writes == 2 && mock_gpio_reads == reads + 2);
	assert(!mock_sr_level && !mock_srd_level && core.sr_level[0] == 1 && core.sr_level[1] == 1);
	assert(fabs(core.cnow_fwrite[0] + 700) < 1);
	assert(sample_toggle_range(&core, 0) == 0 && mock_gpio_writes == 2);

	/* Stay narrow in the dead band, and pick up the new range next frame. */
	mock_range_currents(sense, -900, 900);
	assert(sample_core_read(&core) == 0 && !core.reset_flag);
	assert(core.sr_level[0] == 0 && core.sr_level[1] == 0 && mock_gpio_writes == 2);
	reads = mock_gpio_reads;
	assert(sample_core_read(&core) == 0 && mock_gpio_reads == reads);

	/* Negative current approaching the narrow limit also widens the group. */
	mock_range_currents(sense, -980, 100);
	assert(sample_core_read(&core) == 0 && core.reset_flag);
	assert(mock_gpio_writes == 4 && mock_sr_level && mock_srd_level && core.sr_level[0] == 0);
	mock_range_currents(sense, -900, 900);
	assert(sample_core_read(&core) == 0 && !core.reset_flag);
	assert(core.sr_level[0] == 1 && core.sr_level[1] == 1 && mock_gpio_writes == 4);

	/* An unusable alternate on any member must block the shared switch. */
	core.rails[1].sense[1].rsense = 0;
	mock_range_currents(sense, -700, 700);
	assert(sample_core_read(&core) == 0 && !core.reset_flag && mock_gpio_writes == 4);
	core.rails[1].sense[1].rsense = 100;
	count = core.stats[0].data_size;
	mock_gpio_read_status = -1;
	assert(sample_core_read(&core) < 0 && core.stats[0].data_size == count && mock_gpio_writes == 4);
	mock_gpio_read_status = 0;
	mock_gpio_write_status = -1;
	assert(sample_core_read(&core) < 0 && core.stats[0].data_size == count && mock_gpio_writes == 4);
	mock_gpio_write_status = 0;
	sample_core_free(&core);

	/* Do not switch a shared GPIO based only on the visible rail. */
	mappings[1].initinfo = 0;
	mock_clock += 1000000;
	assert(sample_core_init(&core, &setting, &board, false) == 0);
	assert(sample_core_read(&core) == 0 && !core.reset_flag && mock_gpio_writes == 4);
	sample_core_free(&core);

	setting.rangefixed = 1;
	mock_clock += 1000000;
	assert(sample_core_init(&core, &setting, &board, false) == 0);
	assert(!core.num_range_pins && mock_gpio_writes == 5); /* The fixed GPIO setup. */
	assert(sample_core_read(&core) == 0 && !core.reset_flag && mock_gpio_writes == 5);
	sample_core_free(&core);
	mock_vsense = NULL;
}

static void test_sample_independent_range_switch(void)
{
	struct mapping mappings[] = {
		{"first", power, "/mock-bus0/pac1934{group=1;sensor=1;addr=0x10;rsense1=10;sensor2=2;rsense2=100}", 1},
		{"second", power, "/mock-bus0/pac1934{group=1;sensor=3;addr=0x10;rsense1=10;sensor2=4;rsense2=100}", 2},
		{"SR_first", gpio, "/mock-sr", 0},
		{"SR_second", gpio, "/mock-srd", 0},
		{0},
	};
	struct board_info board = {.mappings = mappings};
	struct options_setting setting = {
		.autoranging = 1, .use_hwfilter = 1, .use_bipolar = 1,
	};
	struct sample_core core;
	uint16_t sense[MAX_PAC193X_CHANNELS];

	mock_vsense = sense;
	mock_sr_level = mock_srd_level = 1;
	mock_gpio_writes = 0;
	mock_clock += 1000000;
	assert(sample_core_init(&core, &setting, &board, false) == 0);

	mock_range_currents(sense, 700, 900);
	assert(sample_core_read(&core) == 0 && core.reset_flag);
	assert(mock_gpio_writes == 1 && !mock_sr_level && mock_srd_level);
	assert(sample_toggle_range(&core, 0) == 0 && mock_gpio_writes == 1);
	assert(sample_toggle_range(&core, 1) == 0 && mock_gpio_writes == 2);
	assert(!mock_sr_level && !mock_srd_level && core.sr_level[0] == 1 && core.sr_level[1] == 1);

	mock_range_currents(sense, 900, 900);
	assert(sample_core_read(&core) == 0 && !core.reset_flag);
	assert(core.sr_level[0] == 0 && core.sr_level[1] == 0);
	assert(sample_toggle_range(&core, 0) == 0 && mock_gpio_writes == 3);
	sample_core_free(&core);
	mock_vsense = NULL;
}

static void test_redirected_help(void)
{
	FILE *output = tmpfile();
	char line[256];
	int status;
	pid_t child;

	assert(output && fflush(stdout) == 0);
	child = fork();
	assert(child >= 0);
	if (!child) {
		char *args[] = {"bcu", "-h", NULL};

		assert(dup2(fileno(output), STDOUT_FILENO) == STDOUT_FILENO);
		_exit(bcu_cli_main(2, args));
	}
	assert(waitpid(child, &status, 0) == child);
	assert(WIFEXITED(status) && WEXITSTATUS(status) == 0);
	rewind(output);
	assert(fgets(line, sizeof(line), output) && !strncmp(line, "version ", 8));
	assert(fgets(line, sizeof(line), output) && !strcmp(line, "Usage:\n"));
	while (fgets(line, sizeof(line), output)) {
		assert(!strchr(line, '\x1b'));
	}
	assert(!ferror(output) && fclose(output) == 0);
}

static void test_invalid_command(int argc, char **argv)
{
	FILE *output = tmpfile();
	char line[128], expected[128];
	int status;
	pid_t child;

	assert(output && fflush(NULL) == 0);
	child = fork();
	assert(child >= 0);
	if (!child) {
		int result;

		assert(dup2(fileno(output), STDERR_FILENO) == STDERR_FILENO);
		assert(dup2(fileno(output), STDOUT_FILENO) == STDOUT_FILENO);
		mock_build_fails = 1;
		mock_build_calls = mock_device_lists = 0;
		result = bcu_cli_main(argc, argv);
		assert(mock_build_calls == 0 && mock_device_lists == 0);
		_exit(result);
	}
	assert(waitpid(child, &status, 0) == child);
	assert(WIFEXITED(status) && WEXITSTATUS(status) == EXIT_FAILURE);
	rewind(output);
	assert(fgets(line, sizeof(line), output) && !strncmp(line, "version ", 8));
	snprintf(expected, sizeof(expected), "Invalid command: %s\n", argv[1]);
	assert(fgets(line, sizeof(line), output) && !strcmp(line, expected));
	assert(fclose(output) == 0);
}

static void test_config_free_queries(void)
{
	struct {
		char *args[5];
		int list_mode;
		int close_channel_b;
	} queries[] = {
		{{"bcu", "version", "-board=s32n79rdb", NULL}, -1, 0},
		{{"bcu", "lsboard", "-board=s32n79rdb", NULL}, -1, 0},
		{{"bcu", "lsgpio", "-board=s32n79rdb", NULL}, -1, 0},
		{{"bcu", "lsbootmode", "-board=s32n79rdb", NULL}, -1, 0},
		{{"bcu", "lsftdi", "-board=s32n79rdb", NULL}, LIST_DEVICE_MODE_PRINT, 0},
		{{"bcu", "lsftdi", "-auto", NULL}, LIST_DEVICE_MODE_OUTPUT, 0},
		{{"bcu", "lsftdi", "-auto", "-restore", NULL}, LIST_DEVICE_MODE_OUTPUT, 1},
		{{"bcu", "lsftdi", "-auto", "-board=imx8dxlevk", NULL}, LIST_DEVICE_MODE_OUTPUT, 1},
	};
	char home[] = "bcu-query-XXXXXX";
	char config[sizeof(home) + sizeof("/bcu_config.yaml")];
	FILE *output = tmpfile();

	assert(output && fflush(NULL) == 0 && mkdtemp(home));
	snprintf(config, sizeof(config), "%s/bcu_config.yaml", home);
	for (int state = 0; state < 3; state++) {
		if (state == 2) {
			FILE *file = fopen(config, "w");

			assert(file && fputs("invalid: [\n", file) >= 0 && fclose(file) == 0);
		}
		for (size_t index = 0; index < sizeof(queries) / sizeof(queries[0]); index++) {
			int status;
			pid_t child = fork();

			assert(child >= 0);
			if (!child) {
				char **args = queries[index].args;
				int argc = 0;

				assert(dup2(fileno(output), STDOUT_FILENO) == STDOUT_FILENO);
				assert((state ? setenv("HOME", home, 1) : unsetenv("HOME")) == 0);
				mock_build_calls = mock_device_lists = 0;
				mock_close_channel_b = -1;
				mock_list_mode = queries[index].list_mode;
				mock_id_count = mock_list_mode == LIST_DEVICE_MODE_OUTPUT ? 2 : 0;
				mock_id_matches[0] = 0;
				mock_id_matches[1] = 1;
				mock_id_identity = get_board("imx943evk19b1")->eeprom_data;
				while (args[argc])
					argc++;
				status = bcu_cli_main(argc, args);
				assert(mock_device_lists == (mock_list_mode >= 0));
				assert((mock_build_calls > 0) == (mock_list_mode == LIST_DEVICE_MODE_OUTPUT));
				terminateBCU();
				assert(mock_close_channel_b == queries[index].close_channel_b);
				_exit(status);
			}
			assert(waitpid(child, &status, 0) == child);
			assert(WIFEXITED(status) && WEXITSTATUS(status) == EXIT_SUCCESS);
		}
		if (state < 2)
			assert(access(config, F_OK) < 0 && errno == ENOENT);
	}
	assert(fclose(output) == 0 && unlink(config) == 0 && rmdir(home) == 0);
}

static void test_ambiguous_ftdi_command(void)
{
	FILE *output = tmpfile();
	char line[128];
	int status;
	pid_t child;

	assert(output && fflush(NULL) == 0);
	child = fork();
	assert(child >= 0);
	if (!child) {
		char *args[] = {"bcu", "monitor", "-board=imx943evk19b1", NULL};
		int result;

		assert(dup2(fileno(output), STDERR_FILENO) == STDERR_FILENO);
		assert(dup2(fileno(output), STDOUT_FILENO) == STDOUT_FILENO);
		mock_id_count = 2;
		mock_build_fails = 1;
		mock_build_calls = mock_device_lists = 0;
		result = bcu_cli_main(3, args);
		assert(mock_device_lists == 1 && mock_build_calls == 0);
		_exit(result);
	}
	assert(waitpid(child, &status, 0) == child);
	assert(WIFEXITED(status) && WEXITSTATUS(status) == EXIT_FAILURE);
	rewind(output);
	assert(fgets(line, sizeof(line), output) && !strncmp(line, "version ", 8));
	assert(fgets(line, sizeof(line), output));
	assert(!strcmp(line, "board model is imx943evk19b1\n"));
	assert(fgets(line, sizeof(line), output));
	assert(!strcmp(line, "Multiple FTDI boards found; specify -id= or use -auto.\n"));
	assert(!fgets(line, sizeof(line), output) && feof(output));
	assert(fclose(output) == 0);
}

static void test_monitor_terminal_restore(int signo)
{
	int master = posix_openpt(O_RDWR | O_NOCTTY);
	int ready[2], slave, status;
	struct termios term;
	const char *tty;
	pid_t child;
	char byte;

	assert(master >= 0 && grantpt(master) == 0 && unlockpt(master) == 0);
	tty = ptsname(master);
	assert(tty);
	slave = open(tty, O_RDWR | O_NOCTTY);
	assert(slave >= 0 && tcgetattr(slave, &term) == 0);
	term.c_lflag |= ICANON;
	assert(tcsetattr(slave, TCSANOW, &term) == 0 && pipe(ready) == 0);
	child = fork();
	assert(child >= 0);
	if (!child) {
		assert(close(ready[0]) == 0 && dup2(slave, STDIN_FILENO) == STDIN_FILENO);
		assert(signal(signo, SIG_DFL) != SIG_ERR);
		alarm(3);
		monitor_terminal_enter();
		assert(tcgetattr(STDIN_FILENO, &term) == 0 && !(term.c_lflag & ICANON));
		assert(write(ready[1], "x", 1) == 1);
		for (;;) {
			pause();
		}
	}
	assert(close(ready[1]) == 0 && read(ready[0], &byte, 1) == 1);
	assert(kill(child, signo) == 0 && waitpid(child, &status, 0) == child);
	assert(WIFSIGNALED(status) && WTERMSIG(status) == signo);
	assert(tcgetattr(slave, &term) == 0 && (term.c_lflag & ICANON));
	assert(close(ready[0]) == 0 && close(slave) == 0 && close(master) == 0);
}

void test_i2c_transactions(void);
void test_port_open(void);

int main(void)
{
	char *upgrade[] = {"bcu", "upgrade", "-board=imx8ulpevk9", "-id=1-2.1", NULL};
	char *uuu[] = {"bcu", "uuu", "-auto", NULL};

	setbuf(stdin, NULL);
	assert(load_board_data() == 0);
	test_redirected_help();
	test_invalid_command(4, upgrade);
	test_invalid_command(3, uuu);
	test_config_free_queries();
	test_ambiguous_ftdi_command();
	test_board_lookup();
	test_mapping_path_replacement();
	test_options_defaults();
	test_option_string_bounds();
	test_optional_board_eeprom();
	test_board_identity_validation();
	test_auto_board_selection();
	test_auto_board_at24_probe();
	test_lsftdi_auto();
	test_parameter_strings();
	test_chip_specification_lookup();
	test_device_path_reuse();
	test_device_path_types();
	test_custom_boot_config();
	test_boot_config_lookup();
	test_boot_numeric_options();
	test_timing_options();
	test_ptc_temperature_option();
	test_boot_request_limits();
	test_monitor_boot_input();
	test_monitor_reset_options();
	test_monitor_terminal_restore(SIGTERM);
	test_monitor_terminal_restore(SIGPIPE);
	test_boot_eeprom_errors();
	test_initialize_sparse_gpio_groups();
	test_boot_gpio_raw_read();
	test_command_errors();
	test_eeprom_default_overrides();
	test_pulse_errors();
	test_reset_boot_switch();
	test_onoff_without_remote_enable();
	test_monitor_without_board_controls();
	test_monitor_dump_close_failure();
	test_monitor_layout();
	test_exit_pin_name_bounds();
	test_group_member_mapping_index();
	test_version_compare();
	test_board_table();
	test_val_board_11_config();
	test_config_missing_board();
	test_config_validation();
	test_rail_range();
	test_rail_stats();
	test_sample_extrema_reset();
	test_sample_plan_on_all_boards();
	test_sample_alternate_group_validation();
	test_sample_csv();
	test_sample_capture();
	test_sample_hidden_group_member();
	test_sample_autorange();
	test_sample_independent_range_switch();
	test_i2c_transactions();
	test_port_open();
	puts("All regression tests passed.");
	return 0;
}
