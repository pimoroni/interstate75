#include "py/runtime.h"
#include "py/objstr.h"

extern const mp_obj_type_t Hub75SPWM_type;

extern void Hub75SPWM_print(const mp_print_t *print, mp_obj_t self_in, mp_print_kind_t kind);
extern mp_obj_t Hub75SPWM_make_new(const mp_obj_type_t *type, size_t n_args, size_t n_kw, const mp_obj_t *all_args);
extern mp_obj_t Hub75SPWM___del__(mp_obj_t self_in);
extern mp_obj_t Hub75SPWM_start(mp_obj_t self_in);
extern mp_obj_t Hub75SPWM_stop(mp_obj_t self_in);
extern mp_obj_t Hub75SPWM_clear(mp_obj_t self_in);
extern mp_obj_t Hub75SPWM_update(mp_obj_t self_in, mp_obj_t graphics_in);
