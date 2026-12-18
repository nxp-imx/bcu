// SPDX-License-Identifier: BSD-3-Clause
/* Include the CLI to exercise internal helpers without exporting test APIs. */
#define main bcu_cli_main
#define build_device_linkedlist_forward test_build_device_linkedlist_forward
#define free_device_linkedlist_backward test_free_device_linkedlist_backward
#define ft4232h_i2c_remove_all test_ft4232h_i2c_remove_all
#define bcu_eeprom_checkboard test_bcu_eeprom_checkboard
#include "../bcu.c"
#undef main
#undef build_device_linkedlist_forward
#undef free_device_linkedlist_backward
#undef ft4232h_i2c_remove_all
#undef bcu_eeprom_checkboard

#include <assert.h>

static struct eeprom_device mock_eeprom;
static int mock_build_fails;
static int mock_build_calls;
static int mock_probe_status;

void *test_build_device_linkedlist_forward(void **head, char *path)
{
	(void)path;
	mock_build_calls++;
	*head = mock_build_fails ? NULL : &mock_eeprom;
	return *head;
}

void test_free_device_linkedlist_backward(struct device *device)
{
	assert(device == NULL || device == (struct device *)&mock_eeprom);
}

void test_ft4232h_i2c_remove_all(int enable_handler)
{
	(void)enable_handler;
}

int test_bcu_eeprom_checkboard(struct eeprom_device *device,
			     struct ftdi_eeprom_user_area *data)
{
	assert(device == &mock_eeprom);
	assert(data != NULL);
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
	set_options_default(&setting);
	strcpy(setting.board, "imx943obx");
	GV_LOCATION_ID[0] = '\0';
	if (board_id)
	{
		return parse_board_id_options(3, argv, &setting);
	}
	return parse_options(argv[1], 3, argv, &setting);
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
	int statuses[] = {0, -1, -10, -11};

	mock_build_calls = 0;
	assert(check_board_eeprom(get_board("imx93qsb"), 1) == 0);
	assert(check_board_eeprom(get_board("imx8ulpwatchuwb"), 1) == 0);
	assert(check_board_eeprom(get_board("imx93qsb"), 0) == -1);
	assert(mock_build_calls == 0);
	for (size_t i = 0; i < sizeof(statuses) / sizeof(statuses[0]); i++)
	{
		mock_probe_status = statuses[i];
		assert(check_board_eeprom(&board, 1) == statuses[i]);
		assert(check_board_eeprom(&board, 0) == (statuses[i] ? -1 : 0));
	}
	mock_build_fails = 1;
	assert(check_board_eeprom(&board, 1) == -2);
	assert(check_board_eeprom(&board, 0) == -2);
	mock_build_fails = 0;
}

static void test_parameter_strings(void)
{
	const char *invalid[] = {
		"x{addr}", "x{addr;foo=7}", "x{addr=7", "x{addr=;}",
		"x{other_addr=7;}", "x{addr2=7;}", "", NULL,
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

static void test_custom_boot_config(void)
{
	struct options_setting setting = {0};
	char value[] = "0x10,0x20";
	char *argv_missing[] = {"bcu", "set_boot_mode", "custom", NULL};
	char *argv_value[] = {"bcu", "set_boot_mode", "custom", value, NULL};

	set_options_default(&setting);
	strcpy(setting.board, "s32n79rdb");
	assert(parse_options("set_boot_mode", 3, argv_missing, &setting) == -1);

	set_options_default(&setting);
	strcpy(setting.board, "s32n79rdb");
	assert(parse_options("set_boot_mode", 4, argv_value, &setting) == 0);
	assert(setting.boot_config_hex_size == 2);
	assert(setting.boot_config_hex[0] == 0x10);
	assert(setting.boot_config_hex[1] == 0x20);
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

	assert(parse_groups(groups, &board) == 1);
	assert(groups[0].num_of_members == 1);
	assert(groups[0].member_index[0] == 2);
}

static void test_version_compare(void)
{
	char long_version[64];
	const char *versions[][3] = {
		{"1.1.132", "1.1.134", "-1"},
		{"1.1.132-2-g9c58a7b", "1.1.132", "0"},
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
	char path[MAX_PATH_LENGTH];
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
	assert(get_boot_mode_offset(0x38) == 3);
	assert(get_boot_mode_offset(0x80) == 7);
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

int main(void)
{
	assert(load_board_data() == 0);
	test_board_lookup();
	test_option_string_bounds();
	test_optional_board_eeprom();
	test_parameter_strings();
	test_chip_specification_lookup();
	test_custom_boot_config();
	test_group_member_mapping_index();
	test_version_compare();
	test_board_table();
	test_rail_range();
	test_rail_stats();
	puts("All regression tests passed.");
	return 0;
}
