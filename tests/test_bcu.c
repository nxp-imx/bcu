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

int main(void)
{
	test_board_lookup();
	puts("All regression tests passed.");
	return 0;
}
