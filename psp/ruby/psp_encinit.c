/*
 * Trimmed Ruby 3.1 encoding & transcoder initializer for Sony PSP.
 *
 * Keeps UTF-8, US-ASCII, ASCII-8BIT (built-in), Japanese (Shift_JIS, CP932 /
 * Windows-31J, EUC-JP), Western/European (ISO-8859-1, Windows-1250/1251/1252),
 * and UTF-16/UTF-32 while omitting ~3 MB of unused legacy CJK/EBCDIC/emoji
 * transcoder tables from RAM.
 */
#include <stdio.h>

#define init(func, name) { \
    extern void func(void); \
    ruby_init_ext(name, func); \
}

#define init_enc(name)   init(Init_##name, "enc/" #name ".so")
#define init_trans(name) init(Init_trans_##name, "enc/trans/" #name ".so")
#define provide(func, name) { \
    extern void Init_##func(void); \
    Init_##func(); \
    rb_provide(name ".so"); \
}

void ruby_init_ext(const char *name, void (*init_fn)(void));
void rb_provide(const char *feature);

void Init_enc(void)
{
    provide(encdb, "encdb");
    init_enc(euc_jp);
    init_enc(iso_8859_1);
    init_enc(shift_jis);
    init_enc(utf_16be);
    init_enc(utf_16le);
    init_enc(utf_32be);
    init_enc(utf_32le);
    init_enc(windows_31j);
    init_enc(windows_1250);
    init_enc(windows_1251);
    init_enc(windows_1252);

    provide(transdb, "trans/transdb");
    init_trans(escape);
    init_trans(japanese);
    init_trans(japanese_euc);
    init_trans(japanese_sjis);
    init_trans(single_byte);
    init_trans(utf_16_32);
}
