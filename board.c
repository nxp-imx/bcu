/*
* Copyright 2019-2021, 2026 NXP.
*
* Redistribution and use in source and binary forms, with or without modification,
* are permitted provided that the following conditions are met:
*
* Redistributions of source code must retain the above copyright notice, this
* list of conditions and the following disclaimer.
*
* Redistributions in binary form must reproduce the above copyright notice, this
* list of conditions and the following disclaimer in the documentation and/or
* other materials provided with the distribution.
*
* Neither the name of the NXP Semiconductor nor the names of its
* contributors may be used to endorse or promote products derived from this
* software without specific prior written permission.
*
* THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
* AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
* IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
* ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE
* LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
* CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
* SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
* INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
* CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
* ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
* POSSIBILITY OF SUCH DAMAGE.
*
*/
#ifdef _WIN32
#define _CRT_SECURE_NO_WARNINGS //in order to use strcpy without error
#include <windows.h>
#endif
#include<stdio.h>
#include<stdlib.h>
#include<string.h>
#include<ctype.h>

#include "board.h"

int have_gpio(char* gpio_name, struct board_info* board)
{
	int i = 0;
	while (board->mappings[i].name != NULL)
	{
		if (strcmp(gpio_name, board->mappings[i].name) == 0)
		{
			return 0;
		}
		i++;
	}
	return -1;
}

struct board_info* get_board(char* board_name)
{
	int findflag = 0;
	char board_tmp[30] = "";
	size_t length = strlen(board_name);

	if (length == 0)
	{
		printf("\nmissing option <-board=>\n");
		printf("\nOr use option <-auto> to find the board automatically\n");
		printf("NOTE: if other boards are also connected to the same host, <-auto> may break its ttyUSB function temporarily.\n\n");
		return NULL;
	}

	for (int i = 0; i < num_of_boards; i++)
	{
		if (strcmp(board_name, board_list[i].name) == 0)//board found
		{
			return &board_list[i];
		}
	}
	printf("board model %s is not supported", board_name);

	if (length >= sizeof(board_tmp))
	{
		length = sizeof(board_tmp) - 1;
	}
	memcpy(board_tmp, board_name, length);
	for (; length > 0; length--)
	{
		board_tmp[length] = '\0';
		for (int i = 0; i < num_of_boards; i++)
		{
			if (strstr(board_list[i].name, board_tmp) != NULL)
			{
				if (!findflag)
				{
					findflag = 1;
					printf(", do you mean:\n\n\t");
				}
				printf("%s ", board_list[i].name);
			}
		}
		if (findflag)
			break;
	}
	printf("\n");

	return NULL;
}

struct board_info* get_board_by_id(int id)
{
	if (id >= num_of_boards)
		return NULL;

	return &board_list[id];
}

int get_board_numer(void)
{
	return num_of_boards;
}

int get_item_location(char* item_name, struct board_info* board)
{
	int i = 0;
	while (board->mappings[i].name != NULL)
	{
		if (strcmp(item_name, board->mappings[i].name) == 0)
		{
			return i;
		}
		i++;
	}
	//printf("path not found\n");
	return -1;
}

int get_path(char* path, char* item_name, struct board_info* board)
{
	int i = 0;
	while (board->mappings[i].name != NULL)
	{
		if (strcmp(item_name, board->mappings[i].name) == 0)
		{
			strcpy(path, board->mappings[i].path);
			return i;
		}
		i++;
	}
	//printf("path not found\n");
	return -1;
}

int set_path(char* path, char* item_name, struct board_info* board)
{
	size_t length;
	char *replacement;
	int index;

	if (!path || !item_name || !board || !board->mappings)
		return -1;
	length = strlen(path);
	if (length >= MAX_PATH_LENGTH)
		return -1;
	index = get_item_location(item_name, board);
	if (index < 0)
		return -1;

	replacement = malloc(length + 1);
	if (!replacement)
		return -1;
	memcpy(replacement, path, length + 1);
	free(board->mappings[index].path);
	board->mappings[index].path = replacement;
	return 0;
}

int get_gpio_info_by_initid(char* gpio_name, char* path, int initid, struct board_info* board)
{
	int i = 0;
	while (board->mappings[i].name != NULL)
	{
		if (board->mappings[i].type == gpio && (board->mappings[i].initinfo >> 4) == initid)
		{
			strcpy(gpio_name, board->mappings[i].name);
			strcpy(path, board->mappings[i].path);
			return (board->mappings[i].initinfo) & 0x0F;
		}
		i++;
	}

	return -1;
}

int get_power_index_by_showid(int showid, struct board_info* board)
{
	int i = 0;
	while (board->mappings[i].name != NULL)
	{
		if (board->mappings[i].type == power && board->mappings[i].initinfo == showid)
		{
			return i;
		}
		i++;
	}

	return -1;
}

/*
 * get the maximum length of the power related variable name
 */
int get_max_power_name_length(struct board_info* board)
{
	size_t max = 0;
	int i = 0;
	while (board->mappings[i].name != NULL)
	{
		if (board->mappings[i].type == power && strlen(board->mappings[i].name) > max)
		{
			max = (int)strlen(board->mappings[i].name);
		}
		i++;
	}
	return max;
}

int get_boot_mode_offset(unsigned char boot_mode_pin_bitmask)
{
	int offset = 0;
	unsigned char hex = boot_mode_pin_bitmask;

	if (!hex)
		return -1;
	while (hex % 2 == 0)
	{
		offset++;
		hex = hex >> 1;
	}
	return offset;
}

char* get_boot_mode_name_from_hex(struct board_info* board, int boot_mode_hex)
{
	int i = 0;

	while (board->boot_modes[i].name != NULL)
	{
		if (board->boot_modes[i].boot_mode_hex == boot_mode_hex)
		{
			return board->boot_modes[i].name;
		}
		i++;
	}
	return NULL;
}

char* get_boot_config_name_from_hex(struct board_info* board, int *boot_config_hex, int boot_mode_hex)
{
	if (!board || !board->boot_modes || !board->boot_configs ||
	    board->boot_cfg_byte_num > MAX_BOOT_CONFIG_BYTE ||
	    (board->boot_cfg_byte_num && !boot_config_hex))
		return NULL;

	for (size_t i = 0; board->boot_modes[i].name && board->boot_configs[i].name; i++) {
		const struct boot_config *config = &board->boot_configs[i];
		unsigned int j;

		if (board->boot_modes[i].boot_mode_hex != boot_mode_hex ||
		    strcmp(board->boot_modes[i].name, config->name))
			continue;
		for (j = 0; j < board->boot_cfg_byte_num; j++) {
			if (config->boot_config_hex[j] != boot_config_hex[j])
				break;
		}
		if (j == board->boot_cfg_byte_num)
			return config->name;
	}
	return NULL;
}

enum mapping_type get_mapping_type(char* mapping_name, struct board_info* board)
{
	int i = 0;
	while (board->mappings[i].name != NULL)
	{
		if (strcmp(board->mappings[i].name, mapping_name) == 0)
		{
			return board->mappings[i].type;
		}
		i++;
	}
	return invalid_mapping;
}
