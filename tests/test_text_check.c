/*
 * Host test for rlcd_text_check(), the gate for text entered on the web
 * console. Build and run (from the project folder, needs gcc):
 *   gcc -std=c11 -I tests/host_stubs -I components/rlcd tests/test_text_check.c -lm -o build/ttc
 *   build/ttc
 */
#include <stdio.h>
#include <string.h>

#include "rlcd.h"
#include "rlcd.c"

static int failures = 0;

static void expect(const char *text, size_t max_chars, int bad_index)
{
    /* bad_index: -1 = accepted, otherwise the character index of the first
     * bad character. */
    size_t count = 999;
    const char *bad = rlcd_text_check(text, max_chars, &count);
    if (bad_index < 0) {
        if (bad != NULL) {
            printf("FAIL: \"%s\" rejected\n", text);
            failures++;
        }
        return;
    }
    if (bad == NULL) {
        printf("FAIL: \"%s\" accepted\n", text);
        failures++;
        return;
    }
    size_t seen = 0;
    for (const char *p = text; p < bad; seen++) {
        unsigned char c = (unsigned char)*p;
        p += (c < 0x80) ? 1 : ((c & 0xE0) == 0xC0) ? 2 : ((c & 0xF0) == 0xE0) ? 3 : 4;
    }
    if ((int)seen != bad_index) {
        printf("FAIL: \"%s\": bad character at %u, expected %d\n", text,
               (unsigned)seen, bad_index);
        failures++;
    }
}

int main(void)
{
    /* Firmware strings and ordinary input. */
    expect("千里之行|始于足下", 50, 4);          /* '|' is not a screen glyph */
    expect("千里之行", 9, -1);
    expect("墨小宝 Aya 2026", 20, -1);
    expect("，。！？…—", 10, -1);
    expect(" Wi-Fi 已连接 ", 20, -1);
    /* A spread of GB2312 level-1 characters must all be present. */
    const char *level1[] = {"啊", "爱", "北", "的", "方", "个", "和", "就", "看", "了", "们",
                            "你", "平", "去", "人", "是", "他", "我", "下", "一", "在", "座"};
    for (size_t i = 0; i < sizeof(level1) / sizeof(level1[0]); i++) {
        expect(level1[i], 9, -1);
    }
    /* Actual reported missing characters and Japanese title/artist samples. */
    expect("葬送的芙莉莲", 20, -1);
    expect("花譜 ヨルシカ フリーレン", 24, -1);
    expect("ずっと真夜中でいいのに。", 24, -1);
    expect("芙莉蓮 姫 譜", 20, -1);
    if(rlcd_text_width_sz("\U0001F600",RLCD_FONT_LG)!=24)failures++;
    /* Rare or non-text characters are rejected at the right position. */
    expect("你好\U0001F600", 9, 2);              /* emoji                 */
    expect("今天\n好", 9, 2);                   /* newline               */
    expect("好\t的", 9, 1);                     /* tab                   */
    expect("a|b", 9, 1);                        /* '|' outside the font  */
    /* Length limit counts characters, not bytes. */
    expect("一二三四五六七八九", 9, -1);
    expect("一二三四五六七八九十", 9, 9);
    expect("123456789", 9, -1);
    expect("1234567890", 9, 9);
    /* Empty text is accepted by the driver check (callers decide). */
    expect("", 9, -1);

    /* rlcd_font_chars() must list the characters and nothing but UTF-8. */
    size_t len = rlcd_font_chars(NULL, 0);
    char *buf = (char *)malloc(len + 1);
    if (buf == NULL || rlcd_font_chars(buf, len) != len) {
        printf("FAIL: rlcd_font_chars length\n");
        failures++;
    } else {
        buf[len] = '\0';
        if (strstr(buf, "墨") == NULL || strstr(buf, "座") == NULL || strchr(buf, 'a') != NULL) {
            printf("FAIL: rlcd_font_chars content\n");
            failures++;
        }
    }
    free(buf);

    if (failures == 0) {
        printf("all text check tests passed\n");
    }
    return failures ? 1 : 0;
}
