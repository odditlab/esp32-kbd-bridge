#include "keystroke.h"

#include <stddef.h>

#define KEY_A 0x04
#define KEY_1 0x1E
#define KEY_0 0x27

/* 기호 하나와 그것을 치는 키. shift가 true면 Shift와 함께 누른다. */
typedef struct {
    char symbol;
    uint8_t key;
    bool shift;
} symbol_key_t;

static const symbol_key_t SYMBOLS[] = {
    {' ', 0x2C, false},
    {'-', 0x2D, false}, {'_', 0x2D, true},
    {'=', 0x2E, false}, {'+', 0x2E, true},
    {';', 0x33, false}, {':', 0x33, true},
    {',', 0x36, false},
    {'.', 0x37, false},
    {'/', 0x38, false}, {'?', 0x38, true},
    {'#', 0x20, true},  /* Shift+3 */
    {'%', 0x22, true},  /* Shift+5 */
    {'&', 0x24, true},  /* Shift+7 */
    {'~', 0x35, true},
    {'@', 0x1F, true},  /* Shift+2 */
};

bool keystroke_for_char(char c, uint8_t *modifier, uint8_t *key)
{
    *modifier = 0;
    if (c >= 'a' && c <= 'z') {
        *key = (uint8_t)(KEY_A + (c - 'a'));
        return true;
    }
    if (c >= 'A' && c <= 'Z') {
        *key = (uint8_t)(KEY_A + (c - 'A'));
        *modifier = KEYSTROKE_MOD_LEFT_SHIFT;
        return true;
    }
    if (c >= '1' && c <= '9') {
        *key = (uint8_t)(KEY_1 + (c - '1'));
        return true;
    }
    if (c == '0') {
        *key = KEY_0;
        return true;
    }
    for (size_t i = 0; i < sizeof(SYMBOLS) / sizeof(SYMBOLS[0]); i++) {
        if (SYMBOLS[i].symbol == c) {
            *key = SYMBOLS[i].key;
            *modifier = SYMBOLS[i].shift ? KEYSTROKE_MOD_LEFT_SHIFT : 0;
            return true;
        }
    }
    return false;
}

bool keystroke_can_type(const char *text)
{
    uint8_t modifier;
    uint8_t key;
    for (const char *p = text; *p != '\0'; p++) {
        if (!keystroke_for_char(*p, &modifier, &key)) {
            return false;
        }
    }
    return true;
}
