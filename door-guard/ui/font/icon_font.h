/*
 * icon_font.h — Lucide 图标字体（ISC）与图标码位
 *
 * 生成物：font/dg_font_icons_{32,56}.c（随仓库提交，构建机不需要 node）。
 * 源字体：font/lucide.ttf（Lucide 1.90.0 子集；post 表已修为 format 3）。
 * 重新生成：ui/font/gen.sh 末尾的图标字体段。
 *
 * 码位来自 lucide-static/font/codepoints.json；字符串是 UTF-8 字节，
 * 不是 LV_SYMBOL_*（那些在 Montserrat 字体里，不要混用）。
 */
#ifndef DG_ICON_FONT_H
#define DG_ICON_FONT_H

#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

LV_FONT_DECLARE(dg_font_icons_32);
LV_FONT_DECLARE(dg_font_icons_56);

#define DG_FONT_ICON     (&dg_font_icons_32)
#define DG_FONT_ICON_LG  (&dg_font_icons_56)

/* Lucide codepoints（U+E0xx–U+E5xx，42 个） */
#define DG_ICON_ARROW_LEFT        "\xEE\x81\x88" /* U+E048 */
#define DG_ICON_CAMERA            "\xEE\x81\xA4" /* U+E064 */
#define DG_ICON_CHECK             "\xEE\x81\xAC" /* U+E06C */
#define DG_ICON_CHEVRON_LEFT      "\xEE\x81\xAE" /* U+E06E */
#define DG_ICON_CHEVRON_RIGHT     "\xEE\x81\xAF" /* U+E06F */
#define DG_ICON_CLOCK             "\xEE\x82\x87" /* U+E087 */
#define DG_ICON_CREDIT_CARD       "\xEE\x82\xAA" /* U+E0AA */
#define DG_ICON_DATABASE          "\xEE\x82\xAD" /* U+E0AD */
#define DG_ICON_DELETE            "\xEE\x82\xAE" /* U+E0AE */
#define DG_ICON_DOWNLOAD          "\xEE\x82\xB2" /* U+E0B2 */
#define DG_ICON_GLOBE             "\xEE\x83\xA8" /* U+E0E8 */
#define DG_ICON_INFO              "\xEE\x83\xB9" /* U+E0F9 */
#define DG_ICON_LINK              "\xEE\x84\x82" /* U+E102 */
#define DG_ICON_LIST              "\xEE\x84\x86" /* U+E106 */
#define DG_ICON_LOCK              "\xEE\x84\x8B" /* U+E10B */
#define DG_ICON_MONITOR           "\xEE\x84\x9D" /* U+E11D */
#define DG_ICON_NETWORK           "\xEE\x84\xA5" /* U+E125 */
#define DG_ICON_PLUS              "\xEE\x84\xBD" /* U+E13D */
#define DG_ICON_POWER             "\xEE\x85\x80" /* U+E140 */
#define DG_ICON_REFRESH           "\xEE\x85\x85" /* U+E145 */
#define DG_ICON_ROTATE_CCW        "\xEE\x85\x88" /* U+E148 */
#define DG_ICON_SAVE              "\xEE\x85\x8D" /* U+E14D */
#define DG_ICON_SHIELD            "\xEE\x85\x98" /* U+E158 */
#define DG_ICON_SMILE             "\xEE\x85\xA4" /* U+E164 */
#define DG_ICON_SUN               "\xEE\x85\xB8" /* U+E178 */
#define DG_ICON_TRASH             "\xEE\x86\x8E" /* U+E18E */
#define DG_ICON_ALERT             "\xEE\x86\x93" /* U+E193 */
#define DG_ICON_UPLOAD            "\xEE\x86\x9E" /* U+E19E */
#define DG_ICON_USER              "\xEE\x86\x9F" /* U+E19F */
#define DG_ICON_USER_CHECK        "\xEE\x86\xA0" /* U+E1A0 */
#define DG_ICON_USERS             "\xEE\x86\xA4" /* U+E1A4 */
#define DG_ICON_WIFI              "\xEE\x86\xAE" /* U+E1AE */
#define DG_ICON_X                 "\xEE\x86\xB2" /* U+E1B2 */
#define DG_ICON_TIMER             "\xEE\x87\xA0" /* U+E1E0 */
#define DG_ICON_SHIELD_CHECK      "\xEE\x87\xBF" /* U+E1FF */
#define DG_ICON_SLIDERS           "\xEE\x8A\x9A" /* U+E29A */
#define DG_ICON_FINGERPRINT       "\xEE\x8B\x8B" /* U+E2CB */
#define DG_ICON_SCAN_FACE         "\xEE\x8D\xB1" /* U+E371 */
#define DG_ICON_ROUTER            "\xEE\x8E\xBF" /* U+E3BF */
#define DG_ICON_DOOR_OPEN         "\xEE\x8F\x96" /* U+E3D6 */
#define DG_ICON_KEY               "\xEE\x92\xA3" /* U+E4A3 */
#define DG_ICON_USER_PEN          "\xEE\x97\xBC" /* U+E5FC */

#ifdef __cplusplus
}
#endif

#endif /* DG_ICON_FONT_H */