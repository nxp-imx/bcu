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
#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif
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
#include <stdint.h>
#include <errno.h>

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


volatile sig_atomic_t GV_MONITOR_TERMINATED;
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
	g_vt_dark_red = g_vt_red;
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
	g_vt_return_last_line = g_vt_red;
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
		printf("	%s%-60s%s%s\n", g_vt_default, "lsftdi [-auto]", g_vt_green, "list FTDI devices; -auto tries to identify boards");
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

static int lsgpio(struct options_setting* setting)
{
	setting->no_release_pins = 1;
	struct board_info* board = get_board(setting->board);
	if (board == NULL)
		return -1;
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
	return 0;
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
			printf("%d\t%s%s\n", i, board->boot_modes[i].name,
			       !strcmp(board->boot_modes[i].name, "custom") ? " (CLI only)" : "");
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

static void *open_sensor(struct options_setting *setting, char *name)
{
	struct board_info *board = get_board(setting->board);
	char path[MAX_PATH_LENGTH];
	void *head = NULL, *sensor;

	setting->no_release_pins = 1;
	if (!board)
		return NULL;
	if (setting->path[0]) {
		sensor = build_device_linkedlist_forward(&head, setting->path);
	} else {
		if (get_path(path, name, board) < 0) {
			fprintf(stderr, "Could not find the %s path\n", name);
			return NULL;
		}
		sensor = build_device_linkedlist_forward(&head, path);
	}
	if (!sensor)
		fprintf(stderr, "Could not open the %s path\n", name);
	return sensor;
}

static int ptc_encode_temperature(float degrees, unsigned short *value)
{
	float hundredths = roundf(degrees * 100.0f);

	if (!isfinite(hundredths) || hundredths < 0 || hundredths > UINT16_MAX) {
		fprintf(stderr, "Temperature is outside the PTC register range\n");
		return -1;
	}
	*value = (unsigned short)hundredths;
	return 0;
}

static int ptc_write_value(struct ptc_device *ptc, unsigned int reg, unsigned short value)
{
	unsigned char data[] = {value & 0xff, value >> 8};

	return ptc->ptc_write(ptc, data, reg, sizeof(data)) ? -1 : 0;
}

static int ptc_set_target_temperature(struct options_setting *setting)
{
	struct ptc_device *ptc = open_sensor(setting, "ptc");
	int status = -1;

	if (!ptc)
		return -1;
	if (setting->ptc_temp != -100) {
		unsigned short temperature;

		if (ptc_encode_temperature(setting->ptc_temp, &temperature) ||
		    ptc_write_value(ptc, 0x00, temperature) ||
		    ptc->ptc_read(ptc, 0x00) != temperature)
			goto out;
		printf("Temperature was set to %.3f Celsius.\n", temperature / 100.0);
	}
	if (setting->ptc_sensor != -1) {
		if (setting->ptc_sensor < 0 || setting->ptc_sensor > UINT16_MAX ||
		    ptc_write_value(ptc, 0x02, setting->ptc_sensor))
			goto out;
	}
	if (setting->ptc_onoff != -1) {
		if (ptc_write_value(ptc, 0x03, setting->ptc_onoff == 1))
			goto out;
		printf("PTC is power %s!\n", setting->ptc_onoff == 1 ? "on" : "off");
	}
	status = 0;
out:
	if (status)
		fprintf(stderr, "Could not configure PTC\n");
	free_device_linkedlist_backward(&ptc->device);
	return status;
}

static int ptc_set_current_temperature(struct options_setting *setting)
{
	unsigned short temperature;
	struct ptc_device *ptc;
	int status;

	if (ptc_encode_temperature(setting->ptc_temp, &temperature))
		return -1;
	ptc = open_sensor(setting, "ptc");
	if (!ptc)
		return -1;
	status = ptc_write_value(ptc, 0x01, temperature);
	free_device_linkedlist_backward(&ptc->device);
	return status;
}

static int ptc_read_value(struct options_setting *setting, unsigned int reg, float *value)
{
	struct ptc_device *ptc = open_sensor(setting, "ptc");
	float result;

	if (!ptc)
		return -1;
	result = ptc->ptc_read(ptc, reg);
	free_device_linkedlist_backward(&ptc->device);
	if (!isfinite(result) || result < 0) {
		fprintf(stderr, "Could not read PTC register 0x%x\n", reg);
		return -1;
	}
	*value = result;
	return 0;
}

static int ptc_get_temperature(struct options_setting *setting)
{
	float value;

	if (ptc_read_value(setting, 0x01, &value))
		return -1;
	printf("PTC Temperature is %.3f Celsius.\n", value / 100.0);
	return 0;
}

static int ptc_get_is_stable(struct options_setting *setting)
{
	float value;

	if (ptc_read_value(setting, 0x04, &value))
		return -1;
	printf("PTC is %sstable!\r\n", value == 1 ? "" : "not ");
	return 0;
}

static int ptc_get_is_enable(struct options_setting *setting)
{
	float value;

	if (ptc_read_value(setting, 0x03, &value))
		return -1;
	printf("PTC is %s!\r\n", value == 1 ? "enable" : "disable");
	return 0;
}

static int get_temp(struct options_setting *setting)
{
	struct temp_device *temp = open_sensor(setting, "temp");
	float degrees = NAN;
	int status;

	if (!temp)
		return -1;
	status = temp->temp_enable(temp, 1);
	if (!status) {
		degrees = temp->temp_read(temp);
		status = temp->temp_enable(temp, 0);
	}
	free_device_linkedlist_backward(&temp->device);
	if (status || !isfinite(degrees)) {
		fprintf(stderr, "Could not read temperature\n");
		return -1;
	}
	printf("Temperature is %.3f Celsius.\n", degrees);
	return 0;
}

static int set_gpio(struct options_setting* setting)
{
	struct board_info* board = get_board(setting->board);
	if (board == NULL)
		return -1;
	void* head = NULL;
	void* end_point;
	char path[MAX_PATH_LENGTH];
	int status = -1;

	if (setting->output_state == -1)
	{
		printf("please enter a valid output state, 1 to set logic level high, 0 to set it low\n");
		return -1;
	}

	if (strlen(setting->path) == 0)
	{
		if (strlen(setting->gpio_name) == 0)
		{
			printf("could not detect a valid gpio name entered\n");
			printf("please enter the name of the gpio pin,\n");
			printf("to see a list of available gpio pin, please use command lsgpio\n");
			return -1;

		}
		if (get_path(path, setting->gpio_name, board) == -1) {
			printf("failed to find gpio path\n"); return -1;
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
		return -1;
	}

	//delay
	msleep(setting->delay);

	struct gpio_device* gpio = end_point;
	if (setting->output_state == 1)
		status = gpio->gpio_write(gpio, 0xFF);
	else if (setting->output_state == 0)
		status = gpio->gpio_write(gpio, 0x00);
	else if (setting->output_state == 2) {
		if (gpio->gpio_toggle)
			status = gpio->gpio_toggle(gpio);
		else
			fprintf(stderr, "This GPIO does not support toggle.\n");
	}

	if (status)
		printf("set gpio failed, error = 0x%x\n", status);
	else
		printf("%s gpio set to %d successfully\n", setting->gpio_name, setting->output_state);

	//hold time
	if (!status)
		msleep(setting->hold);

	free_device_linkedlist_backward(end_point);
	return status;
}

static int get_gpio_level(struct options_setting* setting)
{
	struct board_info* board = get_board(setting->board);
	if (board == NULL)
		return -1;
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
			return -1;

		}
		if (get_path(path, setting->gpio_name, board) == -1) {
			printf("failed to find gpio path\n"); return -1;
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
		return -1;
	}

	struct gpio_device* gpio = end_point;

	status = gpio->gpio_read(gpio, &buff);

	if (status)
		printf("get gpio failed, error = 0x%x\n", status);
	else
		printf("get %s level=%s\n", setting->gpio_name, buff ? "HIGH" : "LOW");

	free_device_linkedlist_backward(end_point);
	return status;
}

static int set_boot_config(struct options_setting *setting, struct board_info *board)
{
	for (unsigned int i = 0; i < board->boot_cfg_byte_num; i++) {
		char name[MAX_MAPPING_NAME_LENGTH];
		struct gpio_device *gpio;
		int offset, status;

		snprintf(name, sizeof(name), "boot_cfg%u", i);
		gpio = get_gpio(name, board);
		if (!gpio) {
			fprintf(stderr, "Could not open %s\n", name);
			return -1;
		}
		offset = get_boot_mode_offset(gpio->pin_bitmask);
		status = offset < 0 ? -1 : gpio->gpio_write(gpio,
				      (unsigned int)setting->boot_config_hex[i] << offset);
		free_gpio(gpio);
		if (status) {
			fprintf(stderr, "Could not set %s: %d\n", name, status);
			return status;
		}
		printf("set boot config %u successfully\n", i);
	}
	return 0;
}

static int validate_boot_gpio_value(struct board_info *board, char *name, int value)
{
	char path[MAX_PATH_LENGTH];
	char *leaf;
	int mask, offset;

	if (get_mapping_type(name, board) != gpio || get_path(path, name, board) < 0)
		goto invalid;
	leaf = strrchr(path, '/');
	mask = extract_parameter_value(leaf ? leaf + 1 : path, "pin_bitmask");
	if (mask < 1 || mask > 0xff || value < 0 || value > 0xff)
		goto invalid;
	offset = get_boot_mode_offset(mask);
	if (value & ~(mask >> offset))
		goto invalid;
	return 0;

invalid:
	fprintf(stderr, "Invalid %s value or GPIO configuration\n", name);
	return -1;
}

static int validate_gpio_boot_mode(const struct options_setting *setting, struct board_info *board)
{
	if (board->boot_cfg_byte_num > MAX_BOOT_CONFIG_BYTE ||
	    validate_boot_gpio_value(board, "boot_mode", setting->boot_mode_hex))
		return -1;
	for (unsigned int i = 0; i < board->boot_cfg_byte_num; i++) {
		char name[MAX_MAPPING_NAME_LENGTH];

		snprintf(name, sizeof(name), "boot_cfg%u", i);
		if (validate_boot_gpio_value(board, name, setting->boot_config_hex[i]))
			return -1;
	}
	return 0;
}

static int set_gpio_boot_mode(struct options_setting *setting, struct board_info *board)
{
	struct gpio_device *gpio;
	int offset, status;

	if (validate_gpio_boot_mode(setting, board))
		return -1;
	gpio = get_gpio("boot_mode", board);
	if (!gpio) {
		fprintf(stderr, "Could not open boot_mode GPIO\n");
		return -1;
	}
	offset = get_boot_mode_offset(gpio->pin_bitmask);
	status = offset < 0 ? -1 : gpio->gpio_write(gpio,
				      (unsigned int)setting->boot_mode_hex << offset);
	free_gpio(gpio);
	if (status) {
		fprintf(stderr, "Could not set boot_mode GPIO: %d\n", status);
		return status;
	}
	status = set_boot_config(setting, board);
	if (!status)
		printf("set boot mode successfully\n");
	return status;
}

static struct eeprom_device *open_boot_eeprom(char *path)
{
	struct eeprom_device *eeprom;
	void *head = NULL;

	eeprom = build_device_linkedlist_forward(&head, path);
	if (!eeprom)
		fprintf(stderr, "Could not open the boot mode EEPROM\n");
	return eeprom;
}

static void print_eeprom_boot_mode(const char *mode, unsigned int address,
				    const unsigned char *data, int count)
{
	printf("boot_mode: %s\naddr: 0X%X\neeprom_data: ", mode, address);
	for (int i = 0; i < count; i++)
		printf("0X%X ", data[i]);
	printf("\n");
}

struct boot_eeprom_write {
	const char *name;
	char path[MAX_PATH_LENGTH];
	unsigned char data[MAX_BOOT_CONFIG_BYTE];
	unsigned int address;
	int count;
};

static int prepare_eeprom_boot_mode(const struct options_setting *setting,
				     struct board_info *board, struct boot_eeprom_write *write)
{
	const char *name = get_boot_mode_name_from_hex(board, setting->boot_mode_hex);
	const struct boot_config *config = board->boot_configs;
	const char *leaf;
	unsigned int capacity;

	while (name && config && config->name && strcmp(name, config->name))
		config++;
	if (!name || !config || !config->name) {
		fprintf(stderr, "No EEPROM configuration for the requested boot mode\n");
		return -1;
	}
	write->name = name;
	write->address = setting->eeprom_cfg_addr < 0 ? config->boot_config_hex[0] :
			 (unsigned int)setting->eeprom_cfg_addr;
	if (strcmp(config->name, "custom") == 0) {
		write->count = setting->boot_config_hex_size;
		if (write->count < 1 || write->count > MAX_BOOT_CONFIG_BYTE) {
			fprintf(stderr, "Custom boot mode requires a list of configuration bytes\n");
			return -1;
		}
		for (int i = 0; i < write->count; i++) {
			if (setting->boot_config_hex[i] < 0 || setting->boot_config_hex[i] > 0xff)
				return -1;
			write->data[i] = setting->boot_config_hex[i];
		}
	} else {
		if (setting->boot_config_hex_size) {
			fprintf(stderr, "Custom boot bytes require the custom boot mode\n");
			return -1;
		}
		write->count = config->actual_length - 1;
		if (write->count < 1 || write->count >= MAX_BOOT_CONFIG_BYTE)
			return -1;
		memcpy(write->data, config->boot_config_hex + 1, write->count);
	}
	if (get_path(write->path, "boot_mode", board) < 0)
		return -1;
	leaf = strrchr(write->path, '/');
	capacity = at24cxx_capacity(leaf ? leaf + 1 : write->path);
	if (write->address >= capacity || (unsigned int)write->count > capacity - write->address) {
		fprintf(stderr, "Boot configuration at 0x%x (%d bytes) exceeds the %u-byte EEPROM\n",
			write->address, write->count, capacity);
		return -1;
	}
	return 0;
}

static int set_eeprom_boot_mode(struct options_setting *setting, struct board_info *board)
{
	struct boot_eeprom_write write;
	struct eeprom_device *eeprom;
	int status;

	if (prepare_eeprom_boot_mode(setting, board, &write))
		return -1;
	eeprom = open_boot_eeprom(write.path);
	if (!eeprom)
		return -1;
	status = eeprom->eeprom_write(eeprom, write.data, write.address, write.count, NULL);
	free_device_linkedlist_backward(&eeprom->device);
	if (status) {
		fprintf(stderr, "Could not write boot mode EEPROM: %d\n", status);
		return status;
	}
	print_eeprom_boot_mode(write.name, write.address, write.data, write.count);
	return 0;
}

static int set_boot_mode(struct options_setting *setting)
{
	struct board_info *board = get_board(setting->board);

	if (!board || setting->boot_mode_hex < 0 || setting->boot_mode_hex > 0xff) {
		fprintf(stderr, "Invalid boot mode\n");
		return -1;
	}
	if (get_mapping_type("boot_mode", board) == boot_eeprom)
		return set_eeprom_boot_mode(setting, board);
	return set_gpio_boot_mode(setting, board);
}

static int validate_boot_request(const char *cmd, struct options_setting *setting)
{
	struct board_info *board;
	int eeprom_boot;

	if (strcmp(cmd, "reset") && strcmp(cmd, "init") && strcmp(cmd, "set_boot_mode")) {
		if (setting->eeprom_cfg_addr >= 0) {
			fprintf(stderr, "-cfg_addr requires an EEPROM boot mode to write\n");
			return -1;
		}
		return 0;
	}
	if (setting->boot_mode_hex < 0) {
		if (setting->eeprom_cfg_addr >= 0 || !strcmp(cmd, "set_boot_mode")) {
			fprintf(stderr, "Specify a boot mode to write\n");
			return -1;
		}
		return 0;
	}
	board = get_board(setting->board);
	if (!board)
		return -1;
	eeprom_boot = get_mapping_type("boot_mode", board) == boot_eeprom;
	if (eeprom_boot) {
		struct boot_eeprom_write write;

		return prepare_eeprom_boot_mode(setting, board, &write);
	}
	if (setting->eeprom_cfg_addr >= 0) {
		fprintf(stderr, "This board does not use an EEPROM boot configuration\n");
		return -1;
	}
	return validate_gpio_boot_mode(setting, board);
}

static int read_boot_gpio(struct gpio_device *gpio, unsigned char *value)
{
	int offset, status;

	if (!gpio)
		return -1;
	offset = get_boot_mode_offset(gpio->pin_bitmask);
	status = offset < 0 ? -1 : gpio->gpio_read(gpio, value);
	if (!status)
		*value >>= offset;
	free_gpio(gpio);
	return status;
}

static int get_boot_config(struct board_info *board, unsigned char mode)
{
	int config[MAX_BOOT_CONFIG_BYTE];
	const char *name;

	if (!board->boot_configs || board->boot_cfg_byte_num > MAX_BOOT_CONFIG_BYTE)
		return -1;
	for (unsigned int i = 0; i < board->boot_cfg_byte_num; i++) {
		char gpio_name[MAX_MAPPING_NAME_LENGTH];
		unsigned char value;

		snprintf(gpio_name, sizeof(gpio_name), "boot_cfg%u", i);
		if (read_boot_gpio(get_gpio(gpio_name, board), &value)) {
			fprintf(stderr, "Could not read %s\n", gpio_name);
			return -1;
		}
		config[i] = value;
	}
	name = get_boot_config_name_from_hex(board, config, mode);
	if (!name) {
		fprintf(stderr, "Could not identify the boot configuration\n");
		return -1;
	}
	printf("get_boot_mode: %s%s%s, boot_mode_hex: %s0x%x%s, ",
	       g_vt_red, name, g_vt_default, g_vt_red, mode, g_vt_default);
	for (unsigned int i = 0; i < board->boot_cfg_byte_num; i++)
		printf("boot_config_%u_hex: %s0x%x%s\n", i, g_vt_red, config[i], g_vt_default);
	return 0;
}

static int get_eeprom_boot_mode(struct board_info *board)
{
	struct eeprom_device *eeprom;
	unsigned char data[MAX_BOOT_CONFIG_BYTE];
	char path[MAX_PATH_LENGTH];
	int status = -1;

	if (!board->boot_configs || get_path(path, "boot_mode", board) < 0)
		return -1;
	eeprom = open_boot_eeprom(path);
	if (!eeprom)
		return -1;

	for (struct boot_config *config = board->boot_configs; config->name; config++) {
		unsigned int address = config->boot_config_hex[0];
		int count = config->actual_length - 1;

		if (count < 1 || count >= MAX_BOOT_CONFIG_BYTE)
			break;
		status = eeprom->eeprom_read(eeprom, data, address, count, NULL);
		if (status)
			break;
		if (strcmp(config->name, "custom") == 0 ||
		    memcmp(data, config->boot_config_hex + 1, count) == 0) {
			print_eeprom_boot_mode(config->name, address, data, count);
			break;
		}
		status = -1;
	}
	free_device_linkedlist_backward(&eeprom->device);
	if (status)
		fprintf(stderr, "Could not read a valid boot mode from EEPROM\n");
	return status;
}

static int get_boot_mode(struct options_setting *setting)
{
	struct board_info *board = get_board(setting->board);
	char *selector = "bootmode_sel";
	const char *mode;
	unsigned char value;
	int index;

	if (!board)
		return -1;
	if (get_mapping_type("boot_mode", board) == boot_eeprom)
		return get_eeprom_boot_mode(board);

	index = get_gpio_id(selector, board);
	if (index < 0) {
		selector = "remote_en";
		index = get_gpio_id(selector, board);
	}
	if (index < 0 || read_boot_gpio(get_gpio(selector, board), &value)) {
		fprintf(stderr, "Could not read %s\n", selector);
		return -1;
	}
	if ((value != 0) != (board->mappings[index].initinfo & 0x0f)) {
		printf("get_boot_mode: %s is disabled, boot from BOOT SWITCH!\n", selector);
		return 0;
	}
	if (read_boot_gpio(get_gpio("boot_mode", board), &value)) {
		fprintf(stderr, "Could not read boot_mode GPIO\n");
		return -1;
	}
	mode = get_boot_mode_name_from_hex(board, value);
	if (!mode) {
		printf("get_boot_mode hex value: %s0x%x%s, cannot find the boot mode string.\n",
		       g_vt_red, value, g_vt_default);
		return 0;
	}
	if (board->boot_cfg_byte_num)
		return get_boot_config(board, value);
	printf("get_boot_mode: %s%s%s, hex value: %s0x%x%s\n",
	       g_vt_red, mode, g_vt_default, g_vt_red, value, g_vt_default);
	return 0;
}

static int write_named_gpio(struct board_info *board, char *name, unsigned char value)
{
	struct gpio_device *gpio = get_gpio(name, board);
	int status;

	if (!gpio) {
		fprintf(stderr, "Could not open GPIO %s\n", name);
		return -1;
	}
	status = gpio->gpio_write(gpio, value);
	free_gpio(gpio);
	if (status)
		fprintf(stderr, "Could not write GPIO %s: %d\n", name, status);
	return status;
}

static int deinitialize(struct options_setting *setting, int require_remote_en)
{
	struct board_info *board = get_board(setting->board);
	char *const pins[] = {"remote_en", "bootmode_sel"};
	int status = 0;

	if (!board)
		return -1;
	for (size_t i = 0; i < sizeof(pins) / sizeof(pins[0]); i++) {
		char *name = pins[i];
		int index = get_gpio_id(name, board);
		int ret;

		if (index < 0) {
			if (i == 0 && require_remote_en) {
				fprintf(stderr, "Could not find remote_en\n");
				status = -1;
			}
			continue;
		}
		ret = write_named_gpio(board, name, (board->mappings[index].initinfo & 0xf) ? 0x00 : 0xff);
		if (!ret)
			printf("%sDISABLE%s remote control: %s\n", g_vt_red, g_vt_default, name);
		else if (!status)
			status = ret;
	}

	if (have_gpio("ft_reset_boot_mode", board) == 0) {
		struct gpio_device *gpio = get_gpio("ft_reset_boot_mode", board);
		int ret = -1;

		if (gpio) {
			int release;

			ret = gpio->gpio_write(gpio, 0x00);
			if (!ret)
				msleep(50);
			release = gpio->gpio_write(gpio, 0xff);
			free_gpio(gpio);
			if (!ret)
				ret = release;
		}
		if (!ret)
			printf("%sRESET%s boot mode pin: ft_reset_boot_mode\n", g_vt_red, g_vt_default);
		else if (!status)
			status = ret;
	}
	return status;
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

	if (isreset != INIT_WITHOUT_BOOTMODE && setting->boot_mode_hex >= 0 &&
	    get_mapping_type("boot_mode", board) == boot_eeprom) {
		status = set_boot_mode(setting);
		if (status)
			return status;
	}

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
			if (isreset == INIT_WITHOUT_BOOTMODE) {
				initid++;
				continue;
			}
			if (setting->boot_mode_hex != -1) {
				status = set_boot_mode(setting);
				if (status)
					return status;
			}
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
					if (setting->boot_mode_hex != -1) {
						for (struct boot_config *config = board->boot_configs;
						     config && config->name; config++) {
							if (strcmp(config->name, "sd") != 0)
								continue;
							for (unsigned int i = 0; i < MAX_BOOT_CONFIG_BYTE; i++)
								setting->boot_config_hex[i] = config->boot_config_hex[i];
							break;
						}
						status = set_boot_mode(setting);
						if (status)
							return status;
					} else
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
			return -1;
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

static int reset_sense_ranges(struct board_info *board)
{
	const char *const prefixes[] = {"SR_", "SRD_"};

	for (int i = 0; board->mappings[i].name; i++) {
		if (board->mappings[i].type != power)
			continue;
		for (size_t p = 0; p < sizeof(prefixes) / sizeof(prefixes[0]); p++) {
			char name[MAX_MAPPING_NAME_LENGTH + 4];
			struct gpio_device *gpio;
			int status;

			snprintf(name, sizeof(name), "%s%s", prefixes[p], board->mappings[i].name);
			if (have_gpio(name, board) < 0)
				continue;
			gpio = get_gpio(name, board);
			status = set_gpiod(gpio, 1);
			free_gpio(gpio);
			if (status) {
				fprintf(stderr, "Could not set sense range %s: %d\n", name, status);
				return status;
			}
		}
	}
	return 0;
}

static int pulse_gpio(struct gpio_device *gpio, unsigned char idle, int hold_ms)
{
	int status = gpio->gpio_write(gpio, (unsigned char)~idle);
	int release;

	if (!status)
		msleep(hold_ms);
	/* An error asserting the signal does not prove it stayed inactive. */
	release = gpio->gpio_write(gpio, idle);
	return status ? status : release;
}

static int reset(struct options_setting *setting)
{
	struct board_info *board = get_board(setting->board);
	struct gpio_device *gpio;
	int status, index, hold;
	unsigned char idle;

	if (!board)
		return -1;
	index = get_gpio_id("reset", board);
	if (index < 0) {
		fprintf(stderr, "This board has no reset GPIO\n");
		return -1;
	}
	idle = (board->mappings[index].initinfo & 0xf) ? 0xff : 0x00;
	status = initialize(setting, RESET_NOW);
	if (status)
		return status;

	printf("Set %sALL%s sense resistances to %ssmaller%s ones\n",
	       g_vt_yellow, g_vt_default, g_vt_yellow, g_vt_default);
	status = reset_sense_ranges(board);
	if (status)
		return status;
	gpio = get_gpio("reset", board);
	if (!gpio) {
		fprintf(stderr, "Could not open reset GPIO\n");
		return -1;
	}

	hold = setting->hold ? setting->hold : (int)board->reset_time_ms;
	printf("resetting in: %.2fs\n", hold / 1000.0);
	msleep(setting->delay);
	status = pulse_gpio(gpio, idle, hold);
	free_gpio(gpio);
	if (status) {
		fprintf(stderr, "reset failed: %d\n", status);
		return status;
	}

	if (setting->boot_mode_hex == -1) {
		if (have_gpio("bootmode_sel", board) == 0) {
			status = write_named_gpio(board, "bootmode_sel", 0xff);
			if (!status) {
				msleep(10);
				status = write_named_gpio(board, "reset", idle);
			}
		} else {
			index = get_gpio_id("remote_en", board);
			if (index < 0) {
				fprintf(stderr, "Could not find remote_en\n");
				return -1;
			}
			status = write_named_gpio(board, "remote_en",
						   (board->mappings[index].initinfo & 0xf) ? 0x00 : 0xff);
		}
		if (status)
			return status;
		printf("%sDISABLE%s remote bootmode control, boot by %sBOOT SWITCH%s\n",
		       g_vt_red, g_vt_default, g_vt_yellow, g_vt_default);
	}
	printf("reset successfully\n");
	return 0;
}

static int reset_board(struct options_setting *setting)
{
	int saved = enable_exit_handler;
	int status;

	enable_exit_handler = setting->keep_settings <= 0;
	status = reset(setting);
	if (enable_exit_handler) {
		int ret;

		msleep(500);
		ret = deinitialize(setting, 0);
		if (!status)
			status = ret;
		if (!ret) {
			printf("deinitialized the BCU settings, BOOTMODE returns to %sBOOT SWITCH%s.\n",
			       g_vt_yellow, g_vt_default);
			printf("use [%s-keep%s] to keep BCU settings after exited reset command\n",
			       g_vt_green, g_vt_default);
		}
	}
	enable_exit_handler = saved;
	return status;
}

static int onoff(struct options_setting *setting, int delay_ms, int is_init)
{
	struct board_info *board = get_board(setting->board);
	struct gpio_device *gpio;
	int status, index;
	unsigned char idle;

	if (!board)
		return -1;
	index = get_gpio_id("onoff", board);
	if (index < 0) {
		fprintf(stderr, "This board has no ON/OFF GPIO\n");
		return -1;
	}
	if (is_init) {
		status = initialize(setting, INIT_WITHOUT_BOOTMODE);
		if (status)
			return status;
	}
	gpio = get_gpio("onoff", board);
	if (!gpio)
		return -1;
	if (!delay_ms)
		delay_ms = 500;
	printf("onoff button will be pressed for %dms\n", delay_ms);
	idle = (board->mappings[index].initinfo & 0xf) ? 0xff : 0x00;
	status = pulse_gpio(gpio, idle, delay_ms);
	free_gpio(gpio);
	if (status)
		fprintf(stderr, "onoff execute failed: %d\n", status);
	else
		printf("onoff execute successfully\n");
	return status;
}

static int onoff_board(struct options_setting *setting, int delay_ms, int is_init)
{
	int saved = enable_exit_handler;
	int status;

	enable_exit_handler = setting->keep_settings <= 0;
	status = onoff(setting, delay_ms, is_init);
	if (enable_exit_handler) {
		int ret;

		msleep(500);
		ret = deinitialize(setting, 0);
		if (!status)
			status = ret;
		if (!ret)
			printf("use [%s-keep%s] to keep BCU settings after exited onoff command\n",
			       g_vt_green, g_vt_default);
	}
	enable_exit_handler = saved;
	return status;
}

static int monitor_size(int columns_or_rows)
{
#ifdef _WIN32
	//printf("monitor_dimension not yet implemented for windows\n");
	CONSOLE_SCREEN_BUFFER_INFO csbi;
	int columns, rows;

	if (!GetConsoleScreenBufferInfo(GetStdHandle(STD_OUTPUT_HANDLE), &csbi)) {
		return 0;
	}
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
	if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &w) < 0) {
		return 0;
	}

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
	GV_MONITOR_TERMINATED = 1;
}

static int monitor_install_handler(void)
{
#ifdef _WIN32
	return signal(SIGINT, handle_sigint) == SIG_ERR ? -1 : 0;
#else
	struct sigaction action = {0};

	action.sa_handler = handle_sigint;
	sigemptyset(&action.sa_mask);
	/* Interrupt a blocked read at the boot-mode prompt on Ctrl-C. */
	return sigaction(SIGINT, &action, NULL);
#endif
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

static int eeprom_operation(struct options_setting *setting, struct board_info *board,
			     struct eeprom_device *eeprom)
{
	int status;

	switch (setting->eeprom_function) {
	case PARSER_EEPROM_READ_AND_PRINT:
		return bcu_ftdi_eeprom_print(eeprom);
	case PARSER_EEPROM_WRITE_DEFAULT:
		if (!board->eeprom_data)
			return -1;
		status = bcu_ftdi_eeprom_write_default(eeprom, board->eeprom_data);
		if (!status && setting->eeprom_usr_sn)
			status = bcu_ftdi_eeprom_update_usr_sn(eeprom, setting->eeprom_usr_sn);
		if (!status && setting->eeprom_board_rev[0])
			status = bcu_ftdi_eeprom_update_board_rev(eeprom, setting->eeprom_board_rev);
		if (!status && setting->eeprom_soc_rev[0])
			status = bcu_ftdi_eeprom_update_soc_rev(eeprom, setting->eeprom_soc_rev);
		if (!status)
			status = bcu_ftdi_eeprom_print(eeprom);
		if (!status)
			printf("Wrote %s default values to EEPROM\n", setting->board);
		return status;
	case PARSER_EEPROM_UPDATE_USER_SN:
		status = bcu_ftdi_eeprom_update_usr_sn(eeprom, setting->eeprom_usr_sn);
		return status ? status : bcu_ftdi_eeprom_print(eeprom);
	case PARSER_EEPROM_UPDATE_FTDI_SN:
		status = bcu_ftdi_eeprom_update_ftdi_sn(eeprom, (unsigned char *)setting->eeprom_ftdi_sn);
		return status ? status : bcu_ftdi_eeprom_print(eeprom);
	case PARSER_EEPROM_ERASE:
		return bcu_ftdi_eeprom_erase(eeprom);
	default:
		return -1;
	}
}

static int eeprom(struct options_setting *setting)
{
	struct board_info *board = get_board(setting->board);
	int found = 0;

	setting->no_release_pins = 1;
	if (!board)
		return -1;
	if (!setting->eeprom_function || setting->eeprom_function == PARSER_EEPROM_READ_TO_FILE ||
	    setting->eeprom_function == PARSER_EEPROM_WRITE_FROM_FILE) {
		fprintf(stderr, "Specify a supported EEPROM operation\n");
		return -1;
	}

	for (struct mapping *m = board->mappings; m->name; m++) {
		struct eeprom_device *dev;
		void *head = NULL;
		int status;

		if (m->type != ftdi_eeprom && m->type != bcu_eeprom)
			continue;
		found = 1;
		printf("\n>>>>>> Registered %s EEPROM on board >>>>>>\n",
		       m->type == ftdi_eeprom ? "FTDI" : "AT24Cxx");
		dev = build_device_linkedlist_forward(&head, m->path);
		if (!dev) {
			fprintf(stderr, "Could not open EEPROM %s\n", m->name);
			return -1;
		}
		status = eeprom_operation(setting, board, dev);
		free_device_linkedlist_backward(&dev->device);
		if (status) {
			if (status == BCU_EEPROM_INVALID)
				fprintf(stderr, "Invalid EEPROM contents; use -w to write the default values.\n");
			fprintf(stderr, "EEPROM operation on %s failed: %d\n", m->name, status);
			return status;
		}
	}
	if (!found) {
		fprintf(stderr, "This board has no identity EEPROM mapping\n");
		return -1;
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
static const int terminal_exit_signals[] = {SIGHUP, SIGQUIT, SIGPIPE, SIGTERM};
enum { NUM_TERMINAL_EXIT_SIGNALS = sizeof(terminal_exit_signals) / sizeof(int) };

static struct termios saved_termios;
static struct sigaction saved_terminal_actions[NUM_TERMINAL_EXIT_SIGNALS];
static int terminal_mode_set;

static void monitor_terminal_restore(void)
{
	while (tcsetattr(STDIN_FILENO, TCSANOW, &saved_termios) < 0 && errno == EINTR) {
	}
}

static void monitor_terminal_exit_signal(int sig)
{
	monitor_terminal_restore();
	/* SA_RESETHAND has restored the default action for this signal. */
	raise(sig);
}

static int monitor_terminal_block_signals(sigset_t *previous)
{
	sigset_t set;

	sigemptyset(&set);
	for (size_t i = 0; i < NUM_TERMINAL_EXIT_SIGNALS; i++) {
		sigaddset(&set, terminal_exit_signals[i]);
	}
	return sigprocmask(SIG_BLOCK, &set, previous);
}

static void monitor_terminal_restore_actions(size_t count)
{
	for (size_t i = 0; i < count; i++) {
		if (saved_terminal_actions[i].sa_handler == SIG_DFL) {
			sigaction(terminal_exit_signals[i], &saved_terminal_actions[i], NULL);
		}
	}
}

static void monitor_terminal_enter(void)
{
	struct termios term;
	struct sigaction action = {0};
	sigset_t previous;
	size_t installed = 0;

	if (terminal_mode_set || tcgetattr(STDIN_FILENO, &term) == -1 ||
	    monitor_terminal_block_signals(&previous)) {
		return;
	}

	saved_termios = term;
	action.sa_handler = monitor_terminal_exit_signal;
	action.sa_flags = SA_RESETHAND;
	sigfillset(&action.sa_mask);
	for (; installed < NUM_TERMINAL_EXIT_SIGNALS; installed++) {
		int signo = terminal_exit_signals[installed];
		struct sigaction *saved = &saved_terminal_actions[installed];

		if (sigaction(signo, NULL, saved) ||
		    (saved->sa_handler == SIG_DFL && sigaction(signo, &action, NULL))) {
			goto out;
		}
	}
	term.c_lflag &= ~ICANON;
	terminal_mode_set = tcsetattr(STDIN_FILENO, TCSANOW, &term) == 0;

out:
	if (!terminal_mode_set) {
		monitor_terminal_restore_actions(installed);
	}
	sigprocmask(SIG_SETMASK, &previous, NULL);
}

static void monitor_terminal_leave(void)
{
	sigset_t previous;

	if (!terminal_mode_set || monitor_terminal_block_signals(&previous)) {
		return;
	}
	monitor_terminal_restore();
	monitor_terminal_restore_actions(NUM_TERMINAL_EXIT_SIGNALS);
	terminal_mode_set = 0;
	sigprocmask(SIG_SETMASK, &previous, NULL);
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

enum {
	MONITOR_BOOT_CANCEL = -2,
	MONITOR_BOOT_SWITCH = -1,
};

static int monitor_boot_input(FILE *input, int num_modes)
{
	char line[32];
	size_t len = 0;
	int c, invalid = 0, mode = 0;
	const unsigned char *p;

	/* Drain the current line on invalid or overlong input. */
	while (!GV_MONITOR_TERMINATED) {
		c = fgetc(input);
		if (c == EOF) {
			/* A terminal can supply more input after Ctrl-D. */
			clearerr(input);
			return MONITOR_BOOT_CANCEL;
		}
		if (c == '\n')
			break;
		if (c == '\0' || len == sizeof(line) - 1)
			invalid = 1;
		else
			line[len++] = (char)c;
	}
	if (invalid || GV_MONITOR_TERMINATED || num_modes < 0)
		return MONITOR_BOOT_CANCEL;
	if (len && line[len - 1] == '\r')
		len--;
	if (!len)
		return MONITOR_BOOT_SWITCH;
	line[len] = '\0';
	p = (const unsigned char *)line;
	while (isspace(*p))
		p++;
	if (!isdigit(*p))
		return MONITOR_BOOT_CANCEL;
	for (; isdigit(*p); p++) {
		int digit = *p - '0';

		if (mode > (INT_MAX - digit) / 10)
			return MONITOR_BOOT_CANCEL;
		mode = mode * 10 + digit;
	}
	while (isspace(*p))
		p++;
	return !*p && mode < num_modes ? mode : MONITOR_BOOT_CANCEL;
}

static int monitor_reset_options(struct options_setting *reset_setting, struct board_info *board,
				 const struct options_setting *setting, int mode, int num_modes)
{
	const char *name;

	if (mode < MONITOR_BOOT_SWITCH || mode >= num_modes)
		return -1;
	*reset_setting = *setting;
	reset_setting->boot_mode_hex = -1;
	reset_setting->boot_config_hex_size = 0;
	reset_setting->eeprom_cfg_addr = -1;
	for (int i = 0; i < MAX_BOOT_CONFIG_BYTE; i++)
		reset_setting->boot_config_hex[i] = -1;
	if (mode == MONITOR_BOOT_SWITCH) {
		printf("Will boot from BOOT SWITCH%s\n", g_vt_clear_line);
		return 0;
	}

	name = board->boot_modes[mode].name;
	if (!strcmp(name, "custom")) {
		fprintf(stderr, "Custom boot mode requires a byte list on the command line\n");
		return -1;
	}
	reset_setting->boot_mode_hex = board->boot_modes[mode].boot_mode_hex;
	for (const struct boot_config *config = board->boot_configs;
	     config && config->name; config++) {
		if (strcmp(config->name, name) != 0)
			continue;
		for (int i = 0; i < MAX_BOOT_CONFIG_BYTE; i++)
			reset_setting->boot_config_hex[i] = config->boot_config_hex[i];
		break;
	}
	if (validate_boot_request("reset", reset_setting))
		return -1;
	printf("Will boot from %s%s\n", name, g_vt_clear_line);
	return 0;
}

struct rail_stats {
	double vmin, vmax, vavg;
	double cmin, cmax, cavg;
	double pmin, pmax, pavg;
	double data_size;
};

struct sample_channel {
	int pac_index, sensor, rsense;
};

struct sample_rail {
	struct sample_channel sense[2]; /* primary and alternate shunt */
	int sr_gpio[2]; /* SR_ and optional SRD_ */
	int range_pin;
};

struct sample_range_pin {
	char *path;
	int group;
	int blocked;
	int auto_switched;
};

struct sample_pac {
	char *bus_path;
	struct power_device *device;
	struct pac193x_reg_data data;
	uint64_t ready_at;
	int configured;
};

struct sample_pac_route {
	char *path;
	size_t bus_len;
	int addr;
};

struct sample_core {
	struct options_setting *setting;
	struct board_info *board;
	int showid_index[MAX_SHOW_ID];
	int dump_rails[MAX_NUMBER_OF_MAPPING];
	int num_dump_rails;
	int num_of_groups;
	struct group groups[MAX_NUMBER_OF_GROUP];
	struct rail_stats stats[MAX_NUMBER_OF_MAPPING];
	double vnow[MAX_NUMBER_OF_MAPPING];
	double cnow[MAX_NUMBER_OF_MAPPING];
	double pnow[MAX_NUMBER_OF_MAPPING];
	double cnow_fwrite[MAX_NUMBER_OF_MAPPING];
	double pnow_fwrite[MAX_NUMBER_OF_MAPPING];
	double pavg_server[MAX_NUMBER_OF_MAPPING];
	double pavg_server_data_size[MAX_NUMBER_OF_MAPPING];
	int sr_level[MAX_NUMBER_OF_MAPPING];
	int range_level[MAX_NUMBER_OF_MAPPING];
	int range_control;
	double cur_range[MAX_NUMBER_OF_MAPPING];
	double unused_range[MAX_NUMBER_OF_MAPPING];
	struct sample_rail rails[MAX_NUMBER_OF_MAPPING];
	int active_rails[MAX_NUMBER_OF_MAPPING];
	int num_active_rails;
	struct sample_range_pin range_pins[MAX_NUMBER_OF_MAPPING];
	int num_range_pins;
	struct sample_pac pacs[MAX_NUMBER_OF_POWER];
	int active_pacs[MAX_NUMBER_OF_POWER];
	int num_pacs, num_active_pacs;
#ifdef _WIN32
	HANDLE wait_timer;
#endif
	void *head;
	void *end_point;
	char *previous_path;
	char *temp_path;
	int reset_flag;
	int filter_disconnected_rails;
	unsigned long start;
	float degrees;
};

static void rail_stats_init(struct rail_stats *stats)
{
	memset(stats, 0, sizeof(*stats));
	stats->vmin = 99999;
	stats->cmin = 99999;
	stats->pmin = 99999;
}

enum rail_range {
	RAIL_RANGE_MA = 0,
	RAIL_RANGE_UA = 1,
};

/*
 * Update the range history and scale the sample current. The history word
 * keeps the previous range in the high nibble and the active range in the
 * low nibble.
 */
static int rail_range_update(int range_level, int range_control,
			     double avg_current, double *current)
{
	int previous = range_level & 0x0f;
	int range;

	if (range_control == 0)
		range = RAIL_RANGE_MA;
	else if (range_control == 2)
		range = RAIL_RANGE_UA;
	else if ((!previous && avg_current < 1.0) ||
		 (previous && avg_current < 1000.0))
		range = RAIL_RANGE_UA;
	else
		range = RAIL_RANGE_MA;

	if (range == RAIL_RANGE_UA)
		*current *= 1000.0;

	return (previous << 4) | range;
}

static void rail_stats_update(struct rail_stats *stats, double voltage,
			      double current, double power, int range_level,
			      int use_rms)
{
	int previous = (range_level >> 4) & 0x0f;
	int range = range_level & 0x0f;
	double scale = 1.0;

	if (previous != range)
		scale = (range == RAIL_RANGE_UA) ? 1000.0 : 1.0 / 1000.0;

	stats->cmin *= scale;
	stats->cmax *= scale;
	stats->cavg *= scale;
	stats->pmin *= scale;
	stats->pmax *= scale;
	stats->pavg *= scale;

	stats->vmin = (voltage < stats->vmin) ? voltage : stats->vmin;
	stats->cmin = (current < stats->cmin) ? current : stats->cmin;
	stats->pmin = (power < stats->pmin) ? power : stats->pmin;
	stats->vmax = (voltage > stats->vmax) ? voltage : stats->vmax;
	stats->cmax = (current > stats->cmax) ? current : stats->cmax;
	stats->pmax = (power > stats->pmax) ? power : stats->pmax;
	stats->vavg = (stats->data_size * stats->vavg + voltage) /
		      (double)(stats->data_size + 1);
	stats->pavg = (stats->data_size * stats->pavg + power) /
		      ((double)(stats->data_size + 1));
	if (use_rms) {
		stats->cavg = sqrt((stats->data_size * stats->cavg * stats->cavg +
				    current * current) /
				   (double)(stats->data_size + 1));
		stats->pavg = stats->cavg * stats->vavg;
	} else {
		stats->cavg = (stats->data_size * stats->cavg + current) /
			      (double)(stats->data_size + 1);
	}
	stats->data_size += 1;
}

/* Keep one live hardware route. Switching routes may reprogram a mux. */
static void *sample_select_path(struct sample_core *core, char *path)
{
	if (core->previous_path && strcmp(path, core->previous_path) == 0) {
		return core->end_point;
	}
	core->end_point = build_device_linkedlist_smart(&core->head, path, core->head,
						      core->previous_path);
	if (!core->end_point) {
		printf("monitor: failed to open device path %s\n", path);
		core->head = NULL;
		core->previous_path = NULL;
		return NULL;
	}
	core->previous_path = path;
	return core->end_point;
}

static void sample_release_path(struct sample_core *core)
{
	free_device_linkedlist_backward(core->end_point);
	core->head = NULL;
	core->end_point = NULL;
	core->previous_path = NULL;
}

static int sample_add_pac(struct sample_core *core, const struct sample_pac_route *route)
{
	struct sample_pac *pac;

	if (route->addr < 0 || route->addr > 0x7f) {
		return -1;
	}
	/* Logical groups can share a chip, but identical I2C addresses on
	 * different FTDI or mux channels must be sampled independently.
	 */
	for (int i = 0; i < core->num_pacs; i++) {
		struct sample_pac *other = &core->pacs[i];

		if (other->device->power_get_addr(other->device) == route->addr &&
		    strlen(other->bus_path) == route->bus_len &&
		    strncmp(other->bus_path, route->path, route->bus_len) == 0) {
			return i;
		}
	}
	if (core->num_pacs >= MAX_NUMBER_OF_POWER) {
		return -1;
	}
	pac = &core->pacs[core->num_pacs];
	pac->bus_path = malloc(route->bus_len + 1);
	if (!pac->bus_path) {
		return -1;
	}
	memcpy(pac->bus_path, route->path, route->bus_len);
	pac->bus_path[route->bus_len] = '\0';
	pac->device = pac1934_create(route->path + route->bus_len + 1, NULL);
	if (!pac->device) {
		free(pac->bus_path);
		return -1;
	}
	pac->device->power_set_hwfilter(pac->device, core->setting->use_hwfilter);
	return core->num_pacs++;
}

static int sample_build_plan(struct sample_core *core)
{
	struct board_info *board = core->board;
	struct {
		struct sample_pac_route route;
		int ambiguous;
	} groups[MAX_NUMBER_OF_POWER] = {0};
	int alternate_groups[MAX_NUMBER_OF_MAPPING];

	for (int i = 0; board->mappings[i].name; i++) {
		struct mapping *mapping = &board->mappings[i];
		struct sample_pac_route route, *first;
		char sr_name[100];
		struct sample_rail *rail;
		char *leaf;
		int group, sensor, group2, sensor2;

		if (i >= MAX_NUMBER_OF_MAPPING) {
			return -1;
		}
		if (mapping->type != power) {
			continue;
		}
		leaf = strrchr(mapping->path, '/');
		group = leaf && leaf != mapping->path && strncmp(leaf, "/pac1934{", 9) == 0 ?
			extract_parameter_value(leaf + 1, "group") : -1;
		if (group < 1 || group > MAX_NUMBER_OF_POWER) {
			if (!mapping->initinfo) {
				continue;
			}
			printf("monitor: invalid PAC1934 group for rail %s\n", mapping->name);
			return -1;
		}
		route.path = mapping->path;
		route.bus_len = leaf - mapping->path;
		route.addr = extract_parameter_value(leaf + 1, "addr");
		/* Explicit group2 references may target hidden rails. A group can
		 * name several channels on one PAC, but cannot resolve to two PACs.
		 */
		first = &groups[group - 1].route;
		if (!first->path) {
			*first = route;
		} else if (first->addr != route.addr || first->bus_len != route.bus_len ||
			   strncmp(first->path, route.path, route.bus_len) != 0) {
			groups[group - 1].ambiguous = 1;
		}
		if (!mapping->initinfo) {
			continue;
		}
		rail = &core->rails[i];
		rail->range_pin = -1;
		sensor = extract_parameter_value(leaf + 1, "sensor");
		group2 = extract_parameter_value(leaf + 1, "group2");
		sensor2 = extract_parameter_value(leaf + 1, "sensor2");
		if (sensor2 == -1) {
			sensor2 = sensor;
		}
		if (sensor < 1 || sensor > MAX_PAC193X_CHANNELS ||
		    sensor2 < 1 || sensor2 > MAX_PAC193X_CHANNELS) {
			printf("monitor: invalid PAC1934 channel for rail %s\n", mapping->name);
			return -1;
		}
		if ((group2 != -1 || strstr(leaf, "{group2=") || strstr(leaf, ";group2=")) &&
		    (group2 < 1 || group2 > MAX_NUMBER_OF_POWER)) {
			printf("monitor: invalid alternate PAC1934 group for rail %s\n", mapping->name);
			return -1;
		}
		rail->sense[0].pac_index = sample_add_pac(core, &route);
		if (rail->sense[0].pac_index < 0) {
			printf("monitor: failed to prepare PAC1934 for rail %s\n", mapping->name);
			return -1;
		}
		rail->sense[0].sensor = sensor - 1;
		rail->sense[0].rsense = extract_parameter_value(leaf + 1, "rsense1");
		rail->sense[1].pac_index = rail->sense[0].pac_index;
		rail->sense[1].sensor = sensor2 - 1;
		rail->sense[1].rsense = extract_parameter_value(leaf + 1, "rsense2");
		alternate_groups[i] = group2;
		snprintf(sr_name, sizeof(sr_name), "SR_%s", mapping->name);
		rail->sr_gpio[0] = get_item_location(sr_name, board);
		snprintf(sr_name, sizeof(sr_name), "SRD_%s", mapping->name);
		rail->sr_gpio[1] = get_item_location(sr_name, board);
		core->active_rails[core->num_active_rails++] = i;
	}
	for (int i = 0; i < core->num_active_rails; i++) {
		int rail_index = core->active_rails[i];
		int group = alternate_groups[rail_index];
		struct sample_channel *alternate = &core->rails[rail_index].sense[1];
		const char *name = board->mappings[rail_index].name;
		const struct sample_pac_route *route;

		if (group == -1) {
			continue;
		}
		if (groups[group - 1].ambiguous) {
			printf("monitor: ambiguous alternate PAC1934 group %d for rail %s\n", group, name);
			return -1;
		}
		route = &groups[group - 1].route;
		if (!route->path || (alternate->pac_index = sample_add_pac(core, route)) < 0) {
			printf("monitor: failed to prepare alternate PAC1934 group %d for rail %s\n",
			       group, name);
			return -1;
		}
	}
	return 0;
}

static int sample_find_range_pin(struct sample_core *core, const char *path)
{
	for (int i = 0; i < core->num_range_pins; i++) {
		if (strcmp(path, core->range_pins[i].path) == 0)
			return i;
	}
	return -1;
}

static int sample_add_range_pin(struct sample_core *core, int gpio)
{
	char *path = core->board->mappings[gpio].path;
	int pin = sample_find_range_pin(core, path);

	if (pin >= 0)
		return pin;
	/* Each unique path is backed by at least one mapping. */
	pin = core->num_range_pins++;
	core->range_pins[pin].path = path;
	core->range_pins[pin].group = pin;
	return pin;
}

static void sample_build_range_groups(struct sample_core *core)
{
	if (!core->setting->autoranging || core->setting->rangefixed)
		return;

	for (int r = 0; r < core->num_active_rails; r++) {
		struct sample_rail *rail = &core->rails[core->active_rails[r]];
		int group, other;

		if (rail->sr_gpio[0] < 0)
			continue;
		rail->range_pin = sample_add_range_pin(core, rail->sr_gpio[0]);
		if (rail->sr_gpio[1] < 0)
			continue;
		group = core->range_pins[rail->range_pin].group;
		other = sample_add_range_pin(core, rail->sr_gpio[1]);
		other = core->range_pins[other].group;
		if (other == group)
			continue;

		/* SR and SRD must change together, including pins shared by other rails. */
		for (int i = 0; i < core->num_range_pins; i++) {
			if (core->range_pins[i].group == other)
				core->range_pins[i].group = group;
		}
	}

	/* Do not switch a shared shunt without a reading for every affected rail. */
	for (struct mapping *m = core->board->mappings; m->name; m++) {
		static const char *const prefixes[] = {"SR_", "SRD_"};

		if (m->type != power || m->initinfo)
			continue;
		for (size_t i = 0; i < sizeof(prefixes) / sizeof(prefixes[0]); i++) {
			char name[MAX_MAPPING_NAME_LENGTH + 4];
			int gpio, pin;

			snprintf(name, sizeof(name), "%s%s", prefixes[i], m->name);
			gpio = get_item_location(name, core->board);
			if (gpio < 0)
				continue;
			pin = sample_find_range_pin(core, core->board->mappings[gpio].path);
			if (pin >= 0)
				core->range_pins[core->range_pins[pin].group].blocked = 1;
		}
	}
}

static int sample_sync_ranges(struct sample_core *core, int initial)
{
	struct mapping *mappings = core->board->mappings;
	int used[MAX_NUMBER_OF_POWER] = {0};

	for (int r = 0; r < core->num_active_rails; r++) {
		int i = core->active_rails[r];
		struct sample_rail *rail = &core->rails[i];

		if (rail->sr_gpio[0] >= 0) {
			if (initial && core->setting->rangefixed == 1) {
				int level = mappings[i].initinfo & 3;

				if (level < 2) {
					if (set_gpiod(sample_select_path(core, mappings[rail->sr_gpio[0]].path), level)) {
						return -1;
					}
					core->sr_level[i] = level;
				}
			} else {
				for (int p = 0; p < 2 && rail->sr_gpio[p] >= 0; p++) {
					struct mapping *pin = &mappings[rail->sr_gpio[p]];
					struct gpio_device *gd = sample_select_path(core, pin->path);
					int level = pin->initinfo & 0xf;
					unsigned char data;

					if (initial && core->setting->init && level < 2 && set_gpiod(gd, !level)) {
						return -1;
					}
					if (get_gpiod(gd, &data)) {
						return -1;
					}
					core->sr_level[i] = data != 0;
				}
			}
		}

		int range = core->sr_level[i] == 0;
		const struct sample_channel *sense = &rail->sense[range];
		int other_rsense = rail->sense[!range].rsense;
		int pac_index = sense->pac_index;

		if (sense->rsense <= 0 || pac_index < 0) {
			printf("monitor: invalid sense resistor or missing PAC1934 for rail %s\n",
			       mappings[i].name);
			return -1;
		}
		core->cur_range[i] = 100000.0 / sense->rsense;
		core->unused_range[i] = other_rsense ? 100000.0 / other_rsense : INFINITY;
		used[pac_index] = 1;
	}
	core->num_active_pacs = 0;
	for (int i = 0; i < core->num_pacs; i++) {
		if (used[i]) {
			core->active_pacs[core->num_active_pacs++] = i;
		}
	}
	return 0;
}

static uint64_t sample_time_us(void)
{
#ifdef _WIN32
	static LARGE_INTEGER freq;
	LARGE_INTEGER ticks;

	if (!freq.QuadPart) {
		QueryPerformanceFrequency(&freq);
	}
	QueryPerformanceCounter(&ticks);
	return (ticks.QuadPart / freq.QuadPart) * 1000000ULL +
	       (ticks.QuadPart % freq.QuadPart) * 1000000ULL / freq.QuadPart;
#else
	struct timespec now;

	clock_gettime(CLOCK_MONOTONIC, &now);
	return now.tv_sec * 1000000ULL + now.tv_nsec / 1000;
#endif
}

#ifdef _WIN32
static HANDLE sample_create_wait_timer(void)
{
	DWORD access = TIMER_MODIFY_STATE | SYNCHRONIZE;
	HANDLE timer = CreateWaitableTimerExW(NULL, NULL, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
					      access);

	if (!timer) {
		timer = CreateWaitableTimerExW(NULL, NULL, 0, access);
	}
	return timer;
}
#endif

static void sample_wait_until(struct sample_core *core, uint64_t deadline)
{
	uint64_t now;

#ifndef _WIN32
	(void)core;
#endif
	while ((now = sample_time_us()) < deadline) {
		uint64_t remaining = deadline - now;

#ifdef _WIN32
		if (core->wait_timer) {
			LARGE_INTEGER due;

			/* A negative due time is relative, in 100 ns units. */
			due.QuadPart = -(LONGLONG)remaining * 10;
			if (SetWaitableTimer(core->wait_timer, &due, 0, NULL, NULL, FALSE) &&
			    WaitForSingleObject(core->wait_timer, INFINITE) == WAIT_OBJECT_0) {
				continue;
			}
			CloseHandle(core->wait_timer);
			core->wait_timer = NULL;
		}
		Sleep((DWORD)((remaining + 999) / 1000));
#else
		us_sleep((int)remaining);
#endif
	}
}

static int sample_pac_operation(struct sample_core *core, struct sample_pac *pac, int read_data)
{
	struct power_device *pd = pac->device;

	for (int retry = 0; retry < 50; retry++) {
		int status;

		if (pac->ready_at) {
			sample_wait_until(core, pac->ready_at);
		}
		if (read_data) {
			status = pd->power_get_data(pd, &pac->data);
		} else {
			status = pd->power_set_snapshot(pd);
			/* The bus transfer waits for STOP. Round up the timestamp;
			 * even after a transport error the command may have arrived.
			 */
			pac->ready_at = sample_time_us() + PAC1934_REFRESH_DELAY_US + 1;
		}
		if (!status) {
			return retry ? 1 : 0;
		}
		if (read_data && retry < 49) {
			msleep(1);
		}
	}
	printf("monitor: PAC1934 %s at 0x%x failed on %s\n",
	       read_data ? "read" : "refresh", pd->power_get_addr(pd), pac->bus_path);
	return -1;
}

static int sample_select_pac(struct sample_core *core, struct sample_pac *pac)
{
	pac->device->device.parent = sample_select_path(core, pac->bus_path);
	return pac->device->device.parent ? 0 : -1;
}

static int sample_configure_pacs(struct sample_core *core)
{
	for (int i = 0; i < core->num_active_pacs; i++) {
		struct sample_pac *pac = &core->pacs[core->active_pacs[i]];
		struct power_device *pd = pac->device;

		if (pac->configured) {
			continue;
		}
		if (sample_select_pac(core, pac)) {
			return -1;
		}
		if (pd->power_write_bipolar(pd, core->setting->use_bipolar) ||
		    pd->power_write_no_skip(pd, core->setting->use_no_skip)) {
			printf("monitor: failed to configure PAC1934 at 0x%x on %s\n",
			       pd->power_get_addr(pd), pac->bus_path);
			return -1;
		}
		if (sample_pac_operation(core, pac, 0) < 0) { /* latch the new configuration */
			return -1;
		}
		pac->configured = 1;
	}
	return 0;
}

static void sample_build_show_order(struct sample_core *core)
{
	build_power_index_table(core->board, core->showid_index);
	core->num_dump_rails = 0;
	for (int id = 1; id < MAX_SHOW_ID; id++) {
		int rail = core->showid_index[id];

		if (rail >= 0)
			core->dump_rails[core->num_dump_rails++] = rail;
	}
}

static int sample_core_init(struct sample_core *core,
			    struct options_setting *setting,
			    struct board_info *board)
{
	memset(core, 0, sizeof(*core));
	core->setting = setting;
	core->board = board;
	get_msecond(&core->start);
	sample_build_show_order(core);

	for (int i = 0; i < MAX_NUMBER_OF_MAPPING; i++) {
		rail_stats_init(&core->stats[i]);
		core->sr_level[i] = -1;
	}
	groups_init(core->groups, MAX_NUMBER_OF_GROUP);
	core->num_of_groups = parse_groups(core->groups, board);
	if (core->num_of_groups < 0 || sample_build_plan(core) || sample_sync_ranges(core, 1)) {
		return -1;
	}
	sample_build_range_groups(core);
	if (setting->temperature) {
		int temp = get_item_location("temp", board);

		if (temp < 0) {
			printf("temperature: failed to find temperature path\n");
			setting->temperature = 0;
		} else {
			core->temp_path = board->mappings[temp].path;
		}
	}
#ifdef _WIN32
	if (core->num_active_pacs) {
		core->wait_timer = sample_create_wait_timer();
	}
#endif
	return sample_configure_pacs(core);
}

static int sample_toggle_range_pin(struct sample_core *core, char *path)
{
	struct gpio_device *gpio = sample_select_path(core, path);
	unsigned char data;
	int status = get_gpiod(gpio, &data);

	if (!status)
		status = set_gpiod(gpio, data == 0);
	if (status) {
		fprintf(stderr, "monitor: could not switch sense range at %s (%d)\n", path, status);
		return -1;
	}
	msleep(2);
	/* Keep this frame's rail levels until the next sample syncs the GPIOs. */
	core->reset_flag = 1;
	return 0;
}

static int sample_autorange(struct sample_core *core)
{
	enum { RANGE_CHANGE = 1, RANGE_BLOCK = 2 };
	unsigned char decision[MAX_NUMBER_OF_MAPPING] = {0};

	if (!core->setting->autoranging || core->setting->rangefixed || !core->num_range_pins)
		return 0;

	for (int r = 0; r < core->num_active_rails; r++) {
		int i = core->active_rails[r];
		const struct sample_rail *rail = &core->rails[i];
		int range = core->sr_level[i] == 0;
		const struct sample_channel *sense = &rail->sense[range];
		const struct sample_channel *alternate = &rail->sense[!range];
		const struct pac193x_reg_data *data;
		double current;
		int group;

		if (rail->range_pin < 0)
			continue;
		group = core->range_pins[rail->range_pin].group;
		if (core->range_pins[group].blocked)
			continue;
		if (core->sr_level[i] < 0 || alternate->rsense <= 0 || alternate->pac_index < 0 ||
		    alternate->pac_index >= core->num_pacs || alternate->sensor < 0 ||
		    alternate->sensor >= MAX_PAC193X_CHANNELS) {
			decision[group] |= RANGE_BLOCK;
			continue;
		}

		data = &core->pacs[sense->pac_index].data;
		current = fabs(data->vsense[sense->sensor] / sense->rsense);
		/*
		 * Leave a dead band below the narrow limit. Any rail can request a
		 * wider range; every rail entering a narrower range must have room.
		 */
		if (core->unused_range[i] < core->cur_range[i]) {
			if (current <= 0.80 * core->unused_range[i])
				decision[group] |= RANGE_CHANGE;
			else
				decision[group] |= RANGE_BLOCK;
		} else if (core->unused_range[i] > core->cur_range[i] &&
			   current >= 0.95 * core->cur_range[i]) {
			decision[group] |= RANGE_CHANGE;
		}
	}
	for (int i = 0; i < core->num_range_pins; i++) {
		struct sample_range_pin *pin = &core->range_pins[i];

		if (decision[pin->group] != RANGE_CHANGE)
			continue;
		if (sample_toggle_range_pin(core, pin->path))
			return -1;
		core->range_pins[pin->group].auto_switched = 1;
	}
	return 0;
}

static int sample_core_read(struct sample_core *core)
{
	struct options_setting *setting = core->setting;

	if (core->reset_flag) {
		if (sample_sync_ranges(core, 0) || sample_configure_pacs(core)) {
			return -1;
		}
		for (int i = 0; i < core->num_range_pins; i++)
			core->range_pins[i].auto_switched = 0;
		core->reset_flag = 0;
	}
	if (!core->num_active_pacs) {
		msleep(1);
	}
	/* Snapshot every active chip first so their settling times overlap. */
	for (int read_data = 0; read_data <= 1; read_data++) {
		for (int i = 0; i < core->num_active_pacs; i++) {
			struct sample_pac *pac = &core->pacs[core->active_pacs[i]];
			int status;

			if (sample_select_pac(core, pac)) {
				return -1;
			}
			status = sample_pac_operation(core, pac, read_data);
			if (status) { /* Don't publish a partially updated frame. */
				return status;
			}
		}
	}

	if (core->temp_path) {
		struct temp_device *temp = sample_select_path(core, core->temp_path);

		if (!temp) {
			return -1;
		}
		core->degrees = temp->temp_read(temp);
		if (!isfinite(core->degrees)) {
			fprintf(stderr, "monitor: could not read temperature\n");
			return -1;
		}
	}

	if (sample_autorange(core))
		return -1;

	for (int r = 0; r < core->num_active_rails; r++) {
		int i = core->active_rails[r];
		int range = core->sr_level[i] == 0;
		const struct sample_rail *rail = &core->rails[i];
		const struct sample_channel *sense = &rail->sense[range];
		const struct pac193x_reg_data *data = &core->pacs[sense->pac_index].data;
		double vsense = data->vsense[sense->sensor];
		double voltage = data->vbus[sense->sensor] - vsense / 1000000;
		double current = vsense / sense->rsense;

		if (core->filter_disconnected_rails && current < -1000 && voltage < 0.4) {
			voltage = 0;
			current = 0;
		}
		core->cnow_fwrite[i] = current;
		core->pnow_fwrite[i] = current * voltage;

		core->range_level[i] = rail_range_update(core->range_level[i],
							 core->range_control,
							 core->stats[i].cavg,
							 &current);

		double power = current * voltage;
		core->vnow[i] = voltage;
		core->cnow[i] = current;
		core->pnow[i] = power;
		core->pavg_server[i] =
			(core->pavg_server_data_size[i] * core->pavg_server[i] + power) /
			((double)(core->pavg_server_data_size[i] + 1));
		rail_stats_update(&core->stats[i], voltage, current, power,
				  core->range_level[i], setting->use_rms);
		core->pavg_server_data_size[i] += 1;
	}

	for (int k = 0; k < core->num_of_groups; k++) {
		core->groups[k].sum = 0;
		for (int x = 0; x < core->groups[k].num_of_members; x++) {
			int mi = core->groups[k].member_index[x];
			double pnow_t = core->pnow[mi];
			if (core->range_level[mi] == 0x01 ||
			    core->range_level[mi] == 0x11)
				pnow_t = core->pnow[mi] / 1000;
			core->groups[k].sum += pnow_t;
		}
		core->groups[k].max = (core->groups[k].sum > core->groups[k].max) ?
				      core->groups[k].sum : core->groups[k].max;
		core->groups[k].min = (core->groups[k].sum < core->groups[k].min) ?
				      core->groups[k].sum : core->groups[k].min;
		core->groups[k].avg =
			(core->groups[k].avg_data_size * core->groups[k].avg +
			 core->groups[k].sum) /
			(core->groups[k].avg_data_size + 1);
		core->groups[k].avg_data_size++;
	}

	return 0;
}

static void sample_core_free(struct sample_core *core)
{
	sample_release_path(core);
#ifdef _WIN32
	if (core->wait_timer) {
		CloseHandle(core->wait_timer);
		core->wait_timer = NULL;
	}
#endif
	for (int i = 0; i < core->num_pacs; i++) {
		free(core->pacs[i].device);
		free(core->pacs[i].bus_path);
	}
	core->num_pacs = 0;
}

static int sample_toggle_range(struct sample_core *core, int rail_index)
{
	const char *previous = NULL;
	int pin = core->rails[rail_index].range_pin;

	/* Only suppress a second switch of the same unsynced group. */
	if (pin >= 0) {
		int group = core->range_pins[pin].group;

		if (core->range_pins[group].auto_switched)
			return 0;
	}
	for (int p = 0; p < 2; p++) {
		int gpio_id = core->rails[rail_index].sr_gpio[p];
		char *path;

		if (gpio_id < 0)
			continue;
		path = core->board->mappings[gpio_id].path;
		if (previous && strcmp(previous, path) == 0)
			continue;
		if (sample_toggle_range_pin(core, path))
			return -1;
		previous = path;
	}
	return 0;
}

static void sample_dump_label(FILE *fptr, const char *name, const char *unit)
{
	fputc(',', fptr);
	if (!strpbrk(name, ",\"\r\n")) {
		fprintf(fptr, "%s%s", name, unit);
		return;
	}

	fputc('"', fptr);
	for (; *name; name++) {
		if (*name == '"')
			fputc('"', fptr);
		fputc(*name, fptr);
	}
	fputs(unit, fptr);
	fputc('"', fptr);
}

static void sample_dump_header(struct sample_core *core, FILE *fptr)
{
	fputs("time(ms)", fptr);
	for (int i = 0; i < core->num_dump_rails; i++) {
		const char *name = core->board->mappings[core->dump_rails[i]].name;

		sample_dump_label(fptr, name, " voltage(V)");
		sample_dump_label(fptr, name, " current(mA)");
		if (core->setting->pmt)
			sample_dump_label(fptr, name, " power(mW)");
	}
	for (int k = 0; k < core->num_of_groups; k++)
		sample_dump_label(fptr, core->groups[k].name, " Power(mW)");
	if (core->setting->temperature)
		fputs(",Temperature (°C)", fptr);
	fputc('\n', fptr);
}

static void sample_dump_row(struct sample_core *core, FILE *fptr)
{
	unsigned long now;

	get_msecond(&now);
	fprintf(fptr, "%lu", now - core->start);
	for (int i = 0; i < core->num_dump_rails; i++) {
		int k = core->dump_rails[i];

		fprintf(fptr, ",%lf,%lf", core->vnow[k], core->cnow_fwrite[k]);
		if (core->setting->pmt)
			fprintf(fptr, ",%lf", core->pnow_fwrite[k]);
	}
	for (int k = 0; k < core->num_of_groups; k++)
		fprintf(fptr, ",%lf", core->groups[k].sum);
	if (core->setting->temperature)
		fprintf(fptr, ",%.3f", core->degrees);
	fputc('\n', fptr);
}

enum sample_summary_stat {
	SAMPLE_AVG,
	SAMPLE_MAX,
	SAMPLE_MIN,
};

static void sample_dump_summary_row(struct sample_core *core, FILE *fptr,
				    enum sample_summary_stat stat)
{
	const char *const labels[] = {
		core->setting->use_rms ? "AVG(RMS for current)" : "AVG", "MAX", "MIN",
	};

	fputs(labels[stat], fptr);
	for (int i = 0; i < core->num_dump_rails; i++) {
		int k = core->dump_rails[i];
		const struct rail_stats *stats = &core->stats[k];
		const double voltage[] = {stats->vavg, stats->vmax, stats->vmin};
		const double current[] = {stats->cavg, stats->cmax, stats->cmin};
		double scale = (core->range_level[k] & 0x0f) == RAIL_RANGE_UA ? 1000.0 : 1.0;

		fprintf(fptr, ",%lf,%lf", voltage[stat], current[stat] / scale);
	}
	for (int k = 0; k < core->num_of_groups; k++) {
		const struct group *group = &core->groups[k];
		const double power[] = {group->avg, group->max, group->min};

		fprintf(fptr, ",%lf", power[stat]);
	}
	/* Temperature is a per-frame reading, with no accumulated statistics. */
	if (core->setting->temperature)
		fputc(',', fptr);
	fputc('\n', fptr);
}

static void sample_dump_summary(struct sample_core *core, FILE *fptr)
{
	if (!(GV_MONITOR_TERMINATED && core->setting->dump_statistics && !core->setting->pmt))
		return;

	sample_dump_summary_row(core, fptr, SAMPLE_AVG);
	sample_dump_summary_row(core, fptr, SAMPLE_MAX);
	sample_dump_summary_row(core, fptr, SAMPLE_MIN);
}

static char monitor_range_key(int show_id)
{
	if (show_id >= 1 && show_id <= 26)
		return 'A' + show_id - 1;
	if (show_id >= 27 && show_id <= 52)
		return 'a' + show_id - 27;
	return ' ';
}

static int monitor_range_rail(const struct sample_core *core, char key)
{
	if (key >= 'A' && key <= 'Z')
		return lookup_power_index(core->showid_index, key - 'A' + 1);
	if (key >= 'a' && key <= 'z')
		return lookup_power_index(core->showid_index, key - 'a' + 27);
	return -1;
}

enum { RESET_SAMPLE_AVG = 1, RESET_SAMPLE_MINMAX = 2 };

static void reset_sample_statistics(struct sample_core *core, int scope)
{
	for (int i = 0; i < core->num_active_rails; i++) {
		struct rail_stats *stats = &core->stats[core->active_rails[i]];

		if (scope & RESET_SAMPLE_AVG) {
			stats->cavg = 0;
			stats->vavg = 0;
			stats->pavg = 0;
			stats->data_size = 0;
		}
		if (scope & RESET_SAMPLE_MINMAX) {
			stats->cmin = 99999;
			stats->vmin = 99999;
			stats->pmin = 99999;
			stats->cmax = 0;
			stats->vmax = 0;
			stats->pmax = 0;
		}
	}
	for (int i = 0; i < core->num_of_groups; i++) {
		struct group *group = &core->groups[i];

		if (scope & RESET_SAMPLE_AVG) {
			group->avg = 0;
			group->avg_data_size = 0;
		}
		if (scope & RESET_SAMPLE_MINMAX) {
			group->max = 0;
			group->min = 99999;
		}
	}
}

static int monitor(struct options_setting* setting)
{
	if (monitor_install_handler())
		return -1;
	setting->no_release_pins = 1;
	struct board_info* board = get_board(setting->board);
	if (board == NULL) {
		// printf("entered board model are not supported.\n");
		return -1;
	}

	struct sample_core core;
	struct output_buffer frame = {0};
	int can_reset = get_mapping_type("reset", board) == gpio;
	int can_onoff = get_mapping_type("onoff", board) == gpio;
	char ch = ' ';
	unsigned long avgstart, maxminstart;
	unsigned long times = 0;
	int max_length = get_max_power_name_length(board);
	int narrow_terminal = 0;
	FILE* fptr = NULL;

	max_length = max_length > 25 ? 25 : max_length < 8 ? 8 : max_length;
	if (setting->dump == 1)
	{
		fptr = fopen(setting->dumpname, "w+");
		if (fptr == NULL)
		{
			printf("\nOpen file ERROR!\nPlease check if the \"%s\" file is still opened.\nExit...\n", setting->dumpname);
			return -1;
		}
	}
	if (sample_core_init(&core, setting, board) != 0)
		goto err_out;
	core.filter_disconnected_rails = 1;
	if (setting->dump == 1)
		sample_dump_header(&core, fptr);
	avgstart = core.start;
	maxminstart = core.start;

	printf("%s", g_vt_clear);
	monitor_terminal_enter();

	unsigned long last_display = 0, last_progress = 0;
	while (!GV_MONITOR_TERMINATED)
	{
		unsigned long now_display, interval;
		int candisplay, show_progress;
		int available_width = 0, available_height = 0;
		int sample_status = sample_core_read(&core);
		if (sample_status < 0)
			goto err_out;
		if (sample_status > 0)
			continue;

		if (setting->dump == 1)
			sample_dump_row(&core, fptr);
		times++;

		get_msecond(&now_display);
		interval = last_display ? now_display - last_display : 0;
		candisplay = !setting->nodisplay && (!last_display ||
			((long)interval > setting->refreshms && (!narrow_terminal || interval >= 1000)));
		if (candisplay) {
			int location_length;

			last_display = now_display;
			available_width = monitor_size(GET_COLUMN);
			available_height = monitor_size(GET_ROW);
			output_buffer_printf(&frame, "%s", g_vt_home); //move cursor to the 0,0
			output_buffer_printf(&frame, "%s", g_vt_clear_line);
			output_buffer_printf(&frame, "%s", g_vt_green); //set the word as green

			location_length = max_length + 3;//1 for letter, 1 for space between letter and location_name, 1 for space between location and '|''
			if (core.range_control)
				location_length++; //1 for '*'

			if (available_width - max_length < DISPLAY_WIDTH_MODE_1 || (available_width - max_length <= DISPLAY_WIDTH_MODE_5 && core.range_control == 2))
			{
				output_buffer_printf(&frame, "%s", g_vt_clear);
				output_buffer_printf(&frame, "the command line window's width is too narrow\n");
				output_buffer_printf(&frame, "current width: %d\n", available_width);
				if (core.range_control == 2)
					output_buffer_printf(&frame, "please set window's width to be at least 155 character wide\n");
				else
					output_buffer_printf(&frame, "please set window's width to be at least 85 character wide\n");
				narrow_terminal = 1;
				candisplay = 0;
				goto display_done;
			}
			narrow_terminal = 0;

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

			for (int r = 0; r < core.num_dump_rails; r++)
			{
				int k = core.dump_rails[r];
				char key = ' ';

				if (core.stats[k].pavg == 0 && times > 5)
					continue;

				if (core.sr_level[k] > -1)
					key = monitor_range_key(board->mappings[k].initinfo);
				output_buffer_printf(&frame, "%s%c ", g_vt_default, key);

				if (core.range_level[k] == 0x01 || core.range_level[k] == 0x11)
					output_buffer_printf(&frame, "*");
				output_buffer_padding(&frame, board->mappings[k].name, max_length);

				output_buffer_printf(&frame, "%s", g_vt_green);
				if (!(core.range_level[k] == 0x01 || core.range_level[k] == 0x11) && core.range_control)
					output_buffer_printf(&frame, " ");
				output_buffer_printf(&frame, " |");

				output_buffer_printf(&frame, "%s", g_vt_green);
				output_buffer_printf(&frame, "%-5.2f ", core.vnow[k]);
				output_buffer_printf(&frame, "%-5.2f ", core.stats[k].vavg);
				if (available_width - max_length > DISPLAY_WIDTH_MODE_4)
				{
					output_buffer_printf(&frame, "%-5.2f ", core.stats[k].vmax);
					output_buffer_printf(&frame, "%-5.2f ", core.stats[k].vmin);
				}

				output_buffer_printf(&frame, "%s", g_vt_yellow);
				output_buffer_printf(&frame, "|");

				if(core.range_level[k] == 0x01 || core.range_level[k] == 0x11)
					output_buffer_printf(&frame, "%s", g_vt_back_enable);
				output_buffer_printf(&frame, "%s", g_vt_yellow);

				if (core.range_control != 2)
				{
					output_buffer_printf(&frame, "%-6.2f ", core.cnow[k]);
					output_buffer_printf(&frame, "%-6.2f ", core.stats[k].cavg);
					if (available_width - max_length > DISPLAY_WIDTH_MODE_3)
					{
						output_buffer_printf(&frame, "%-7.2f ", core.stats[k].cmax);
						output_buffer_printf(&frame, "%-6.2f ", core.stats[k].cmin);
					}
				}
				else
				{
					output_buffer_printf(&frame, "%-9.2f ", core.cnow[k]);
					output_buffer_printf(&frame, "%-9.2f ", core.stats[k].cavg);
					if (available_width - max_length > DISPLAY_WIDTH_MODE_3)
					{
						output_buffer_printf(&frame, "%-9.2f ", core.stats[k].cmax);
						output_buffer_printf(&frame, "%-9.2f ", core.stats[k].cmin);
					}
				}

				output_buffer_printf(&frame, "%s", g_vt_kcyn);
				output_buffer_printf(&frame, "|");

				output_buffer_printf(&frame, "%s", g_vt_kcyn);
				if (core.range_control != 2)
				{
					output_buffer_printf(&frame, "%-6.2f ", core.pnow[k]);
					output_buffer_printf(&frame, "%-6.2f ", core.stats[k].pavg);
					if (available_width - max_length > DISPLAY_WIDTH_MODE_2)
					{
						output_buffer_printf(&frame, "%-7.2f ", core.stats[k].pmax);
						output_buffer_printf(&frame, "%-6.2f ", core.stats[k].pmin);
					}
				}
				else
				{
					output_buffer_printf(&frame, "%-10.2f ", core.pnow[k]);
					output_buffer_printf(&frame, "%-10.2f ", core.stats[k].pavg);
					if (available_width - max_length > DISPLAY_WIDTH_MODE_2)
					{
						output_buffer_printf(&frame, "%-10.2f ", core.stats[k].pmax);
						output_buffer_printf(&frame, "%-10.2f ", core.stats[k].pmin);
					}
				}
				if(core.range_level[k] == 0x01 || core.range_level[k] == 0x11)
					output_buffer_printf(&frame, "%s", g_vt_back_default);

				output_buffer_printf(&frame, "%s", g_vt_red);
				if (core.sr_level[k] == -1)
				{
					output_buffer_printf(&frame, "|[*]%-8.2f", core.cur_range[k]);
				}
				else
				{
					output_buffer_printf(&frame, "|%s[%s]%-8.2f %s[%s]%-8.2f", core.sr_level[k] ? g_vt_red : g_vt_dark_red,
									     core.sr_level[k] ? "*" : " ",
									     core.sr_level[k] ? core.cur_range[k] : core.unused_range[k],
									     core.sr_level[k] ? g_vt_dark_red : g_vt_red,
									     core.sr_level[k] ? " " : "*",
									     core.sr_level[k] ? core.unused_range[k] : core.cur_range[k]);
				}

				output_buffer_printf(&frame, "%s\n", g_vt_clear_line);
			}
			//then display group
			int max_group_length = 17;
			if (core.num_of_groups > 0)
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
				if(core.range_control)
					output_buffer_printf(&frame, " |%-9s %-9s %-9s %-9s", "now", setting->use_rms ? "rms" : "avg", "max", "min");
				else
					output_buffer_printf(&frame, " |%-6s %-6s %-6s %-6s", "now", setting->use_rms ? "rms" : "avg", "max", "min");
				output_buffer_printf(&frame, "%s", g_vt_default);
				output_buffer_printf(&frame, " |Group members%s\n", g_vt_clear_line);
				output_buffer_printf(&frame, "%s", g_vt_default);
				output_buffer_padding(&frame, "---------------------------------------------------------------------------------------------------------------------------------------------------------", available_width);
			}
			for (int k = 0; k < core.num_of_groups; k++)
			{
				output_buffer_padding(&frame, core.groups[k].name, max_group_length);
				output_buffer_printf(&frame, "%s", g_vt_kcyn);
				output_buffer_printf(&frame, " |");
				if(core.range_control)
				{
					output_buffer_printf(&frame, "%-9.4f ", core.groups[k].sum);
					output_buffer_printf(&frame, "%-9.4f ", core.groups[k].avg);
					output_buffer_printf(&frame, "%-9.4f ", core.groups[k].max);
					output_buffer_printf(&frame, "%-9.4f", core.groups[k].min);
				}
				else
				{
					output_buffer_printf(&frame, "%-6.2f ", core.groups[k].sum);
					output_buffer_printf(&frame, "%-6.2f ", core.groups[k].avg);
					output_buffer_printf(&frame, "%-6.2f ", core.groups[k].max);
					output_buffer_printf(&frame, "%-6.2f", core.groups[k].min);
				}
				output_buffer_printf(&frame, "%s", g_vt_default);
				output_buffer_printf(&frame, " |");
				// output_buffer_printf(&frame, "  ");
				if(core.range_control)
				{
					if (strlen(core.groups[k].member_list) < (size_t)(available_width - max_group_length - 42))
						output_buffer_printf(&frame, "%s%s\n", core.groups[k].member_list, g_vt_clear_line);
					else
					{
						output_buffer_padding(&frame, core.groups[k].member_list, available_width - max_group_length - 42 - 10);
						output_buffer_printf(&frame, "...%s\n", g_vt_clear_line);
					}
				}
				else
				{
					if (strlen(core.groups[k].member_list) < (size_t)(available_width - max_group_length - 30))
						output_buffer_printf(&frame, "%s%s\n", core.groups[k].member_list, g_vt_clear_line);
					else
					{
						output_buffer_padding(&frame, core.groups[k].member_list, available_width - max_group_length - 30 - 10);
						output_buffer_printf(&frame, "...%s\n", g_vt_clear_line);
					}
				}
			}

			output_buffer_printf(&frame, "%s\n", g_vt_clear_line);
			output_buffer_printf(&frame, "%s", g_vt_default);
			unsigned long now;
			get_msecond(&now);
			int cap_interval;
			if (setting->temperature)
				output_buffer_printf(&frame, "SoC Temp: %.3f °C   ", core.degrees);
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

			output_buffer_printf(&frame, "Display freq: %.2fHz      Total sampling times: %lu%s\n",
					     interval ? 1000.0 / interval : 0.0, times, g_vt_clear_line);
		}
	display_done:
		output_buffer_flush(&frame);

		show_progress = setting->dump && (candisplay || !last_progress || now_display - last_progress >= 1000);
		if (show_progress)
		{
			unsigned long elapsed = now_display - core.start;
			unsigned long sample_rate = elapsed ? (unsigned long)(1000.0 * times / elapsed) : 0;

			last_progress = now_display;
			printf("Dump data to \"%s\" for %lums, %lu times, %lu times/sec%s\n",
			       setting->dumpname, elapsed, times, sample_rate, g_vt_clear_line);
			if (setting->nodisplay == 1)
				printf("Ctrl-C to exit...%s\n", g_vt_clear_line);
			printf("%s\n", g_vt_clear_line);
		}

		ch = catch_input_char();

		if (setting->nodisplay == 0 && candisplay == 1 && available_height >= 43)
		{
			printf("Hot-key: 1=reset %s; 2=reset MaxMin; 3=reset %s and MaxMin; 4=switch show mA/auto/uA;%s\n",
						setting->use_rms ? "RMS" : "Avg", setting->use_rms ? "RMS" : "Avg", g_vt_clear_line);
			printf("         %s%sCtrl-C to exit...%s\n",
			       can_reset ? "5=reset board; " : "",
			       can_onoff ? "6=resume the board; " : "", g_vt_clear_line);
			printf("press the letter on keyboard to control coresponding extra sense resistor(Extra SR)%s\n", g_vt_clear_line);
			printf("pressed %s(Please pay attention to letter case)%s: %c%s\n", g_vt_red, g_vt_default, ch, g_vt_clear_line);
		}
		else if (setting->nodisplay == 0 && candisplay == 1 && available_height < 43 && setting->rangefixed == 0)
		{
			printf("press letter to switch sense resistor%s(Please pay attention to letter case)%s; Ctrl-C to exit...%s\n", g_vt_red, g_vt_default, g_vt_clear_line);
		}
		if (isdigit((unsigned char)ch) && !setting->nodisplay)
		{
			int hotkey_index = (int)ch - '0';
			switch (hotkey_index)
			{
			case 1:
				reset_sample_statistics(&core, RESET_SAMPLE_AVG);
				get_msecond(&avgstart);
				break;
			case 2:
				reset_sample_statistics(&core, RESET_SAMPLE_MINMAX);
				get_msecond(&maxminstart);
				break;
			case 3:
				reset_sample_statistics(&core, RESET_SAMPLE_AVG | RESET_SAMPLE_MINMAX);
				get_msecond(&maxminstart);
				avgstart = maxminstart;
				break;
			case 4:
				if (!setting->dump_statistics)
				{
					core.range_control++;
					if (core.range_control > 2)
						core.range_control = 0;
				}
				break;
			case 5: {
				struct options_setting reset_setting;
				int mode, num_modes;

				if (!can_reset) {
					printf("This board has no reset GPIO%s\n", g_vt_clear_line);
					break;
				}
				num_modes = lsbootmode(setting, LSBOOTMODE_SHOWID);
				printf("Enter a boot mode number, or press Enter to use BOOT SWITCH: ");
				fflush(stdout);
				monitor_terminal_leave();
				mode = monitor_boot_input(stdin, num_modes);
				if (GV_MONITOR_TERMINATED)
					break;
				monitor_terminal_enter();
				if (monitor_reset_options(&reset_setting, board, setting, mode, num_modes)) {
					printf("Reset canceled%s\n", g_vt_clear_line);
					break;
				}

				sample_release_path(&core);
				if (reset(&reset_setting))
					goto err_out;
				ft4232h_i2c_remove_all(enable_exit_handler);
				for (int i = 0; i < core.num_pacs; i++) {
					core.pacs[i].configured = 0;
					core.pacs[i].ready_at = 0;
				}

				msleep(300); //wait PMIC power on

				printf("reset Avg/Max/Min values%s\n", g_vt_clear_line);
				reset_sample_statistics(&core, RESET_SAMPLE_AVG | RESET_SAMPLE_MINMAX);
				get_msecond(&maxminstart);
				avgstart = maxminstart;
				core.reset_flag = 1;

				break;
			}
			case 6:
				if (!can_onoff) {
					printf("This board has no ON/OFF GPIO%s\n", g_vt_clear_line);
					break;
				}
				printf("\nSimulate pressing the ON/OFF button once shortly%s\n", g_vt_clear_line);
				sample_release_path(&core);
				if (onoff(setting, 500, DONT_INIT))
					goto err_out;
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
			if (get_mapping_type("ptc", board) == ptc) {
				setting->ptc_temp = num / 100.0;
				sample_release_path(&core);
				if (ptc_set_current_temperature(setting))
					goto err_out;
			} else {
				printf("This board has no PTC device%s\n", g_vt_clear_line);
			}
		}

		if (setting->rangefixed == 0 && !setting->nodisplay)
		{
			int sr_index = monitor_range_rail(&core, ch);

			if (sr_index >= 0 && sample_toggle_range(&core, sr_index)) {
				goto err_out;
			}
		}
		if (candisplay || show_progress) {
			printf("%s", g_vt_clear_remain);
		}
	}

	monitor_terminal_leave();
	sample_core_free(&core);
	if (setting->dump == 1)
	{
		sample_dump_summary(&core, fptr);
		fclose(fptr);
	}
	printf("%s", g_vt_clear);
	printf("%s", g_vt_home);
	output_buffer_free(&frame);
	return 0;

err_out:
	monitor_terminal_leave();
	sample_core_free(&core);
	if (fptr)
		fclose(fptr);
	output_buffer_free(&frame);
	return -1;
}


#if defined(linux) || defined(__APPLE__)
#include <arpa/inet.h>
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#endif

#define PORT 65432
#define SERVER_TIMESTAMP_SIZE 32
#define SERVER_ACCEPT_POLL_MS 100
#define SERVER_SEND_TIMEOUT_US 2000000ULL
#define SERVER_SHUTDOWN_TIMEOUT_MS 250

#ifdef _WIN32
typedef SOCKET server_socket;
typedef int server_socklen;
#define SERVER_INVALID_SOCKET INVALID_SOCKET
#define SERVER_SHUT_WR SD_SEND
#define SERVER_GRACEFUL_EXIT 1
#else
typedef int server_socket;
typedef socklen_t server_socklen;
#define SERVER_INVALID_SOCKET (-1)
#define SERVER_SHUT_WR SHUT_WR
#define SERVER_GRACEFUL_EXIT 0
#endif

enum server_request {
	SERVER_REQUEST_INCOMPLETE,
	SERVER_REQUEST_DATA,
	SERVER_REQUEST_QUIT,
	SERVER_REQUEST_UNSUPPORTED,
};

enum server_client_status {
	SERVER_CLIENT_FATAL = -2,
	SERVER_CLIENT_ERROR = -1,
	SERVER_CLIENT_CONTINUE = 0,
	SERVER_CLIENT_EOF,
	SERVER_CLIENT_QUIT,
};

struct server_client {
	server_socket socket;
	char input[256];
	size_t input_len;
	struct output_buffer output;
	size_t sent;
	uint64_t send_deadline;
};

static const char *iso8601(char local_time[SERVER_TIMESTAMP_SIZE])
{
	time_t now = time(NULL);
	struct tm *tm = localtime(&now);

	if (!tm)
		return NULL;

#ifdef _WIN32
	/* strftime's %z can be a time-zone name in the Windows CRT. */
	struct tm local = *tm;
	time_t local_as_utc = _mkgmtime(&local);
	double offset = difftime(local_as_utc, now);
	unsigned int minutes;

	if (local_as_utc == (time_t)-1 || offset <= -86400 || offset >= 86400 ||
	    strftime(local_time, SERVER_TIMESTAMP_SIZE, "%Y-%m-%dT%H:%M:%S", tm) != 19)
		return NULL;
	minutes = (unsigned int)fabs(offset) / 60;
	snprintf(local_time + 19, SERVER_TIMESTAMP_SIZE - 19, "%c%02u:%02u",
		 offset < 0 ? '-' : '+', minutes / 60, minutes % 60);
#else
	if (strftime(local_time, SERVER_TIMESTAMP_SIZE, "%Y-%m-%dT%H:%M:%S%z", tm) != 24 ||
	    (local_time[19] != '+' && local_time[19] != '-') ||
	    strspn(local_time + 20, "0123456789") != 4)
		return NULL;
	local_time[25] = local_time[24];
	local_time[24] = local_time[23];
	local_time[22] = ':';
	local_time[26] = '\0';
#endif
	return local_time;
}

static const char *server_log_time(char timebuf[SERVER_TIMESTAMP_SIZE])
{
	const char *timestamp = iso8601(timebuf);

	return timestamp ? timestamp : "time unavailable";
}

static void server_close_socket(server_socket socket)
{
	if (socket == SERVER_INVALID_SOCKET)
		return;
#ifdef _WIN32
	closesocket(socket);
#else
	close(socket);
#endif
}

static int server_socket_error(void)
{
#ifdef _WIN32
	return WSAGetLastError();
#else
	return errno;
#endif
}

static void server_report_socket_error(const char *operation, int error)
{
#ifdef _WIN32
	fprintf(stderr, "server: %s failed (Winsock error %d)\n", operation, error);
#else
	fprintf(stderr, "server: %s failed: %s\n", operation, strerror(error));
#endif
}

static int server_socket_try_again(int error)
{
#ifdef _WIN32
	return error == WSAEWOULDBLOCK || error == WSAEINTR;
#else
	return error == EAGAIN || error == EWOULDBLOCK || error == EINTR;
#endif
}

static int server_set_nonblocking(server_socket socket)
{
#ifdef _WIN32
	u_long enabled = 1;

	return ioctlsocket(socket, FIONBIO, &enabled);
#else
	int flags = fcntl(socket, F_GETFL);

	return flags < 0 ? -1 : fcntl(socket, F_SETFL, flags | O_NONBLOCK);
#endif
}

static int server_configure_listener(server_socket socket)
{
#ifdef _WIN32
	BOOL enabled = TRUE;
	const int option = SO_EXCLUSIVEADDRUSE;
	const char *name = "set SO_EXCLUSIVEADDRUSE";
#else
	int enabled = 1;
	const int option = SO_REUSEADDR;
	const char *name = "set SO_REUSEADDR";
#endif

	if (server_set_nonblocking(socket)) {
		server_report_socket_error("set listener nonblocking", server_socket_error());
		return -1;
	}
	if (setsockopt(socket, SOL_SOCKET, option, (const char *)&enabled, sizeof(enabled))) {
		server_report_socket_error(name, server_socket_error());
		return -1;
	}
	return 0;
}

static int server_configure_client(server_socket socket)
{
	if (server_set_nonblocking(socket)) {
		server_report_socket_error("set client nonblocking", server_socket_error());
		return -1;
	}
#if defined(SO_NOSIGPIPE) && !defined(MSG_NOSIGNAL)
	int enabled = 1;

	if (setsockopt(socket, SOL_SOCKET, SO_NOSIGPIPE, &enabled, sizeof(enabled))) {
		server_report_socket_error("set SO_NOSIGPIPE", server_socket_error());
		return -1;
	}
#endif
	return 0;
}

static int server_request_separator(char value)
{
	return value == '\r' || value == '\n' || value == '\0';
}

static void server_consume_input(struct server_client *client, size_t count)
{
	client->input_len -= count;
	memmove(client->input, client->input + count, client->input_len);
}

static enum server_request server_match_request(const char *input, size_t length, size_t *matched)
{
	static const struct {
		const char *word;
		size_t len;
		enum server_request request;
	} commands[] = {
		{"data request", sizeof("data request") - 1, SERVER_REQUEST_DATA},
		{"quit", sizeof("quit") - 1, SERVER_REQUEST_QUIT},
	};

	for (size_t i = 0; i < sizeof(commands) / sizeof(commands[0]); i++) {
		size_t needed = commands[i].len;

		if (memcmp(input, commands[i].word, length < needed ? length : needed))
			continue;
		if (length < needed)
			return SERVER_REQUEST_INCOMPLETE;
		*matched = needed;
		return commands[i].request;
	}
	return SERVER_REQUEST_UNSUPPORTED;
}

static enum server_request server_take_request(struct server_client *client)
{
	size_t skip = 0, matched = 0, following;
	enum server_request request;
	const char *tail;

	while (skip < client->input_len && server_request_separator(client->input[skip]))
		skip++;
	if (skip)
		server_consume_input(client, skip);
	if (!client->input_len)
		return SERVER_REQUEST_INCOMPLETE;

	request = server_match_request(client->input, client->input_len, &matched);
	if (request == SERVER_REQUEST_INCOMPLETE)
		return request;
	if (matched) {
		tail = client->input + matched;
		following = client->input_len - matched;
		/* Do not interpret a longer invalid word as a supported command. */
		if (!following || server_request_separator(*tail) ||
		    server_match_request(tail, following, &skip) != SERVER_REQUEST_UNSUPPORTED) {
			server_consume_input(client, matched);
			return request;
		}
	}

	/* Invalid unframed bytes have no recoverable boundary. If a delimiter
	 * was provided, retain the input after it for the next request.
	 */
	for (skip = 0; skip < client->input_len; skip++) {
		if (server_request_separator(client->input[skip])) {
			skip++;
			break;
		}
	}
	server_consume_input(client, skip);
	return SERVER_REQUEST_UNSUPPORTED;
}

static void server_clear_average(struct sample_core *core)
{
	memset(core->pavg_server, 0, sizeof(core->pavg_server));
	memset(core->pavg_server_data_size, 0, sizeof(core->pavg_server_data_size));
}

static int server_queue_data(struct server_client *client, struct sample_core *core)
{
	char timebuf[SERVER_TIMESTAMP_SIZE];
	const char *timestamp = iso8601(timebuf);

	if (timestamp && output_buffer_printf(&client->output, "%s;", timestamp))
		return -1;
	for (int i = 0; i < core->num_dump_rails; i++) {
		int k = core->dump_rails[i];

		if (output_buffer_printf(&client->output, "%s:%f;",
					 core->board->mappings[k].name, core->pavg_server[k]))
			return -1;
	}
	if (!client->output.len)
		return -1;

	/* The queued reply is fixed while the next window accumulates. */
	server_clear_average(core);
	return 0;
}

static void server_close_client(struct server_client *client, struct sample_core *core)
{
	/* A new connection gets a fresh average, not the old client's window. */
	server_clear_average(core);
	output_buffer_free(&client->output);
	server_close_socket(client->socket);
	client->socket = SERVER_INVALID_SOCKET;
	client->input_len = 0;
	client->sent = 0;
}

static enum server_client_status server_send_response(struct server_client *client)
{
	size_t left = client->output.len - client->sent;
	int flags = 0, sent;

	if (sample_time_us() >= client->send_deadline) {
		fprintf(stderr, "server: response timed out\n");
		return SERVER_CLIENT_ERROR;
	}
#ifdef MSG_NOSIGNAL
	flags = MSG_NOSIGNAL;
#endif
	sent = (int)send(client->socket, client->output.data + client->sent,
			 (int)(left > INT_MAX ? INT_MAX : left), flags);
	if (sent < 0) {
		int error = server_socket_error();

		if (server_socket_try_again(error))
			return SERVER_CLIENT_CONTINUE;
		server_report_socket_error("send", error);
		return SERVER_CLIENT_ERROR;
	}
	if (!sent)
		return SERVER_CLIENT_ERROR;
	client->sent += (size_t)sent;
	if (client->sent == client->output.len) {
		client->sent = 0;
		client->output.len = 0;
	}
	return SERVER_CLIENT_CONTINUE;
}

static enum server_client_status server_service_client(struct server_client *client,
							struct sample_core *core)
{
	enum server_request request;

	if (client->output.len)
		return server_send_response(client);
	request = server_take_request(client);
	if (request == SERVER_REQUEST_INCOMPLETE) {
		int received = (int)recv(client->socket, client->input + client->input_len,
					 (int)(sizeof(client->input) - client->input_len), 0);

		if (!received)
			return SERVER_CLIENT_EOF;
		if (received < 0) {
			int error = server_socket_error();

			if (server_socket_try_again(error))
				return SERVER_CLIENT_CONTINUE;
			server_report_socket_error("recv", error);
			return SERVER_CLIENT_ERROR;
		}
		client->input_len += (size_t)received;
		request = server_take_request(client);
	}

	switch (request) {
	case SERVER_REQUEST_INCOMPLETE:
		return SERVER_CLIENT_CONTINUE;
	case SERVER_REQUEST_QUIT:
		return SERVER_CLIENT_QUIT;
	case SERVER_REQUEST_DATA:
		if (server_queue_data(client, core))
			return SERVER_CLIENT_FATAL;
		break;
	case SERVER_REQUEST_UNSUPPORTED:
		if (output_buffer_printf(&client->output, "%s", "Unsupported request!"))
			return SERVER_CLIENT_FATAL;
		break;
	}
	client->send_deadline = sample_time_us() + SERVER_SEND_TIMEOUT_US;
	return server_send_response(client);
}

static int server_wait_readable(server_socket socket, int timeout_ms)
{
#ifdef _WIN32
	fd_set reads;
	struct timeval timeout = {timeout_ms / 1000, (timeout_ms % 1000) * 1000};

	FD_ZERO(&reads);
	FD_SET(socket, &reads);
	return select(0, &reads, NULL, NULL, &timeout);
#else
	struct pollfd watch = {.fd = socket, .events = POLLIN};

	return poll(&watch, 1, timeout_ms);
#endif
}

static int server_wait_listener(server_socket listener)
{
	int status = server_wait_readable(listener, SERVER_ACCEPT_POLL_MS);

	if (status < 0) {
		int error = server_socket_error();

		if (server_socket_try_again(error))
			return 0;
		server_report_socket_error("wait for connection", error);
	}
	return status;
}

static void server_shutdown_client(server_socket socket, int timeout_ms)
{
	uint64_t now, deadline;
	char buf[256];

	if (socket == SERVER_INVALID_SOCKET || server_set_nonblocking(socket) ||
	    shutdown(socket, SERVER_SHUT_WR)) {
		return;
	}
	deadline = sample_time_us() + (uint64_t)timeout_ms * 1000;
	while ((now = sample_time_us()) < deadline) {
		int wait_ms = (int)((deadline - now + 999) / 1000);
		int n;

		if (server_wait_readable(socket, wait_ms) <= 0) {
			break;
		}
		n = (int)recv(socket, buf, sizeof(buf), 0);
		if (!n || (n < 0 && !server_socket_try_again(server_socket_error()))) {
			break;
		}
	}
}

static int server_accept_try_again(int error)
{
#ifdef _WIN32
	return server_socket_try_again(error) || error == WSAECONNRESET || error == WSAECONNABORTED;
#else
	return server_socket_try_again(error) || error == ECONNABORTED;
#endif
}

static int server_capture(server_socket listener, unsigned int port,
			  struct options_setting *setting, struct board_info *board)
{
	struct sample_core core = {0};
	struct server_client client = {.socket = SERVER_INVALID_SOCKET};
	char logtime[SERVER_TIMESTAMP_SIZE];
	FILE *dump = NULL;
	int initialized = 0, ret = -1;

	GV_MONITOR_TERMINATED = 0;
#ifdef _WIN32
	void (*previous)(int) = signal(SIGINT, handle_sigint);

	if (previous == SIG_ERR) {
		perror("server: signal");
		return -1;
	}
#else
	struct sigaction action = {0}, previous;

	action.sa_handler = handle_sigint;
	sigemptyset(&action.sa_mask);
	if (sigaction(SIGINT, &action, &previous)) {
		perror("server: sigaction");
		return -1;
	}
#endif

	printf("[%s] listening Port %u.\n", server_log_time(logtime), port);
	while (!GV_MONITOR_TERMINATED) {
		int sample_status;
		enum server_client_status client_status;

		if (client.socket == SERVER_INVALID_SOCKET) {
			struct sockaddr_in address;
			server_socklen addr_len = sizeof(address);
			int ready = server_wait_listener(listener);

			if (ready < 0)
				goto out;
			if (!ready || GV_MONITOR_TERMINATED)
				continue;

			client.socket = accept(listener, (struct sockaddr *)&address, &addr_len);
			if (client.socket == SERVER_INVALID_SOCKET) {
				int error = server_socket_error();

				if (server_accept_try_again(error))
					continue;
				server_report_socket_error("accept", error);
				goto out;
			}
			if (GV_MONITOR_TERMINATED)
				break;
			if (server_configure_client(client.socket)) {
				server_close_client(&client, &core);
				continue;
			}
			printf("[%s] Client connected from %s:%u\n", server_log_time(logtime),
			       inet_ntoa(address.sin_addr), (unsigned int)ntohs(address.sin_port));
			if (!initialized) {
				if (sample_core_init(&core, setting, board))
					goto out;
				initialized = 1;
				if (setting->dump) {
					dump = fopen(setting->dumpname, "w");
					if (!dump) {
						perror(setting->dumpname);
						goto out;
					}
					sample_dump_header(&core, dump);
					if (ferror(dump)) {
						perror(setting->dumpname);
						goto out;
					}
				}
			}
		}

		sample_status = sample_core_read(&core);
		if (GV_MONITOR_TERMINATED)
			break;
		if (sample_status < 0)
			goto out;
		if (!sample_status && dump) {
			sample_dump_row(&core, dump);
			if (ferror(dump)) {
				perror(setting->dumpname);
				goto out;
			}
		}
		client_status = server_service_client(&client, &core);
		if (client_status == SERVER_CLIENT_FATAL) {
			fprintf(stderr, "server: could not format response\n");
			goto out;
		}
		if (client_status == SERVER_CLIENT_QUIT) {
			printf("[%s] Client requests to exit server monitor.\n", server_log_time(logtime));
			break;
		}
		if (client_status != SERVER_CLIENT_CONTINUE) {
			printf("[%s] Client disconnected.\n", server_log_time(logtime));
			/* Keep the time base and dump open, but make captured rows visible. */
			if (dump && fflush(dump)) {
				perror(setting->dumpname);
				goto out;
			}
			server_close_client(&client, &core);
		}
	}

	ret = 0;
	if (dump) {
		sample_dump_summary(&core, dump);
		if (ferror(dump)) {
			perror(setting->dumpname);
			ret = -1;
		}
	}
out:
	/* Winsock may keep the exclusive port reserved while a client is active. */
	if (SERVER_GRACEFUL_EXIT && !ret) {
		server_shutdown_client(client.socket, SERVER_SHUTDOWN_TIMEOUT_MS);
	}
	server_close_client(&client, &core);
	if (dump && fclose(dump)) {
		perror(setting->dumpname);
		ret = -1;
	}
	sample_core_free(&core);
#ifdef _WIN32
	signal(SIGINT, previous);
#else
	sigaction(SIGINT, &previous, NULL);
#endif
	return ret;
}

static int server_monitor(struct options_setting *setting)
{
	struct board_info *board = get_board(setting->board);
	struct sockaddr_in server_addr = {0};
	server_socket listener = SERVER_INVALID_SOCKET;
	int ret = -1;

	setting->no_release_pins = 1;
	if (!board)
		return -1;
#ifdef _WIN32
	WSADATA wsa_data;
	int status = WSAStartup(MAKEWORD(2, 2), &wsa_data);

	if (status) {
		server_report_socket_error("WSAStartup", status);
		return -1;
	}
#endif

	listener = socket(AF_INET, SOCK_STREAM, 0);
	if (listener == SERVER_INVALID_SOCKET) {
		server_report_socket_error("socket", server_socket_error());
		goto out;
	}
	if (server_configure_listener(listener)) {
		goto out;
	}
	server_addr.sin_family = AF_INET;
	server_addr.sin_port = htons(PORT);
	server_addr.sin_addr.s_addr = htonl(INADDR_ANY);
	if (bind(listener, (struct sockaddr *)&server_addr, sizeof(server_addr))) {
		server_report_socket_error("bind", server_socket_error());
		goto out;
	}
	if (listen(listener, 5)) {
		server_report_socket_error("listen", server_socket_error());
		goto out;
	}
	ret = server_capture(listener, PORT, setting, board);
out:
	server_close_socket(listener);
#ifdef _WIN32
	WSACleanup();
#endif
	return ret;
}


int check_board_eeprom(struct board_info* board, int retmode)
{
	int mismatch = 0, failed = 0, absent = 0;

	if (!board)
		return -2;
	for (struct mapping *m = board->mappings; m->name; m++) {
		struct eeprom_device *eeprom;
		void *head = NULL;
		int status;

		if (m->type != bcu_eeprom && m->type != ftdi_eeprom)
			continue;
		if (!board->eeprom_data)
			return -2;
		eeprom = build_device_linkedlist_forward(&head, m->path);
		if (!eeprom) {
			failed = -2;
			continue;
		}
		status = bcu_eeprom_checkboard(eeprom, board->eeprom_data);
		free_device_linkedlist_backward(&eeprom->device);
		ft4232h_i2c_remove_all(enable_exit_handler);
		if (!status)
			return 0;
		if (status == BCU_EEPROM_MODEL_MISMATCH || status == BCU_EEPROM_REV_MISMATCH) {
			mismatch = status;
		} else if (status == AT24_EEPROM_ADDRESS_NACK ||
			   status == FTDI_EEPROM_NOT_PROGRAMMED ||
			   status == BCU_EEPROM_INVALID) {
			absent = status;
		} else if (!failed) {
			failed = status;
		}
	}

	if (!retmode)
		return failed ? -2 : -1;
	/* Boards without an EEPROM mapping need no identity check. */
	return mismatch ? mismatch : (failed ? failed : absent);
}

int find_board_by_eeprom(struct options_setting* setting)
{
	int result = -1;

	for (int i = 0; i < num_of_boards; i++) {
		struct board_info* board = get_board_by_id(i);
		int status = check_board_eeprom(board, 0);

		if (!status) {
			strcpy(setting->board, board->name);
			return 0;
		}
		if (status != -1)
			result = status;
	}

	return result;
}

static int select_auto_board(struct options_setting *setting, int selection)
{
	char ids[MAX_NUMBER_OF_USB_DEVICES][MAX_LOCATION_ID_LENGTH] = {0};
	int count = 0, match = -1;
	struct board_info *board;

	if (selection == NO_BOARD_AND_ID || selection == NO_ID) {
		if (ft_list_devices(ids, &count, LIST_DEVICE_MODE_OUTPUT) ||
		    count < 1 || count > MAX_NUMBER_OF_USB_DEVICES) {
			fprintf(stderr, "Could not enumerate FTDI boards.\n");
			return -1;
		}
		if (selection == NO_BOARD_AND_ID && count > 1) {
			fprintf(stderr, "Multiple FTDI boards found; specify -board= or -id=.\n");
			return -1;
		}
	}

	if (selection == NO_ID) {
		board = get_board(setting->board);
		if (!board)
			return -1;
		/* The model is explicit and the only device is unambiguous. */
		if (count == 1 && ids[0][0]) {
			strcpy(GV_LOCATION_ID, ids[0]);
			return 0;
		}

		for (int i = 0; i < count; i++) {
			int status;

			if (!ids[i][0])
				goto unclear;
			strcpy(GV_LOCATION_ID, ids[i]);
			status = check_board_eeprom(board, 0);
			if (status == -1)
				continue;
			if (status || match >= 0)
				goto unclear;
			match = i;
		}
		if (match < 0)
			goto unclear;
		strcpy(GV_LOCATION_ID, ids[match]);
	} else if (selection == NO_BOARD || selection == NO_BOARD_AND_ID) {
		if (selection == NO_BOARD_AND_ID) {
			if (!ids[0][0])
				goto unclear;
			strcpy(GV_LOCATION_ID, ids[0]);
		}
		if (find_board_by_eeprom(setting)) {
			fprintf(stderr, "Could not identify the board at %s; specify -board=.\n",
				GV_LOCATION_ID);
			if (selection == NO_BOARD_AND_ID)
				GV_LOCATION_ID[0] = '\0';
			return -1;
		}
	} else {
		return 0;
	}

	printf("Auto recognized the board %s on location_id=%s\n",
	       setting->board, GV_LOCATION_ID);
	return 0;

unclear:
	GV_LOCATION_ID[0] = '\0';
	fprintf(stderr, "Could not select a unique FTDI board; specify -id=.\n");
	return -1;
}

static int lsftdi(struct options_setting *setting)
{
	char ids[MAX_NUMBER_OF_USB_DEVICES][MAX_LOCATION_ID_LENGTH];
	int count = 0;

	setting->no_release_pins = 1;
	if (!setting->auto_find_board)
		return ft_list_devices(ids, &count, LIST_DEVICE_MODE_PRINT);
	if (ft_list_devices(ids, &count, LIST_DEVICE_MODE_OUTPUT) ||
	    count < 0 || count > MAX_NUMBER_OF_USB_DEVICES) {
		fprintf(stderr, "Could not enumerate FTDI devices.\n");
		return -1;
	}
	if (!count)
		printf("No FTDI devices found.\n");

	/* Listing only requires enumeration; EEPROM identification is best effort. */
	for (int i = 0; i < count; i++) {
		struct options_setting probe = {0};
		int status;

		strcpy(GV_LOCATION_ID, ids[i]);
		status = find_board_by_eeprom(&probe);
		if (!status)
			printf("Auto recognized the board %s on location_id=%s\n", probe.board, ids[i]);
		else
			printf("Unidentified FTDI device on location_id=%s (%s)\n", ids[i],
			       status == -1 ? "no matching EEPROM identity" : "EEPROM probe failed");
	}
	return 0;
}

static int enable_vt_mode(void)
{
#ifdef _WIN32
	HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
	DWORD dwMode;

	if (hOut == NULL || hOut == INVALID_HANDLE_VALUE) {
		clean_vt_color();
		return 0;
	}
	if (!GetConsoleMode(hOut, &dwMode)) {
		DWORD error = GetLastError();

		clean_vt_color();
		return error == ERROR_INVALID_HANDLE ? 0 : -1;
	}

	dwMode |= ENABLE_VIRTUAL_TERMINAL_PROCESSING;
	if (!SetConsoleMode(hOut, dwMode)) {
		clean_vt_color();
		return -1;
	}
#else
	if (!isatty(STDOUT_FILENO)) {
		clean_vt_color();
	}
#endif
	return 0;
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

static int release_pins_before_exit(struct options_setting *setting)
{
	struct board_info *board;
	struct options_setting release;
	int status = 0;

	if (setting->no_release_pins)
		return 0;
	board = get_board(setting->board);
	if (!board || !board->gpio_on_exit || !board->gpio_on_exit[0].name)
		return 0;

	release = *setting;
	release.path[0] = '\0';
	release.delay = 0;
	release.hold = 0;
	printf("\nReleasing pins before exit:\n");
	for (int i = 0; board->gpio_on_exit[i].name; i++) {
		strcpy(release.gpio_name, board->gpio_on_exit[i].name);
		release.output_state = board->gpio_on_exit[i].value;
		if (set_gpio(&release))
			status = -1;
	}
	return status ? status : 1;
}

static int cmd_lsgpio(struct options_setting *setting, int argc, char **argv)
{
	(void)argc;
	(void)argv;
	return lsgpio(setting);
}

static int cmd_set_gpio(struct options_setting *setting, int argc, char **argv)
{
	(void)argc;
	(void)argv;
	return set_gpio(setting);
}

static int cmd_get_gpio_level(struct options_setting *setting, int argc, char **argv)
{
	(void)argc;
	(void)argv;
	return get_gpio_level(setting);
}

static int cmd_set_boot_mode(struct options_setting *setting, int argc, char **argv)
{
	(void)argc;
	(void)argv;
	return set_boot_mode(setting);
}

static int cmd_get_boot_mode(struct options_setting *setting, int argc, char **argv)
{
	(void)argc;
	(void)argv;
	return get_boot_mode(setting);
}

static int cmd_help(struct options_setting *setting, int argc, char **argv)
{
	setting->no_release_pins = 1;
	if (argc == 2)
		print_help(NULL);
	if (argc == 3)
		print_help(argv[2]);
	return 0;
}

static int cmd_eeprom(struct options_setting *setting, int argc, char **argv)
{
	(void)argc;
	(void)argv;
	return eeprom(setting);
}

static int cmd_monitor(struct options_setting *setting, int argc, char **argv)
{
	(void)argc;
	(void)argv;
	return monitor(setting);
}

static int cmd_server(struct options_setting *setting, int argc, char **argv)
{
	(void)argc;
	(void)argv;
	return server_monitor(setting);
}

static int cmd_get_temp(struct options_setting *setting, int argc, char **argv)
{
	(void)argc;
	(void)argv;
	return get_temp(setting);
}

static int cmd_ptc_set_target(struct options_setting *setting, int argc, char **argv)
{
	(void)argc;
	(void)argv;
	return ptc_set_target_temperature(setting);
}

static int cmd_ptc_set_curr_temp(struct options_setting *setting, int argc, char **argv)
{
	(void)argc;
	(void)argv;
	return ptc_set_current_temperature(setting);
}

static int cmd_ptc_get_temp(struct options_setting *setting, int argc, char **argv)
{
	(void)argc;
	(void)argv;
	return ptc_get_temperature(setting);
}

static int cmd_ptc_get_is_stable(struct options_setting *setting, int argc, char **argv)
{
	(void)argc;
	(void)argv;
	return ptc_get_is_stable(setting);
}

static int cmd_ptc_get_is_enable(struct options_setting *setting, int argc, char **argv)
{
	(void)argc;
	(void)argv;
	return ptc_get_is_enable(setting);
}

static int cmd_lsftdi(struct options_setting *setting, int argc, char **argv)
{
	(void)argc;
	(void)argv;
	return lsftdi(setting);
}

static int cmd_lsboard(struct options_setting *setting, int argc, char **argv)
{
	(void)argc;
	(void)argv;
	lsboard(setting);
	return 0;
}

static int cmd_lsbootmode(struct options_setting *setting, int argc, char **argv)
{
	(void)argc;
	(void)argv;
	setting->no_release_pins = 1;
	return lsbootmode(setting, LSBOOTMODE_NSHOWID) < 0 ? -1 : 0;
}

static int cmd_reset(struct options_setting *setting, int argc, char **argv)
{
	(void)argc;
	(void)argv;
	return reset_board(setting);
}

static int cmd_onoff(struct options_setting *setting, int argc, char **argv)
{
	(void)argc;
	(void)argv;
	return onoff_board(setting, setting->hold, INIT_NOW);
}

static int cmd_init(struct options_setting *setting, int argc, char **argv)
{
	(void)argc;
	(void)argv;
	return initialize(setting, DONT_RESET);
}

static int cmd_deinit(struct options_setting *setting, int argc, char **argv)
{
	(void)argc;
	(void)argv;
	return deinitialize(setting, 1);
}

static int cmd_version(struct options_setting *setting, int argc, char **argv)
{
	(void)argc;
	(void)argv;
	setting->no_release_pins = 1;
	return 0;
}

struct command {
	const char *name;
	int (*handler)(struct options_setting *setting, int argc, char **argv);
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

static const struct command *find_command(const char *name)
{
	for (size_t i = 0; i < sizeof(commands) / sizeof(commands[0]); i++) {
		if (!strcmp(name, commands[i].name)) {
			return &commands[i];
		}
	}
	return NULL;
}

static int run_command(const struct command *command, struct options_setting *setting,
		       int argc, char **argv)
{
	int status = command->handler(setting, argc, argv);
	int released = release_pins_before_exit(setting);

	if (status || released < 0) {
		fprintf(stderr, "%s failed (%d)\n", command->name, status ? status : released);
		return EXIT_FAILURE;
	}
	if (!released && !setting->no_release_pins) {
		printf("No pins release before exit required.\n");
	}
	printf("done\n");
	return EXIT_SUCCESS;
}

static int validate_board_identity(struct options_setting *setting, int selection)
{
	int status = check_board_eeprom(get_board(setting->board), 1);

	if (!status)
		return 0;
	if (status == BCU_EEPROM_MODEL_MISMATCH || status == BCU_EEPROM_REV_MISMATCH) {
		fprintf(stderr, "EEPROM board %s does not match -board=%s\n",
			status == BCU_EEPROM_MODEL_MISMATCH ? "model" : "revision", setting->board);
		return -1;
	}
	if (selection == NO_BOARD || selection == NO_BOARD_AND_ID) {
		fprintf(stderr, "Could not recheck the detected board identity (%d)\n", status);
		return -1;
	}
	if (status == AT24_EEPROM_ADDRESS_NACK)
		return 0;
	if (status == BCU_EEPROM_INVALID || status == FTDI_EEPROM_NOT_PROGRAMMED) {
		fprintf(stderr, "No usable EEPROM identity; using the explicitly selected board %s\n",
			setting->board);
		return 0;
	}
	fprintf(stderr, "Could not check the board EEPROM (%d)\n", status);
	return -1;
}

int main(int argc, char** argv)
{
	setbuf(stdin, NULL);
	setbuf(stdout, NULL);

	if (load_board_data() != 0)
		return EXIT_FAILURE;

	print_version();

	if (enable_vt_mode()) {
		fprintf(stderr, "Could not enable console VT mode\n");
	}

	char yamfile[MAX_PATH_LENGTH];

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
			if (get_yaml_file_path(yamfile, sizeof(yamfile)))
				return EXIT_FAILURE;
			printf("\nBCU Config file path: %s\n\n", yamfile);
			return 0;
		}
		break;
	default:
		break;
	}

	char *cmd = argv[1];
	const struct command *command = find_command(cmd);

	if (!command) {
		fprintf(stderr, "Invalid command: %s\n", cmd);
		print_help(NULL);
		return EXIT_FAILURE;
	}
	if (get_yaml_file_path(yamfile, sizeof(yamfile)))
		return EXIT_FAILURE;

	atexit(terminateBCU);
#ifdef _WIN32
	SetThreadPriority(GetCurrentProcess(), HIGH_PRIORITY_CLASS);
#endif

	struct options_setting setting;
	memset(&setting, 0, sizeof(struct options_setting));//initialized to zero
	set_options_default(&setting);

	int selection = parse_board_id_options(argc, argv, &setting);
	if (selection < 0 || select_auto_board(&setting, selection))
		return EXIT_FAILURE;

	if (parse_options(cmd, argc, argv, &setting) == -1) {
		free(setting.dumpname);
		return EXIT_FAILURE;
	}
	if (validate_boot_request(cmd, &setting)) {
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
	    strcmp(cmd, "help") && validate_board_identity(&setting, selection)) {
		free(setting.dumpname);
		return EXIT_FAILURE;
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

	int status = run_command(command, &setting, argc, argv);

	free(setting.dumpname);
	return status;
}
