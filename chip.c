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
#include<stdio.h>
#include<stdlib.h>
#include<string.h>
#include<ctype.h>
#include<math.h>

#include "bcu_parser.h"
#include "chip.h"
#include "port.h"
#include "ftdi_def.h"

#define MAX_FTDI_BUFFER_SIZE 1024

extern char GV_LOCATION_ID[];

struct name_and_init_func chip_list[] =
{
	{"pca9548", pca9548_create, DEVICE_I2C, DEVICE_I2C},
	{"ft4232h_i2c", ft4232h_i2c_create, DEVICE_I2C, DEVICE_NONE},
	{"ft4232h_gpio", ft4232h_gpio_create, DEVICE_GPIO, DEVICE_NONE},
	{"ft4232h_eeprom", ft4232h_eeprom_create, DEVICE_EEPROM, DEVICE_NONE},
	{"pac1934", pac1934_create, DEVICE_POWER, DEVICE_I2C},
	{"pca6408a", pca6408a_create, DEVICE_GPIO, DEVICE_I2C},
	{"pca6416a", pca6416a_create, DEVICE_GPIO, DEVICE_I2C},
	{"pca9655e", pca6416a_create, DEVICE_GPIO, DEVICE_I2C},
	{"pcal6524h", pcal6524h_create, DEVICE_GPIO, DEVICE_I2C},
	{"pca9670", pca9670_create, DEVICE_GPIO, DEVICE_I2C},
	{"adp5585", adp5585_create, DEVICE_GPIO, DEVICE_I2C},
	{"at24cxx", at24cxx_create, DEVICE_EEPROM, DEVICE_I2C},
	{"pct2075", pct2075_create, DEVICE_TEMP, DEVICE_I2C},
	{"sa56004", sa56004_create, DEVICE_TEMP, DEVICE_I2C},
	{"ptc_revA", ptc_revA_create, DEVICE_PTC, DEVICE_I2C},
	{"pcal9555a", pcal9555a_create, DEVICE_GPIO, DEVICE_I2C},
	{"pca9847", pca9847_create, DEVICE_I2C, DEVICE_I2C},
	{"pca9847_s32n79_i2cmux", pca9847_s32n79_i2cmux_create, DEVICE_I2C, DEVICE_I2C},
	{"at24c01_s32n79_rcon", at24c01_s32n79_rcon_create, DEVICE_EEPROM, DEVICE_I2C},
};
int num_of_chips = sizeof(chip_list) / sizeof(struct name_and_init_func);

static int i2c_finish(struct i2c_device *bus, int status)
{
	int stop_status = bus->i2c_stop(bus);

	/* A STOP failure is a transport error even if the slave had NACKed. */
	if (stop_status && status == I2C_NACK)
		return stop_status;
	return status ? status : stop_status;
}

//////////////////////////PTC_revA//////////////////////////////////
void *ptc_revA_create(char *chip_specification, void *parent)
{
	struct ptc_revA *ptc = calloc(1, sizeof(*ptc));

	if (ptc == NULL)
	{
		printf("malloc failed\n");
		return NULL;
	}
	ptc->ptc_dev.device.parent = parent;
	ptc->ptc_dev.ptc_read = ptc_revA_read;
	ptc->ptc_dev.ptc_write = ptc_revA_write;
	ptc->addr = extract_parameter_value(chip_specification, "addr");

	printf("PTC was initialized!!!\n");
	return ptc;
}

float ptc_revA_read(void *ptc_revA, unsigned int register_addr)
{
	struct ptc_revA *ptc = ptc_revA;
	struct i2c_device *bus = (void *)ptc->ptc_dev.device.parent;
	unsigned char reg = register_addr;
	unsigned char data[2];

	if (bus->i2c_transfer(bus, ptc->addr, &reg, 1, data, sizeof(data)))
		return -1;
	return (data[1] << 8) | data[0];
}

float ptc_revA_write(void *ptc_revA, unsigned char *data_buffer, unsigned int register_addr, int size)
{
	struct ptc_revA *ptc = ptc_revA;
	struct i2c_device *bus = (void *)ptc->ptc_dev.device.parent;
	int status = bus->i2c_start(bus);

	if (!status)
		status = bus->i2c_write(bus, ptc->addr << 1, I2C_TYPE_PTC);
	if (!status)
		status = bus->i2c_write(bus, register_addr, I2C_TYPE_PTC);
	for (int i = 0; !status && i < size; i++)
		status = bus->i2c_write(bus, data_buffer[i], I2C_TYPE_PTC);
	return i2c_finish(bus, status);
}

//////////////////////////PCT2075//////////////////////////////////
#define PCT2075_REG_CONF	0x01
#define PCT2075_CONF_SHUTDOWN	0x01
#define PCT2075_WAKE_DELAY_MS	100
#define PCT2075_DEFAULT_PERIOD_US	100000

void *pct2075_create(char *chip_specification, void *parent)
{
	struct pct2075 *temp = calloc(1, sizeof(*temp));

	if (temp == NULL)
	{
		printf("malloc failed\n");
		return NULL;
	}
	temp->temp_dev.device.parent = parent;
	temp->temp_dev.temp_read = temp_read;
	temp->temp_dev.temp_enable = temp_enable;
	temp->temp_dev.poll_interval_us = PCT2075_DEFAULT_PERIOD_US;
	temp->addr = extract_parameter_value(chip_specification, "addr");
	return temp;
}

float temp_read(void *pct2075)
{
	struct pct2075 *temp = pct2075;
	struct i2c_device *parent = (void *)temp->temp_dev.device.parent;
	const unsigned char reg = 0;
	unsigned char data_buffer[2];
	short data;

	if (parent->i2c_transfer(parent, temp->addr, &reg, 1, data_buffer, 2))
		return NAN;

	data = (data_buffer[0] << 8 | data_buffer[1]) >> 5;
	return (data >= 1024 ? data - 2048 : data) / 8.0f;
}

int temp_enable(void *pct2075, int enable)
{
	struct pct2075 *temp = pct2075;
	struct i2c_device *bus = (void *)temp->temp_dev.device.parent;
	unsigned char cmd[] = {PCT2075_REG_CONF, 0};
	unsigned char config;
	int status;

	status = bus->i2c_transfer(bus, temp->addr, cmd, 1, &config, 1);
	if (status)
		return status;
	cmd[1] = enable ? config & ~PCT2075_CONF_SHUTDOWN : config | PCT2075_CONF_SHUTDOWN;
	if (cmd[1] == config)
		return 0;
	status = bus->i2c_transfer(bus, temp->addr, cmd, sizeof(cmd), NULL, 0);
	if (!status && enable)
		msleep(PCT2075_WAKE_DELAY_MS);
	return status;
}

//////////////////////////SA56004ED//////////////////////////////////
#define SA56004_REG_LTHB	0x00	// local temperature high byte
#define SA56004_REG_RTHB	0x01	// remote temperature high byte
#define SA56004_REG_CON_R	0x03	// configuration, read address
#define SA56004_REG_CON_W	0x09	// configuration, write address
#define SA56004_REG_RTLB	0x10	// remote temperature low byte
#define SA56004_REG_LTLB	0x22	// local temperature low byte
#define SA56004_CON_RUN_STOP	0x40	// 1 = standby, 0 = free-running conversions
#define SA56004_CONV_TIME_MS	38	// one conversion, SA56004X data sheet section 7.5
#define SA56004_DEFAULT_PERIOD_US	62500

void *sa56004_create(char *chip_specification, void *parent)
{
	struct sa56004 *temp = calloc(1, sizeof(struct sa56004));

	if (temp == NULL)
	{
		printf("malloc failed\n");
		return NULL;
	}
	temp->temp_dev.device.parent = parent;
	temp->temp_dev.temp_read = sa56004_temp_read;
	temp->temp_dev.temp_enable = sa56004_temp_enable;
	temp->temp_dev.poll_interval_us = SA56004_DEFAULT_PERIOD_US;
	temp->addr = extract_parameter_value(chip_specification, "addr");
	temp->channel = extract_parameter_value(chip_specification, "channel");
	if (temp->channel != SA56004_CHANNEL_LOCAL && temp->channel != SA56004_CHANNEL_REMOTE)
	{
		printf("sa56004: channel must be 0 (local) or 1 (remote)\n");
		free(temp);
		return NULL;
	}
	return temp;
}

static int sa56004_read_reg(struct sa56004 *temp, unsigned char reg, unsigned char *value)
{
	struct i2c_device *parent = (void *)temp->temp_dev.device.parent;

	return parent->i2c_transfer(parent, temp->addr, &reg, 1, value, 1);
}

static int sa56004_write_reg(struct sa56004 *temp, unsigned char reg, unsigned char value)
{
	struct i2c_device *bus = (void *)temp->temp_dev.device.parent;
	const unsigned char cmd[] = {reg, value};

	return bus->i2c_transfer(bus, temp->addr, cmd, sizeof(cmd), NULL, 0);
}

float sa56004_temp_read(void *sa56004)
{
	struct sa56004 *temp = sa56004;
	int remote = (temp->channel == SA56004_CHANNEL_REMOTE);
	unsigned char high_byte = 0;
	unsigned char low_byte = 0;

	if (sa56004_read_reg(temp, remote ? SA56004_REG_RTHB : SA56004_REG_LTHB, &high_byte))
		return NAN;
	if (sa56004_read_reg(temp, remote ? SA56004_REG_RTLB : SA56004_REG_LTLB, &low_byte))
		return NAN;

	// high byte: signed degC; low byte bits 7:5: 0.125 degC steps
	return (float)((signed char)high_byte) + (low_byte >> 5) * 0.125f;
}

int sa56004_temp_enable(void *sa56004, int enable)
{
	struct sa56004 *temp = sa56004;
	unsigned char con = 0;

	// The part converts continuously from reset. Never put it in standby:
	// monitor() does not call temp_enable() and would read a frozen value.
	if (!enable)
		return 0;

	if (sa56004_read_reg(temp, SA56004_REG_CON_R, &con))
		return -10;
	if (!(con & SA56004_CON_RUN_STOP))
		return 0;

	if (sa56004_write_reg(temp, SA56004_REG_CON_W, con & ~SA56004_CON_RUN_STOP))
		return -10;
	// let the first conversion after standby complete
	msleep(SA56004_CONV_TIME_MS);
	return 0;
}

//////////////////////////AT24CXX//////////////////////////////////
unsigned int at24cxx_capacity(const char *spec)
{
	char name[32];
	int type;

	get_chip_name(spec, name, sizeof(name));
	type = extract_parameter_value(spec, "type");
	if (!strcmp(name, "at24c01_s32n79_rcon") && type == EEPROM_TYPE_AT24C02)
		return 128;
	if (strcmp(name, "at24cxx"))
		return 0;
	if (type == EEPROM_TYPE_AT24C02)
		return 256;
	if (type == EEPROM_TYPE_AT24C32)
		return 4096;
	return 0;
}

void* at24cxx_create(char* chip_specification, void* parent)
{
	struct at24cxx* at24 = (struct at24cxx*)malloc(sizeof(struct at24cxx));
	if (at24 == NULL)
	{
		printf("malloc failed\n");
		return NULL;
	}
	at24->eeprom_device.device.parent = parent;
	at24->eeprom_device.device.free = NULL;
	at24->eeprom_device.eeprom_erase = at24cxx_erase;
	at24->eeprom_device.eeprom_read = at24cxx_read;
	at24->eeprom_device.eeprom_write = at24cxx_write;
	at24->eeprom_device.eeprom_check_board = at24cxx_check_board;
	at24->addr = extract_parameter_value(chip_specification, "addr");
	at24->type = extract_parameter_value(chip_specification, "type");
	at24->capacity = at24cxx_capacity(chip_specification);
	if (at24->addr < 0 || at24->addr > 0x7f || !at24->capacity) {
		free(at24);
		return NULL;
	}
	return at24;
}

int at24cxx_erase(void* at24cxx)
{
	unsigned char buf[256];

	for (int i = 0; i < 256; i++)
		buf[i] = 0xFF;

	return at24cxx_write(at24cxx, buf, 0, 64, NULL);
}

/* Start and select the device, or issue STOP before returning an error. */
static int at24cxx_begin(struct at24cxx *at24, struct i2c_device *bus)
{
	int status = bus->i2c_start(bus);

	if (status)
		return i2c_finish(bus, status);
	status = bus->i2c_write(bus, at24->addr << 1, I2C_TYPE_AT24);
	if (status == I2C_NACK) {
		status = bus->i2c_stop(bus);
		return status ? status : AT24_EEPROM_ADDRESS_NACK;
	}
	return status ? i2c_finish(bus, status) : 0;
}

static int at24cxx_set_word_address(struct at24cxx *at24, struct i2c_device *bus,
				    unsigned int addr)
{
	if (at24->type == EEPROM_TYPE_AT24C32) {
		int status = bus->i2c_write(bus, addr >> 8, I2C_TYPE_AT24);

		if (status)
			return status;
	}
	return bus->i2c_write(bus, (unsigned char)addr, I2C_TYPE_AT24);
}

int at24cxx_read(void* at24cxx, unsigned char* data_buffer, unsigned int startaddr, int size, unsigned char* sn_buf)
{
	struct at24cxx *at24 = at24cxx;
	struct i2c_device *bus = (void *)at24->eeprom_device.device.parent;
	int status;

	if (!data_buffer || size < 1 || startaddr >= at24->capacity ||
	    (unsigned int)size > at24->capacity - startaddr)
		return -1;
	if (sn_buf)
		sn_buf[0] = '\0'; /* The AT24 devices have no USB serial number. */

	status = at24cxx_begin(at24, bus);
	if (status)
		return status;
	status = at24cxx_set_word_address(at24, bus, startaddr);
	if (!status)
		status = bus->i2c_start(bus);
	if (!status)
		status = bus->i2c_write(bus, (at24->addr << 1) | 1, I2C_TYPE_AT24);
	for (int i = 0; !status && i < size; i++)
		status = bus->i2c_read(bus, &data_buffer[i], i == size - 1, I2C_TYPE_AT24);
	status = i2c_finish(bus, status);
	if (!status)
		msleep(10);
	return status;
}

int at24cxx_write(void* at24cxx, unsigned char* data_buffer, unsigned int startaddr, int size, unsigned char* sn_buf)
{
	struct at24cxx *at24 = at24cxx;
	struct i2c_device *bus = (void *)at24->eeprom_device.device.parent;
	int i = 0;

	(void)sn_buf;
	if (!data_buffer || size < 1 || startaddr >= at24->capacity ||
	    (unsigned int)size > at24->capacity - startaddr)
		return -1;

	while (i < size) {
		/* Keep the existing eight-byte page limit and write-cycle delay. */
		int len = 8 - (startaddr + i) % 8;
		int status = at24cxx_begin(at24, bus);

		if (status)
			return status;
		status = at24cxx_set_word_address(at24, bus, startaddr + i);
		for (; !status && i < size && len > 0; i++, len--)
			status = bus->i2c_write(bus, data_buffer[i], I2C_TYPE_AT24);
		status = i2c_finish(bus, status);
		if (status)
			return status;
		msleep(10);
	}

	return 0;
}

int at24cxx_check_board(void* at24cxx)
{
	struct at24cxx* at24 = at24cxx;
	struct i2c_device *bus = (void *)at24->eeprom_device.device.parent;
	int status = at24cxx_begin(at24, bus);

	return status ? status : bus->i2c_stop(bus);
}

//////////////////////////24c01 S32N79RDB RCON//////////////////////////////////
void* at24c01_s32n79_rcon_create(char* chip_specification, void* parent)
{
	struct at24cxx *at24 = at24cxx_create(chip_specification, parent);
	struct gpio_expander *pcal;
	int status;

	if (!at24)
		return NULL;
	/* Enable the EEPROM level translator and disable EN_CNTL_I2C. */
	pcal = pcal9555a_create("pcal9555a{addr=0x25;port=0;pin_bitmask=0x0C;opendrain=0}", parent);
	if (!pcal) {
		free(at24);
		return NULL;
	}
	status = pcal->gpio_device.gpio_write(&pcal->gpio_device, 0x08);
	free(pcal);
	if (status) {
		free(at24);
		return NULL;
	}
	msleep(100); /* Let the line settle. */
	return at24;
}

//////////////////////////PCA9548//////////////////////////////////
static int i2c_mux_read(void* mux, unsigned char* data_buffer, int is_nack, int type)
{
	struct i2c_mux* pca = mux;
	struct i2c_device* parent = (void*)pca->i2c_device.device.parent;
	return parent->i2c_read(parent, data_buffer, is_nack, type);
}

static int i2c_mux_transfer(void *mux, int addr, const unsigned char *tx,
			    int tx_len, unsigned char *rx, int rx_len)
{
	struct i2c_mux *pca = mux;
	struct i2c_device *parent = (void *)pca->i2c_device.device.parent;

	return parent->i2c_transfer(parent, addr, tx, tx_len, rx, rx_len);
}

static int i2c_mux_write(void* mux, unsigned char data, int type)
{
	struct i2c_mux* pca = mux;
	struct i2c_device* parent = (void*)pca->i2c_device.device.parent;
	return parent->i2c_write(parent, data, type);
}

static int i2c_mux_start(void* mux)
{
	struct i2c_mux* pca = mux;
	struct i2c_device* parent = (void*)pca->i2c_device.device.parent;
	return parent->i2c_start(parent);
}

static int i2c_mux_stop(void* mux)
{
	struct i2c_mux* pca = mux;
	struct i2c_device* parent = (void*)pca->i2c_device.device.parent;
	return parent->i2c_stop(parent);
}

static int i2c_mux_set_channel(struct i2c_mux* mux)
{
	struct i2c_device* parent = (void*)mux->i2c_device.device.parent;
	unsigned char change_channel_cmd;

	if (mux->channel < 0 || mux->channel > 7) {
		return -1;
	}
	if (mux->cmd_base) {
		change_channel_cmd = mux->cmd_base | mux->channel;
	} else {
		change_channel_cmd = 1 << mux->channel;
	}

	/* The route becomes active at STOP, before the next device transfer. */
	return parent->i2c_transfer(parent, mux->addr, &change_channel_cmd, 1, NULL, 0);
}

static void* i2c_mux_create(char* chip_specification, void* parent, int cmd_base)
{
	struct i2c_mux* mux = calloc(1, sizeof(struct i2c_mux));
	if (mux == NULL)
	{
		printf("malloc failed\n");
		return NULL;
	}
	mux->i2c_device.device.parent = parent;
	mux->i2c_device.i2c_read = i2c_mux_read;
	mux->i2c_device.i2c_write = i2c_mux_write;
	mux->i2c_device.i2c_start = i2c_mux_start;
	mux->i2c_device.i2c_stop = i2c_mux_stop;
	mux->i2c_device.i2c_transfer = i2c_mux_transfer;
	mux->channel = extract_parameter_value(chip_specification, "channel");
	mux->addr = extract_parameter_value(chip_specification, "addr");
	mux->cmd_base = cmd_base;
	if (i2c_mux_set_channel(mux)) {
		printf("i2c mux: failed to select channel %d at 0x%x\n",
		       mux->channel, mux->addr);
		free(mux);
		return NULL;
	}
	return mux;
}

void* pca9548_create(char* chip_specification, void* parent)
{
	return i2c_mux_create(chip_specification, parent, 0);
}

void* pca9847_create(char* chip_specification, void* parent)
{
	return i2c_mux_create(chip_specification, parent, 0x08);
}

//////////////////////////pca9847 i2c mux on S32N79RDB//////////////////////////////////
void* pca9847_s32n79_i2cmux_create(char* chip_specification, void* parent)
{
	// get access to the i2c mux via the level translator. Disable EN_RCON_I2C
	struct gpio_expander* pcal = pcal9555a_create("pcal9555a{addr=0x25;port=0;pin_bitmask=0x0C;opendrain=0}", parent);
	int status;

	if (!pcal) {
		return NULL;
	}
	status = pcal->gpio_device.gpio_write(&pcal->gpio_device, 0x04);
	free(pcal);
	if (status) {
		return NULL;
	}
	msleep(100); // stabilize the line

	return pca9847_create(chip_specification, parent);
}

////////////////////////////////ft4232h_eeprom///////////////////////////////////
static struct ftdi_info g_ftdi_info[MAX_FT_I2C_CHANNEL_NUMBER];
static char ftdi_location[MAX_LOCATION_ID_LENGTH];

static struct ftdi_info *ft4232h_open(int channel)
{
	struct ftdi_info *fi;
	int status;

	if (channel < 0 || channel >= MAX_FT_I2C_CHANNEL_NUMBER) {
		fprintf(stderr, "Invalid FTDI channel: %d\n", channel);
		return NULL;
	}
	/* The cache belongs to one physical device. Close even channel B
	 * when switching boards, regardless of the process-exit policy.
	 */
	if (strcmp(ftdi_location, GV_LOCATION_ID)) {
		status = 0;
		for (int i = 0; i < MAX_FT_I2C_CHANNEL_NUMBER; i++) {
			if (g_ftdi_info[i].isinit && ft_close(&g_ftdi_info[i]))
				status = -1;
		}
		if (status)
			return NULL;
		strcpy(ftdi_location, GV_LOCATION_ID);
	}

	fi = &g_ftdi_info[channel];
	if (fi->isinit)
		return fi;
	status = ft_init(fi);
	if (!status) {
		if (GV_LOCATION_ID[0])
			status = ft_open_channel_by_id(fi, channel + 1, GV_LOCATION_ID);
		else
			status = ft_open_channel(fi, channel + 1);
	}
	if (status) {
		fprintf(stderr, "Failed to open FTDI channel %d: %d\n", channel, status);
		return NULL;
	}
	/* Subsequent channels must open on the same board after an implicit open. */
	if (!GV_LOCATION_ID[0]) {
		strcpy(GV_LOCATION_ID, fi->location_id);
		strcpy(ftdi_location, fi->location_id);
	}
	fi->mode = BM_RESET;
	return fi;
}

void* ft4232h_eeprom_create(char* chip_specification, void* parent)
{
	struct ft4232h_eeprom* ftee = malloc(sizeof(struct ft4232h_eeprom));
	if (ftee == NULL)
	{
		printf("malloc failed\n");
		return NULL;
	}

	(void)chip_specification;
#ifdef _WIN32
	ftee->ftdi_info = ft4232h_open(1);
#else
	ftee->ftdi_info = ft4232h_open(0);
#endif
	if (!ftee->ftdi_info) {
		free(ftee);
		return NULL;
	}
	ftee->eeprom_device.device.parent = parent;
	ftee->eeprom_device.device.free = NULL;
	ftee->eeprom_device.eeprom_read = ft4232h_eeprom_read;
	ftee->eeprom_device.eeprom_write = ft4232h_eeprom_write;
	ftee->eeprom_device.eeprom_erase = ft4232h_eeprom_erase;

	return ftee;
}

int ft4232h_eeprom_read(void* ft_eeprom, unsigned char* data_buffer, unsigned int startaddr, int size, unsigned char* sn_buf)
{
	struct ft4232h_eeprom* eeprom = ft_eeprom;
	struct ftdi_info *ftdi = eeprom->ftdi_info;

	return ft_read_eeprom(ftdi, startaddr, data_buffer, size, sn_buf);
}

int ft4232h_eeprom_write(void* ft_eeprom, unsigned char* data_buffer, unsigned int startaddr, int size, unsigned char* sn_buf)
{
	struct ft4232h_eeprom* eeprom = ft_eeprom;
	struct ftdi_info *ftdi = eeprom->ftdi_info;

	return ft_write_eeprom(ftdi, startaddr, data_buffer, size, sn_buf);
}

int ft4232h_eeprom_erase(void* ft_eeprom)
{
	struct ft4232h_eeprom* eeprom = ft_eeprom;
	struct ftdi_info *ftdi = eeprom->ftdi_info;

	return ft_erase_eeprom(ftdi);
}

////////////////////////////////ft4232H///////////////////////////////////
static int mpsse_read_exact(struct ftdi_info *ftdi, unsigned char *data, int len);
static int ft4232h_i2c_transfer(void *ft4232h, int addr, const unsigned char *tx,
				int tx_len, unsigned char *rx, int rx_len);

void* ft4232h_i2c_create(char* chip_specification, void* parent)
{
	struct ft4232h* ft = malloc(sizeof(struct ft4232h));
	if (ft == NULL)
	{
		printf("malloc failed\n");
		return NULL;
	}
	ft->i2c_device.device.parent = parent;
	ft->i2c_device.i2c_read = ft4232h_i2c_read;
	ft->i2c_device.i2c_write = ft4232h_i2c_write;
	ft->i2c_device.i2c_start = ft4232h_i2c_start;
	ft->i2c_device.i2c_stop = ft4232h_i2c_stop;
	ft->i2c_device.i2c_transfer = ft4232h_i2c_transfer;
	ft->i2c_device.device.free = ft4232h_i2c_free;
	ft->i2c_device.frequency_khz = extract_parameter_value(chip_specification, "frequency");
	ft->channel = extract_parameter_value(chip_specification, "channel");
	if (extract_parameter_value(chip_specification, "dir_bitmask") == -1)
	{
		printf("set dir_bitmask as default value 0x00\n");
		ft->dir_bitmask = 0x00;//default should be zero if parameter is not entered;
	}
	else
		ft->dir_bitmask = extract_parameter_value(chip_specification, "dir_bitmask");
	if (extract_parameter_value(chip_specification, "val_bitmask") == -1)
	{
		printf("set val_bitmask as default value 0x00\n");
		ft->val_bitmask = 0x00;//default should be zero if parameter is not entered;
	}
	else
		ft->val_bitmask = extract_parameter_value(chip_specification, "val_bitmask");

	ft->ftdi_info = ft4232h_open(ft->channel);
	if (!ft->ftdi_info) {
		free(ft);
		return NULL;
	}

	if (ft->ftdi_info->mode != BM_MPSSE ||
	    ft->ftdi_info->frequency_khz != ft->i2c_device.frequency_khz) {
		if (ft4232h_i2c_init(ft)) {
			ft_close(ft->ftdi_info);
			free(ft);
			return NULL;
		}
		ft->ftdi_info->mode = BM_MPSSE;
		ft->ftdi_info->frequency_khz = ft->i2c_device.frequency_khz;
	}
	return ft;
}

void ft4232h_i2c_remove_all(int close_channel_b)
{
#ifdef _WIN32
	/* Keep the existing channel B exit policy on Windows. */
	close_channel_b = 0;
#endif
	for (int i = 0; i < MAX_FT_I2C_CHANNEL_NUMBER; i++) {
		if (i == 1 && !close_channel_b)
			continue;

		if (g_ftdi_info[i].isinit)
			ft_close(&g_ftdi_info[i]);
	}
}

int ft4232h_i2c_read(void* ft4232h, unsigned char* data_buffer, int is_nack, int type)
{
	struct ft4232h* ft = ft4232h;
	unsigned char buffer[MAX_FTDI_BUFFER_SIZE];
	unsigned char in_buffer[MAX_FTDI_BUFFER_SIZE];
	int i = 0, ftStatus = 0;

	(void)type;
#ifdef _WIN32
	if (type == I2C_TYPE_GPIO)
#endif
		if (ft_clear_buffer(ft->ftdi_info))
			return -1;

	buffer[i++] = MPSSE_CMD_SET_DATA_BITS_LOWBYTE;
	buffer[i++] = VALUE_SCLLOW_SDALOW | ft->val_bitmask;
	buffer[i++] = DIRECTION_SCLOUT_SDAIN | ft->dir_bitmask;

	buffer[i++] = MPSSE_CMD_DATA_IN_BITS_POS_EDGE;
	buffer[i++] = DATA_SIZE_8BITS;

	buffer[i++] = MPSSE_CMD_SEND_IMMEDIATE;


	buffer[i++] = MPSSE_CMD_SET_DATA_BITS_LOWBYTE;
	buffer[i++] = VALUE_SCLLOW_SDALOW | ft->val_bitmask;
	buffer[i++] = DIRECTION_SCLOUT_SDAOUT | ft->dir_bitmask;

	buffer[i++] = MPSSE_CMD_DATA_OUT_BITS_NEG_EDGE;
	buffer[i++] = 0;// 0 means send one bit
	if (is_nack)
		buffer[i++] = 0x80;// MSB zero means ACK
	else
		buffer[i++] = 0x00;// MSB zero means ACK
	ftStatus = ft_write(ft->ftdi_info, buffer, i); //Send off the commands
	if (ftStatus != i || mpsse_read_exact(ft->ftdi_info, in_buffer, 1)) {
		return -1;
	}
#ifdef _WIN32
	if (type == I2C_TYPE_GPIO)
#endif
		if (ft_clear_buffer(ft->ftdi_info))
			return -1;

	*data_buffer = in_buffer[0];
	return 0;

}

enum {
	MPSSE_START_IDLE = 40,
	MPSSE_START_HOLD = 20,
	MPSSE_STOP_HOLD = 25,
	MPSSE_START_SIZE = 3 * (MPSSE_START_IDLE + MPSSE_START_HOLD + 1),
	MPSSE_STOP_SIZE = 9 * MPSSE_STOP_HOLD,
	MPSSE_WRITE_SIZE = 14,
	MPSSE_READ_SIZE = 11,
};

static unsigned char *mpsse_pins(const struct ft4232h *ft, unsigned char *out,
				unsigned char value, unsigned char direction, int count)
{
	while (count-- > 0) {
		*out++ = MPSSE_CMD_SET_DATA_BITS_LOWBYTE;
		*out++ = value | ft->val_bitmask;
		*out++ = direction | ft->dir_bitmask;
	}
	return out;
}

static unsigned char *mpsse_i2c_start(const struct ft4232h *ft, unsigned char *out)
{
	out = mpsse_pins(ft, out, VALUE_SCLHIGH_SDAHIGH, DIRECTION_SCLOUT_SDAOUT,
			 MPSSE_START_IDLE);
	out = mpsse_pins(ft, out, VALUE_SCLHIGH_SDALOW, DIRECTION_SCLOUT_SDAOUT,
			 MPSSE_START_HOLD);
	return mpsse_pins(ft, out, VALUE_SCLLOW_SDALOW, DIRECTION_SCLOUT_SDAOUT, 1);
}

static unsigned char *mpsse_i2c_stop(const struct ft4232h *ft, unsigned char *out)
{
	out = mpsse_pins(ft, out, VALUE_SCLLOW_SDALOW, DIRECTION_SCLOUT_SDAOUT, MPSSE_STOP_HOLD);
	out = mpsse_pins(ft, out, VALUE_SCLHIGH_SDALOW, DIRECTION_SCLOUT_SDAOUT, MPSSE_STOP_HOLD);
	return mpsse_pins(ft, out, VALUE_SCLHIGH_SDAHIGH, DIRECTION_SCLOUT_SDAOUT,
			  MPSSE_STOP_HOLD);
}

static unsigned char *mpsse_i2c_write_byte(const struct ft4232h *ft,
					  unsigned char *out, unsigned char data)
{
	out = mpsse_pins(ft, out, VALUE_SCLLOW_SDALOW, DIRECTION_SCLOUT_SDAOUT, 1);
	*out++ = MPSSE_CMD_DATA_OUT_BITS_NEG_EDGE;
	*out++ = DATA_SIZE_8BITS;
	*out++ = data;

	/* Release SDA to sample the slave's ACK. */
	out = mpsse_pins(ft, out, VALUE_SCLLOW_SDALOW, DIRECTION_SCLOUT_SDAIN, 1);
	*out++ = MPSSE_CMD_DATA_IN_BITS_POS_EDGE;
	*out++ = DATA_SIZE_1BIT;
	return mpsse_pins(ft, out, VALUE_SCLLOW_SDAHIGH, DIRECTION_SCLOUT_SDAOUT, 1);
}

static unsigned char *mpsse_i2c_read_byte(const struct ft4232h *ft,
					 unsigned char *out, int nack)
{
	out = mpsse_pins(ft, out, VALUE_SCLLOW_SDALOW, DIRECTION_SCLOUT_SDAIN, 1);
	*out++ = MPSSE_CMD_DATA_IN_BITS_POS_EDGE;
	*out++ = DATA_SIZE_8BITS;
	out = mpsse_pins(ft, out, VALUE_SCLLOW_SDALOW, DIRECTION_SCLOUT_SDAOUT, 1);
	*out++ = MPSSE_CMD_DATA_OUT_BITS_NEG_EDGE;
	*out++ = DATA_SIZE_1BIT;
	*out++ = nack ? 0xFF : 0x00;
	return out;
}

static int mpsse_read_exact(struct ftdi_info *ftdi, unsigned char *data, int len)
{
	int empty_reads = 0;

	/* libftdi can return early on a status-only USB packet. */
	while (len > 0) {
		int n = ft_read(ftdi, data, len);

		if (n < 0 || (n == 0 && ++empty_reads == 4)) {
			return -1;
		}
		if (n > 0) {
			data += n;
			len -= n;
			empty_reads = 0;
		}
	}
	return 0;
}

static int ft4232h_i2c_transfer(void *ft4232h, int addr, const unsigned char *tx,
				int tx_len, unsigned char *rx, int rx_len)
{
	enum { MAX_TX = 2, MAX_RX = 32 };
	struct ft4232h *ft = ft4232h;
	unsigned char commands[2 * MPSSE_START_SIZE + MPSSE_STOP_SIZE +
			       (MAX_TX + 2) * MPSSE_WRITE_SIZE + MAX_RX * MPSSE_READ_SIZE + 2];
	unsigned char response[MAX_TX + 2 + MAX_RX + 1];
	unsigned char *end = commands;
	int ack_count = 0;
	int len;

	if (addr < 0 || addr > 0x7f || tx_len < 0 || tx_len > MAX_TX || (tx_len && !tx) ||
	    rx_len < 0 || rx_len > MAX_RX || (rx_len && !rx) || (!tx_len && !rx_len)) {
		return -1;
	}
	end = mpsse_i2c_start(ft, end);
	if (tx_len) {
		end = mpsse_i2c_write_byte(ft, end, addr << 1);
		for (int index = 0; index < tx_len; index++)
			end = mpsse_i2c_write_byte(ft, end, tx[index]);
		ack_count = 1 + tx_len;
	}
	if (rx_len) {
		if (tx_len)
			end = mpsse_i2c_start(ft, end);
		end = mpsse_i2c_write_byte(ft, end, (addr << 1) | 1);
		ack_count++;
		for (int i = 0; i < rx_len; i++) {
			end = mpsse_i2c_read_byte(ft, end, i + 1 == rx_len);
		}
	}
	end = mpsse_i2c_stop(ft, end);
	/* This last response byte confirms STOP actually executed on the bus. */
	*end++ = MPSSE_CMD_GET_DATA_BITS_LOWBYTE;
	*end++ = MPSSE_CMD_SEND_IMMEDIATE;
	len = (int)(end - commands);
	if (ft_write(ft->ftdi_info, commands, len) != len ||
	    mpsse_read_exact(ft->ftdi_info, response, ack_count + rx_len + 1)) {
		ft_clear_buffer(ft->ftdi_info);
		return -1;
	}
	for (int i = 0; i < ack_count; i++) {
		if (response[i] & 1) {
			return I2C_NACK;
		}
	}
	if (rx_len) {
		memcpy(rx, response + ack_count, rx_len);
	}
	return 0;
}

int ft4232h_i2c_write(void *ft4232h, unsigned char data, int type)
{
	struct ft4232h *ft = ft4232h;
	unsigned char buffer[MPSSE_WRITE_SIZE + 1], ack;
	unsigned char *end = mpsse_i2c_write_byte(ft, buffer, data);
	int len;

	(void)type;
	*end++ = MPSSE_CMD_SEND_IMMEDIATE;
	len = (int)(end - buffer);
	if (ft_write(ft->ftdi_info, buffer, len) != len ||
	    mpsse_read_exact(ft->ftdi_info, &ack, 1)) {
		return -1;
	}
#ifdef _WIN32
	if (type == I2C_TYPE_GPIO)
#endif
		if (ft_clear_buffer(ft->ftdi_info))
			return -1;
	return (ack & 1) ? I2C_NACK : 0;
}

int ft4232h_i2c_start(void *ft4232h)
{
	struct ft4232h *ft = ft4232h;
	unsigned char buffer[MPSSE_START_SIZE];
	int len = (int)(mpsse_i2c_start(ft, buffer) - buffer);

	return ft_write(ft->ftdi_info, buffer, len) == len ? 0 : -1;
}

int ft4232h_i2c_stop(void *ft4232h)
{
	struct ft4232h *ft = ft4232h;
	unsigned char buffer[MPSSE_STOP_SIZE];
	int len = (int)(mpsse_i2c_stop(ft, buffer) - buffer);

	return ft_write(ft->ftdi_info, buffer, len) == len ? 0 : -1;
}

int ft4232h_i2c_init(struct ft4232h* ft)
{
	unsigned char buffer[MAX_FTDI_BUFFER_SIZE];
	int i = 0;
	static const struct freq_map freq_table[] = {
		{100, CLOCK_DIVISOR_100K},
		{200, CLOCK_DIVISOR_200K},
		{400, CLOCK_DIVISOR_400K},
		{1000, CLOCK_DIVISOR_1M},
	};
	static const size_t freq_table_size = sizeof(freq_table) / sizeof(freq_table[0]);
	int frequency_khz = 400; // default frequency
	unsigned char frequency_divisor = CLOCK_DIVISOR_400K;

	if (ft_set_bitmode(ft->ftdi_info, 0, BM_RESET) ||
	    ft_set_bitmode(ft->ftdi_info, 0, BM_MPSSE))
		return -1;

	buffer[i++] = MPSSE_CMD_DISABLE_CLOCK_DIVIDE_BY_5; //Ensure disable clock divide by 5 for 60Mhz master clock
	buffer[i++] = MPSSE_CMD_DISABLE_ADAPTIVE_CLOCKING; //Ensure turn off adaptive clocking
	buffer[i++] = MPSSE_CMD_ENABLE_3PHASE_CLOCKING; //PAC 1934 need it. Enable 3 phase data clock, used by I2C to allow data on one clock edges
	if (ft_write(ft->ftdi_info, buffer, i) != i)
		return -1;

	i = 0; //Clear output buffer
	buffer[i++] = MPSSE_CMD_SET_DATA_BITS_LOWBYTE; //Command to set directions of lower 8 pins and force value on bits set as output
	buffer[i++] = VALUE_SCLHIGH_SDAHIGH | ft->val_bitmask;
	buffer[i++] = DIRECTION_SCLOUT_SDAOUT | ft->dir_bitmask;
	// The SK clock frequency can be worked out by below algorithm with divide by 5 set as off
	// SK frequency = 60MHz /((1 + [(1 +0xValueH*256) OR 0xValueL])*2)
	buffer[i++] = MPSSE_CMD_SET_CLOCK_DIVISOR; //Command to set clock divisor
	// change default frequency
	for (size_t i = 0; i < freq_table_size; i++)
	{
		if (ft->i2c_device.frequency_khz == freq_table[i].f_khz) {
			frequency_khz = freq_table[i].f_khz;
			frequency_divisor = freq_table[i].divisor;
			break;
		}
	}
	printf("I2C frequency: %dKHz\n", frequency_khz);
	buffer[i++] = (unsigned char)(frequency_divisor & '\xFF'); //Set 0xValueL of clock divisor
	buffer[i++] = (unsigned char)((frequency_divisor >> 8) & '\xFF'); //Set 0xValueH of clock divisor

	if (ft_write(ft->ftdi_info, buffer, i) != i)
		return -1;
	i = 0; //Clear output buffer
	msleep(20); //Delay for a while
	//Turn off loop back in case
	buffer[i++] = MPSEE_CMD_DISABLE_LOOPBACK; //Command to turn off loop back of TDI/TDO connection
	if (ft_write(ft->ftdi_info, buffer, i) != i)
		return -1;
	msleep(30); //Delay for a while

	//printf("I2C initialization finished!\n");
	return 0;
}

int ft4232h_i2c_free(void* ft4232h)
{
	struct ft4232h* ft = ft4232h;
	// int ftStatus = 0;

	// ftStatus = ft_close(ft->ftdi_info);
	// if (ftStatus < 0)
	// 	return ftStatus;

	ft->ftdi_info = NULL;

	return 0;
}

///////////////////////////////ft4232H_GPIO/////////////////////////////////


void* ft4232h_gpio_create(char* chip_specification, void* parent)
{
	int mask = extract_parameter_value(chip_specification, "pin_bitmask");
	struct ft4232h_gpio* ft;

	if (mask < 1 || mask > 0xff)
		return NULL;
	ft = calloc(1, sizeof(*ft));
	if (ft == NULL)
	{
		printf("malloc failed\n");
		return NULL;
	}
	ft->gpio_device.device.parent = parent;
	ft->gpio_device.gpio_read = ft4232h_gpio_read;
	ft->gpio_device.gpio_get_output = ft4232h_gpio_read;
	ft->gpio_device.gpio_write = ft4232h_gpio_write;
	ft->gpio_device.device.free = ft4232h_gpio_free;
	ft->gpio_device.pin_bitmask = mask;
	ft->gpio_device.active_level = extract_parameter_value(chip_specification, "active_level");
	ft->channel = extract_parameter_value(chip_specification, "channel");

	ft->ftdi_info = ft4232h_open(ft->channel);
	if (!ft->ftdi_info) {
		free(ft);
		return NULL;
	}

	if (ft->ftdi_info->mode == BM_MPSSE) {
		if (ft_set_bitmode(ft->ftdi_info, 0, BM_RESET)) {
			ft_close(ft->ftdi_info);
			free(ft);
			return NULL;
		}
		ft->ftdi_info->mode = BM_RESET;
	}

	return ft;
}


int ft4232h_gpio_write(void* ft4232h, unsigned char bit_value)
{
	struct ft4232h_gpio* ft = ft4232h;
	unsigned char current_output, data;
	unsigned char mask = ft->gpio_device.pin_bitmask;

	if (ft_set_bitmode(ft->ftdi_info, 0xff, BM_BITBANG))
		return -1;
	ft->ftdi_info->mode = BM_BITBANG;
	if (ft_read_pins(ft->ftdi_info, &current_output))
		return -1;

	data = (current_output & ~mask) | (bit_value & mask);
	if (ft_write(ft->ftdi_info, &data, 1) != 1)
		return -1;

	return 0;
}


int ft4232h_gpio_read(void* ft4232h, unsigned char* bit_value_buffer)
{
	struct ft4232h_gpio* ft = ft4232h;
	unsigned char current_output;

	if (ft_read_pins(ft->ftdi_info, &current_output))
		return -1;

	bit_value_buffer[0] = current_output & ft->gpio_device.pin_bitmask;

	return 0;
}

int ft4232h_gpio_free(void* ft4232h)
{
	struct ft4232h_gpio* ft = ft4232h;
	// ft_close(ft->ftdi_info);
	ft->ftdi_info = NULL;
	return 0;
}

////////////////////////////////PAC1934///////////////////////////////////
void* pac1934_create(char* chip_specification, void* parent)
{
	struct pac1934* pac = calloc(1, sizeof(*pac));
	if (pac == NULL)
	{
		printf("malloc failed\n");
		return NULL;
	}
	pac->power_device.device.parent = parent;
	pac->power_device.power_get_addr = get_pac1934_addr;
	pac->power_device.power_get_group = get_pac1934_group;
	pac->power_device.power_get_sensor = get_pac1934_sensor;
	pac->power_device.power_get_cur_res = get_pac1934_cur_res;
	pac->power_device.power_get_unused_res = get_pac1934_unused_res;
	pac->power_device.power_set_hwfilter = pac1934_set_hwfilter;
	pac->power_device.power_set_bipolar = pac1934_set_bipolar;
	pac->power_device.power_write_bipolar = pac1934_write_bipolar;
	pac->power_device.power_write_no_skip = pac1934_write_no_skip;
	pac->power_device.power_set_snapshot = pac1934_snapshot;
	pac->power_device.power_get_data = pac1934_get_data;
	pac->power_device.switch_sensor = pac1934_switch;
	pac->group = extract_parameter_value(chip_specification, "group");
	pac->sensor = extract_parameter_value(chip_specification, "sensor");
	pac->addr = extract_parameter_value(chip_specification, "addr");
	pac->rs1 = extract_parameter_value(chip_specification, "rsense1");
	pac->group2 = extract_parameter_value(chip_specification, "group2");
	pac->sensor2 = extract_parameter_value(chip_specification, "sensor2");
	pac->rs2 = extract_parameter_value(chip_specification, "rsense2");
	pac->cur_group = pac->group;
	pac->cur_sensor = pac->sensor;
	pac->cur_rs = pac->rs1;
	//printf("pac1934 created!\n");
	return pac;
}

int pac1934_switch(void *pac1934, int i)
{
	struct pac1934* pac = pac1934;

	if (i == 0)
	{
		pac->cur_group = pac->group;
		pac->cur_sensor = pac->sensor;
		pac->cur_rs = pac->rs1;
	}
	else if (i == 1)
	{
		if(pac->group2 != -1)
			pac->cur_group = pac->group2;
		if(pac->sensor2 != -1)
			pac->cur_sensor = pac->sensor2;
		pac->cur_rs =  pac->rs2;
	}
	else
		return -1;

	return 0;
}

int get_pac1934_addr(void* pac1934)
{
	struct pac1934* pac = pac1934;

	return pac->addr;
}

int get_pac1934_group(void* pac1934)
{
	struct pac1934* pac = pac1934;

	return pac->cur_group;
}

int get_pac1934_sensor(void* pac1934)
{
	struct pac1934* pac = pac1934;

	return pac->cur_sensor;
}

int get_pac1934_cur_res(void* pac1934)
{
	struct pac1934* pac = pac1934;

	return pac->cur_rs;
}

int get_pac1934_unused_res(void* pac1934)
{
	struct pac1934* pac = pac1934;

	if (pac->rs1 == pac->cur_rs)
		return pac->rs2;
	else
		return pac->rs1;
}

void pac1934_set_hwfilter(void* pac1934, int onoff)
{
	struct pac1934* pac = pac1934;

	pac->hwfilter = onoff;
}

void pac1934_set_bipolar(void* pac1934, int value)
{
	struct pac1934* pac = pac1934;

	pac->bipolar = value;
}

int pac1934_write_bipolar(void* pac1934, int value)
{
	struct pac1934* pac = pac1934;
	struct i2c_device* parent = (void*)pac->power_device.device.parent;
	const unsigned char cmd[] = {PAC1934_REG_NEG_PWR_ADDR, value ? 0xF0 : 0x00};

	if (parent->i2c_transfer(parent, pac->addr, cmd, sizeof(cmd), NULL, 0)) {
		return -1;
	}

	pac->bipolar = value;

	return 0;
}

int pac1934_write_no_skip(void* pac1934, int value)
{
	struct pac1934* pac = pac1934;
	struct i2c_device* parent = (void*)pac->power_device.device.parent;
	const unsigned char cmd[] = {PAC1934_REG_CHANNEL_DIS_AND_SMBUS_ADDR, value ? 0x02 : 0x00};

	if (parent->i2c_transfer(parent, pac->addr, cmd, sizeof(cmd), NULL, 0)) {
		return -1;
	}

	pac->no_skip = value;

	return 0;
}

int pac1934_snapshot(void* pac1934)
{
	struct pac1934* pac = pac1934;
	struct i2c_device* parent = (void*)pac->power_device.device.parent;
	const unsigned char refresh = 0;

	return parent->i2c_transfer(parent, pac->addr, &refresh, 1, NULL, 0);
}

double pac1934_reg2current(unsigned int reg, unsigned char complement)
{
	if (complement) { /* 2 complement representing values between -100 mV and 100 mV */
		if (reg >= 32768) {
			return ((double)reg - 65536) / 32768 * 100000;
		}
		else {
			return ((double)reg) / 32768 * 100000;
		}
	}
	else
		return ((double)reg) / 65536 * 100000;
}

int pac1934_get_data(void* pac1934, struct pac193x_reg_data* pac_reg)
{
	struct pac1934* pac = pac1934;
	struct i2c_device* parent = (void*)pac->power_device.device.parent;
	const unsigned char reg = pac->hwfilter ? PAC1934_REG_VBUS1_AVG_ADDR :
						PAC1934_REG_VBUS1_ADDR;
	/* Four VBUS registers followed by four VSENSE registers, MSB first. */
	unsigned char data[4 * MAX_PAC193X_CHANNELS];
	int status = parent->i2c_transfer(parent, pac->addr, &reg, 1, data, sizeof(data));

	if (status) {
		return status;
	}
	for (int i = 0; i < MAX_PAC193X_CHANNELS; i++) {
		int v = 2 * i;
		int s = v + 2 * MAX_PAC193X_CHANNELS;

		/* Vsource = 32V * VBUS / 2^16 for unipolar VBUS measurements. */
		pac_reg->vbus[i] = ((data[v] << 8) | data[v + 1]) * (32.0 / 65536.0);
		pac_reg->vsense[i] = pac1934_reg2current((data[s] << 8) | data[s + 1], pac->bipolar);
	}

	return 0;
}

////////////////////////PCA6408A//////////////////////////////////

struct gpio_expander_chip {
	unsigned char input_reg;
	unsigned char output_reg;
	unsigned char config_reg;
	unsigned int flags;
};

enum gpio_expander_flags {
	GPIO_EXP_PORT_OFFSET		= 1 << 0,
	GPIO_EXP_NO_CONFIG		= 1 << 1,
	GPIO_EXP_OD_READS_DIR		= 1 << 2,
	GPIO_EXP_OD_OUTPUT_CFG		= 1 << 3,
	GPIO_EXP_DIR_INVERT		= 1 << 4,
	GPIO_EXP_WRITE_9555		= 1 << 5,
	GPIO_EXP_WRITE_ADP		= 1 << 6,
	GPIO_EXP_DIR_9555		= 1 << 7,
	GPIO_EXP_OUTPUT_UNMASKED	= 1 << 8,
	GPIO_EXP_INIT_DIRECTION		= 1 << 9,
};

static const struct gpio_expander_chip pca6408a_chip = {
	0x00, 0x01, 0x03,
	GPIO_EXP_OD_READS_DIR | GPIO_EXP_OD_OUTPUT_CFG | GPIO_EXP_DIR_INVERT,
};

static const struct gpio_expander_chip pca6416a_chip = {
	0x00, 0x02, 0x06,
	GPIO_EXP_PORT_OFFSET | GPIO_EXP_OD_READS_DIR |
	GPIO_EXP_OD_OUTPUT_CFG | GPIO_EXP_DIR_INVERT,
};

static const struct gpio_expander_chip pcal9555a_chip = {
	0x00, 0x02, 0x06,
	GPIO_EXP_PORT_OFFSET | GPIO_EXP_WRITE_9555 |
	GPIO_EXP_DIR_9555 | GPIO_EXP_OUTPUT_UNMASKED,
};

static const struct gpio_expander_chip pcal6524h_chip = {
	0x00, 0x04, 0x0c,
	GPIO_EXP_PORT_OFFSET | GPIO_EXP_OD_READS_DIR |
	GPIO_EXP_OD_OUTPUT_CFG | GPIO_EXP_DIR_INVERT,
};

static const struct gpio_expander_chip adp5585_chip = {
	0x23, 0x23, 0x27,
	GPIO_EXP_PORT_OFFSET | GPIO_EXP_WRITE_ADP |
	GPIO_EXP_OD_OUTPUT_CFG | GPIO_EXP_INIT_DIRECTION,
};

static const struct gpio_expander_chip pca9670_chip = {
	0x00, 0x00, 0x00, GPIO_EXP_NO_CONFIG,
};

static unsigned char gpio_expander_reg(const struct gpio_expander *exp,
				       unsigned char base)
{
	if (exp->chip->flags & GPIO_EXP_PORT_OFFSET)
		return (unsigned char)(base + exp->port);
	return base;
}

static int gpio_expander_read_reg(struct i2c_device *parent, int addr,
				  unsigned char reg, unsigned char *value)
{
	int status;

	if (parent->i2c_transfer)
		return parent->i2c_transfer(parent, addr, &reg, 1, value, 1);
	status = parent->i2c_start(parent);
	if (!status)
		status = parent->i2c_write(parent, (unsigned char)(addr << 1), I2C_TYPE_GPIO);
	if (!status)
		status = parent->i2c_write(parent, reg, I2C_TYPE_GPIO);
	if (!status)
		status = parent->i2c_start(parent);
	if (!status)
		status = parent->i2c_write(parent, (unsigned char)((addr << 1) | 1), I2C_TYPE_GPIO);
	if (!status)
		status = parent->i2c_read(parent, value, 1, I2C_TYPE_GPIO);
	return i2c_finish(parent, status);
}

static int gpio_expander_write_reg(struct i2c_device *parent, int addr,
				   unsigned char reg, unsigned char value)
{
	const unsigned char cmd[] = {reg, value};
	int status;

	if (parent->i2c_transfer)
		return parent->i2c_transfer(parent, addr, cmd, sizeof(cmd), NULL, 0);
	status = parent->i2c_start(parent);
	if (!status)
		status = parent->i2c_write(parent, (unsigned char)(addr << 1), I2C_TYPE_GPIO);
	if (!status)
		status = parent->i2c_write(parent, reg, I2C_TYPE_GPIO);
	if (!status)
		status = parent->i2c_write(parent, value, I2C_TYPE_GPIO);
	return i2c_finish(parent, status);
}

static int gpio_expander_read_direct(struct i2c_device *parent, int addr,
				     unsigned char *value)
{
	int status;

	if (parent->i2c_transfer)
		return parent->i2c_transfer(parent, addr, NULL, 0, value, 1);
	status = parent->i2c_start(parent);
	if (!status)
		status = parent->i2c_write(parent, (unsigned char)((addr << 1) | 1), I2C_TYPE_GPIO);
	if (!status)
		status = parent->i2c_read(parent, value, 1, I2C_TYPE_GPIO);
	return i2c_finish(parent, status);
}

static int gpio_expander_write_direct(struct i2c_device *parent, int addr,
				      unsigned char value)
{
	int status;

	if (parent->i2c_transfer)
		return parent->i2c_transfer(parent, addr, &value, 1, NULL, 0);
	status = parent->i2c_start(parent);
	if (!status)
		status = parent->i2c_write(parent, (unsigned char)(addr << 1), I2C_TYPE_GPIO);
	if (!status)
		status = parent->i2c_write(parent, value, I2C_TYPE_GPIO);
	return i2c_finish(parent, status);
}

static int gpio_expander_get_direction(struct gpio_expander *exp,
				       unsigned char *value)
{
	struct i2c_device *parent = (void*)exp->gpio_device.device.parent;
	int status;

	status = gpio_expander_read_reg(parent, exp->addr,
					gpio_expander_reg(exp, exp->chip->config_reg),
					value);
	if (status)
		return status;
	if ((exp->chip->flags & GPIO_EXP_DIR_INVERT) &&
	    exp->gpio_device.opendrain <= 0)
		*value = ~(*value);
	*value &= exp->gpio_device.pin_bitmask;
	return 0;
}

static int gpio_expander_set_direction(struct gpio_expander *exp,
				       unsigned char value)
{
	struct i2c_device *parent = (void*)exp->gpio_device.device.parent;
	unsigned char current;
	unsigned char mask = exp->gpio_device.pin_bitmask;
	int status;

	if (exp->chip->flags & GPIO_EXP_NO_CONFIG)
		return 0;
	status = gpio_expander_read_reg(parent, exp->addr,
					gpio_expander_reg(exp, exp->chip->config_reg),
					&current);
	if (status)
		return status;
	if (exp->chip->flags & GPIO_EXP_DIR_9555) {
		if (exp->gpio_device.opendrain <= 0)
			current = ~value & current;
		else
			current = value | current;
	} else {
		current = (value | (~mask)) & (current | mask);
	}
	return gpio_expander_write_reg(parent, exp->addr,
				       gpio_expander_reg(exp, exp->chip->config_reg),
				       current);
}

static int gpio_expander_set_output(struct gpio_expander *exp,
				    unsigned char value)
{
	struct i2c_device *parent = (void*)exp->gpio_device.device.parent;
	unsigned char current;
	unsigned char output;
	unsigned char mask = exp->gpio_device.pin_bitmask;
	int status;

	if (exp->chip->flags & GPIO_EXP_NO_CONFIG) {
		status = gpio_expander_read_direct(parent, exp->addr, &current);
		if (status)
			return status;
		output = (current & ~mask) | (value & mask);
		return gpio_expander_write_direct(parent, exp->addr, output);
	}
	status = gpio_expander_read_reg(parent, exp->addr,
					gpio_expander_reg(exp, exp->chip->output_reg),
					&current);
	if (status)
		return status;
	output = (current & ~mask) | (value & mask);
	return gpio_expander_write_reg(parent, exp->addr,
				       gpio_expander_reg(exp, exp->chip->output_reg),
				       output);
}

static int gpio_expander_get_output(void *gpio, unsigned char *current_output)
{
	struct gpio_expander *exp = gpio;
	struct i2c_device *parent = (void*)exp->gpio_device.device.parent;
	unsigned char reg;
	int status;

	if (exp->chip->flags & GPIO_EXP_NO_CONFIG) {
		status = gpio_expander_read_direct(parent, exp->addr, current_output);
	} else {
		reg = exp->chip->output_reg;
		if ((exp->chip->flags & GPIO_EXP_OD_OUTPUT_CFG) &&
		    exp->gpio_device.opendrain > 0)
			reg = exp->chip->config_reg;
		status = gpio_expander_read_reg(parent, exp->addr,
						gpio_expander_reg(exp, reg),
						current_output);
	}
	if (status)
		return status;
	if (!(exp->chip->flags & GPIO_EXP_OUTPUT_UNMASKED))
		*current_output &= exp->gpio_device.pin_bitmask;
	return 0;
}

static int gpio_expander_read(void *gpio, unsigned char *bit_value_buffer)
{
	struct gpio_expander *exp = gpio;
	struct i2c_device *parent = (void*)exp->gpio_device.device.parent;
	int status;

	if (exp->chip->flags & GPIO_EXP_NO_CONFIG) {
		status = gpio_expander_read_direct(parent, exp->addr, bit_value_buffer);
	} else if ((exp->chip->flags & GPIO_EXP_OD_READS_DIR) &&
		   exp->gpio_device.opendrain > 0) {
		return gpio_expander_get_direction(exp, bit_value_buffer);
	} else {
		status = gpio_expander_read_reg(parent, exp->addr,
						gpio_expander_reg(exp, exp->chip->input_reg),
						bit_value_buffer);
	}
	if (status)
		return status;
	*bit_value_buffer &= exp->gpio_device.pin_bitmask;
	return 0;
}

static int gpio_expander_write(void *gpio, unsigned char bit_value)
{
	struct gpio_expander *exp = gpio;
	unsigned char mask = exp->gpio_device.pin_bitmask;
	int status;

	if (exp->chip->flags & GPIO_EXP_NO_CONFIG)
		return gpio_expander_set_output(exp, bit_value);
	if (exp->chip->flags & GPIO_EXP_WRITE_9555) {
		status = gpio_expander_set_direction(exp, mask);
		if (status)
			return status;
		return gpio_expander_set_output(exp, bit_value);
	}
	if (exp->chip->flags & GPIO_EXP_WRITE_ADP) {
		if (exp->gpio_device.opendrain > 0)
			return gpio_expander_set_direction(exp, bit_value);
		return gpio_expander_set_output(exp, bit_value);
	}
	if (exp->gpio_device.opendrain > 0) {
		status = gpio_expander_set_output(exp, ~mask);
		if (status)
			return status;
		return gpio_expander_set_direction(exp, bit_value);
	}
	status = gpio_expander_set_direction(exp, ~mask);
	if (status)
		return status;
	return gpio_expander_set_output(exp, bit_value);
}

static int gpio_expander_toggle(void *gpio)
{
	struct gpio_expander *exp = gpio;
	struct i2c_device *parent = (void*)exp->gpio_device.device.parent;
	unsigned char current, mask = exp->gpio_device.pin_bitmask;
	unsigned char reg = exp->chip->output_reg;
	int status;

	if (exp->chip->flags & GPIO_EXP_NO_CONFIG) {
		status = gpio_expander_read_direct(parent, exp->addr, &current);
		if (status)
			return status;
		return gpio_expander_write_direct(parent, exp->addr, current ^ mask);
	}
	/* The open-drain latch stays low; toggle the output enable instead. */
	if ((exp->chip->flags & GPIO_EXP_OD_OUTPUT_CFG) && exp->gpio_device.opendrain > 0) {
		if (!(exp->chip->flags & GPIO_EXP_WRITE_ADP)) {
			status = gpio_expander_set_output(exp, 0);
			if (status)
				return status;
		}
		reg = exp->chip->config_reg;
	}
	reg = gpio_expander_reg(exp, reg);
	status = gpio_expander_read_reg(parent, exp->addr, reg, &current);
	if (status)
		return status;
	return gpio_expander_write_reg(parent, exp->addr, reg, current ^ mask);
}

static void *gpio_expander_create(char *chip_specification, void *parent,
				  const struct gpio_expander_chip *chip)
{
	struct gpio_expander *exp = calloc(1, sizeof(*exp));

	if (exp == NULL) {
		printf("malloc failed\n");
		return NULL;
	}
	exp->gpio_device.device.parent = parent;
	exp->gpio_device.gpio_read = gpio_expander_read;
	exp->gpio_device.gpio_write = gpio_expander_write;
	exp->gpio_device.gpio_toggle = gpio_expander_toggle;
	exp->gpio_device.gpio_get_output = gpio_expander_get_output;
	exp->gpio_device.pin_bitmask = extract_parameter_value(chip_specification, "pin_bitmask");
	exp->gpio_device.opendrain = extract_parameter_value(chip_specification, "opendrain");
	exp->gpio_device.active_level = extract_parameter_value(chip_specification, "active_level");
	exp->addr = extract_parameter_value(chip_specification, "addr");
	if (chip->flags & GPIO_EXP_PORT_OFFSET)
		exp->port = extract_parameter_value(chip_specification, "port");
	exp->chip = chip;

	if (chip->flags & GPIO_EXP_INIT_DIRECTION) {
		int status;

		if (exp->gpio_device.opendrain <= 0)
			status = gpio_expander_set_direction(exp, exp->gpio_device.pin_bitmask);
		else
			status = gpio_expander_set_output(exp, ~exp->gpio_device.pin_bitmask);
		if (status) {
			free(exp);
			return NULL;
		}
	}
	return exp;
}

void* pca6408a_create(char* chip_specification, void* parent)
{
	return gpio_expander_create(chip_specification, parent, &pca6408a_chip);
}

void* pca6416a_create(char* chip_specification, void* parent)
{
	return gpio_expander_create(chip_specification, parent, &pca6416a_chip);
}

void* pcal9555a_create(char* chip_specification, void* parent)
{
	return gpio_expander_create(chip_specification, parent, &pcal9555a_chip);
}

void* pcal6524h_create(char* chip_specification, void* parent)
{
	return gpio_expander_create(chip_specification, parent, &pcal6524h_chip);
}

void* adp5585_create(char* chip_specification, void* parent)
{
	return gpio_expander_create(chip_specification, parent, &adp5585_chip);
}

void* pca9670_create(char* chip_specification, void* parent)
{
	return gpio_expander_create(chip_specification, parent, &pca9670_chip);
}
