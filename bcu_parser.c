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
#include<errno.h>
#include<limits.h>
#include<math.h>
#include<stdint.h>

#include "bcu_parser.h"
#include "chip.h"
#include "board.h"

#define MAX_CHIP_SPEC_LENGTH 200
#define MAX_DEVICE_PATH_SEGMENTS 200

extern struct name_and_init_func chip_list[];
extern int num_of_chips;


static const char *find_assignment(const char *specification, const char *name)
{
	const char *ptr = specification;
	size_t length;

	if (specification == NULL || name == NULL || name[0] == '\0') {
		return NULL;
	}
	length = strlen(name);
	while ((ptr = strstr(ptr, name)) != NULL) {
		const char *key = ptr;
		const char *value = ptr + length;

		while (key > specification && isspace((unsigned char)key[-1])) {
			key--;
		}
		if (key == specification || key[-1] == '{' || key[-1] == ';') {
			while (isspace((unsigned char)*value)) {
				value++;
			}
			if (*value == '=') {
				return value + 1;
			}
		}
		ptr += length;
	}
	return NULL;
}

int has_chip_parameter(const char *specification, const char *name)
{
	return find_assignment(specification, name) != NULL;
}

static const char *find_parameter(const char *specification, const char *name,
				  const char **end)
{
	const char *value = find_assignment(specification, name);

	if (!value) {
		return NULL;
	}
	while (isspace((unsigned char)*value)) {
		value++;
	}
	*end = strpbrk(value, ";}");
	return *end && *end > value ? value : NULL;
}

int update_parameter_string(char *path, size_t size, const char *parameter_name,
			    const char *str)
{
	const char *end;
	const char *value = find_parameter(path, parameter_name, &end);
	size_t length, path_length, old_length;

	if (value == NULL || str == NULL)
	{
		return -1;
	}
	length = strlen(str);
	path_length = strlen(path);
	old_length = end - value;
	if (path_length >= size || length >= size ||
	    path_length - old_length >= size - length)
	{
		return -1;
	}
	memmove((char *)value + length, end, strlen(end) + 1);
	memcpy((char *)value, str, length);
	return 0;
}

int extract_parameter_string(const char *chip_specification,
			     const char *parameter_name, char *result, size_t size)
{
	const char *end;
	const char *value;
	size_t length;

	if (result == NULL || size == 0)
	{
		return -1;
	}
	result[0] = '\0';
	value = find_parameter(chip_specification, parameter_name, &end);
	if (value == NULL)
	{
		return -1;
	}
	length = end - value;
	if (length >= size)
	{
		return -1;
	}
	memcpy(result, value, length);
	result[length] = '\0';
	return 0;
}

int extract_parameter_value(const char *chip_specification, const char *parameter_name)
{
	char str[MAX_CHIP_SPEC_LENGTH];
	int status = extract_parameter_string(chip_specification, parameter_name,
					      str, sizeof(str));
	if (status == -1)
	{
		return -1;
	}
	if (str[0] == '0' && str[1] == 'x')
		return strtol(str + 2, NULL, 16);
	else
		return strtol(str, NULL, 10);
}

void get_chip_name(const char* chip_specification, char* chip_name, size_t size)
{
	const char* ptr = strchr(chip_specification, '{');
	size_t length;

	if (size == 0)
		return;
	length = ptr ? (size_t)(ptr - chip_specification) : strlen(chip_specification);
	if (length >= size)
		length = size - 1;
	memcpy(chip_name, chip_specification, length);
	chip_name[length] = '\0';
}

void free_device_linkedlist_backward(struct device* ptr)
{
	while (ptr != NULL)
	{
		struct device* parent = ptr->parent;

		if (parent == NULL && ptr->free != NULL)
			ptr->free(ptr);
		free(ptr);
		ptr = parent;
	}
}

void free_device_linkedlist_forward(struct device* ptr)
{
	while (ptr != NULL)
	{
		struct device* child = ptr->child;

		if (ptr->parent == NULL && ptr->free != NULL)
			ptr->free(ptr);
		free(ptr);
		ptr = child;
	}
}

int get_chip_specification_by_chipname(char* path, char* chip_specification,
				       size_t size, char* chipname)
{
	char now_chip_name[MAX_CHIP_SPEC_LENGTH];
	char remaining_path[MAX_PATH_LENGTH];
	char* token;

	if (size == 0)
		return -1;
	chip_specification[0] = '\0';
	if (path[0] == '/')
		path++; //ignore the first '/'
	if (strlen(path) >= sizeof(remaining_path))
	{
		printf("entered path exceeded maximum length of the buffer\n");
		return -1;
	}
	strcpy(remaining_path, path);

	token = strtok(remaining_path, "/");
	while (token != NULL)
	{
		size_t length = strlen(token);

		if (length >= size)
		{
			chip_specification[0] = '\0';
			return -1;
		}
		memcpy(chip_specification, token, length + 1);
		get_chip_name(chip_specification, now_chip_name, sizeof(now_chip_name));
		if (strcmp(chipname, now_chip_name) == 0) {
			return 0;
		}

		token = strtok(NULL, "/");
	}
	chip_specification[0] = '\0';
	return -1;
}

static const struct name_and_init_func *find_chip(const char *specification)
{
	size_t length = strcspn(specification, "{/");

	for (int index = 0; index < num_of_chips; index++) {
		const struct name_and_init_func *chip = &chip_list[index];

		if (strlen(chip->name) == length && !strncmp(chip->name, specification, length))
			return chip;
	}
	return NULL;
}

int validate_device_path(const char *path, enum device_kind expected)
{
	const char *segment = path;
	enum device_kind kind = DEVICE_NONE;
	size_t count = 0;

	if (!path || strlen(path) >= MAX_PATH_LENGTH)
		return -1;
	while (*(segment += strspn(segment, "/"))) {
		const struct name_and_init_func *chip = find_chip(segment);

		if (++count >= MAX_DEVICE_PATH_SEGMENTS || !chip || chip->parent_kind != kind) {
			fprintf(stderr, "Invalid device path segment '%.*s'\n",
				(int)strcspn(segment, "/"), segment);
			return -1;
		}
		kind = chip->kind;
		segment += strcspn(segment, "/");
	}
	if (!count || (expected != DEVICE_NONE && kind != expected)) {
		fprintf(stderr, "Unexpected device endpoint in path '%s'\n", path);
		return -1;
	}
	return 0;
}

static struct device *create_path_device(char *specification, struct device *parent)
{
	const struct name_and_init_func *chip = find_chip(specification);
	struct device *child = chip->create_funcptr(specification, parent);

	if (!child) {
		fprintf(stderr, "Failed to create %s device\n", chip->name);
		return NULL;
	}
	child->child = NULL;
	if (parent)
		parent->child = child;
	return child;
}

void* build_device_linkedlist_forward(void** head, char* path)
{
	char remaining_path[MAX_PATH_LENGTH];
	struct device *previous = NULL;
	struct device *first = NULL;

	if (head)
		*head = NULL;
	if (validate_device_path(path, DEVICE_NONE))
		return NULL;
	strcpy(remaining_path, path);
	for (char *specification = strtok(remaining_path, "/"); specification;
	     specification = strtok(NULL, "/")) {
		struct device *current = create_path_device(specification, previous);

		if (!current) {
			free_device_linkedlist_backward(previous);
			return NULL;
		}
		if (!first)
			first = current;
		previous = current;
	}
	if (head)
		*head = first;
	return previous;
}

void set_options_default(struct options_setting* setting)
{
	struct options_setting defaults = {
		.location_id = -1,
		.output_state = -1,
		.boot_mode_hex = -1,
		.eeprom_cfg_addr = -1,
		.eeprom_usr_sn = -1,
		.use_bipolar = 1,
		.use_no_skip = 1,
		.ptc_temp = -100,
		.ptc_onoff = -1,
		.ptc_sensor = -1,
	};

	for (unsigned int i = 0; i < MAX_BOOT_CONFIG_BYTE; i++)
		defaults.boot_config_hex[i] = -1;
	*setting = defaults;
}


/*
 * parse the options entered in command line, stores them in the option_setting structure, which use for actual command
 */
static int copy_option_string(char *dest, size_t size, const char *input,
			      const char *option)
{
	size_t length = strlen(input);

	if (length >= size)
	{
		fprintf(stderr, "%s value is too long (maximum %zu characters)\n",
			option, size - 1);
		return -1;
	}
	memcpy(dest, input, length + 1);
	return 0;
}

static int parse_boot_byte(const char *text, int base, const char **end, int *byte)
{
	char *next;
	unsigned long value;

	while (isspace((unsigned char)*text))
		text++;
	if (base == 2 && text[0] == '0' && (text[1] == 'b' || text[1] == 'B'))
		text += 2;
	if (!isxdigit((unsigned char)*text))
		return -1;
	errno = 0;
	value = strtoul(text, &next, base);
	if (next == text || errno == ERANGE || value > 0xff)
		return -1;
	while (isspace((unsigned char)*next))
		next++;
	*end = next;
	*byte = (int)value;
	return 0;
}

/* A NULL setting checks the syntax before probing an automatically selected board. */
static int parse_boot_option(const char *arg, struct options_setting *setting)
{
	const char *input, *end;
	int value, base, is_address = 0;

	if (!strncmp(arg, "-boothex=", 9)) {
		base = 16;
		input = arg + 9;
	} else if (!strncmp(arg, "-bootbin=", 9)) {
		base = 2;
		input = arg + 9;
	} else if (!strncmp(arg, "-cfg_addr=", 10)) {
		is_address = 1;
		input = arg + 10;
		while (isspace((unsigned char)*input))
			input++;
		base = input[0] == '0' && (input[1] == 'x' || input[1] == 'X') ? 16 : 10;
	} else {
		return 0;
	}

	if (parse_boot_byte(input, base, &end, &value) || *end) {
		fprintf(stderr, "Invalid boot option '%s': expected a base-%d byte\n", arg, base);
		return -1;
	}
	if (setting) {
		if (is_address)
			setting->eeprom_cfg_addr = value;
		else
			setting->boot_mode_hex = value;
	}
	return 1;
}

static int parse_custom_boot_bytes(const char *text, struct options_setting *setting)
{
	int bytes[MAX_BOOT_CONFIG_BYTE], count = 0;

	if (!text)
		goto invalid;
	for (;;) {
		const char *end;

		if (count == MAX_BOOT_CONFIG_BYTE || parse_boot_byte(text, 0, &end, &bytes[count]))
			goto invalid;
		count++;
		if (!*end)
			break;
		if (*end != ',')
			goto invalid;
		text = end + 1;
	}
	if (setting) {
		memcpy(setting->boot_config_hex, bytes, count * sizeof(bytes[0]));
		setting->boot_config_hex_size = count;
	}
	return 0;

invalid:
	fprintf(stderr, "Custom boot mode requires 1 to %d comma-separated bytes\n",
		MAX_BOOT_CONFIG_BYTE);
	return -1;
}

static int parse_delay_ms(const char *text, int *delay)
{
	char *end;
	long value;

	while (isspace((unsigned char)*text))
		text++;
	if (*text == '+')
		text++;
	if (!isdigit((unsigned char)*text))
		return -1;
	errno = 0;
	value = strtol(text, &end, 10);
	if (errno == ERANGE || value > INT_MAX)
		return -1;
	while (isspace((unsigned char)*end))
		end++;
	if (*end)
		return -1;
	*delay = (int)value;
	return 0;
}

static int parse_refresh_ms(const char *text, int *refresh)
{
	char *end;
	double hz, ms;

	errno = 0;
	hz = strtod(text, &end);
	if (end == text || errno == ERANGE || !isfinite(hz) || hz <= 0.0)
		return -1;
	while (isspace((unsigned char)*end))
		end++;
	ms = 1000.0 / hz;
	if (*end || ms > INT_MAX)
		return -1;
	*refresh = (int)ms;
	return 0;
}

static int parse_ptc_temperature(const char *text, float *temperature)
{
	char *end;
	long value;

	if (!text)
		return -1;
	errno = 0;
	value = strtol(text, &end, 10);
	if (end == text || errno == ERANGE || value < INT_MIN || value > INT_MAX)
		return -1;
	/* Keep the CLI's existing whole-degree interpretation. */
	if (*end == '.') {
		end++;
		while (isdigit((unsigned char)*end))
			end++;
	}
	while (isspace((unsigned char)*end))
		end++;
	if (*end)
		return -1;
	*temperature = value;
	return 0;
}

int parse_board_id_options(int argc, char** argv, struct options_setting* setting)
{
	//find if the board model is specified first,
	//this way, board dependent setting such as choosing board-specific gpio pin are done correctly
	int argc_count;
	for (argc_count = 2; argc_count < argc; argc_count++)
	{
		//printf("parsing %s\n", argv[argc_count]);
		char* begin = strchr(argv[argc_count], '=');
		char* input = begin ? begin + 1 : NULL;
		int boot_option = parse_boot_option(argv[argc_count], NULL);

		if (boot_option < 0)
			return -1;
		if (boot_option)
			continue;
		if (!strcmp(argv[argc_count], "custom") &&
		    (!strcmp(argv[1], "set_boot_mode") || !strcmp(argv[1], "reset") || !strcmp(argv[1], "init"))) {
			if (parse_custom_boot_bytes(++argc_count < argc ? argv[argc_count] : NULL, NULL))
				return -1;
			continue;
		}
		if (strncmp(argv[argc_count], "-board=", 7) == 0 && strlen(argv[argc_count]) > 7)
		{
			if (copy_option_string(setting->board, sizeof(setting->board),
					       input, "-board") < 0)
			{
				return -1;
			}
			printf("board model is %s\n", setting->board);
			// break;
		}

		if (strncmp(argv[argc_count], "-id=", 4) == 0 && strlen(argv[argc_count]) > 4)
		{
			if (copy_option_string(GV_LOCATION_ID, sizeof(GV_LOCATION_ID),
					       input, "-id") < 0)
			{
				return -1;
			}
			// printf("location_id is %s\n", GV_LOCATION_ID);
		}

		if (strcmp(argv[argc_count], "-auto") == 0)
		{
			setting->auto_find_board = 1;
			printf("will auto find the board...\n");
		}
	}

	if (strcmp(argv[1], "lsftdi") == 0 || strcmp(argv[1], "lsboard") == 0 ||
	    strcmp(argv[1], "version") == 0 || strcmp(argv[1], "help") == 0)
	{
		return 0;
	}

	if (!setting->auto_find_board)
	{
		return NO_USE_AUTO_FIND;
	}
	else
	{
		if (strlen(setting->board) == 0 && strlen(GV_LOCATION_ID) == 0)
			return NO_BOARD_AND_ID; //Not provide -board and -id, try auto find board then
		if (strlen(setting->board) == 0)
			return NO_BOARD; //Not provide -board
		if (strlen(GV_LOCATION_ID) == 0)
			return NO_ID; //Not provide -id
	}

	return 0;
}

int parse_options(char* cmd, int argc, char** argv, struct options_setting* setting)
{
	struct board_info* board = NULL;
	if (strcmp(cmd, "lsftdi") &&
	    strcmp(cmd, "lsboard") &&
	    strcmp(cmd, "version") &&
	    strcmp(cmd, "help"))
	{
		board = get_board(setting->board);
		if (board == NULL)
			return -1;
	}

	for (int i = 2; i < argc; i++)
	{
		//printf("parsing %s\n", argv[i]);
		char* begin = strchr(argv[i], '=');
		char* input = begin ? begin + 1 : NULL;
		int boot_option = parse_boot_option(argv[i], setting);

		if (boot_option < 0)
			return -1;
		if (boot_option)
			continue;
		if (strncmp(argv[i], "-path=", strlen("-path=")) == 0 && strlen(argv[i]) > strlen("-path="))
		{
			if (copy_option_string(setting->path, sizeof(setting->path),
					       input, "-path") < 0)
			{
				return -1;
			}
			printf("set customized path as: %s\n", setting->path);
		}
		else if (strncmp(argv[i], "-id=", 4) == 0 && strlen(argv[i]) > 4)
		{
			if (copy_option_string(GV_LOCATION_ID, sizeof(GV_LOCATION_ID),
					       input, "-id") < 0)
			{
				return -1;
			}
			printf("location_id is %s\n", GV_LOCATION_ID);
		}
		else if (strcmp(argv[i], "-auto") == 0)
		{
			setting->auto_find_board = 1;
			// printf("will auto find the board...\n");
		}
		else if (strncmp(argv[i], "-delay=", 7) == 0)
		{
			if (parse_delay_ms(input, &setting->delay)) {
				fprintf(stderr, "Invalid -delay: expected nonnegative milliseconds\n");
				return -1;
			}
			printf("delay is %d\n", setting->delay);
		}
		else if (strncmp(argv[i], "-hold=", 6) == 0)
		{
			if (parse_delay_ms(input, &setting->hold)) {
				fprintf(stderr, "Invalid -hold: expected nonnegative milliseconds\n");
				return -1;
			}
			printf("hold is %d\n", setting->hold);
		}
		else if (strcmp(argv[i], "high") == 0)
		{
			setting->output_state = 1;
			printf("will set gpio high\n");
		}
		else if (strcmp(argv[i], "low") == 0)
		{
			setting->output_state = 0;
			printf("will set gpio low\n");
		}
		else if (strcmp(argv[i], "-toggle") == 0)
		{
			setting->output_state = 2;
			printf("toggle gpio\n");
		}
		else if (strcmp(argv[i], "1") == 0)
		{
			setting->output_state = 1;
			printf("will set gpio high\n");
		}
		else if (strcmp(argv[i], "0") == 0)
		{
			setting->output_state = 0;
			printf("will set gpio low\n");
		}
		else if (strncmp(argv[i], "-dump=", 6) == 0 && strlen(argv[i]) > 6)
		{
			size_t len;

			setting->dump = 1;
			free(setting->dumpname);
			setting->dumpname = strdup(input);
			if (setting->dumpname == NULL)
				return -1;
			len = strlen(setting->dumpname);
			if (len < strlen(".csv") ||
			    strcmp(setting->dumpname + len - strlen(".csv"), ".csv") != 0)
			{
				char* dumpname = realloc(setting->dumpname,
							 len + strlen(".csv") + 1);
				if (dumpname == NULL)
				{
					free(setting->dumpname);
					setting->dumpname = NULL;
					return -1;
				}
				setting->dumpname = dumpname;
				strcat(setting->dumpname, ".csv");
			}
			printf("dump data into %s file\n", setting->dumpname);
		}
		else if (strcmp(argv[i], "-dump") == 0)
		{
			setting->dump = 1;
			free(setting->dumpname);
			setting->dumpname = strdup("monitor_record.csv");
			if (setting->dumpname == NULL)
				return -1;
			printf("dump data into %s file\n", setting->dumpname);
		}
		else if (strcmp(argv[i], "-pmt") == 0)
		{
			setting->pmt = 1;
		}
		else if (strcmp(argv[i], "-nodisplay") == 0)
		{
			setting->nodisplay = 1;
			if (!setting->dump)
			{
				setting->dump = 1;
				free(setting->dumpname);
				setting->dumpname = strdup("monitor_record.csv");
				if (setting->dumpname == NULL)
					return -1;
				printf("dump data into %s file\n", setting->dumpname);
			}
		}
		else if (strncmp(argv[i], "-hz=", 4) == 0)
		{
			if (parse_refresh_ms(input, &setting->refreshms)) {
				fprintf(stderr, "Invalid -hz: expected a positive display frequency\n");
				return -1;
			}
		}
		else if (strcmp(argv[i], "-rms") == 0)
		{
			setting->use_rms = 1;
		}
		else if (strcmp(argv[i], "-hwfilter") == 0)
		{
			setting->use_hwfilter = 1;
		}
		else if (strcmp(argv[i], "-unipolar") == 0)
		{
			setting->use_bipolar = 0;
		}
		else if (strcmp(argv[i], "-temp") == 0)
		{
			setting->temperature = 1;
		}
		else if (strcmp(argv[i], "-stats") == 0)
		{
			setting->dump_statistics = 1;
		}
		else if (strcmp(argv[i], "-erase") == 0)
		{
			setting->eeprom_function = PARSER_EEPROM_ERASE;
		}
		else if (strcmp(argv[i], "-f") == 0)
		{
			setting->force = 1;
		}
		else if (strcmp(argv[i], "-w") == 0)
		{
			setting->eeprom_function = PARSER_EEPROM_WRITE_DEFAULT;
		}
		else if (strcmp(argv[i], "-r") == 0)
		{
			setting->eeprom_function = PARSER_EEPROM_READ_AND_PRINT;
		}
		else if (strcmp(argv[i], "-wf") == 0)
		{
			setting->eeprom_function = PARSER_EEPROM_WRITE_FROM_FILE;
		}
		else if (strcmp(argv[i], "-rf") == 0)
		{
			setting->eeprom_function = PARSER_EEPROM_READ_TO_FILE;
		}
		else if (!strncmp(argv[i], "-wsn=", 5) || !strncmp(argv[i], "-sn=", 4))
		{
			if (parse_delay_ms(input, &setting->eeprom_usr_sn) ||
			    setting->eeprom_usr_sn > UINT16_MAX) {
				fprintf(stderr, "EEPROM user serial number must be between 0 and %u\n",
					(unsigned int)UINT16_MAX);
				return -1;
			}
			if (argv[i][1] == 'w' && setting->eeprom_function != PARSER_EEPROM_WRITE_DEFAULT)
				setting->eeprom_function = PARSER_EEPROM_UPDATE_USER_SN;
			printf("eeprom user SN will be set to %d\n", setting->eeprom_usr_sn);
		}
		else if (!strncmp(argv[i], "-w_ftdi_sn=", 11))
		{
			if (!bcu_eeprom_valid_usb_serial(input)) {
				fprintf(stderr, "FTDI serial number must contain 1 to 6 hexadecimal digits\n");
				return -1;
			}
			if (setting->eeprom_function != PARSER_EEPROM_WRITE_DEFAULT)
				setting->eeprom_function = PARSER_EEPROM_UPDATE_FTDI_SN;
			setting->eeprom_ftdi_sn = input;
			printf("eeprom FTDI SN will be set to %s\n", setting->eeprom_ftdi_sn);
		}
		else if (strncmp(argv[i], "-brev=", 6) == 0 && strlen(argv[i]) > 6)
		{
			if (copy_option_string((char *)setting->eeprom_board_rev,
					       sizeof(setting->eeprom_board_rev),
					       input, "-brev") < 0)
			{
				return -1;
			}
			if (!bcu_eeprom_valid_revision(input)) {
				fprintf(stderr, "Invalid -brev: expected a letter A through O and a digit\n");
				return -1;
			}
			printf("eeprom user board revision will be set to %s\n", setting->eeprom_board_rev);
		}
		else if (strncmp(argv[i], "-srev=", 6) == 0 && strlen(argv[i]) > 6)
		{
			if (copy_option_string((char *)setting->eeprom_soc_rev,
					       sizeof(setting->eeprom_soc_rev),
					       input, "-srev") < 0)
			{
				return -1;
			}
			if (!bcu_eeprom_valid_revision(input)) {
				fprintf(stderr, "Invalid -srev: expected a letter A through O and a digit\n");
				return -1;
			}
			printf("eeprom user soc revision will be set to %s\n", setting->eeprom_soc_rev);
		}
		else if (strcmp(argv[i], "-restore") == 0)
		{
			setting->restore = 1;
		}
		else if (strcmp(argv[i], "-keep") == 0)
		{
			setting->keep_settings = 1;
		}
		else if (strcmp(argv[i], "-init") == 0)
		{
			setting->init = 1;
		}
		else if (strncmp(argv[i], "-board=", 7) == 0 && strlen(argv[i]) > 7)
		{
			//do nothing
		}
		else if (strncmp(argv[i], "-ptc_temp=", sizeof("-ptc_temp=") - 1) == 0)
		{
			if (parse_ptc_temperature(input, &setting->ptc_temp)) {
				fprintf(stderr, "Invalid -ptc_temp: expected a decimal temperature\n");
				return -1;
			}
			printf("CPU Current Temp is %f Celsius.\n", setting->ptc_temp);
		}
		else if (strncmp(argv[i], "-ptc_onoff=", 11) == 0)
		{
			setting->ptc_onoff = atoi(input);
			printf("PTC is %d \n", setting->ptc_onoff);
		}
		else if (strncmp(argv[i], "-ptc_sensor=", 12) == 0 && strlen(argv[i]) > 12)
		{
			setting->ptc_sensor = atoi(input);
			printf("PTC sensor is set to %d\n", setting->ptc_sensor);
		}
		else if (strcmp(argv[i], "-autoranging") == 0)
		{
			setting->autoranging = 1;
		}
		else
		{
			if (board == NULL)
				return -1;
			int found = 0;
			if (get_mapping_type(argv[i], board) == gpio) {
				found = 1;
				if (copy_option_string(setting->gpio_name, sizeof(setting->gpio_name),
						       argv[i], "GPIO name") < 0)
					return -1;
			}
			int k = 0;
			if (board->boot_modes != NULL)
			{
				while (board->boot_modes[k].name != NULL)
				{
					if (strcmp(board->boot_modes[k].name, argv[i]) == 0)
					{
						found = 1;
						setting->boot_mode_hex = board->boot_modes[k].boot_mode_hex;
						break;
					}
					k++;
				}
			}
			k = 0;
			if (board->boot_configs != NULL)
			{
				while (board->boot_configs[k].name != NULL)
				{
					if (strcmp(board->boot_configs[k].name, argv[i]) == 0)
					{
						found = 1;
						if (strcmp(board->boot_configs[k].name, "custom") == 0)
						{
							if (parse_custom_boot_bytes(++i < argc ? argv[i] : NULL, setting))
								return -1;
						}
						else
						{
							setting->boot_config_hex_size = 0;
							for (int bootcfg_n = 0; bootcfg_n < MAX_BOOT_CONFIG_BYTE; bootcfg_n++)
							{
								setting->boot_config_hex[bootcfg_n] = board->boot_configs[k].boot_config_hex[bootcfg_n];
							}
						}
						break;
					}
					k++;
				}
			}
			if (!found)
			{
				printf("could not recognize input %s\n", argv[i]);
				return -1;
			}
		}
	}
	if (setting->path[0]) {
		enum device_kind kind = DEVICE_NONE;

		if (!strcmp(cmd, "set_gpio") || !strcmp(cmd, "get_level"))
			kind = DEVICE_GPIO;
		else if (!strcmp(cmd, "temp"))
			kind = DEVICE_TEMP;
		else if (!strncmp(cmd, "ptc_", 4))
			kind = DEVICE_PTC;
		if (kind != DEVICE_NONE && validate_device_path(setting->path, kind))
			return -1;
	}
	return 0;
}

static int split_device_path(char *path, char **specifications, size_t size)
{
	size_t count = 0;
	char *token;

	for (token = strtok(path, "/"); token; token = strtok(NULL, "/")) {
		if (count == size - 1) {
			fprintf(stderr, "device path has too many segments\n");
			return -1;
		}
		specifications[count++] = token;
	}
	specifications[count] = NULL;
	return 0;
}

/* Reuse the common prefix. Consume the old chain even on failure. */
void* build_device_linkedlist_smart(void** new_head, char* new_path, void* old_head, char* old_path)
{
	char new_remaining_path[MAX_PATH_LENGTH];
	char old_remaining_path[MAX_PATH_LENGTH];
	char *old_chip_specifications[MAX_DEVICE_PATH_SEGMENTS];
	char *new_chip_specifications[MAX_DEVICE_PATH_SEGMENTS];
	struct device *current = old_head, *previous = NULL;
	void *unused_head;
	int index = 0;

	if (!new_head)
		new_head = &unused_head;
	*new_head = NULL;
	if (!old_head || !old_path) {
		free_device_linkedlist_forward(old_head);
		return build_device_linkedlist_forward(new_head, new_path);
	}
	if (validate_device_path(new_path, DEVICE_NONE))
		goto fail;

	if (new_path[0] == '/')
		new_path++; //ignore the first '/'

	if (old_path[0] == '/')
		old_path++; //ignore the first '/'

	if (strlen(new_path) >= sizeof(new_remaining_path) ||
	    strlen(old_path) >= sizeof(old_remaining_path)) {
		fprintf(stderr, "entered path exceeded maximum length of the buffer\n");
		goto fail;
	}
	strcpy(new_remaining_path, new_path);
	strcpy(old_remaining_path, old_path);

	if (split_device_path(old_remaining_path, old_chip_specifications, MAX_DEVICE_PATH_SEGMENTS) ||
	    split_device_path(new_remaining_path, new_chip_specifications, MAX_DEVICE_PATH_SEGMENTS))
		goto fail;

	while (new_chip_specifications[index] != NULL && old_chip_specifications[index] != NULL
		&& strcmp(new_chip_specifications[index], old_chip_specifications[index]) == 0)
	{
		if (!current)
			goto fail;
		previous = current;
		current = current->child;
		index++;
	}
	/*
	not able to find a simple solution across all situation, i decided to handle this problem by cases
	after the while loop above; most important thing to realize:
	1,previous points to the last identical chip specification between two path, right before they diverge
	2,current and index points to the first difference between the two path.
	*/
	if (index == 0)//case 0: they are different since the very beginning
	{
		//printf("completely different\n");
		//free all and completely rebuild
		free_device_linkedlist_forward(old_head);
		return build_device_linkedlist_forward(new_head, new_path);
	}
	else if (new_chip_specifications[index] == NULL && old_chip_specifications[index] == NULL)//case 1: they are identical
	{
		//printf("same\n");
		//no need to free anything
		*new_head = old_head;
		return previous;
	}
	else if (new_chip_specifications[index] != NULL && old_chip_specifications[index] != NULL)//case 2: they differ before any of them ends
	{
		//printf("different before end!\n");		
		free_device_linkedlist_forward(current);//free everything since the first difference
		*new_head = old_head;
		current = NULL;
		previous->child = NULL;
		//need reallocation in next step
	}
	else if (new_chip_specifications[index] == NULL && old_chip_specifications[index] != NULL)//case 3: the new one is a subset of old one
	{
		//printf("new shorter\n");		
		free_device_linkedlist_forward(current);//free unwanted extra parts
		*new_head = old_head;
		previous->child = NULL;
		return previous;

	}
	else if (new_chip_specifications[index] != NULL && old_chip_specifications[index] == NULL)//case 4 the old one is a subset of new one
	{
		//printf("old shorter\n");		
		//no need to free anything
		*new_head = old_head;
		//need reallocation in next step
	}

	//reallocation
	while (new_chip_specifications[index] != NULL)
	{
		current = create_path_device(new_chip_specifications[index], previous);
		if (!current)
			goto fail;
		previous = current;
		index++;
	}
	return current;

fail:
	free_device_linkedlist_forward(old_head);
	*new_head = NULL;
	return NULL;
}

static int parse_group(int id, struct group* group_ptr, struct board_info* board)
{
	const struct board_power_group *source = &board->power_groups[id];
	char group_member_string[sizeof(group_ptr->member_list)];
	char *group_member_name;
	size_t name_length = strlen(source->group_name);
	size_t members_length;

	if (!name_length || name_length >= sizeof(group_ptr->name) || !source->group_string)
		return -1;
	members_length = strlen(source->group_string);
	if (members_length >= sizeof(group_member_string))
		return -1;
	memcpy(group_ptr->name, source->group_name, name_length + 1);
	memcpy(group_ptr->member_list, source->group_string, members_length + 1);
	memcpy(group_member_string, source->group_string, members_length + 1);
	group_ptr->num_of_members = 0;
	group_member_name = strtok(group_member_string, ",");
	while (group_member_name != NULL)
	{
		int mapping_index = 0;
		int found = 0;

		if (group_ptr->num_of_members >= MAX_NUMBER_OF_POWER)
			return -1;
		while (board->mappings[mapping_index].name != NULL)
		{
			if (board->mappings[mapping_index].type == power)
			{
				if (strcmp(group_member_name, board->mappings[mapping_index].name) == 0)
				{
					found = 1;
					group_ptr->member_index[group_ptr->num_of_members] = mapping_index;
					group_ptr->num_of_members++;
					break;
				}
			}

			mapping_index++;
		}
		if (found == 0)
			return -1;
		group_member_name = strtok(NULL, ",");
	}
	return 0;
}

int parse_groups(struct group* groups, struct board_info* board)
{
	int num_of_groups = 0;

	if (board->power_groups == NULL)
		return num_of_groups;

	while (board->power_groups[num_of_groups].group_name != NULL)
	{
		if (num_of_groups >= MAX_NUMBER_OF_GROUP)
		{
			printf("too many power groups, max %d\n", MAX_NUMBER_OF_GROUP);
			return -1;
		}
		num_of_groups++;
	}

	for (int i = 0; i < num_of_groups; i++) {
		if (parse_group(i, &groups[i], board) == -1) {
			printf("failed to understand the power groups setting\n");
			return -1;
		}
	}

	return num_of_groups;
}

void groups_init(struct group* groups, int num)
{
	for (int i = 0; i < num; i++)
	{
		groups[i].min = 0;
		groups[i].max = 0;
		groups[i].sum = 0;
		groups[i].avg = 0;
		groups[i].avg_data_size = 0;
		groups[i].extrema_valid = 0;
	}
}

static unsigned long version_component(const char **version)
{
	const char *p = *version;
	char *end;
	unsigned long value = 0;

	if (*p == '\0')
		return 0;
	if (isdigit((unsigned char)*p))
		value = strtoul(p, &end, 10);
	else
		end = (char *)p;

	/* Dots in a prerelease or build suffix are not version components. */
	while (*end && *end != '.' && *end != '-' && *end != '+') {
		end++;
	}
	*version = *end == '.' ? end + 1 : "";
	return value;
}

int compare_version(const char *v1, const char *v2)
{
	for (;;) {
		unsigned long a, b;

		if (*v1 == '\0' && *v2 == '\0')
			return 0;
		a = version_component(&v1);
		b = version_component(&v2);
		if (a != b)
			return a < b ? -1 : 1;
	}
}
