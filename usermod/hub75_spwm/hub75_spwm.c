#include "hub75_spwm.h"

MP_DEFINE_CONST_FUN_OBJ_1(Hub75SPWM___del___obj, Hub75SPWM___del__);
MP_DEFINE_CONST_FUN_OBJ_1(Hub75SPWM_start_obj, Hub75SPWM_start);
MP_DEFINE_CONST_FUN_OBJ_1(Hub75SPWM_stop_obj, Hub75SPWM_stop);
MP_DEFINE_CONST_FUN_OBJ_1(Hub75SPWM_clear_obj, Hub75SPWM_clear);
MP_DEFINE_CONST_FUN_OBJ_2(Hub75SPWM_update_obj, Hub75SPWM_update);

static const mp_rom_map_elem_t Hub75SPWM_locals_dict_table[] = {
    { MP_ROM_QSTR(MP_QSTR___del__), MP_ROM_PTR(&Hub75SPWM___del___obj) },
    { MP_ROM_QSTR(MP_QSTR_start), MP_ROM_PTR(&Hub75SPWM_start_obj) },
    { MP_ROM_QSTR(MP_QSTR_stop), MP_ROM_PTR(&Hub75SPWM_stop_obj) },
    { MP_ROM_QSTR(MP_QSTR_clear), MP_ROM_PTR(&Hub75SPWM_clear_obj) },
    { MP_ROM_QSTR(MP_QSTR_update), MP_ROM_PTR(&Hub75SPWM_update_obj) },
};

static MP_DEFINE_CONST_DICT(Hub75SPWM_locals_dict, Hub75SPWM_locals_dict_table);

MP_DEFINE_CONST_OBJ_TYPE(
    Hub75SPWM_type,
    MP_QSTR_Hub75SPWM,
    MP_TYPE_FLAG_NONE,
    make_new, Hub75SPWM_make_new,
    print, Hub75SPWM_print,
    locals_dict, (mp_obj_dict_t*)&Hub75SPWM_locals_dict
);

static const mp_map_elem_t hub75_spwm_globals_table[] = {
    { MP_OBJ_NEW_QSTR(MP_QSTR___name__), MP_OBJ_NEW_QSTR(MP_QSTR_hub75_spwm) },
    { MP_OBJ_NEW_QSTR(MP_QSTR_Hub75SPWM), (mp_obj_t)&Hub75SPWM_type },
};
static MP_DEFINE_CONST_DICT(mp_module_hub75_spwm_globals, hub75_spwm_globals_table);

const mp_obj_module_t hub75_spwm_user_cmodule = {
    .base = { &mp_type_module },
    .globals = (mp_obj_dict_t*)&mp_module_hub75_spwm_globals,
};

MP_REGISTER_MODULE(MP_QSTR_hub75_spwm, hub75_spwm_user_cmodule);
