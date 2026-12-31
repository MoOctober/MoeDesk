#include "pet_layout.h"
#include "pet_ai.h"
#include "pet_art.h"
#include "pet_http.h"

#include <inttypes.h>
#include <errno.h>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#include "pet_storage_path.h"
#include "pet_media.h"
#include "pet_office.h"
#include "pet_history.h"
#include "pet_history_json.h"
#include "pet_frame_alloc.h"
#include "pet_health.h"
#include "pet_clock_input.h"
#include "esp_ota_ops.h"
#include "esp_app_desc.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "cJSON.h"

#include "rlcd.h"
#include "content_config.h"
#include "pet_config.h"
#include "pet_app.h"
#include "pet_net.h"
#include "pet_sdcard.h"
#include "pet_settings.h"
#include "pet_daily.h"

/* Console page, embedded from console/ by main/CMakeLists.txt. */
extern const uint8_t index_html_start[] asm("_binary_index_html_start");
extern const uint8_t index_html_end[] asm("_binary_index_html_end");
extern const uint8_t app_js_start[] asm("_binary_app_js_start");
extern const uint8_t app_js_end[] asm("_binary_app_js_end");
extern const uint8_t style_css_start[] asm("_binary_style_css_start");
extern const uint8_t style_css_end[] asm("_binary_style_css_end");

extern const uint8_t lyrics_js_start[] asm("_binary_lyrics_js_start");
extern const uint8_t lyrics_js_end[] asm("_binary_lyrics_js_end");

#define PASSWORD_HEADER   "X-MoeDesk-Password"
#define BODY_MAX          4096
#define STATUS_TEXT_MAX   128

static const char *TAG = "pet_http";

/* ------------------------------------------------------------------ */
/* request / response helpers                                         */
/* ------------------------------------------------------------------ */

static esp_err_t send_json(httpd_req_t *req, cJSON *root, int status)
{
    char *text = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (text == NULL) {
        return httpd_resp_send_500(req);
    }
    const char *status_text = "400 Bad Request";
    if (status == 200) {
        status_text = "200 OK";
    } else if (status == 409) {
        status_text = "409 Conflict";
    } else if (status == 401) {
        status_text = "401 Unauthorized";
    }
    httpd_resp_set_status(req, status_text);
    httpd_resp_set_type(req, "application/json; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    esp_err_t err = httpd_resp_sendstr(req, text);
    free(text);
    return err;
}

static esp_err_t send_error(httpd_req_t *req, int status, const char *message)
{
    ESP_LOGW(TAG, "method=%d %s -> %d %s", (int)req->method, req->uri,
             status, message);
    cJSON *root = cJSON_CreateObject();
    cJSON_AddStringToObject(root, "error", message);
    return send_json(req, root, status);
}

/* {"ok":true} - the plain acknowledgement most POST handlers return. */
static esp_err_t send_ok(httpd_req_t *req)
{
    cJSON *root = cJSON_CreateObject();
    cJSON_AddBoolToObject(root, "ok", true);
    return send_json(req, root, 200);
}

static esp_err_t send_unauthorized(httpd_req_t *req)
{
    cJSON *root = cJSON_CreateObject();
    cJSON_AddStringToObject(root, "error",
                            pet_settings_password_is_set() ? "unauthorized"
                                                           : "password_not_set");
    return send_json(req, root, 401);
}

/* True when the request carries the management password. */
static bool authorized(httpd_req_t *req)
{
    /* httpd_req_get_hdr_value_str() returns ESP_OK, or a negative error when
     * the header is missing or does not fit (esp_http_server.h). */
    char password[PET_SET_PASSWORD_BYTES];
    esp_err_t err = httpd_req_get_hdr_value_str(req, PASSWORD_HEADER, password,
                                                sizeof(password));
    if (err != ESP_OK) {
        return false;
    }
    password[sizeof(password) - 1] = '\0';
    return pet_settings_password_ok(password);
}

/* Every /api handler except /api/auth calls this first. Before a password
 * exists nothing else may be used, so the console always starts with the
 * "set a password" step. */
static esp_err_t guard(httpd_req_t *req)
{
    if (!pet_settings_password_is_set() || !authorized(req)) {
        (void)send_unauthorized(req);
        return ESP_FAIL;
    }
    return ESP_OK;
}

/* Reads and parses a JSON object body. */
static esp_err_t read_json(httpd_req_t *req, cJSON **out)
{
    *out = NULL;
    if (req->content_len > BODY_MAX) {
        return ESP_ERR_INVALID_SIZE;
    }
    char *buf = (char *)malloc(req->content_len + 1);
    if (buf == NULL) {
        return ESP_ERR_NO_MEM;
    }
    size_t received = 0;
    while (received < req->content_len) {
        int r = httpd_req_recv(req, buf + received, req->content_len - received);
        if (r == HTTPD_SOCK_ERR_TIMEOUT) {
            free(buf); return ESP_FAIL;
        }
        if (r <= 0) {
            free(buf);
            return ESP_FAIL;
        }
        received += (size_t)r;
    }
    buf[received] = '\0';
    *out = cJSON_Parse(buf);
    free(buf);
    if (*out == NULL || !cJSON_IsObject(*out)) {
        cJSON_Delete(*out);
        *out = NULL;
        return ESP_ERR_INVALID_RESPONSE;
    }
    return ESP_OK;
}

/* Parses the body or answers with 400. */
static bool body_ok(httpd_req_t *req, cJSON **out)
{
    esp_err_t err = read_json(req, out);
    if (err == ESP_OK) {
        return true;
    }
    (void)send_error(req, 400, "请求内容不是有效的 JSON");
    return false;
}

static const char *get_string(const cJSON *obj, const char *name)
{
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(obj, name);
    return (item != NULL && cJSON_IsString(item) && item->valuestring != NULL)
               ? item->valuestring : NULL;
}

/* 0 = not present, 1 = read into *out, -1 = present but not true/false. */
static int get_bool(const cJSON *obj, const char *name, bool *out)
{
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(obj, name);
    if (item == NULL) {
        return 0;
    }
    if (cJSON_IsBool(item)) {
        *out = cJSON_IsTrue(item);
        return 1;
    }
    if (cJSON_IsNumber(item)) {
        *out = item->valueint != 0;
        return 1;
    }
    return -1;
}

static esp_err_t send_embedded(httpd_req_t *req, const uint8_t *start,
                               const uint8_t *end, const char *type)
{
    httpd_resp_set_type(req, type);
    /* The console changes with firmware updates; never serve a stale copy. */
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, (const char *)start, (size_t)(end - start));
}

/* ------------------------------------------------------------------ */
/* console page                                                       */
/* ------------------------------------------------------------------ */

static esp_err_t page_handler(httpd_req_t *req)
{
    return send_embedded(req, index_html_start, index_html_end,
                         "text/html; charset=utf-8");
}

static esp_err_t app_js_handler(httpd_req_t *req)
{
    return send_embedded(req, app_js_start, app_js_end,
                         "application/javascript; charset=utf-8");
}

static esp_err_t lyrics_js_handler(httpd_req_t *req){
    return send_embedded(req,lyrics_js_start,lyrics_js_end,"application/javascript; charset=utf-8");
}
static esp_err_t style_css_handler(httpd_req_t *req)
{
    return send_embedded(req, style_css_start, style_css_end, "text/css; charset=utf-8");
}

static esp_err_t favicon_handler(httpd_req_t *req)
{
    httpd_resp_set_status(req, "204 No Content");
    return httpd_resp_send(req, NULL, 0);
}

/* ------------------------------------------------------------------ */
/* password                                                           */
/* ------------------------------------------------------------------ */

static esp_err_t auth_get_handler(httpd_req_t *req)
{
    cJSON *root = cJSON_CreateObject();
    cJSON_AddBoolToObject(root, "password_set", pet_settings_password_is_set());
    return send_json(req, root, 200);
}

/* First use: {"password"}. Later changes need the current password in the
 * header. */
static esp_err_t auth_password_post_handler(httpd_req_t *req)
{
    if (pet_settings_password_is_set() && !authorized(req)) {
        return send_unauthorized(req);
    }
    cJSON *body = NULL;
    if (!body_ok(req, &body)) {
        return ESP_FAIL;
    }
    const char *password = get_string(body, "password");
    char err[STATUS_TEXT_MAX];
    if (password == NULL) {
        cJSON_Delete(body);
        return send_error(req, 400, "缺少管理密码");
    }
    /* `password` points into the parsed body: use it before cJSON_Delete(). */
    esp_err_t e = pet_settings_check_password(password, err, sizeof(err));
    if (e == ESP_OK) {
        e = pet_settings_set_password(password);
    }
    cJSON_Delete(body);
    if (e != ESP_OK) {
        return (e == ESP_ERR_INVALID_ARG) ? send_error(req, 400, err)
                                          : httpd_resp_send_500(req);
    }
    ESP_LOGI(TAG, "console password changed");
    return send_ok(req);
}

/* ------------------------------------------------------------------ */
/* status                                                             */
/* ------------------------------------------------------------------ */

static const char *page_name(pet_page_t page)
{
    switch (page) {
    case PET_PAGE_CLOCK: return "clock";
    case PET_PAGE_LYRICS: return "lyrics";
    case PET_PAGE_DAILY: return "daily";
    case PET_PAGE_WALLPAPER: return "wallpaper";
    case PET_PAGE_WORK: return "work";
    case PET_PAGE_NETWORK: return "network";
    case PET_PAGE_PC: return "pc";
    default:            return "home";
    }
}

static void add_health(cJSON *root){
    pet_health_t h;
    pet_health_read(&h);
    cJSON *item=cJSON_AddObjectToObject(root,"health");
    if(!item)return;
    cJSON_AddNumberToObject(item,"boot",h.boot);
    cJSON_AddNumberToObject(item,"up",h.up);
    cJSON_AddNumberToObject(item,"free",h.free);
    cJSON_AddNumberToObject(item,"low",h.low);
    cJSON_AddNumberToObject(item,"largest",h.largest);
    cJSON_AddNumberToObject(item,"sd",h.sd);
    cJSON_AddNumberToObject(item,"io",h.io);
    cJSON_AddNumberToObject(item,"miss",h.miss);
    cJSON_AddNumberToObject(item,"wr",h.wr);
}
static esp_err_t status_get_handler(httpd_req_t *req)
{
    esp_err_t e = guard(req);
    if (e != ESP_OK) {
        return e;
    }

    pet_state_t dev;
    pet_app_device_state(&dev);
    pet_net_status_t net;
    pet_net_get_status(&net);
    pet_settings_t settings;
    pet_settings_get(&settings);

    cJSON *root = cJSON_CreateObject();

    add_health(root);
    cJSON *device = cJSON_AddObjectToObject(root, "device");
    cJSON_AddStringToObject(device, "name", "MoeDesk");
    cJSON_AddStringToObject(device, "version", MOEDESK_VERSION);
    cJSON_AddNumberToObject(device, "uptime_s",
                            (double)(esp_timer_get_time() / 1000000));
    cJSON_AddNumberToObject(device, "free_heap", (double)esp_get_free_heap_size());

    cJSON *wifi = cJSON_AddObjectToObject(root, "wifi");
    cJSON_AddBoolToObject(wifi, "started", net.started);
    cJSON_AddBoolToObject(wifi, "connected", net.connected);
    cJSON_AddBoolToObject(wifi, "ap_active", net.ap_active);
    cJSON_AddBoolToObject(wifi, "has_network", net.has_network);
    cJSON_AddStringToObject(wifi, "ssid", net.sta_ssid);
    cJSON_AddNumberToObject(wifi, "rssi", net.rssi);
    cJSON_AddStringToObject(wifi, "ip", net.sta_ip);
    cJSON_AddStringToObject(wifi, "ap_ssid", net.ap_ssid);
    cJSON_AddStringToObject(wifi, "ap_ip", net.ap_ip);

    cJSON *battery = cJSON_AddObjectToObject(root, "battery");
    cJSON_AddBoolToObject(battery, "valid", dev.battery.valid);
    cJSON_AddNumberToObject(battery, "percent", dev.battery.percent);

    cJSON *time = cJSON_AddObjectToObject(root, "time");
    cJSON_AddBoolToObject(time, "valid", dev.time_valid);
    if (dev.time_valid) {
        cJSON_AddNumberToObject(time, "year", 2000 + dev.time.year);
        cJSON_AddNumberToObject(time, "month", dev.time.mon);
        cJSON_AddNumberToObject(time, "day", dev.time.day);
        cJSON_AddNumberToObject(time, "hour", dev.time.hour);
        cJSON_AddNumberToObject(time, "minute", dev.time.min);
    }

    cJSON *weather = cJSON_AddObjectToObject(root, "weather");
    cJSON_AddBoolToObject(weather, "valid", dev.weather_valid);
    cJSON_AddNumberToObject(weather, "temp_c", dev.temp_c);
    cJSON_AddNumberToObject(weather, "humidity", dev.humidity_pct);

    cJSON *sd = cJSON_AddObjectToObject(root, "sd");
    cJSON_AddBoolToObject(sd, "available", pet_sdcard_available());

    cJSON_AddStringToObject(root, "page", page_name(pet_app_page()));
    media_nav_t nav;media_nav_get(&nav);
    cJSON *enabled=cJSON_AddArrayToObject(root,"enabled_pages");
    for(unsigned i=0;i<nav.count;i++)cJSON_AddItemToArray(enabled,cJSON_CreateString(page_name(nav.order[i])));
    cJSON_AddNumberToObject(root,"layout",dev.layout);
    lyric_mode_t lm=pet_lyrics_get(NULL,NULL);
    cJSON_AddStringToObject(root,"lyrics",lm==LYRIC_PLAYING?"playing":lm==LYRIC_PAUSED?"paused":"waiting");

    lyric_source_t policy,owner;
    pet_lyrics_sources(&policy,&owner);
    cJSON_AddStringToObject(root,"lyrics_policy",lyrics_source_name(policy));
    cJSON_AddStringToObject(root,"lyrics_source",owner==LYRIC_AUTO?"none":lyrics_source_name(owner));
    cJSON *ai = cJSON_AddObjectToObject(root, "ai");
    cJSON_AddBoolToObject(ai, "configured", settings.ai_api_key[0] != '\0' &&
                                             settings.ai_base_url[0] != '\0' &&
                                             settings.ai_model[0] != '\0');

    return send_json(req, root, 200);
}

/* ------------------------------------------------------------------ */
/* settings                                                           */
/* ------------------------------------------------------------------ */

static esp_err_t settings_get_handler(httpd_req_t *req)
{
    esp_err_t e = guard(req);
    if (e != ESP_OK) {
        return e;
    }
    pet_settings_t s;
    pet_settings_get(&s);

    cJSON *root = cJSON_CreateObject();

    cJSON *character = cJSON_AddObjectToObject(root, "character");
    cJSON_AddStringToObject(character, "name", s.character_name);
    cJSON *quotes = cJSON_AddArrayToObject(character, "quotes");
    for (int i = 0; i < PET_QUOTE_COUNT; i++) {
        cJSON_AddItemToArray(quotes, cJSON_CreateString(s.quotes[i]));
    }

    cJSON *display = cJSON_AddObjectToObject(root, "display");
    cJSON_AddBoolToObject(display, "show_weather", s.show_weather != 0);
    cJSON_AddNumberToObject(display,"layout",pet_settings_layout());
    cJSON_AddBoolToObject(display,"shuffle",pet_random_quotes());
    uint32_t extra=pet_extra_display();
    cJSON_AddBoolToObject(display,"cycle",extra&1);
    cJSON_AddNumberToObject(display,"clock_hide",(extra>>1)&7);
    cJSON_AddNumberToObject(display,"overlay",extra>>4);
    uint32_t tiles[3];pet_tiles_get(tiles);
    cJSON *positions=cJSON_AddArrayToObject(display,"tiles");
    if(positions)for(int i=0;i<3;i++)cJSON_AddItemToArray(positions,cJSON_CreateNumber(tiles[i]));

    cJSON *ai = cJSON_AddObjectToObject(root, "ai");
    cJSON_AddStringToObject(ai, "base_url", s.ai_base_url);
    cJSON_AddStringToObject(ai, "model", s.ai_model);
    cJSON_AddBoolToObject(ai, "api_key_set", s.ai_api_key[0] != '\0');

    cJSON *wifi = cJSON_AddObjectToObject(root, "wifi");
    cJSON_AddStringToObject(wifi, "ssid", s.wifi_ssid);

    cJSON_AddNumberToObject(root, "quote_count", PET_QUOTE_COUNT);
    return send_json(req, root, 200);
}

/* Partial update: every field that is present is checked first, and nothing
 * is saved unless all of them pass. */
static esp_err_t settings_put_handler(httpd_req_t *req)
{
    esp_err_t e = guard(req);
    if (e != ESP_OK) {
        return e;
    }
    cJSON *body = NULL;
    if (!body_ok(req, &body)) {
        return ESP_FAIL;
    }
    char err[STATUS_TEXT_MAX];
    esp_err_t result = ESP_OK;

    const cJSON *character = cJSON_GetObjectItemCaseSensitive(body, "character");
    const char *name = NULL;
    cJSON *quotes = NULL;
    if (character != NULL) {
        name = get_string(character, "name");
        quotes = cJSON_GetObjectItemCaseSensitive(character, "quotes");
        if (name != NULL) {
            result = pet_settings_check_name(name, err, sizeof(err));
        }
        if (result == ESP_OK && quotes != NULL) {
            if (!cJSON_IsArray(quotes) || cJSON_GetArraySize(quotes) != PET_QUOTE_COUNT) {
                snprintf(err, sizeof(err), "需要提供全部 %d 条语录", PET_QUOTE_COUNT);
                result = ESP_ERR_INVALID_ARG;
            } else {
                int i = 0;
                const cJSON *q = NULL;
                cJSON_ArrayForEach(q, quotes) {
                    const char *text = (q != NULL && cJSON_IsString(q)) ? q->valuestring : NULL;
                    result = pet_settings_check_quote(i, text != NULL ? text : "", err,
                                                      sizeof(err));
                    if (result != ESP_OK) {
                        break;
                    }
                    i++;
                }
            }
        }
    }

    int layout=-1;
    uint32_t extra=pet_extra_display();bool extra_changed=false,move_tiles=false;uint32_t tiles[3]={0};
    bool shuffle=false; int shuffle_state=0;
    bool show_weather = false;
    bool has_show_weather = false;
    const cJSON *display = cJSON_GetObjectItemCaseSensitive(body, "display");
    if (result == ESP_OK && display != NULL) {
        bool flag=false;
        int f=get_bool(display,"cycle",&flag);
        if(f>0){extra=(extra&~1u)|(flag?1u:0u);extra_changed=true;}
        if(f<0){result=ESP_ERR_INVALID_ARG;snprintf(err,sizeof err,"轮换参数无效");}
        const cJSON *hidden=cJSON_GetObjectItemCaseSensitive(display,"clock_hide");
        if(hidden){
            if(!cJSON_IsNumber(hidden)||hidden->valuedouble!=hidden->valueint||hidden->valueint<0||hidden->valueint>7){
                result=ESP_ERR_INVALID_ARG;snprintf(err,sizeof err,"时钟设置无效");
            }else{extra=(extra&~14u)|((uint32_t)hidden->valueint<<1);extra_changed=true;}
        }
        const cJSON *coords=cJSON_GetObjectItemCaseSensitive(display,"tiles");
        if(coords){
            move_tiles=cJSON_IsArray(coords)&&cJSON_GetArraySize(coords)==3;
            for(int i=0;move_tiles&&i<3;i++){
                const cJSON *v=cJSON_GetArrayItem(coords,i);
                move_tiles=cJSON_IsNumber(v)&&v->valuedouble==v->valueint&&v->valueint>=0&&v->valueint<=153488;
                if(move_tiles)tiles[i]=v->valueint;
                if(tiles[i]&&(tiles[i]-1)%512>399)move_tiles=false;
            }
            if(!move_tiles||(!tiles[0]&&(tiles[1]||tiles[2]))){
                result=ESP_ERR_INVALID_ARG;snprintf(err,sizeof err,"布局坐标无效");
            }
        }
        const cJSON *overlay=cJSON_GetObjectItemCaseSensitive(display,"overlay");
        if(overlay){
            if(!cJSON_IsNumber(overlay)||overlay->valuedouble!=overlay->valueint||overlay->valueint<0||overlay->valueint>8){
                result=ESP_ERR_INVALID_ARG;snprintf(err,sizeof err,"壁纸时钟选项无效");
            }else{extra=(extra&15u)|((uint32_t)overlay->valueint<<4);extra_changed=true;}
        }
        shuffle_state=get_bool(display,"shuffle",&shuffle);
        if(shuffle_state<0){result=ESP_ERR_INVALID_ARG;snprintf(err,sizeof err,"随机模式参数错误");}
        const cJSON *l=cJSON_GetObjectItemCaseSensitive(display,"layout");
        if (l) {
            if (!cJSON_IsNumber(l) || l->valuedouble!=l->valueint || l->valueint<0 || l->valueint>=PET_HOME_LAYOUTS) {
                snprintf(err,sizeof(err),"首页布局只能选 0–6");
                result=ESP_ERR_INVALID_ARG;
            } else layout=l->valueint;
        }
        int state = get_bool(display, "show_weather", &show_weather);
        if (state < 0) {
            snprintf(err, sizeof(err), "show_weather 需为 true 或 false");
            result = ESP_ERR_INVALID_ARG;
        }
        has_show_weather = state > 0;
    }

    const cJSON *ai = cJSON_GetObjectItemCaseSensitive(body, "ai");
    const char *base_url = NULL;
    const char *model = NULL;
    const char *api_key = NULL;
    bool clear_key = false;
    bool has_clear = false;
    if (result == ESP_OK && ai != NULL) {
        base_url = get_string(ai, "base_url");
        model = get_string(ai, "model");
        api_key = get_string(ai, "api_key");
        int state = get_bool(ai, "clear_api_key", &clear_key);
        if (state < 0) {
            snprintf(err, sizeof(err), "clear_api_key 需为 true 或 false");
            result = ESP_ERR_INVALID_ARG;
        }
        has_clear = state > 0;
        if (api_key != NULL && api_key[0] == '\0') {
            api_key = NULL;       /* empty = leave the stored key alone */
        }
        if(result==ESP_OK)result = pet_settings_check_ai(base_url, model, api_key, err, sizeof(err));
    }

    if (result != ESP_OK) {
        cJSON_Delete(body);
        return send_error(req, 400, err);
    }

    if (name != NULL) {
        result = pet_settings_set_name(name);
    }
    if (result == ESP_OK && quotes != NULL) {
        int i = 0;
        const cJSON *q = NULL;
        cJSON_ArrayForEach(q, quotes) {
            result = pet_settings_set_quote(i, q->valuestring);
            if (result != ESP_OK) {
                break;
            }
            i++;
        }
    }
    if(result==ESP_OK && extra_changed)result=pet_set_extra_display(extra);
    if(result==ESP_OK && move_tiles)result=pet_tiles_set(tiles);
    if(result==ESP_OK && shuffle_state>0)result=pet_set_random_quotes(shuffle);
    if (result==ESP_OK && layout>=0) result=pet_settings_set_layout(layout);
    if (result == ESP_OK && has_show_weather) {
        result = pet_settings_set_show_weather(show_weather);
    }
    if (result == ESP_OK && ai != NULL) {
        if (has_clear && clear_key) {
            result = pet_settings_set_ai(NULL, NULL, "");
        }
        if (result == ESP_OK && (base_url != NULL || model != NULL || api_key != NULL)) {
            result = pet_settings_set_ai(base_url, model, api_key);
        }
        if (result == ESP_OK) {
            /* The key must not reach the log; say only that it changed. */
            ESP_LOGI(TAG, "AI settings updated%s",
                     api_key != NULL ? " (new API key stored)" : "");
        }
    }
    cJSON_Delete(body);

    if (result != ESP_OK) {
        return httpd_resp_send_500(req);
    }
    return settings_get_handler(req);
}

/* Every character the screen can draw, as plain UTF-8 text. The console uses
 * it to flag unsupported input while the user types. */
static esp_err_t font_chars_get_handler(httpd_req_t *req)
{
    esp_err_t e = guard(req);
    if (e != ESP_OK) {
        return e;
    }
    size_t len = rlcd_font_chars(NULL, 0);
    char *buf = (char *)malloc(len + 1);
    if (buf == NULL) {
        return httpd_resp_send_500(req);
    }
    (void)rlcd_font_chars(buf, len);
    buf[len] = '\0';
    httpd_resp_set_type(req, "text/plain; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    e = httpd_resp_send(req, buf, len);
    free(buf);
    return e;
}

/* ------------------------------------------------------------------ */
/* network and device                                                 */
/* ------------------------------------------------------------------ */

static esp_err_t wifi_post_handler(httpd_req_t *req)
{
    esp_err_t e = guard(req);
    if (e != ESP_OK) {
        return e;
    }
    cJSON *body = NULL;
    if (!body_ok(req, &body)) {
        return ESP_FAIL;
    }
    const char *ssid = get_string(body, "ssid");
    const char *pass = get_string(body, "password");
    char err[STATUS_TEXT_MAX];
    e = pet_settings_check_wifi(ssid, pass, err, sizeof(err));
    if (e != ESP_OK) {
        cJSON_Delete(body);
        return send_error(req, 400, err);
    }

    /* ssid / pass point into the parsed body: use them before freeing it. */
    char ip[PET_NET_IP_MAX] = "0.0.0.0";
    e = pet_net_set_wifi(ssid, pass != NULL ? pass : "", ip, sizeof(ip));
    cJSON_Delete(body);

    cJSON *root = cJSON_CreateObject();
    if (e == ESP_OK) {
        ESP_LOGI(TAG, "Wi-Fi switched to a new network, address %s", ip);
        cJSON_AddBoolToObject(root, "ok", true);
        cJSON_AddStringToObject(root, "ip", ip);
    } else {
        ESP_LOGW(TAG, "new Wi-Fi network did not connect: %s", esp_err_to_name(e));
        cJSON_AddBoolToObject(root, "ok", false);
        cJSON_AddStringToObject(root, "error",
                                "无法连接到这个 Wi-Fi，请检查名称和密码");
    }
    return send_json(req, root, 200);
}

static esp_err_t reboot_post_handler(httpd_req_t *req)
{
    esp_err_t e = guard(req);
    if (e != ESP_OK) {
        return e;
    }
    e = send_ok(req);
    /* Give the browser a moment to read the answer before the link drops. */
    vTaskDelay(pdMS_TO_TICKS(300));
    ESP_LOGI(TAG, "rebooting from the web console");
    esp_restart();
    return e;
}

/* ------------------------------------------------------------------ */
/* start                                                              */
/* ------------------------------------------------------------------ */
static esp_err_t screen_get_handler(httpd_req_t *req){
    if(guard(req)!=ESP_OK)return ESP_FAIL;
    size_t n=RLCD_WIDTH*RLCD_HEIGHT/8;
    uint8_t *frame=pet_frame_alloc(n);
    if(!frame)return httpd_resp_send_500(req);
    if(!pet_app_screen_frame(frame,n)){free(frame);return send_error(req,409,"屏幕尚未就绪");}
    httpd_resp_set_type(req,"application/octet-stream");
    httpd_resp_set_hdr(req,"Cache-Control","no-store");
    esp_err_t e=httpd_resp_send(req,(const char *)frame,n);
    free(frame);
    return e;
}
/* Authenticated, read-only candidate render. POST accepts the page selector
 * but never calls pet_app_select or changes settings. */
static esp_err_t preview_post_handler(httpd_req_t *req){
    if(guard(req)!=ESP_OK)return ESP_FAIL;
    cJSON *b=NULL;
    if(!body_ok(req,&b))return ESP_FAIL;
    const char *name=get_string(b,"page");
    pet_page_t page=PET_PAGE_COUNT;
    if(name){
        if(!strcmp(name,"home"))page=PET_PAGE_HOME;
        else if(!strcmp(name,"clock"))page=PET_PAGE_CLOCK;
        else if(!strcmp(name,"lyrics"))page=PET_PAGE_LYRICS;
        else if(!strcmp(name,"daily"))page=PET_PAGE_DAILY;
        else if(!strcmp(name,"wallpaper"))page=PET_PAGE_WALLPAPER;
        else if(!strcmp(name,"work"))page=PET_PAGE_WORK;
        else if(!strcmp(name,"network"))page=PET_PAGE_NETWORK;
        else if(!strcmp(name,"pc"))page=PET_PAGE_PC;
    }
    const cJSON *theme=cJSON_GetObjectItemCaseSensitive(b,"layout");
    int layout=-1;
    if(theme){
        if(page!=PET_PAGE_HOME||!cJSON_IsNumber(theme)||theme->valuedouble!=theme->valueint||theme->valueint<0||theme->valueint>=PET_HOME_LAYOUTS){cJSON_Delete(b);return send_error(req,400,"无效候选首页");}
        layout=theme->valueint;
    }
    cJSON_Delete(b);
    if(page==PET_PAGE_COUNT)return send_error(req,400,"不支持的候选页面");
    size_t n=RLCD_WIDTH*RLCD_HEIGHT/8;
    uint8_t *frame=pet_frame_alloc(n);
    if(!frame)return httpd_resp_send_500(req);
    if(!(layout>=0?pet_app_preview_layout((unsigned)layout,frame,n):pet_app_preview_frame(page,frame,n))){free(frame);return send_error(req,409,"候选画面暂不可用");}
    httpd_resp_set_type(req,"application/octet-stream");
    httpd_resp_set_hdr(req,"Cache-Control","no-store");
    esp_err_t e=httpd_resp_send(req,(const char *)frame,n);
    free(frame);return e;
}
static esp_err_t page_handler_put(httpd_req_t *req){
    if(guard(req)!=ESP_OK)return ESP_FAIL;
    cJSON *b=NULL;
    if(!body_ok(req,&b))return ESP_FAIL;
    const char *name=get_string(b,"page");
    pet_page_t page=PET_PAGE_COUNT;
    if(name){
        if(!strcmp(name,"home"))page=PET_PAGE_HOME;
        else if(!strcmp(name,"clock"))page=PET_PAGE_CLOCK;
        else if(!strcmp(name,"lyrics"))page=PET_PAGE_LYRICS;
        else if(!strcmp(name,"daily"))page=PET_PAGE_DAILY;
        else if(!strcmp(name,"wallpaper"))page=PET_PAGE_WALLPAPER;
        else if(!strcmp(name,"work"))page=PET_PAGE_WORK;
        else if(!strcmp(name,"network"))page=PET_PAGE_NETWORK;
        else if(!strcmp(name,"pc"))page=PET_PAGE_PC;
    }
    cJSON_Delete(b);
    if(page==PET_PAGE_COUNT)return send_error(req,400,"不支持的页面");
    return pet_app_select(page)?send_ok(req):send_error(req,409,"该页面已隐藏，请先启用");
}
static esp_err_t lyrics_source_handler(httpd_req_t *req){
    if(guard(req)!=ESP_OK)return ESP_FAIL;
    cJSON *b=NULL;
    if(!body_ok(req,&b))return ESP_FAIL;
    lyric_source_t policy;
    bool valid=lyrics_source_parse(get_string(b,"source"),&policy)&&policy!=LYRIC_LEGACY;
    cJSON_Delete(b);
    if(!valid||!pet_lyrics_select(policy))return send_error(req,400,"歌词来源无效");
    return send_ok(req);
}
static esp_err_t lyrics_handler(httpd_req_t *req){
    if(guard(req)!=ESP_OK)return ESP_FAIL;
    lyric_source_t source=LYRIC_LEGACY;
    char id[LYRIC_CLIENT_LEN+1]={0},name[12]={0};
    size_t sl=httpd_req_get_hdr_value_len(req,"X-Lyrics-Source"),il=httpd_req_get_hdr_value_len(req,"X-Lyrics-Client");
    if(!sl&&!il)strcpy(id,"legacy"); // P3 compatibility in auto mode.
    else if(!sl||!il||httpd_req_get_hdr_value_str(req,"X-Lyrics-Source",name,sizeof name)!=ESP_OK||
        httpd_req_get_hdr_value_str(req,"X-Lyrics-Client",id,sizeof id)!=ESP_OK||
        !lyrics_source_parse(name,&source)||source==LYRIC_LEGACY||!lyrics_client_valid(source,id))
        return send_error(req,400,"歌词来源或客户端编号无效");
    if(req->method==HTTP_DELETE){
        if(req->content_len)return send_error(req,400,"清除请求不应包含内容");
        return pet_lyrics_set(source,id,LYRIC_WAITING,NULL)?send_ok(req):send_error(req,409,"歌词由其他客户端占用");
    }
    char mode[12]={0};
    if(req->content_len!=LYRIC_BYTES ||
       httpd_req_get_hdr_value_str(req,"X-Lyrics-State",mode,sizeof mode)!=ESP_OK ||
       (strcmp(mode,"playing") && strcmp(mode,"paused")))
        return send_error(req,400,"歌词帧长度或状态无效");
    uint8_t *bits=malloc(LYRIC_BYTES);
    if(!bits)return httpd_resp_send_500(req);
    for(size_t pos=0;pos<LYRIC_BYTES;){
        int n=httpd_req_recv(req,(char*)bits+pos,LYRIC_BYTES-pos);
        if(n<=0){free(bits);return ESP_FAIL;}
        pos+=n;
    }
    bool ok=pet_lyrics_set(source,id,!strcmp(mode,"playing")?LYRIC_PLAYING:LYRIC_PAUSED,bits);
    free(bits);
    return ok?send_ok(req):send_error(req,409,"歌词由其他客户端占用或来源被锁定");
}
static esp_err_t art_handler(httpd_req_t *req){
    if(guard(req)!=ESP_OK)return ESP_FAIL;
    char slot[4];
    if(httpd_req_get_hdr_value_str(req,"X-Art-Slot",slot,sizeof slot)!=ESP_OK ||
       slot[0]<'0'||slot[0]>'2'||slot[1])return send_error(req,400,"请选择立绘位置");
    unsigned id=slot[0]-'0';
    size_t n=req->content_len;
    bool clear=req->method==HTTP_DELETE;
    if(n!=(clear?0:(id==2?4512:5460)))return send_error(req,400,"位图大小错误");
    uint8_t *buf=n?malloc(n):NULL;
    if(n&&!buf)return httpd_resp_send_500(req);
    for(size_t pos=0;pos<n;){
        int got=httpd_req_recv(req,(char *)buf+pos,n-pos);
        if(got<=0){free(buf);return ESP_FAIL;}
        pos+=got;
    }
    esp_err_t e=art_store(id,buf,n);
    free(buf);
    return e==ESP_OK?send_ok(req):send_error(req,400,"立绘保存失败，请检查 P2 分区表和可用空间");
}
static esp_err_t daily_get_handler(httpd_req_t *req){
    if(guard(req)!=ESP_OK)return ESP_FAIL;
    daily_view_t d;pet_daily_get(&d);
    cJSON *root=cJSON_CreateObject(),*cfg=cJSON_AddObjectToObject(root,"config");
    cJSON_AddBoolToObject(cfg,"enabled",d.config.enabled);
    cJSON_AddNumberToObject(cfg,"minute",d.config.minute);
    cJSON_AddNumberToObject(cfg,"mode",d.config.mode);
    cJSON_AddStringToObject(cfg,"preference",d.config.preference);
    cJSON_AddNumberToObject(cfg,"count",d.config.count);
    cJSON_AddStringToObject(cfg,"custom_topic",d.config.custom_topic);
    cJSON *categories=cJSON_AddArrayToObject(cfg,"categories");
    for(unsigned i=0;i<DAILY_TYPE_COUNT;i++)if(d.config.categories&(1u<<i))cJSON_AddItemToArray(categories,cJSON_CreateString(daily_type_id(i)));
    cJSON_AddNumberToObject(root,"date",d.date);
    cJSON_AddNumberToObject(root,"attempt_date",d.attempt_date);
    if(d.tokens)cJSON_AddNumberToObject(root,"tokens",d.tokens);
    cJSON_AddBoolToObject(root,"busy",d.busy);
    cJSON_AddNumberToObject(root,"offline_bytes",pet_daily_offline_size());
    cJSON_AddStringToObject(root,"message",d.message);
    cJSON *items=cJSON_AddArrayToObject(root,"items");
    if(d.date)for(unsigned i=0;i<d.item_count;i++){
        cJSON *row=cJSON_CreateObject();cJSON_AddStringToObject(row,"type",daily_type_id(d.items[i].type));
        cJSON_AddStringToObject(row,"title",d.items[i].title);
        cJSON_AddStringToObject(row,"reason",d.items[i].reason);cJSON_AddItemToArray(items,row);
    }
    return send_json(req,root,200);
}
static esp_err_t daily_put_handler(httpd_req_t *req){
    if(guard(req)!=ESP_OK)return ESP_FAIL;
    cJSON *b=NULL;if(!body_ok(req,&b))return ESP_FAIL;
    const char *pref=get_string(b,"preference"),*topic=get_string(b,"custom_topic");
    const cJSON *minute=cJSON_GetObjectItemCaseSensitive(b,"minute"),*count=cJSON_GetObjectItemCaseSensitive(b,"count");
    cJSON *categories=cJSON_GetObjectItemCaseSensitive(b,"categories"),*row=NULL;
    bool enabled=false;unsigned mask=0;
    if(!pref||strlen(pref)>=DAILY_PREF_BYTES||!topic||strlen(topic)>=DAILY_CUSTOM_BYTES||
       !cJSON_IsBool(cJSON_GetObjectItemCaseSensitive(b,"enabled"))||get_bool(b,"enabled",&enabled)!=1||
       !cJSON_IsNumber(minute)||minute->valuedouble!=minute->valueint||minute->valueint<0||minute->valueint>1439||
       !cJSON_IsNumber(count)||count->valuedouble!=count->valueint||!daily_count_valid(count->valueint)||
       !cJSON_IsArray(categories)){
        cJSON_Delete(b);return send_error(req,400,"推荐设置无效：请检查分类、数量、时间及字节长度");
    }
    cJSON_ArrayForEach(row,categories){
        unsigned i;
        for(i=0;i<DAILY_TYPE_COUNT;i++)if(cJSON_IsString(row)&&!strcmp(row->valuestring,daily_type_id(i)))break;
        if(i==DAILY_TYPE_COUNT||!(DAILY_ALLOWED_MASK&(1u<<i))||(mask&(1u<<i))){cJSON_Delete(b);return send_error(req,400,"推荐分类无效或重复");}
        mask|=1u<<i;
    }
    const cJSON *mode=cJSON_GetObjectItemCaseSensitive(b,"mode");
    if(mode&&(!cJSON_IsNumber(mode)||mode->valuedouble!=mode->valueint||mode->valueint<0||mode->valueint>2)){cJSON_Delete(b);return send_error(req,400,"内容来源无效");}
    daily_config_t cfg={.mode=mode?mode->valueint:0,.enabled=enabled,.minute=minute->valueint,.categories=mask,.count=count->valueint};
    memcpy(cfg.preference,pref,strlen(pref)+1);memcpy(cfg.custom_topic,topic,strlen(topic)+1);cJSON_Delete(b);
    esp_err_t e=pet_daily_configure(&cfg);
    if(e!=ESP_OK)return send_error(req,e==ESP_ERR_INVALID_ARG?400:e==ESP_ERR_INVALID_STATE?409:500,e==ESP_ERR_INVALID_ARG?"请至少选择一项分类，自定义分类需填写主题":"生成中或设置保存失败");
    return daily_get_handler(req);
}
static esp_err_t daily_post_handler(httpd_req_t *req){
    if(guard(req)!=ESP_OK)return ESP_FAIL;
    if(pet_daily_refresh()!=ESP_OK)return send_error(req,409,"请启用推荐并校时，确认所选内容来源可用；两次请求至少间隔60秒");
    return send_ok(req);
}
static esp_err_t layout_handler(httpd_req_t *req){
    if(guard(req)!=ESP_OK)return ESP_FAIL;
    cJSON *b=NULL;if(!body_ok(req,&b))return ESP_FAIL;
    const cJSON *v=cJSON_GetObjectItemCaseSensitive(b,"layout");
    if(!cJSON_IsNumber(v)||v->valuedouble!=v->valueint||v->valueint<0||v->valueint>=PET_HOME_LAYOUTS){
        cJSON_Delete(b);return send_error(req,400,"无效首页样式");
    }
    uint8_t id=v->valueint;cJSON_Delete(b);
    /* Explicit selection is fixed: manual apply cancels automatic rotation. */
    if(pet_settings_apply_layout(id)!=ESP_OK)
        return send_error(req,500,"保存失败，请重新读取设备状态");
    (void)pet_app_select(PET_PAGE_HOME);return send_ok(req);
}
static esp_err_t ai_handler(httpd_req_t *req){
    if(guard(req)!=ESP_OK)return ESP_FAIL;
    if(!pet_net_connected())return send_error(req,400,"请先联网");
    cJSON *b=NULL;
    if(!body_ok(req,&b))return ESP_FAIL;
    bool balance=cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(b,"balance"));
    const char *prompt=get_string(b,"prompt");
    if(!balance&&(!prompt||!*prompt||strlen(prompt)>1200)){
        cJSON_Delete(b);return send_error(req,400,"请输入不超过 1200 字节的问题");
    }
    const char *err=NULL;
    cJSON *result=pet_ai_request(balance,prompt,&err);
    cJSON_Delete(b);
    return result?send_json(req,result,200):send_error(req,400,err);
}

/* SD file manager. All requests use the same management-password guard.
 * Only the mounted card is exposed, never SPI flash or NVS. */
#define SD_TRANSFER_MAX (16U * 1024U * 1024U)
#define SD_PAGE_SIZE 32
#define SD_PATH_HEADER "X-MoeDesk-Path"

static esp_err_t storage_post_handler(httpd_req_t *req)
{
    if (guard(req) != ESP_OK) return ESP_FAIL;
    cJSON *body;
    if (!body_ok(req, &body)) return ESP_FAIL;
    const char *op = get_string(body, "op");
    char full[PET_SD_FULL_MAX], dst[PET_SD_FULL_MAX];
    const char *path = get_string(body, "path");
    cJSON *result = NULL;
    const char *error = NULL;
    int status = 400;
    if (!op) error = "缺少操作";
    else if (!strcmp(op,"info")) {
        uint64_t total=0, free_bytes=0;
        bool mounted=pet_sdcard_available();
        bool ok=mounted && pet_sdcard_space(&total,&free_bytes);
        result=cJSON_CreateObject();
        cJSON_AddBoolToObject(result,"mounted",mounted);
        cJSON_AddBoolToObject(result,"space_ok",ok);
        cJSON_AddNumberToObject(result,"total",(double)total);
        cJSON_AddNumberToObject(result,"free",(double)free_bytes);
        cJSON_AddNumberToObject(result,"transfer_max",SD_TRANSFER_MAX);
    } else if (!pet_sdcard_available()) error="SD 卡未挂载；关机检查卡后重启";
    else if (!pet_storage_path(path,full,!strcmp(op,"list"))) error="无效路径或禁止操作根目录";
    else if (!strcmp(op,"list")) {
        cJSON *pos=cJSON_GetObjectItemCaseSensitive(body,"offset");
        unsigned offset=0;
        if(pos && (!cJSON_IsNumber(pos)||pos->valuedouble<0||pos->valuedouble>1000000||
                   pos->valuedouble!=(double)pos->valueint)) error="无效分页";
        else {
            if(pos)offset=(unsigned)pos->valueint;
            DIR *dir=opendir(full);
            if(!dir)error="无法读取目录";
            else {
                result=cJSON_CreateObject();
                cJSON *entries=cJSON_AddArrayToObject(result,"entries");
                struct dirent *ent; unsigned seen=0,count=0; bool more=false;
                errno=0;
                while((ent=readdir(dir))!=NULL){
                    if(!strcmp(ent->d_name,".")||!strcmp(ent->d_name,".."))continue;
                    if(seen++<offset)continue;
                    if(count==SD_PAGE_SIZE){more=true;break;}
                    char child[PET_SD_FULL_MAX+256];
                    int n=snprintf(child,sizeof child,"%s/%s",full,ent->d_name);
                    struct stat st;
                    bool known=n>0&&(size_t)n<sizeof child&&stat(child,&st)==0;
                    cJSON *item=cJSON_CreateObject();
                    cJSON_AddStringToObject(item,"name",ent->d_name);
                    cJSON_AddBoolToObject(item,"dir",known&&S_ISDIR(st.st_mode));
                    cJSON_AddBoolToObject(item,"known",known);
                    cJSON_AddNumberToObject(item,"size",known?(double)st.st_size:0);
                    cJSON_AddItemToArray(entries,item);count++;
                    errno=0;
                }
                if(!more&&errno){cJSON_Delete(result);result=NULL;error="读取目录中断";}
                closedir(dir);
                if(result){cJSON_AddBoolToObject(result,"more",more);cJSON_AddNumberToObject(result,"next",offset+count);}
            }
        }
    } else {
        struct stat st;
        if(!strcmp(op,"mkdir")){
            if(mkdir(full,0775)!=0)error="创建失败（同名目录、无效名称或卡不可写）";
        } else if(!strcmp(op,"delete")){
            if(stat(full,&st)!=0)error="找不到文件";
            else if((S_ISDIR(st.st_mode)?rmdir(full):unlink(full))!=0)error="删除失败（目录必须为空）";
        } else if(!strcmp(op,"rename")){
            if(!pet_storage_path(get_string(body,"dest"),dst,false))error="目标路径无效";
            else if(stat(dst,&st)==0){error="目标已存在，禁止覆盖";status=409;}
            else if(errno!=ENOENT || rename(full,dst)!=0)error="重命名失败";
        } else error="不支持的操作";
    }
    cJSON_Delete(body);
    if(error)return send_error(req,status,error);
    if(!result)media_touch();
    return result?send_json(req,result,200):send_ok(req);
}

static bool storage_file_path(httpd_req_t *req,char full[PET_SD_FULL_MAX])
{
    char encoded[PET_SD_PATH_MAX*3+1], virtual_path[PET_SD_PATH_MAX+1];
    if(httpd_req_get_hdr_value_str(req,SD_PATH_HEADER,encoded,sizeof encoded)!=ESP_OK||
        !pet_storage_decode(encoded,virtual_path)||!pet_storage_path(virtual_path,full,false)){
        send_error(req,400,"文件路径无效");return false;
    }
    return true;
}

static esp_err_t storage_file_handler(httpd_req_t *req)
{
    if(guard(req)!=ESP_OK)return ESP_FAIL;
    if(!pet_sdcard_available())return send_error(req,400,"SD 卡未挂载");
    char full[PET_SD_FULL_MAX];
    if(!storage_file_path(req,full))return ESP_FAIL;
    struct stat st;
    if(req->method==HTTP_GET){
        if(stat(full,&st)!=0||!S_ISREG(st.st_mode))return send_error(req,400,"文件不存在");
        if(st.st_size<0||(uint64_t)st.st_size>SD_TRANSFER_MAX)return send_error(req,400,"单文件下载上限 16 MiB，请用读卡器");
        FILE *f=fopen(full,"rb");
        if(!f)return send_error(req,400,"无法打开文件");
        char *buf=malloc(4096);
        if(!buf){fclose(f);return send_error(req,400,"内存不足");}
        httpd_resp_set_type(req,"application/octet-stream");
        httpd_resp_set_hdr(req,"Content-Disposition","attachment");
        httpd_resp_set_hdr(req,"Cache-Control","no-store");
        httpd_resp_set_hdr(req,"X-Content-Type-Options","nosniff");
        char size[32];snprintf(size,sizeof size,"%llu",(unsigned long long)st.st_size);
        httpd_resp_set_hdr(req,"X-MoeDesk-Size",size);
        esp_err_t err=ESP_OK;size_t total=0,n;
        while((n=fread(buf,1,4096,f))>0){
            total+=n;err=httpd_resp_send_chunk(req,buf,n);
            if(err!=ESP_OK)break;
        }
        if(ferror(f)||total!=(size_t)st.st_size)err=ESP_FAIL;
        fclose(f);free(buf);
        return err==ESP_OK?httpd_resp_send_chunk(req,NULL,0):err;
    }
    if(req->content_len>SD_TRANSFER_MAX)return send_error(req,400,"单文件上传上限 16 MiB");
    if(stat(full,&st)==0)return send_error(req,409,"同名文件已存在，禁止覆盖");
    if(errno!=ENOENT)return send_error(req,400,"无法检查目标");
    uint64_t total=0,free_bytes=0;
    if(!pet_sdcard_space(&total,&free_bytes)||req->content_len>free_bytes)
        return send_error(req,400,"SD 卡空间不足或无法读取");
    char tmp[PET_SD_FULL_MAX+32];
    const char *slash=strrchr(full,'/');
    snprintf(tmp,sizeof tmp,"%.*s/MD%08lx.TMP",(int)(slash-full),full,(unsigned long)(esp_timer_get_time()&0xffffffffU));
    if(stat(tmp,&st)==0||errno!=ENOENT)return send_error(req,409,"临时文件冲突，请重试");
    FILE *f=fopen(tmp,"wb");
    if(!f)return send_error(req,400,"无法创建临时文件");
    char *buf=malloc(4096);
    bool ok=buf!=NULL;size_t received=0;
    while(ok&&received<req->content_len){
        size_t want=req->content_len-received;if(want>4096)want=4096;
        int n=httpd_req_recv(req,buf,want);
        if(n<=0||fwrite(buf,1,(size_t)n,f)!=(size_t)n){ok=false;break;}
        received+=(size_t)n;
    }
    free(buf);
    if(fflush(f)!=0)ok=false;
    if(fclose(f)!=0)ok=false;
    if(ok&&(stat(full,&st)==0||errno!=ENOENT))ok=false;
    if(ok&&rename(tmp,full)==0){media_touch();return send_ok(req);}
    unlink(tmp);
    return send_error(req,400,"上传未完成，未覆盖原文件");
}

static int media_page_id(const char *name){
    if(name)for(unsigned i=0;i<PET_PAGE_COUNT;i++)if(!strcmp(name,page_name(i)))return (int)i;
    return -1;
}
static bool media_number(cJSON *body,const char *key,unsigned max,unsigned *out){
    cJSON *v=cJSON_GetObjectItemCaseSensitive(body,key);
    if(!cJSON_IsNumber(v)||v->valuedouble<0||v->valuedouble>max||v->valuedouble!=v->valueint)return false;
    *out=(unsigned)v->valueint;return true;
}
static esp_err_t media_get_handler(httpd_req_t *req){
    if(guard(req)!=ESP_OK)return ESP_FAIL;
    media_config_t *cfg=malloc(sizeof *cfg);if(!cfg)return httpd_resp_send_500(req);
    media_get(cfg);
    cJSON *r=cJSON_CreateObject();
    cJSON *order=cJSON_AddArrayToObject(r,"order");
    for(unsigned i=0;i<cfg->nav.count;i++)cJSON_AddItemToArray(order,cJSON_CreateString(page_name(cfg->nav.order[i])));
    cJSON_AddStringToObject(r,"boot",page_name(cfg->nav.boot));
    cJSON_AddNumberToObject(r,"seconds",cfg->nav.seconds);
    cJSON *portrait=cJSON_AddArrayToObject(r,"portrait");
    for(unsigned i=0;i<3;i++)cJSON_AddItemToArray(portrait,cJSON_CreateString(cfg->portrait[i]));
    cJSON_AddStringToObject(r,"wallpaper",cfg->wallpaper);
    free(cfg);return send_json(req,r,200);
}
static esp_err_t media_post_handler(httpd_req_t *req){
    if(guard(req)!=ESP_OK)return ESP_FAIL;
    cJSON *b=NULL;if(!body_ok(req,&b))return ESP_FAIL;
    const char *op=get_string(b,"op");
    media_config_t *cfg=malloc(sizeof *cfg);
    if(!cfg){cJSON_Delete(b);return httpd_resp_send_500(req);}
    media_get(cfg);
    const char *error="无效的媒体设置";
    bool valid=false,show_photo=false;
    if(op&&!strcmp(op,"theme")){
        const cJSON *paths=cJSON_GetObjectItemCaseSensitive(b,"portrait");
        const char *wall=get_string(b,"wallpaper");
        const char *art[3]={NULL,NULL,NULL};
        if(cJSON_IsArray(paths)&&cJSON_GetArraySize(paths)==3){
            for(int i=0;i<3;i++){
                const cJSON *v=cJSON_GetArrayItem(paths,i);
                if(cJSON_IsString(v))art[i]=v->valuestring;
            }
            valid=media_bind_theme(cfg,art,wall);
        }
        error="主题资源缺失或尺寸错误";
    }else if(op&&!strcmp(op,"portrait")){
        unsigned slot;const char *path=get_string(b,"path");
        if(media_number(b,"slot",2,&slot)&&path&&strlen(path)<MEDIA_PATH_BYTES&&
           (!*path||media_file_valid(path,media_art_bytes(slot)))){
            memset(cfg->portrait[slot],0,MEDIA_PATH_BYTES);strcpy(cfg->portrait[slot],path);valid=true;
        }else error="立绘文件不存在或尺寸错误";
    }else if(op&&!strcmp(op,"wallpaper")){
        const char *path=get_string(b,"path");
        if(path&&strlen(path)<MEDIA_PATH_BYTES&&(!*path||media_file_valid(path,MEDIA_PHOTO_BYTES))){
            memset(cfg->wallpaper,0,sizeof cfg->wallpaper);strcpy(cfg->wallpaper,path);valid=true;
            show_photo=*path!=0;
            if(show_photo&&!media_has(&cfg->nav,PET_PAGE_WALLPAPER))cfg->nav.order[cfg->nav.count++]=PET_PAGE_WALLPAPER;
        }else error="壁纸文件不存在或尺寸错误";
    }else if(op&&!strcmp(op,"pages")){
        cJSON *a=cJSON_GetObjectItemCaseSensitive(b,"order");unsigned sec;
        int n=cJSON_GetArraySize(a),boot=media_page_id(get_string(b,"boot"));
        if(cJSON_IsArray(a)&&n>0&&n<=MEDIA_PAGES&&boot>=0&&media_number(b,"seconds",600,&sec)&&media_interval(sec)){
            cfg->nav.count=n;cfg->nav.boot=boot;cfg->nav.seconds=sec;valid=true;
            for(int i=0;i<n;i++){
                cJSON *v=cJSON_GetArrayItem(a,i);int page=cJSON_IsString(v)?media_page_id(v->valuestring):-1;
                if(page<0){valid=false;break;}cfg->nav.order[i]=page;
            }
        }
    }
    cJSON_Delete(b);
    if(!valid||!media_valid(cfg)){free(cfg);return send_error(req,400,error);}
    esp_err_t e=media_save(cfg);free(cfg);
    if(e!=ESP_OK)return send_error(req,400,"配置保存失败，请检查 NVS 空间");
    pet_app_media_changed();
    if(show_photo)pet_app_select(PET_PAGE_WALLPAPER);
    return send_ok(req);
}

static esp_err_t media_preview_handler(httpd_req_t *req){
    if(guard(req)!=ESP_OK)return ESP_FAIL;
    cJSON *b=NULL;if(!body_ok(req,&b))return ESP_FAIL;
    unsigned slot;const char *path=get_string(b,"path");
    if(!path||!media_number(b,"slot",3,&slot)){cJSON_Delete(b);return send_error(req,400,"资源无效");}
    uint8_t *frame=pet_frame_alloc(MEDIA_PHOTO_BYTES);
    if(!frame){cJSON_Delete(b);return httpd_resp_send_500(req);}
    bool ok=pet_app_preview_resource(slot,path,frame,MEDIA_PHOTO_BYTES);cJSON_Delete(b);
    if(!ok){free(frame);return send_error(req,409,"候选画面不可用");}
    httpd_resp_set_type(req,"application/octet-stream");
    httpd_resp_set_hdr(req,"Cache-Control","no-store");
    esp_err_t e=httpd_resp_send(req,(const char*)frame,MEDIA_PHOTO_BYTES);free(frame);return e;
}

static const char *const office_keys[]={"cpu","ram","disk","rx","tx","gateway_ms","gateway_loss","server_ms","server_loss","dns"};
static void office_values(const office_metrics_t *m,int *a){
    a[0]=m->cpu;a[1]=m->ram;a[2]=m->disk;a[3]=m->rx;a[4]=m->tx;
    a[5]=m->gateway_ms;a[6]=m->gateway_loss;a[7]=m->server_ms;a[8]=m->server_loss;a[9]=m->dns;
}
static esp_err_t office_get_handler(httpd_req_t *req){
    if(guard(req)!=ESP_OK)return ESP_FAIL;
    office_view_t v;office_get(&v);
    cJSON *r=cJSON_CreateObject(),*tasks=cJSON_AddArrayToObject(r,"tasks");
    for(unsigned i=0;i<OFFICE_TASKS;i++){
        cJSON *row=cJSON_CreateObject();cJSON_AddStringToObject(row,"text",v.config.tasks[i]);cJSON_AddBoolToObject(row,"done",(v.config.done&(1u<<i))!=0);cJSON_AddItemToArray(tasks,row);
    }
    cJSON_AddStringToObject(r,"meeting",v.config.meeting);

    cJSON_AddBoolToObject(r,"fresh",v.fresh);
    cJSON_AddNumberToObject(r,"age_s",v.age_s);
    cJSON *m=cJSON_AddObjectToObject(r,"metrics");int a[10];office_values(&v.metrics,a);
    for(unsigned i=0;i<10;i++)cJSON_AddNumberToObject(m,office_keys[i],v.fresh?a[i]:-1);
    return send_json(req,r,200);
}
static bool parse_board(cJSON *b,office_config_t *c){
    if(!cJSON_IsObject(b))return false;
    cJSON *a=cJSON_GetObjectItemCaseSensitive(b,"tasks");
    const char *meeting=get_string(b,"meeting");
    if(!cJSON_IsArray(a)||cJSON_GetArraySize(a)!=OFFICE_TASKS||!meeting||strlen(meeting)>=OFFICE_TEXT)return false;
    memset(c->tasks,0,sizeof c->tasks);
    memset(c->meeting,0,sizeof c->meeting);
    strcpy(c->meeting,meeting);
    c->done=0;
    for(unsigned i=0;i<OFFICE_TASKS;i++){
        cJSON *row=cJSON_GetArrayItem(a,i);
        if(!cJSON_IsObject(row))return false;
        const char *t=get_string(row,"text");
        cJSON *done=cJSON_GetObjectItemCaseSensitive(row,"done");
        if(!t||strlen(t)>=OFFICE_TEXT||!cJSON_IsBool(done))return false;
        strcpy(c->tasks[i],t);
        if(*t&&cJSON_IsTrue(done))c->done|=1u<<i;
    }
    return office_valid(c);
}
static esp_err_t office_post_handler(httpd_req_t *req){
    if(guard(req)!=ESP_OK)return ESP_FAIL;
    cJSON *b=NULL;if(!body_ok(req,&b))return ESP_FAIL;
    const char *op=get_string(b,"op");bool ok=false;
    if(op&&!strcmp(op,"telemetry")){
        int a[10];ok=true;
        for(unsigned i=0;i<10;i++){
            cJSON *n=cJSON_GetObjectItemCaseSensitive(b,office_keys[i]);
            if(!cJSON_IsNumber(n)||n->valuedouble<-1||n->valuedouble>10000000||n->valuedouble!=n->valueint){ok=false;break;}a[i]=n->valueint;
        }
        if(ok){office_metrics_t m={a[0],a[1],a[2],a[3],a[4],a[5],a[6],a[7],a[8],a[9]};ok=office_push(&m);}
        cJSON_Delete(b);return ok?send_ok(req):send_error(req,400,"监控数据无效");
    }
    office_view_t v;office_get(&v);office_config_t c=v.config;
    if(op&&!strcmp(op,"board")){
        ok=parse_board(b,&c);
        /* The HTTP task is the only writer of office_config_t. Previous clients
         * and deliberate full-config restores do not supply a base snapshot. */
        cJSON *base=cJSON_GetObjectItemCaseSensitive(b,"base");
        if(ok && base){
            office_config_t expected=v.config;
            ok=parse_board(base,&expected);
            if(ok && !office_same_board(&expected,&v.config) && !office_same_board(&c,&v.config)){
                cJSON_Delete(b);
                return send_error(req,409,"工作看板已在别处更新，草稿已保留。请先核对两份内容。");
            }
        }
    }
    cJSON_Delete(b);
    if(!ok)return send_error(req,400,"办公设置无效（每项最多 72 UTF-8 字节）");
    if(!office_same_board(&c,&v.config) && office_save(&c)!=ESP_OK)
        return send_error(req,400,"保存失败，请检查 NVS 空间");
    return office_get_handler(req);
}

static esp_err_t time_put_handler(httpd_req_t *req){
    if(guard(req)!=ESP_OK)return ESP_FAIL;
    cJSON *b=NULL;if(!body_ok(req,&b))return ESP_FAIL;
    unsigned a[6];const char *keys[]={"year","month","day","hour","minute","second"};bool ok=true;
    for(unsigned i=0;i<6;i++)if(!media_number(b,keys[i],2099,&a[i])){ok=false;break;}
    cJSON_Delete(b);
    if(!ok||!pet_clock_valid(a[0],a[1],a[2],a[3],a[4],a[5]))return send_error(req,400,"日期或时间无效");
    return pet_rtc_set(a[0]-2000,a[1],a[2],a[3],a[4],a[5])==ESP_OK?send_ok(req):send_error(req,500,"RTC 校时失败");
}
static bool send_history_chunk(void *ctx,const char *bytes,size_t n){
    return httpd_resp_send_chunk((httpd_req_t*)ctx,bytes,n)==ESP_OK;
}
static esp_err_t history_get_handler(httpd_req_t *req){
    if(guard(req)!=ESP_OK)return ESP_FAIL;
    monitor_history_t *v=pet_frame_alloc(sizeof *v);
    if(!v)return httpd_resp_send_500(req);
    history_get(v);
    httpd_resp_set_type(req,"application/json; charset=utf-8");
    httpd_resp_set_hdr(req,"Cache-Control","no-store");
    bool ok=history_write_json(v,send_history_chunk,req);
    free(v);
    return ok?httpd_resp_send_chunk(req,NULL,0):ESP_FAIL;
}
static esp_err_t history_put_handler(httpd_req_t *req){
    if(guard(req)!=ESP_OK)return ESP_FAIL;
    cJSON *b=NULL;if(!body_ok(req,&b))return ESP_FAIL;
    bool on=false;bool ok=get_bool(b,"enabled",&on)==1;cJSON_Delete(b);
    if(!ok)return send_error(req,400,"记录设置无效");
    if(history_enable(on)!=ESP_OK)return send_error(req,500,"保存记录设置失败");
    return history_get_handler(req);
}
static bool pending_validation(const esp_partition_t *running){
    esp_ota_img_states_t state;
    return running && esp_ota_get_state_partition(running,&state)==ESP_OK &&
           state==ESP_OTA_IMG_PENDING_VERIFY;
}
static esp_err_t diagnostics_handler(httpd_req_t *req){
    if(guard(req)!=ESP_OK)return ESP_FAIL;
    cJSON *r=cJSON_CreateObject();
    const esp_partition_t *running=esp_ota_get_running_partition(),*boot=esp_ota_get_boot_partition(),*next=esp_ota_get_next_update_partition(NULL);
    cJSON_AddStringToObject(r,"version",MOEDESK_VERSION);
    cJSON_AddNumberToObject(r,"heap_free",esp_get_free_heap_size());cJSON_AddNumberToObject(r,"heap_min",esp_get_minimum_free_heap_size());
    cJSON_AddNumberToObject(r,"reset_reason",esp_reset_reason());cJSON_AddNumberToObject(r,"uptime_s",esp_timer_get_time()/1000000);
    add_health(r);
    cJSON_AddBoolToObject(r,"frame_ready",pet_app_frame_ready());
    cJSON_AddBoolToObject(r,"sd_mounted",pet_sdcard_available());
    cJSON_AddStringToObject(r,"running",running?running->label:"unknown");cJSON_AddStringToObject(r,"boot",boot?boot->label:"unknown");
    const bool pending=pending_validation(running);
    cJSON_AddBoolToObject(r,"ota_pending",pending);
    cJSON_AddBoolToObject(r,"ota_ready",!pending&&next&&running&&boot&&running->address==boot->address&&next->address!=running->address);
    cJSON_AddNumberToObject(r,"ota_max",next?next->size:0);
    return send_json(req,r,200);
}
static esp_err_t ota_upload_handler(httpd_req_t *req){
    if(guard(req)!=ESP_OK)return ESP_FAIL;
    const esp_partition_t *running=esp_ota_get_running_partition(),*boot=esp_ota_get_boot_partition(),*next=esp_ota_get_next_update_partition(NULL);
    if(pending_validation(running))
        return send_error(req,409,"当前固件尚未完成首次启动验证");
    if(!next||!running||!boot||next->address==running->address||boot->address!=running->address)
        return send_error(req,409,"OTA 分区不可用或已有待重启固件");
    if(req->content_len<1024||req->content_len>next->size)return send_error(req,400,"固件大小无效");
    uint8_t *buf=malloc(4096);if(!buf)return httpd_resp_send_500(req);
    esp_ota_handle_t handle;esp_err_t e=esp_ota_begin(next,req->content_len,&handle);
    if(e!=ESP_OK){free(buf);return send_error(req,500,"OTA 初始化失败");}
    size_t remaining=req->content_len;unsigned timeouts=0;
    while(remaining){
        int n=httpd_req_recv(req,(char*)buf,remaining>4096?4096:remaining);
        if(n==HTTPD_SOCK_ERR_TIMEOUT&&++timeouts<=3)continue;
        if(n<=0){e=ESP_FAIL;break;}timeouts=0;
        if((e=esp_ota_write(handle,buf,n))!=ESP_OK)break;
        remaining-=n;
    }
    free(buf);
    if(e!=ESP_OK||remaining){esp_ota_abort(handle);return send_error(req,400,"固件传输未完成，原固件保留");}
    e=esp_ota_end(handle);if(e!=ESP_OK)return send_error(req,400,"固件镜像校验失败，原固件保留");
    esp_app_desc_t desc;
    if(esp_ota_get_partition_description(next,&desc)!=ESP_OK||strncmp(desc.project_name,"moedesk",sizeof desc.project_name))
        return send_error(req,400,"不是 MoeDesk 应用镜像，原固件保留");
    if(esp_ota_set_boot_partition(next)!=ESP_OK)return send_error(req,500,"设置下次启动分区失败");
    return send_ok(req); /* User must explicitly reboot. */
}

esp_err_t pet_http_start(void)
{
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.max_uri_handlers = 48;
    config.stack_size = 16384;
    config.lru_purge_enable = true;
    config.recv_wait_timeout = 5;
    config.send_wait_timeout = 5;

    httpd_handle_t server = NULL;
    esp_err_t err = httpd_start(&server, &config);
    if (err != ESP_OK) {
        return err;
    }

    const httpd_uri_t uris[] = {
        {.uri = "/",             .method = HTTP_GET,  .handler = page_handler},
        {.uri = "/index.html",   .method = HTTP_GET,  .handler = page_handler},
        {.uri = "/app.js",       .method = HTTP_GET,  .handler = app_js_handler},
        {.uri = "/lyrics.js", .method = HTTP_GET, .handler = lyrics_js_handler},
        {.uri = "/style.css",    .method = HTTP_GET,  .handler = style_css_handler},
        {.uri = "/favicon.ico",  .method = HTTP_GET,  .handler = favicon_handler},

        {.uri = "/api/auth",            .method = HTTP_GET,  .handler = auth_get_handler},
        {.uri = "/api/auth/password",   .method = HTTP_POST, .handler = auth_password_post_handler},
        {.uri = "/api/screen",          .method = HTTP_GET, .handler = screen_get_handler},
        {.uri = "/api/preview",         .method = HTTP_POST, .handler = preview_post_handler},
        {.uri = "/api/status",          .method = HTTP_GET,  .handler = status_get_handler},
        {.uri = "/api/settings",        .method = HTTP_GET,  .handler = settings_get_handler},
        {.uri = "/api/settings",        .method = HTTP_PUT,  .handler = settings_put_handler},
        {.uri = "/api/font/chars",      .method = HTTP_GET,  .handler = font_chars_get_handler},
        {.uri = "/api/wifi",            .method = HTTP_POST, .handler = wifi_post_handler},
        {.uri = "/api/reboot",          .method = HTTP_POST, .handler = reboot_post_handler},
        {.uri = "/api/page", .method = HTTP_PUT, .handler = page_handler_put},
        {.uri = "/api/lyrics/source", .method = HTTP_PUT, .handler = lyrics_source_handler},
        {.uri = "/api/lyrics", .method = HTTP_PUT, .handler = lyrics_handler},
        {.uri = "/api/lyrics", .method = HTTP_DELETE, .handler = lyrics_handler},
        {.uri = "/api/art", .method = HTTP_PUT, .handler = art_handler},
        {.uri = "/api/art", .method = HTTP_DELETE, .handler = art_handler},
        {.uri = "/api/ai", .method = HTTP_POST, .handler = ai_handler},
        {.uri = "/api/layout", .method = HTTP_PUT, .handler = layout_handler},
        {.uri = "/api/daily", .method = HTTP_GET, .handler = daily_get_handler},
        {.uri = "/api/daily", .method = HTTP_PUT, .handler = daily_put_handler},
        {.uri = "/api/daily", .method = HTTP_POST, .handler = daily_post_handler},
        {.uri = "/api/media/preview", .method = HTTP_POST, .handler = media_preview_handler},
        {.uri = "/api/office", .method = HTTP_GET, .handler = office_get_handler},
        {.uri = "/api/office", .method = HTTP_POST, .handler = office_post_handler},
        {.uri = "/api/time", .method = HTTP_PUT, .handler = time_put_handler},
        {.uri = "/api/history", .method = HTTP_GET, .handler = history_get_handler},
        {.uri = "/api/history", .method = HTTP_PUT, .handler = history_put_handler},
        {.uri = "/api/diagnostics", .method = HTTP_GET, .handler = diagnostics_handler},
        {.uri = "/api/ota", .method = HTTP_POST, .handler = ota_upload_handler},
        {.uri = "/api/media", .method = HTTP_GET, .handler = media_get_handler},
        {.uri = "/api/media", .method = HTTP_POST, .handler = media_post_handler},
        {.uri = "/api/storage", .method = HTTP_POST, .handler = storage_post_handler},
        {.uri = "/api/storage/file", .method = HTTP_GET, .handler = storage_file_handler},
        {.uri = "/api/storage/file", .method = HTTP_PUT, .handler = storage_file_handler},
    };
    for (size_t i = 0; i < sizeof(uris) / sizeof(uris[0]); i++) {
        err = httpd_register_uri_handler(server, &uris[i]);
        if (err != ESP_OK) {
            return err;
        }
    }

    ESP_LOGI(TAG, "web console started");
    return ESP_OK;
}
