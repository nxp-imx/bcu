// SPDX-License-Identifier: BSD-3-Clause
/* Include the CLI to exercise internal helpers without exporting test APIs. */
#define main bcu_cli_main
#include "../bcu.c"
#undef main

#include <assert.h>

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

int main(void)
{
	test_board_lookup();
	test_option_string_bounds();
	puts("All regression tests passed.");
	return 0;
}
