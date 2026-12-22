// SPDX-License-Identifier: BSD-3-Clause
#include <assert.h>
#include <unistd.h>

/* Stub the FTDI transport used by the transaction driver. */
#define ft_write test_i2c_ft_write
#define ft_read test_i2c_ft_read
#define ft_clear_buffer test_i2c_ft_clear_buffer
#define ft_init test_ft_init
#define ft_open_channel test_ft_open_channel
#define ft_open_channel_by_id test_ft_open_channel_by_id
#define ft_close test_ft_close
#define ft_set_bitmode test_ft_set_bitmode
#define ft_read_pins test_ft_read_pins
#define msleep test_i2c_msleep
#include "../chip.c"
#undef ft_write
#undef ft_read
#undef ft_clear_buffer
#undef ft_init
#undef ft_open_channel
#undef ft_open_channel_by_id
#undef ft_close
#undef ft_set_bitmode
#undef ft_read_pins
#undef msleep

enum { PAC_ADDR = 0x10, PIN_DIRECTIONS = 0xa0, PIN_VALUES = 0x80, RETRIED = -1 };
static const unsigned char sample[] = {
	0x10, 0x01, 0x20, 0x02, 0x30, 0x03, 0x40, 0x04, /* VBUS   */
	0x20, 0x05, 0x40, 0x0a, 0x60, 0x0f, 0x80, 0x14, /* VSENSE */
};
static struct ftdi_info mock_ftdi;
static int opens, closes, fail_open;
static int sleep_ms;
static struct {
	int enabled, bitmode_status, pins_status, short_write, writes, reads;
	unsigned char last_write;
} control;

void test_i2c_msleep(int duration)
{
	sleep_ms += duration;
}

int test_ft_set_bitmode(struct ftdi_info *fi, int mask, int mode)
{
	assert(fi == &mock_ftdi && control.enabled);
	assert((mask == 0xff && mode == BM_BITBANG) ||
	       (mask == 0 && (mode == BM_RESET || mode == BM_MPSSE)));
	return control.bitmode_status;
}

int test_ft_read_pins(struct ftdi_info *fi, unsigned char *pins)
{
	assert(fi == &mock_ftdi && control.enabled);
	control.reads++;
	if (control.pins_status)
		return control.pins_status;
	*pins = 0xa0;
	return 0;
}

int test_ft_init(struct ftdi_info *fi)
{
	assert(!fi->isinit);
	return 0;
}

int test_ft_open_channel_by_id(struct ftdi_info *fi, int channel, const char *id)
{
	assert(!fi->isinit && channel >= 1 && channel <= 4);
	assert(strcmp(id, GV_LOCATION_ID) == 0);
	opens++;
	if (fail_open)
		return -1;
	fi->isinit = 1;
	strcpy(fi->location_id, id[0] ? id : "1-2.3");
	return 0;
}

int test_ft_open_channel(struct ftdi_info *fi, int channel)
{
	return test_ft_open_channel_by_id(fi, channel, "");
}

int test_ft_close(struct ftdi_info *fi)
{
	assert(fi->isinit);
	closes++;
	fi->isinit = 0;
	fi->location_id[0] = '\0';
	return 0;
}

static void test_channel_ownership(void)
{
	struct ftdi_info *channel_a, *channel_b;

	strcpy(GV_LOCATION_ID, "1-2.1");
	channel_b = ft4232h_open(1);
	assert(channel_b && opens == 1 && closes == 0);
	assert(ft4232h_open(1) == channel_b && opens == 1);
	ft4232h_i2c_remove_all(0);
	assert(closes == 0);

	/* A new board must not inherit any handles, even if it uses channel A. */
	strcpy(GV_LOCATION_ID, "1-2.2");
	assert(ft4232h_open(0) && opens == 2 && closes == 1);
	assert(!channel_b->isinit);
	assert(ft4232h_open(1) == channel_b && opens == 3 && closes == 1);
	GV_LOCATION_ID[0] = '\0';
	assert(ft4232h_open(0) && opens == 4 && closes == 3);
	assert(strcmp(GV_LOCATION_ID, "1-2.3") == 0);
	ft4232h_i2c_remove_all(1);
	assert(closes == 4);

	fail_open = 1;
	assert(ft4232h_open(1) == NULL);
	assert(!channel_b->isinit);
	fail_open = 0;
	assert(ft4232h_open(1) == channel_b);
	ft4232h_i2c_remove_all(1);
	assert(closes == 5);

	channel_a = ft4232h_open(0);
	assert(channel_a && ft4232h_open(1) == channel_b);
	ft4232h_i2c_remove_all(0);
	assert(!channel_a->isinit && channel_b->isinit);
	ft4232h_i2c_remove_all(1);
	assert(!channel_b->isinit);
	GV_LOCATION_ID[0] = '\0';
}

static void test_sensor_device_headers(void)
{
	struct ptc_device *ptc = ptc_revA_create("ptc_revA{addr=0x57}", NULL);
	struct temp_device *temp;
	FILE *output = tmpfile();
	int saved_stdout = dup(STDOUT_FILENO);

	/* The monitor may recreate this device on every sample. */
	assert(output && saved_stdout >= 0 && fflush(stdout) == 0);
	assert(dup2(fileno(output), STDOUT_FILENO) == STDOUT_FILENO);
	temp = pct2075_create("pct2075{addr=0x48}", NULL);
	assert(fflush(stdout) == 0);
	assert(dup2(saved_stdout, STDOUT_FILENO) == STDOUT_FILENO);
	assert(close(saved_stdout) == 0);
	assert(fseek(output, 0, SEEK_END) == 0 && ftell(output) == 0);
	assert(fclose(output) == 0);

	assert(ptc && !ptc->device.parent && !ptc->device.child && !ptc->device.free);
	assert(temp && !temp->device.parent && !temp->device.child && !temp->device.free);
	free_device_linkedlist_backward(&ptc->device);
	free_device_linkedlist_forward(&temp->device);
}

struct mock_pct2075_bus {
	struct i2c_device device;
	unsigned char conf;
	int calls, fail_at;
};

static int mock_pct2075_transfer(void *bus, int addr, const unsigned char *tx,
				 int tx_len, unsigned char *rx, int rx_len)
{
	struct mock_pct2075_bus *mock = bus;

	assert(addr == 0x48 && tx[0] == 0x01);
	if (++mock->calls == mock->fail_at)
		return -1;
	if (rx_len) {
		assert(tx_len == 1 && rx_len == 1);
		*rx = mock->conf;
	} else {
		assert(tx_len == 2);
		mock->conf = tx[1];
	}
	return 0;
}

static void test_pct2075_shutdown(void)
{
	struct mock_pct2075_bus bus = {.device.i2c_transfer = mock_pct2075_transfer, .conf = 0x1d};
	struct temp_device *temp = pct2075_create("pct2075{addr=0x48}", &bus.device);

	assert(temp);
	sleep_ms = 0;
	for (int fail_at = 1; fail_at <= 2; fail_at++) {
		bus.calls = 0;
		bus.fail_at = fail_at;
		assert(temp->temp_enable(temp, 1) == -1);
		assert(bus.calls == fail_at && bus.conf == 0x1d && !sleep_ms);
	}
	bus.calls = bus.fail_at = 0;
	assert(!temp->temp_enable(temp, 1));
	assert(bus.calls == 2 && bus.conf == 0x1c && sleep_ms == 100);
	assert(!temp->temp_enable(temp, 1));
	assert(bus.calls == 3 && bus.conf == 0x1c && sleep_ms == 100);
	assert(!temp->temp_enable(temp, 0));
	assert(bus.calls == 5 && bus.conf == 0x1d && sleep_ms == 100);
	free(temp);
}

static struct {
	unsigned char commands[1024], reply[3 + sizeof(sample) + 1];
	int command_len, reply_len, consumed;
	int writes, reads, purges;
	int read_limit, empty_read, short_write_at, read_status, clear_status;
} mock;

int test_i2c_ft_write(struct ftdi_info *ftdi, unsigned char *data, int size)
{
	assert(ftdi == &mock_ftdi && size > 0 && size <= (int)sizeof(mock.commands));
	if (control.enabled) {
		control.writes++;
		control.last_write = data[0];
		return size - control.short_write;
	}
	mock.writes++;
	mock.command_len = size;
	memcpy(mock.commands, data, size);
	return size - (mock.writes == mock.short_write_at);
}

int test_i2c_ft_read(struct ftdi_info *ftdi, unsigned char *data, int size)
{
	int count = mock.reply_len - mock.consumed;

	mock.reads++;
	assert(ftdi == &mock_ftdi && mock.writes > 0 && mock.reads <= 32 && size > 0);
	if (mock.read_status)
		return mock.read_status;
	if (mock.reads == mock.empty_read)
		return 0;
	if (count > size)
		count = size;
	if (mock.read_limit && count > mock.read_limit)
		count = mock.read_limit;
	memcpy(data, mock.reply + mock.consumed, count);
	mock.consumed += count;
	return count;
}

int test_i2c_ft_clear_buffer(struct ftdi_info *ftdi)
{
	assert(ftdi == &mock_ftdi);
	mock.purges++;
	if (mock.clear_status)
		return mock.clear_status;
	mock.reply_len = mock.consumed;
	return 0;
}

static void test_pin_and_init_errors(void)
{
	struct ft4232h_gpio gpio = {.ftdi_info = &mock_ftdi};
	struct ft4232h bus = {.ftdi_info = &mock_ftdi};
	unsigned char data = 0xff;

	gpio.gpio_device.pin_bitmask = 0x05;
	control.enabled = 1;
	control.bitmode_status = 4; /* D2XX errors are positive. */
	assert(ft4232h_gpio_write(&gpio, 0xff) < 0 && !control.reads && !control.writes);
	assert(ft4232h_i2c_init(&bus) < 0 && !control.writes);
	control.bitmode_status = 0;
	control.pins_status = -1;
	assert(ft4232h_gpio_write(&gpio, 0xff) < 0 && !control.writes);
	assert(ft4232h_gpio_read(&gpio, &data) < 0 && data == 0xff);
	control.pins_status = 0;
	control.short_write = 1;
	assert(ft4232h_gpio_write(&gpio, 0xff) < 0 && control.writes == 1);
	assert(ft4232h_i2c_init(&bus) < 0 && control.writes == 2);
	control.short_write = 0;
	assert(ft4232h_gpio_write(&gpio, 0xff) == 0 && control.last_write == 0xa5);
	assert(ft4232h_gpio_read(&gpio, &data) == 0 && data == 0);
	control.enabled = 0;
}

static void prepare_io(int acks, int data_len)
{
	memset(&mock, 0, sizeof(mock));
	memset(mock.reply, 0x80, acks); /* Only the low bit carries slave ACK/NACK. */
	if (data_len)
		memcpy(mock.reply + acks, sample, data_len);
	mock.reply_len = acks + data_len + 1;
	mock.reply[mock.reply_len - 1] = 0xa5; /* Post-STOP pin sample, not an ACK. */
}

static void expect_io(int reads, int purges)
{
	assert(mock.writes == 1 && mock.purges == purges);
	assert(reads == RETRIED ? mock.reads > 1 : mock.reads == reads);
	assert(mock.consumed == mock.reply_len);
}

static void expect_byte(int *pos, unsigned char value)
{
	assert(*pos < mock.command_len && mock.commands[*pos] == value);
	++*pos;
}

static void expect_pins(int *pos, int value, int direction)
{
	/* Check the bus state and extra GPIO masks without fixing hold lengths. */
	value |= PIN_VALUES;
	do {
		expect_byte(pos, MPSSE_CMD_SET_DATA_BITS_LOWBYTE);
		expect_byte(pos, value);
		expect_byte(pos, direction | PIN_DIRECTIONS);
	} while (*pos + 1 < mock.command_len && mock.commands[*pos] == MPSSE_CMD_SET_DATA_BITS_LOWBYTE &&
		 mock.commands[*pos + 1] == value);
}

static void expect_start(int *pos)
{
	expect_pins(pos, VALUE_SCLHIGH_SDAHIGH, DIRECTION_SCLOUT_SDAOUT);
	expect_pins(pos, VALUE_SCLHIGH_SDALOW, DIRECTION_SCLOUT_SDAOUT);
}

static void expect_write_byte(int *pos, unsigned char data)
{
	expect_pins(pos, VALUE_SCLLOW_SDALOW, DIRECTION_SCLOUT_SDAOUT);
	expect_byte(pos, MPSSE_CMD_DATA_OUT_BITS_NEG_EDGE);
	expect_byte(pos, DATA_SIZE_8BITS);
	expect_byte(pos, data);
	expect_pins(pos, VALUE_SCLLOW_SDALOW, DIRECTION_SCLOUT_SDAIN);
	expect_byte(pos, MPSSE_CMD_DATA_IN_BITS_POS_EDGE);
	expect_byte(pos, DATA_SIZE_1BIT);
	expect_pins(pos, VALUE_SCLLOW_SDAHIGH, DIRECTION_SCLOUT_SDAOUT);
}

static void expect_transfer(int addr, const unsigned char *tx, int tx_len, int read_len, int reads)
{
	int pos = 0;

	expect_start(&pos);
	if (tx_len) {
		expect_write_byte(&pos, addr << 1);
		for (int index = 0; index < tx_len; index++)
			expect_write_byte(&pos, tx[index]);
	}
	if (read_len) {
		if (tx_len)
			expect_start(&pos);
		expect_write_byte(&pos, (addr << 1) | 1);
		for (int i = 0; i < read_len; i++) {
			expect_pins(&pos, VALUE_SCLLOW_SDALOW, DIRECTION_SCLOUT_SDAIN);
			expect_byte(&pos, MPSSE_CMD_DATA_IN_BITS_POS_EDGE);
			expect_byte(&pos, DATA_SIZE_8BITS);
			expect_pins(&pos, VALUE_SCLLOW_SDALOW, DIRECTION_SCLOUT_SDAOUT);
			expect_byte(&pos, MPSSE_CMD_DATA_OUT_BITS_NEG_EDGE);
			expect_byte(&pos, DATA_SIZE_1BIT);
			assert(pos < mock.command_len);
			assert((mock.commands[pos] >> 7) == (i == read_len - 1));
			pos++;
		}
	}
	expect_pins(&pos, VALUE_SCLLOW_SDALOW, DIRECTION_SCLOUT_SDAOUT);
	expect_pins(&pos, VALUE_SCLHIGH_SDALOW, DIRECTION_SCLOUT_SDAOUT);
	expect_pins(&pos, VALUE_SCLHIGH_SDAHIGH, DIRECTION_SCLOUT_SDAOUT);
	expect_byte(&pos, MPSSE_CMD_GET_DATA_BITS_LOWBYTE);
	expect_byte(&pos, MPSSE_CMD_SEND_IMMEDIATE);
	assert(pos == mock.command_len);
	expect_io(reads, 0);
}

static void expect_frame(int addr, unsigned char reg, int read_len, int reads)
{
	expect_transfer(addr, &reg, 1, read_len, reads);
}

static void expect_pac_block(struct pac1934 *pac, int reg, int reads)
{
	struct pac193x_reg_data data = {0};

	assert(pac->power_device.power_get_data(pac, &data) == 0);
	expect_frame(PAC_ADDR, reg, sizeof(sample), reads);
	for (int i = 0; i < 4; i++) {
		assert(data.vbus[i] == (i + 1) * (0x1001 * (32.0 / 65536.0)));
		assert(data.vsense[i] == (i + 1) * (0x2005 * (100000.0 / 65536.0)));
	}
}

static void expect_rejected_block(struct ft4232h *bus)
{
	const unsigned char reg = 0x07;
	unsigned char data[sizeof(sample)];

	memset(data, 0xff, sizeof(data));
	assert(ft4232h_i2c_transfer(bus, PAC_ADDR, &reg, 1, data, sizeof(data)) < 0);
	for (size_t i = 0; i < sizeof(data); i++)
		assert(data[i] == 0xff);
}

static void test_muxes(struct i2c_device *bus)
{
	void *(*const create[])(char *, void *) = {pca9548_create, pca9847_create};
	const unsigned char select[] = {0x20, 0x0d}, reg = 0x07;
	unsigned char data[sizeof(sample)];

	for (size_t i = 0; i < sizeof(select); i++) {
		prepare_io(2, 0);
		struct i2c_mux *mux = create[i]("mux{addr=0x70;channel=5}", bus);
		assert(mux != NULL);
		expect_frame(0x70, select[i], 0, 1); /* Select with its own STOP. */

		prepare_io(3, sizeof(sample));
		assert(mux->i2c_device.i2c_transfer(mux, PAC_ADDR, &reg, 1, data, sizeof(data)) == 0);
		expect_frame(PAC_ADDR, reg, sizeof(sample), 1);
		assert(memcmp(data, sample, sizeof(data)) == 0);
		free(mux);
	}
}

static void test_at24_transport(struct i2c_device *bus)
{
	static const struct {
		int short_write_at, no_reply, read_status, clear_status, result;
	} cases[] = {
		{.result = AT24_EEPROM_ADDRESS_NACK},
		{.short_write_at = 1, .result = -1}, /* START */
		{.short_write_at = 2, .result = -1}, /* Initial address */
		{.short_write_at = 3, .result = -1}, /* STOP after an observed NACK */
		{.no_reply = 1, .result = -1},
		{.read_status = -7, .result = -1},
		{.clear_status = -3, .result = -1}, /* NACK followed by USB purge failure */
	};
	struct at24cxx *at24 = at24cxx_create("at24cxx{addr=0x50;type=0}", bus);
	unsigned char data = 0xa5;

	assert(at24);
	for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
		memset(&mock, 0, sizeof(mock));
		mock.reply[0] = 0x81;
		mock.reply_len = !cases[i].no_reply;
		mock.short_write_at = cases[i].short_write_at;
		mock.read_status = cases[i].read_status;
		mock.clear_status = cases[i].clear_status;
		assert(at24cxx_read(at24, &data, 0, sizeof(data), NULL) == cases[i].result);
		assert(data == 0xa5 && mock.command_len == MPSSE_STOP_SIZE);
		assert(mock.writes == (mock.short_write_at == 1 ? 2 : 3));
	}
	memset(&mock, 0, sizeof(mock));
	mock.reply[0] = 0x80; /* Only the low bit carries the ACK. */
	mock.reply_len = 1;
	assert(at24cxx_check_board(at24) == 0 && mock.writes == 3 && mock.purges == 1);
	free(at24);
}

static struct {
	int steps, fail_at, stops, stop_status, reads, writes, write_status;
} at24_io;
static int legacy_type = I2C_TYPE_AT24;

static int at24_start(void *bus)
{
	(void)bus;
	return ++at24_io.steps == at24_io.fail_at ? -1 : 0;
}

static int at24_stop(void *bus)
{
	(void)bus;
	at24_io.stops++;
	return at24_io.stop_status;
}

static int at24_write(void *bus, unsigned char data, int type)
{
	(void)data;
	assert(type == legacy_type);
	at24_io.writes++;
	return at24_start(bus) ? (at24_io.write_status ? at24_io.write_status : -1) : 0;
}

static int at24_read(void *bus, unsigned char *data, int nack, int type)
{
	int status = at24_start(bus);

	assert(type == legacy_type && nack == (legacy_type == I2C_TYPE_GPIO || at24_io.reads != 0));
	at24_io.reads++;
	if (!status)
		*data = 0x55;
	return status;
}

static void test_at24_errors(void)
{
	struct i2c_device bus = {
		.i2c_start = at24_start, .i2c_stop = at24_stop,
		.i2c_write = at24_write, .i2c_read = at24_read,
	};
	struct at24cxx *at24 = at24cxx_create("at24cxx{addr=0x50;type=0}", &bus);
	const int late_nack_steps[] = {3, 5}; /* Word address and repeated START read address. */
	unsigned char data[2] = {0};

	assert(at24);
	/* Every failure, including a failed repeated START, still ends in STOP. */
	for (int i = 1; i <= 7; i++) {
		memset(&at24_io, 0, sizeof(at24_io));
		at24_io.fail_at = i;
		assert(at24cxx_read(at24, data, 0, sizeof(data), NULL) == -1);
		assert(at24_io.steps == i && at24_io.stops == 1);
	}
	for (size_t i = 0; i < sizeof(late_nack_steps) / sizeof(late_nack_steps[0]); i++) {
		memset(&at24_io, 0, sizeof(at24_io));
		at24_io.fail_at = late_nack_steps[i];
		at24_io.write_status = I2C_NACK;
		assert(at24cxx_read(at24, data, 0, sizeof(data), NULL) == I2C_NACK);
		assert(at24_io.steps == late_nack_steps[i] && at24_io.stops == 1);
	}
	memset(&at24_io, 0, sizeof(at24_io));
	at24_io.fail_at = 2;
	at24_io.write_status = I2C_NACK;
	assert(at24cxx_write(at24, data, 0, sizeof(data), NULL) == AT24_EEPROM_ADDRESS_NACK);
	assert(at24_io.steps == 2 && at24_io.stops == 1 && at24_io.writes == 1);
	memset(&at24_io, 0, sizeof(at24_io));
	at24_io.fail_at = 4; /* First data byte. Do not start a later page. */
	assert(at24cxx_write(at24, data, 7, sizeof(data), NULL) == -1);
	assert(at24_io.steps == 4 && at24_io.stops == 1 && at24_io.writes == 3);
	memset(&at24_io, 0, sizeof(at24_io));
	at24_io.fail_at = 4;
	at24_io.write_status = I2C_NACK;
	at24_io.stop_status = -7;
	assert(at24cxx_write(at24, data, 7, sizeof(data), NULL) == -7);
	assert(at24_io.steps == 4 && at24_io.stops == 1 && at24_io.writes == 3);
	memset(&at24_io, 0, sizeof(at24_io));
	at24_io.stop_status = -1;
	assert(at24cxx_write(at24, data, 7, sizeof(data), NULL) < 0);
	assert(at24_io.stops == 1);
	memset(&at24_io, 0, sizeof(at24_io));
	assert(at24cxx_write(at24, data, 255, sizeof(data), NULL) < 0);
	assert(at24_io.steps == 0 && at24_io.stops == 0);
	assert(at24cxx_write(at24, data, 7, sizeof(data), NULL) == 0);
	assert(at24_io.stops == 2 && at24_io.writes == 6);
	free(at24);
}

static void test_expander_batch(struct i2c_device *bus)
{
	const unsigned char cmd[] = {0x07, 0x95};
	unsigned char data;

	for (int nack = -1; nack < 3; nack++) {
		prepare_io(3, 1);
		if (nack >= 0)
			mock.reply[nack] |= 1;
		data = 0xff;
		assert(gpio_expander_read_reg(bus, 0x20, cmd[0], &data) == (nack < 0 ? 0 : I2C_NACK));
		assert(data == (nack < 0 ? sample[0] : 0xff));
		expect_frame(0x20, cmd[0], 1, 1);
	}
	prepare_io(3, 1);
	mock.reply_len--;
	assert(gpio_expander_read_reg(bus, 0x20, cmd[0], &data) == -1 && data == 0xff);
	expect_io(RETRIED, 1);

	prepare_io(3, 0);
	assert(!gpio_expander_write_reg(bus, 0x20, cmd[0], cmd[1]));
	expect_transfer(0x20, cmd, sizeof(cmd), 0, 1);
	prepare_io(3, 0);
	mock.reply[2] |= 1;
	assert(gpio_expander_write_reg(bus, 0x20, cmd[0], cmd[1]) == I2C_NACK);
	expect_transfer(0x20, cmd, sizeof(cmd), 0, 1);

	prepare_io(1, 1);
	assert(!gpio_expander_read_direct(bus, 0x24, &data) && data == sample[0]);
	expect_transfer(0x24, NULL, 0, 1, 1);
	prepare_io(2, 0);
	assert(!gpio_expander_write_direct(bus, 0x24, cmd[1]));
	expect_frame(0x24, cmd[1], 0, 1);
}

static void test_expander_errors(void)
{
	struct i2c_device bus = {
		.i2c_start = at24_start, .i2c_stop = at24_stop,
		.i2c_write = at24_write, .i2c_read = at24_read,
	};
	unsigned char data = 0;

	legacy_type = I2C_TYPE_GPIO;
	for (int i = 1; i <= 6; i++) {
		memset(&at24_io, 0, sizeof(at24_io));
		at24_io.fail_at = i;
		assert(gpio_expander_read_reg(&bus, 0x20, 1, &data) < 0);
		assert(at24_io.steps == i && at24_io.stops == 1);
	}
	memset(&at24_io, 0, sizeof(at24_io));
	at24_io.fail_at = 3;
	assert(gpio_expander_write_reg(&bus, 0x20, 1, data) < 0);
	assert(at24_io.steps == 3 && at24_io.stops == 1);
	memset(&at24_io, 0, sizeof(at24_io));
	at24_io.fail_at = 2;
	at24_io.write_status = I2C_NACK;
	assert(gpio_expander_write_reg(&bus, 0x20, 1, data) == I2C_NACK);
	assert(at24_io.steps == 2 && at24_io.stops == 1);
	legacy_type = I2C_TYPE_AT24;
}

struct gpio_expander_mock {
	struct i2c_device device;
	unsigned char registers[256], reg;
	int bytes, reading, stops, read_status, write_status;
};

static int gpio_expander_mock_start(void *bus)
{
	struct gpio_expander_mock *mock = bus;

	mock->bytes = 0;
	return 0;
}

static int gpio_expander_mock_stop(void *bus)
{
	struct gpio_expander_mock *mock = bus;

	mock->stops++;
	return 0;
}

static int gpio_expander_mock_write(void *bus, unsigned char data, int type)
{
	struct gpio_expander_mock *mock = bus;

	assert(type == I2C_TYPE_GPIO);
	if (mock->bytes == 0) {
		assert((data >> 1) == 0x34);
		mock->reading = data & 1;
	} else if (mock->bytes == 1) {
		assert(!mock->reading);
		mock->reg = data;
	} else {
		assert(mock->bytes == 2 && !mock->reading);
		if (mock->write_status)
			return mock->write_status;
		mock->registers[mock->reg] = data;
	}
	mock->bytes++;
	return 0;
}

static int gpio_expander_mock_read(void *bus, unsigned char *data, int nack, int type)
{
	struct gpio_expander_mock *mock = bus;

	assert(type == I2C_TYPE_GPIO && nack == 1 && mock->bytes == 1 && mock->reading);
	if (mock->read_status)
		return mock->read_status;
	*data = mock->registers[mock->reg];
	return 0;
}

static void test_adp5585_toggle(void)
{
	enum { OUT_B = 0x24, DIR_B = 0x28 };
	struct gpio_expander_mock fake = {
		.device = {
			.i2c_start = gpio_expander_mock_start, .i2c_stop = gpio_expander_mock_stop,
			.i2c_write = gpio_expander_mock_write, .i2c_read = gpio_expander_mock_read,
		},
		.registers = {[OUT_B] = 0x1f, [DIR_B] = 0x11},
	};
	struct gpio_device *gpio = adp5585_create("adp5585{addr=0x34;port=1;pin_bitmask=0x05;opendrain=1}",
						  &fake.device);

	assert(gpio && fake.registers[OUT_B] == 0x1a && fake.registers[DIR_B] == 0x11);
	/* Release pin bit 0 and drive bit 2 low, leaving all other pins alone. */
	assert(gpio->gpio_toggle(gpio) == 0);
	assert(fake.registers[OUT_B] == 0x1a && fake.registers[DIR_B] == 0x14);
	assert(gpio->gpio_toggle(gpio) == 0);
	assert(fake.registers[OUT_B] == 0x1a && fake.registers[DIR_B] == 0x11);

	fake.stops = 0;
	fake.read_status = -7;
	assert(gpio->gpio_toggle(gpio) == -7 && fake.stops == 1);
	assert(fake.registers[DIR_B] == 0x11 && fake.registers[OUT_B] == 0x1a);
	fake.read_status = 0;
	fake.write_status = I2C_NACK;
	assert(gpio->gpio_toggle(gpio) == I2C_NACK && fake.stops == 3);
	assert(fake.registers[DIR_B] == 0x11 && fake.registers[OUT_B] == 0x1a);
	free(gpio);

	/* Push-pull mode still toggles the output latch, not the direction. */
	fake.write_status = 0;
	gpio = adp5585_create("adp5585{addr=0x34;port=1;pin_bitmask=0x05;opendrain=0}", &fake.device);
	assert(gpio && gpio->gpio_toggle(gpio) == 0);
	assert(fake.registers[OUT_B] == 0x1f && fake.registers[DIR_B] == 0x15);
	free(gpio);
}

static void test_pca_open_drain_toggle(void)
{
	static const struct {
		const struct gpio_expander_chip *chip;
		unsigned char out, direction;
	} cases[] = {
		{&pca6408a_chip, 0x01, 0x03},
		{&pca6416a_chip, 0x03, 0x07},
		{&pcal6524h_chip, 0x05, 0x0d},
	};

	for (size_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index++) {
		struct gpio_expander_mock fake = {
			.device = {
				.i2c_start = gpio_expander_mock_start, .i2c_stop = gpio_expander_mock_stop,
				.i2c_write = gpio_expander_mock_write, .i2c_read = gpio_expander_mock_read,
			},
		};
		const unsigned char out = cases[index].out, direction = cases[index].direction;
		struct gpio_device *pin = gpio_expander_create("gpio{addr=0x34;port=1;pin_bitmask=0x05;opendrain=1}",
							       &fake.device, cases[index].chip);

		fake.registers[out] = 0xff;
		fake.registers[direction] = 0xa5;
		fake.write_status = I2C_NACK;
		assert(pin && pin->gpio_toggle(pin) == I2C_NACK);
		assert(fake.registers[out] == 0xff && fake.registers[direction] == 0xa5);
		fake.write_status = 0;
		assert(pin->gpio_toggle(pin) == 0);
		assert(fake.registers[out] == 0xfa && fake.registers[direction] == 0xa0);
		assert(pin->gpio_toggle(pin) == 0);
		assert(fake.registers[out] == 0xfa && fake.registers[direction] == 0xa5);
		pin->opendrain = 0;
		assert(pin->gpio_toggle(pin) == 0);
		assert(fake.registers[out] == 0xff && fake.registers[direction] == 0xa5);
		free(pin);
	}
}

void test_i2c_transactions(void)
{
	struct ft4232h bus = {
		.i2c_device.i2c_read = ft4232h_i2c_read,
		.i2c_device.i2c_write = ft4232h_i2c_write,
		.i2c_device.i2c_start = ft4232h_i2c_start,
		.i2c_device.i2c_stop = ft4232h_i2c_stop,
		.i2c_device.i2c_transfer = ft4232h_i2c_transfer,
		.ftdi_info = &mock_ftdi,
		.dir_bitmask = PIN_DIRECTIONS,
		.val_bitmask = PIN_VALUES,
	};
	struct pac1934 *pac = pac1934_create("pac1934{addr=0x10}", &bus.i2c_device);
	struct pac193x_reg_data data = {.vbus = {-1, -2, -3, -4}, .vsense = {-1, -2, -3, -4}};

	test_channel_ownership();
	test_sensor_device_headers();
	test_pct2075_shutdown();
	test_pin_and_init_errors();
	assert(pac != NULL);

	for (int nack = -1; nack < 2; nack++) {
		prepare_io(2, 0);
		if (nack >= 0)
			mock.reply[nack] |= 1;
		int status = pac->power_device.power_set_snapshot(pac);
		assert(nack >= 0 ? status < 0 : status == 0);
		expect_frame(PAC_ADDR, 0, 0, 1);
	}
	prepare_io(3, sizeof(sample));
	expect_pac_block(pac, 0x07, 1);
	pac->power_device.power_set_hwfilter(pac, 1);
	prepare_io(3, sizeof(sample));
	expect_pac_block(pac, 0x0f, 1);
	prepare_io(3, sizeof(sample));
	mock.read_limit = 7;
	mock.empty_read = 2; /* Status-only USB packet between response fragments. */
	expect_pac_block(pac, 0x0f, 4);

	for (int nack = 0; nack < 3; nack++) {
		prepare_io(3, sizeof(sample));
		mock.reply[nack] |= 1;
		expect_rejected_block(&bus);
		expect_io(1, 0); /* All data and the STOP sample are drained even on NACK. */
	}
	prepare_io(3, sizeof(sample));
	mock.reply_len--; /* Data alone is insufficient without the STOP sample. */
	expect_rejected_block(&bus);
	expect_io(RETRIED, 1);
	prepare_io(3, sizeof(sample));
	mock.short_write_at = 1;
	expect_rejected_block(&bus);
	expect_io(0, 1);

	prepare_io(3, sizeof(sample));
	mock.reply_len -= 3;
	assert(pac->power_device.power_get_data(pac, &data) < 0);
	for (int i = 0; i < 4; i++)
		assert(data.vbus[i] == -1 - i && data.vsense[i] == -1 - i);
	expect_io(RETRIED, 1);

	test_muxes(&bus.i2c_device);
	test_at24_transport(&bus.i2c_device);
	test_at24_errors();
	test_expander_batch(&bus.i2c_device);
	test_expander_errors();
	test_adp5585_toggle();
	test_pca_open_drain_toggle();
	free(pac);
}
