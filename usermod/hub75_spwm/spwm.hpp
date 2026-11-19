#pragma once

#include <stdint.h>
#include "pico/stdlib.h"
#include "hardware/pio.h"
#include "hardware/dma.h"
#include "libraries/pico_graphics/pico_graphics.hpp"

namespace pimoroni {

class Hub75SPWM {
    public:
    enum State {
        STOPPED,
        COMMAND,
        DATA,
        FREE
    };

    static const uint PIN_DATA_BASE = 0;
    static const uint PIN_MUX_BASE = 6;
    static const uint PIN_MUX_COUNT = 5;
    static const uint PIN_CLK = 11;
    static const uint PIN_LAT = 12;
    static const uint PIN_OE = 13;

    static constexpr float DEFAULT_CLK_MHZ = 20.0f;
    static constexpr float MIN_SYS_CYCLES_PER_CLK = 7.5f;
    static const uint MAX_LEVEL = 8191;
    static const uint REGISTER_COUNT = 13;
    static const uint ROW_D1 = 28;
    static const uint ROW_D2 = 4;
    static const uint ROW_D3 = 96;
    static const uint ROW_CLOCKS = ROW_D1 + ROW_D2 + ROW_D3;

    uint width;
    uint height;
    float clk_mhz;
    uint scan;
    uint x_len;
    uint row_bytes;
    size_t frame_bytes;

    uint8_t *front_buffer;
    uint8_t *back_buffer;
    uint16_t *mux_table;
    uint mux_count;

    volatile State state = STOPPED;
    volatile bool swap_pending = false;
    volatile bool blank_requested = false;
    volatile bool blank_uploading = false;

    Hub75SPWM(uint width, uint height, uint8_t *front_buffer, uint8_t *back_buffer, uint16_t *mux_table, float clk_mhz = DEFAULT_CLK_MHZ);
    ~Hub75SPWM();

    static size_t buffer_size(uint width, uint height);
    static uint mux_table_size(uint width, uint height);

    void start();
    void stop();
    void clear();
    void update(PicoGraphics *graphics);

    void frame_irq();
    void dma_irq();

    private:
    PIO pio = pio2;
    int sm_data = -1;
    int sm_lat = -1;
    int sm_cnt = -1;
    int sm_mux = -1;
    uint data_offset = 0;
    uint lat_offset = 0;
    uint cnt_offset = 0;
    uint mux_offset = 0;
    pio_sm_config data_config;
    pio_sm_config lat_config;
    pio_sm_config cnt_config;
    pio_sm_config mux_config;
    bool lat_on_latch_pin = true;

    int dma_channel = -1;
    int mux_dma_channel = -1;

    uint16_t registers[REGISTER_COUNT];
    uint register_index = 0;
    uint32_t level_patterns[256][4];

    void configure_lat_pin(uint pin);
    void send_clocks(uint clocks, uint out_state);
    void send_latches(uint latches);
    void send_oe(uint clocks);
    void send_vsync();
    void start_dclk();
    void send_register(uint16_t value);
    void begin_data();
    void wait_for_data_idle();
    void start_free_clk();
    void wait_for_swap();
    void write_pixel(uint x, uint y, RGB888 color);
    inline void write_position(uint32_t *base, RGB888 top, RGB888 bottom);
    void convert_full_frame(const RGB888 *pixels);
    void teardown();
};

}
