#include "spwm.hpp"
#include "hardware/clocks.h"
#include "libraries/pico_graphics/pico_graphics.hpp"
#include "micropython/modules/util.hpp"

using namespace pimoroni;

extern "C" {
#include "hub75_spwm.h"

typedef struct _ModPicoGraphics_obj_t {
    mp_obj_base_t base;
    PicoGraphics *graphics;
} ModPicoGraphics_obj_t;

typedef struct _Hub75SPWM_obj_t {
    mp_obj_base_t base;
    Hub75SPWM *driver;
    uint8_t *front_buffer;
    uint8_t *back_buffer;
    uint16_t *mux_table;
} _Hub75SPWM_obj_t;

void Hub75SPWM_print(const mp_print_t *print, mp_obj_t self_in, mp_print_kind_t kind) {
    (void)kind;
    _Hub75SPWM_obj_t *self = MP_OBJ_TO_PTR2(self_in, _Hub75SPWM_obj_t);
    mp_printf(print, "Hub75SPWM(%u x %u, scan 1/%u, clk %d kHz)", self->driver->width, self->driver->height, self->driver->scan, (int)(self->driver->clk_mhz * 1000));
}

mp_obj_t Hub75SPWM___del__(mp_obj_t self_in) {
    _Hub75SPWM_obj_t *self = MP_OBJ_TO_PTR2(self_in, _Hub75SPWM_obj_t);
    self->driver->stop();
    m_del_class(Hub75SPWM, self->driver);
    return mp_const_none;
}

mp_obj_t Hub75SPWM_make_new(const mp_obj_type_t *type, size_t n_args, size_t n_kw, const mp_obj_t *all_args) {
    enum { ARG_width, ARG_height, ARG_clk_mhz };
    static const mp_arg_t allowed_args[] = {
        { MP_QSTR_width, MP_ARG_REQUIRED | MP_ARG_INT },
        { MP_QSTR_height, MP_ARG_REQUIRED | MP_ARG_INT },
        { MP_QSTR_clk_mhz, MP_ARG_OBJ, {.u_obj = mp_const_none} },
    };

    mp_arg_val_t args[MP_ARRAY_SIZE(allowed_args)];
    mp_arg_parse_all_kw_array(n_args, n_kw, all_args, MP_ARRAY_SIZE(allowed_args), allowed_args, args);

    int width = args[ARG_width].u_int;
    int height = args[ARG_height].u_int;

    if(width < 16 || width % 16 != 0) {
        mp_raise_ValueError(MP_ERROR_TEXT("width must be a multiple of 16"));
    }
    if(height < 2 || height % 2 != 0 || height > 128) {
        mp_raise_ValueError(MP_ERROR_TEXT("height must be even and at most 128"));
    }

    float clk_mhz = Hub75SPWM::DEFAULT_CLK_MHZ;
    if(args[ARG_clk_mhz].u_obj != mp_const_none) {
        clk_mhz = mp_obj_get_float(args[ARG_clk_mhz].u_obj);
        float max_clk_mhz = clock_get_hz(clk_sys) / (Hub75SPWM::MIN_SYS_CYCLES_PER_CLK * 1000000.0f);
        if(clk_mhz < 1.0f || clk_mhz > max_clk_mhz) {
            mp_raise_msg_varg(&mp_type_ValueError, MP_ERROR_TEXT("clk_mhz must be between 1 and %d"), (int)max_clk_mhz);
        }
    }

    size_t size = Hub75SPWM::buffer_size(width, height);

    _Hub75SPWM_obj_t *self = mp_obj_malloc_with_finaliser(_Hub75SPWM_obj_t, &Hub75SPWM_type);
    self->front_buffer = m_new(uint8_t, size);
    self->back_buffer = m_new(uint8_t, size);
    self->mux_table = m_new(uint16_t, Hub75SPWM::mux_table_size(width, height));
    self->driver = m_new_class(Hub75SPWM, width, height, self->front_buffer, self->back_buffer, self->mux_table, clk_mhz);

    return MP_OBJ_FROM_PTR(self);
}

mp_obj_t Hub75SPWM_start(mp_obj_t self_in) {
    _Hub75SPWM_obj_t *self = MP_OBJ_TO_PTR2(self_in, _Hub75SPWM_obj_t);
    self->driver->start();
    return mp_const_none;
}

mp_obj_t Hub75SPWM_stop(mp_obj_t self_in) {
    _Hub75SPWM_obj_t *self = MP_OBJ_TO_PTR2(self_in, _Hub75SPWM_obj_t);
    self->driver->stop();
    return mp_const_none;
}

mp_obj_t Hub75SPWM_clear(mp_obj_t self_in) {
    _Hub75SPWM_obj_t *self = MP_OBJ_TO_PTR2(self_in, _Hub75SPWM_obj_t);
    self->driver->clear();
    return mp_const_none;
}

mp_obj_t Hub75SPWM_update(mp_obj_t self_in, mp_obj_t graphics_in) {
    _Hub75SPWM_obj_t *self = MP_OBJ_TO_PTR2(self_in, _Hub75SPWM_obj_t);
    ModPicoGraphics_obj_t *picographics = MP_OBJ_TO_PTR2(graphics_in, ModPicoGraphics_obj_t);
    self->driver->update(picographics->graphics);
    return mp_const_none;
}

}
