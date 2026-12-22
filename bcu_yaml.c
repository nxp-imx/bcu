/*
* Copyright 2020-2021 NXP.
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
#define _CRT_SECURE_NO_WARNINGS
#endif

#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bcu_yaml.h"

int get_yaml_file_path(char *path, size_t size)
{
#ifdef _WIN32
	const char *home_var = "USERPROFILE";
	const char *suffix = "\\bcu_config.yaml";
#else
	const char *home_var = "HOME";
	const char *suffix = "/bcu_config.yaml";
#endif
	const char *home = getenv(home_var);
	int length;

	if (!home || !home[0]) {
		fprintf(stderr, "%s is not set; cannot find bcu_config.yaml\n", home_var);
		return -1;
	}
	length = snprintf(path, size, "%s%s", home, suffix);
	if (length < 0 || (size_t)length >= size) {
		fprintf(stderr, "BCU configuration file path is too long\n");
		return -1;
	}
	return 0;
}

static int has_sense_range(const struct board_info *board, const char *name)
{
	static const char prefix[] = "SR_";
	size_t prefix_len = sizeof(prefix) - 1;

	for (const struct mapping *mapping = board->mappings; mapping->name; mapping++) {
		if (strncmp(mapping->name, prefix, prefix_len) == 0 &&
		    strcmp(mapping->name + prefix_len, name) == 0)
			return 1;
	}
	return 0;
}

void writeConf(void)
{
	char yamfile[MAX_PATH_LENGTH];
	char chip_specification[MAX_PATH_LENGTH];

	if (get_yaml_file_path(yamfile, sizeof(yamfile)))
		return;

	/* Another process may have created the file after our attempted read. */
	FILE *fp = fopen(yamfile, "wx");
	if (fp == NULL) {
		if (errno != EEXIST)
			fprintf(stderr, "%s: %s\n", yamfile, strerror(errno));
		return;
	}

	fprintf(fp, "config_version: %s                              \n", GIT_VERSION);
	fputs("# show_id sets the display order. Nonzero IDs (1-255) must be unique; gaps are allowed.\n"
	      "# If show_id: 0, this rail will not be displayed or dumped.\n", fp);
	fputs("#\n# Please DO NOT delete any line of a power rail!\n# If you don't want to show it, please just set its \"show_id\" as 0.\n", fp);
	fputs("#\n# Unit of rsense1 and rsense2 is Milliohm.\n", fp);
	fprintf(fp, "#\n# Can add, modify or delete groups for each platform with power measurement.\n"
		"# Up to %d groups can be added to each platform.\n", MAX_NUMBER_OF_GROUP);
	fputs("# Please follow the existing examples to add groups.\n", fp);

	for (int j = 0; j < get_board_numer(); j++) {
		const struct board_info *board = get_board_by_id(j);

		fprintf(fp, "\n\nboardname: %s\nmappings:\n", board->name);
		for (int i = 0; board->mappings[i].name; i++) {
			const struct mapping *mapping = &board->mappings[i];
			int rs1, rs2;

			if (mapping->type != power)
				continue;

			get_chip_specification_by_chipname(mapping->path, chip_specification,
							   sizeof(chip_specification), "pac1934");
			rs1 = extract_parameter_value(chip_specification, "rsense1");
			rs2 = extract_parameter_value(chip_specification, "rsense2");

			fprintf(fp, "    - %-20s: { rsense1: %-8d, rsense2: %-8d, show_id: %-3d ",
				mapping->name, rs1, rs2, i + 1);
			if (has_sense_range(board, mapping->name))
				fprintf(fp, "} #Range: rsense1=>%.1fmA, rsense2=>%.1fmA\n",
					100000.0 / rs1, 100000.0 / rs2);
			else
				fputs("}\n", fp);
		}

		fputs("groups: #Please do NOT delete this line.\n", fp);
		for (const struct board_power_group *group = board->power_groups;
		     group && group->group_name; group++)
			fprintf(fp, "    - %-20s: \"%s\"\n", group->group_name, group->group_string);
	}

	fclose(fp);
}

struct rail_config {
	const yaml_node_t *key;
	const yaml_node_t *show_id_node;
	char *path;
	int show_id;
};

struct board_config {
	const char *file;
	struct board_info *board;
	struct rail_config rails[MAX_NUMBER_OF_MAPPING];
	int num_mappings;
	struct board_power_group *groups;
	int num_groups;
	int groups_seen;
	int mappings_seen;
	int reset_range;
	unsigned int legacy_occurrences[4];
};

static int config_error(const struct board_config *config, const yaml_node_t *node,
			const char *format, ...)
{
	va_list args;

	fprintf(stderr, "%s:%zu: ", config->file, node ? node->start_mark.line + 1 : 1);
	va_start(args, format);
	vfprintf(stderr, format, args);
	va_end(args);
	fputc('\n', stderr);
	return -2;
}

static const char *scalar(const yaml_node_t *node)
{
	if (!node || node->type != YAML_SCALAR_NODE ||
	    memchr(node->data.scalar.value, '\0', node->data.scalar.length))
		return NULL;
	return (const char *)node->data.scalar.value;
}

/* The writer leaves mappings and groups empty when the board has none. */
static int config_null(const yaml_node_t *node)
{
	const char *value = scalar(node);

	return value && node->data.scalar.style == YAML_PLAIN_SCALAR_STYLE &&
	       (!value[0] || !strcmp(value, "~") || !strcmp(value, "null") ||
		!strcmp(value, "Null") || !strcmp(value, "NULL"));
}

static char *config_strdup(const char *text)
{
	size_t length = strlen(text) + 1;
	char *copy = malloc(length);

	if (copy)
		memcpy(copy, text, length);
	return copy;
}

static int parse_config_int(const yaml_node_t *node, int min, int max, int allow_hex,
			    int *result)
{
	const char *text = scalar(node);
	char *end;
	long value;
	int base = 10;

	if (text && *text == '+')
		text++;
	if (!text || !isdigit((unsigned char)text[0]))
		return -1;
	if (allow_hex && text[0] == '0' && (text[1] == 'x' || text[1] == 'X'))
		base = 16;
	errno = 0;
	value = strtol(text, &end, base);
	if (errno == ERANGE || *end || value < min || value > max)
		return -1;
	*result = (int)value;
	return 0;
}

static const char *version_number(const char *version)
{
	const char *end;

	if (!version || strncmp(version, "bcu_", 4) != 0)
		return NULL;
	version += 4;
	end = version;
	for (;;) {
		if (!isdigit((unsigned char)*end))
			return NULL;
		while (isdigit((unsigned char)*end))
			end++;
		if (*end != '.')
			break;
		end++;
	}
	return !*end || *end == '-' || *end == '+' ? version : NULL;
}

static int check_config_version(const struct board_config *config, const yaml_node_t *node)
{
	const char *file_version = version_number(scalar(node));
	const char *current = version_number(GIT_VERSION);

	if (!file_version || !current || node->data.scalar.length >= 128)
		return config_error(config, node, "invalid config_version (expected bcu_<version>)");

	/* Keep the former compatibility cutoff without rewriting the user's file. */
	if (compare_version(file_version, current) != 0 &&
	    (compare_version(file_version, "1.1.125") <= 0 ||
	     compare_version(current, "1.1.125") <= 0)) {
		config_error(config, node, "incompatible config version bcu_%s for %s",
			     file_version, GIT_VERSION);
		return -3;
	}
	return 0;
}

static int config_rail_index(struct board_config *config, const char *key)
{
	char canonical[MAX_MAPPING_NAME_LENGTH];

	/* Old val_board_11 files repeated J1_Rail ... J4_Rail in PAC address order. */
	if (strcmp(config->board->name, "val_board_11") == 0 && key[0] == 'J' &&
	    key[1] >= '1' && key[1] <= '4' && !strcmp(key + 2, "_Rail")) {
		unsigned int alias = key[1] - '1';
		unsigned int occurrence = config->legacy_occurrences[alias]++;

		if (occurrence >= 4)
			return -1;
		if (occurrence) {
			snprintf(canonical, sizeof(canonical), "J%u_Rail_%02x", alias + 1,
				 0x10 + alias + 4 * occurrence);
			key = canonical;
		}
	}
	for (int i = 0; i < config->num_mappings; i++) {
		const struct mapping *mapping = &config->board->mappings[i];

		if (mapping->type == power && !strcmp(mapping->name, key))
			return i;
	}
	return -1;
}

static int stage_resistances(struct board_config *config, int index, const int rsense[2])
{
	static const char *const fields[] = { "rsense1", "rsense2" };
	const char *original = config->board->mappings[index].path;
	struct rail_config *rail = &config->rails[index];
	char path[MAX_PATH_LENGTH], text[32];
	char *chip;

	if (rsense[0] < 0 && rsense[1] < 0)
		return 0;
	if (strlen(original) >= sizeof(path))
		return config_error(config, rail->key, "power rail path is too long");
	strcpy(path, original);
	chip = strrchr(path, '/');
	chip = chip ? chip + 1 : path;
	for (int i = 0; i < 2; i++) {
		if (rsense[i] < 0)
			continue;
		snprintf(text, sizeof(text), "%d", rsense[i]);
		if (update_parameter_string(chip, sizeof(path) - (chip - path), fields[i], text))
			return config_error(config, rail->key, "cannot set %s on rail %s", fields[i], scalar(rail->key));
	}
	if (strcmp(original, path)) {
		rail->path = config_strdup(path);
		if (!rail->path)
			return config_error(config, rail->key, "out of memory");
	}
	return 0;
}

static int parse_rail_config(struct board_config *config, yaml_document_t *doc,
			     const yaml_node_t *key, const yaml_node_t *settings)
{
	const char *name = scalar(key);
	struct rail_config *rail;
	int rsense[2] = { -1, -1 };
	int index;

	if (!name || !name[0] || key->data.scalar.length >= MAX_MAPPING_NAME_LENGTH)
		return config_error(config, key, "invalid power rail name");
	index = config_rail_index(config, name);
	if (index < 0 || config->rails[index].key)
		return config_error(config, key, "unknown or duplicate power rail %s", name);
	rail = &config->rails[index];
	rail->key = key;
	if (config_null(settings))
		return 0;
	if (!settings || settings->type != YAML_MAPPING_NODE)
		return config_error(config, settings, "expected settings mapping for rail %s", name);

	for (yaml_node_pair_t *p = settings->data.mapping.pairs.start;
	     p != settings->data.mapping.pairs.top; p++) {
		yaml_node_t *field = yaml_document_get_node(doc, p->key);
		yaml_node_t *value = yaml_document_get_node(doc, p->value);
		const char *field_name = scalar(field);
		int resistor;

		if (!field_name)
			return config_error(config, field, "invalid field name for rail %s", name);
		if (!strcmp(field_name, "rsense1") || !strcmp(field_name, "rsense2")) {
			resistor = field_name[6] - '1';
			if (rsense[resistor] >= 0)
				return config_error(config, field, "duplicate %s for rail %s", field_name, name);
			if (parse_config_int(value, resistor ? 0 : 1, INT_MAX, 1, &rsense[resistor]))
				return config_error(config, value, "invalid %s for rail %s", field_name, name);
		} else if (!strcmp(field_name, "show_id")) {
			if (rail->show_id_node)
				return config_error(config, field, "duplicate show_id for rail %s", name);
			if (parse_config_int(value, 0, UCHAR_MAX, 0, &rail->show_id))
				return config_error(config, value, "invalid show_id for rail %s (expected 0..%u)",
						    name, (unsigned int)UCHAR_MAX);
			rail->show_id_node = value;
		} else if (!strcmp(field_name, "israngefixed")) {
			config->reset_range = 1;
		} else if (strcmp(field_name, "show_sel") && strcmp(field_name, "extra_sr")) {
			return config_error(config, field, "unknown field %s for rail %s", field_name, name);
		}
	}
	return stage_resistances(config, index, rsense);
}

static int parse_mappings(struct board_config *config, yaml_document_t *doc,
			  const yaml_node_t *list)
{
	if (config_null(list))
		return 0;
	if (!list || list->type != YAML_SEQUENCE_NODE)
		return config_error(config, list, "expected mappings sequence");
	for (yaml_node_item_t *item = list->data.sequence.items.start;
	     item != list->data.sequence.items.top; item++) {
		yaml_node_t *entry = yaml_document_get_node(doc, *item);
		yaml_node_pair_t *pair;

		if (!entry || entry->type != YAML_MAPPING_NODE ||
		    entry->data.mapping.pairs.top - entry->data.mapping.pairs.start != 1)
			return config_error(config, entry, "expected one power rail per mappings entry");
		pair = entry->data.mapping.pairs.start;
		if (parse_rail_config(config, doc, yaml_document_get_node(doc, pair->key),
				      yaml_document_get_node(doc, pair->value)))
			return -2;
	}
	return 0;
}

static int valid_group_members(const struct board_config *config, const char *members)
{
	int count = 0;

	while (*members) {
		size_t length = strcspn(members, ",");

		if (length) {
			int found = 0;

			if (length >= MAX_MAPPING_NAME_LENGTH || ++count > MAX_NUMBER_OF_POWER)
				return 0;
			for (int i = 0; i < config->num_mappings; i++) {
				const struct mapping *mapping = &config->board->mappings[i];

				if (mapping->type == power && strlen(mapping->name) == length &&
				    !memcmp(mapping->name, members, length)) {
					found = 1;
					break;
				}
			}
			if (!found)
				return 0;
		}
		members += length;
		if (*members)
			members++;
	}
	return 1;
}

static int parse_config_groups(struct board_config *config, yaml_document_t *doc,
			       const yaml_node_t *list)
{
	int entries;

	if (config_null(list))
		return 0;
	if (!list || list->type != YAML_SEQUENCE_NODE)
		return config_error(config, list, "expected groups sequence");
	if (list->data.sequence.items.top - list->data.sequence.items.start > MAX_NUMBER_OF_GROUP)
		return config_error(config, list, "too many groups (maximum %d)", MAX_NUMBER_OF_GROUP);
	entries = (int)(list->data.sequence.items.top - list->data.sequence.items.start);
	if (!entries)
		return 0;
	config->groups = calloc(entries + 1, sizeof(*config->groups));
	if (!config->groups)
		return config_error(config, list, "out of memory");

	for (int i = 0; i < entries; i++) {
		yaml_node_t *entry = yaml_document_get_node(doc, list->data.sequence.items.start[i]);
		const yaml_node_t *key, *value;
		const char *name, *members;
		yaml_node_pair_t *pair;
		struct board_power_group *group;

		if (!entry || entry->type != YAML_MAPPING_NODE ||
		    entry->data.mapping.pairs.top - entry->data.mapping.pairs.start != 1)
			return config_error(config, entry, "expected one group per groups entry");
		pair = entry->data.mapping.pairs.start;
		key = yaml_document_get_node(doc, pair->key);
		value = yaml_document_get_node(doc, pair->value);
		name = scalar(key);
		members = scalar(value);
		if (!name || !name[0] || key->data.scalar.length >= MAX_MAPPING_NAME_LENGTH)
			return config_error(config, key, "invalid group name");
		for (int j = 0; j < config->num_groups; j++) {
			if (!strcmp(name, config->groups[j].group_name))
				return config_error(config, key, "duplicate group %s", name);
		}
		if (!members || value->data.scalar.length >= MAX_MAPPING_NAME_LENGTH * MAX_NUMBER_OF_POWER ||
		    !valid_group_members(config, members))
			return config_error(config, value, "invalid member list for group %s", name);
		group = &config->groups[config->num_groups++];
		group->group_name = config_strdup(name);
		group->group_string = config_strdup(members);
		if (!group->group_name || !group->group_string)
			return config_error(config, entry, "out of memory");
	}
	return 0;
}

static int parse_config(struct board_config *config, yaml_document_t *doc, char *boardname)
{
	yaml_node_t *root = yaml_document_get_root_node(doc);
	const yaml_node_t *version = NULL;
	int selected = 0, status;
	unsigned char used_ids[UCHAR_MAX + 1] = {0};

	if (!root || root->type != YAML_MAPPING_NODE)
		return config_error(config, root, "expected top-level mapping");

	/* The legacy writer repeats boardname/mappings/groups in this one mapping.
	 * Iterate the pairs in source order; a lookup by key would discard sections.
	 */
	for (yaml_node_pair_t *p = root->data.mapping.pairs.start;
	     p != root->data.mapping.pairs.top; p++) {
		yaml_node_t *key = yaml_document_get_node(doc, p->key);
		yaml_node_t *value = yaml_document_get_node(doc, p->value);
		const char *name = scalar(key);

		if (!name)
			return config_error(config, key, "invalid top-level key");
		if (!strcmp(name, "config_version")) {
			if (version)
				return config_error(config, key, "duplicate config_version");
			version = value;
		} else if (!strcmp(name, "boardname")) {
			const char *board = scalar(value);

			if (!board || !board[0])
				return config_error(config, value, "expected a board name");
			selected = !strcmp(board, boardname);
			if (!selected)
				continue;
			if (config->board)
				return config_error(config, value, "duplicate section for board %s", board);
			config->board = get_board(boardname);
			if (!config->board)
				return config_error(config, value, "unknown board %s", board);
			while (config->board->mappings[config->num_mappings].name) {
				if (config->num_mappings == MAX_NUMBER_OF_MAPPING)
					return config_error(config, value, "too many board mappings");
				config->num_mappings++;
			}
		} else if (selected && !strcmp(name, "mappings")) {
			if (config->mappings_seen)
				return config_error(config, key, "duplicate mappings for board %s", boardname);
			config->mappings_seen = 1;
			if (parse_mappings(config, doc, value))
				return -2;
		} else if (selected && !strcmp(name, "groups")) {
			if (config->groups_seen)
				return config_error(config, key, "duplicate groups for board %s", boardname);
			config->groups_seen = 1;
			if (parse_config_groups(config, doc, value))
				return -2;
		} else if (selected && !strcmp(name, "israngefixed")) {
			config->reset_range = 1;
		}
	}

	if (!version)
		return config_error(config, root, "missing config_version");
	status = check_config_version(config, version);
	if (status)
		return status;

	for (int i = 0; i < config->num_mappings; i++) {
		const struct mapping *mapping = &config->board->mappings[i];
		const struct rail_config *rail = &config->rails[i];
		int id = rail->show_id_node ? rail->show_id : mapping->initinfo;

		if (mapping->type == power && id && used_ids[id]++)
			return config_error(config, rail->show_id_node ? rail->show_id_node : root,
					    "duplicate show_id %d for rail %s", id, mapping->name);
	}
	return 0;
}

static void free_config_groups(struct board_power_group *groups)
{
	for (struct board_power_group *group = groups;
	     group && (group->group_name || group->group_string); group++) {
		free(group->group_name);
		free(group->group_string);
	}
	free(groups);
}

static void apply_config(struct board_config *config, struct options_setting *setting)
{
	if (!config->board)
		return;
	for (int i = 0; i < config->num_mappings; i++) {
		struct mapping *mapping = &config->board->mappings[i];
		struct rail_config *rail = &config->rails[i];

		if (rail->path) {
			free(mapping->path);
			mapping->path = rail->path;
			rail->path = NULL;
		}
		if (rail->show_id_node)
			mapping->initinfo = rail->show_id;
	}
	if (config->groups_seen) {
		/* Built-in power group arrays may be shared across boards. */
		free_config_groups(config->board->config_power_groups);
		config->board->power_groups = config->groups;
		config->board->config_power_groups = config->groups;
		config->groups = NULL;
	}
	if (config->reset_range)
		setting->rangefixed = 0;
}

static void free_config(struct board_config *config)
{
	for (int i = 0; i < config->num_mappings; i++)
		free(config->rails[i].path);
	free_config_groups(config->groups);
}

static void config_yaml_error(const char *file, const yaml_parser_t *parser)
{
	fprintf(stderr, "%s:%zu:%zu: %s\n", file,
		parser->problem_mark.line + 1, parser->problem_mark.column + 1,
		parser->problem ? parser->problem : "cannot parse YAML");
}

int readConf(char *boardname, struct options_setting *setting)
{
	char yamfile[MAX_PATH_LENGTH];
	struct board_config config = { .file = yamfile };
	yaml_document_t doc, trailing;
	yaml_parser_t parser;
	yaml_node_t *extra;
	int status = -2;
	FILE *fh;

	if (get_yaml_file_path(yamfile, sizeof(yamfile)))
		return -2;
	fh = fopen(yamfile, "r");
	if (!fh) {
		if (errno == ENOENT)
			return -1;
		fprintf(stderr, "%s: %s\n", yamfile, strerror(errno));
		return -2;
	}
	if (!yaml_parser_initialize(&parser)) {
		config_error(&config, NULL, "cannot initialize YAML parser");
		goto close;
	}
	yaml_parser_set_input_file(&parser, fh);
	if (!yaml_parser_load(&parser, &doc)) {
		config_yaml_error(yamfile, &parser);
		goto delete_parser;
	}
	if (!yaml_parser_load(&parser, &trailing)) {
		config_yaml_error(yamfile, &parser);
		goto delete_doc;
	}
	extra = yaml_document_get_root_node(&trailing);
	if (extra)
		config_error(&config, extra, "expected a single YAML document");
	else
		status = parse_config(&config, &doc, boardname);
	yaml_document_delete(&trailing);
	if (!status) {
		struct board_info *board = config.board;

		if (!board && boardname[0])
			board = get_board(boardname);
		if (board)
			board->use_default_show_ids = !config.board;
		apply_config(&config, setting);
	}
	free_config(&config);
delete_doc:
	yaml_document_delete(&doc);
delete_parser:
	yaml_parser_delete(&parser);
close:
	fclose(fh);
	return status;
}
