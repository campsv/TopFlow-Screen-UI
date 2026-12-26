/* 由 tools/make_palette.py 生成 */
#pragma once
enum { UI_PAGE, UI_CARD, UI_CARD2, UI_TXT, UI_DIM, UI_FAINT, UI_LINE, UI_ACC, UI_AI, UI_OK, UI_INFO, UI_WARN, UI_BAD, UI_N };
typedef struct { const char *name, *cls; unsigned c[UI_N]; } ui_theme_t;
__attribute__((unused)) static const ui_theme_t UI_THEMES[] = {
    { "夜航", "th-ocean", { 0x151A38u, 0x222B55u, 0x344077u, 0xF4F6FFu, 0xB2BBE0u, 0x8F9BC9u, 0x343F72u, 0x4A68F2u, 0xFFFFFFu, 0x5CE6B0u, 0x84C4FFu, 0xFFC766u, 0xFF8F99u } },
    { "苔原", "th-sunset", { 0x0D2A25u, 0x163D36u, 0x235548u, 0xEFFAF4u, 0xA3C4B7u, 0x83A698u, 0x22524Au, 0x35CF98u, 0x04231Au, 0x5CE6B0u, 0x84C4FFu, 0xFFC766u, 0xFF9A9Fu } },
    { "莓果", "th-violet", { 0x26132Bu, 0x392041u, 0x513059u, 0xFFF2F8u, 0xD3AECBu, 0xB48DABu, 0x4C2C55u, 0xFF7BA5u, 0x3A0720u, 0x5CE6B0u, 0x8CCAFFu, 0xFFC766u, 0xFF9AA6u } },
};
/* signal: poor, fair, good, excellent; top, bottom, ink */
__attribute__((unused)) static const unsigned UI_SIG[4][3] = { { 0xFF9F90u, 0xFF6682u, 0x3D0512u }, { 0xFFD670u, 0xFF9F5Eu, 0x3A1A00u }, { 0x86CDFFu, 0x6F93FFu, 0x0A1440u }, { 0x63E8B4u, 0x2BC9C6u, 0x04241Fu } };
#define UI_DATA 0xFF9340u
unsigned ui_color(int which);   /* of the theme in use */
