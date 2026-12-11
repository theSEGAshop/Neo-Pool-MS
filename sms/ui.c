/* ui.c - Neo-Pool SMS: the splash, the title and the game set-up menu (a code bank). TSS Studios. */
#include "common.h"
#include "sound.h"
#include "gfx.h"

static bool any_button(void) { return (pad_pressed & (K_1 | K_2 | K_PAUSE)) != 0; }

/* ---------------------------------------------------------------- splash: TSS STUDIOS PRESENTS */
uint8_t screen_splash(void) __banked
{
    SMS_displayOff();
    screen_carpet();
    sprites_clear();
    SMS_displayOn();
    /* the balls roll in and spell it out: one ball per letter drops each letter in */
    static const char name[] = "TSS STUDIOS";
    static const char pres[] = "PRESENTS";
    const uint8_t x0 = (32 - 11) / 2, x1 = (32 - 8) / 2;
    for (uint16_t t = 0; t < 240; t++) {
        wait_frame();
        if (t > 20 && any_button()) break;
        /* a ball runs along row 10 and each letter appears as it passes */
        int16_t bx = (int16_t)(t * 3) - 16;
        if (bx >= 0 && bx < 256) {
            spr((uint8_t)bx, 80, (uint8_t)(1 + (t >> 3) % 15));
            const uint8_t col = (uint8_t)(bx / 8);
            if (col >= x0 && col < x0 + 11 && name[col - x0] != ' ' && (bx & 7) == 0) {
                char c[2] = { name[col - x0], 0 };
                txt(col, 10, c, true);
                snd_sfx(SFX_CLICK, 10);
            }
        }
        if (t == 110) { txt(x1, 13, pres, false); snd_sfx(SFX_POCKET, 12); }
        if (t == 140) snd_sfx(SFX_WIN, 12);
    }
    sprites_clear();
    return 0;
}

/* ---------------------------------------------------------------- title */
static void draw_logo(uint8_t y)
{
    const uint8_t keep = cur_slot2;
    const uint8_t x = (uint8_t)((32 - GFX_LOGO_W) / 2);
    map_slot2(BANK_GFX);
    SMS_loadTileMap(x, y, gfx_logo_map, GFX_LOGO_W * 2);
    SMS_loadTileMap(x, y + 1, gfx_logo_map + GFX_LOGO_W * 2, GFX_LOGO_W * 2);
    map_slot2(keep);
}

uint8_t screen_title(void) __banked
{
    SMS_displayOff();
    screen_carpet();
    draw_logo(4);
    txt_center(7, "MASTER SYSTEM", false);
    txt_center(17, "TSS STUDIOS 2026", false);
    txt(32 - 7, 23, NPS_VERSION, false);
    sprites_clear();
    SMS_displayOn();
    music_title();
    uint8_t sel = 0;
    for (;;) {
        txt(11, 11, sel == 0 ? "> PLAY       " : "  PLAY       ", sel == 0);
        txt(11, 13, sel == 1 ? "> PLAY ONLINE" : "  PLAY ONLINE", sel == 1);
        /* a ball circling the logo */
        const uint8_t a = (uint8_t)(frames >> 1);
        fx dx, dy; aim_dir(a, &dx, &dy);
        spr((uint8_t)(124 + (int8_t)(dx >> 10)), (uint8_t)(40 + (int8_t)(dy >> 12)), (uint8_t)(1 + ((frames >> 6) % 15)));
        wait_frame();
        if (pad_pressed & (K_UP | K_DOWN)) { sel ^= 1; snd_sfx(SFX_MOVE, 8); }
        if (pad_pressed & (K_1 | K_PAUSE)) { snd_sfx(SFX_SELECT, 10); return sel; }
    }
}

/* ---------------------------------------------------------------- the game menu */
static const char *const mode_txt[5] = { "ENGLISH 8-BALL", "9-BALL", "3-BALL", "CUT-THROAT", "KILLER" };
static const uint8_t mode_id[5] = { GM_ENGLISH, GM_NINE, GM_THREEBALL, GM_CUTTHROAT, GM_KILLER };
static const char *const level_txt[4] = { "BEGINNER", "EASY", "NORMAL", "PRO" };
static uint8_t m_mode, m_players = 2, m_humans = 1, m_level = 1, m_lives = 3;

static uint8_t min_players(uint8_t m) { return m == 2 ? 1 : m == 3 ? 3 : 2; }
static uint8_t max_players(uint8_t m) { return m <= 1 ? 2 : m == 3 ? 3 : 4; }

static void menu_draw(uint8_t row)
{
    static const char *const lab[7] = { "GAME", "PLAYERS", "PEOPLE", "CPU", "LIVES", "MUSIC", "START" };
    char b[20];
    for (uint8_t r = 0; r < 7; r++) {
        const uint8_t y = (uint8_t)(6 + r * 2);
        const bool sel = r == row;
        txt_clear(2, y, 28);
        if (r == 4 && mode_id[m_mode] != GM_KILLER) continue;
        txt(3, y, sel ? ">" : " ", true);
        txt(5, y, lab[r], sel);
        switch (r) {
        case 0: txt(14, y, mode_txt[m_mode], sel); break;
        case 1: u16_to_str(m_players, b); txt(14, y, b, sel); break;
        case 2: u16_to_str(m_humans, b); txt(14, y, b, sel); if (m_humans == 0) txt(16, y, "(CPU DEMO)", sel); break;
        case 3: txt(14, y, m_humans >= m_players ? "-" : level_txt[m_level], sel); break;
        case 4: u16_to_str(m_lives, b); txt(14, y, b, sel); break;
        case 5: txt(14, y, snd_music_enabled() ? "ON" : "OFF", sel); break;
        case 6: break;
        }
    }
}

uint8_t screen_menu(void) __banked
{
    SMS_displayOff();
    screen_carpet();
    txt_center(2, "GAME SET-UP", true);
    txt_center(21, "1: CHANGE / START   2: BACK", false);
    sprites_clear();
    SMS_displayOn();
    uint8_t row = 0;
    menu_draw(row);
    for (;;) {
        wait_frame();
        bool redraw = false;
        if (pad_pressed & K_2) { snd_sfx(SFX_MOVE, 8); return 0; }
        if (repeat_key(K_UP))   { do row = row ? row - 1 : 6; while (row == 4 && mode_id[m_mode] != GM_KILLER); redraw = true; snd_sfx(SFX_MOVE, 6); }
        if (repeat_key(K_DOWN)) { do row = row < 6 ? row + 1 : 0; while (row == 4 && mode_id[m_mode] != GM_KILLER); redraw = true; snd_sfx(SFX_MOVE, 6); }
        int8_t d = repeat_key(K_LEFT) ? -1 : repeat_key(K_RIGHT) ? 1 : (pad_pressed & K_1) && row != 6 ? 1 : 0;
        if (d) {
            switch (row) {
            case 0: m_mode = (uint8_t)((m_mode + 5 + d) % 5); break;
            case 1: m_players = (uint8_t)(m_players + d); break;
            case 2: m_humans = (uint8_t)(m_humans + d); break;
            case 3: m_level = (uint8_t)((m_level + 4 + d) % 4); break;
            case 4: m_lives = (uint8_t)(m_lives + d); if (m_lives < 1) m_lives = 5; if (m_lives > 5) m_lives = 1; break;
            case 5: snd_music_enable(!snd_music_enabled()); break;
            }
            if (m_players < min_players(m_mode)) m_players = row == 1 && d < 0 ? max_players(m_mode) : min_players(m_mode);
            if (m_players > max_players(m_mode)) m_players = row == 1 && d > 0 ? min_players(m_mode) : max_players(m_mode);
            if (m_humans > 200) m_humans = m_players;
            if (m_humans > m_players) m_humans = row == 2 && d > 0 ? 0 : m_players;
            redraw = true; snd_sfx(SFX_MOVE, 8);
        }
        if (redraw) menu_draw(row);
        if ((pad_pressed & (K_1 | K_PAUSE)) && row == 6) {
            game_config_default(&setup, mode_id[m_mode]);
            setup.players = m_players;
            setup.cpu_level = m_level;
            setup.cpu_mask = 0;
            for (uint8_t s = m_humans; s < m_players; s++) setup.cpu_mask |= (uint8_t)(1 << s);
            setup.push_out = 0;
            if (mode_id[m_mode] == GM_KILLER) setup.target = m_lives;
            setup_humans = m_humans;
            snd_sfx(SFX_SELECT, 10);
            return 1;
        }
    }
}
