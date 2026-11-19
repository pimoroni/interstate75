#include <cstring>
#include <cmath>
#include <algorithm>
#include "hardware/clocks.h"
#include "hardware/irq.h"
#include "spwm.hpp"

#ifndef NO_QSTR
#include "spwm.pio.h"
#endif

namespace pimoroni {

static Hub75SPWM *active = nullptr;

static const uint16_t DP3364S_REGISTERS[Hub75SPWM::REGISTER_COUNT] = {
    0x020f, 0x033f, 0x043f, 0x0504, 0x0642, 0x0700, 0x08bf, 0x0960, 0x0abe, 0x0b8b,
    0x0c88, 0x0d12, 0x1100
};

static void frame_handler() {
    if(active) active->frame_irq();
}

static void dma_handler() {
    if(active) active->dma_irq();
}

static inline uint32_t txstall_mask(uint sm) {
    return 1u << (PIO_FDEBUG_TXSTALL_LSB + sm);
}

Hub75SPWM::Hub75SPWM(uint width, uint height, uint8_t *front_buffer, uint8_t *back_buffer, uint16_t *mux_table, float clk_mhz)
 : width(width), height(height), clk_mhz(clk_mhz), front_buffer(front_buffer), back_buffer(back_buffer), mux_table(mux_table) {
    scan = height / 2;
    x_len = width;
    row_bytes = 16 * x_len;
    frame_bytes = buffer_size(width, height);

    mux_count = mux_table_size(width, height);
    for(uint i = 0; i < mux_count - 1; i++) {
        mux_table[i] = pio_encode_set(pio_pins, (i + 1) % scan);
    }
    mux_table[mux_count - 1] = pio_encode_irq_set(false, 1);

    memset(front_buffer, 0, frame_bytes);
    memset(back_buffer, 0, frame_bytes);

    memcpy(registers, DP3364S_REGISTERS, sizeof(registers));
    registers[0] = 0x0200 | ((scan - 1) & 0xff);

    uint16_t gamma[256];
    for(uint i = 0; i < 256; i++) {
        gamma[i] = (uint16_t)roundf(MAX_LEVEL * powf(i / 255.0f, 2.2f));
    }
    for(uint i = 1; i < 256; i++) {
        if(gamma[i] <= gamma[i - 1]) gamma[i] = gamma[i - 1] + 1;
    }
    for(uint i = 0; i < 256; i++) {
        uint8_t bytes[16] = {0};
        for(uint bit = 0; bit < 16; bit++) {
            if(gamma[i] & (1u << bit)) bytes[15 - bit] = 1;
        }
        memcpy(level_patterns[i], bytes, sizeof(bytes));
    }
}

Hub75SPWM::~Hub75SPWM() {
    stop();
}

size_t Hub75SPWM::buffer_size(uint width, uint height) {
    return (size_t)width * height * 8;
}

uint Hub75SPWM::mux_table_size(uint width, uint height) {
    uint scan = height / 2;
    uint frame_clocks = width * (1 + 16 * scan);
    uint row = frame_clocks / ROW_CLOCKS + 1;
    while((row + 1) % scan != 0) row++;
    return row + 1;
}

void Hub75SPWM::configure_lat_pin(uint pin) {
    pio_sm_set_consecutive_pindirs(pio, sm_lat, pin, 1, true);
    pio_gpio_init(pio, pin);
    sm_config_set_out_pins(&lat_config, pin, 1);
    pio_sm_init(pio, sm_lat, lat_offset + spwm_clk_lat_offset_command, &lat_config);
    pio_sm_set_enabled(pio, sm_lat, true);
    lat_on_latch_pin = pin == PIN_LAT;
}

void Hub75SPWM::send_clocks(uint clocks, uint out_state) {
    if(!clocks) return;
    while(clocks--) {
        pio_sm_put_blocking(pio, sm_lat, out_state);
        pio->fdebug = txstall_mask(sm_lat);
    }
    while(!(pio->fdebug & txstall_mask(sm_lat))) {}
    if(out_state) {
        pio_sm_exec(pio, sm_lat, pio_encode_mov(pio_pins, pio_null));
    }
}

void Hub75SPWM::send_latches(uint latches) {
    if(!lat_on_latch_pin) configure_lat_pin(PIN_LAT);
    send_clocks(latches, 1);
}

void Hub75SPWM::send_oe(uint clocks) {
    if(lat_on_latch_pin) configure_lat_pin(PIN_OE);
    send_clocks(clocks, 1);
}

void Hub75SPWM::send_vsync() {
    if(!lat_on_latch_pin) configure_lat_pin(PIN_LAT);
    pio_sm_put_blocking(pio, sm_lat, 0);
    send_latches(3);
}

void Hub75SPWM::start_dclk() {
    pio_sm_init(pio, sm_cnt, cnt_offset, &cnt_config);
    pio_sm_set_enabled(pio, sm_cnt, true);
    uint32_t control = ROW_D3 - 1;
    control = (control << 9) | (1u << 8) | (ROW_D2 - 1);
    control = (control << 9) | (ROW_D1 - 1);
    pio_sm_put_blocking(pio, sm_cnt, control);
}

void Hub75SPWM::send_register(uint16_t value) {
    uint8_t pattern[16];
    for(uint bit = 0; bit < 16; bit++) {
        pattern[bit] = (value & (0x8000u >> bit)) ? 0x3f : 0x00;
    }
    pio_sm_init(pio, sm_data, data_offset, &data_config);
    pio_sm_set_enabled(pio, sm_data, true);
    uint32_t transfers = x_len - 1;
    uint32_t before_latch = x_len - 6;
    pio_sm_put_blocking(pio, sm_data, (before_latch << 16) | transfers);
    for(uint i = 0; i < x_len; i++) {
        pio_sm_put_blocking(pio, sm_data, pattern[i % 16]);
    }
    wait_for_data_idle();
}

void Hub75SPWM::wait_for_data_idle() {
    while(!pio_sm_is_tx_fifo_empty(pio, sm_data)) {}
    pio->fdebug = txstall_mask(sm_data);
    while(!(pio->fdebug & txstall_mask(sm_data))) {}
}

void Hub75SPWM::start_free_clk() {
    pio_sm_init(pio, sm_lat, lat_offset + spwm_clk_lat_offset_free_clk, &lat_config);
    pio_sm_set_enabled(pio, sm_lat, true);
}

void Hub75SPWM::begin_data() {
    pio_sm_init(pio, sm_data, data_offset, &data_config);
    pio_sm_set_enabled(pio, sm_data, true);
    uint32_t transfers = x_len - 1;
    uint32_t before_latch = x_len - 2;
    pio_sm_put_blocking(pio, sm_data, (before_latch << 16) | transfers);
    dma_channel_transfer_from_buffer_now(dma_channel, front_buffer, frame_bytes);
}

void Hub75SPWM::frame_irq() {
    pio_interrupt_clear(pio, 1);
    if(state != FREE) return;
    state = COMMAND;

    pio_sm_set_enabled(pio, sm_cnt, false);
    pio_sm_set_enabled(pio, sm_lat, false);
    pio_sm_set_enabled(pio, sm_mux, false);
    pio_sm_init(pio, sm_mux, mux_offset, &mux_config);
    pio_sm_exec(pio, sm_mux, pio_encode_set(pio_pins, 0));
    pio_interrupt_clear(pio, 0);
    pio_sm_set_enabled(pio, sm_mux, true);
    pio_sm_init(pio, sm_lat, lat_offset + spwm_clk_lat_offset_command, &lat_config);
    pio_sm_set_enabled(pio, sm_lat, true);

    bool halt = blank_uploading;

    if(swap_pending) {
        uint8_t *previous = front_buffer;
        front_buffer = back_buffer;
        back_buffer = previous;
        swap_pending = false;
        if(blank_requested) {
            blank_requested = false;
            blank_uploading = true;
        }
    }

    send_vsync();
    send_clocks(16, 0);
    send_latches(14);
    send_oe(12);
    send_clocks(88, 0);
    pio_sm_set_enabled(pio, sm_lat, false);

    if(halt) {
        blank_uploading = false;
        state = STOPPED;
        return;
    }

    dma_channel_transfer_from_buffer_now(mux_dma_channel, mux_table, mux_count);
    start_dclk();
    send_register(registers[register_index]);
    register_index = (register_index + 1) % REGISTER_COUNT;

    state = DATA;
    begin_data();
}

void Hub75SPWM::dma_irq() {
    if(dma_channel < 0 || !dma_channel_get_irq0_status(dma_channel)) return;
    dma_channel_acknowledge_irq0(dma_channel);

    wait_for_data_idle();
    pio_sm_set_enabled(pio, sm_data, false);

    state = FREE;
    start_free_clk();
}

void Hub75SPWM::start() {
    if(active) return;

    sm_data = pio_claim_unused_sm(pio, true);
    sm_lat = pio_claim_unused_sm(pio, true);
    sm_cnt = pio_claim_unused_sm(pio, true);
    sm_mux = pio_claim_unused_sm(pio, true);

    data_offset = pio_add_program(pio, &spwm_data_program);
    lat_offset = pio_add_program(pio, &spwm_clk_lat_program);
    cnt_offset = pio_add_program(pio, &spwm_clk_cnt_program);
    mux_offset = pio_add_program(pio, &spwm_mux_program);

    float sys_mhz = clock_get_hz(clk_sys) / 1000000.0f;
    float data_divider = std::max(1.0f, sys_mhz / (clk_mhz * 6.0f));
    float lat_divider = std::max(1.0f, sys_mhz / (clk_mhz * 2.0f));

    for(uint pin = PIN_DATA_BASE; pin < PIN_DATA_BASE + 6; pin++) {
        pio_gpio_init(pio, pin);
    }
    pio_gpio_init(pio, PIN_CLK);
    pio_gpio_init(pio, PIN_LAT);
    pio_gpio_init(pio, PIN_OE);
    for(uint pin = PIN_MUX_BASE; pin < PIN_MUX_BASE + PIN_MUX_COUNT; pin++) {
        pio_gpio_init(pio, pin);
    }

    data_config = spwm_data_program_get_default_config(data_offset);
    pio_sm_set_consecutive_pindirs(pio, sm_data, PIN_DATA_BASE, 6, true);
    pio_sm_set_consecutive_pindirs(pio, sm_data, PIN_LAT, 1, true);
    pio_sm_set_consecutive_pindirs(pio, sm_data, PIN_CLK, 1, true);
    sm_config_set_out_pins(&data_config, PIN_DATA_BASE, 6);
    sm_config_set_set_pins(&data_config, PIN_LAT, 1);
    sm_config_set_sideset_pins(&data_config, PIN_CLK);
    sm_config_set_clkdiv(&data_config, data_divider);
    sm_config_set_out_shift(&data_config, true, false, 8);

    lat_config = spwm_clk_lat_program_get_default_config(lat_offset);
    sm_config_set_sideset_pins(&lat_config, PIN_CLK);
    sm_config_set_clkdiv(&lat_config, lat_divider);
    sm_config_set_out_shift(&lat_config, true, false, 8);
    configure_lat_pin(PIN_LAT);

    cnt_config = spwm_clk_cnt_program_get_default_config(cnt_offset);
    sm_config_set_in_pins(&cnt_config, PIN_CLK);
    pio_sm_set_consecutive_pindirs(pio, sm_cnt, PIN_OE, 1, true);
    sm_config_set_out_pins(&cnt_config, PIN_OE, 1);
    sm_config_set_clkdiv(&cnt_config, 1.0f);
    sm_config_set_out_shift(&cnt_config, true, false, 24);
    pio_sm_init(pio, sm_cnt, cnt_offset, &cnt_config);

    mux_config = spwm_mux_program_get_default_config(mux_offset);
    pio_sm_set_consecutive_pindirs(pio, sm_mux, PIN_MUX_BASE, PIN_MUX_COUNT, true);
    pio_sm_set_pins_with_mask(pio, sm_mux, 0, ((1u << PIN_MUX_COUNT) - 1) << PIN_MUX_BASE);
    sm_config_set_set_pins(&mux_config, PIN_MUX_BASE, PIN_MUX_COUNT);
    sm_config_set_out_shift(&mux_config, true, true, 16);
    sm_config_set_clkdiv(&mux_config, 1.0f);
    pio_sm_init(pio, sm_mux, mux_offset, &mux_config);
    pio_sm_set_enabled(pio, sm_mux, true);

    mux_dma_channel = dma_claim_unused_channel(true);
    dma_channel_config mux_dma_config = dma_channel_get_default_config(mux_dma_channel);
    channel_config_set_transfer_data_size(&mux_dma_config, DMA_SIZE_16);
    channel_config_set_read_increment(&mux_dma_config, true);
    channel_config_set_dreq(&mux_dma_config, pio_get_dreq(pio, sm_mux, true));
    dma_channel_configure(mux_dma_channel, &mux_dma_config, &pio->txf[sm_mux], nullptr, mux_count, false);

    dma_channel = dma_claim_unused_channel(true);
    dma_channel_config dma_config = dma_channel_get_default_config(dma_channel);
    channel_config_set_transfer_data_size(&dma_config, DMA_SIZE_8);
    channel_config_set_read_increment(&dma_config, true);
    channel_config_set_dreq(&dma_config, pio_get_dreq(pio, sm_data, true));
    dma_channel_configure(dma_channel, &dma_config, &pio->txf[sm_data], nullptr, frame_bytes, false);

    active = this;
    state = FREE;

    dma_channel_set_irq0_enabled(dma_channel, true);
    irq_add_shared_handler(DMA_IRQ_0, dma_handler, PICO_SHARED_IRQ_HANDLER_DEFAULT_ORDER_PRIORITY);
    irq_set_enabled(DMA_IRQ_0, true);

    uint frame_irq_num = pio_get_irq_num(pio, 1);
    pio_set_irq1_source_enabled(pio, pis_interrupt1, true);
    irq_set_exclusive_handler(frame_irq_num, frame_handler);
    irq_set_enabled(frame_irq_num, true);
    irq_set_pending(frame_irq_num);
}

void Hub75SPWM::stop() {
    if(active != this) return;

    if(state != STOPPED) {
        wait_for_swap();
        memset(back_buffer, 0, frame_bytes);
        blank_requested = true;
        swap_pending = true;
        absolute_time_t timeout = make_timeout_time_ms(250);
        while(state != STOPPED && !time_reached(timeout)) {
            tight_loop_contents();
        }
    }

    teardown();
}

void Hub75SPWM::teardown() {
    uint frame_irq_num = pio_get_irq_num(pio, 1);
    irq_set_enabled(frame_irq_num, false);
    pio_set_irq1_source_enabled(pio, pis_interrupt1, false);
    irq_remove_handler(frame_irq_num, frame_handler);

    if(dma_channel >= 0) {
        dma_channel_set_irq0_enabled(dma_channel, false);
        irq_remove_handler(DMA_IRQ_0, dma_handler);
        dma_channel_abort(dma_channel);
        dma_channel_acknowledge_irq0(dma_channel);
        dma_channel_unclaim(dma_channel);
        dma_channel = -1;
    }

    if(mux_dma_channel >= 0) {
        dma_channel_abort(mux_dma_channel);
        dma_channel_unclaim(mux_dma_channel);
        mux_dma_channel = -1;
    }

    int machines[4] = {sm_data, sm_lat, sm_cnt, sm_mux};
    for(int sm : machines) {
        if(sm >= 0) {
            pio_sm_set_enabled(pio, sm, false);
            pio_sm_drain_tx_fifo(pio, sm);
            pio_sm_unclaim(pio, sm);
        }
    }
    if(sm_data >= 0) pio_remove_program(pio, &spwm_data_program, data_offset);
    if(sm_lat >= 0) pio_remove_program(pio, &spwm_clk_lat_program, lat_offset);
    if(sm_cnt >= 0) pio_remove_program(pio, &spwm_clk_cnt_program, cnt_offset);
    if(sm_mux >= 0) pio_remove_program(pio, &spwm_mux_program, mux_offset);
    sm_data = sm_lat = sm_cnt = sm_mux = -1;

    for(uint pin = PIN_DATA_BASE; pin <= PIN_OE; pin++) {
        gpio_init(pin);
        gpio_set_dir(pin, true);
        gpio_put(pin, 0);
    }

    state = STOPPED;
    active = nullptr;
}

void Hub75SPWM::wait_for_swap() {
    absolute_time_t timeout = make_timeout_time_ms(100);
    while(swap_pending && state != STOPPED && !time_reached(timeout)) {
        tight_loop_contents();
    }
}

inline void Hub75SPWM::write_position(uint32_t *base, RGB888 top, RGB888 bottom) {
    const uint32_t *r0 = level_patterns[(top >> 16) & 0xff];
    const uint32_t *g0 = level_patterns[(top >> 8) & 0xff];
    const uint32_t *b0 = level_patterns[top & 0xff];
    const uint32_t *r1 = level_patterns[(bottom >> 16) & 0xff];
    const uint32_t *g1 = level_patterns[(bottom >> 8) & 0xff];
    const uint32_t *b1 = level_patterns[bottom & 0xff];
    for(uint i = 0; i < 4; i++) {
        base[i] = r0[i] | (g0[i] << 1) | (b0[i] << 2) | (r1[i] << 3) | (g1[i] << 4) | (b1[i] << 5);
    }
}

void Hub75SPWM::convert_full_frame(const RGB888 *pixels) {
    uint chips = width / 16;
    uint32_t *out = (uint32_t *)back_buffer;
    for(uint scan_row = 0; scan_row < scan; scan_row++) {
        const RGB888 *top_line = pixels + scan_row * width;
        const RGB888 *bottom_line = top_line + scan * width;
        for(uint xb = 0; xb < 16; xb++) {
            const RGB888 *top = top_line + xb;
            const RGB888 *bottom = bottom_line + xb;
            for(uint chip = 0; chip < chips; chip++) {
                write_position(out, *top, *bottom);
                out += 4;
                top += 16;
                bottom += 16;
            }
        }
    }
}

void Hub75SPWM::write_pixel(uint x, uint y, RGB888 color) {
    uint scan_row = y % scan;
    uint lane = y >= scan ? 3 : 0;
    uint32_t *base = (uint32_t *)(back_buffer + scan_row * row_bytes + (x % 16) * x_len + (x / 16) * 16);
    const uint32_t *r = level_patterns[(color >> 16) & 0xff];
    const uint32_t *g = level_patterns[(color >> 8) & 0xff];
    const uint32_t *b = level_patterns[color & 0xff];
    for(uint i = 0; i < 4; i++) {
        base[i] |= (r[i] << lane) | (g[i] << (lane + 1)) | (b[i] << (lane + 2));
    }
}

void Hub75SPWM::clear() {
    wait_for_swap();
    memset(back_buffer, 0, frame_bytes);
    swap_pending = true;
}

void Hub75SPWM::update(PicoGraphics *graphics) {
    wait_for_swap();

    uint graphics_width = graphics->bounds.w;
    uint graphics_height = graphics->bounds.h;
    uint draw_width = std::min(width, graphics_width);
    uint draw_height = std::min(height, graphics_height);

    if(graphics->pen_type == PicoGraphics::PEN_RGB888 && graphics_width == width && graphics_height == height) {
        convert_full_frame((const RGB888 *)graphics->frame_buffer);
    } else if(graphics->pen_type == PicoGraphics::PEN_RGB888) {
        RGB888 *pixels = (RGB888 *)graphics->frame_buffer;
        for(uint scan_row = 0; scan_row < scan; scan_row++) {
            uint bottom_row = scan_row + scan;
            RGB888 *top_line = scan_row < draw_height ? pixels + scan_row * graphics_width : nullptr;
            RGB888 *bottom_line = bottom_row < draw_height ? pixels + bottom_row * graphics_width : nullptr;
            uint8_t *row_base = back_buffer + scan_row * row_bytes;
            for(uint x = 0; x < width; x++) {
                RGB888 top = (top_line && x < draw_width) ? top_line[x] : 0;
                RGB888 bottom = (bottom_line && x < draw_width) ? bottom_line[x] : 0;
                write_position((uint32_t *)(row_base + (x % 16) * x_len + (x / 16) * 16), top, bottom);
            }
        }
    } else {
        memset(back_buffer, 0, frame_bytes);
        uint offset = 0;
        graphics->frame_convert(PicoGraphics::PEN_RGB888, [this, &offset, graphics_width, draw_width, draw_height](void *data, size_t length) {
            RGB888 *pixels = (RGB888 *)data;
            size_t count = length / sizeof(RGB888);
            for(size_t i = 0; i < count; i++) {
                uint x = (offset + i) % graphics_width;
                uint y = (offset + i) / graphics_width;
                if(x < draw_width && y < draw_height) {
                    write_pixel(x, y, pixels[i]);
                }
            }
            offset += count;
        });
    }

    swap_pending = true;
}

}
