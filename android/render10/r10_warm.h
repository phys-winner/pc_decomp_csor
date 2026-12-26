#ifndef R10_WARM_H
#define R10_WARM_H
#include <stdint.h>

typedef struct r10_warm_recipe {
    uint64_t vs_hash, ps_hash;
    uint32_t options, variant;
} r10_warm_recipe;

void r10_warm_set_manager(void *manager);
void r10_warm_init(uint64_t shader_library_key, const char *userdata, int enabled);
void r10_warm_record(uint64_t vs_hash, uint64_t ps_hash, uint32_t options, uint32_t variant);
void r10_warm_shutdown(void);
uint32_t r10_warm_recipe_count(void);
uint32_t r10_warm_schedule_count(void);
void r10_warm_set_total(uint32_t total);
int r10_warm_recipe_at(uint32_t index, r10_warm_recipe *out);
void r10_warm_skip(uint32_t index);
void r10_warm_cached(uint32_t index);
int r10_warm_next(uint32_t *index, r10_warm_recipe *out);
void r10_warm_complete(uint32_t index, int ok, uint32_t program, uint32_t options);
int r10_warm_take_program(uint64_t vs, uint64_t ps, uint32_t options, uint32_t variant, uint32_t *program);
int r10_warm_program_at(uint32_t index, r10_warm_recipe *recipe, uint32_t *program);
void r10_warm_progress(uint32_t *done, uint32_t *total);

#endif
