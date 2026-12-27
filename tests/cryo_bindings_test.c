/* The player's key bindings for the port's own buttons: cryo_bindings.h. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../android/host/cryo_bindings.h"

static char names[64 * 32];
static float values[64];
static uint32_t count;

static void table(const uint8_t *code, int zoom_as_use, int with_bindings)
{
    char name[32];
    count = 0;
    memset(names, 0, sizeof names);
    strcpy(names, "map_loaded"); values[count++] = 1;
    for (int i = 0; with_bindings && i < CRYO_BIND_COUNT; ++i, ++count) {
        cryo_bind_name(i, name);
        name[9] = (char)(name[9] - 32);             /* the scripts write Controls.Use as well as controls.use */
        strcpy(names + count * 32, name);
        values[count] = code[i];
    }
    if (with_bindings) { strcpy(names + count * 32, "controls.zoom_as_use"); values[count++] = (float)zoom_as_use; }
}

int main(void)
{
    cryo_bindings_reader r = {{0}, 0};
    cryo_bindings b;
    uint8_t code[CRYO_BIND_COUNT];

    /* The config the port was built on: nothing changes. */
    for (int i = 0; i < CRYO_BIND_COUNT; ++i) code[i] = cryo_bind_stock(i);
    table(code, 1, 1);
    assert(cryo_bind_decode(&r, names, values, count, &b) == 1 && b.known && b.zoom_as_use);
    assert(!memcmp(b.code, code, sizeof code) && cryo_bind_repair(&b) == 0);
    assert(cryo_bind_aim(&b, 0) == 146 && cryo_bind_aim(&b, 1) == 146);

    /* Data/Scripts/key_default.cfg: Use is E, the right button only aims, the wheel is the other way round. */
    code[CRYO_ACT_USE] = 18; code[CRYO_ACT_ZOOM] = 146; code[CRYO_ACT_NEXT] = 148; code[CRYO_ACT_PREVIOUS] = 149;
    code[CRYO_ACT_QLOAD] = 66;
    table(code, 0, 1);
    assert(cryo_bind_decode(&r, names, values, count, &b) == 1 && !b.zoom_as_use && cryo_bind_repair(&b) == 0);
    assert(cryo_bind_aim(&b, 0) == 146 && cryo_bind_aim(&b, 1) == 18);
    assert(b.code[cryo_bind_touch_action(9)] == 66 && b.code[cryo_bind_touch_action(6)] == 148);

    /* No config.cfg: every binding is 0 and zoom_as_use keeps its declared 1. The stock set comes back whole. */
    memset(code, 0, sizeof code);
    table(code, 1, 1);
    assert(cryo_bind_decode(&r, names, values, count, &b) == 1);
    assert(cryo_bind_repair(&b) == (1u << CRYO_ACT_ZOOM) - 1u);
    for (int i = 0; i < CRYO_ACT_COUNT; ++i) assert(b.code[i] == cryo_bind_stock(i));

    /* "Forward" taken by the left mouse button in the menu: the game leaves Fire without a key. */
    for (int i = 0; i < CRYO_BIND_COUNT; ++i) code[i] = cryo_bind_stock(i);
    code[CRYO_ACT_FORWARD] = 145; code[CRYO_ACT_FIRE] = 0;
    table(code, 1, 1);
    cryo_bind_decode(&r, names, values, count, &b);
    assert(cryo_bind_repair(&b) == 1u << CRYO_ACT_FIRE && b.code[CRYO_ACT_FIRE] == CRYO_KEY_SPARE && b.code[CRYO_ACT_FORWARD] == 145);

    /* A row left waiting for a key (255), and Use without a key while the right button aims. */
    code[CRYO_ACT_FORWARD] = 255; code[CRYO_ACT_FIRE] = 145; code[CRYO_ACT_USE] = 0; code[CRYO_ACT_ZOOM] = 146;
    table(code, 0, 1);
    cryo_bind_decode(&r, names, values, count, &b);
    cryo_bind_repair(&b);
    assert(b.code[CRYO_ACT_FORWARD] == 17 && b.code[CRYO_ACT_USE] == 18 && cryo_bind_aim(&b, 1) == 18);

    /* Walking with the arrows: rows of the game's table, far from their scan codes. A joystick button is no key here. */
    static const uint8_t arrow[4][2] = { {121, 0xC8}, {126, 0xD0}, {123, 0xCB}, {124, 0xCD} };
    for (int i = 0; i < 4; ++i) { code[i] = arrow[i][0]; assert(cryo_key_dik(arrow[i][0]) == arrow[i][1]); }
    code[CRYO_ACT_JUMP] = 150;
    table(code, 0, 1);
    cryo_bind_decode(&r, names, values, count, &b);
    assert(b.code[CRYO_ACT_FORWARD] == 121 && b.code[CRYO_ACT_RIGHT] == 124 && !b.code[CRYO_ACT_JUMP]);
    assert(cryo_key_dik(1) == 1 && cryo_key_dik(83) == 0x53 && cryo_key_dik(84) == 0x56 && cryo_key_dik(86) == 0x58);
    assert(cryo_key_dik(107) == 0x9D && cryo_key_dik(144) == 0xED && !cryo_key_dik(145) && !cryo_key_dik(149) && !cryo_key_dik(255));
    for (int i = 0; i < CRYO_BIND_COUNT; ++i)
        assert(cryo_bind_stock(i) == 86 || cryo_bind_stock(i) >= CRYO_KEY_LMB || cryo_key_dik(cryo_bind_stock(i)) == cryo_bind_stock(i));

    /* Values that are no key, and a table without the bindings. */
    code[CRYO_ACT_JUMP] = 57;
    table(code, 0, 1);
    values[1 + CRYO_ACT_JUMP] = 57.5f; values[1 + CRYO_ACT_RUN] = NAN; values[1 + CRYO_ACT_CROUCH] = -3; values[1 + CRYO_ACT_LIGHT] = 1e9f;
    cryo_bind_decode(&r, names, values, count, &b);
    assert(!b.code[CRYO_ACT_JUMP] && !b.code[CRYO_ACT_RUN] && !b.code[CRYO_ACT_CROUCH] && !b.code[CRYO_ACT_LIGHT]);
    table(code, 0, 0);
    for (int pass = 0; pass < 2; ++pass) {
        assert(cryo_bind_decode(&r, names, values, count, &b) == 0 && !b.known && b.zoom_as_use);
        assert(cryo_bind_repair(&b) == 0 && b.code[CRYO_ACT_FORWARD] == 17 && cryo_bind_aim(&b, 1) == 146);
    }

    /* Every bit of the touch mask against the key table that input.c had before. */
    static const uint8_t before[32] = { 145, 146, 57, 29, 42, 148, 149, 0, 63, 67, 8, 10, 11, 2, 3, 4, 5, 6, 7, 9, 0, 0, 29, 19, 33 };
    for (unsigned bit = 0; bit < 32; ++bit) {
        int act = cryo_bind_touch_action(bit);
        assert(before[bit] == (act < 0 ? 0 : cryo_bind_stock(act)));
    }
    puts("cryo_bindings_test ok");
    return 0;
}
