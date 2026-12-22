/*
* Copyright 2020-2021, 2026 NXP.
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

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "bcu_ftdi_eeprom.h"

/* Preserve the current on-device layout without accessing an unaligned byte buffer. */
typedef char bcu_eeprom_user_area_must_be_ten_bytes[
	sizeof(struct ftdi_eeprom_user_area) == BCU_FTDI_EEPROM_USE_LEN ? 1 : -1];

static void data_add_1(struct ftdi_eeprom_user_area* data)
{
	data->board_id += 0x40;
	data->board_rev_c += 1;
	data->board_rev_n += 1;
	data->soc_rev_c += 1;
	data->soc_rev_n += 1;
	if (data->pmic_rev_c != 0xF)
		data->pmic_rev_c += 1;
	if (data->pmic_rev_n != 0xF)
		data->pmic_rev_n += 1;
	data->nbr_pwr_rails += 1;
	data->sn += 0x0101;
}

static void data_minus_1(struct ftdi_eeprom_user_area* data)
{
	data->board_id -= 0x40;
	data->board_rev_c -= 1;
	data->board_rev_n -= 1;
	data->soc_rev_c -= 1;
	data->soc_rev_n -= 1;
	if (data->pmic_rev_c != 0xF)
		data->pmic_rev_c -= 1;
	if (data->pmic_rev_n != 0xF)
		data->pmic_rev_n -= 1;
	data->nbr_pwr_rails -= 1;
	data->sn -= 0x0101;
}

static const char *get_code_definition(int field, unsigned int code_idx)
{
	int i = 0;
	while (ftdi_eeprom_field && ftdi_eeprom_field[i].definition != NULL)
	{
		if (ftdi_eeprom_field[i].field == field &&
			ftdi_eeprom_field[i].code == code_idx)
		{
			return ftdi_eeprom_field[i].definition;
		}
		i++;
	}

	return "Unknown";
}

static void bcu_random_sn(unsigned char *sn, size_t size)
{
	static const char digits[] = "0123456789ABCDEF";

	if (!size)
		return;

#ifdef _WIN32
	srand(GetTickCount64());
#else
	srand((unsigned)(clock()));
#endif
	for (size_t i = 0; i < size - 1; i++)
		sn[i] = digits[rand() % 16];
	sn[size - 1] = '\0';
}

int bcu_ftdi_eeprom_erase(struct eeprom_device* eeprom)
{
	return eeprom->eeprom_erase(eeprom);
}

static int read_user_area(struct eeprom_device *eeprom, struct ftdi_eeprom_user_area *data,
			  unsigned char *ftdi_sn)
{
	int status;

	/* AT24-backed boards do not supply a USB serial number. */
	memset(ftdi_sn, 0, BCU_FTDI_EEPROM_SN_LEN);
	status = eeprom->eeprom_read(eeprom, (unsigned char *)data, BCU_FTDI_EEPROM_UAREA_SADDR,
				     BCU_FTDI_EEPROM_USE_LEN, ftdi_sn);
	if (status)
		return status;
	if (data->config_flag == 0x0 || data->config_flag == 0x3)
		return BCU_EEPROM_INVALID;
	data_minus_1(data);
	return 0;
}

static int copy_eeprom_field(void *dest, size_t size, const void *value, size_t length)
{
	if (size < length)
		return -1;
	memcpy(dest, value, length);
	return 0;
}

static int copy_eeprom_revision(void *dest, size_t size, unsigned char letter,
				unsigned char number)
{
	char revision[] = {'A' + letter, '0' + number, '\0'};

	return copy_eeprom_field(dest, size, revision, sizeof(revision));
}

int bcu_ftdi_eeprom_read(struct eeprom_device *eeprom, unsigned int read_idx,
			void *read_buf, size_t size)
{
	struct ftdi_eeprom_user_area data;
	unsigned char serial[BCU_FTDI_EEPROM_SN_LEN];
	const char *definition;
	unsigned char byte;
	unsigned short sn;
	int ret;

	if (!read_buf || !size)
		return -1;
	ret = read_user_area(eeprom, &data, serial);
	if (ret)
		return ret;

	switch (read_idx) {
	case ftdi_eeprom_config_flag:
		byte = data.config_flag;
		return copy_eeprom_field(read_buf, size, &byte, sizeof(byte));
	case ftdi_eeprom_board_id:
		definition = get_code_definition(read_idx, data.board_id);
		break;
	case ftdi_eeprom_board_rev:
		return copy_eeprom_revision(read_buf, size, data.board_rev_c, data.board_rev_n);
	case ftdi_eeprom_soc_id:
		definition = get_code_definition(read_idx, data.soc_id);
		break;
	case ftdi_eeprom_soc_rev:
		return copy_eeprom_revision(read_buf, size, data.soc_rev_c, data.soc_rev_n);
	case ftdi_eeprom_pmic_id:
		definition = get_code_definition(read_idx, data.pmic_id);
		break;
	case ftdi_eeprom_pmic_rev:
		return copy_eeprom_revision(read_buf, size, data.pmic_rev_c, data.pmic_rev_n);
	case ftdi_eeprom_nbr_pwr_rails:
		byte = data.nbr_pwr_rails;
		return copy_eeprom_field(read_buf, size, &byte, sizeof(byte));
	case ftdi_eeprom_sn:
		sn = data.sn;
		return copy_eeprom_field(read_buf, size, &sn, sizeof(sn));
	default:
		return -1;
	}

	return copy_eeprom_field(read_buf, size, definition, strlen(definition) + 1);
}

int bcu_ftdi_eeprom_read_code(struct eeprom_device* eeprom, unsigned int read_idx, void* read_buf)
{
	struct ftdi_eeprom_user_area data, *eeprom_ua_data = &data;
	unsigned char serial[BCU_FTDI_EEPROM_SN_LEN];
	int ret = read_user_area(eeprom, &data, serial), temp = 0;

	if (ret)
		return ret;

	switch (read_idx)
	{
	case ftdi_eeprom_config_flag:
		temp = eeprom_ua_data->config_flag;
		memcpy(read_buf, &temp, sizeof(char));
		break;
	case ftdi_eeprom_board_id:
		temp = eeprom_ua_data->board_id;
		memcpy(read_buf, &temp, sizeof(short));
		break;
	case ftdi_eeprom_board_rev:
		((char *)read_buf)[0] = eeprom_ua_data->board_rev_c;
		((char *)read_buf)[1] = eeprom_ua_data->board_rev_n;
		break;
	case ftdi_eeprom_soc_id:
		temp = eeprom_ua_data->soc_id;
		memcpy(read_buf, &temp, sizeof(char));
		break;
	case ftdi_eeprom_soc_rev:
		((char *)read_buf)[0] = eeprom_ua_data->soc_rev_c;
		((char *)read_buf)[1] = eeprom_ua_data->soc_rev_n;
		break;
	case ftdi_eeprom_pmic_id:
		temp = eeprom_ua_data->pmic_id;
		memcpy(read_buf, &temp, sizeof(char));
		break;
	case ftdi_eeprom_pmic_rev:
		((char *)read_buf)[0] = eeprom_ua_data->pmic_rev_c;
		((char *)read_buf)[1] = eeprom_ua_data->pmic_rev_n;
		break;
	case ftdi_eeprom_nbr_pwr_rails:
		temp = eeprom_ua_data->nbr_pwr_rails;
		memcpy(read_buf, &temp, sizeof(char));
		break;
	case ftdi_eeprom_sn:
		temp = eeprom_ua_data->sn;
		memcpy(read_buf, &temp, sizeof(short));
		break;
	default:
		break;
	}

	return ret;
}

int bcu_ftdi_eeprom_print(struct eeprom_device* eeprom)
{
	struct ftdi_eeprom_user_area data, *eeprom_ua_data = &data;
	unsigned char serial[BCU_FTDI_EEPROM_SN_LEN];
	int ret = read_user_area(eeprom, &data, serial);
	char rev[3] = {0};

	if (ret)
		return ret;

	if (eeprom->device.parent == NULL)
		printf("\nFTDI EEPROM SN: %s\n", serial);
	else
		printf("\n");

	rev[0] = 'A' + eeprom_ua_data->board_rev_c;
	rev[1] = '0' + eeprom_ua_data->board_rev_n;
	printf("Board Info: %s Rev %s\n", get_code_definition(ftdi_eeprom_board_id, eeprom_ua_data->board_id), rev);

	rev[0] = 'A' + eeprom_ua_data->soc_rev_c;
	rev[1] = '0' + eeprom_ua_data->soc_rev_n;
	printf("  SoC Info: %s Rev %s\n", get_code_definition(ftdi_eeprom_soc_id, eeprom_ua_data->soc_id), rev);

	printf(" PMIC Info: %s", get_code_definition(ftdi_eeprom_pmic_id, eeprom_ua_data->pmic_id));
	if (eeprom_ua_data->pmic_rev_c != 0xF && eeprom_ua_data->pmic_rev_n != 0xF)
	{
		rev[0] = 'A' + eeprom_ua_data->pmic_rev_c;
		rev[1] = '0' + eeprom_ua_data->pmic_rev_n;
		printf(" Rev %s\n", rev);
	}
	else
	{
		rev[0] = 0;
		printf("\n");
	}

	printf("Number of available power rails: %d\n", eeprom_ua_data->nbr_pwr_rails);
	printf("Serial Number: %d\n\n", eeprom_ua_data->sn);

	return 0;
}

static int write_user_area(struct eeprom_device *eeprom, const struct ftdi_eeprom_user_area *data,
			   unsigned char *ftdi_sn)
{
	struct ftdi_eeprom_user_area encoded = *data;
	unsigned char readback[BCU_FTDI_EEPROM_USE_LEN], serial[BCU_FTDI_EEPROM_SN_LEN] = {0};
	int status;

	if (data->config_flag == 0 || data->config_flag == 3)
		return BCU_EEPROM_INVALID;
	data_add_1(&encoded);
	status = eeprom->eeprom_write(eeprom, (unsigned char *)&encoded, BCU_FTDI_EEPROM_UAREA_SADDR,
				      sizeof(encoded), ftdi_sn);
	if (status)
		return status;
	status = eeprom->eeprom_read(eeprom, readback, BCU_FTDI_EEPROM_UAREA_SADDR,
				     sizeof(readback), serial);
	if (status)
		return status;
	if (memcmp(readback, &encoded, sizeof(encoded)) ||
	    (!eeprom->device.parent && strncmp((char *)serial, (char *)ftdi_sn, sizeof(serial)))) {
		fprintf(stderr, "EEPROM readback does not match the written data\n");
		return -1;
	}
	return 0;
}

int bcu_eeprom_valid_revision(const char *revision)
{
	return revision && strlen(revision) == 2 && revision[0] >= 'A' && revision[0] <= 'O' &&
	       revision[1] >= '0' && revision[1] <= '9';
}

int bcu_eeprom_valid_usb_serial(const char *serial)
{
	size_t length = serial ? strspn(serial, "0123456789ABCDEFabcdef") : 0;

	return length && length < BCU_FTDI_EEPROM_SN_LEN && !serial[length];
}

int bcu_ftdi_eeprom_write_default(struct eeprom_device *eeprom,
				 const struct ftdi_eeprom_user_area *ua_data, const char *usb_serial)
{
	unsigned char sn[BCU_FTDI_EEPROM_SN_LEN] = {0};

	if (!ua_data)
		return -1;
	if (usb_serial) {
		if (!bcu_eeprom_valid_usb_serial(usb_serial))
			return -1;
		strcpy((char *)sn, usb_serial);
	} else {
		bcu_random_sn(sn, sizeof(sn));
	}
	return write_user_area(eeprom, ua_data, sn);
}

int bcu_ftdi_eeprom_write(struct eeprom_device* eeprom, unsigned int write_idx, void* write_buf)
{
	struct ftdi_eeprom_user_area data, *eeprom_ua_data = &data;
	unsigned char serial[BCU_FTDI_EEPROM_SN_LEN];
	int ret = read_user_area(eeprom, &data, serial), temp = 0;

	if (ret)
		return ret;

	switch (write_idx)
	{
	case ftdi_eeprom_config_flag:
		eeprom_ua_data->config_flag = 0x1;
		break;
	case ftdi_eeprom_board_id:
		memcpy(&temp, write_buf, sizeof(short));
		eeprom_ua_data->board_id = temp;
		break;
	case ftdi_eeprom_board_rev:
		eeprom_ua_data->board_rev_c = ((char *)write_buf)[0] - 'A';
		eeprom_ua_data->board_rev_n = ((char *)write_buf)[1] - '0';
		break;
	case ftdi_eeprom_soc_id:
		memcpy(&temp, write_buf, sizeof(short));
		eeprom_ua_data->soc_id = temp;
		break;
	case ftdi_eeprom_soc_rev:
		eeprom_ua_data->soc_rev_c = ((char *)write_buf)[0] - 'A';
		eeprom_ua_data->soc_rev_n = ((char *)write_buf)[1] - '0';
		break;
	case ftdi_eeprom_pmic_id:
		memcpy(&temp, write_buf, sizeof(short));
		eeprom_ua_data->pmic_id = temp;
		break;
	case ftdi_eeprom_pmic_rev:
		eeprom_ua_data->pmic_rev_c = ((char *)write_buf)[0] - 'A';
		eeprom_ua_data->pmic_rev_n = ((char *)write_buf)[1] - '0';
		break;
	case ftdi_eeprom_nbr_pwr_rails:
		memcpy(&temp, write_buf, sizeof(char));
		eeprom_ua_data->nbr_pwr_rails = temp;
		break;
	case ftdi_eeprom_sn:
		memcpy(&temp, write_buf, sizeof(short));
		eeprom_ua_data->sn = temp;
		break;
	case ftdi_eeprom_ftdi_sn:
		if (!bcu_eeprom_valid_usb_serial(write_buf)) {
			fprintf(stderr, "Invalid FTDI EEPROM serial number\n");
			return -1;
		}
		strcpy((char *)serial, (const char *)write_buf);
		break;
	default:
		return -1;
	}

	return write_user_area(eeprom, &data, serial);
}

int bcu_ftdi_eeprom_update_usr_sn(struct eeprom_device* eeprom, unsigned short ua_sn)
{
	return bcu_ftdi_eeprom_write(eeprom, ftdi_eeprom_sn, &ua_sn);
}

int bcu_ftdi_eeprom_update_ftdi_sn(struct eeprom_device* eeprom, unsigned char* ftdi_sn)
{
	return bcu_ftdi_eeprom_write(eeprom, ftdi_eeprom_ftdi_sn, ftdi_sn);
}

int bcu_ftdi_eeprom_update_board_rev(struct eeprom_device* eeprom, unsigned char* ua_sn)
{
	return bcu_ftdi_eeprom_write(eeprom, ftdi_eeprom_board_rev, ua_sn);
}

int bcu_ftdi_eeprom_update_soc_rev(struct eeprom_device* eeprom, unsigned char* ua_sn)
{
	return bcu_ftdi_eeprom_write(eeprom, ftdi_eeprom_soc_rev, ua_sn);
}

int bcu_ftdi_eeprom_update_pmic_rev(struct eeprom_device* eeprom, unsigned char* ua_sn)
{
	return bcu_ftdi_eeprom_write(eeprom, ftdi_eeprom_pmic_rev, ua_sn);
}

int bcu_eeprom_checkboard(struct eeprom_device* eeprom, struct ftdi_eeprom_user_area* eeprom_data)
{
	struct ftdi_eeprom_user_area data;
	unsigned char serial[BCU_FTDI_EEPROM_SN_LEN];
	int status = read_user_area(eeprom, &data, serial);

	if (status)
		return status;

	if (data.board_id != eeprom_data->board_id)
		return BCU_EEPROM_MODEL_MISMATCH;

	if (data.board_rev_c != eeprom_data->board_rev_c ||
	    data.board_rev_n != eeprom_data->board_rev_n)
		return BCU_EEPROM_REV_MISMATCH;

	return 0;
}
