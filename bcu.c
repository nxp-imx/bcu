/*
* Copyright 2019-2026 NXP.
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
#include <winsock2.h>
#include <ws2tcpip.h> // must be included before <windows.h>
#include <windows.h>
#include <processthreadsapi.h>
#endif

#if defined(linux) || defined(__APPLE__)
#include <unistd.h>
#include <sys/ioctl.h>
#include "ftdi.h"
#endif

//common library for both OS
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <signal.h>
#include <ctype.h>
#include <math.h>
#include <limits.h>
#include <stdlib.h>
#include <stdarg.h>

#include "port.h"
#include "bcu_parser.h"
#include "chip.h"
#include "board.h"
#include "bcu_yaml.h"
#include "bcu_ftdi_eeprom.h"

#define DONT_RESET	0
#define RESET_NOW	1
#define INIT_WITHOUT_BOOTMODE	2
#define DONT_INIT	0
#define INIT_NOW	1
#define LSBOOTMODE_NSHOWID	0
#define LSBOOTMODE_SHOWID	1
#define GET_COLUMN	0
#define GET_ROW		1
#define DISPLAY_WIDTH_MODE_1	70
#define DISPLAY_WIDTH_MODE_2	84
#define DISPLAY_WIDTH_MODE_3	99
#define DISPLAY_WIDTH_MODE_4	111
#define DISPLAY_WIDTH_MODE_5	138

extern int num_of_boards;
extern struct board_info board_list[];

int GV_MONITOR_TERMINATED = 0;
static int enable_exit_handler = 0;

char* g_vt_red = (char*)"\x1B[0;91m";
char* g_vt_dark_red = (char*)"\x1B[2;91m";
char* g_vt_green = (char*)"\x1B[92m";
char* g_vt_yellow = (char*)"\x1B[93m";
char* g_vt_kcyn = (char*)"\x1B[36m";
char* g_vt_white = (char*)"\x1B[97m";
char* g_vt_magenta = (char*)"\x1B[35m";
char* g_vt_blue = (char*)"\x1B[34m";
#ifdef _WIN32
char* g_vt_back_enable = (char*)"\x1B[4m";
char* g_vt_back_default = (char*)"\x1B[24m";
#endif
#if defined(linux) || defined(__APPLE__)
char* g_vt_back_enable = (char*)"\x1B[100m";
char* g_vt_back_default = (char*)"\x1B[49m";
#endif
char* g_vt_default = (char*)"\x1B[0m";
char* g_vt_clear = (char*)"\x1B[2J";
char* g_vt_clear_remain = (char*)"\x1B[0J";
char* g_vt_clear_line = (char*)"\x1B[K";
char* g_vt_return_last_line = (char*)"\x1B[1A";
char* g_vt_home = (char*)"\x1B[H";

void clean_vt_color()
{
	g_vt_red = (char*)"";
	g_vt_green = g_vt_red;
	g_vt_yellow = g_vt_red;
	g_vt_kcyn = g_vt_red;
	g_vt_white = g_vt_red;
	g_vt_magenta = g_vt_red;
	g_vt_blue = g_vt_red;
	g_vt_back_enable = g_vt_red;
	g_vt_back_default = g_vt_red;
	g_vt_default = g_vt_red;
	g_vt_clear = (char*)"\n";
	g_vt_clear_remain = (char*)"\n";
	g_vt_clear_line = (char*)"\n";
	g_vt_home = (char*)"\n";
}

static void print_version()
{
	printf("version %s\n", GIT_VERSION);
}

static void print_help(char* cmd)
{
	if (cmd == NULL) {
		printf("%s\n", "Usage:");
		printf("%s\n\n", "bcu command [-options]");
		printf("%s\n", "list of available commands:");
		printf("	%s%-60s%s%s\n", g_vt_default, "reset  [BOOTMODE_NAME] [-hold=] [-board=/-auto] [-id=]", g_vt_green, "reset the board, and then boot from BOOTMODE_NAME");
		printf("	%s%-60s%s%s\n", g_vt_default, "       [-boothex=] [-bootbin=] [-keep]", g_vt_green, "or the boot mode value set by [-boothex=] [-bootbin=]");
		printf("	%s%-60s%s%s\n", g_vt_default, "onoff  [-hold=] [-board=/-auto] [-id=] [-keep]", g_vt_green, "press the ON/OFF button once for -hold= time(ms)");
		printf("	%s%-60s%s%s\n", g_vt_default, "init   [BOOTMODE_NAME] [-board=/-auto] [-id=]", g_vt_green, "enable the remote control with a boot mode");
		printf("	%s%-60s%s%s\n", g_vt_default, "deinit [BOOTMODE_NAME] [-board=/-auto] [-id=]", g_vt_green, "disable the remote control");
		printf("\n");
		printf("	%s%-60s%s%s\n", g_vt_default, "monitor [-board=/-auto] [-id=]", g_vt_green, "monitor power consumption");
		printf("	%s%-60s%s%s\n", g_vt_default, "        [-dump/-dump=] [-nodisplay] [-pmt] [-stats]", g_vt_green, "");
		printf("	%s%-60s%s%s\n", g_vt_default, "        [-hz=] [-rms]", g_vt_green, "");
		printf("	%s%-60s%s%s\n", g_vt_default, "        [-hwfilter] [-unipolar]", g_vt_green, "");
		printf("	%s%-60s%s%s\n", g_vt_default, "        [-temp]", g_vt_green, "");
		printf("	%s%-60s%s%s\n", g_vt_default, "        [-autoranging]", g_vt_green, "");
		printf("\n");
		printf("	%s%-60s%s%s\n", g_vt_default, "server  [-board=/-auto] [-id=]", g_vt_green, "monitor power consumption");
		printf("	%s%-60s%s%s\n", g_vt_default, "        [-hwfilter] [-unipolar]", g_vt_green, "");
		printf("\n");
		printf("	%s%-60s%s%s\n", g_vt_default, "eeprom  [-w] [-r] [-erase]", g_vt_green, "EEPROM read and program");
		printf("	%s%-60s%s%s\n", g_vt_default, "        [-wsn=] [-brev=] [-srev=]", g_vt_green, "");
		printf("	%s%-60s%s%s\n", g_vt_default, "        [-w_ftdi_sn=] ", g_vt_green, "Change serial_no (max. 6 hexadecimal chars). Visible after USB replug.");
		printf("\n");
		printf("	%s%-60s%s%s\n", g_vt_default, "ptc_set_target  [-ptc_temp] [-ptc_onoff] [-ptc_sensor]", g_vt_green, "Set PTC target temperature and control");
		printf("	%s%-60s%s%s\n", g_vt_default, "                [-board=/-auto] [-id=]", g_vt_green, "");
		printf("	%s%-60s%s%s\n", g_vt_default, "ptc_set_curr_temp  [-ptc_temp] [-board=/-auto] [-id=]", g_vt_green, "Set current PTC temperature if sensor chosen is 0");
		printf("	%s%-60s%s%s\n", g_vt_default, "ptc_get_temp [-board=/-auto] [-id=]", g_vt_green, "Get current PTC temperature");
		printf("	%s%-60s%s%s\n", g_vt_default, "ptc_get_is_stable [-board=/-auto] [-id=]", g_vt_green, "Get if PTC temperature is stable");
		printf("	%s%-60s%s%s\n", g_vt_default, "ptc_get_is_enable [-board=/-auto] [-id=]", g_vt_green, "Get if PTC is enabled");
		printf("\n");
		printf("	%s%-60s%s%s\n", g_vt_default, "temp    [-board=/-auto] [-id=]", g_vt_green, "Get temperature value");
		printf("	%s%-60s%s%s\n", g_vt_default, "get_level [GPIO_NAME] [-board=/-auto] [-id=]", g_vt_green, "get level state of pin GPIO_NAME");
		printf("	%s%-60s%s%s\n", g_vt_default, "set_gpio [GPIO_NAME] [1/0] [-board=/-auto] [-id=]", g_vt_green, "set pin GPIO_NAME to be high(1) or low(0)");
		printf("	%s%-60s%s%s\n", g_vt_default, "set_boot_mode [BOOTMODE_NAME] [-board=/-auto] [-id=]", g_vt_green, "set BOOTMODE_NAME as boot mode");
		printf("	%s%-60s%s%s\n", g_vt_default, "              [-boothex=] [-bootbin=]", g_vt_green, "");
		printf("	%s%-60s%s%s\n", g_vt_default, "              [-cfg_addr=]", g_vt_green, "set start address to write from in RCON EEPROM (if target supports it)");
		printf("	%s%-60s%s%s\n", g_vt_default, "get_boot_mode [-board=/-auto] [-id=]", g_vt_green, "read the boot mode set by BCU before");
		printf("\n");
		printf("	%s%-60s%s%s\n", g_vt_default, "lsftdi", g_vt_green, "list all boards connected by ftdi device");
		printf("	%s%-60s%s%s\n", g_vt_default, "lsboard", g_vt_green, "list all supported board models");
		printf("	%s%-60s%s%s\n", g_vt_default, "lsbootmode [-board=/-auto]", g_vt_green, "show a list of available BOOTMODE_NAME of a board");
		printf("	%s%-60s%s%s\n", g_vt_default, "lsgpio     [-board=/-auto]", g_vt_green, "show a list of available GPIO_NAME of a board");
		printf("\n");
		printf("	%s%-60s%s%s\n", g_vt_default, "version", g_vt_green, "print version number");
		printf("	%s%-60s%s%s%s\n", g_vt_default, "-h,  help", g_vt_green, "show command details", g_vt_default);
		printf("	%s%-60s%s%s%s\n", g_vt_default, "-cp, conf_path", g_vt_green, "show config file path", g_vt_default);
		// printf("	%s%-60s%s%s%s\n", g_vt_default, "help [COMMAND_NAME]", g_vt_green, "show details and options of COMMAND_NAME", g_vt_default);

#if defined(__linux__) || defined(__APPLE__)
		printf("%s", g_vt_kcyn);
		printf("\n***please remember to run BCU with sudo or config the udev rules%s\n\n\n", g_vt_default);
#endif
	}
	else
	{
		printf("not yet added the detail explanation of each command\n");
	}
}

static void lsgpio(struct options_setting* setting)
{
	setting->no_release_pins = 1;
	struct board_info* board = get_board(setting->board);
	if (board == NULL)
		return;
	int i = 0;
	printf("\navailable gpio:\n\n");
	while (board->mappings[i].name != NULL)
	{
		if (board->mappings[i].type == gpio)
		{
			printf("	%s\n", board->mappings[i].name);
		}
		i++;
	}
}

static void lsboard(struct options_setting* setting)
{
	setting->no_release_pins = 1;
	printf("\nlist of supported board model:\n\n");
	for (int i = 0; i < num_of_boards; i++)
	{
		if (strcmp(setting->board, board_list[i].name) == 0)
		{
			printf("%s", g_vt_green);
		}
		printf("	%s", board_list[i].name);
		if (strcmp(setting->board, board_list[i].name) == 0)
		{
			printf(" (default)");
		}
		printf("%s\n", g_vt_default);
	}
	return;
}

static int lsbootmode(struct options_setting* setting, int show_id)
{
	struct board_info* board = get_board(setting->board);
	if (board == NULL)
		return -1;
	int i = 0;
	printf("\navailable boot mode:\n\n");
	while (board->boot_modes[i].name != NULL)
	{
		if (show_id)
			printf("%d	%s\n", i, board->boot_modes[i].name);
		else
			printf("	%s\n", board->boot_modes[i].name);
		i++;
	}

	return i;
}

struct gpio_device* get_gpio(char* gpio_name, struct board_info* board)
{
	char path[MAX_PATH_LENGTH];
	void* head = NULL;
	void* end_point;
	struct gpio_device* gpio = NULL;

	if (get_path(path, gpio_name, board) == -1)
		return NULL;
	end_point = build_device_linkedlist_forward(&head, path);
	if (end_point == NULL)
	{
		printf("get_gpio: error building device linked list\n");
		return NULL;
	}
	gpio = end_point;

	return gpio;
}

int get_gpio_id(char* gpio_name, struct board_info* board)
{
	int id = 0;
	char path[MAX_PATH_LENGTH];

	id = get_path(path, gpio_name, board);

	return id;
}

int set_gpiod(struct gpio_device* gpio, int onoff)
{
	int ret = 0;

	if (gpio == NULL)
		return -1;

	if (gpio->active_level == 0)
	{
		if (onoff == 0)
			ret = gpio->gpio_write(gpio, 0xFF);
		else
			ret = gpio->gpio_write(gpio, 0x00);
	}
	else
	{
		if (onoff == 0)
			ret = gpio->gpio_write(gpio, 0x00);
		else
			ret = gpio->gpio_write(gpio, 0xFF);
	}

	return ret;
}

int get_gpiod(struct gpio_device* gpio, unsigned char* data)
{
	int ret = 0;
	unsigned char tmp = -1;

	if (gpio == NULL)
		return -1;

	if (gpio->active_level == 0)
	{
		ret = gpio->gpio_get_output(gpio, &tmp);
		if (ret < 0)
			return ret;

		if (tmp > 0)
			*data = 0;
		else
			*data = 1;
	}
	else
		ret = gpio->gpio_get_output(gpio, data);

	return ret;
}

void free_gpio(struct gpio_device* gpio)
{
	void* end_point = (void*)gpio;
	free_device_linkedlist_backward(end_point);
	gpio = NULL;
	return;
}

static void ptc_set_target_temperature(struct options_setting *setting)
{
	setting->no_release_pins = 1;
	struct board_info *board = get_board(setting->board);
	if (board == NULL)
		return;
	void *head = NULL;
	void *end_point;
	char path[MAX_PATH_LENGTH];
	if (strlen(setting->path) == 0)
	{
		if (get_path(path, "ptc", board) == -1)
		{
			printf("temperature: failed to find temperature path\n");
			return;
		}
		end_point = build_device_linkedlist_forward(&head, path);
	}
	else
	{
		end_point = build_device_linkedlist_forward(&head, setting->path);
	}
	if (end_point == NULL)
	{
		printf("temperature: error building device linked list\n");
		return;
	}
	struct ptc_device *ptc = end_point;
	unsigned char data_buffer[2] = {0};
	if (setting->ptc_temp != -100)
	{
		float degree = 0;
		unsigned short temperature = setting->ptc_temp * 100;
		////////////////////////////////////////////////
		data_buffer[1] = (char)(temperature >> 8);
		data_buffer[0] = (char)temperature;
		ptc->ptc_write(ptc, data_buffer, 0x00, 2); // set target temperature
		degree = ptc->ptc_read(ptc, 0x00) / 100.0;
		if (setting->ptc_temp != degree)
		{
			printf("Temperature cannot be set!\n");
			exit(-1);
		}
		else
		{
			printf("Temperature was set to %.3f Celsius.\n", degree);
		}
	}
	////////////////////////////////////////////////
	if (setting->ptc_sensor != -1)
	{
		data_buffer[1] = (char)(setting->ptc_sensor >> 8);
		data_buffer[0] = (char)setting->ptc_sensor;

		ptc->ptc_write(ptc, data_buffer, 0x02, 2); // chose which sensor will be used in PID loop
	}
	////////////////////////////////////////////////
	if (setting->ptc_onoff != -1)
	{
		if (setting->ptc_onoff == 1)
		{
			data_buffer[1] = 0;
			data_buffer[0] = 1;
			printf("PTC is power on!\n");
		}
		else
		{
			data_buffer[1] = 0;
			data_buffer[0] = 0;
			printf("PTC is power off!\n");
		}
		ptc->ptc_write(ptc, data_buffer, 0x03, 2); // activate the PID loop
	}
	free_device_linkedlist_backward(end_point);
}

static void ptc_set_current_temperature(struct options_setting *setting)
{
	setting->no_release_pins = 1;
	struct board_info *board = get_board(setting->board);
	if (board == NULL)
		return;
	void *head = NULL;
	void *end_point;
	char path[MAX_PATH_LENGTH];
	if (strlen(setting->path) == 0)
	{
		if (get_path(path, "ptc", board) == -1)
		{
			printf("temperature: failed to find temperature path\n");
			return;
		}
		end_point = build_device_linkedlist_forward(&head, path);
	}
	else
	{
		end_point = build_device_linkedlist_forward(&head, setting->path);
	}
	if (end_point == NULL)
	{
		printf("temperature: error building device linked list\n");
		return;
	}
	struct ptc_device *ptc = end_point;
	unsigned char data_buffer[2] = {0};
	unsigned short temperature = setting->ptc_temp * 100;
	////////////////////////////////////////////////
	data_buffer[1] = (char)(temperature >> 8);
	data_buffer[0] = (char)temperature;
	ptc->ptc_write(ptc, data_buffer, 0x01, 2); // set current temperature
	free_device_linkedlist_backward(end_point);
}

static void ptc_get_temperature(struct options_setting *setting) //
{
	setting->no_release_pins = 1;
	struct board_info *board = get_board(setting->board);
	if (board == NULL)
		return;
	void *head = NULL;
	void *end_point;
	char path[MAX_PATH_LENGTH];
	if (strlen(setting->path) == 0)
	{
		if (get_path(path, "ptc", board) == -1)
		{
			printf("temperature: failed to find temperature path\n");
			return;
		}
		end_point = build_device_linkedlist_forward(&head, path);
	}
	else
	{
		end_point = build_device_linkedlist_forward(&head, setting->path);
	}
	if (end_point == NULL)
	{
		printf("temperature: error building device linked list\n");
		return;
	}
	struct ptc_device *ptc = end_point;
	float degree = 0;
	degree = ptc->ptc_read(ptc, 0x01) / 100;
	printf("PTC Temperature is %.3f Celsius.\n", degree);
	free_device_linkedlist_backward(end_point);
}

static void ptc_get_is_stable(struct options_setting *setting) //
{
	setting->no_release_pins = 1;
	struct board_info *board = get_board(setting->board);
	if (board == NULL)
		return;
	void *head = NULL;
	void *end_point;
	char path[MAX_PATH_LENGTH];
	if (strlen(setting->path) == 0)
	{
		if (get_path(path, "ptc", board) == -1)
		{
			printf("temperature: failed to find temperature path\n");
			return;
		}
		end_point = build_device_linkedlist_forward(&head, path);
	}
	else
	{
		end_point = build_device_linkedlist_forward(&head, setting->path);
	}
	if (end_point == NULL)
	{
		printf("temperature: error building device linked list\n");
		return;
	}
	struct ptc_device *ptc = end_point;
	unsigned short is_stable = 0;
	is_stable = ptc->ptc_read(ptc, 0x04);
	if (is_stable == 1)
	{
		printf("PTC is stable!\r\n");
	}
	else
	{
		printf("PTC is not stable!\r\n");
	}
	free_device_linkedlist_backward(end_point);
}

static void ptc_get_is_enable(struct options_setting *setting) //
{
	setting->no_release_pins = 1;
	struct board_info *board = get_board(setting->board);
	if (board == NULL)
		return;
	void *head = NULL;
	void *end_point;
	char path[MAX_PATH_LENGTH];
	if (strlen(setting->path) == 0)
	{
		if (get_path(path, "ptc", board) == -1)
		{
			printf("temperature: failed to find temperature path\n");
			return;
		}
		end_point = build_device_linkedlist_forward(&head, path);
	}
	else
	{
		end_point = build_device_linkedlist_forward(&head, setting->path);
	}
	if (end_point == NULL)
	{
		printf("temperature: error building device linked list\n");
		return;
	}
	struct ptc_device *ptc = end_point;
	unsigned short is_stable = 0;
	is_stable = ptc->ptc_read(ptc, 0x03);
	if (is_stable == 1)
	{
		printf("PTC is enable!\r\n");
	}
	else
	{
		printf("PTC is disable!\r\n");
	}
	free_device_linkedlist_backward(end_point);
}

static void get_temp(struct options_setting* setting)//
{
	setting->no_release_pins = 1;
	struct board_info* board = get_board(setting->board);
	if (board == NULL)
		return;
	void* head = NULL;
	void* end_point;
	char path[MAX_PATH_LENGTH];

	if (strlen(setting->path) == 0)
	{
		if (get_path(path, "temp", board) == -1) {
			printf("temperature: failed to find temperature path\n"); return;
		}
		end_point = build_device_linkedlist_forward(&head, path);
	}
	else
	{
		end_point = build_device_linkedlist_forward(&head, setting->path);
	}

	if (end_point == NULL)
	{
		printf("temperature: error building device linked list\n");
		return;
	}

	struct temp_device* temp = end_point;
	float degrees = 0;

	temp->temp_enable(temp, 1);
	degrees = temp->temp_read(temp);
	temp->temp_enable(temp, 0);

	printf("Temperature is %.3f Celsius.\n", degrees);

	free_device_linkedlist_backward(end_point);
}

static void set_gpio(struct options_setting* setting)
{
	struct board_info* board = get_board(setting->board);
	if (board == NULL)
		return;
	void* head = NULL;
	void* end_point;
	char path[MAX_PATH_LENGTH];
	int status = -1;

	if (setting->output_state == -1)
	{
		printf("please enter a valid output state, 1 to set logic level high, 0 to set it low\n");
		return;
	}

	if (strlen(setting->path) == 0)
	{
		if (strlen(setting->gpio_name) == 0)
		{
			printf("could not detect a valid gpio name entered\n");
			printf("please enter the name of the gpio pin,\n");
			printf("to see a list of available gpio pin, please use command lsgpio\n");
			return;

		}
		if (get_path(path, setting->gpio_name, board) == -1) {
			printf("failed to find gpio path\n"); return;
		}
		end_point = build_device_linkedlist_forward(&head, path);
	}
	else
	{
		end_point = build_device_linkedlist_forward(&head, setting->path);
	}

	if (end_point == NULL)
	{
		printf("set_gpio: error building device linked list\n");
		return;
	}

	//delay
	msleep(setting->delay);

	struct gpio_device* gpio = end_point;
	if (setting->output_state == 1)
		status = gpio->gpio_write(gpio, 0xFF);
	else if (setting->output_state == 0)
		status = gpio->gpio_write(gpio, 0x00);
	else if (setting->output_state == 2)
		status = gpio->gpio_toggle(gpio);

	if (status)
		printf("set gpio failed, error = 0x%x\n", status);
	else
		printf("%s gpio set to %d successfully\n", setting->gpio_name, setting->output_state);

	//hold time
	msleep(setting->hold);

	free_device_linkedlist_backward(end_point);
}

static void get_gpio_level(struct options_setting* setting)
{
	struct board_info* board = get_board(setting->board);
	if (board == NULL)
		return;
	void* head = NULL;
	void* end_point;
	char path[MAX_PATH_LENGTH];
	int status = -1;
	unsigned char buff = 0;

	if (strlen(setting->path) == 0)
	{
		if (strlen(setting->gpio_name) == 0)
		{
			printf("could not detect a valid gpio name entered\n");
			printf("please enter the name of the gpio pin,\n");
			printf("to see a list of available gpio pin, please use command lsgpio\n");
			return;

		}
		if (get_path(path, setting->gpio_name, board) == -1) {
			printf("failed to find gpio path\n"); return;
		}
		end_point = build_device_linkedlist_forward(&head, path);
	}
	else
	{
		end_point = build_device_linkedlist_forward(&head, setting->path);
	}

	if (end_point == NULL)
	{
		printf("get_gpio_level: error building device linked list\n");
		return;
	}

	struct gpio_device* gpio = end_point;

	status = gpio->gpio_read(gpio, &buff);

	if (status)
		printf("get gpio failed, error = 0x%x\n", status);
	else
		printf("get %s level=%s\n", setting->gpio_name, buff ? "HIGH" : "LOW");

	free_device_linkedlist_backward(end_point);
}

static void set_boot_config(struct options_setting* setting)
{
	struct board_info* board = get_board(setting->board);
	if (board == NULL)
		return;
	struct gpio_device* gpio = NULL;
	int status = -1;

	for (int config_num = 0; config_num < (int)board->boot_cfg_byte_num; config_num++)
	{
		if (setting->boot_config_hex[config_num] == -1)
		{
			printf("could not detect a valid boot_config_hex_%d!\n", config_num);
			printf("set_boot_config failed\n");
			return;
		}
		char cfg_str[10] = "boot_cfg";
		char num_str[2] = "0";
		num_str[0] += config_num;
		strcat(cfg_str, num_str);
		gpio = get_gpio(cfg_str, board);
		if (gpio == NULL)
		{
			printf("set_boot_config: No boot_cfg%d configuration!\n", config_num);
			return;
		}

		if (get_boot_mode_offset(gpio->pin_bitmask) < 0)
		{
			free_gpio(gpio);
			return;
		}

		unsigned char hex_with_offset = setting->boot_config_hex[config_num] << (get_boot_mode_offset(gpio->pin_bitmask));
		status = gpio->gpio_write(gpio, hex_with_offset);

		if (status)
			printf("set boot config %d failed, error = 0x%x\n", config_num, status);
		else
			printf("set boot config %d successfully\n", config_num);

		free_gpio(gpio);
	}
}

static void set_gpio_boot_mode(struct options_setting* setting)
{
	struct board_info* board = get_board(setting->board);
	struct gpio_device* gpio = NULL;
	int status = -1;

	gpio = get_gpio("boot_mode", board);
	if (gpio == NULL)
	{
		printf("set_boot_mode: No boot_mode configuration!\n");
		return;
	}

	if (get_boot_mode_offset(gpio->pin_bitmask) < 0)
	{
		free_gpio(gpio);
		return;
	}

	unsigned char hex_with_offset = setting->boot_mode_hex << (get_boot_mode_offset(gpio->pin_bitmask));
	status = gpio->gpio_write(gpio, hex_with_offset);

	if (status)
		printf("set boot mode failed, error = 0x%x\n", status);
	else
		printf("set boot mode successfully\n");

	free_gpio(gpio);

	if (board->boot_cfg_byte_num > 0)
		set_boot_config(setting);
}

static void set_eeprom_boot_mode(struct options_setting* setting)
{
	struct board_info* board = get_board(setting->board);
	void* head = NULL;
	struct eeprom_device* end_point;
	char path[MAX_PATH_LENGTH] = "";
	int i = 0, j = 0;

	if (get_path(path, "boot_mode", board) == -1)
	{
		printf("Failed to find boot_mode path\n");
		return;
	}
	end_point = (struct eeprom_device*)build_device_linkedlist_forward(&head, path);

	while (board->boot_modes[i].name != NULL)
	{
		if (board->boot_modes[i].boot_mode_hex == setting->boot_mode_hex)
		{
			break;
		}
		i++;
	}

	unsigned char* data_buffer;
	unsigned int eeprom_start_address;
	int data_buffer_size;

	while (board->boot_configs[j].name != NULL)
	{
		if (strcmp(board->boot_configs[j].name, board->boot_modes[i].name) == 0)
		{
			if (setting->eeprom_cfg_addr == -1)
			{
				eeprom_start_address = board->boot_configs[j].boot_config_hex[0];
			}
			else
			{
				eeprom_start_address = setting->eeprom_cfg_addr;
			}
			if (strcmp(board->boot_configs[j].name, "custom") == 0)
			{
				data_buffer_size = setting->boot_config_hex_size;
				data_buffer = malloc(data_buffer_size * sizeof(unsigned char));
				for (int k = 0; k < data_buffer_size; k++)
				{
					*(data_buffer + k) = (unsigned char)setting->boot_config_hex[k];
					if ( *(data_buffer + k) != setting->boot_config_hex[k] )
					{
						*(data_buffer + k) = (unsigned char)setting->boot_config_hex[k];
						printf("%X must be hex. no. less or equal to 0XFF.", setting->boot_config_hex[k]);
					}
				}
			}
			else
			{
				data_buffer_size = board->boot_configs[j].actual_length - 1;
				data_buffer = malloc(data_buffer_size * sizeof(unsigned char));
				for (int k = 0; k < data_buffer_size; k++)
				{
					*(data_buffer + k) = board->boot_configs[j].boot_config_hex[k + 1];
				}
			}

			end_point->eeprom_write(end_point, data_buffer, eeprom_start_address, data_buffer_size, data_buffer);
			printf("boot_mode: %s", board->boot_modes[i].name);
			printf("\n");
			printf("addr: 0X%X", eeprom_start_address);
			printf("\n");
			printf("eeprom_data: ");
			for (i = 0; i < data_buffer_size; i++)
			{
				printf("0X%X ", *(data_buffer + i));
			}
			free(data_buffer);
			printf("\nPlease check data was written correctly using get_boot_mode option!\n");
			break;
		}
		j++;
	}

	if (board->boot_configs[j].name == NULL) {
		printf("set_boot_mode: No correct boot configuration provided for boot_mode %s!\n", board->boot_modes[i].name);
	}
	free_device_linkedlist_backward(&end_point->device);
}

static void set_boot_mode(struct options_setting* setting)
{
	if (setting->boot_mode_hex == -1)
	{
		printf("could not detect a valid boot_mode,\nplease entered a valid boot mode\n");
		printf("set_boot_mode failed\n");
		return;
	}
	struct board_info* board = get_board(setting->board);
	if (board == NULL)
		return;
	
	if (get_mapping_type("boot_mode", board) == boot_eeprom)
	{
		set_eeprom_boot_mode(setting);
	}
	else {
		set_gpio_boot_mode(setting);
	}
}

static void get_boot_config(struct options_setting* setting, unsigned char boot_modehex)
{
	struct board_info* board = get_board(setting->board);
	if (board == NULL)
		return;
	struct gpio_device* gpio = NULL;
	int status = -1;
	unsigned char read_buf;
	int read_boot_config_hex[MAX_BOOT_CONFIG_BYTE] = { 0 };

	for (int config_num = 0; config_num < (int)board->boot_cfg_byte_num; config_num++)
	{
		char cfg_str[10] = "boot_cfg";
		char num_str[2] = "0";
		num_str[0] += config_num;
		strcat(cfg_str, num_str);

		gpio = get_gpio(cfg_str, board);
		if (gpio == NULL)
		{
			printf("get_boot_config: No boot_mode configuration!\n");
			free_gpio(gpio);
			return;
		}
		if (get_boot_mode_offset(gpio->pin_bitmask) < 0)
		{
			free_gpio(gpio);
			return;
		}
		status = gpio->gpio_read(gpio, &read_buf);
		read_buf = read_buf >> get_boot_mode_offset(gpio->pin_bitmask);
		if (status)
			printf("get_boot_config %d failed, error = 0x%x\n", config_num, status);
		else
			read_boot_config_hex[config_num] = read_buf;

		free_gpio(gpio);
	}

	char *bootmodestr = get_boot_config_name_from_hex(board, read_boot_config_hex, boot_modehex);
	if (bootmodestr == NULL)
		printf("get_boot_config: cannot find the boot config string.\n");
	else
	{
		printf("get_boot_mode: %s%s%s, ",
			g_vt_red, bootmodestr, g_vt_default);
		printf("boot_mode_hex: %s0x%x%s, ",
			g_vt_red, boot_modehex, g_vt_default);
		for (int i = 0; i < (int)board->boot_cfg_byte_num; i++)
			printf("boot_config_%d_hex: %s0x%x%s\n", i,
				g_vt_red, read_boot_config_hex[i], g_vt_default);
	}
}

static void get_boot_mode(struct options_setting* setting)
{
	struct board_info* board = get_board(setting->board);
	if (board == NULL)
		return;

	if (get_mapping_type("boot_mode", board) == boot_eeprom)
	{
		void* head = NULL;
		struct eeprom_device* end_point;
		char path[MAX_PATH_LENGTH] = "";
		unsigned char found = 0;
		unsigned char* data_buffer;
		char* boot_mode;
		unsigned int eeprom_start_address;
		int data_buffer_size;
		int i = 0;

		if (get_path(path, "boot_mode", board) == -1)
		{
			printf("Failed to find boot_mode path.\n");
			return;
		}

		end_point = (struct eeprom_device*)build_device_linkedlist_forward(&head, path);
		while (board->boot_configs[i].name != NULL)
		{
			boot_mode = board->boot_configs[i].name;
			eeprom_start_address = board->boot_configs[i].boot_config_hex[0];
			data_buffer_size = board->boot_configs[i].actual_length - 1;
			data_buffer = malloc(data_buffer_size * sizeof(unsigned char));

			if (data_buffer == NULL)
			{
				fprintf(stderr, "Memory allocation failed\n");
				return;
			}

			end_point->eeprom_read(end_point, data_buffer, eeprom_start_address, data_buffer_size, data_buffer);

			if (strcmp(board->boot_configs[i].name, "custom") == 0)
			{
				found = 1;
			}
			else
			{
				for (int j = 0; j < data_buffer_size; j++)
				{
					if (data_buffer[j] == board->boot_configs[i].boot_config_hex[j + 1])
					{
						found = 1;
					}
					else
					{
						found = 0;
						free(data_buffer);
						break;
					}
				}
			}

			if (found)
			{
				break;
			}
			i++;
		}

		if (!found)
		{
			printf("No valid boot mode set in eeprom. Use lsbootmode to see available bootmodes.\n");
		}
		else {
			printf("boot_mode: %s", boot_mode);
			printf("\n");
			printf("addr: 0X%X", eeprom_start_address);
			printf("\n");
			printf("eeprom_data: ");
			for (i = 0; i < data_buffer_size; i++) {
				printf("0X%X ", *(data_buffer + i));
			}
			printf("\n");

			free(data_buffer);
		}
	}
	else 
	{
		struct gpio_device* gpio = NULL;
		int status = -1;
		unsigned char read_buf;

		gpio = get_gpio("bootmode_sel", board);
		if (gpio != NULL)
		{
			status = gpio->gpio_read(gpio, &read_buf);
			if (status)
				printf("get_boot_mode failed, error = 0x%x\n", status);
			if (read_buf > 0)
				read_buf = 1;
			if (read_buf != (board->mappings[get_gpio_id("bootmode_sel", board)].initinfo & 0xF))
			{
				printf("get_boot_mode: bootmode_sel is disabled, boot from BOOT SWITCH!\n");
				free_gpio(gpio);
				return;
			}
			free_gpio(gpio);
		}
		else
		{
			gpio = get_gpio("remote_en", board);
			if (gpio == NULL)
			{
				printf("get_boot_mode: Cannot find gpio remote_en!\n");
				free_gpio(gpio);
				return;
			}
			status = gpio->gpio_read(gpio, &read_buf);
			if (status)
				printf("get_boot_mode failed, error = 0x%x\n", status);
			if (read_buf > 0)
				read_buf = 1;
			if (read_buf != (board->mappings[get_gpio_id("remote_en", board)].initinfo & 0xF))
			{
				printf("get_boot_mode: remote_en is disabled, boot from BOOT SWITCH!\n");
				free_gpio(gpio);
				return;
			}
			free_gpio(gpio);
		}

		gpio = get_gpio("boot_mode", board);
		if (gpio == NULL)
		{
			printf("get_boot_mode: No boot_mode configuration!\n");
			free_gpio(gpio);
			return;
		}
		if (get_boot_mode_offset(gpio->pin_bitmask) < 0)
		{
			free_gpio(gpio);
			return;
		}
		status = gpio->gpio_read(gpio, &read_buf);
		read_buf = read_buf >> get_boot_mode_offset(gpio->pin_bitmask);
		free_gpio(gpio);
		if (status)
			printf("get_boot_mode failed, error = 0x%x\n", status);
		else
		{
			if (get_boot_mode_name_from_hex(board, read_buf) == NULL)
				printf("get_boot_mode hex value: %s0x%x%s, cannot find the boot mode string.\n",
					g_vt_red, read_buf, g_vt_default);
			else
			{
				if (!board->boot_cfg_byte_num)
					printf("get_boot_mode: %s%s%s, hex value: %s0x%x%s\n",
						g_vt_red, get_boot_mode_name_from_hex(board, read_buf),
						g_vt_default, g_vt_red, read_buf, g_vt_default);
				else
					get_boot_config(setting, read_buf);
			}
		}
	}
}

static void deinitialize(struct options_setting* setting)
{
	struct board_info* board = get_board(setting->board);
	if (board == NULL)
		return;
	struct gpio_device* gpio = NULL;
	int status = -1;
	int mask;

	gpio = get_gpio("remote_en", board);
	if (gpio == NULL)
	{
		printf("deinitialize: Cannot find gpio remote_en!\n");
		return;
	}
	mask = board->mappings[get_gpio_id("remote_en", board)].initinfo & 0xF;
	status = gpio->gpio_write(gpio, mask ? 0x00 : 0xFF); //set it off.
	if (!status)
		printf("%sDISABLE%s remote control: remote_en\n", g_vt_red, g_vt_default);
	free_gpio(gpio);

	gpio = get_gpio("bootmode_sel", board);
	if (gpio != NULL)
	{
		mask = board->mappings[get_gpio_id("bootmode_sel", board)].initinfo & 0xF;
		status = gpio->gpio_write(gpio, mask ? 0x00 : 0xFF); //set it off.
		if (!status)
			printf("%sDISABLE%s remote control: bootmode_sel\n", g_vt_red, g_vt_default);
		free_gpio(gpio);
	}

	gpio = get_gpio("ft_reset_boot_mode", board);
	if (gpio != NULL)
	{
		status = gpio->gpio_write(gpio, 0x00);
		msleep(50);
		status = gpio->gpio_write(gpio, 0xFF);
		if (!status)
			printf("%sRESET%s boot mode pin: ft_reset_boot_mode\n", g_vt_red, g_vt_default);
		free_gpio(gpio);
	}
}

static int initialize(struct options_setting* setting, int isreset)
{
	struct board_info* board = get_board(setting->board);
	if (board == NULL)
		return -1;
	void* head = NULL;
	void* end_point;
	char path[MAX_PATH_LENGTH];
	char name[MAX_MAPPING_NAME_LENGTH];
	int status = 0, initid = 1, output = 0, k = 0;

	while (output >= 0)
	{
		output = get_gpio_info_by_initid(name, path, initid, board);
		if (output < 0)
		{
			if (!isreset)
				printf("board initialization finished\n");
			break;
		}

		if (strcmp(name, "boot_mode") == 0)
		{
			if (setting->boot_mode_hex != -1)
				set_boot_mode(setting);
			else
			{
				if (isreset == RESET_NOW)
				{
					printf("will boot by %sBOOT SWITCH%s\n", g_vt_yellow, g_vt_default);
				}
				else if (isreset == DONT_RESET)
				{
					printf("please give boot_mode, assuming 'sd' this time\n");
					while (board->boot_modes[k].name != NULL)
					{
						if (strcmp(board->boot_modes[k].name, "sd") == 0)
						{
							setting->boot_mode_hex = board->boot_modes[k].boot_mode_hex;
							break;
						}
						k++;
					}
					if (setting->boot_mode_hex != -1)
						set_boot_mode(setting);
					else
					{
						printf("could not recognize boot mode: sd, please give boot_mode\n");
						printf("initialization failed\n");
						return -1;
					}
				}
				else
				{
					printf("will not set boot mode\n");
				}
			}

			initid++;
			continue;
		}

		if (setting->boot_mode_hex == -1 && strcmp(name, "mode_dir") == 0 && isreset != INIT_WITHOUT_BOOTMODE)
		{
			output = board->mappings[get_gpio_id("mode_dir", board)].initinfo & 0xF ? 0 : 1;
		}

		end_point = build_device_linkedlist_forward(&head, path);
		if (end_point == NULL)
		{
			printf("initialize: error building device linked list\n");
			break;
		}

		struct gpio_device* gpio = end_point;
		if (output)
			status = gpio->gpio_write(gpio, 0xFF);
		else
			status = gpio->gpio_write(gpio, 0x00);

		if (status)
		{
			printf("set %s %s failed, error = 0x%x\n", name, output ? "high" : "low", status);
			printf("%sboard initialization failed!%s\n", g_vt_red, g_vt_default);
			free_device_linkedlist_backward(end_point);
			return -1;
		}
		else
		{
			if (strcmp(name, "remote_en") == 0)
				printf("%sENABLE%s remote control\n", g_vt_green, g_vt_default);
			else
				printf("set %s %s successfully\n", name, output ? "high" : "low");
		}

		initid++;

		free_device_linkedlist_backward(end_point);
	}

	return 0;
}

static void reset(struct options_setting* setting)
{
	struct board_info* board = get_board(setting->board);
	if (board == NULL)
		return;
	struct gpio_device* gpio = NULL;
	int status = -1;
	int a = 0, mask = 0;
	char sr_name[100];

	status = initialize(setting, RESET_NOW);
	if (status < 0)
	{
		printf("%sboard reset failed!%s\n", g_vt_red, g_vt_default);
		return;
	}

	printf("Set %sALL%s sense resistances to %ssmaller%s ones\n", g_vt_yellow, g_vt_default, g_vt_yellow, g_vt_default);
	while (board->mappings[a].name != NULL)
	{
		if (board->mappings[a].type == power)
		{
			strcpy(sr_name, "SR_");
			strcat(sr_name, board->mappings[a].name);
GET_GPIO:
			gpio = get_gpio(sr_name, board);
			if (gpio == NULL)
			{
				a++;
				continue;
			}
			status = set_gpiod(gpio, 1); //set it active, use bigger range
			free_gpio(gpio);

			if (strncmp(sr_name, "SR_", 3) == 0)
			{
				strcpy(sr_name, "SRD_");
				strcat(sr_name, board->mappings[a].name);
				goto GET_GPIO;
			}
		}
		a++;
	}

	printf("resetting in: %.2fs\n", (setting->hold ? (double)setting->hold : (double)board->reset_time_ms) / 1000.0);

	gpio = get_gpio("reset", board);
	mask = board->mappings[get_gpio_id("reset", board)].initinfo & 0xF;

	if (gpio == NULL)
	{
		printf("reset: error building device linked list\n");
		goto err;
	}

	//delay
	msleep(setting->delay);

	status = gpio->gpio_write(gpio, mask ? 0x00 : 0xFF); //reset low
	if (setting->hold)
		msleep(setting->hold);
	else
	{
		if (board->reset_time_ms <= 1000)
			msleep(board->reset_time_ms);
		else
		{
			int i;
			for(i = board->reset_time_ms; i > 0; i = i - 1000)
			{
				printf("\b\b%ds", i / 1000);
				fflush(stdout);
				msleep(1000);
			}
		}
	}
	printf("\n%s%s", g_vt_return_last_line, g_vt_clear_line);

	status |= gpio->gpio_write(gpio, mask ? 0xFF : 0x00) << 1;//reset high

	free_gpio(gpio);

	if (setting->boot_mode_hex == -1)
	{
		if (have_gpio("bootmode_sel", board) != -1)
		{
			gpio = get_gpio("bootmode_sel", board);
			if (gpio == NULL)
			{
				printf("reset: error building device linked list\n");
				goto err;
			}
			status |= gpio->gpio_write(gpio, 0xFF) << 2; //bootmode_sel high to disable it.
			free_gpio(gpio);

			msleep(10);

			gpio = get_gpio("reset", board);
			mask = board->mappings[get_gpio_id("reset", board)].initinfo & 0xF;
			if (gpio == NULL)
			{
				printf("reset: error building device linked list\n");
				goto err;
			}
			status |= gpio->gpio_write(gpio, mask ? 0xFF : 0x00) << 3; //reset high
			free_gpio(gpio);

			if (!status)
			{
				printf("%sDISABLE%s remote bootmode control, boot by %sBOOT SWITCH%s\n", g_vt_red, g_vt_default, g_vt_yellow, g_vt_default);
				printf("remote control is still %sENABLED%s\n", g_vt_green, g_vt_default);
			}
		}
		else
		{
			gpio = get_gpio("remote_en", board);
			mask = board->mappings[get_gpio_id("remote_en", board)].initinfo & 0xF;
			if (gpio == NULL)
			{
				printf("reset: error building device linked list\n");
				goto err;
			}
			status |= gpio->gpio_write(gpio, mask ? 0x00 : 0xFF) << 2; //remote_en low
			if (!status)
				printf("%sDISABLE%s remote control, boot by %sBOOT SWITCH%s\n", g_vt_red, g_vt_default, g_vt_yellow, g_vt_default);
			free_gpio(gpio);
		}
	}

	if (status)
		printf("reset failed, error = 0x%x\n", status);
	else
		printf("reset successfully\n");

	return;

err:
	deinitialize(setting);
	return;
}

static void reset_board(struct options_setting* setting)
{
	int save_enable_exit_handler = enable_exit_handler;

	if (setting->keep_settings <= 0)
		enable_exit_handler = 1;
	else
		enable_exit_handler = 0;

	reset(setting);

	if (enable_exit_handler)
	{
		msleep(500);
		deinitialize(setting);
		printf("deinitialized the BCU settings, BOOTMODE returns to %sBOOT SWITCH%s.\n", g_vt_yellow, g_vt_default);
		printf("use [%s-keep%s] to keep BCU settings after exited reset command\n", g_vt_green, g_vt_default);
	}

	enable_exit_handler = save_enable_exit_handler;
}

static void onoff(struct options_setting* setting, int delay_ms, int is_init)
{
	struct board_info* board = get_board(setting->board);
	if (board == NULL)
		return;
	struct gpio_device* gpio = NULL;
	int status = -1;
	int mask;

	if (is_init)
		initialize(setting, INIT_WITHOUT_BOOTMODE);

	if (delay_ms == 0)
		delay_ms = 500;

	gpio = get_gpio("onoff", board);
	if (gpio == NULL)
	{
		printf("onoff: error building device linked list\n");
		return;
	}

	printf("onoff button will be pressed for %dms\n", delay_ms);

	mask = board->mappings[get_gpio_id("onoff", board)].initinfo & 0xF;

	status = gpio->gpio_write(gpio, mask ? 0x00 : 0xFF); //set it off.
	msleep(delay_ms);
	status = gpio->gpio_write(gpio, mask ? 0xFF : 0x00); //set it on.

	free_gpio(gpio);

	if (status)
		printf("onoff execute failed, error = 0x%x\n", status);
	else
		printf("onoff execute successfully\n");
}

static void onoff_board(struct options_setting* setting, int delay_ms, int is_init)
{
	int save_enable_exit_handler = enable_exit_handler;

	if (setting->keep_settings <= 0)
		enable_exit_handler = 1;
	else
		enable_exit_handler = 0;

	onoff(setting, delay_ms, is_init);

	if (enable_exit_handler)
	{
		msleep(500);
		deinitialize(setting);
		printf("use [%s-keep%s] to keep BCU settings after exited onoff command\n", g_vt_green, g_vt_default);
	}

	enable_exit_handler = save_enable_exit_handler;
}

static int monitor_size(int columns_or_rows)
{
#ifdef _WIN32
	//printf("monitor_dimension not yet implemented for windows\n");
	CONSOLE_SCREEN_BUFFER_INFO csbi;
	int columns, rows;

	GetConsoleScreenBufferInfo(GetStdHandle(STD_OUTPUT_HANDLE), &csbi);
	columns = csbi.srWindow.Right - csbi.srWindow.Left + 1;
	rows = csbi.srWindow.Bottom - csbi.srWindow.Top + 1;

	//printf("columns: %d\n", columns);
	//printf("rows: %d\n", rows);
	if (columns_or_rows == 0)
		return columns;
	else
		return rows;

#else
	struct winsize w;
	ioctl(STDOUT_FILENO, TIOCGWINSZ, &w);

	//printf ("current lines %d\n", w.ws_row);
	//printf ("current columns %d\n", w.ws_col);
	if (columns_or_rows == GET_COLUMN)
		return w.ws_col;
	else
		return w.ws_row;
#endif
}

/*
printf a string,
if string length less than n,
print empty space until the name are filled

if string length larger than n,
printf string only up to n character
*/
struct output_buffer {
	char *data;
	size_t len;
	size_t cap;
};

static int output_buffer_printf(struct output_buffer *buf, const char *fmt, ...)
{
	va_list ap, copy;
	int len;

	va_start(ap, fmt);
	va_copy(copy, ap);
	len = vsnprintf(NULL, 0, fmt, copy);
	va_end(copy);
	if (len < 0) {
		va_end(ap);
		return -1;
	}

	if (buf->len + (size_t)len + 1 > buf->cap) {
		size_t cap = buf->cap ? buf->cap : 256;
		char *data;

		while (cap < buf->len + (size_t)len + 1)
			cap *= 2;
		data = realloc(buf->data, cap);
		if (data == NULL) {
			va_end(ap);
			return -1;
		}
		buf->data = data;
		buf->cap = cap;
	}

	vsnprintf(buf->data + buf->len, buf->cap - buf->len, fmt, ap);
	va_end(ap);
	buf->len += (size_t)len;
	return 0;
}

static void output_buffer_padding(struct output_buffer *buf, const char *str,
				  size_t n)
{
	size_t len = strlen(str);

	if (len <= n) {
		output_buffer_printf(buf, "%s", str);
		if (n > len)
			output_buffer_printf(buf, "%*s", (int)(n - len), "");
	} else {
		output_buffer_printf(buf, "%.*s", (int)n, str);
	}
}

static void output_buffer_flush(struct output_buffer *buf)
{
	if (buf->len)
		fwrite(buf->data, 1, buf->len, stdout);
	buf->len = 0;
}

static void output_buffer_free(struct output_buffer *buf)
{
	free(buf->data);
	buf->data = NULL;
	buf->len = 0;
	buf->cap = 0;
}

#define MAX_SHOW_ID	(UCHAR_MAX + 1)

static void build_power_index_table(struct board_info *board, int *table)
{
	int i;

	for (i = 0; i < MAX_SHOW_ID; i++)
		table[i] = -1;
	for (i = 0; i < MAX_NUMBER_OF_MAPPING && board->mappings[i].name != NULL; i++) {
		unsigned int showid = board->mappings[i].initinfo;

		if (board->mappings[i].type == power && table[showid] == -1)
			table[showid] = i;
	}
}

static int lookup_power_index(const int *table, int showid)
{
	if (showid < 0 || showid >= MAX_SHOW_ID)
		return -1;
	return table[showid];
}

static void handle_sigint(int sig)
{
	(void)sig;
	printf("\nterminating monitor command\n");
	GV_MONITOR_TERMINATED = 1;
}

static int get_msecond(unsigned long* current_time)
{
#ifdef _WIN32
	*current_time = (unsigned long)GetTickCount64();

	return 0;
#else
	struct timespec current;
	clock_gettime(CLOCK_MONOTONIC, &current);
	*current_time = current.tv_sec * 1000.00 + current.tv_nsec / 1000000;
	return 0;
#endif

}

static int eeprom(struct options_setting* setting)
{
	void* head = NULL;
	void* end_point;
	int j = 0;
	int status;
	setting->no_release_pins = 1;

	struct board_info* board=get_board(setting->board);
	if (board == NULL)
		return -1;

	while(board->mappings[j].name != NULL)
	{
		if(board->mappings[j].type == ftdi_eeprom || board->mappings[j].type == bcu_eeprom)
		{
			printf("\n>>>>>> Registered %s EEPROM on board >>>>>>\n", board->mappings[j].type == ftdi_eeprom ? "FTDI" : "AT24Cxx");
			end_point = build_device_linkedlist_forward(&head, board->mappings[j].path);
			if (end_point == NULL)
			{
				printf("eeprom: error building device linked list\n");
				return -2;
			}

			struct eeprom_device* eeprom = end_point;
			status = 0;
			switch (setting->eeprom_function)
			{
			case PARSER_EEPROM_READ_AND_PRINT:
				bcu_ftdi_eeprom_print(eeprom);
				break;
			case PARSER_EEPROM_READ_TO_FILE:
				break;
			case PARSER_EEPROM_WRITE_DEFAULT:
				if (!bcu_ftdi_eeprom_write_default(eeprom, board->eeprom_data))
					printf("Write %s default values to FTDI EEPROM successfully\n", setting->board);
				if (setting->eeprom_usr_sn &&
				    bcu_ftdi_eeprom_update_usr_sn(eeprom, setting->eeprom_usr_sn))
					status = -1;
				if (!status && setting->eeprom_board_rev[0] != 0 &&
				    bcu_ftdi_eeprom_update_board_rev(eeprom, setting->eeprom_board_rev))
					status = -1;
				if (!status && setting->eeprom_soc_rev[0] != 0 &&
				    bcu_ftdi_eeprom_update_soc_rev(eeprom, setting->eeprom_soc_rev))
					status = -1;
				if (!status)
					bcu_ftdi_eeprom_print(eeprom);
				break;
			case PARSER_EEPROM_WRITE_FROM_FILE:
				break;
			case PARSER_EEPROM_UPDATE_USER_SN:
				bcu_ftdi_eeprom_update_usr_sn(eeprom, setting->eeprom_usr_sn);
				bcu_ftdi_eeprom_print(eeprom);
				break;
			case PARSER_EEPROM_UPDATE_FTDI_SN:
				bcu_ftdi_eeprom_update_ftdi_sn(eeprom, (unsigned char *)setting->eeprom_ftdi_sn);
				bcu_ftdi_eeprom_print(eeprom);
				break;
			case PARSER_EEPROM_ERASE:
				bcu_ftdi_eeprom_erase(eeprom);
				break;
			default:
				break;
			}
			free_device_linkedlist_backward(end_point);
			head = NULL;
			if (status)
				return status;
		}
		j++;
	}

	return 0;
}

#ifdef _WIN32
#include <conio.h>
#else
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>
#endif

#ifdef _WIN32
static void monitor_terminal_enter(void) {}
static void monitor_terminal_leave(void) {}
#else
static struct termios saved_termios;
static int terminal_mode_set;

static void monitor_terminal_enter(void)
{
	struct termios term;

	if (terminal_mode_set || tcgetattr(STDIN_FILENO, &term) == -1)
		return;
	saved_termios = term;
	term.c_lflag &= ~ICANON;
	if (tcsetattr(STDIN_FILENO, TCSANOW, &term) == -1)
		return;
	terminal_mode_set = 1;
}

static void monitor_terminal_leave(void)
{
	if (!terminal_mode_set)
		return;
	tcsetattr(STDIN_FILENO, TCSANOW, &saved_termios);
	terminal_mode_set = 0;
}
#endif

/*check if keyboard is hit*/
static int kb_hit() 
{
#ifdef _WIN32
	return _kbhit();
#else
	int byteswaiting;

	if (ioctl(STDIN_FILENO, FIONREAD, &byteswaiting) < 0)
		return 0;
	return byteswaiting > 0;
#endif
}

static char catch_input_char()
{
	char ch = ' ';
	if (kb_hit())
	{
#ifdef _WIN32
		ch = _getch();
#else
		ch = (char)getchar();
#endif

	}
	return ch;
}

static char catch_input_char_block()
{
	char ch = ' ';

#ifdef _WIN32
		ch = _getch();
#else
		ch = (char)getchar();
#endif

	return ch;
}

static void monitor(struct options_setting* setting)
{
	signal(SIGINT, handle_sigint);
	setting->no_release_pins = 1;
	struct board_info* board = get_board(setting->board);
	if (board == NULL) {
		// printf("entered board model are not supported.\n");
		return;
	}

	char previous_path[MAX_PATH_LENGTH];
	void* head = NULL;
	void* end_point = NULL;
	char (*pac193x_group_path)[MAX_PATH_LENGTH] = NULL;
	struct output_buffer frame = {0};

	double voltage = 0;
	double current = 0;
	double power = 0;
	char ch = ' ';
	char sr_path[MAX_PATH_LENGTH];

	char sr_name[100];
	unsigned long start, avgstart, maxminstart;
	get_msecond(&start);
	avgstart = start;
	maxminstart = start;
	unsigned long times = 1;
	FILE* fptr = NULL;
	int reset_flag = 0;
	int showid_index[MAX_SHOW_ID];

	build_power_index_table(board, showid_index);

	if (setting->dump == 1)
	{
		fptr = fopen(setting->dumpname, "w+");
		if (fptr == NULL)
		{
			printf("\nOpen file ERROR!\nPlease check if the \"%s\" file is still opened.\nExit...\n", setting->dumpname);
			return;
		}

		/*print first row*/
		int i = 1, index_n;
		fprintf(fptr, "time(ms)");
		index_n = lookup_power_index(showid_index, i);
		while (index_n != -1)
		{
			if (board->mappings[index_n].type == power && board->mappings[index_n].initinfo != 0)
			{
				if (!setting->pmt)
					fprintf(fptr, ",%s voltage(V),%s current(mA)", board->mappings[index_n].name, board->mappings[index_n].name);
				else
					fprintf(fptr, ",%s voltage(V),%s current(mA),%s power(mW)", board->mappings[index_n].name, board->mappings[index_n].name, board->mappings[index_n].name);
			}
			i++;
			index_n = lookup_power_index(showid_index, i);
		}
	}

	int n = 0; //n is the number of variables need to be measured
	int index = 0;
	while (board->mappings[index].name != NULL)
	{
		if (board->mappings[index].type == power)
			n++;
		index++;
	}
	//ideally I should be able to use n as the size of array, but Visual studio does not allow variable length array declaration...
	// so MAX_NUMBER_OF_MAPPING maximum variables for now...I could use dynamic memory allocation instead, but then I will have to free it one by one in the end..
	double vnow[MAX_NUMBER_OF_MAPPING]; double vavg[MAX_NUMBER_OF_MAPPING]; double vmax[MAX_NUMBER_OF_MAPPING]; double vmin[MAX_NUMBER_OF_MAPPING];
	double cnow[MAX_NUMBER_OF_MAPPING]; double cavg[MAX_NUMBER_OF_MAPPING]; double cmax[MAX_NUMBER_OF_MAPPING]; double cmin[MAX_NUMBER_OF_MAPPING];
	double pnow[MAX_NUMBER_OF_MAPPING]; double pavg[MAX_NUMBER_OF_MAPPING]; double pmax[MAX_NUMBER_OF_MAPPING]; double pmin[MAX_NUMBER_OF_MAPPING];
	double data_size[MAX_NUMBER_OF_MAPPING];
	double cnow_fwrite[MAX_NUMBER_OF_MAPPING];
	double pnow_fwrite[MAX_NUMBER_OF_MAPPING];
	int sr_level[MAX_NUMBER_OF_MAPPING];
	int range_control = 0;
	int range_level[MAX_NUMBER_OF_MAPPING] = {0};
	double cur_range[MAX_NUMBER_OF_MAPPING];
	double unused_range[MAX_NUMBER_OF_MAPPING];
	float degrees = 0;

	//initialize
	for (int i = 0; i < MAX_NUMBER_OF_MAPPING; i++)
	{
		vavg[i] = 0; vmax[i] = 0; vmin[i] = 99999;
		cavg[i] = 0; cmax[i] = 0; cmin[i] = 99999;
		pavg[i] = 0; pmax[i] = 0; pmin[i] = 99999;
		data_size[i] = 0;
	}
	//power groups
	struct group groups[MAX_NUMBER_OF_GROUP];
	groups_init(groups, MAX_NUMBER_OF_GROUP);

	int num_of_groups = parse_groups(groups, board);
	if (num_of_groups == -1)
		goto err_out;

	if (setting->dump == 1)
	{
		for (int i = 0; i < num_of_groups; i++)
		{
			fprintf(fptr, ",%s Power(mW)", board->power_groups[i].group_name);
		}
		if (setting->temperature)
			fprintf(fptr, ",Temperature (°C)");
		fprintf(fptr, "\n");
	}

	//get first channels of all groups of rails
	int a = 0, pac_group_num = 0, last_pac_group = 0, pac_channel_num = 0;
	struct pac193x_reg_data pac_data[MAX_NUMBER_OF_POWER];
	pac193x_group_path = calloc(MAX_NUMBER_OF_POWER, sizeof(*pac193x_group_path));
	if (pac193x_group_path == NULL) {
		printf("monitor: failed to allocate group path table\n");
		goto err_out;
	}
	while (board->mappings[a].name != NULL)
	{
		if (board->mappings[a].type == power && board->mappings[a].initinfo != 0) //-------------------------------------------------------------------------
		{
			end_point = build_device_linkedlist_smart(&head, board->mappings[a].path, head, previous_path);
			strcpy(previous_path, board->mappings[a].path);

			if (end_point == NULL) {
				printf("monitor:failed to build device linkedlist\n");
				goto err_out;
			}
			struct power_device* pd = end_point;

			int now_pac_group = pd->power_get_group(pd);
			if(last_pac_group != now_pac_group)
			{
				strcpy(pac193x_group_path[now_pac_group - 1], board->mappings[a].path);
				pac_group_num++;
				last_pac_group = now_pac_group;
			}

			pac_channel_num++;

			if (setting->rangefixed == 1)
			{
				strcpy(sr_name, "SR_");
				strcat(sr_name, board->mappings[a].name);
				if (get_path(sr_path, sr_name, board) != -1)
				{
					end_point = build_device_linkedlist_smart(&head, sr_path, head, previous_path);
					strcpy(previous_path, sr_path);

					if (end_point == NULL) {
						printf("monitor:failed to build device linkedlist\n");
						goto err_out;
					}
					struct gpio_device* gd = end_point;
					if ((board->mappings[a].initinfo & 0x3) == 0)
					{
						sr_level[a] = 0;
						set_gpiod(gd, 0);
					}
					else if ((board->mappings[a].initinfo & 0x3) == 1)
					{
						sr_level[a] = 1;
						set_gpiod(gd, 1);
					}
				}
				else
				{
					sr_level[a] = -1;
				}
			}
			//get SR(sense resistor) switch logic level
			else
			{
				strcpy(sr_name, "SR_");
				strcat(sr_name, board->mappings[a].name);
GET_PATH1:
				if (get_path(sr_path, sr_name, board) != -1)
				{
					end_point = build_device_linkedlist_smart(&head, sr_path, head, previous_path);
					strcpy(previous_path, sr_path);

					if (end_point == NULL) {
						printf("monitor:failed to build device linkedlist\n");
						goto err_out;
					}
					struct gpio_device* gd = end_point;
					unsigned char data;

					if(setting->init){
						//initialize gpio pins with value from 4 LSB bits of initinfo; 0 means high current, 1 means low current
						if ((board->mappings[get_gpio_id(sr_name, board)].initinfo & 0xF) == 0)
						{
							set_gpiod(gd, 1);
						}
						else if ((board->mappings[get_gpio_id(sr_name, board)].initinfo & 0xF) == 1)
						{
							set_gpiod(gd, 0);
						}
					}

					get_gpiod(gd, &data);

					if (data == 0)
						sr_level[a] = 0;
					else
						sr_level[a] = 1;

					if (strncmp(sr_name, "SR_", 3) == 0)
					{
						strcpy(sr_name, "SRD_");
						strcat(sr_name, board->mappings[a].name);
						goto GET_PATH1;
					}
				}
				else
				{
					if (strncmp(sr_name, "SRD_", 4) != 0)
						sr_level[a] = -1;
				}
			}
		}
		a++;
	}

	int pac_group_count = pac_group_num;
	for(a = 0; a < MAX_NUMBER_OF_POWER; a++)
	{
		if (strlen(pac193x_group_path[a]) < 10)
		{
			continue;
		}
		if (pac_group_count <= 0)
			break;
		end_point = build_device_linkedlist_smart(&head, pac193x_group_path[a], head, previous_path);
		strcpy(previous_path, pac193x_group_path[a]);

		if (end_point == NULL) {
			printf("monitor:failed to build device linkedlist\n");
			goto err_out;
		}
		struct power_device* pd = end_point;

		if (setting->use_bipolar)
			pd->power_write_bipolar(pd, 1);
		else
			pd->power_write_bipolar(pd, 0);

		if (setting->use_no_skip) //added "no skip" functionality to make possible to use PAC1932 with same library for PAC1934
			pd->power_write_no_skip(pd, 1);
		else
			pd->power_write_no_skip(pd, 0);

		//snapshot once to skip the first data that may not match the polarity configuration
		pd->power_set_snapshot(pd);

		pac_group_count--;
	}

	printf("%s", g_vt_clear);
	monitor_terminal_enter();

#if 1
	unsigned long last_display = 0, now_display;
	while (!GV_MONITOR_TERMINATED)
	{
		get_msecond(&now_display);
		int candisplay = 0, interval;
		interval = now_display - last_display;
		if (interval > setting->refreshms || last_display == 0)
		{
			candisplay = 1;
			last_display = now_display;
		}
		else
		{
			candisplay = 0;
		}
		//first refresh all pac1934's
		pac_group_count = pac_group_num;
		for(a = 0; a < MAX_NUMBER_OF_POWER; a++)
		{
			if (strlen(pac193x_group_path[a]) < 10)
			{
				continue;
			}
			if (pac_group_count <= 0)
				break;
			end_point = build_device_linkedlist_smart(&head, pac193x_group_path[a], head, previous_path);
			strcpy(previous_path, pac193x_group_path[a]);

			if (end_point == NULL) {
				printf("monitor:failed to build device linkedlist\n");
				goto err_out;
			}
			struct power_device* pd = end_point;

			pd->power_set_snapshot(pd);
			pac_group_count--;
		}
		if (pac_group_num < 4)
			msleep(1);
		int cannotacc = 0;
		pac_group_count = pac_group_num;
		for(a = 0; a < MAX_NUMBER_OF_POWER; a++)
		{
			if (pac_group_count <= 0)
				break;

			if (strlen(pac193x_group_path[a]) < 10)
			{
				continue;
			}
			end_point = build_device_linkedlist_smart(&head, pac193x_group_path[a], head, previous_path);
			strcpy(previous_path, pac193x_group_path[a]);

			if (end_point == NULL) {
				printf("monitor:failed to build device linkedlist\n");
				goto err_out;
			}
			struct power_device* pd = end_point;

			if (setting->use_hwfilter)
				pd->power_set_hwfilter(pd, 1);
			else
				pd->power_set_hwfilter(pd, 0);

			if (setting->use_bipolar)
				pd->power_set_bipolar(pd, 1);
			else
				pd->power_set_bipolar(pd, 0);

			int b;
			for (b = 0; b < 50; b++)
			{
				if (pd->power_get_data(pd, &pac_data[a]) >= 0)
				{
					break;
				}
				else {
					cannotacc = 1;
					msleep(1);
				}
			}
			if (b == 50)
			{
				printf("PAC1934 cannot access!\n");
				goto err_out;
			}
			else if(cannotacc == 1)
				break;
			pac_group_count--;
		}
		if(cannotacc == 1)
			continue;
		//calculate the value and store them in array
		int i = 0;//i is the index of all mappings
		while (board->mappings[i].name != NULL)
		{
			if (board->mappings[i].type == power && board->mappings[i].initinfo != 0)
			{
				if (reset_flag == 1)
				{
					strcpy(sr_name, "SR_");
					strcat(sr_name, board->mappings[i].name);
GET_PATH2:
					if (get_path(sr_path, sr_name, board) != -1)
					{
						end_point = build_device_linkedlist_smart(&head, sr_path, head, previous_path);
						strcpy(previous_path, sr_path);

						if (end_point == NULL) {
							printf("monitor:failed to build device linkedlist\n");
							goto err_out;
						}
						struct gpio_device* gd = end_point;
						unsigned char data;
						get_gpiod(gd, &data);

						if (data == 0)
							sr_level[i] = 0;
						else
							sr_level[i] = 1;

						if (strncmp(sr_name, "SR_", 3) == 0)
						{
							strcpy(sr_name, "SRD_");
							strcat(sr_name, board->mappings[i].name);
							goto GET_PATH2;
						}
					}
					else
					{
						if (strncmp(sr_name, "SRD_", 4) != 0)
							sr_level[i] = -1;
					}
				}

				end_point = build_device_linkedlist_smart(&head, board->mappings[i].path, head, previous_path);
				strcpy(previous_path, board->mappings[i].path);

				if (end_point == NULL) {
					printf("monitor:failed to build device linkedlist\n");
					goto err_out;
				}
				struct power_device* pd = end_point;

				if(sr_level[i] == 0)
					pd->switch_sensor(pd, 1);
				else
					pd->switch_sensor(pd, 0);

				int group = pd->power_get_group(pd) - 1;
				int sensor = pd->power_get_sensor(pd) - 1;
				voltage = pac_data[group].vbus[sensor] - (pac_data[group].vsense[sensor] / 1000000);
				current = pac_data[group].vsense[sensor] / pd->power_get_cur_res(pd);
				if (current < -1000 && voltage < 0.4)
				{
					voltage = 0;
					current = 0;
				}
				cnow_fwrite[i] = current;
				pnow_fwrite[i] = current * voltage;

				if (range_control == 0)
				{
					range_level[i] = (char)(0 | range_level[i] << 4);  //mA
				}
				else if (range_control == 2)
				{
					current *= 1000;
					range_level[i] = (char)(1 | range_level[i] << 4);  //uA
				}
				else
				{
					if ( (!(range_level[i] & 0xf) && cavg[i] < 1) || ((range_level[i] & 0xf) && cavg[i] < 1000))
					{
						current *= 1000;
						range_level[i] = (char)(1 | range_level[i] << 4);  //uA
					}
					else
						range_level[i] = (char)(0 | range_level[i] << 4);  //mA
				}

				cur_range[i] = 100000.0 / pd->power_get_cur_res(pd);
				unused_range[i] = 100000.0 / pd->power_get_unused_res(pd);
				// cur_range[i] = pac_data[pd->power_get_group(pd) - 1].vsense[pd->power_get_sensor(pd) - 1];

				// printf("current %f\n", current);
				double power = current * voltage;
				vnow[i] = voltage;
				cnow[i] = current;
				pnow[i] = power;
				if (range_level[i] == 0x0 || range_level[i] == 0x11)
				{
					vmin[i] = (voltage < vmin[i]) ? voltage : vmin[i];
					cmin[i] = (current < cmin[i]) ? current : cmin[i];
					pmin[i] = (power < pmin[i]) ? power : pmin[i];
					vmax[i] = (voltage > vmax[i]) ? voltage : vmax[i];
					cmax[i] = (current > cmax[i]) ? current : cmax[i];
					pmax[i] = (power > pmax[i]) ? power : pmax[i];
					vavg[i] = (data_size[i] * vavg[i] + voltage) / (double)(data_size[i] + 1);
					pavg[i] = (data_size[i] * pavg[i] + power) / ((double)(data_size[i] + 1));
				}
				else if (range_level[i] == 0x01)
				{
					vmin[i] = (voltage < vmin[i]) ? voltage : vmin[i];
					cmin[i] = (current < cmin[i] * 1000) ? current : cmin[i] * 1000;
					pmin[i] = (power < pmin[i] * 1000) ? power : pmin[i] * 1000;
					vmax[i] = (voltage > vmax[i]) ? voltage : vmax[i];
					cmax[i] = (current > cmax[i] * 1000) ? current : cmax[i] * 1000;
					pmax[i] = (power > pmax[i] * 1000) ? power : pmax[i] * 1000;
					cavg[i] *= 1000;
					vavg[i] = (data_size[i] * vavg[i] + voltage) / (double)(data_size[i] + 1);
					pavg[i] = (data_size[i] * pavg[i] * 1000 + power) / ((double)(data_size[i] + 1));
				} 
				else if (range_level[i] == 0x10)
				{
					vmin[i] = (voltage < vmin[i]) ? voltage : vmin[i];
					cmin[i] = (current < cmin[i] / 1000) ? current : cmin[i] / 1000;
					pmin[i] = (power < pmin[i] / 1000) ? power : pmin[i] / 1000;
					vmax[i] = (voltage > vmax[i]) ? voltage : vmax[i];
					cmax[i] = (current > cmax[i] / 1000) ? current : cmax[i] / 1000;
					pmax[i] = (power > pmax[i] / 1000) ? power : pmax[i] / 1000;
					cavg[i] /= 1000;
					vavg[i] = (data_size[i] * vavg[i] + voltage) / (double)(data_size[i] + 1);
					pavg[i] = (data_size[i] * pavg[i] / 1000 + power) / ((double)(data_size[i] + 1));
				}

				if (setting->use_rms)
				{
					cavg[i] = sqrt((data_size[i] * cavg[i] * cavg[i] + current * current) / (double)(data_size[i] + 1));
					pavg[i] = cavg[i] * vavg[i];
				}
				else
					cavg[i] = (data_size[i] * cavg[i] + current) / (double)(data_size[i] + 1);

				data_size[i] = data_size[i] + 1;

			}
			i++;
		}

		if (reset_flag == 1)
			reset_flag = 0;

#if 1
		//get groups data
		for (int k = 0; k < num_of_groups; k++)
		{
			groups[k].sum = 0;
			for (int x = 0; x < groups[k].num_of_members; x++)
			{
				int mi = groups[k].member_index[x];
				double pnow_t = pnow[mi];
				if (range_level[mi] == 0x01 || range_level[mi] == 0x11)
					pnow_t = pnow[mi] / 1000;
				groups[k].sum += pnow_t;
			}
			groups[k].max = (groups[k].sum > groups[k].max) ? groups[k].sum : groups[k].max;
			groups[k].min = (groups[k].sum < groups[k].min) ? groups[k].sum : groups[k].min;
			groups[k].avg = (groups[k].avg_data_size * groups[k].avg + groups[k].sum) / (groups[k].avg_data_size + 1);
			groups[k].avg_data_size++;
		}

		if (setting->temperature)
		{
			char tpath[MAX_PATH_LENGTH];
			if (get_path(tpath, "temp", board) == -1) {
				printf("temperature: failed to find temperature path\n");
				setting->temperature = 0;
			}
			else
			{
				end_point = build_device_linkedlist_smart(&head, tpath, head, previous_path);

				struct temp_device* temp = end_point;

				degrees = temp->temp_read(temp);
			}
		}

		//dump data to file
		if (setting->dump == 1)
		{
			unsigned long now;
			get_msecond(&now);
			fprintf(fptr, "%ld", (long)now - start);//add time before the first element
			for (int m = 0; m < n + 1; m++)
			{
				int k = lookup_power_index(showid_index, m);
				if (k < 0)
					continue;
				if (board->mappings[k].initinfo != 0)
				{
					if (!setting->pmt)
						fprintf(fptr, ",%lf,%lf", vnow[k], cnow_fwrite[k]);
					else
						fprintf(fptr, ",%lf,%lf,%lf", vnow[k], cnow_fwrite[k], pnow_fwrite[k]);
				}
			}
			for (int k = 0; k < num_of_groups; k++)
			{
				fprintf(fptr, ",%lf", groups[k].sum);
			}
			if (setting->temperature)
				fprintf(fptr, ",%.3f", degrees);
			fprintf(fptr, "\n");
		}

		times++;

		//then display
		int max_length, location_length, available_width, available_height;
		available_width = monitor_size(GET_COLUMN);
		available_height = monitor_size(GET_ROW);
		if (candisplay == 1)
		{
			output_buffer_printf(&frame, "%s", g_vt_home); //move cursor to the 0,0
			output_buffer_printf(&frame, "%s", g_vt_clear_line);

		}
		if (setting->nodisplay == 0 && candisplay == 1)
		{
			output_buffer_printf(&frame, "%s", g_vt_green); //set the word as green

			max_length = (get_max_power_name_length(board) <= 25) ? get_max_power_name_length(board) : 25;
			max_length = (max_length < 8) ? 8 : max_length; //the word "location" has a minimum of 8 letters
			location_length = max_length + 3;//1 for letter, 1 for space between letter and location_name, 1 for space between location and '|''
			if (range_control)
				location_length++; //1 for '*'

			if (available_width - max_length < DISPLAY_WIDTH_MODE_1 || (available_width - max_length <= DISPLAY_WIDTH_MODE_5 && range_control == 2))
			{
				output_buffer_printf(&frame, "%s", g_vt_clear);
				output_buffer_printf(&frame, "the command line window's width is too narrow\n");
				output_buffer_printf(&frame, "current width: %d\n", available_width);
				if (range_control == 2)
					output_buffer_printf(&frame, "please set window's width to be at least 155 character wide\n");
				else
				output_buffer_printf(&frame, "please set window's width to be at least 85 character wide\n");
				output_buffer_flush(&frame);
				msleep(1000);
				continue;
			}

			output_buffer_padding(&frame, " ", location_length);
			if (available_width - max_length > DISPLAY_WIDTH_MODE_4)
			{
				output_buffer_printf(&frame, "%s", g_vt_green);
				output_buffer_printf(&frame, "%-25s", "|Voltage(V)");
				output_buffer_printf(&frame, "%s", g_vt_yellow);
				output_buffer_printf(&frame, "%s", "|Current(mA)/");
				output_buffer_printf(&frame, "%s", g_vt_back_enable);
				output_buffer_printf(&frame, "%s", "(uA)");
				output_buffer_printf(&frame, "%s", g_vt_back_default);
				output_buffer_printf(&frame, "%13s", " ");
				output_buffer_printf(&frame, "%s", g_vt_kcyn);
				output_buffer_printf(&frame, "%s", "|Power(mWatt)/");
				output_buffer_printf(&frame, "%s", g_vt_back_enable);
				output_buffer_printf(&frame, "%s", "(uWatt)");
				output_buffer_printf(&frame, "%s", g_vt_back_default);
				output_buffer_printf(&frame, "%9s", " ");
				output_buffer_printf(&frame, "%s", g_vt_red);
				output_buffer_printf(&frame, "%-s", "|Max Range Select(mA)");
				output_buffer_printf(&frame, "%s\n", g_vt_clear_line);
				output_buffer_printf(&frame, "%s", g_vt_default);
				output_buffer_padding(&frame, "location", location_length);
				output_buffer_printf(&frame, "%s", g_vt_green);
				output_buffer_printf(&frame, "|%-5s %-5s %-5s %-5s", "now", "avg", "max", "min");
				output_buffer_printf(&frame, "%s", g_vt_yellow);
				output_buffer_printf(&frame, " |%-6s %-6s %-7s %-6s", "now", setting->use_rms ? "rms" : "avg", "max", "min");
				output_buffer_printf(&frame, "%s", g_vt_kcyn);
				output_buffer_printf(&frame, " |%-6s %-6s %-7s %-6s", "now", setting->use_rms ? "rms" : "avg", "max", "min");
				output_buffer_printf(&frame, "%s", g_vt_red);
				output_buffer_printf(&frame, "%-s", " |Range1     |Range2");
				output_buffer_printf(&frame, "%s\n", g_vt_clear_line);
				output_buffer_printf(&frame, "%s", g_vt_default);
			}
			else if (available_width - max_length > DISPLAY_WIDTH_MODE_3)
			{
				output_buffer_printf(&frame, "%s", g_vt_green);
				output_buffer_printf(&frame, "%-13s", "|Voltage(V)");
				output_buffer_printf(&frame, "%s", g_vt_yellow);
				output_buffer_printf(&frame, "%s", "|Current(mA)/");
				output_buffer_printf(&frame, "%s", g_vt_back_enable);
				output_buffer_printf(&frame, "%s", "(uA)");
				output_buffer_printf(&frame, "%s", g_vt_back_default);
				output_buffer_printf(&frame, "%13s", " ");
				output_buffer_printf(&frame, "%s", g_vt_kcyn);
				output_buffer_printf(&frame, "%s", "|Power(mWatt)/");
				output_buffer_printf(&frame, "%s", g_vt_back_enable);
				output_buffer_printf(&frame, "%s", "(uWatt)");
				output_buffer_printf(&frame, "%s", g_vt_back_default);
				output_buffer_printf(&frame, "%9s", " ");
				output_buffer_printf(&frame, "%s", g_vt_red);
				output_buffer_printf(&frame, "%-6s", "|Max Range Sel(mA)");
				output_buffer_printf(&frame, "%s\n", g_vt_clear_line);
				output_buffer_printf(&frame, "%s", g_vt_default);
				output_buffer_padding(&frame, "location", location_length);
				output_buffer_printf(&frame, "%s", g_vt_green);

				output_buffer_printf(&frame, "|%-5s %-5s", "now", "avg");
				output_buffer_printf(&frame, "%s", g_vt_yellow);
				output_buffer_printf(&frame, " |%-6s %-6s %-7s %-6s", "now", setting->use_rms ? "rms" : "avg", "max", "min");
				output_buffer_printf(&frame, "%s", g_vt_kcyn);

				output_buffer_printf(&frame, " |%-6s %-6s %-7s %-6s", "now", setting->use_rms ? "rms" : "avg", "max", "min");
				output_buffer_printf(&frame, "%s", g_vt_red);
				output_buffer_printf(&frame, "%-s", " |Range1     |Range2");
				output_buffer_printf(&frame, "%s\n", g_vt_clear_line);
				output_buffer_printf(&frame, "%s", g_vt_default);
			}
			else if (available_width - max_length > DISPLAY_WIDTH_MODE_2)
			{
				output_buffer_printf(&frame, "%s", g_vt_green);
				output_buffer_printf(&frame, "%-11s", "|Voltage(V)");
				output_buffer_printf(&frame, "%s", g_vt_yellow);
				output_buffer_printf(&frame, "%s", "|Current(mA)/");
				output_buffer_printf(&frame, "%s", g_vt_back_enable);
				output_buffer_printf(&frame, "%s", "(uA)");
				output_buffer_printf(&frame, "%s", g_vt_back_default);
				output_buffer_printf(&frame, "%s", g_vt_kcyn);
				output_buffer_printf(&frame, "%s", "|Power(mWatt)/");
				output_buffer_printf(&frame, "%s", g_vt_back_enable);
				output_buffer_printf(&frame, "%s", "(uWatt)");
				output_buffer_printf(&frame, "%s", g_vt_back_default);
				output_buffer_printf(&frame, "%s", "         ");
				output_buffer_printf(&frame, "%s", g_vt_red);
				output_buffer_printf(&frame, "%-6s", "|Max Range Sel(mA)");
				output_buffer_printf(&frame, "%s\n", g_vt_clear_line);
				output_buffer_printf(&frame, "%s", g_vt_default);
				output_buffer_padding(&frame, "location", location_length);
				output_buffer_printf(&frame, "%s", g_vt_green);
				output_buffer_printf(&frame, "|%-5s %-5s", "now", "avg");
				output_buffer_printf(&frame, "%s", g_vt_yellow);
				output_buffer_printf(&frame, " |%-6s %-6s", "now", setting->use_rms ? "rms" : "avg");
				output_buffer_printf(&frame, "%s", g_vt_kcyn);
				output_buffer_printf(&frame, " |%-6s %-6s %-7s %-6s", "now", setting->use_rms ? "rms" : "avg", "max", "min");
				output_buffer_printf(&frame, "%s", g_vt_red);
				output_buffer_printf(&frame, "%-s", " |Range1     |Range2");
				output_buffer_printf(&frame, "%s\n", g_vt_clear_line);
				output_buffer_printf(&frame, "%s", g_vt_default);
			}
			else
			{
				output_buffer_printf(&frame, "%s", g_vt_green);

				output_buffer_printf(&frame, "%-13s", "|Voltage(V)");
				output_buffer_printf(&frame, "%s", g_vt_yellow);

				output_buffer_printf(&frame, "%s", "|Current(mA)/");
				output_buffer_printf(&frame, "%s", g_vt_back_enable);
				output_buffer_printf(&frame, "%s", "(uA)");
				output_buffer_printf(&frame, "%s", g_vt_back_default);
				output_buffer_printf(&frame, "%s", g_vt_kcyn);

				output_buffer_printf(&frame, "%s", "|Power(mW)/");
				output_buffer_printf(&frame, "%s", g_vt_back_enable);
				output_buffer_printf(&frame, "%s", "(uW)");
				output_buffer_printf(&frame, "%s", g_vt_back_default);
				output_buffer_printf(&frame, "%s", g_vt_red);
				output_buffer_printf(&frame, "%-6s", "|Max Range Sel(mA)");
				output_buffer_printf(&frame, "%s\n", g_vt_clear_line);
				output_buffer_printf(&frame, "%s", g_vt_default);
				output_buffer_padding(&frame, "location", location_length);
				output_buffer_printf(&frame, "%s", g_vt_green);
				output_buffer_printf(&frame, "|%-5s %-5s", "now", "avg");
				output_buffer_printf(&frame, "%s", g_vt_yellow);
				output_buffer_printf(&frame, " |%-6s %-6s", "now", setting->use_rms ? "rms" : "avg");
				output_buffer_printf(&frame, "%s", g_vt_kcyn);
				output_buffer_printf(&frame, " |%-6s %-6s", "now", setting->use_rms ? "rms" : "avg");
				output_buffer_printf(&frame, "%s", g_vt_red);
				output_buffer_printf(&frame, "%-s", " |Range1     |Range2");
				output_buffer_printf(&frame, "%s\n", g_vt_clear_line);
				output_buffer_printf(&frame, "%s", g_vt_default);
			}
			output_buffer_padding(&frame, "---------------------------------------------------------------------------------------------------------------------------------------------------------", available_width);

			for (int m = 1; m < n + 1; m++)
			{
				int k = lookup_power_index(showid_index, m);
				if (k < 0)
					continue;
				if (pavg[k] == 0 && times > 5)
					continue;

				//output_buffer_printf(&frame, "%-10s|",board->mappings[k].name);
				output_buffer_printf(&frame, "%s", g_vt_default);
				if (sr_level[k] > -1)
				{
					if (m < 27)
						output_buffer_printf(&frame, "%c ", 65 + m - 1);//print corresponding letters, start with A
					else
						output_buffer_printf(&frame, "%c ", 97 + m - 27);//print corresponding letters, start with a
				}
				else
				{
					output_buffer_printf(&frame, "  ");
				}

				if (range_level[k] == 0x01 || range_level[k] == 0x11)
					output_buffer_printf(&frame, "*");
				output_buffer_padding(&frame, board->mappings[k].name, max_length);

				output_buffer_printf(&frame, "%s", g_vt_green);
				if (!(range_level[k] == 0x01 || range_level[k] == 0x11) && range_control)
					output_buffer_printf(&frame, " ");
				output_buffer_printf(&frame, " |");

				output_buffer_printf(&frame, "%s", g_vt_green);
				output_buffer_printf(&frame, "%-5.2f ", vnow[k]);
				output_buffer_printf(&frame, "%-5.2f ", vavg[k]);
				if (available_width - max_length > DISPLAY_WIDTH_MODE_4)
				{
					output_buffer_printf(&frame, "%-5.2f ", vmax[k]);
					output_buffer_printf(&frame, "%-5.2f ", vmin[k]);
				}

				output_buffer_printf(&frame, "%s", g_vt_yellow);
				output_buffer_printf(&frame, "|");

				if(range_level[k] == 0x01 || range_level[k] == 0x11)
					output_buffer_printf(&frame, "%s", g_vt_back_enable);
				output_buffer_printf(&frame, "%s", g_vt_yellow);

				if (range_control != 2)
				{
					output_buffer_printf(&frame, "%-6.2f ", cnow[k]);
					output_buffer_printf(&frame, "%-6.2f ", cavg[k]);
					if (available_width - max_length > DISPLAY_WIDTH_MODE_3)
					{
						output_buffer_printf(&frame, "%-7.2f ", cmax[k]);
						output_buffer_printf(&frame, "%-6.2f ", cmin[k]);
					}
				}
				else
				{
					output_buffer_printf(&frame, "%-9.2f ", cnow[k]);
					output_buffer_printf(&frame, "%-9.2f ", cavg[k]);
					if (available_width - max_length > DISPLAY_WIDTH_MODE_3)
					{
						output_buffer_printf(&frame, "%-9.2f ", cmax[k]);
						output_buffer_printf(&frame, "%-9.2f ", cmin[k]);
					}
				}

				output_buffer_printf(&frame, "%s", g_vt_kcyn);
				output_buffer_printf(&frame, "|");

				output_buffer_printf(&frame, "%s", g_vt_kcyn);
				if (range_control != 2)
				{
					output_buffer_printf(&frame, "%-6.2f ", pnow[k]);
					output_buffer_printf(&frame, "%-6.2f ", pavg[k]);
					if (available_width - max_length > DISPLAY_WIDTH_MODE_2)
					{
						output_buffer_printf(&frame, "%-7.2f ", pmax[k]);
						output_buffer_printf(&frame, "%-6.2f ", pmin[k]);
					}
				}
				else
				{
					output_buffer_printf(&frame, "%-10.2f ", pnow[k]);
					output_buffer_printf(&frame, "%-10.2f ", pavg[k]);
					if (available_width - max_length > DISPLAY_WIDTH_MODE_2)
					{
						output_buffer_printf(&frame, "%-10.2f ", pmax[k]);
						output_buffer_printf(&frame, "%-10.2f ", pmin[k]);
					}
				}
				if(range_level[k] == 0x01 || range_level[k] == 0x11)
					output_buffer_printf(&frame, "%s", g_vt_back_default);

				output_buffer_printf(&frame, "%s", g_vt_red);
				if (sr_level[k] == -1)
				{
					output_buffer_printf(&frame, "|[*]%-8.2f", cur_range[k]);
				}
				else
				{
					output_buffer_printf(&frame, "|%s[%s]%-8.2f %s[%s]%-8.2f", sr_level[k] ? g_vt_red : g_vt_dark_red,
									     sr_level[k] ? "*" : " ",
									     sr_level[k] ? cur_range[k] : unused_range[k],
									     sr_level[k] ? g_vt_dark_red : g_vt_red,
									     sr_level[k] ? " " : "*",
									     sr_level[k] ? unused_range[k] : cur_range[k]);
				}

				output_buffer_printf(&frame, "%s\n", g_vt_clear_line);

				if (sr_level[k] != -1 && setting->autoranging) // auto switch the range
				{
					double min = cur_range[k] > unused_range[k] ? unused_range[k] : cur_range[k];
					double max = cur_range[k] < unused_range[k] ? unused_range[k] : cur_range[k];
					double scale = 1;
					if (range_level[k] == 0x01 || range_level[k] == 0x11)
					{
						scale = 1000;
					}
					if (((cnow[k] <= (min * scale)) && ((max * scale) == (cur_range[k] * scale))) ||
					    ((cnow[k] >= (min * 0.95 * scale)) && ((min * scale) == (cur_range[k] * scale))))
					{
						if (k < MAX_NUMBER_OF_MAPPING && k >= 0)
						{
							strcpy(sr_name, "SR_");
							if (board->mappings[k].name == NULL)
								goto err_out;
							strcat(sr_name, board->mappings[k].name);
GET_PATH4:
							if (get_path(sr_path, sr_name, board) != -1)
							{
								end_point = build_device_linkedlist_smart(&head, sr_path, head, previous_path);
								strcpy(previous_path, sr_path);
								if (end_point == NULL)
								{
									output_buffer_printf(&frame, "monitor:failed to build device linkedlist\n");
									goto err_out;
								}
								struct gpio_device *gd = end_point;
								unsigned char data;
								get_gpiod(gd, &data);

								if (data == 0)
									set_gpiod(gd, 1);
								else
									set_gpiod(gd, 0);

								msleep(2);
								reset_flag = 1; // to force refresh sr_level, if some rails share SR_ pin
							}

							if (strncmp(sr_name, "SR_", 3) == 0)
							{
								strcpy(sr_name, "SRD_");
								strcat(sr_name, board->mappings[k].name);
								goto GET_PATH4;
							}
						}
					}
				}
			}
			//then display group
			int max_group_length = 17;
			if (num_of_groups > 0)
			{
				//display groups
				output_buffer_printf(&frame, "%s", g_vt_default);
				// output_buffer_printf(&frame, "\n\n");
				output_buffer_padding(&frame, "---------------------------------------------------------------------------------------------------------------------------------------------------------", available_width);
				output_buffer_padding(&frame, " ", max_group_length + 1);
				output_buffer_printf(&frame, "%s", g_vt_kcyn);
				output_buffer_printf(&frame, "|Power(mWatt)");
				output_buffer_printf(&frame, "%s\n", g_vt_clear_line);
				output_buffer_printf(&frame, "%s", g_vt_default);
				output_buffer_padding(&frame, "group", max_group_length);
				output_buffer_printf(&frame, "%s", g_vt_kcyn);
				if(range_control)
					output_buffer_printf(&frame, " |%-9s %-9s %-9s %-9s", "now", setting->use_rms ? "rms" : "avg", "max", "min");
				else
					output_buffer_printf(&frame, " |%-6s %-6s %-6s %-6s", "now", setting->use_rms ? "rms" : "avg", "max", "min");
				output_buffer_printf(&frame, "%s", g_vt_default);
				output_buffer_printf(&frame, " |Group members%s\n", g_vt_clear_line);
				output_buffer_printf(&frame, "%s", g_vt_default);
				output_buffer_padding(&frame, "---------------------------------------------------------------------------------------------------------------------------------------------------------", available_width);
			}
			for (int k = 0; k < num_of_groups; k++)
			{
				output_buffer_padding(&frame, groups[k].name, max_group_length);
				output_buffer_printf(&frame, "%s", g_vt_kcyn);
				output_buffer_printf(&frame, " |");
				if(range_control)
				{
					output_buffer_printf(&frame, "%-9.4f ", groups[k].sum);
					output_buffer_printf(&frame, "%-9.4f ", groups[k].avg);
					output_buffer_printf(&frame, "%-9.4f ", groups[k].max);
					output_buffer_printf(&frame, "%-9.4f", groups[k].min);
				}
				else
				{
					output_buffer_printf(&frame, "%-6.2f ", groups[k].sum);
					output_buffer_printf(&frame, "%-6.2f ", groups[k].avg);
					output_buffer_printf(&frame, "%-6.2f ", groups[k].max);
					output_buffer_printf(&frame, "%-6.2f", groups[k].min);
				}
				output_buffer_printf(&frame, "%s", g_vt_default);
				output_buffer_printf(&frame, " |");
				// output_buffer_printf(&frame, "  ");
				if(range_control)
				{
					if (strlen(groups[k].member_list) < (size_t)(monitor_size(GET_COLUMN) - max_group_length - 42))
						output_buffer_printf(&frame, "%s%s\n", groups[k].member_list, g_vt_clear_line);
					else
					{
						output_buffer_padding(&frame, groups[k].member_list, monitor_size(GET_COLUMN) - max_group_length - 42 - 10);
						output_buffer_printf(&frame, "...%s\n", g_vt_clear_line);
					}
				}
				else
				{
					if (strlen(groups[k].member_list) < (size_t)(monitor_size(GET_COLUMN) - max_group_length - 30))
						output_buffer_printf(&frame, "%s%s\n", groups[k].member_list, g_vt_clear_line);
					else
					{
						output_buffer_padding(&frame, groups[k].member_list, monitor_size(GET_COLUMN) - max_group_length - 30 - 10);
						output_buffer_printf(&frame, "...%s\n", g_vt_clear_line);
					}
				}
			}

			//output_buffer_printf(&frame, "width: %d \n",monitor_size(GET_COLUMN));
			output_buffer_printf(&frame, "%s\n", g_vt_clear_line);
			output_buffer_printf(&frame, "%s", g_vt_default);
			unsigned long now;
			get_msecond(&now);
			int cap_interval;
			if (setting->temperature)
				output_buffer_printf(&frame, "SoC Temp: %.3f °C   ", degrees);
			output_buffer_printf(&frame, "Capture time:");
			cap_interval = now - avgstart;
			if (cap_interval > 10000)
				output_buffer_printf(&frame, "   %s:%.3fs      ", setting->use_rms ? "RMS" : "Avg", cap_interval / 1000.0);
			else
				output_buffer_printf(&frame, "   %s:%dms      ", setting->use_rms ? "RMS" : "Avg", cap_interval);
			cap_interval = now - maxminstart;
			if (cap_interval > 10000)
				output_buffer_printf(&frame, "MinMax:%.3fs      ", cap_interval / 1000.0);
			else
				output_buffer_printf(&frame, "MinMax:%dms      ", cap_interval);

			if (available_width < 106)
				output_buffer_printf(&frame, "\n                ");

			if (last_display != 0)
				output_buffer_printf(&frame, "Display freq: %.2fHz      Total sampling times: %ld%s\n", (1000.0 / interval), times, g_vt_clear_line);
		}
		output_buffer_flush(&frame);

		if (candisplay == 1 && setting->dump == 1)
		{
			unsigned long now;
			get_msecond(&now);
			printf("Dump data to \"%s\" for %ldms, %ld times, %ld times/sec%s\n", setting->dumpname, now - start, times, 1000 / ((now - start) / times), g_vt_clear_line);
			if (setting->nodisplay == 1)
				printf("Ctrl-C to exit...%s\n", g_vt_clear_line);
			printf("%s\n", g_vt_clear_line);
		}

		ch = catch_input_char();

		if (setting->nodisplay == 0 && candisplay == 1 && available_height >= 43)
		{
			printf("Hot-key: 1=reset %s; 2=reset MaxMin; 3=reset %s and MaxMin; 4=switch show mA/auto/uA;%s\n",
						setting->use_rms ? "RMS" : "Avg", setting->use_rms ? "RMS" : "Avg", g_vt_clear_line);
			printf("         5=reset board; 6=resume the board; Ctrl-C to exit...%s\n", g_vt_clear_line);
			printf("press the letter on keyboard to control coresponding extra sense resistor(Extra SR)%s\n", g_vt_clear_line);
			printf("pressed %s(Please pay attention to letter case)%s: %c%s\n", g_vt_red, g_vt_default, ch, g_vt_clear_line);
		}
		else if (setting->nodisplay == 0 && candisplay == 1 && available_height < 43 && setting->rangefixed == 0)
		{
			printf("press letter to switch sense resistor%s(Please pay attention to letter case)%s; Ctrl-C to exit...%s\n", g_vt_red, g_vt_default, g_vt_clear_line);
		}
		if (isxdigit(ch) && !setting->nodisplay)
		{
			int hotkey_index = (int)ch - '0';
			int bootmodenum = 0;
			int input_num = 0;
			switch (hotkey_index)
			{
			case 1:
				for (int k = 0; k < n; k++)
				{
					cavg[k] = 0;
					vavg[k] = 0;
					pavg[k] = 0;
					data_size[k] = 0;
				}
				for (int k = 0; k < num_of_groups; k++)
				{
					groups[k].avg = 0;
					groups[k].avg_data_size = 0;
				}
				get_msecond(&avgstart);
				if (setting->dump == 1 && !setting->pmt)
					fprintf(fptr, "HOT-KEY %d PRESSED: Reset AVG value\n", hotkey_index);
				break;
			case 2:
				for (int k = 0; k < n; k++)
				{
					cmin[k] = 99999;
					vmin[k] = 99999;
					pmin[k] = 99999;
					cmax[k] = 0;
					vmax[k] = 0;
					pmax[k] = 0;
				}
				for (int k = 0; k < num_of_groups; k++)
				{
					groups[k].max = 0;
					groups[k].min = 99999;
				}
				get_msecond(&maxminstart);
				if (setting->dump == 1 && !setting->pmt)
					fprintf(fptr, "HOT-KEY %d PRESSED: Reset MAXMIN value\n", hotkey_index);
				break;
			case 3:
				for (int k = 0; k < n; k++)
				{
					cavg[k] = 0;
					vavg[k] = 0;
					pavg[k] = 0;
					data_size[k] = 0;
					cmin[k] = 99999;
					vmin[k] = 99999;
					pmin[k] = 99999;
					cmax[k] = 0;
					vmax[k] = 0;
					pmax[k] = 0;
				}
				for (int k = 0; k < num_of_groups; k++)
				{
					groups[k].avg = 0;
					groups[k].avg_data_size = 0;
					groups[k].max = 0;
					groups[k].min = 99999;
				}
				get_msecond(&maxminstart);
				if (setting->dump == 1 && !setting->pmt)
					fprintf(fptr, "HOT-KEY %d PRESSED: Reset AVG and MAXMIN value\n", hotkey_index);
				avgstart = maxminstart;
				break;
			case 4:
				if (!setting->dump_statistics)
				{
					range_control++;
					if (range_control > 2)
						range_control = 0;
				}
				break;
			case 5:
				bootmodenum = lsbootmode(setting, LSBOOTMODE_SHOWID);

				printf("Enter   boot from BOOT SWITCH%s\n", g_vt_clear_line);
				printf("\nPlease select the boot mode after reset: ");
				if (!setting->nodisplay)
					input_num = catch_input_char_block() - '0';

				setting->boot_mode_hex = board->boot_modes[input_num].boot_mode_hex;
				if (board->boot_configs != NULL)
				{
					for (int bootcfg_n = 0; bootcfg_n < MAX_BOOT_CONFIG_BYTE; bootcfg_n++)
					{
						setting->boot_config_hex[bootcfg_n] = board->boot_configs[input_num].boot_config_hex[bootcfg_n];
					}
				}
				if (input_num >= bootmodenum || input_num < 0)
				{
					printf("Will boot from BOOT SWITCH, input=0x%x%s\n", input_num, g_vt_clear_line);
					setting->boot_mode_hex = -1;
					if (setting->dump == 1 && !setting->pmt)
						fprintf(fptr, "HOT-KEY %d PRESSED: Reset the board from BOOT SWITCH\n", hotkey_index);
				}
				else
				{
					if (setting->dump == 1 && !setting->pmt)
						fprintf(fptr, "HOT-KEY %d PRESSED: Reset the board from %s\n", hotkey_index, board->boot_modes[input_num].name);
				}

				reset(setting);
				ft4232h_i2c_remove_all(enable_exit_handler);
				strcpy(previous_path, "");

				msleep(300); //wait PMIC power on

				printf("reset Avg/Max/Min values%s\n", g_vt_clear_line);
				//reset AVG/MIN/MAX
				for (int k = 0; k < n; k++)
				{
					cavg[k] = 0;
					vavg[k] = 0;
					pavg[k] = 0;
					data_size[k] = 0;
					cmin[k] = 99999;
					vmin[k] = 99999;
					pmin[k] = 99999;
					cmax[k] = 0;
					vmax[k] = 0;
					pmax[k] = 0;
				}
				get_msecond(&maxminstart);
				avgstart = maxminstart;
				reset_flag = 1;

				break;
			case 6:
				printf("\nSimulate pressing the ON/OFF button once shortly%s\n", g_vt_clear_line);
				onoff(setting, 500, DONT_INIT);
				if (setting->dump == 1 && !setting->pmt)
					fprintf(fptr, "HOT-KEY %d PRESSED: Resume the board\n", hotkey_index);
				break;
			default:
				break;
			}
		}

		if (ch == ':') // special character used to know that data received by the BCU software should be transferred to the PTC device
		{
			int num = 0;
			long unsigned int start_time = 0;
			long unsigned int time = 0;
			get_msecond(&start_time);
			while ((ch = catch_input_char()) != '\n')
			{
				if (ch >= '0' && ch <= '9')
				{
					num = num * 10 + (ch - '0');
				}
				get_msecond(&time);
				if ((time - start_time) > 500)
					break; // timeout 500ms
			}
			setting->ptc_temp = num / 100.0;
			ptc_set_current_temperature(setting);
		}

		if (isalpha(ch) && setting->rangefixed == 0 && !setting->nodisplay)
		{
			int sr_index;
			// ch = toupper(ch);
			ch = (int)ch - 64;
			if (ch < 27)
				sr_index = lookup_power_index(showid_index, (int)ch);//is the ascii code for letter A
			else
			{
				sr_index = lookup_power_index(showid_index, (int)ch - 32 + 26);//is the ascii code for letter a
			}
			if (sr_index < MAX_NUMBER_OF_MAPPING && sr_index >= 0)
			{
				strcpy(sr_name, "SR_");
				if (board->mappings[sr_index].name == NULL)
					goto err_out;
				strcat(sr_name, board->mappings[sr_index].name);
GET_PATH3:
				if (get_path(sr_path, sr_name, board) != -1)
				{
					end_point = build_device_linkedlist_smart(&head, sr_path, head, previous_path);
					strcpy(previous_path, sr_path);
					if (end_point == NULL) {
						printf("monitor:failed to build device linkedlist\n");
						goto err_out;
					}
					struct gpio_device* gd = end_point;
					unsigned char data;
					get_gpiod(gd, &data);

					if (data == 0)
						set_gpiod(gd, 1);
					else
						set_gpiod(gd, 0);

					msleep(2);
					// sr_level[sr_index] = (!data == 0) ? 0 : 1;
					reset_flag = 1; //to force refresh sr_level, if some rails share SR_ pin
				}

				if (strncmp(sr_name, "SR_", 3) == 0)
				{
					strcpy(sr_name, "SRD_");
					strcat(sr_name, board->mappings[sr_index].name);
					goto GET_PATH3;
				}
			}
		}
		// if (!isalpha(ch))
		// 	msleep(100);
		printf("%s", g_vt_clear_remain);
#endif
	}

	monitor_terminal_leave();
	free_device_linkedlist_backward(end_point);
	if (setting->dump == 1)
	{
		if (GV_MONITOR_TERMINATED && setting->dump_statistics && !setting->pmt)
		{
			fprintf(fptr, "AVG%s", setting->use_rms ? "(RMS for current)" : "");
			for (int m = 0; m < n + 1; m++)
			{
				int k = lookup_power_index(showid_index, m);
				if (k < 0)
					continue;
				if (board->mappings[k].initinfo != 0)
				{
					if (!setting->pmt)
						fprintf(fptr, ",%lf,%lf", vavg[k], cavg[k]);
					else
						fprintf(fptr, ",%lf,%lf,%lf", vavg[k], cavg[k], pavg[k]);
				}
			}
			for (int k = 0; k < num_of_groups; k++)
			{
				fprintf(fptr, ",%lf", groups[k].avg);
			}
			fprintf(fptr, "\n");

			fprintf(fptr, "MAX");
			for (int m = 0; m < n + 1; m++)
			{
				int k = lookup_power_index(showid_index, m);
				if (k < 0)
					continue;
				if (board->mappings[k].initinfo != 0)
				{
					if (!setting->pmt)
						fprintf(fptr, ",%lf,%lf", vmax[k], cmax[k]);
					else
						fprintf(fptr, ",%lf,%lf,%lf", vmax[k], cmax[k], pmax[k]);
				}
			}
			for (int k = 0; k < num_of_groups; k++)
			{
				fprintf(fptr, ",%lf", groups[k].max);
			}
			fprintf(fptr, "\n");

			fprintf(fptr, "MIN");
			for (int m = 0; m < n + 1; m++)
			{
				int k = lookup_power_index(showid_index, m);
				if (k < 0)
					continue;
				if (board->mappings[k].initinfo != 0)
				{
					if (!setting->pmt)
						fprintf(fptr, ",%lf,%lf", vmin[k], cmin[k]);
					else
						fprintf(fptr, ",%lf,%lf,%lf", vmin[k], cmin[k], pmin[k]);
				}
			}
			for (int k = 0; k < num_of_groups; k++)
			{
				fprintf(fptr, ",%lf", groups[k].min);
			}
			fprintf(fptr, "\n");
		}
		fclose(fptr);
	}
	printf("%s", g_vt_clear);
	printf("%s", g_vt_home);
#endif
	free(pac193x_group_path);
	output_buffer_free(&frame);
	return;

err_out:
	monitor_terminal_leave();
	free_device_linkedlist_backward(end_point);
	if (fptr)
		fclose(fptr);
	free(pac193x_group_path);
	output_buffer_free(&frame);
}

#if defined(linux) || defined(__APPLE__)
#include <arpa/inet.h>
#include <sys/socket.h>
#endif

#define PORT 65432

char *iso8601(char *local_time)
{
	time_t t_time;
	struct tm *t_tm;
 
	t_time = time(NULL);
	t_tm = localtime(&t_time);
	if (t_tm == NULL)
		return NULL;
 
	if (strftime(local_time, 32, "%FT%T%z", t_tm) == 0)
		return NULL;

	local_time[25] = local_time[24];
	local_time[24] = local_time[23];
	local_time[22] = ':';
	local_time[26] = '\0';
	return local_time;
}

static int server_monitor(struct options_setting* setting)
{
	signal(SIGINT, handle_sigint);
	setting->no_release_pins = 1;
	struct board_info* board = get_board(setting->board);
	if (board == NULL) {
		// printf("entered board model are not supported.\n");
		return -1;
	}

	int ret = 0;

	char previous_path[MAX_PATH_LENGTH];
	void* head = NULL;
	void* end_point = NULL;
	char (*pac193x_group_path)[MAX_PATH_LENGTH] = NULL;

	double voltage = 0;
	double current = 0;
	double power = 0;
	char sr_path[MAX_PATH_LENGTH];

	char sr_name[100];
	unsigned long start;
	get_msecond(&start);
	unsigned long times = 1;
	FILE* fptr = NULL;
	int reset_flag = 0;

	int serverSocket;

	struct sockaddr_in server_addr;
	struct sockaddr_in clientAddr;
	int addr_len = sizeof(clientAddr);
	int client;
	char sendbuf[4096] = { 0 };
	char recvbuf[4096] = { 0 };
	int iDataNum;
	char logtime[32] = { 0 };
	int accepted;
	int showid_index[MAX_SHOW_ID];

	build_power_index_table(board, showid_index);

#ifdef _WIN32
	WSADATA wsaData;
	unsigned long ul = 1;
	// Initialize Winsock
	ret = WSAStartup(MAKEWORD(2, 2), &wsaData);
	if (ret != 0) {
		printf("WSAStartup failed with error: %d\n", ret);
		return 1;
	}
#endif

	serverSocket = socket(AF_INET, SOCK_STREAM, 0);
#ifdef _WIN32
	if (serverSocket == INVALID_SOCKET)
	{
		printf("socket failed with error: %ld\n", WSAGetLastError());
		WSACleanup();
#else
	if (serverSocket < 0)
	{
		perror("socket");
#endif
		return -1;
	}

#ifdef _WIN32
	ret = ioctlsocket(serverSocket, FIONBIO, (unsigned long*)&ul);
	if (ret == SOCKET_ERROR)
	{
		printf("ioctlsocket failed with error: %d\n", WSAGetLastError());
		closesocket(serverSocket);
		WSACleanup();
		return -10;
	}
#endif

	memset(&server_addr, 0, sizeof(server_addr));

	server_addr.sin_family = AF_INET;
	server_addr.sin_port = htons(PORT);
	server_addr.sin_addr.s_addr = htonl(INADDR_ANY);

#ifdef _WIN32
	{
		BOOL reuse = TRUE;

		setsockopt(serverSocket, SOL_SOCKET, SO_REUSEADDR,
			   (const char*)&reuse, sizeof(reuse));
	}
#else
	{
		int reuse = 1;

		setsockopt(serverSocket, SOL_SOCKET, SO_REUSEADDR,
			   &reuse, sizeof(reuse));
	}
#endif

	ret = bind(serverSocket, (struct sockaddr*)&server_addr, sizeof(server_addr));
#ifdef _WIN32
	if (ret == SOCKET_ERROR)
	{
		printf("bind failed with error: %d\n", WSAGetLastError());
		closesocket(serverSocket);
		WSACleanup();
#else
	if (ret < 0)
	{
		perror("connect");
#endif
		return -11;
	}

	ret = listen(serverSocket, 5);
#ifdef _WIN32
	if (ret == SOCKET_ERROR)
	{
		printf("listen failed with error: %d\n", WSAGetLastError());
		closesocket(serverSocket);
		WSACleanup();
#else
	if (ret < 0)
	{
		perror("listen");
#endif
		return -12;
	}

retry:
	printf("[%s] listening Port %d on all IPs.\n", iso8601(logtime), PORT);
	accepted = 0;
	do {
		client = accept(serverSocket, (struct sockaddr*)&clientAddr, (socklen_t*)&addr_len);
#ifdef _WIN32
		if (client == INVALID_SOCKET)
		{
			if (WSAGetLastError() != WSAEWOULDBLOCK)
			{
				printf("accept failed with error: %d\n", WSAGetLastError());
				closesocket(serverSocket);
				WSACleanup();
				return -10;
			}
#else
		if (client < 0)
		{
			perror("accept");
			return -10;
#endif
		}
		else
		{
			accepted = 1;
		}
	} while (!accepted);
	printf("[%s] IP is %s\n", iso8601(logtime), inet_ntoa(clientAddr.sin_addr));
	printf("[%s] Port is %d\n", iso8601(logtime), htons(clientAddr.sin_port));
	printf("[%s] Start collecting data...\n", iso8601(logtime));
	printf("[%s] Waiting request message...\n", iso8601(logtime));

	if (setting->dump == 1)
	{
		fptr = fopen(setting->dumpname, "w+");
		if (fptr == NULL)
		{
			printf("\nOpen file ERROR!\nPlease check if the \"%s\" file is still opened.\nExit...\n", setting->dumpname);
			return -1;
		}

		/*print first row*/
		int i = 1, index_n;
		fprintf(fptr, "time(ms)");
		index_n = lookup_power_index(showid_index, i);
		while (index_n != -1)
		{
			if (board->mappings[index_n].type == power && board->mappings[index_n].initinfo != 0)
			{
				if (!setting->pmt)
					fprintf(fptr, ",%s voltage(V),%s current(mA)", board->mappings[index_n].name, board->mappings[index_n].name);
				else
					fprintf(fptr, ",%s voltage(V),%s current(mA),%s power(mW)", board->mappings[index_n].name, board->mappings[index_n].name, board->mappings[index_n].name);
			}
			i++;
			index_n = lookup_power_index(showid_index, i);
		}
	}

	int n = 0; //n is the number of variables need to be measured
	int index = 0;
	while (board->mappings[index].name != NULL)
	{
		if (board->mappings[index].type == power)
			n++;
		index++;
	}
	//ideally I should be able to use n as the size of array, but Visual studio does not allow variable length array declaration...
	// so MAX_NUMBER_OF_MAPPING maximum variables for now...I could use dynamic memory allocation instead, but then I will have to free it one by one in the end..
	double vnow[MAX_NUMBER_OF_MAPPING]; double vavg[MAX_NUMBER_OF_MAPPING]; double vmax[MAX_NUMBER_OF_MAPPING]; double vmin[MAX_NUMBER_OF_MAPPING];
	double cavg[MAX_NUMBER_OF_MAPPING]; double cmax[MAX_NUMBER_OF_MAPPING]; double cmin[MAX_NUMBER_OF_MAPPING];
	double pnow[MAX_NUMBER_OF_MAPPING]; double pavg[MAX_NUMBER_OF_MAPPING]; double pmax[MAX_NUMBER_OF_MAPPING]; double pmin[MAX_NUMBER_OF_MAPPING];
	double data_size[MAX_NUMBER_OF_MAPPING];
	double pavg_server_data_size[MAX_NUMBER_OF_MAPPING];
	double cnow_fwrite[MAX_NUMBER_OF_MAPPING];
	double pnow_fwrite[MAX_NUMBER_OF_MAPPING];
	int sr_level[MAX_NUMBER_OF_MAPPING];
	int range_control = 0;
	int range_level[MAX_NUMBER_OF_MAPPING] = {0};
	double pavg_server[MAX_NUMBER_OF_MAPPING];


	//initialize
	for (int i = 0; i < MAX_NUMBER_OF_MAPPING; i++)
	{
		vavg[i] = 0; vmax[i] = 0; vmin[i] = 99999;
		cavg[i] = 0; cmax[i] = 0; cmin[i] = 99999;
		pavg[i] = 0; pmax[i] = 0; pmin[i] = 99999;
		pavg_server[i] = 0;
		data_size[i] = 0;
		pavg_server_data_size[i] = 0;
	}
	//power groups
	struct group groups[MAX_NUMBER_OF_GROUP];
	groups_init(groups, MAX_NUMBER_OF_GROUP);

	int num_of_groups = parse_groups(groups, board);
	if (num_of_groups == -1)
		goto err_out;

	if (setting->dump == 1)
	{
		for (int i = 0; i < num_of_groups; i++)
		{
			fprintf(fptr, ",%s Power(mW)", board->power_groups[i].group_name);
		}
		fprintf(fptr, "\n");
	}

	//get first channels of all groups of rails
	int a = 0, pac_group_num = 0, last_pac_group = 0, pac_channel_num = 0;
	struct pac193x_reg_data pac_data[MAX_NUMBER_OF_POWER];
	pac193x_group_path = calloc(MAX_NUMBER_OF_POWER, sizeof(*pac193x_group_path));
	if (pac193x_group_path == NULL) {
		printf("monitor: failed to allocate group path table\n");
		goto err_out;
	}
	while (board->mappings[a].name != NULL)
	{
		if (board->mappings[a].type == power && board->mappings[a].initinfo != 0) //-------------------------------------------------------------------------
		{
			end_point = build_device_linkedlist_smart(&head, board->mappings[a].path, head, previous_path);
			strcpy(previous_path, board->mappings[a].path);

			if (end_point == NULL) {
				printf("monitor:failed to build device linkedlist\n");
				goto err_out;
			}
			struct power_device* pd = end_point;

			int now_pac_group = pd->power_get_group(pd);
			if(last_pac_group != now_pac_group)
			{
				strcpy(pac193x_group_path[now_pac_group - 1], board->mappings[a].path);
				pac_group_num++;
				last_pac_group = now_pac_group;
			}

			pac_channel_num++;

			if (setting->rangefixed == 1)
			{
				strcpy(sr_name, "SR_");
				strcat(sr_name, board->mappings[a].name);
				if (get_path(sr_path, sr_name, board) != -1)
				{
					end_point = build_device_linkedlist_smart(&head, sr_path, head, previous_path);
					strcpy(previous_path, sr_path);

					if (end_point == NULL) {
						printf("monitor:failed to build device linkedlist\n");
						goto err_out;
					}
					struct gpio_device* gd = end_point;
					if ((board->mappings[a].initinfo & 0x3) == 0)
					{
						sr_level[a] = 0;
						set_gpiod(gd, 0);
					}
					else if ((board->mappings[a].initinfo & 0x3) == 1)
					{
						sr_level[a] = 1;
						set_gpiod(gd, 1);
					}
				}
				else
				{
					sr_level[a] = -1;
				}
			}
			//get SR(sense resistor) switch logic level
			else
			{
				strcpy(sr_name, "SR_");
				strcat(sr_name, board->mappings[a].name);
				if (get_path(sr_path, sr_name, board) != -1)
				{
					end_point = build_device_linkedlist_smart(&head, sr_path, head, previous_path);
					strcpy(previous_path, sr_path);

					if (end_point == NULL) {
						printf("monitor:failed to build device linkedlist\n");
						goto err_out;
					}
					struct gpio_device* gd = end_point;
					unsigned char data;
					get_gpiod(gd, &data);

					if (data == 0)
						sr_level[a] = 0;
					else
						sr_level[a] = 1;
				}
				else
				{
					sr_level[a] = -1;
				}
			}
		}
		a++;
	}

	int pac_group_count = pac_group_num;
	for(a = 0; a < MAX_NUMBER_OF_POWER; a++)
	{
		if (strlen(pac193x_group_path[a]) < 10)
		{
			continue;
		}
		if (pac_group_count <= 0)
			break;
		end_point = build_device_linkedlist_smart(&head, pac193x_group_path[a], head, previous_path);
		strcpy(previous_path, pac193x_group_path[a]);

		if (end_point == NULL) {
			printf("monitor:failed to build device linkedlist\n");
			goto err_out;
		}
		struct power_device* pd = end_point;

		if (setting->use_bipolar)
			pd->power_write_bipolar(pd, 1);
		else
			pd->power_write_bipolar(pd, 0);

		//snapshot once to skip the first data that may not match the polarity configuration
		pd->power_set_snapshot(pd);

		pac_group_count--;
	}

#if 1
	while (!GV_MONITOR_TERMINATED)
	{
		//first refresh all pac1934's
		pac_group_count = pac_group_num;
		for(a = 0; a < MAX_NUMBER_OF_POWER; a++)
		{
			if (strlen(pac193x_group_path[a]) < 10)
			{
				continue;
			}
			if (pac_group_count <= 0)
				break;
			end_point = build_device_linkedlist_smart(&head, pac193x_group_path[a], head, previous_path);
			strcpy(previous_path, pac193x_group_path[a]);

			if (end_point == NULL) {
				printf("monitor:failed to build device linkedlist\n");
				goto err_out;
			}
			struct power_device* pd = end_point;

			pd->power_set_snapshot(pd);
			pac_group_count--;
		}
		if (pac_group_num < 4)
			msleep(1);
		int cannotacc = 0;
		pac_group_count = pac_group_num;
		for(a = 0; a < MAX_NUMBER_OF_POWER; a++)
		{
			if (pac_group_count <= 0)
				break;

			if (strlen(pac193x_group_path[a]) < 10)
			{
				continue;
			}
			end_point = build_device_linkedlist_smart(&head, pac193x_group_path[a], head, previous_path);
			strcpy(previous_path, pac193x_group_path[a]);

			if (end_point == NULL) {
				printf("monitor:failed to build device linkedlist\n");
				goto err_out;
			}
			struct power_device* pd = end_point;

			if (setting->use_hwfilter)
				pd->power_set_hwfilter(pd, 1);
			else
				pd->power_set_hwfilter(pd, 0);

			if (setting->use_bipolar)
				pd->power_set_bipolar(pd, 1);
			else
				pd->power_set_bipolar(pd, 0);

			int b;
			for (b = 0; b < 50; b++)
			{
				if (pd->power_get_data(pd, &pac_data[a]) >= 0)
				{
					break;
				}
				else {
					cannotacc = 1;
					msleep(1);
				}
			}
			if (b == 50)
			{
				printf("PAC1934 cannot access!\n");
				goto err_out;
			}
			else if(cannotacc == 1)
				break;
			pac_group_count--;
		}
		if(cannotacc == 1)
			continue;
		//calculate the value and store them in array
		int i = 0;//i is the index of all mappings
		while (board->mappings[i].name != NULL)
		{
			if (board->mappings[i].type == power && board->mappings[i].initinfo != 0)
			{
				if (reset_flag == 1)
				{
					strcpy(sr_name, "SR_");
					strcat(sr_name, board->mappings[i].name);
					if (get_path(sr_path, sr_name, board) != -1)
					{
						end_point = build_device_linkedlist_smart(&head, sr_path, head, previous_path);
						strcpy(previous_path, sr_path);

						if (end_point == NULL) {
							printf("monitor:failed to build device linkedlist\n");
							goto err_out;
						}
						struct gpio_device* gd = end_point;
						unsigned char data;
						get_gpiod(gd, &data);

						if (data == 0)
							sr_level[i] = 0;
						else
							sr_level[i] = 1;
					}
					else
					{
						sr_level[i] = -1;
					}
				}

				end_point = build_device_linkedlist_smart(&head, board->mappings[i].path, head, previous_path);
				strcpy(previous_path, board->mappings[i].path);

				if (end_point == NULL) {
					printf("monitor:failed to build device linkedlist\n");
					goto err_out;
				}
				struct power_device* pd = end_point;
				
				if(sr_level[i] == 0)
					pd->switch_sensor(pd, 1);
				else
					pd->switch_sensor(pd, 0);

				int group = pd->power_get_group(pd) - 1;
				int sensor = pd->power_get_sensor(pd) - 1;
				voltage = pac_data[group].vbus[sensor] - (pac_data[group].vsense[sensor] / 1000000);
				current = pac_data[group].vsense[sensor] / pd->power_get_cur_res(pd);
				cnow_fwrite[i] = current;
				pnow_fwrite[i] = current * voltage;

				if (range_control == 0)
				{
					range_level[i] = (char)(0 | range_level[i] << 4);  //mA
				}
				else if (range_control == 2)
				{
					current *= 1000;
					range_level[i] = (char)(1 | range_level[i] << 4);  //uA
				}
				else
				{
					if ( (!(range_level[i] & 0xf) && cavg[i] < 1) || ((range_level[i] & 0xf) && cavg[i] < 1000))
					{
						current *= 1000;
						range_level[i] = (char)(1 | range_level[i] << 4);  //uA
					}
					else
						range_level[i] = (char)(0 | range_level[i] << 4);  //mA
				}

				// cur_range[i] = pac_data[pd->power_get_group(pd) - 1].vsense[pd->power_get_sensor(pd) - 1];

				// printf("current %f\n", current);
				double power = current * voltage;
				vnow[i] = voltage;
				pnow[i] = power;
				pavg_server[i] = (pavg_server_data_size[i] * pavg_server[i] + power) / ((double)(pavg_server_data_size[i] + 1));
				if (range_level[i] == 0x0 || range_level[i] == 0x11)
				{
					vmin[i] = (voltage < vmin[i]) ? voltage : vmin[i];
					cmin[i] = (current < cmin[i]) ? current : cmin[i];
					pmin[i] = (power < pmin[i]) ? power : pmin[i];
					vmax[i] = (voltage > vmax[i]) ? voltage : vmax[i];
					cmax[i] = (current > cmax[i]) ? current : cmax[i];
					pmax[i] = (power > pmax[i]) ? power : pmax[i];
					vavg[i] = (data_size[i] * vavg[i] + voltage) / (double)(data_size[i] + 1);
					pavg[i] = (data_size[i] * pavg[i] + power) / ((double)(data_size[i] + 1));
				}
				else if (range_level[i] == 0x01)
				{
					vmin[i] = (voltage < vmin[i]) ? voltage : vmin[i];
					cmin[i] = (current < cmin[i] * 1000) ? current : cmin[i] * 1000;
					pmin[i] = (power < pmin[i] * 1000) ? power : pmin[i] * 1000;
					vmax[i] = (voltage > vmax[i]) ? voltage : vmax[i];
					cmax[i] = (current > cmax[i] * 1000) ? current : cmax[i] * 1000;
					pmax[i] = (power > pmax[i] * 1000) ? power : pmax[i] * 1000;
					cavg[i] *= 1000;
					vavg[i] = (data_size[i] * vavg[i] + voltage) / (double)(data_size[i] + 1);
					pavg[i] = (data_size[i] * pavg[i] * 1000 + power) / ((double)(data_size[i] + 1));
				} 
				else if (range_level[i] == 0x10)
				{
					vmin[i] = (voltage < vmin[i]) ? voltage : vmin[i];
					cmin[i] = (current < cmin[i] / 1000) ? current : cmin[i] / 1000;
					pmin[i] = (power < pmin[i] / 1000) ? power : pmin[i] / 1000;
					vmax[i] = (voltage > vmax[i]) ? voltage : vmax[i];
					cmax[i] = (current > cmax[i] / 1000) ? current : cmax[i] / 1000;
					pmax[i] = (power > pmax[i] / 1000) ? power : pmax[i] / 1000;
					cavg[i] /= 1000;
					vavg[i] = (data_size[i] * vavg[i] + voltage) / (double)(data_size[i] + 1);
					pavg[i] = (data_size[i] * pavg[i] / 1000 + power) / ((double)(data_size[i] + 1));
				}

				if (setting->use_rms)
				{
					cavg[i] = sqrt((data_size[i] * cavg[i] * cavg[i] + current * current) / (double)(data_size[i] + 1));
					pavg[i] = cavg[i] * vavg[i];
				}
				else
					cavg[i] = (data_size[i] * cavg[i] + current) / (double)(data_size[i] + 1);

				data_size[i] = data_size[i] + 1;
				pavg_server_data_size[i] = pavg_server_data_size[i] + 1;

			}
			i++;
		}

		if (reset_flag == 1)
			reset_flag = 0;

#if 1
		//get groups data
		for (int k = 0; k < num_of_groups; k++)
		{
			groups[k].sum = 0;
			for (int x = 0; x < groups[k].num_of_members; x++)
			{
				int mi = groups[k].member_index[x];
				if (range_level[mi] == 0x01 || range_level[mi] == 0x11)
					pnow[mi] /= 1000;
				groups[k].sum += pnow[mi];
			}
			groups[k].max = (groups[k].sum > groups[k].max) ? groups[k].sum : groups[k].max;
			groups[k].min = (groups[k].sum < groups[k].min) ? groups[k].sum : groups[k].min;
			groups[k].avg = (groups[k].avg_data_size * groups[k].avg + groups[k].sum) / (groups[k].avg_data_size + 1);
			groups[k].avg_data_size++;
		}
		//dump data to file
		if (setting->dump == 1)
		{
			unsigned long now;
			get_msecond(&now);
			fprintf(fptr, "%ld", (long)now - start);//add time before the first element
			for (int m = 0; m < n + 1; m++)
			{
				int k = lookup_power_index(showid_index, m);
				if (k < 0)
					continue;
				if (board->mappings[k].initinfo != 0)
				{
					if (!setting->pmt)
						fprintf(fptr, ",%lf,%lf", vnow[k], cnow_fwrite[k]);
					else
						fprintf(fptr, ",%lf,%lf,%lf", vnow[k], cnow_fwrite[k], pnow_fwrite[k]);
				}
			}
			for (int k = 0; k < num_of_groups; k++)
			{
				fprintf(fptr, ",%lf", groups[k].sum);
			}
			fprintf(fptr, "\n");
		}

#ifdef _WIN32
		iDataNum = recv(client, recvbuf, sizeof(recvbuf) - 1, 0);
#else
		iDataNum = recv(client, recvbuf, sizeof(recvbuf) - 1, MSG_DONTWAIT);
#endif
		if (iDataNum > 0)
		{
			recvbuf[iDataNum] = '\0';
			// printf("Received data: [%s]\n", recvbuf);
			if (strcmp(recvbuf, "data request") == 0)
			{
				char time[32] = {0};
				const char* timestamp = iso8601(time);
				size_t offset = 0;

				printf("[%s] Data Request.\n", iso8601(logtime));
				sendbuf[0] = '\0';
				if (timestamp != NULL)
				{
					int length = snprintf(sendbuf, sizeof(sendbuf),
							      "%s;", timestamp);
					if (length > 0 && (size_t)length < sizeof(sendbuf))
						offset = (size_t)length;
				}

				for (int m = 0; m < n + 1; m++)
				{
					int k = lookup_power_index(showid_index, m);
					char temp[32];
					int length;

					if (k < 0)
						continue;
					if (board->mappings[k].initinfo != 0)
					{
						if (snprintf(temp, sizeof(temp), "%lf",
							     pavg_server[k]) < 0)
							continue;
						length = snprintf(sendbuf + offset,
								  sizeof(sendbuf) - offset,
								  "%s:%s;",
								  board->mappings[k].name,
								  temp);
						if (length < 0 ||
						    (size_t)length >= sizeof(sendbuf) - offset)
							break;
						offset += (size_t)length;
					}
				}

				send(client, sendbuf, offset, 0);

				for (int i = 0; i < MAX_NUMBER_OF_MAPPING; i++)
				{
					pavg_server[i] = 0;
					pavg_server_data_size[i] = 0;
				}
			}
			else if (strcmp(recvbuf, "quit") == 0)
			{
				printf("[%s] Client requests to exit server monitor...\n", iso8601(logtime));
				ret = 1;
				break;
			} else {
				send(client, "Unsupported request!", strlen("unsupported request!"), 0);
			}
		} else if (iDataNum == 0){
			printf("[%s] Client disconnects! Stop collecting data...\n", iso8601(logtime));
			ret = 2;
			free(pac193x_group_path);
			pac193x_group_path = NULL;
			goto retry;
		}

		memset(recvbuf, 0, sizeof recvbuf);

		times++;
#endif
	}

#ifdef _WIN32
	WSACleanup();
#endif

	free_device_linkedlist_backward(end_point);
	if (setting->dump == 1)
	{
		if (GV_MONITOR_TERMINATED && setting->dump_statistics && !setting->pmt)
		{
			fprintf(fptr, "AVG%s", setting->use_rms ? "(RMS for current)" : "");
			for (int m = 0; m < n + 1; m++)
			{
				int k = lookup_power_index(showid_index, m);
				if (k < 0)
					continue;
				if (board->mappings[k].initinfo != 0)
				{
					if (!setting->pmt)
						fprintf(fptr, ",%lf,%lf", vavg[k], cavg[k]);
					else
						fprintf(fptr, ",%lf,%lf,%lf", vavg[k], cavg[k], pavg[k]);
				}
			}
			for (int k = 0; k < num_of_groups; k++)
			{
				fprintf(fptr, ",%lf", groups[k].avg);
			}
			fprintf(fptr, "\n");

			fprintf(fptr, "MAX");
			for (int m = 0; m < n + 1; m++)
			{
				int k = lookup_power_index(showid_index, m);
				if (k < 0)
					continue;
				if (board->mappings[k].initinfo != 0)
				{
					if (!setting->pmt)
						fprintf(fptr, ",%lf,%lf", vmax[k], cmax[k]);
					else
						fprintf(fptr, ",%lf,%lf,%lf", vmax[k], cmax[k], pmax[k]);
				}
			}
			for (int k = 0; k < num_of_groups; k++)
			{
				fprintf(fptr, ",%lf", groups[k].max);
			}
			fprintf(fptr, "\n");

			fprintf(fptr, "MIN");
			for (int m = 0; m < n + 1; m++)
			{
				int k = lookup_power_index(showid_index, m);
				if (k < 0)
					continue;
				if (board->mappings[k].initinfo != 0)
				{
					if (!setting->pmt)
						fprintf(fptr, ",%lf,%lf", vmin[k], cmin[k]);
					else
						fprintf(fptr, ",%lf,%lf,%lf", vmin[k], cmin[k], pmin[k]);
				}
			}
			for (int k = 0; k < num_of_groups; k++)
			{
				fprintf(fptr, ",%lf", groups[k].min);
			}
			fprintf(fptr, "\n");
		}
		fclose(fptr);
	}
#endif
	free(pac193x_group_path);
	return 0;

err_out:
	free_device_linkedlist_backward(end_point);
	if (fptr)
		fclose(fptr);
	free(pac193x_group_path);
	return -1;
}

int check_board_eeprom(struct board_info* board, int retmode)
{
	void* head = NULL;
	void* end_point;
	/* An explicitly selected board need not provide an EEPROM mapping. */
	int status = 0, j;

	j = 0;
	while(board->mappings[j].name!=NULL)
	{
		if(board->mappings[j].type == bcu_eeprom || board->mappings[j].type == ftdi_eeprom)
		{
			end_point = build_device_linkedlist_forward(&head, board->mappings[j].path);
			if (end_point == NULL)
			{
				printf("find_board_by_eeprom: error building device linked list\n");
				return -2;
			}

			struct eeprom_device* eeprom = end_point;
			status = bcu_eeprom_checkboard(eeprom, board->eeprom_data);
			free_device_linkedlist_backward(end_point);
			head = NULL;
			ft4232h_i2c_remove_all(enable_exit_handler);

			if (status == 0)
			{
				return 0;
			}
			else
			{
				j++;
				continue;
			}
		}
		j++;
	}

	if (retmode)
		return status;
	return -1;
}

int find_board_by_eeprom(struct options_setting* setting)
{
	int status, i;

	for (i = 0; i < num_of_boards; i++)
	{
		strcpy(setting->board, board_list[i].name);
		// struct board_info* board=get_board(setting->board);
		struct board_info* board = get_board_by_id(i);
		status = check_board_eeprom(board, 0);
		if (status != -1)
			return status;
	}

	return -1;
}

static int lsftdi(struct options_setting* setting)
{
	// int temp = 0;
	// ft_list_devices(NULL, &temp, LIST_DEVICE_MODE_PRINT);


	int board_num = 0;
	setting->no_release_pins = 1;
	char location_id_str[MAX_NUMBER_OF_USB_DEVICES][MAX_LOCATION_ID_LENGTH];
	if (!setting->auto_find_board)
		ft_list_devices(location_id_str, &board_num, LIST_DEVICE_MODE_PRINT);
	else
	{	ft_list_devices(location_id_str, &board_num, LIST_DEVICE_MODE_OUTPUT);

		if (board_num > 1)
		{
			printf("There are %d boards on this host. Please add [-board=] and [-id=] option.\n", board_num);
			for (int j = 0; j < board_num; j++)
			{
				strcpy(GV_LOCATION_ID, location_id_str[j]);
				switch (find_board_by_eeprom(setting))
				{
				case 0:
					printf("Auto recognized the board %s is on location_id=%s\n", setting->board, GV_LOCATION_ID);
					break;
				case -1:
				{
					printf("Can't auto recognize the board on location_id=%s...\n", GV_LOCATION_ID);
					// strcpy(setting.board, "");
				}break;
				case -2:
				{
					printf("Can't open FTDI channel on location_id=%s...\n", GV_LOCATION_ID);
					return -2;
				}break;
				
				default:
					break;
				}
			}

			return -1;
		}
		else
		{
			switch (find_board_by_eeprom(setting))
			{
			case 0:
				printf("Auto recognized the board: %s\n", setting->board);
				break;
			case -1:
			{
				printf("Can't auto recognize the board...Please try to add [-board=] option.\n");
				return -2;
				// printf("For now, only 8MPLUSLPD4-CPU don't have eeprom. Assuming use \"imx8mpevk\"...\n");
				// printf("Please also notice if there is any other board connected to this host.\n");
				// printf("Try \"bcu lsftdi\" to find the right -id=...\n");
				// strcpy(setting.board, "imx8mpevk");
			}break;
			case -2:
			{
				printf("Can't open FTDI channel...Please try to add [-board=] option.\n");
				return -2;
			}break;
			
			default:
				break;
			}
		}
	}

	return 0;
}

static int enable_vt_mode()
{
#ifdef _WIN32
	// Set output mode to handle virtual terminal sequences
	HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
	if (hOut == INVALID_HANDLE_VALUE)
	{
		clean_vt_color();
		return -1;
	}

	DWORD dwMode = 0;
	if (!GetConsoleMode(hOut, &dwMode))
	{
		clean_vt_color();
		return -1;
	}

	dwMode |= ENABLE_VIRTUAL_TERMINAL_PROCESSING;
	if (!SetConsoleMode(hOut, dwMode))
	{
		clean_vt_color();
		return -1;
	}
	return 0;
#else
	if (!isatty(STDOUT_FILENO)) {
		clean_vt_color();
		return -1;
	}
	return 0;
#endif
}

void notice_print(struct options_setting* setting, char* cmd)
{
	if (strcmp(setting->board, "imx943evk19a0") == 0)
		printf("\nPlease set SW7-1 as %sON%s to ensure the proper functioning of the BCU!\n\n", g_vt_red, g_vt_default);

	if (strcmp(setting->board, "imx943evk19b1") == 0)
		printf("\nPlease set SW7-1 as %sOFF%s to ensure the proper functioning of the BCU!\n\n", g_vt_red, g_vt_default);

	if (!strcmp(setting->board, "imx95evk19") &&
	    !strcmp(cmd, "reset") &&
	    setting->keep_settings) {
		printf("\n%sNOTE:%s Use this command after reset command to use M7 UART:\n", g_vt_red, g_vt_default);
		printf("    %s# ./bcu reset [BOOTMODE] -keep -board=imx95evk19%s\n", g_vt_red, g_vt_default);
		printf("    %s# ./bcu set_gpio ft_fta_sel 0 -board=imx95evk19%s\n", g_vt_red, g_vt_default);
		printf("Please check BCU release note 3.7.1 section for more informations.\n\n");
	}
}

void terminateBCU(void)
{
	ft4232h_i2c_remove_all(enable_exit_handler);
}

static int release_pins_before_exit(struct options_setting* setting)
{

	if (setting->no_release_pins)
	{
		return 0;
	}

	struct board_info* board = get_board(setting->board);
	if (board == NULL || !board->gpio_on_exit)
	{
		return 0;
	}

	int i = 0;
	while (board->gpio_on_exit[i].name != NULL)
	{
		if (i == 0)
		{
			setting->hold = 0;
			printf("\nReleasing pins before exit:\n");
		}
		strcpy(setting->gpio_name, board->gpio_on_exit[i].name);
		setting->output_state = board->gpio_on_exit[i].value;
		set_gpio(setting);
		i++;
	}
	return 1;
}

static void cmd_lsgpio(struct options_setting *setting, int argc, char **argv)
{
	(void)argc;
	(void)argv;
	lsgpio(setting);
}

static void cmd_set_gpio(struct options_setting *setting, int argc, char **argv)
{
	(void)argc;
	(void)argv;
	set_gpio(setting);
}

static void cmd_get_gpio_level(struct options_setting *setting, int argc, char **argv)
{
	(void)argc;
	(void)argv;
	get_gpio_level(setting);
}

static void cmd_set_boot_mode(struct options_setting *setting, int argc, char **argv)
{
	(void)argc;
	(void)argv;
	set_boot_mode(setting);
}

static void cmd_get_boot_mode(struct options_setting *setting, int argc, char **argv)
{
	(void)argc;
	(void)argv;
	get_boot_mode(setting);
}

static void cmd_help(struct options_setting *setting, int argc, char **argv)
{
	(void)setting;
	if (argc == 2)
		print_help(NULL);
	if (argc == 3)
		print_help(argv[2]);
}

static void cmd_eeprom(struct options_setting *setting, int argc, char **argv)
{
	(void)argc;
	(void)argv;
	(void)eeprom(setting);
}

static void cmd_monitor(struct options_setting *setting, int argc, char **argv)
{
	(void)argc;
	(void)argv;
	monitor(setting);
}

static void cmd_server(struct options_setting *setting, int argc, char **argv)
{
	(void)argc;
	(void)argv;
	(void)server_monitor(setting);
}

static void cmd_get_temp(struct options_setting *setting, int argc, char **argv)
{
	(void)argc;
	(void)argv;
	get_temp(setting);
}

static void cmd_ptc_set_target(struct options_setting *setting, int argc, char **argv)
{
	(void)argc;
	(void)argv;
	ptc_set_target_temperature(setting);
}

static void cmd_ptc_set_curr_temp(struct options_setting *setting, int argc, char **argv)
{
	(void)argc;
	(void)argv;
	ptc_set_current_temperature(setting);
}

static void cmd_ptc_get_temp(struct options_setting *setting, int argc, char **argv)
{
	(void)argc;
	(void)argv;
	ptc_get_temperature(setting);
}

static void cmd_ptc_get_is_stable(struct options_setting *setting, int argc, char **argv)
{
	(void)argc;
	(void)argv;
	ptc_get_is_stable(setting);
}

static void cmd_ptc_get_is_enable(struct options_setting *setting, int argc, char **argv)
{
	(void)argc;
	(void)argv;
	ptc_get_is_enable(setting);
}

static void cmd_lsftdi(struct options_setting *setting, int argc, char **argv)
{
	(void)argc;
	(void)argv;
	(void)lsftdi(setting);
}

static void cmd_lsboard(struct options_setting *setting, int argc, char **argv)
{
	(void)argc;
	(void)argv;
	lsboard(setting);
}

static void cmd_lsbootmode(struct options_setting *setting, int argc, char **argv)
{
	(void)argc;
	(void)argv;
	(void)lsbootmode(setting, LSBOOTMODE_NSHOWID);
}

static void cmd_reset(struct options_setting *setting, int argc, char **argv)
{
	(void)argc;
	(void)argv;
	reset_board(setting);
}

static void cmd_onoff(struct options_setting *setting, int argc, char **argv)
{
	(void)argc;
	(void)argv;
	onoff_board(setting, setting->hold, INIT_NOW);
}

static void cmd_init(struct options_setting *setting, int argc, char **argv)
{
	(void)argc;
	(void)argv;
	(void)initialize(setting, DONT_RESET);
}

static void cmd_deinit(struct options_setting *setting, int argc, char **argv)
{
	(void)argc;
	(void)argv;
	deinitialize(setting);
}

static void cmd_version(struct options_setting *setting, int argc, char **argv)
{
	(void)setting;
	(void)argc;
	(void)argv;
}

struct command {
	const char *name;
	void (*handler)(struct options_setting *setting, int argc, char **argv);
};

static const struct command commands[] = {
	{"lsgpio", cmd_lsgpio},
	{"set_gpio", cmd_set_gpio},
	{"get_level", cmd_get_gpio_level},
	{"set_boot_mode", cmd_set_boot_mode},
	{"get_boot_mode", cmd_get_boot_mode},
	{"help", cmd_help},
	{"eeprom", cmd_eeprom},
	{"monitor", cmd_monitor},
	{"server", cmd_server},
	{"temp", cmd_get_temp},
	{"ptc_set_target", cmd_ptc_set_target},
	{"ptc_set_curr_temp", cmd_ptc_set_curr_temp},
	{"ptc_get_temp", cmd_ptc_get_temp},
	{"ptc_get_is_stable", cmd_ptc_get_is_stable},
	{"ptc_get_is_enable", cmd_ptc_get_is_enable},
	{"lsftdi", cmd_lsftdi},
	{"lsboard", cmd_lsboard},
	{"lsbootmode", cmd_lsbootmode},
	{"reset", cmd_reset},
	{"onoff", cmd_onoff},
	{"init", cmd_init},
	{"deinit", cmd_deinit},
	{"version", cmd_version},
};

int main(int argc, char** argv)
{
	setbuf(stdin, NULL);
	setbuf(stdout, NULL);

	print_version();

	if (enable_vt_mode())
	{
		printf("Your console don't support VT mode, fall back to verbose mode");
	}

	char yamfile[128] = {0};
	get_yaml_file_path(yamfile);

	switch (argc)
	{
	case 1:
		print_help(NULL);
		return 0;
	case 2: 
		if (strcmp(argv[1], "help") == 0 || strcmp(argv[1], "-h") == 0)
		{
			print_help(NULL);
			return 0;
		}
		if (strcmp(argv[1], "conf_path") == 0 || strcmp(argv[1], "-cp") == 0)
		{
			printf("\nBCU Config file path: %s\n\n", yamfile);
			return 0;
		}
		break;
	default:
		break;
	}

	atexit(terminateBCU);
#ifdef _WIN32
	SetThreadPriority(GetCurrentProcess(), HIGH_PRIORITY_CLASS);
#endif

	char* cmd = argv[1];
	struct options_setting setting;
	memset(&setting, 0, sizeof(struct options_setting));//initialized to zero
	set_options_default(&setting);

	int board_num = 0;
	char location_id_str[MAX_NUMBER_OF_USB_DEVICES][MAX_LOCATION_ID_LENGTH];
	int find_id = -1;
	char origin_board_name[100];
	unsigned int find_board_count = 0;

	switch (parse_board_id_options(argc, argv, &setting))
	{
	case -1:
		return EXIT_FAILURE;
	case NO_BOARD_AND_ID:
		ft_list_devices(location_id_str, &board_num, LIST_DEVICE_MODE_OUTPUT);

		if (board_num > 1)
		{
			printf("There are %d boards on this host. Please add [-board=] or [-id=] option.\n", board_num);
			for (int j = 0; j < board_num; j++)
			{
				strcpy(GV_LOCATION_ID, location_id_str[j]);
				switch (find_board_by_eeprom(&setting))
				{
				case 0:
					printf("Auto recognized the board %s is on location_id=%s\n", setting.board, GV_LOCATION_ID);
					break;
				case -1:
				{
					printf("Can't auto recognize the board on location_id=%s...\n", GV_LOCATION_ID);
					// strcpy(setting.board, "");
				}break;
				case -2:
				{
					printf("Can't open FTDI channel on location_id=%s...\n", GV_LOCATION_ID);
					return -2;
				}break;
				
				default:
					break;
				}
			}

			return -1;
		}
		else
		{
			switch (find_board_by_eeprom(&setting))
			{
			case 0:
				printf("Auto recognized the board: %s\n", setting.board);
				break;
			case -1:
			{
				printf("Can't auto recognize the board...Please try to add [-board=] option.\n");
				return -2;
				// printf("For now, only 8MPLUSLPD4-CPU don't have eeprom. Assuming use \"imx8mpevk\"...\n");
				// printf("Please also notice if there is any other board connected to this host.\n");
				// printf("Try \"bcu lsftdi\" to find the right -id=...\n");
				// strcpy(setting.board, "imx8mpevk");
			}break;
			case -2:
			{
				printf("Can't open FTDI channel...Please try to add [-board=] option.\n");
				return -2;
			}break;
			
			default:
				break;
			}
		}
		break;
	case NO_BOARD:
		switch (find_board_by_eeprom(&setting))
		{
		case 0:
			printf("Auto recognized the board %s is on location_id=%s\n", setting.board, GV_LOCATION_ID);
			break;
		case -1:
		{
			printf("Can't auto recognize the board on location_id=%s...\n", GV_LOCATION_ID);
			// strcpy(setting.board, "");
		}break;
		case -2:
		{
			printf("Can't open FTDI channel on location_id=%s...\n", GV_LOCATION_ID);
			return -2;
		}break;
		
		default:
			break;
		}
		break;
	case NO_ID:
		strcpy(origin_board_name, setting.board);

		ft_list_devices(location_id_str, &board_num, LIST_DEVICE_MODE_OUTPUT);

		if (board_num > 1 && strcmp(origin_board_name, "imx8mpevk"))
		{
			for (int j = 0; j < board_num; j++)
			{
				strcpy(GV_LOCATION_ID, location_id_str[j]);
				switch (find_board_by_eeprom(&setting))
				{
				case 0:
					if (strcmp(origin_board_name, setting.board) == 0)
					{
						printf("Auto recognized the board %s is on location_id=%s\n", setting.board, GV_LOCATION_ID);
						find_board_count++;
						find_id = j;
					}
					// printf("Auto recognized the board: %s\n", setting.board);
					break;
				case -1:
				{
					printf("Can't auto recognize the board on location_id=%s...\n", GV_LOCATION_ID);
					// strcpy(setting.board, "");
				}break;
				case -2:
				{
					printf("Can't open FTDI channel...Please try to add [-board=] option.\n");
					return -2;
				}break;
				
				default:
					break;
				}
			}
			if (find_board_count > 1)
			{
				printf("There are %d boards named %s. Please add [-id=] option.\n", find_board_count, origin_board_name);
				return -1;
			}
			else
			{
				if (find_id >= 0)
					strcpy(GV_LOCATION_ID, location_id_str[find_id]);
			}
			strcpy(setting.board, origin_board_name);
		}
		break;
	case NO_USE_AUTO_FIND:
	default:
		break;
	}

	if (parse_options(cmd, argc, argv, &setting) == -1) {
		free(setting.dumpname);
		return EXIT_FAILURE;
	}

	if (strcmp(setting.board, "imx8dxlevk") == 0 ||
	    strcmp(setting.board, "imx8dxlevkc1") == 0 ||
	    strcmp(setting.board, "imx8dxl_ddr3_evk") == 0)
		enable_exit_handler = 1;

	if (setting.restore == 1)
		enable_exit_handler = 1;

	notice_print(&setting, cmd);

	//check board eeprom
	if (strcmp(setting.board, "imx8mpevk") &&
	    strcmp(setting.board, "imx8dxl_ddr3_evk") &&
	    strcmp(setting.board, "imx8mpddr3l") &&
	    strcmp(setting.board, "imx8mpddr4") &&
	    strcmp(cmd, "eeprom") &&
	    strcmp(cmd, "lsbootmode") &&
	    strcmp(cmd, "lsgpio") &&
	    strcmp(cmd, "lsftdi") &&
	    strcmp(cmd, "lsboard") &&
	    strcmp(cmd, "version") &&
	    strcmp(cmd, "help"))
	{
		struct board_info* board=get_board(setting.board);
		int val = check_board_eeprom(board, 1);
		if (val == -11)
		{
			printf("%sboard rev in EEPROM and provided <-board=> MISMATCH!%s\n", g_vt_red, g_vt_default);
			printf("%sIf the board has been reworked to a new revision, please use the below command to update the value in EEPROM:%s\n", g_vt_yellow, g_vt_default);
			printf("\n%s# ./bcu eeprom -w -board=[new BOARDNAME showed in cmd lsboard]%s\n", g_vt_red, g_vt_default);
			free(setting.dumpname);
			return -1;
		}
		if (val < 0 && val != -10)
		{
			printf("%sThis board support EEPROM but it is EMPTY.\nPlease use below command to program the EEPROM.%s\n", g_vt_yellow, g_vt_default);
			printf("\n%s# ./bcu eeprom -w -board=%s%s\n", g_vt_red, setting.board, g_vt_default);
			printf("%s\nThen you can choose to replace option <-board=> with <-auto>.%s\n", g_vt_yellow, g_vt_default);
			printf("%sNOTE:%s If other boards are also connected to the same host, <-auto> may break its ttyUSB function temporarily.%s\n", g_vt_red, g_vt_yellow, g_vt_default);
		}
	}

	switch (readConf(setting.board, &setting))
	{
	case 0:
		break;
	case -1:
		printf("Trying to create new config file to %s ...\n", yamfile);
		writeConf();
		if (readConf(setting.board, &setting) < 0)
		{
			free(setting.dumpname);
			return -1;
		}
		break;
	case -2:
		printf("config file read error, please check or delete config file: %s and try again.\n", yamfile);
		free(setting.dumpname);
		return -2;
		break;
	case -3:
		free(setting.dumpname);
		return -3;
		break;
	default:
		break;
	}

	const struct command *command = NULL;

	for (size_t i = 0; i < sizeof(commands) / sizeof(commands[0]); i++)
	{
		if (strcmp(cmd, commands[i].name) == 0)
		{
			command = &commands[i];
			break;
		}
	}
	if (command != NULL)
	{
		command->handler(&setting, argc, argv);
	}
	else
	{
		printf("%s is a invalid command\n\n", cmd);
		setting.no_release_pins = 1;
		print_help(NULL);
	}

	// exit by setting required pins to a predefined state
	if(!release_pins_before_exit(&setting) && !setting.no_release_pins)
	{
		printf("No pins release before exit required.\n");
	}
	
	printf("done\n");
	free(setting.dumpname);
	return 0;
}
