/*
 * test_i18n.c — i18n 一致性测试(Phase 5;此测试不过 Phase 永不通过)
 *
 * 自动化三查:
 *   1. 扫描 ui/ 全部源码的 `_("...")` 键,断言 zh-CN/en-US 两份 json 全覆盖
 *   2. 字符串字面量里的裸中文(未经 _() 包裹)必须为 0
 *   3. zh-CN 全部键的字符在生成字体 dg_font_cn_16 / dg_font_cn_40 中都有字形
 */
#include "cJSON.h"
#include "dg_test.h"
#include "font/icon_font.h"
#include "lvgl.h"
#include "theme.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef DG_SOURCE_DIR
#define DG_SOURCE_DIR "."
#endif

#define MAX_KEYS 512
static char s_keys[MAX_KEYS][128];
static int s_key_cnt = 0;

/* ---------- 源码扫描 ---------- */

static bool utf8_cjk(const unsigned char *p, int32_t *cp)
{
    unsigned char c = p[0];
    if ((c & 0xE0) == 0xC0 && (p[1] & 0xC0) == 0x80) {
        *cp = ((c & 0x1F) << 6) | (p[1] & 0x3F);
        return *cp >= 0x80;
    }
    if ((c & 0xF0) == 0xE0 && (p[1] & 0xC0) == 0x80 && (p[2] & 0xC0) == 0x80) {
        *cp = ((c & 0x0F) << 12) | ((p[1] & 0x3F) << 6) | (p[2] & 0x3F);
        return *cp >= 0x2E80;               /* CJK 部首/汉字区起 */
    }
    return false;
}

/** 扫描单个 .c 文件(按行):
 *  - 提取 _("...") 键
 *  - 跳过 DG_LOG 行(约定:日志调用保持单行,是开发者向文案而非 UI label)
 *  - 其余行中字符串字面量含 CJK = 裸中文未包裹,计数失败 */
static void scan_file(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) {
        printf("  无法打开 %s\n", path);
        dg_fail++;
        return;
    }
    char line[4096];
    int lineno = 0;
    while (fgets(line, sizeof(line), f)) {
        lineno++;

        if (strstr(line, "DG_LOG"))
            continue;

        /* 提取 _("...") */
        const char *p = line;
        while ((p = strstr(p, "_(")) != NULL) {
            const char *q = p + 2;
            while (*q == ' ' || *q == '\t')
                q++;
            if (*q == '"') {
                q++;
                char key[128];
                size_t k = 0;
                while (*q && *q != '"' && k < sizeof(key) - 1)
                    key[k++] = *q++;
                key[k] = '\0';
                if (*q == '"' && k > 0) {
                    bool dup = false;
                    for (int i = 0; i < s_key_cnt; i++) {
                        if (!strcmp(s_keys[i], key))
                            dup = true;
                    }
                    if (!dup && s_key_cnt < MAX_KEYS)
                        snprintf(s_keys[s_key_cnt++], 128, "%s", key);
                }
            }
            p += 2;
        }

        /* 裸中文:抹掉 _("...") 片段后,行内剩余字符串字面量含 CJK 即违规 */
        char scrub[4096];
        snprintf(scrub, sizeof(scrub), "%s", line);
        p = scrub;
        while ((p = strstr(p, "_(")) != NULL) {
            char *q = strchr(p, '"');
            if (!q)
                break;
            char *e = strchr(q + 1, '"');
            if (!e)
                break;
            memset(q, ' ', (size_t)(e - q + 1));
            p = e + 1;
        }
        bool in_str = false;
        for (size_t i = 0; i < strlen(scrub); i++) {
            char c = scrub[i];
            if (c == '"' && (i == 0 || scrub[i - 1] != '\\'))
                in_str = !in_str;
            if (in_str && (unsigned char)c >= 0x80) {
                int32_t cp;
                if (utf8_cjk((unsigned char *)&scrub[i], &cp)) {
                    printf("  裸中文(未 _() 包裹): %s:%d\n", path, lineno);
                    dg_fail++;
                    break;
                }
            }
        }
    }
    fclose(f);
}

static void scan_dir(const char *dir)
{
    DIR *d = opendir(dir);
    if (!d)
        return;
    struct dirent *ent;
    while ((ent = readdir(d)) != NULL) {
        if (ent->d_name[0] == '.')
            continue;
        char full[512];
        snprintf(full, sizeof(full), "%s/%s", dir, ent->d_name);
        if (ent->d_type == DT_DIR) {
            if (!strcmp(ent->d_name, "font"))
                continue;                     /* 生成的字库:中文字形非文案 */
            scan_dir(full);                   /* 递归子目录(pages/ 等) */
            continue;
        }
        if (strstr(ent->d_name, ".c"))
            scan_file(full);
    }
    closedir(d);
}

/** 检查一段文本的全部 CJK 字符在指定字体中有字形 */
static void font_check_one(const lv_font_t *font, const char *fname, const char *text)
{
    if (!text)
        return;
    for (const unsigned char *p = (const unsigned char *)text; *p; p++) {
        int32_t cp;
        if (!utf8_cjk(p, &cp))
            continue;
        lv_font_glyph_dsc_t dsc;
        if (!lv_font_get_glyph_dsc(font, &dsc, (uint32_t)cp, 0)) {
            printf("  字体 %s 缺字形 U+%04X (文本: %s)\n", fname, cp, text);
            dg_fail++;
        }
        p += 2;
    }
}

/** 正文 16 档与标题 40 档都要覆盖(40 档只渲染语言表字集,2026-12-12 起纳入检查) */
static void font_check_text(const char *text)
{
    font_check_one(&dg_font_cn_16, "16", text);
    font_check_one(&dg_font_cn_40, "40", text);
}

/** 取 UTF-8 串首字符的码位(图标宏只含一个 PUA 字符) */
static uint32_t utf8_first_cp(const char *s)
{
    const unsigned char *p = (const unsigned char *)s;
    if ((p[0] & 0xE0) == 0xC0)
        return ((p[0] & 0x1Fu) << 6) | (p[1] & 0x3Fu);
    if ((p[0] & 0xF0) == 0xE0)
        return ((p[0] & 0x0Fu) << 12) | ((p[1] & 0x3Fu) << 6) | (p[2] & 0x3Fu);
    if ((p[0] & 0xF8) == 0xF0)
        return ((p[0] & 0x07u) << 18) | ((p[1] & 0x3Fu) << 12) |
               ((p[2] & 0x3Fu) << 6) | (p[3] & 0x3Fu);
    return p[0];
}

/** 图标字体覆盖:42 个 DG_ICON_* 宏在 32/56 两档都必须有字形 */
static void icon_font_check(void)
{
    static const char *const icons[] = {
        DG_ICON_ARROW_LEFT, DG_ICON_CAMERA, DG_ICON_CHECK, DG_ICON_CHEVRON_LEFT,
        DG_ICON_CHEVRON_RIGHT, DG_ICON_CLOCK, DG_ICON_CREDIT_CARD, DG_ICON_DATABASE,
        DG_ICON_DELETE, DG_ICON_DOWNLOAD, DG_ICON_GLOBE, DG_ICON_INFO,
        DG_ICON_LINK, DG_ICON_LIST, DG_ICON_LOCK, DG_ICON_MONITOR,
        DG_ICON_NETWORK, DG_ICON_PLUS, DG_ICON_POWER, DG_ICON_REFRESH,
        DG_ICON_ROTATE_CCW, DG_ICON_SAVE, DG_ICON_SHIELD, DG_ICON_SMILE,
        DG_ICON_SUN, DG_ICON_TRASH, DG_ICON_ALERT, DG_ICON_UPLOAD,
        DG_ICON_USER, DG_ICON_USER_CHECK, DG_ICON_USERS, DG_ICON_WIFI,
        DG_ICON_X, DG_ICON_TIMER, DG_ICON_SHIELD_CHECK, DG_ICON_SLIDERS,
        DG_ICON_FINGERPRINT, DG_ICON_SCAN_FACE, DG_ICON_ROUTER, DG_ICON_DOOR_OPEN,
        DG_ICON_KEY, DG_ICON_USER_PEN,
    };
    for (size_t i = 0; i < sizeof(icons) / sizeof(icons[0]); i++) {
        uint32_t cp = utf8_first_cp(icons[i]);
        lv_font_glyph_dsc_t dsc;
        if (!lv_font_get_glyph_dsc(&dg_font_icons_32, &dsc, cp, 0)) {
            printf("  图标字体 32 缺字形 U+%04X\n", cp);
            dg_fail++;
        }
        if (!lv_font_get_glyph_dsc(&dg_font_icons_56, &dsc, cp, 0)) {
            printf("  图标字体 56 缺字形 U+%04X\n", cp);
            dg_fail++;
        }
    }
}

/** 用户姓名可含 Latin-1/Extended-A 与常用标点;三档正文字体都要覆盖 */
static void latin_font_check(void)
{
    static const uint32_t cps[] = { 0x015B /* ś */, 0x0144 /* ń */, 0x0142 /* ł */,
                                    0x00B7 /* · */, 0x2013 /* – */, 0x2014 /* — */ };
    const lv_font_t *fonts[] = { &dg_font_cn_16, &dg_font_cn_26, &dg_font_cn_30 };
    for (size_t f = 0; f < sizeof(fonts) / sizeof(fonts[0]); f++) {
        for (size_t i = 0; i < sizeof(cps) / sizeof(cps[0]); i++) {
            lv_font_glyph_dsc_t dsc;
            if (!lv_font_get_glyph_dsc(fonts[f], &dsc, cps[i], 0)) {
                printf("  正文字体缺 Latin/标点字形 U+%04X\n", cps[i]);
                dg_fail++;
            }
        }
    }
}

int main(void)
{
    /* 1. 扫描 ui 根与 widgets 子目录(新子目录在此登记) */
    scan_dir(DG_SOURCE_DIR "/ui");
    scan_dir(DG_SOURCE_DIR "/ui/widgets");
    printf("[I18N] 提取键 %d 个\n", s_key_cnt);
    DG_CHECK(s_key_cnt >= 10);              /* 源码标签规模底线,防扫描失效静默通过 */

    /* 2. 两份 json 全覆盖 */
    char p1[256], p2[256];
    snprintf(p1, sizeof(p1), "%s/ui/lang/zh-CN.json", DG_SOURCE_DIR);
    snprintf(p2, sizeof(p2), "%s/ui/lang/en-US.json", DG_SOURCE_DIR);
    FILE *f1 = fopen(p1, "rb"), *f2 = fopen(p2, "rb");
    DG_CHECK(f1 && f2);
    /* 语言表持续增长:8KB 静态缓冲已溢出(207 键 ~11KB),截断 → cJSON 解析
     * 失败 → 下方 NULL 解引用段错误(2026-10-01 实测) */
    static char b1[65536], b2[65536];
    size_t n1 = f1 ? fread(b1, 1, sizeof(b1) - 1, f1) : 0;
    size_t n2 = f2 ? fread(b2, 1, sizeof(b2) - 1, f2) : 0;
    if (f1) fclose(f1);
    if (f2) fclose(f2);
    b1[n1] = b2[n2] = '\0';
    cJSON *zh = cJSON_Parse(b1), *en = cJSON_Parse(b2);
    DG_CHECK(zh && en);
    if (!zh || !en) {
        printf("  语言表解析失败(截断/语法?),zh=%p en=%p\n",
               (void *)zh, (void *)en);
        return 1;
    }

    for (int i = 0; i < s_key_cnt; i++) {
        const cJSON *vz = cJSON_GetObjectItemCaseSensitive(zh, s_keys[i]);
        const cJSON *ve = cJSON_GetObjectItemCaseSensitive(en, s_keys[i]);
        if (!cJSON_IsString(vz) || !vz->valuestring[0]) {
            printf("  缺 zh-CN 键: %s\n", s_keys[i]);
            dg_fail++;
        }
        if (!cJSON_IsString(ve) || !ve->valuestring[0]) {
            printf("  缺 en-US 键: %s\n", s_keys[i]);
            dg_fail++;
        }
    }

    /* 3. 字体字形覆盖:json 全部键值 + 源码提取键,CJK 字符逐一检查 */
    lv_init();
    icon_font_check();
    latin_font_check();
    for (const cJSON *node = zh->child; node; node = node->next) {
        if (!cJSON_IsString(node) || !node->string)
            continue;
        font_check_text(node->string);
        if (node->valuestring)
            font_check_text(node->valuestring);
    }
    for (int i = 0; i < s_key_cnt; i++)
        font_check_text(s_keys[i]);

    cJSON_Delete(zh);
    cJSON_Delete(en);
    DG_TEST_EXIT();
}
