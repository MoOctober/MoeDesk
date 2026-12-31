#include "pet_layout.h"
/*
 * User settings in NVS, shared between the web console (writer) and the
 * screen / network code (readers).
 *
 * All text that can end up on the screen is checked against the bitmap font
 * and the width of the right-hand column before it is accepted, so a value
 * that passes pet_settings_check_* can always be drawn.
 */

#include "pet_settings.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "esp_log.h"
#include "nvs.h"

#include "rlcd.h"
#include "content_config.h"
#include "pet_config.h"

#define SETTINGS_NAMESPACE "moedesk"
static uint8_t layout_id;
static uint8_t random_quotes;
static uint32_t tiles[3];
static bool tiles_valid(const uint32_t v[3]){
    if(!v[0] && (v[1] || v[2]))return false;
    for(int i=0;i<3;i++)if(v[i] && ((v[i]-1)%512>399 || (v[i]-1)/512>299))return false;
    return true;
}
static uint32_t extra_display=0;
#define SETTINGS_KEY       "settings"

static const char *TAG = "pet_settings";

static pet_settings_t s_settings;
static SemaphoreHandle_t s_lock;

/* ------------------------------------------------------------------ */
/* helpers                                                            */
/* ------------------------------------------------------------------ */

/* Length in bytes of the UTF-8 character that starts at `p`. */
static size_t utf8_len(const char *p)
{
    unsigned char c = (unsigned char)p[0];
    size_t n = 1;
    if ((c & 0xE0) == 0xC0) {
        n = 2;
    } else if ((c & 0xF0) == 0xE0) {
        n = 3;
    } else if ((c & 0xF8) == 0xF0) {
        n = 4;
    }
    return n;
}

static void set_err(char *err, size_t err_len, const char *fmt, ...)
{
    if (err == NULL || err_len == 0) {
        return;
    }
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(err, err_len, fmt, ap);
    va_end(ap);
}

/* Rejects anything but printable ASCII. `max` excludes the NUL. */
static bool ascii_ok(const char *s, size_t min, size_t max, size_t *len_out)
{
    size_t n = strlen(s);
    if (n < min || n > max) {
        return false;
    }
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c < 0x20 || c > 0x7E) {
            return false;
        }
    }
    if (len_out != NULL) {
        *len_out = n;
    }
    return true;
}

static bool utf8_terminated(const char *s, size_t cap)
{
    for (size_t i = 0; i < cap; i++) {
        if (s[i] == '\0') {
            return true;
        }
    }
    return false;
}

/* ------------------------------------------------------------------ */
/* load / save                                                        */
/* ------------------------------------------------------------------ */

static void set_defaults(pet_settings_t *s)
{
    memset(s, 0, sizeof(*s));
    s->magic = PET_SETTINGS_MAGIC;
    s->version = PET_SETTINGS_VERSION;
    s->size = (uint16_t)sizeof(*s);

    snprintf(s->wifi_ssid, sizeof(s->wifi_ssid), "%s", PET_WIFI_SSID);
    snprintf(s->wifi_pass, sizeof(s->wifi_pass), "%s", PET_WIFI_PASSWORD);
    snprintf(s->character_name, sizeof(s->character_name), "%s",
             PET_CHARACTER_NAME);
    for (int i = 0; i < PET_QUOTE_COUNT; i++) {
        snprintf(s->quotes[i], sizeof(s->quotes[i]), "%s", PET_QUOTES[i]);
    }
    s->show_weather = 0;
    snprintf(s->ai_base_url, sizeof(s->ai_base_url), "%s", PET_AI_BASE_URL);
    snprintf(s->ai_model, sizeof(s->ai_model), "%s", PET_AI_MODEL);
    s->ai_api_key[0] = '\0';
}

/* Every string must be NUL terminated, otherwise one corrupt byte could make
 * the screen code read past the field. */
static bool strings_valid(const pet_settings_t *s)
{
    if (!utf8_terminated(s->wifi_ssid, sizeof(s->wifi_ssid)) ||
        !utf8_terminated(s->wifi_pass, sizeof(s->wifi_pass)) ||
        !utf8_terminated(s->admin_password, sizeof(s->admin_password)) ||
        !utf8_terminated(s->character_name, sizeof(s->character_name)) ||
        !utf8_terminated(s->ai_base_url, sizeof(s->ai_base_url)) ||
        !utf8_terminated(s->ai_model, sizeof(s->ai_model)) ||
        !utf8_terminated(s->ai_api_key, sizeof(s->ai_api_key))) {
        return false;
    }
    for (int i = 0; i < PET_QUOTE_COUNT; i++) {
        if (!utf8_terminated(s->quotes[i], sizeof(s->quotes[i]))) {
            return false;
        }
    }
    return true;
}

esp_err_t pet_settings_init(void)
{
    if (s_lock == NULL) {
        s_lock = xSemaphoreCreateMutex();
        if (s_lock == NULL) {
            return ESP_ERR_NO_MEM;
        }
    }

    pet_settings_t loaded={0};
    bool valid = false;

    nvs_handle_t nvs;
    esp_err_t err = nvs_open(SETTINGS_NAMESPACE, NVS_READONLY, &nvs);
    if (err == ESP_OK) {
        size_t len = sizeof(loaded);
        size_t bytes=sizeof tiles;
        if(nvs_get_blob(nvs,"tiles111",tiles,&bytes)!=ESP_OK || bytes!=sizeof tiles || !tiles_valid(tiles))
            memset(tiles,0,sizeof tiles);
        err = nvs_get_blob(nvs, SETTINGS_KEY, &loaded, &len);
        if (nvs_get_u8(nvs,"layout",&layout_id)!=ESP_OK || layout_id>2) layout_id=0;
        if(nvs_get_u8(nvs,"shuffle",&random_quotes)!=ESP_OK) random_quotes=0;
        if(nvs_get_u32(nvs,"display3",&extra_display)!=ESP_OK)extra_display=0;
        extra_display &= 1u;
        uint8_t combined;
        if(nvs_get_u8(nvs,"layout62",&combined)==ESP_OK && combined<=6 && (combined&3u)<=2){
            layout_id=combined&3u;extra_display=(combined>>2)&1u;
        }
        uint8_t theme;
        if(nvs_get_u8(nvs,"layout94",&theme)==ESP_OK && theme<128 && (theme&7u)<PET_HOME_LAYOUTS){
            layout_id=theme&7u;extra_display=theme>>3;
            uint8_t overlay=0;
            if(nvs_get_u8(nvs,"overlay1021",&overlay)==ESP_OK && overlay<=8)
                extra_display|=(uint32_t)overlay<<4;
        }
        uint8_t named=0;
        bool keep_name=nvs_get_u8(nvs,"name1011",&named)==ESP_OK && named==1;
        nvs_close(nvs);
        valid = (err == ESP_OK) && (len == sizeof(loaded) || len == sizeof(loaded)-128)
                && loaded.magic == PET_SETTINGS_MAGIC
                && loaded.version == PET_SETTINGS_VERSION
                && loaded.size == len
                && strings_valid(&loaded);
        // Adopt the requested name on upgrade, without writing during boot.
        if(valid && !keep_name)snprintf(loaded.character_name,sizeof loaded.character_name,"%s",PET_CHARACTER_NAME);
    }

    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (valid) {
        memcpy(&s_settings, &loaded, sizeof(loaded));
        s_settings.size=sizeof(s_settings);
    } else {
        ESP_LOGI(TAG, "no saved settings (err=%d), using defaults", err);
        set_defaults(&s_settings);
    }
    xSemaphoreGive(s_lock);
    return ESP_OK;
}

void pet_settings_get(pet_settings_t *out)
{
    if (out == NULL) {
        return;
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    memcpy(out, &s_settings, sizeof(*out));
    xSemaphoreGive(s_lock);
}

static esp_err_t commit_settings(bool name_changed)
{
    nvs_handle_t nvs;
    esp_err_t err = nvs_open(SETTINGS_NAMESPACE, NVS_READWRITE, &nvs);
    if (err != ESP_OK) {
        return err;
    }
    err = nvs_set_blob(nvs, SETTINGS_KEY, &s_settings, sizeof(s_settings));
    if(err==ESP_OK && name_changed)err=nvs_set_u8(nvs,"name1011",1);
    if (err == ESP_OK) {
        err = nvs_commit(nvs);
    }
    nvs_close(nvs);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "save failed: %s", esp_err_to_name(err));
    }
    return err;
}

/* ------------------------------------------------------------------ */
/* validation                                                         */
/* ------------------------------------------------------------------ */

esp_err_t pet_settings_commit(void){return commit_settings(false);}

/* Runs rlcd_text_check() and writes a message naming the bad character. */
static esp_err_t check_text(const char *label, const char *text, size_t max_chars,
                            char *err, size_t err_len)
{
    size_t count = 0;
    const char *bad = rlcd_text_check(text, max_chars, &count);
    if (bad != NULL && *bad != '\0') {
        char ch[5];
        size_t n = utf8_len(bad);
        if (n > 4) {
            n = 4;
        }
        memcpy(ch, bad, n);
        ch[n] = '\0';
        set_err(err, err_len, "%s里的“%s”屏幕无法显示，请换一个字", label, ch);
        return ESP_ERR_INVALID_ARG;
    }
    if (bad != NULL) {
        set_err(err, err_len, "%s最多 %u 个字", label, (unsigned)max_chars);
        return ESP_ERR_INVALID_ARG;
    }
    if (count == 0) {
        set_err(err, err_len, "%s不能为空", label);
        return ESP_ERR_INVALID_ARG;
    }
    return ESP_OK;
}

esp_err_t pet_settings_check_name(const char *name, char *err, size_t err_len)
{
    if (name == NULL) {
        set_err(err, err_len, "角色名不能为空");
        return ESP_ERR_INVALID_ARG;
    }
    return check_text("角色名", name, PET_SET_NAME_MAX_CHARS, err, err_len);
}

esp_err_t pet_settings_check_quote(int index, const char *quote, char *err,
                                   size_t err_len)
{
    if (index < 0 || index >= PET_QUOTE_COUNT) {
        set_err(err, err_len, "语录编号超出范围");
        return ESP_ERR_INVALID_ARG;
    }
    if (quote == NULL || strlen(quote) >= PET_SET_QUOTE_BYTES) {
        set_err(err, err_len, "第 %d 条语录太长", index + 1);
        return ESP_ERR_INVALID_ARG;
    }

    /* Split on '|' without copying: each field is checked on its own so the
     * separator itself does not need to be in the font. */
    const char *field[PET_SET_QUOTE_FIELDS_MAX];
    size_t flen[PET_SET_QUOTE_FIELDS_MAX];
    int n = 0;
    const char *p = quote;
    for (;;) {
        const char *sep = strchr(p, '|');
        if (n == PET_SET_QUOTE_FIELDS_MAX) {
            set_err(err, err_len, "第 %d 条语录最多三段：内容|内容|作者", index + 1);
            return ESP_ERR_INVALID_ARG;
        }
        field[n] = p;
        flen[n] = (sep == NULL) ? strlen(p) : (size_t)(sep - p);
        n++;
        if (sep == NULL) {
            break;
        }
        p = sep + 1;
    }

    const int body = (n > 1) ? n - 1 : 1;   /* the last field is the author */
    for (int i = 0; i < body; i++) {
        char buf[PET_SET_QUOTE_BYTES];
        memcpy(buf, field[i], flen[i]);
        buf[flen[i]] = '\0';
        char label[48];
        snprintf(label, sizeof(label), "第 %d 条语录第 %d 行", index + 1, i + 1);
        esp_err_t e = check_text(label, buf, PET_SET_QUOTE_BODY_CHARS, err, err_len);
        if (e != ESP_OK) {
            return e;
        }
    }
    if (n > 1) {
        char buf[PET_SET_QUOTE_BYTES];
        memcpy(buf, field[n - 1], flen[n - 1]);
        buf[flen[n - 1]] = '\0';
        char label[48];
        snprintf(label, sizeof(label), "第 %d 条语录的作者", index + 1);
        esp_err_t e = check_text(label, buf, PET_SET_QUOTE_AUTHOR_CHARS, err, err_len);
        if (e != ESP_OK) {
            return e;
        }
    }
    return ESP_OK;
}

esp_err_t pet_settings_check_wifi(const char *ssid, const char *pass,
                                  char *err, size_t err_len)
{
    size_t plen = 0;
    if (ssid == NULL || !ascii_ok(ssid, 1, PET_SET_SSID_BYTES - 1, NULL)) {
        set_err(err, err_len, "Wi-Fi 名称需为 1 到 32 个英文字符或数字");
        return ESP_ERR_INVALID_ARG;
    }
    if (pass == NULL) {
        pass = "";
    }
    if (!ascii_ok(pass, 0, PET_SET_PASS_BYTES - 1, &plen) ||
        (plen > 0 && plen < 8)) {
        set_err(err, err_len, "Wi-Fi 密码需为 8 到 64 个字符，开放网络请留空");
        return ESP_ERR_INVALID_ARG;
    }
    return ESP_OK;
}

esp_err_t pet_settings_check_password(const char *password, char *err,
                                      size_t err_len)
{
    if (password == NULL || !ascii_ok(password, 4, PET_SET_PASSWORD_BYTES - 1, NULL)) {
        set_err(err, err_len, "管理密码需为 4 到 32 个英文字符、数字或符号");
        return ESP_ERR_INVALID_ARG;
    }
    /* It travels in an HTTP header, so keep it free of spaces (the console
     * page applies the same rule). */
    for (const char *p = password; *p != '\0'; p++) {
        if ((unsigned char)*p <= 0x20) {
            set_err(err, err_len, "管理密码不能包含空格");
            return ESP_ERR_INVALID_ARG;
        }
    }
    return ESP_OK;
}

esp_err_t pet_settings_check_ai(const char *base_url, const char *model,
                                const char *api_key, char *err, size_t err_len)
{
    if (base_url != NULL && !ascii_ok(base_url, 0, PET_SET_URL_BYTES - 1, NULL)) {
        set_err(err, err_len, "API 地址只能包含英文字符，且不超过 128 个");
        return ESP_ERR_INVALID_ARG;
    }
    if (model != NULL && !ascii_ok(model, 0, PET_SET_MODEL_BYTES - 1, NULL)) {
        set_err(err, err_len, "模型名只能包含英文字符，且不超过 48 个");
        return ESP_ERR_INVALID_ARG;
    }
    if (api_key != NULL && !ascii_ok(api_key, 1, PET_SET_KEY_BYTES - 1, NULL)) {
        set_err(err, err_len, "API Key 只能包含英文字符，且不超过 256 个");
        return ESP_ERR_INVALID_ARG;
    }
    return ESP_OK;
}

/* ------------------------------------------------------------------ */
/* apply                                                              */
/* ------------------------------------------------------------------ */

static void copy_string(char *dst, size_t cap, const char *src)
{
    snprintf(dst, cap, "%s", src);
}

esp_err_t pet_settings_set_name(const char *name)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    char old[sizeof s_settings.character_name];
    memcpy(old,s_settings.character_name,sizeof old);
    copy_string(s_settings.character_name, sizeof(s_settings.character_name), name);
    esp_err_t err = commit_settings(true);
    if(err!=ESP_OK)memcpy(s_settings.character_name,old,sizeof old);
    xSemaphoreGive(s_lock);
    return err;
}

esp_err_t pet_settings_set_quote(int index, const char *quote)
{
    if (index < 0 || index >= PET_QUOTE_COUNT) {
        return ESP_ERR_INVALID_ARG;
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    copy_string(s_settings.quotes[index], sizeof(s_settings.quotes[index]), quote);
    esp_err_t err = pet_settings_commit();
    xSemaphoreGive(s_lock);
    return err;
}

esp_err_t pet_settings_set_show_weather(bool on)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_settings.show_weather = on ? 1 : 0;
    esp_err_t err = pet_settings_commit();
    xSemaphoreGive(s_lock);
    return err;
}

esp_err_t pet_settings_set_wifi(const char *ssid, const char *pass)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    copy_string(s_settings.wifi_ssid, sizeof(s_settings.wifi_ssid), ssid);
    copy_string(s_settings.wifi_pass, sizeof(s_settings.wifi_pass),
                pass != NULL ? pass : "");
    esp_err_t err = pet_settings_commit();
    xSemaphoreGive(s_lock);
    return err;
}

esp_err_t pet_settings_set_ai(const char *base_url, const char *model,
                              const char *api_key)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (base_url != NULL) {
        if(strcmp(s_settings.ai_base_url,base_url)!=0) memset(s_settings.ai_api_key,0,sizeof s_settings.ai_api_key);
        copy_string(s_settings.ai_base_url, sizeof(s_settings.ai_base_url), base_url);
    }
    if (model != NULL) {
        copy_string(s_settings.ai_model, sizeof(s_settings.ai_model), model);
    }
    if (api_key != NULL) {
        if (api_key[0] == '\0') {
            memset(s_settings.ai_api_key,0,sizeof s_settings.ai_api_key);
        } else {
            copy_string(s_settings.ai_api_key, sizeof(s_settings.ai_api_key), api_key);
        }
    }
    esp_err_t err = pet_settings_commit();
    xSemaphoreGive(s_lock);
    return err;
}

esp_err_t pet_settings_set_password(const char *password)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    copy_string(s_settings.admin_password, sizeof(s_settings.admin_password), password);
    esp_err_t err = pet_settings_commit();
    xSemaphoreGive(s_lock);
    return err;
}

bool pet_settings_password_is_set(void)
{
    return s_settings.admin_password[0] != '\0';
}

bool pet_settings_password_ok(const char *attempt)
{
    if (attempt == NULL) {
        return false;
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    bool ok = strcmp(s_settings.admin_password, attempt) == 0;
    xSemaphoreGive(s_lock);
    return ok;
}

uint8_t pet_settings_layout(void) {
    xSemaphoreTake(s_lock, portMAX_DELAY);
    uint8_t id=layout_id;
    xSemaphoreGive(s_lock);
    return id;
}
static esp_err_t layout_save_locked(uint8_t id,uint32_t cycle){
    nvs_handle_t h;
    esp_err_t e=nvs_open(SETTINGS_NAMESPACE,NVS_READWRITE,&h);
    if(e==ESP_OK){
        e=nvs_set_u8(h,"layout94",id|((cycle&15u)<<3));
        if(e==ESP_OK)e=nvs_set_u8(h,"overlay1021",cycle>>4);
        if(e==ESP_OK)e=nvs_commit(h);
        nvs_close(h);
    }
    if(e==ESP_OK){layout_id=id;extra_display=cycle;}
    return e;
}
esp_err_t pet_settings_set_layout(uint8_t id){
    if(id>=PET_HOME_LAYOUTS)return ESP_ERR_INVALID_ARG;
    xSemaphoreTake(s_lock,portMAX_DELAY);
    esp_err_t e=layout_save_locked(id,extra_display);
    xSemaphoreGive(s_lock);return e;
}
esp_err_t pet_settings_apply_layout(uint8_t id){
    if(id>=PET_HOME_LAYOUTS)return ESP_ERR_INVALID_ARG;
    xSemaphoreTake(s_lock,portMAX_DELAY);
    esp_err_t e=layout_save_locked(id,extra_display&~1u);
    xSemaphoreGive(s_lock);return e;
}
bool pet_random_quotes(void){
    xSemaphoreTake(s_lock,portMAX_DELAY);
    bool on=random_quotes!=0;
    xSemaphoreGive(s_lock);
    return on;
}
esp_err_t pet_set_random_quotes(bool on){
    xSemaphoreTake(s_lock,portMAX_DELAY);
    nvs_handle_t h;
    esp_err_t e=nvs_open(SETTINGS_NAMESPACE,NVS_READWRITE,&h);
    if(e==ESP_OK){
        e=nvs_set_u8(h,"shuffle",on);
        if(e==ESP_OK)e=nvs_commit(h);
        if(e==ESP_OK)random_quotes=on;
        nvs_close(h);
    }
    xSemaphoreGive(s_lock);
    return e;
}

uint32_t pet_extra_display(void){
    xSemaphoreTake(s_lock,portMAX_DELAY);
    uint32_t v=extra_display;
    xSemaphoreGive(s_lock);return v;
}
esp_err_t pet_set_extra_display(uint32_t v){
    if(v>143)return ESP_ERR_INVALID_ARG;
    xSemaphoreTake(s_lock,portMAX_DELAY);
    esp_err_t e=layout_save_locked(layout_id,v);
    xSemaphoreGive(s_lock);return e;
}

void pet_tiles_get(uint32_t out[3]){
    xSemaphoreTake(s_lock,portMAX_DELAY);
    memcpy(out,tiles,sizeof tiles);
    xSemaphoreGive(s_lock);
}
esp_err_t pet_tiles_set(const uint32_t values[3]){
    if(!tiles_valid(values))return ESP_ERR_INVALID_ARG;
    xSemaphoreTake(s_lock,portMAX_DELAY);
    esp_err_t e=ESP_OK;
    if(memcmp(tiles,values,sizeof tiles)){
        nvs_handle_t h;
        e=nvs_open(SETTINGS_NAMESPACE,NVS_READWRITE,&h);
        if(e==ESP_OK){
            e=nvs_set_blob(h,"tiles111",values,sizeof tiles);
            if(e==ESP_OK)e=nvs_commit(h);
            nvs_close(h);
        }
        if(e==ESP_OK)memcpy(tiles,values,sizeof tiles);
    }
    xSemaphoreGive(s_lock);
    return e;
}
