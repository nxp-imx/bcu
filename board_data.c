/*
* Copyright 2026 NXP.
*
* SPDX-License-Identifier: BSD-3-Clause
*/
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include "libyaml/include/yaml.h"
#else
#include <yaml.h>
#endif

#include "board.h"
#include "bcu_ftdi_eeprom.h"
#include "boards_data.h"

struct board_info *board_list;
int num_of_boards;
struct ftdi_eeprom_field_code_tb *ftdi_eeprom_field;

struct yaml_node {
	int type;
	char *scalar;
	char **keys;
	struct yaml_node **values;
	size_t count;
};

enum yaml_node_type {
	YAML_NODE_SCALAR,
	YAML_NODE_SEQUENCE,
	YAML_NODE_MAPPING,
};

struct named_ptr {
	char *name;
	void *ptr;
	size_t count;
};

struct name_table {
	struct named_ptr *items;
	size_t count;
};

static struct name_table mappings_table;
static struct name_table boot_modes_table;
static struct name_table boot_configs_table;
static struct name_table power_groups_table;
static struct name_table links_table;
static struct name_table gpio_on_exit_table;
static struct name_table eeprom_user_areas_table;

static char *xstrdup(const char *s)
{
	size_t length = strlen(s) + 1;
	char *copy = malloc(length);
	if (copy != NULL)
		memcpy(copy, s, length);
	return copy;
}

static void yaml_node_free(struct yaml_node *node)
{
	if (node == NULL)
		return;
	if (node->type == YAML_NODE_SCALAR) {
		free(node->scalar);
	} else {
		for (size_t i = 0; i < node->count; i++) {
			if (node->type == YAML_NODE_MAPPING)
				free(node->keys[i]);
			yaml_node_free(node->values[i]);
		}
		free(node->keys);
		free(node->values);
	}
	free(node);
}

static char *dup_scalar(const unsigned char *value, size_t length)
{
	char *copy = malloc(length + 1);
	if (copy == NULL)
		return NULL;
	memcpy(copy, value, length);
	copy[length] = '\0';
	return copy;
}

static struct yaml_node *parse_yaml_node(yaml_parser_t *parser,
					 yaml_event_t *event)
{
	struct yaml_node *node;

	if (event->type == YAML_SCALAR_EVENT) {
		node = calloc(1, sizeof(*node));
		if (node == NULL) {
			yaml_event_delete(event);
			return NULL;
		}
		node->type = YAML_NODE_SCALAR;
		node->scalar = dup_scalar(event->data.scalar.value,
					  event->data.scalar.length);
		yaml_event_delete(event);
		if (node->scalar == NULL) {
			free(node);
			return NULL;
		}
		return node;
	}

	if (event->type == YAML_SEQUENCE_START_EVENT) {
		node = calloc(1, sizeof(*node));
		if (node == NULL) {
			yaml_event_delete(event);
			return NULL;
		}
		node->type = YAML_NODE_SEQUENCE;
		yaml_event_delete(event);
		for (;;) {
			if (!yaml_parser_parse(parser, event)) {
				yaml_node_free(node);
				return NULL;
			}
			if (event->type == YAML_SEQUENCE_END_EVENT) {
				yaml_event_delete(event);
				break;
			}
			struct yaml_node *child = parse_yaml_node(parser, event);
			if (child == NULL) {
				yaml_node_free(node);
				return NULL;
			}
			struct yaml_node **values = realloc(
				node->values,
				(node->count + 1) * sizeof(*node->values));
			if (values == NULL) {
				yaml_node_free(child);
				yaml_node_free(node);
				return NULL;
			}
			node->values = values;
			node->values[node->count++] = child;
		}
		return node;
	}

	if (event->type == YAML_MAPPING_START_EVENT) {
		node = calloc(1, sizeof(*node));
		if (node == NULL) {
			yaml_event_delete(event);
			return NULL;
		}
		node->type = YAML_NODE_MAPPING;
		yaml_event_delete(event);
		for (;;) {
			yaml_event_t key_event;
			if (!yaml_parser_parse(parser, &key_event)) {
				yaml_node_free(node);
				return NULL;
			}
			if (key_event.type == YAML_MAPPING_END_EVENT) {
				yaml_event_delete(&key_event);
				break;
			}
			if (key_event.type != YAML_SCALAR_EVENT) {
				yaml_event_delete(&key_event);
				yaml_node_free(node);
				return NULL;
			}
			char *key = dup_scalar(key_event.data.scalar.value,
					       key_event.data.scalar.length);
			yaml_event_delete(&key_event);
			if (key == NULL) {
				yaml_node_free(node);
				return NULL;
			}
			yaml_event_t value_event;
			if (!yaml_parser_parse(parser, &value_event)) {
				free(key);
				yaml_node_free(node);
				return NULL;
			}
			struct yaml_node *value = parse_yaml_node(parser,
								  &value_event);
			if (value == NULL) {
				free(key);
				yaml_node_free(node);
				return NULL;
			}
			char **keys = realloc(node->keys,
					      (node->count + 1) * sizeof(*node->keys));
			if (keys == NULL) {
				free(key);
				yaml_node_free(value);
				yaml_node_free(node);
				return NULL;
			}
			node->keys = keys;
			struct yaml_node **values = realloc(
				node->values,
				(node->count + 1) * sizeof(*node->values));
			if (values == NULL) {
				free(key);
				yaml_node_free(value);
				yaml_node_free(node);
				return NULL;
			}
			node->values = values;
			node->keys[node->count] = key;
			node->values[node->count] = value;
			node->count++;
		}
		return node;
	}

	yaml_event_delete(event);
	return NULL;
}

static struct yaml_node *load_yaml_document(void)
{
	size_t total = 0;
	int i;
	size_t length;

	for (i = 0; boards_yaml_chunks[i] != NULL; i++)
		total += strlen(boards_yaml_chunks[i]);

	char *text = malloc(total + 1);
	if (text == NULL)
		return NULL;
	char *cursor = text;
	for (i = 0; boards_yaml_chunks[i] != NULL; i++) {
		length = strlen(boards_yaml_chunks[i]);
		memcpy(cursor, boards_yaml_chunks[i], length);
		cursor += length;
	}
	*cursor = '\0';

	yaml_parser_t parser;
	yaml_event_t event;
	struct yaml_node *root = NULL;

	if (!yaml_parser_initialize(&parser)) {
		free(text);
		return NULL;
	}
	yaml_parser_set_input_string(&parser, (const unsigned char *)text, total);

	if (!yaml_parser_parse(&parser, &event))
		goto out;
	if (event.type != YAML_STREAM_START_EVENT) {
		yaml_event_delete(&event);
		goto out;
	}
	yaml_event_delete(&event);

	if (!yaml_parser_parse(&parser, &event))
		goto out;
	if (event.type != YAML_DOCUMENT_START_EVENT) {
		yaml_event_delete(&event);
		goto out;
	}
	yaml_event_delete(&event);

	if (!yaml_parser_parse(&parser, &event))
		goto out;
	root = parse_yaml_node(&parser, &event);

out:
	yaml_parser_delete(&parser);
	free(text);
	return root;
}

static struct yaml_node *node_child(struct yaml_node *node, const char *key)
{
	if (node == NULL || node->type != YAML_NODE_MAPPING)
		return NULL;
	for (size_t i = 0; i < node->count; i++) {
		if (strcmp(node->keys[i], key) == 0)
			return node->values[i];
	}
	return NULL;
}

static const char *node_scalar(struct yaml_node *node)
{
	if (node == NULL || node->type != YAML_NODE_SCALAR)
		return NULL;
	return node->scalar;
}

static const char *node_reference(struct yaml_node *node, const char *key)
{
	const char *value = node_scalar(node_child(node, key));

	if (value == NULL || strcmp(value, "null") == 0)
		return NULL;
	return value;
}

static int parse_unsigned(const char *text, unsigned long *value)
{
	char *end;
	unsigned long result;

	if (text == NULL)
		return -1;
	result = strtoul(text, &end, 0);
	if (end == text || *end != '\0')
		return -1;
	*value = result;
	return 0;
}

static int parse_signed(const char *text, long *value)
{
	char *end;
	long result;

	if (text == NULL)
		return -1;
	result = strtol(text, &end, 0);
	if (end == text || *end != '\0')
		return -1;
	*value = result;
	return 0;
}

/* Make the zeroed allocation table-owned before its members are populated. */
static void *table_calloc(struct name_table *table, const char *name,
			  size_t count, size_t size)
{
	struct named_ptr *items;
	void *ptr = calloc(count, size);
	char *key;

	if (ptr == NULL)
		return NULL;
	key = xstrdup(name);
	if (key == NULL)
		goto free_ptr;
	items = realloc(table->items, (table->count + 1) * sizeof(*items));
	if (items == NULL)
		goto free_key;
	table->items = items;
	table->items[table->count].name = key;
	table->items[table->count].ptr = ptr;
	table->items[table->count].count = count;
	table->count++;
	return ptr;

free_key:
	free(key);
free_ptr:
	free(ptr);
	return NULL;
}

static void table_clear(struct name_table *table,
			void (*free_members)(void *ptr, size_t count))
{
	for (size_t i = 0; i < table->count; i++) {
		struct named_ptr *item = &table->items[i];

		if (free_members != NULL)
			free_members(item->ptr, item->count);
		free(item->ptr);
		free(item->name);
	}
	free(table->items);
	table->items = NULL;
	table->count = 0;
}

static void free_mapping_members(void *ptr, size_t count)
{
	struct mapping *mappings = ptr;

	for (size_t i = 0; i < count; i++) {
		free(mappings[i].name);
		free(mappings[i].path);
	}
}

static void free_boot_mode_members(void *ptr, size_t count)
{
	struct boot_mode *modes = ptr;

	for (size_t i = 0; i < count; i++)
		free(modes[i].name);
}

static void free_boot_config_members(void *ptr, size_t count)
{
	struct boot_config *configs = ptr;

	for (size_t i = 0; i < count; i++)
		free(configs[i].name);
}

static void free_power_group_members(void *ptr, size_t count)
{
	struct board_power_group *groups = ptr;

	for (size_t i = 0; i < count; i++) {
		free(groups[i].group_name);
		free(groups[i].group_string);
	}
}

static void free_link_members(void *ptr, size_t count)
{
	struct board_links *links = ptr;

	for (size_t i = 0; i < count; i++) {
		free(links[i].flashbin);
		free(links[i].sdcard);
	}
}

static void free_gpio_on_exit_members(void *ptr, size_t count)
{
	struct gpio_state_on_exit *states = ptr;

	for (size_t i = 0; i < count; i++)
		free((char *)states[i].name);
}

static void *table_lookup(struct name_table *table, const char *name)
{
	if (name == NULL)
		return NULL;
	for (size_t i = 0; i < table->count; i++) {
		if (strcmp(table->items[i].name, name) == 0)
			return table->items[i].ptr;
	}
	return NULL;
}

static int parse_mapping_type(const char *type)
{
	if (type == NULL)
		return -1;
	if (strcmp(type, "power") == 0)
		return power;
	if (strcmp(type, "gpio") == 0)
		return gpio;
	if (strcmp(type, "bcu_eeprom") == 0)
		return bcu_eeprom;
	if (strcmp(type, "ftdi_eeprom") == 0)
		return ftdi_eeprom;
	if (strcmp(type, "temperature") == 0)
		return temperature;
	if (strcmp(type, "ptc") == 0)
		return ptc;
	if (strcmp(type, "boot_eeprom") == 0)
		return boot_eeprom;
	return -1;
}

static int build_mappings(struct yaml_node *root)
{
	struct yaml_node *collection = node_child(root, "mappings");
	if (collection == NULL || collection->type != YAML_NODE_MAPPING)
		return -1;

	for (size_t i = 0; i < collection->count; i++) {
		struct yaml_node *sequence = collection->values[i];
		if (sequence == NULL || sequence->type != YAML_NODE_SEQUENCE)
			return -1;
		struct mapping *mappings = table_calloc(&mappings_table,
							collection->keys[i],
							sequence->count + 1,
							sizeof(*mappings));
		if (mappings == NULL)
			return -1;
		for (size_t j = 0; j < sequence->count; j++) {
			struct yaml_node *item = sequence->values[j];
			const char *name = node_scalar(node_child(item, "name"));
			const char *path = node_scalar(node_child(item, "path"));
			const char *type = node_scalar(node_child(item, "type"));
			const char *initinfo = node_scalar(node_child(item, "initinfo"));
			unsigned long value;
			int mapping_type = parse_mapping_type(type);

			if (name == NULL || path == NULL || mapping_type < 0 ||
			    parse_unsigned(initinfo, &value) < 0 || value > 0xff)
				return -1;
			mappings[j].name = xstrdup(name);
			mappings[j].path = xstrdup(path);
			mappings[j].type = mapping_type;
			mappings[j].initinfo = (unsigned char)value;
			if (mappings[j].name == NULL || mappings[j].path == NULL)
				return -1;
		}
	}
	return 0;
}

static int build_boot_modes(struct yaml_node *root)
{
	struct yaml_node *collection = node_child(root, "boot_modes");
	if (collection == NULL || collection->type != YAML_NODE_MAPPING)
		return -1;

	for (size_t i = 0; i < collection->count; i++) {
		struct yaml_node *sequence = collection->values[i];
		if (sequence == NULL || sequence->type != YAML_NODE_SEQUENCE)
			return -1;
		struct boot_mode *modes = table_calloc(&boot_modes_table,
						       collection->keys[i],
						       sequence->count + 1,
						       sizeof(*modes));
		if (modes == NULL)
			return -1;
		for (size_t j = 0; j < sequence->count; j++) {
			struct yaml_node *item = sequence->values[j];
			const char *name = node_scalar(node_child(item, "name"));
			const char *value_text = node_scalar(node_child(item, "value"));
			unsigned long value;

			if (name == NULL || parse_unsigned(value_text, &value) < 0 ||
			    value > 0xff)
				return -1;
			modes[j].name = xstrdup(name);
			modes[j].boot_mode_hex = (unsigned char)value;
			if (modes[j].name == NULL)
				return -1;
		}
	}
	return 0;
}

static int build_boot_configs(struct yaml_node *root)
{
	struct yaml_node *collection = node_child(root, "boot_configs");
	if (collection == NULL || collection->type != YAML_NODE_MAPPING)
		return -1;

	for (size_t i = 0; i < collection->count; i++) {
		struct yaml_node *sequence = collection->values[i];
		if (sequence == NULL || sequence->type != YAML_NODE_SEQUENCE)
			return -1;
		struct boot_config *configs = table_calloc(&boot_configs_table,
							    collection->keys[i],
							    sequence->count + 1,
							    sizeof(*configs));
		if (configs == NULL)
			return -1;
		for (size_t j = 0; j < sequence->count; j++) {
			struct yaml_node *item = sequence->values[j];
			const char *name = node_scalar(node_child(item, "name"));
			struct yaml_node *bytes = node_child(item, "bytes");
			const char *length_text = node_scalar(
				node_child(item, "actual_length"));
			unsigned long length;

			if (name == NULL || bytes == NULL ||
			    bytes->type != YAML_NODE_SEQUENCE ||
			    bytes->count > MAX_BOOT_CONFIG_BYTE ||
			    parse_unsigned(length_text, &length) < 0 ||
			    length > bytes->count)
				return -1;
			configs[j].name = xstrdup(name);
			if (configs[j].name == NULL)
				return -1;
			for (size_t k = 0; k < bytes->count; k++) {
				const char *byte_text = node_scalar(bytes->values[k]);
				unsigned long byte;
				if (parse_unsigned(byte_text, &byte) < 0 || byte > 0xff)
					return -1;
				configs[j].boot_config_hex[k] = (unsigned char)byte;
			}
			configs[j].actual_length = (unsigned char)length;
		}
	}
	return 0;
}

static int power_group_fits(const char *name, const char *members)
{
	size_t count = 0;

	if (!name || !*name || strlen(name) >= MAX_MAPPING_NAME_LENGTH ||
	    !members || strlen(members) >= MAX_MAPPING_NAME_LENGTH * MAX_NUMBER_OF_POWER)
		return 0;
	while (*members) {
		size_t length = strcspn(members, ",");

		if (length && (length >= MAX_MAPPING_NAME_LENGTH || ++count > MAX_NUMBER_OF_POWER))
			return 0;
		members += length;
		if (*members)
			members++;
	}
	return 1;
}

static int build_power_groups(struct yaml_node *root)
{
	struct yaml_node *collection = node_child(root, "power_groups");
	if (collection == NULL || collection->type != YAML_NODE_MAPPING)
		return -1;

	for (size_t i = 0; i < collection->count; i++) {
		struct yaml_node *sequence = collection->values[i];
		if (sequence == NULL || sequence->type != YAML_NODE_SEQUENCE ||
		    sequence->count > MAX_NUMBER_OF_GROUP)
			return -1;
		struct board_power_group *groups = table_calloc(
			&power_groups_table, collection->keys[i],
			sequence->count + 1, sizeof(*groups));
		if (groups == NULL)
			return -1;
		for (size_t j = 0; j < sequence->count; j++) {
			struct yaml_node *item = sequence->values[j];
			const char *name = node_scalar(node_child(item, "group_name"));
			const char *members = node_scalar(
				node_child(item, "group_string"));

			if (!power_group_fits(name, members))
				return -1;
			groups[j].group_name = xstrdup(name);
			groups[j].group_string = xstrdup(members);
			if (groups[j].group_name == NULL ||
			    groups[j].group_string == NULL)
				return -1;
		}
	}
	return 0;
}

static int build_links(struct yaml_node *root)
{
	struct yaml_node *collection = node_child(root, "links");
	if (collection == NULL || collection->type != YAML_NODE_MAPPING)
		return -1;

	for (size_t i = 0; i < collection->count; i++) {
		struct yaml_node *item = collection->values[i];
		const char *flashbin = node_scalar(node_child(item, "flashbin"));
		const char *sdcard = node_scalar(node_child(item, "sdcard"));
		struct board_links *links;

		if (item == NULL || item->type != YAML_NODE_MAPPING ||
		    flashbin == NULL || sdcard == NULL)
			return -1;
		links = table_calloc(&links_table, collection->keys[i], 1,
				     sizeof(*links));
		if (links == NULL)
			return -1;
		links->flashbin = xstrdup(flashbin);
		links->sdcard = xstrdup(sdcard);
		if (links->flashbin == NULL || links->sdcard == NULL)
			return -1;
	}
	return 0;
}

static int build_gpio_on_exit(struct yaml_node *root)
{
	struct yaml_node *collection = node_child(root, "gpio_on_exit");
	if (collection == NULL || collection->type != YAML_NODE_MAPPING)
		return -1;

	for (size_t i = 0; i < collection->count; i++) {
		struct yaml_node *sequence = collection->values[i];
		if (sequence == NULL || sequence->type != YAML_NODE_SEQUENCE)
			return -1;
		struct gpio_state_on_exit *states = table_calloc(
			&gpio_on_exit_table, collection->keys[i],
			sequence->count + 1, sizeof(*states));
		if (states == NULL)
			return -1;
		for (size_t j = 0; j < sequence->count; j++) {
			struct yaml_node *item = sequence->values[j];
			const char *name = node_scalar(node_child(item, "name"));
			const char *value_text = node_scalar(node_child(item, "value"));
			long value;

			if (!name || !*name || strlen(name) >= MAX_MAPPING_NAME_LENGTH ||
			    parse_signed(value_text, &value) < 0)
				return -1;
			states[j].name = xstrdup(name);
			states[j].value = (int)value;
			if (states[j].name == NULL)
				return -1;
		}
	}
	return 0;
}

static int build_eeprom_user_areas(struct yaml_node *root)
{
	struct yaml_node *collection = node_child(root, "eeprom_user_areas");
	if (collection == NULL || collection->type != YAML_NODE_MAPPING)
		return -1;

	for (size_t i = 0; i < collection->count; i++) {
		struct yaml_node *item = collection->values[i];
		struct ftdi_eeprom_user_area *area;
		unsigned long value;

		if (item == NULL || item->type != YAML_NODE_MAPPING)
			return -1;
		area = table_calloc(&eeprom_user_areas_table,
				    collection->keys[i], 1, sizeof(*area));
		if (area == NULL)
			return -1;
		if (parse_unsigned(node_scalar(node_child(item, "config_flag")), &value) < 0)
			return -1;
		area->config_flag = value;
		if (parse_unsigned(node_scalar(node_child(item, "board_id")), &value) < 0)
			return -1;
		area->board_id = value;
		if (parse_unsigned(node_scalar(node_child(item, "board_rev_n")), &value) < 0)
			return -1;
		area->board_rev_n = value;
		if (parse_unsigned(node_scalar(node_child(item, "board_rev_c")), &value) < 0)
			return -1;
		area->board_rev_c = value;
		if (parse_unsigned(node_scalar(node_child(item, "soc_id")), &value) < 0)
			return -1;
		area->soc_id = value;
		if (parse_unsigned(node_scalar(node_child(item, "soc_rev_n")), &value) < 0)
			return -1;
		area->soc_rev_n = value;
		if (parse_unsigned(node_scalar(node_child(item, "soc_rev_c")), &value) < 0)
			return -1;
		area->soc_rev_c = value;
		if (parse_unsigned(node_scalar(node_child(item, "pmic_id")), &value) < 0)
			return -1;
		area->pmic_id = value;
		if (parse_unsigned(node_scalar(node_child(item, "pmic_rev_n")), &value) < 0)
			return -1;
		area->pmic_rev_n = value;
		if (parse_unsigned(node_scalar(node_child(item, "pmic_rev_c")), &value) < 0)
			return -1;
		area->pmic_rev_c = value;
		if (parse_unsigned(node_scalar(node_child(item, "nbr_pwr_rails")), &value) < 0)
			return -1;
		area->nbr_pwr_rails = value;
		if (parse_unsigned(node_scalar(node_child(item, "sn")), &value) < 0)
			return -1;
		area->sn = value;
	}
	return 0;
}

static const char *const field_names[] = {
	"ftdi_eeprom_config_flag",
	"ftdi_eeprom_board_id",
	"ftdi_eeprom_board_rev",
	"ftdi_eeprom_soc_id",
	"ftdi_eeprom_soc_rev",
	"ftdi_eeprom_pmic_id",
	"ftdi_eeprom_pmic_rev",
	"ftdi_eeprom_nbr_pwr_rails",
	"ftdi_eeprom_sn",
	"ftdi_eeprom_ftdi_sn",
};

static void free_eeprom_fields(struct ftdi_eeprom_field_code_tb *fields)
{
	if (fields == NULL)
		return;
	for (size_t i = 0; fields[i].definition != NULL; i++)
		free(fields[i].definition);
	free(fields);
}

static struct ftdi_eeprom_field_code_tb *build_eeprom_fields(struct yaml_node *root)
{
	struct yaml_node *sequence = node_child(root, "eeprom_fields");
	struct ftdi_eeprom_field_code_tb *fields;
	if (sequence == NULL || sequence->type != YAML_NODE_SEQUENCE)
		return NULL;
	fields = calloc(sequence->count + 1, sizeof(*fields));
	if (fields == NULL)
		return NULL;
	for (size_t i = 0; i < sequence->count; i++) {
		struct yaml_node *item = sequence->values[i];
		const char *field_text = node_scalar(node_child(item, "field"));
		const char *code_text = node_scalar(node_child(item, "code"));
		const char *definition = node_scalar(node_child(item, "definition"));
		unsigned long code;
		int field = -1;

		if (field_text == NULL || definition == NULL ||
		    parse_unsigned(code_text, &code) < 0)
			goto fail;
		for (size_t j = 0; j < sizeof(field_names) / sizeof(field_names[0]); j++) {
			if (strcmp(field_text, field_names[j]) == 0) {
				field = (int)j;
				break;
			}
		}
		if (field < 0)
			goto fail;
		fields[i].field = field;
		fields[i].code = (unsigned int)code;
		fields[i].definition = xstrdup(definition);
		if (fields[i].definition == NULL)
			goto fail;
	}
	return fields;

fail:
	free_eeprom_fields(fields);
	return NULL;
}

static int gpio_boot_tables_match(const struct board_info *board)
{
	const struct boot_mode *mode = board->boot_modes;
	const struct boot_config *config = board->boot_configs;

	if (!config)
		return 0;
	while (mode->name && config->name) {
		if (strcmp(mode->name, config->name))
			return 0;
		mode++;
		config++;
	}
	return !mode->name && !config->name;
}

static int build_boards(struct yaml_node *root)
{
	struct yaml_node *sequence = node_child(root, "boards");
	struct board_info *boards;

	if (sequence == NULL || sequence->type != YAML_NODE_SEQUENCE)
		return -1;
	boards = calloc(sequence->count, sizeof(*boards));
	if (boards == NULL)
		return -1;
	for (size_t i = 0; i < sequence->count; i++) {
		struct yaml_node *item = sequence->values[i];
		const char *name = node_scalar(node_child(item, "name"));
		const char *mappings = node_reference(item, "mappings");
		const char *boot_modes = node_reference(item, "boot_modes");
		const char *boot_configs = node_reference(item, "boot_configs");
		const char *power_groups = node_reference(item, "power_groups");
		const char *links = node_reference(item, "links");
		const char *eeprom_data = node_reference(item, "eeprom_data");
		const char *gpio_on_exit = node_reference(item, "gpio_on_exit");
		unsigned long boot_cfg_byte_num, reset_time_ms;

		if (item == NULL || item->type != YAML_NODE_MAPPING ||
		    name == NULL ||
		    parse_unsigned(node_scalar(node_child(item, "boot_cfg_byte_num")),
				   &boot_cfg_byte_num) < 0 ||
		    boot_cfg_byte_num > MAX_BOOT_CONFIG_BYTE ||
		    parse_unsigned(node_scalar(node_child(item, "reset_time_ms")),
				   &reset_time_ms) < 0)
			goto fail;
		boards[i].name = xstrdup(name);
		if (boards[i].name == NULL)
			goto fail;
		boards[i].mappings = table_lookup(&mappings_table, mappings);
		boards[i].boot_modes = table_lookup(&boot_modes_table, boot_modes);
		boards[i].boot_cfg_byte_num = (unsigned int)boot_cfg_byte_num;
		boards[i].boot_configs = table_lookup(&boot_configs_table, boot_configs);
		boards[i].power_groups = table_lookup(&power_groups_table, power_groups);
		boards[i].links = table_lookup(&links_table, links);
		boards[i].eeprom_data = table_lookup(&eeprom_user_areas_table,
						     eeprom_data);
		boards[i].reset_time_ms = (unsigned int)reset_time_ms;
		boards[i].gpio_on_exit = table_lookup(&gpio_on_exit_table,
						      gpio_on_exit);
		if (boards[i].mappings == NULL || boards[i].boot_modes == NULL)
			goto fail;
		if (boot_cfg_byte_num && !gpio_boot_tables_match(&boards[i]))
			goto fail;
	}
	board_list = boards;
	num_of_boards = (int)sequence->count;
	return 0;

fail:
	/* References other than name are borrowed from the shared tables. */
	for (size_t i = 0; i < sequence->count; i++)
		free(boards[i].name);
	free(boards);
	return -1;
}

int load_board_data(void)
{
	static int loaded;
	struct ftdi_eeprom_field_code_tb *fields = NULL;
	struct yaml_node *root;

	if (loaded)
		return 0;
	root = load_yaml_document();
	if (root == NULL) {
		fprintf(stderr, "Failed to parse board data\n");
		return -1;
	}
	if (build_mappings(root) != 0 ||
	    build_boot_modes(root) != 0 ||
	    build_boot_configs(root) != 0 ||
	    build_power_groups(root) != 0 ||
	    build_links(root) != 0 ||
	    build_gpio_on_exit(root) != 0 ||
	    build_eeprom_user_areas(root) != 0)
		goto fail;
	fields = build_eeprom_fields(root);
	if (fields == NULL || build_boards(root) != 0)
		goto fail;
	ftdi_eeprom_field = fields;
	yaml_node_free(root);
	loaded = 1;
	return 0;

fail:
	fprintf(stderr, "Failed to load board data\n");
	yaml_node_free(root);
	free_eeprom_fields(fields);
	table_clear(&eeprom_user_areas_table, NULL);
	table_clear(&gpio_on_exit_table, free_gpio_on_exit_members);
	table_clear(&links_table, free_link_members);
	table_clear(&power_groups_table, free_power_group_members);
	table_clear(&boot_configs_table, free_boot_config_members);
	table_clear(&boot_modes_table, free_boot_mode_members);
	table_clear(&mappings_table, free_mapping_members);
	return -1;
}
