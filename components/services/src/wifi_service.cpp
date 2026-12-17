// `wifi` — core 1, priority 3. The on-demand update hotspot (§11.7).
//
// Off until the rider turns it on from DIAG -> Update or CONFIG. Then the
// C6 runs a WPA2 soft AP, "CRF250F-Dash", with an eight-digit password
// that changes at local midnight (shown on the Update screen), and the dash serves one page at
// http://192.168.4.1 that can
//   - upload a dash.bin into the dev slot,
//   - download the ride logs off the card,
//   - download the stable and dev firmware images, as a backup,
//   - delete ride logs,
//   - read and change every CONFIG setting,
//   - on a build that runs one (Deps::games), upload a game's .wad to games/.
// It turns itself off after core::wifi::kIdleOffMs without a request, and
// as soon as the bike moves. The policy is core::wifi; this is the radio
// and the web server.
//
// The page never writes flash itself. An upload's bytes go through
// Deps::ota_stream to `ota`, which checks the header, writes the dev slot,
// and refuses unless parked, exactly as for an install from the card.
// Booting the new image stays a button on the dash: nothing on the network
// can make the bike run code it has not been told to run.
//
// The same radio hears the K-line adapter (core/ecu, architecture §10.1).
// With CONFIG -> ECU -> Adapter on, the C6's Wi-Fi is kept running as a
// station that joins nothing, on core::ecu::kChannel, so its ESP-NOW can
// listen; the hotspot then comes up beside it and goes down to it, on that
// same channel. A refusal on this path never replaces the C6's firmware:
// that stays the rider's doing, from the Update screen.
//
// The Wi-Fi itself is on the C6, reached over the same SDIO link as BLE
// through esp_wifi_remote. A C6 still on the BLE-only build refuses to start
// Wi-Fi, and carries the same ESP-Hosted version number as the BLE + Wi-Fi
// build, so a refusal here is what triggers replacing its firmware.
#include "services/services.hpp"
#include "c6_firmware.hpp"

#include "core/config/config.hpp"
#include "core/ecu/ecu.hpp"
#include "core/ota/ota.hpp"
#include "core/wifi/wifi.hpp"
#include "core/flash/flash.hpp"
#include "core/route/search.hpp"
#include "core/layout/deck.hpp"
#include "services/editor_info.hpp"
#include "services/layout_store.hpp"

#include "esp_app_desc.h"
#include "esp_attr.h"
#include "esp_event.h"
#include "esp_heap_caps.h"
#include "esp_http_server.h"
#include "esp_image_format.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_ota_ops.h"
#include "esp_random.h"
#include "esp_wifi.h"
#include "nvs.h"
#include "freertos/FreeRTOS.h"
#include "freertos/stream_buffer.h"
#include "freertos/task.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace services {

extern const char kPage[];   // wifi_page.cpp
// The screen editor, web/screens.html, embedded by the component's CMake.
extern const char kScreensPageStart[] asm("_binary_screens_html_start");

namespace {

constexpr const char* kTag = "wifi";

// Internal RAM is what the SDIO link, lwIP and NimBLE all draw on, and it
// is what ran out the first time an upload went through. Logged at every
// change of state so a leak shows as a falling number.
void log_ram(const char* when) {
    ESP_LOGI(kTag, "%s: internal free %u, largest %u, low %u", when,
             static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),
             static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL)),
             static_cast<unsigned>(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL)));
}
constexpr uint32_t kTickMs = 250;
constexpr uint32_t kListenRetryMs = 10000;
constexpr size_t kChunk = 4096;

// Any other failure is believed on the second try: the first can be the
// C6 still settling after BLE came up. ESP_ERR_NOT_SUPPORTED is the C6
// saying it was built without Wi-Fi, and is believed at once.
constexpr int kRefusalsBeforeC6Update = 2;

// How long an upload waits for `ota` to finish checking and writing after
// the last byte arrives. esp_ota_end hashes the whole image.
constexpr uint32_t kInstallWaitMs = 60000;

// Shared between the wifi task and the web server's task. The server only
// reads Deps and stamps `last_use_ms`; the wifi task owns everything else.
struct Web {
    Deps* d = nullptr;
    std::atomic<uint32_t> last_use_ms{0};
    std::atomic<uint8_t> clients{0};
    void touch() { last_use_ms.store(d->clock->now_ms()); }
};
Web g_web;
// One buffer for the server's one task: uploads and downloads both pass
// through it a chunk at a time. PSRAM, as ota's g_chunk: the radio is the
// bottleneck, not the copy through IDF's bounce buffers.
EXT_RAM_BSS_ATTR uint8_t g_buf[kChunk];
// A game upload's pieces go to the card this big: each write_at opens the
// file and seeks to its end, and 4 kB at a time was a thousand of those for
// one WAD.
constexpr size_t kGameChunk = 32 * 1024;
EXT_RAM_BSS_ATTR uint8_t g_game_buf[kGameChunk];
// Big enough for any IWAD people have (DOOM2.WAD 14 MB, Freedoom's 28 MB).
constexpr size_t kGameMaxBytes = 64u * 1024 * 1024;

// --- page handlers --------------------------------------------------------

esp_err_t send_json(httpd_req_t* r, const char* body) {
    httpd_resp_set_type(r, "application/json");
    httpd_resp_set_hdr(r, "Cache-Control", "no-store");
    return httpd_resp_sendstr(r, body);
}

esp_err_t page_get(httpd_req_t* r) {
    g_web.touch();
    httpd_resp_set_type(r, "text/html; charset=utf-8");
    return httpd_resp_sendstr(r, kPage);
}

// Stable is whichever slot the bootloader would fall back to: the running
// one when stable is running, the other one when dev is.
const esp_partition_t* slot_for(bool stable) {
    const core::state::Ota o = g_web.d->slots->ota.get();
    const esp_partition_t* running = esp_ota_get_running_partition();
    const esp_partition_t* other = esp_ota_get_next_update_partition(running);
    const bool running_is_stable = !o.known || o.role == core::ota::Role::Stable;
    return stable == running_is_stable ? running : other;
}

// The map's date for the page, out of line: the Nav it comes in is most
// of a kilobyte, which status_get's own frame cannot also hold.
__attribute__((noinline)) unsigned map_date(const Deps& d) { return d.slots->nav.get().map_date; }

esp_err_t status_get(httpd_req_t* r) {
    g_web.touch();
    const core::state::Ota o = g_web.d->slots->ota.get();
    const hal::ICard* card = g_web.d->card;
    char body[480];
    std::snprintf(body, sizeof body,
                  "{\"running\":\"%s\",\"running_date\":\"%s\",\"slot\":\"%s\","
                  "\"role\":\"%s\",\"other\":\"%s\",\"other_date\":\"%s\","
                  "\"install\":%u,\"pct\":%u,\"error\":\"%s\","
                  "\"image_error\":\"%s\",\"card\":%s,\"games\":%s,\"map\":%u}",
                  o.running_ver, o.running_date, o.running_slot, core::ota::role_name(o.role),
                  o.other == core::ota::Other::Ready ? o.other_ver : "",
                  o.other == core::ota::Other::Ready ? o.other_date : "",
                  static_cast<unsigned>(o.install), static_cast<unsigned>(o.install_pct),
                  core::ota::install_error_name(o.error),
                  core::ota::image_error_name(o.image_error),
                  card && card->present() ? "true" : "false",
                  g_web.d->games ? "true" : "false",
                  map_date(*g_web.d));
    return send_json(r, body);
}

// Firmware out: the image only, not the 6 MB slot it sits in.
esp_err_t fw_get(httpd_req_t* r) {
    g_web.touch();
    const bool stable = std::strcmp(r->uri, "/fw/stable.bin") == 0;
    const esp_partition_t* p = slot_for(stable);
    esp_image_metadata_t md = {};
    const esp_partition_pos_t pos = {p ? p->address : 0, p ? p->size : 0};
    if (!p || esp_image_get_metadata(&pos, &md) != ESP_OK || md.image_len == 0) {
        return httpd_resp_send_err(r, HTTPD_404_NOT_FOUND, "no image in that slot");
    }
    // Named like a build: dash-<version>-<date>-<board>-<feature>.bin.
    esp_app_desc_t desc = {};
    char date[11] = "";
    if (esp_ota_get_partition_description(p, &desc) == ESP_OK) {
        core::ota::iso_date(desc.date, date, sizeof date);
    }
    char file[64];
    core::ota::bin_name(desc.version, date, file, sizeof file);
    char disp[96];
    std::snprintf(disp, sizeof disp, "attachment; filename=\"%s\"", file);
    httpd_resp_set_type(r, "application/octet-stream");
    httpd_resp_set_hdr(r, "Content-Disposition", disp);
    for (size_t at = 0; at < md.image_len;) {
        const size_t n = md.image_len - at < kChunk ? md.image_len - at : kChunk;
        if (esp_partition_read(p, at, g_buf, n) != ESP_OK ||
            httpd_resp_send_chunk(r, reinterpret_cast<const char*>(g_buf), n) != ESP_OK) {
            httpd_resp_send_chunk(r, nullptr, 0);
            return ESP_FAIL;
        }
        at += n;
        g_web.touch();
    }
    return httpd_resp_send_chunk(r, nullptr, 0);
}

// The log list as JSON. Built into g_buf while the card lock is held and
// sent after it is released: sending from inside the listing held the card
// lock for as long as the phone took to read the response, and the logger,
// which gives up on the lock after 3 s, lost a block of rows each time.
// A directory bigger than the buffer goes in pages, one listing each.
struct ListCtx {
    char*  buf;
    size_t cap;
    size_t len = 0;
    size_t skip = 0;      // valid entries already sent by earlier pages
    size_t seen = 0;
    size_t taken = 0;
    bool   full = false;
    bool   first = true;  // no entry sent yet, so no leading comma
    bool (*valid)(const char*) = core::wifi::valid_log_name;
};

void list_one(const char* name, size_t size, void* vctx) {
    auto* c = static_cast<ListCtx*>(vctx);
    if (!c->valid(name) || c->full) return;
    if (c->seen++ < c->skip) return;
    char item[96];
    const int n = std::snprintf(item, sizeof item, "%s{\"name\":\"%s\",\"size\":%u}",
                                c->first ? "" : ",", name, static_cast<unsigned>(size));
    if (n <= 0 || c->len + static_cast<size_t>(n) > c->cap) {
        c->full = true;
        return;
    }
    std::memcpy(c->buf + c->len, item, static_cast<size_t>(n));
    c->len += static_cast<size_t>(n);
    c->first = false;
    ++c->taken;
}

// One directory's valid names as a JSON array, a page of the listing at a time.
esp_err_t list_dir(httpd_req_t* r, const char* dir, bool (*valid)(const char*)) {
    g_web.touch();
    hal::ICard* card = g_web.d->card;
    httpd_resp_set_type(r, "application/json");
    httpd_resp_set_hdr(r, "Cache-Control", "no-store");
    httpd_resp_send_chunk(r, "[", 1);
    if (card && card->present()) {
        size_t skip = 0;
        bool first = true;
        // A page is ~90 entries; 64 pages is more logs than a card holds.
        for (int page = 0; page < 64; ++page) {
            ListCtx ctx;
            ctx.buf = reinterpret_cast<char*>(g_buf);
            ctx.cap = kChunk;
            ctx.skip = skip;
            ctx.first = first;
            ctx.valid = valid;
            card->list(dir, list_one, &ctx);
            if (ctx.len) httpd_resp_send_chunk(r, ctx.buf, static_cast<ssize_t>(ctx.len));
            g_web.touch();
            skip += ctx.taken;
            first = ctx.first;
            if (!ctx.full || ctx.taken == 0) break;
        }
    }
    httpd_resp_send_chunk(r, "]", 1);
    return httpd_resp_send_chunk(r, nullptr, 0);
}

esp_err_t logs_list_get(httpd_req_t* r) {
    return list_dir(r, "logs", core::wifi::valid_log_name);
}

esp_err_t log_get(httpd_req_t* r) {
    g_web.touch();
    const char* name = r->uri + std::strlen("/logs/");
    hal::ICard* card = g_web.d->card;
    if (!core::wifi::valid_log_name(name)) {
        return httpd_resp_send_err(r, HTTPD_400_BAD_REQUEST, "not a log name");
    }
    char path[48];
    std::snprintf(path, sizeof path, "logs/%s", name);
    size_t size = 0;
    if (!card || !hal::ok(card->size_of(path, size))) {
        return httpd_resp_send_err(r, HTTPD_404_NOT_FOUND, "no such log");
    }
    char disp[64];
    std::snprintf(disp, sizeof disp, "attachment; filename=\"%s\"", name);
    httpd_resp_set_type(r, "text/csv");
    httpd_resp_set_hdr(r, "Content-Disposition", disp);
    for (size_t at = 0; at < size;) {
        size_t got = 0;
        const size_t want = size - at < kChunk ? size - at : kChunk;
        if (!hal::ok(card->read_at(path, at, g_buf, want, got)) || got == 0 ||
            httpd_resp_send_chunk(r, reinterpret_cast<const char*>(g_buf), got) != ESP_OK) {
            httpd_resp_send_chunk(r, nullptr, 0);
            return ESP_FAIL;
        }
        at += got;
        g_web.touch();
    }
    return httpd_resp_send_chunk(r, nullptr, 0);
}

esp_err_t send_status(httpd_req_t* r, const char* status, const char* body) {
    httpd_resp_set_status(r, status);
    return send_json(r, body);
}

esp_err_t log_delete(httpd_req_t* r) {
    g_web.touch();
    const char* name = r->uri + std::strlen("/logs/");
    hal::ICard* card = g_web.d->card;
    if (!core::wifi::valid_log_name(name)) {
        return send_status(r, "400 Bad Request", "{\"ok\":false,\"error\":\"not a log name\"}");
    }
    if (!card || !card->present()) {
        return send_status(r, "404 Not Found", "{\"ok\":false,\"error\":\"no card\"}");
    }
    char path[48];
    std::snprintf(path, sizeof path, "logs/%s", name);
    const hal::Status st = card->remove(path);
    if (st == hal::Status::Busy) {
        return send_status(r, "409 Conflict",
                           "{\"ok\":false,\"error\":\"the dash is writing that log\"}");
    }
    if (!hal::ok(st)) {
        return send_status(r, "404 Not Found", "{\"ok\":false,\"error\":\"no such log\"}");
    }
    ESP_LOGI(kTag, "deleted %s", path);
    return send_json(r, "{\"ok\":true}");
}

// --- games ---------------------------------------------------------------
//
// Only on a build with Deps::games. A .wad goes to games/upload.tmp and is
// renamed over the old one only once every byte is on the card, so a cut-off
// upload leaves the game that was there. The card is not flash: nothing here
// stops core 0, and the hotspot is off whenever the bike moves anyway.

constexpr const char* kGameTmp = "games/upload.tmp";

esp_err_t games_list_get(httpd_req_t* r) {
    if (!g_web.d->games) return httpd_resp_send_err(r, HTTPD_404_NOT_FOUND, "no games");
    return list_dir(r, "games", core::wifi::valid_game_name);
}

// The body of a PUT onto the card at `tmp`, 32 kB at a time through
// g_game_buf. `first_ok`, when given, sees the first chunk before anything
// is written and may refuse the file. Null on success; else why, with the
// temporary file removed. (Games and maps share it.)
const char* stream_to_card(httpd_req_t* r, hal::ICard& card, const char* tmp, size_t size,
                           bool (*first_ok)(const uint8_t*, size_t)) {
    size_t at = 0;     // bytes on the card
    size_t held = 0;   // bytes in g_game_buf, not yet written
    int quiet = 0;     // receive timeouts in a row (10 s each)
    while (at + held < size) {
        const size_t room = kGameChunk - held;
        const size_t left = size - at - held;
        const int n = httpd_req_recv(r, reinterpret_cast<char*>(g_game_buf + held),
                                     left < room ? left : room);
        // A sender gone without closing (a laptop that changed networks)
        // used to be waited for for ever, and its half file stayed.
        if (n == HTTPD_SOCK_ERR_TIMEOUT && ++quiet < 3) continue;
        quiet = 0;
        if (n <= 0) {
            ESP_LOGW(kTag, "upload to %s cut off at %u of %u", tmp, static_cast<unsigned>(at + held),
                     static_cast<unsigned>(size));
            card.remove(tmp);
            return "connection lost";
        }
        held += static_cast<size_t>(n);
        g_web.touch();
        if (held == kGameChunk || at + held == size) {
            if (at == 0 && first_ok && !first_ok(g_game_buf, held)) {
                // Drain nothing more: the browser is told at once.
                return "not the right kind of file";
            }
            const hal::Status st = card.write_at(tmp, at, g_game_buf, held);
            if (!hal::ok(st)) {
                ESP_LOGW(kTag, "upload: card write at %u: %s", static_cast<unsigned>(at),
                         hal::status_name(st));
                card.remove(tmp);
                return "the card refused it";
            }
            at += held;
            held = 0;
        }
    }
    return nullptr;
}

esp_err_t game_put(httpd_req_t* r) {
    g_web.touch();
    Deps& d = *g_web.d;
    const char* name = r->uri + std::strlen("/games/");
    if (!d.games) return send_status(r, "404 Not Found", "{\"ok\":false,\"error\":\"no games\"}");
    if (!core::wifi::valid_game_name(name)) {
        return send_status(r, "400 Bad Request", "{\"ok\":false,\"error\":\"not a .wad name\"}");
    }
    if (!d.card || !d.card->present()) {
        return send_status(r, "404 Not Found", "{\"ok\":false,\"error\":\"no card\"}");
    }
    const size_t size = r->content_len;
    if (size == 0 || size > kGameMaxBytes) {
        return send_status(r, "400 Bad Request", "{\"ok\":false,\"error\":\"too big for a WAD\"}");
    }
    if (const char* err = stream_to_card(r, *d.card, kGameTmp, size, nullptr)) {
        char body[96];
        std::snprintf(body, sizeof body, "{\"ok\":false,\"error\":\"%s\"}", err);
        return send_status(r, "500 Internal Server Error", body);
    }

    char path[48];
    std::snprintf(path, sizeof path, "games/%s", name);
    d.card->remove(path);   // NotPresent for a first upload, which is fine
    if (!hal::ok(d.card->rename(kGameTmp, path))) {
        d.card->remove(kGameTmp);
        return send_status(r, "500 Internal Server Error",
                           "{\"ok\":false,\"error\":\"could not rename it on the card\"}");
    }
    ESP_LOGI(kTag, "game %s: %u bytes", path, static_cast<unsigned>(size));
    return send_json(r, "{\"ok\":true}");
}

// --- the routing map ------------------------------------------------------
//
// A new route/map.rgf (docs/navigation.md), the same way as a game: to a
// temporary file, then over the old one once every byte is down. The first
// chunk must be an .rgf this firmware reads. `storage` notices the new file
// on its next routing job and opens it; until then routes use the old one,
// and in the moment between remove and rename a query is "no map", which
// logic looks again for in 30 s.

constexpr const char* kMapTmp = "route/map.tmp";
constexpr size_t kMapMaxBytes = 1024u * 1024 * 1024;   // a few states

bool map_first_ok(const uint8_t* p, size_t n) { return core::route::map_header_ok(p, n); }

bool search_first_ok(const uint8_t* p, size_t n) {
    core::route::SearchHeader h;
    if (n < sizeof h) return false;
    std::memcpy(&h, p, sizeof h);
    return std::memcmp(h.magic, core::route::kSearchMagic, 4) == 0 && h.version == core::route::kSearchVersion;
}

// The map and the search index go the same way: to a temporary file, then
// over the old one.
esp_err_t route_file_put(httpd_req_t* r, const char* tmp, const char* path,
                         bool (*first_ok)(const uint8_t*, size_t)) {
    g_web.touch();
    Deps& d = *g_web.d;
    if (!d.card || !d.card->present()) {
        return send_status(r, "404 Not Found", "{\"ok\":false,\"error\":\"no card\"}");
    }
    const size_t size = r->content_len;
    if (size == 0 || size > kMapMaxBytes) {
        return send_status(r, "400 Bad Request", "{\"ok\":false,\"error\":\"not the right kind of file\"}");
    }
    if (const char* err = stream_to_card(r, *d.card, tmp, size, first_ok)) {
        char body[96];
        std::snprintf(body, sizeof body, "{\"ok\":false,\"error\":\"%s\"}", err);
        return send_status(r, "400 Bad Request", body);
    }
    d.card->remove(path);
    if (!hal::ok(d.card->rename(tmp, path))) {
        d.card->remove(tmp);
        return send_status(r, "500 Internal Server Error",
                           "{\"ok\":false,\"error\":\"could not rename it on the card\"}");
    }
    ESP_LOGI(kTag, "%s: %u bytes", path, static_cast<unsigned>(size));
    return send_json(r, "{\"ok\":true}");
}

esp_err_t map_put(httpd_req_t* r) { return route_file_put(r, kMapTmp, kMapPath, map_first_ok); }
esp_err_t search_put(httpd_req_t* r) { return route_file_put(r, "route/search.tmp", kSearchPath, search_first_ok); }

esp_err_t game_delete(httpd_req_t* r) {
    g_web.touch();
    const char* name = r->uri + std::strlen("/games/");
    hal::ICard* card = g_web.d->card;
    if (!g_web.d->games || !core::wifi::valid_game_name(name)) {
        return send_status(r, "400 Bad Request", "{\"ok\":false,\"error\":\"not a .wad name\"}");
    }
    if (!card || !card->present()) {
        return send_status(r, "404 Not Found", "{\"ok\":false,\"error\":\"no card\"}");
    }
    char path[48];
    std::snprintf(path, sizeof path, "games/%s", name);
    if (!hal::ok(card->remove(path))) {
        return send_status(r, "404 Not Found", "{\"ok\":false,\"error\":\"no such file\"}");
    }
    ESP_LOGI(kTag, "deleted %s", path);
    return send_json(r, "{\"ok\":true}");
}

// --- settings -------------------------------------------------------------
//
// The same table CONFIG draws (core::config), so the page cannot offer a
// setting the dash does not have or a range the dash would not accept.
// Actions are left out: each is a button on the dash for a reason, and one
// of them turns this hotspot off.

const char* kind_name(core::config::Kind k) {
    switch (k) {
        case core::config::Kind::Float: return "float";
        case core::config::Kind::Int:   return "int";
        case core::config::Kind::Bool:  return "bool";
        case core::config::Kind::Enum:  return "enum";
        default:                        return "action";
    }
}

esp_err_t settings_get(httpd_req_t* r) {
    namespace cfg = core::config;
    g_web.touch();
    const cfg::Settings* s = g_web.d->settings;
    httpd_resp_set_type(r, "application/json");
    httpd_resp_set_hdr(r, "Cache-Control", "no-store");
    httpd_resp_send_chunk(r, "[", 1);
    bool first = true;
    for (size_t i = 0; s && i < cfg::item_count(); ++i) {
        const cfg::ConfigItem& it = cfg::items()[i];
        if (it.kind == cfg::Kind::Action) continue;
        char item[320];
        int n = std::snprintf(item, sizeof item,
                              "%s{\"key\":%u,\"group\":\"%s\",\"label\":\"%s\","
                              "\"kind\":\"%s\",\"min\":%g,\"max\":%g,\"step\":%g,"
                              "\"unit\":\"%s\",\"value\":%g",
                              first ? "" : ",", static_cast<unsigned>(it.key), it.group,
                              it.label, kind_name(it.kind), static_cast<double>(it.min),
                              static_cast<double>(it.max), static_cast<double>(it.step),
                              it.unit, static_cast<double>(cfg::get(*s, it)));
        if (it.kind == cfg::Kind::Enum) {
            n += std::snprintf(item + n, sizeof item - n, ",\"options\":[");
            for (uint8_t o = 0; o < it.option_count && n < static_cast<int>(sizeof item); ++o) {
                n += std::snprintf(item + n, sizeof item - n, "%s\"%s\"", o ? "," : "",
                                   it.options[o]);
            }
            n += std::snprintf(item + n, sizeof item - n, "]");
        }
        n += std::snprintf(item + n, sizeof item - n, "}");
        if (n >= static_cast<int>(sizeof item)) continue;   // never, but never torn JSON
        first = false;
        httpd_resp_send_chunk(r, item, n);
    }
    httpd_resp_send_chunk(r, "]", 1);
    return httpd_resp_send_chunk(r, nullptr, 0);
}

// POST /api/set?key=257&value=80. The change goes to `logic` as the same
// ConfigSet the config screen posts, so it is applied, clamped, saved to
// NVS and picked up by every module in exactly the same way. The answer is
// the value after the table's clamp, which is what the dash will hold.
esp_err_t settings_set(httpd_req_t* r) {
    namespace cfg = core::config;
    g_web.touch();
    char q[64], key_s[12], val_s[24];
    if (httpd_req_get_url_query_str(r, q, sizeof q) != ESP_OK ||
        httpd_query_key_value(q, "key", key_s, sizeof key_s) != ESP_OK ||
        httpd_query_key_value(q, "value", val_s, sizeof val_s) != ESP_OK) {
        return send_status(r, "400 Bad Request", "{\"ok\":false,\"error\":\"key and value\"}");
    }
    char* end = nullptr;
    const unsigned long key = std::strtoul(key_s, &end, 0);
    const cfg::ConfigItem* it = (end && *end == '\0' && key <= 0xFFFF)
                                    ? cfg::find(static_cast<uint16_t>(key)) : nullptr;
    if (!it || it->kind == cfg::Kind::Action) {
        return send_status(r, "404 Not Found", "{\"ok\":false,\"error\":\"no such setting\"}");
    }
    const float v = std::strtof(val_s, &end);
    if (!end || *end != '\0' || v != v) {
        return send_status(r, "400 Bad Request", "{\"ok\":false,\"error\":\"not a number\"}");
    }
    const float clamped = cfg::clamp(*it, v);
    if (!g_web.d->commands ||
        !g_web.d->commands->post(core::state::Command::config_set(it->key, clamped))) {
        return send_status(r, "503 Service Unavailable",
                           "{\"ok\":false,\"error\":\"the dash is busy, try again\"}");
    }
    char body[64];
    std::snprintf(body, sizeof body, "{\"ok\":true,\"value\":%g}", static_cast<double>(clamped));
    return send_json(r, body);
}

// --- custom layouts (docs/custom-screens.md §7, §8) -------------------------
//
// The editor at /screens. Its files are ui/*.dui on the card; a draft goes
// straight to `render` through Deps::layout and is never written anywhere.
// Every deck that arrives is decoded and validated here before it is kept
// or shown: the same core::layout::decode the card's files go through.

// A whole request body, up to a .dui's limit. PSRAM: one server task.
EXT_RAM_BSS_ATTR uint8_t g_ui_bytes[core::layout::kMaxEncoded];
// Decoded here to check an upload before it is written to the card.
EXT_RAM_BSS_ATTR core::layout::Deck g_ui_check;
// /api/values reads one Frame; too big for the server's stack frame.
EXT_RAM_BSS_ATTR core::state::Frame g_ui_frame;

void emit_chunk(const char* s, size_t n, void* ctx) {
    httpd_resp_send_chunk(static_cast<httpd_req_t*>(ctx), s, static_cast<ssize_t>(n));
}

// The body into g_ui_bytes; the error for the browser, or null.
const char* read_body(httpd_req_t* r, size_t& n) {
    n = 0;
    const size_t size = r->content_len;
    if (size == 0 || size > sizeof g_ui_bytes) return "not a layout file";
    int quiet = 0;
    while (n < size) {
        const int got = httpd_req_recv(r, reinterpret_cast<char*>(g_ui_bytes + n), size - n);
        if (got == HTTPD_SOCK_ERR_TIMEOUT && ++quiet < 3) continue;
        if (got <= 0) return "connection lost";
        quiet = 0;
        n += static_cast<size_t>(got);
        g_web.touch();
    }
    return nullptr;
}

esp_err_t send_layout_error(httpd_req_t* r, const char* what, int index = -1) {
    char body[128];
    std::snprintf(body, sizeof body, "{\"ok\":false,\"error\":\"%s\",\"index\":%d}", what, index);
    return send_status(r, "400 Bad Request", body);
}

esp_err_t screens_page_get(httpd_req_t* r) {
    g_web.touch();
    httpd_resp_set_type(r, "text/html; charset=utf-8");
    return httpd_resp_sendstr(r, kScreensPageStart);
}

esp_err_t fields_get(httpd_req_t* r) {
    g_web.touch();
    httpd_resp_set_type(r, "application/json");
    httpd_resp_set_hdr(r, "Cache-Control", "no-store");
    write_editor_info(emit_chunk, r);
    return httpd_resp_send_chunk(r, nullptr, 0);
}

// GET /api/values?ids=1,14,23: those fields now, as a readout would show them.
esp_err_t values_get(httpd_req_t* r) {
    g_web.touch();
    Deps& d = *g_web.d;
    // A screen has at most 24 readouts: 32 ids is room to spare, and keeps
    // this frame well inside the 1 kB rule.
    char q[224], ids_s[200];
    uint16_t ids[32];
    size_t n = 0;
    if (httpd_req_get_url_query_str(r, q, sizeof q) == ESP_OK &&
        httpd_query_key_value(q, "ids", ids_s, sizeof ids_s) == ESP_OK) {
        n = parse_ids(ids_s, ids, 32);
    }
    core::state::snapshot(*d.slots, d.clock->now_ms(), g_ui_frame);
    core::layout::ShowCtx c;
    c.units = static_cast<core::units::System>(d.settings->unit_system);
    c.tz_offset_h = d.settings->tz_offset_h;
    c.clock_12h = d.settings->clock_12h;
    httpd_resp_set_type(r, "application/json");
    httpd_resp_set_hdr(r, "Cache-Control", "no-store");
    write_values(g_ui_frame, c, ids, n, emit_chunk, r);
    return httpd_resp_send_chunk(r, nullptr, 0);
}

// PUT /api/draft?screen=N: show this deck now, on custom screen N, unsaved.
esp_err_t draft_put(httpd_req_t* r) {
    g_web.touch();
    Deps& d = *g_web.d;
    if (!d.layout) return send_status(r, "404 Not Found", "{\"ok\":false,\"error\":\"no layouts on this build\"}");
    size_t n = 0;
    if (const char* err = read_body(r, n)) return send_layout_error(r, err);
    DeckHandoff& h = d.layout->draft;
    // Render takes a draft within a frame; a free slot is the normal case.
    for (int i = 0; i < 20 && !h.free(); ++i) vTaskDelay(pdMS_TO_TICKS(10));
    if (!h.free()) return send_status(r, "503 Service Unavailable", "{\"ok\":false,\"error\":\"busy\"}");
    core::layout::Error why;
    if (!core::layout::decode(g_ui_bytes, n, h.deck, &why)) return send_layout_error(r, why.what, why.index);
    char q[32], v[8];
    unsigned screen = 0xFF;
    if (httpd_req_get_url_query_str(r, q, sizeof q) == ESP_OK &&
        httpd_query_key_value(q, "screen", v, sizeof v) == ESP_OK) {
        screen = static_cast<unsigned>(std::strtoul(v, nullptr, 10));
    }
    // Where that screen is in the draft's modes, so the dash shows it.
    h.place = 0;
    for (uint8_t m = 0; m < h.deck.mode_count && screen < 0xFF; ++m)
        for (uint8_t i = 0; i < h.deck.modes[m].count; ++i)
            if (h.deck.modes[m].screens[i] == core::layout::kCustomBase + screen && !h.place)
                h.place = static_cast<uint16_t>((m << 8) | i);
    h.post();
    return send_json(r, "{\"ok\":true}");
}

// DELETE /api/draft: Live off. The dash goes back to the card's layout.
esp_err_t draft_delete(httpd_req_t* r) {
    g_web.touch();
    if (g_web.d->layout) g_web.d->layout->draft_end.store(true);
    return send_json(r, "{\"ok\":true}");
}

// GET /api/ui: the active file and why the last one was refused, if it was.
esp_err_t ui_status_get(httpd_req_t* r) {
    g_web.touch();
    Deps& d = *g_web.d;
    char body[160];
    const bool card = d.card && d.card->present();
    std::snprintf(body, sizeof body, "{\"card\":%s,\"active\":\"%s\",\"error\":\"%s\"}",
                  card ? "true" : "false", d.layout ? d.layout->active : "",
                  d.layout ? d.layout->error : "");
    return send_json(r, body);
}

// POST /api/ui?active=enduro.dui (or empty for stock).
esp_err_t ui_active_post(httpd_req_t* r) {
    g_web.touch();
    Deps& d = *g_web.d;
    char q[64], name[kUiNameLen] = {};
    if (httpd_req_get_url_query_str(r, q, sizeof q) == ESP_OK)
        httpd_query_key_value(q, "active", name, sizeof name);
    if (name[0] && !valid_ui_name(name)) return send_layout_error(r, "not a .dui name");
    if (!d.card || !d.card->present() || !d.layout)
        return send_status(r, "404 Not Found", "{\"ok\":false,\"error\":\"no card\"}");
    if (!hal::ok(set_active(*d.card, name)))
        return send_status(r, "500 Internal Server Error", "{\"ok\":false,\"error\":\"the card refused it\"}");
    d.layout->reload.store(true);
    return send_json(r, "{\"ok\":true}");
}

// GET /api/ui/stock: the compiled-in layout, encoded, to start a file from.
esp_err_t ui_stock_get(httpd_req_t* r) {
    g_web.touch();
    core::layout::default_deck(g_ui_check);
    const size_t n = core::layout::encode(g_ui_check, g_ui_bytes, sizeof g_ui_bytes);
    httpd_resp_set_type(r, "application/octet-stream");
    return httpd_resp_send(r, reinterpret_cast<const char*>(g_ui_bytes), static_cast<ssize_t>(n));
}

bool ui_name_ok(const char* name) { return valid_ui_name(name); }

// GET /ui/ lists the card's layouts; GET /ui/<name>.dui downloads one.
esp_err_t ui_file_get(httpd_req_t* r) {
    const char* name = r->uri + std::strlen("/ui/");
    if (!*name) return list_dir(r, kUiDir, ui_name_ok);
    g_web.touch();
    Deps& d = *g_web.d;
    if (!valid_ui_name(name)) return send_layout_error(r, "not a .dui name");
    if (!d.card || !d.card->present())
        return send_status(r, "404 Not Found", "{\"ok\":false,\"error\":\"no card\"}");
    char path[48];
    std::snprintf(path, sizeof path, "%s/%s", kUiDir, name);
    size_t size = 0, got = 0;
    if (!hal::ok(d.card->size_of(path, size)) || size > sizeof g_ui_bytes ||
        !hal::ok(d.card->read_at(path, 0, g_ui_bytes, size, got)) || got != size) {
        return send_status(r, "404 Not Found", "{\"ok\":false,\"error\":\"no such file\"}");
    }
    httpd_resp_set_type(r, "application/octet-stream");
    httpd_resp_set_hdr(r, "Cache-Control", "no-store");
    return httpd_resp_send(r, reinterpret_cast<const char*>(g_ui_bytes), static_cast<ssize_t>(size));
}

// PUT /ui/<name>.dui: checked whole, then written through a .tmp. If it is
// the active one, `storage` reads it again and the dash shows it.
esp_err_t ui_file_put(httpd_req_t* r) {
    g_web.touch();
    Deps& d = *g_web.d;
    const char* name = r->uri + std::strlen("/ui/");
    if (!valid_ui_name(name)) return send_layout_error(r, "name: a-z, 0-9 and -, then .dui");
    if (!d.card || !d.card->present())
        return send_status(r, "404 Not Found", "{\"ok\":false,\"error\":\"no card\"}");
    size_t n = 0;
    if (const char* err = read_body(r, n)) return send_layout_error(r, err);
    core::layout::Error why;
    if (!core::layout::decode(g_ui_bytes, n, g_ui_check, &why)) return send_layout_error(r, why.what, why.index);
    if (!hal::ok(write_ui_file(*d.card, name, g_ui_bytes, n)))
        return send_status(r, "500 Internal Server Error", "{\"ok\":false,\"error\":\"the card refused it\"}");
    if (d.layout && std::strcmp(d.layout->active, name) == 0) d.layout->reload.store(true);
    ESP_LOGI(kTag, "ui/%s: %u bytes", name, static_cast<unsigned>(n));
    return send_json(r, "{\"ok\":true}");
}

esp_err_t ui_file_delete(httpd_req_t* r) {
    g_web.touch();
    Deps& d = *g_web.d;
    const char* name = r->uri + std::strlen("/ui/");
    if (!valid_ui_name(name)) return send_layout_error(r, "not a .dui name");
    if (!d.card || !d.card->present())
        return send_status(r, "404 Not Found", "{\"ok\":false,\"error\":\"no card\"}");
    char path[48];
    std::snprintf(path, sizeof path, "%s/%s", kUiDir, name);
    d.card->remove(path);
    if (d.layout && std::strcmp(d.layout->active, name) == 0) {
        set_active(*d.card, "");
        d.layout->reload.store(true);
    }
    return send_json(r, "{\"ok\":true}");
}

// Firmware in. The body goes to `ota` through the stream; the answer is
// whatever `ota` made of it.
esp_err_t fw_post(httpd_req_t* r) {
    g_web.touch();
    Deps& d = *g_web.d;
    auto* sb = static_cast<StreamBufferHandle_t>(d.ota_stream);
    if (!sb) return httpd_resp_send_err(r, HTTPD_500_INTERNAL_SERVER_ERROR, "no stream");
    const size_t size = r->content_len;
    if (size < core::ota::kHeaderBytes || size > 0x600000) {
        return httpd_resp_send_err(r, HTTPD_400_BAD_REQUEST, "not a dash.bin");
    }

    // Not while an install is under way. One whose upload was cut off is
    // still waiting on the stream (ota gives up after 10 s of silence), and
    // xStreamBufferReset does nothing while a reader is blocked on it: a
    // retry inside that window fed its bytes to the old install as the rest
    // of the old image, both failed, and this request could be answered
    // with the old one's verdict. The page says to try again shortly.
    {
        const core::ota::Install now = d.slots->ota.get().install;
        if (now == core::ota::Install::Checking || now == core::ota::Install::Writing) {
            return send_status(r, "409 Conflict",
                               "{\"ok\":false,\"error\":\"an install is still running, "
                               "try again in a few seconds\"}");
        }
    }

    // Anything left from an upload that was cut off goes first.
    xStreamBufferReset(sb);
    const uint32_t gen_before = d.slots->ota.generation();
    d.slots->ota_upload.publish(core::state::OtaUpload{static_cast<uint32_t>(size)});

    size_t sent = 0;
    int quiet = 0;     // receive timeouts in a row (10 s each): a phone gone
                       // without closing would hold the server, and stop(), forever
    while (sent < size) {
        const size_t want = size - sent < kChunk ? size - sent : kChunk;
        const int n = httpd_req_recv(r, reinterpret_cast<char*>(g_buf), want);
        if (n == HTTPD_SOCK_ERR_TIMEOUT && ++quiet < 3) continue;
        if (n <= 0) {
            // The phone went away. `ota` notices the stream stall and
            // abandons the half-written slot by itself.
            ESP_LOGW(kTag, "upload cut off at %u of %u", static_cast<unsigned>(sent),
                     static_cast<unsigned>(size));
            return ESP_FAIL;
        }
        size_t queued = 0;
        while (queued < static_cast<size_t>(n)) {
            const size_t q = xStreamBufferSend(sb, g_buf + queued, n - queued,
                                               pdMS_TO_TICKS(10000));
            if (q == 0) {
                return httpd_resp_send_err(r, HTTPD_500_INTERNAL_SERVER_ERROR,
                                           "the dash stopped taking the upload");
            }
            queued += q;
        }
        sent += n;
        quiet = 0;
        g_web.touch();
    }

    // Wait for `ota` to come to a verdict on this upload.
    const uint32_t t0 = d.clock->now_ms();
    for (;;) {
        const core::state::Ota o = d.slots->ota.get();
        const bool fresh = d.slots->ota.generation() != gen_before;
        if (fresh && (o.install == core::ota::Install::Done ||
                      o.install == core::ota::Install::Failed)) {
            char body[160];
            if (o.install == core::ota::Install::Done) {
                std::snprintf(body, sizeof body, "{\"ok\":true,\"dev\":\"%s\"}", o.other_ver);
            } else {
                std::snprintf(body, sizeof body, "{\"ok\":false,\"error\":\"%s%s%s\"}",
                              core::ota::install_error_name(o.error),
                              o.error == core::ota::InstallError::BadImage ? ": " : "",
                              o.error == core::ota::InstallError::BadImage
                                  ? core::ota::image_error_name(o.image_error) : "");
            }
            g_web.touch();
            return send_json(r, body);
        }
        if (d.clock->now_ms() - t0 > kInstallWaitMs) {
            return send_json(r, "{\"ok\":false,\"error\":\"no answer from the installer\"}");
        }
        vTaskDelay(pdMS_TO_TICKS(200));
    }
}

httpd_handle_t start_server() {
    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.core_id = 1;
    cfg.task_priority = 3;
    cfg.stack_size = 6144;
    cfg.max_uri_handlers = 28;   // 26 in use
    cfg.uri_match_fn = httpd_uri_match_wildcard;
    cfg.lru_purge_enable = true;
    cfg.recv_wait_timeout = 10;
    cfg.send_wait_timeout = 10;
    httpd_handle_t h = nullptr;
    if (httpd_start(&h, &cfg) != ESP_OK) return nullptr;

    const httpd_uri_t uris[] = {
        {"/",              HTTP_GET,  page_get,      nullptr},
        {"/api/status",    HTTP_GET,  status_get,    nullptr},
        {"/api/logs",      HTTP_GET,  logs_list_get, nullptr},
        {"/logs/*",        HTTP_GET,  log_get,       nullptr},
        {"/logs/*",        HTTP_DELETE, log_delete,  nullptr},
        {"/api/settings",  HTTP_GET,  settings_get,  nullptr},
        {"/api/set",       HTTP_POST, settings_set,  nullptr},
        {"/fw/stable.bin", HTTP_GET,  fw_get,        nullptr},
        {"/fw/dev.bin",    HTTP_GET,  fw_get,        nullptr},
        {"/fw",            HTTP_POST, fw_post,       nullptr},
        {"/api/games",     HTTP_GET,  games_list_get, nullptr},
        {"/games/*",       HTTP_PUT,  game_put,      nullptr},
        {"/games/*",       HTTP_DELETE, game_delete, nullptr},
        {"/route/map.rgf", HTTP_PUT,  map_put,       nullptr},
        {"/route/search.idx", HTTP_PUT, search_put,  nullptr},
        {"/screens",       HTTP_GET,  screens_page_get, nullptr},
        {"/api/fields",    HTTP_GET,  fields_get,    nullptr},
        {"/api/values",    HTTP_GET,  values_get,    nullptr},
        {"/api/draft",     HTTP_PUT,  draft_put,     nullptr},
        {"/api/draft",     HTTP_DELETE, draft_delete, nullptr},
        {"/api/ui",        HTTP_GET,  ui_status_get, nullptr},
        {"/api/ui",        HTTP_POST, ui_active_post, nullptr},
        {"/api/ui/stock",  HTTP_GET,  ui_stock_get,  nullptr},
        {"/ui/*",          HTTP_GET,  ui_file_get,   nullptr},
        {"/ui/*",          HTTP_PUT,  ui_file_put,   nullptr},
        {"/ui/*",          HTTP_DELETE, ui_file_delete, nullptr},
    };
    static_assert(sizeof uris / sizeof uris[0] <= 28, "raise max_uri_handlers");
    for (const httpd_uri_t& u : uris) httpd_register_uri_handler(h, &u);
    return h;
}

// --- the radio ------------------------------------------------------------

void on_wifi_event(void*, esp_event_base_t, int32_t id, void*) {
    if (id == WIFI_EVENT_AP_STACONNECTED) {
        g_web.clients.fetch_add(1);
        g_web.touch();
    } else if (id == WIFI_EVENT_AP_STADISCONNECTED) {
        if (g_web.clients.load() > 0) g_web.clients.fetch_sub(1);
    }
}

class Hotspot {
public:
    explicit Hotspot(Deps& d) : d_(d) {}

    void run() {
        uint32_t request_gen = d_.slots->wifi_request.generation();
        uint32_t last_pub_ms = 0;
        for (;;) {
            vTaskDelay(pdMS_TO_TICKS(kTickMs));
            uint32_t now = d_.clock->now_ms();

            const uint32_t gen = d_.slots->wifi_request.generation();
            if (gen != request_gen) {
                request_gen = gen;
                const auto op = d_.slots->wifi_request.get().op;
                if (op == core::state::WifiRequest::On) {
                    // The phone's log fetch: up, or kept up and its idle timer reset.
                    if (w_.state != core::wifi::State::On) start();
                    else g_web.touch();
                } else if (w_.state == core::wifi::State::On) {
                    stop("turned off");
                } else if (op == core::state::WifiRequest::Toggle) {
                    start();
                }
            }

            if (w_.state != core::wifi::State::On) {
                listen_for_adapter(now);
                continue;
            }
            // Read the clock again: start() above stamps last_use later than
            // `now`, and an unsigned now - last would then read as days idle.
            now = d_.clock->now_ms();
            const float mph = d_.slots->motion.get().best_mph;
            const uint32_t last = g_web.last_use_ms.load();
            if (core::wifi::should_stop(now, last, mph)) {
                stop(mph > core::wifi::kMovingMph ? "moving" : "idle");
                continue;
            }
            if (now - last_pub_ms >= 1000) {
                if (now / 5000 != last_pub_ms / 5000) log_ram("on");
                last_pub_ms = now;
                w_.clients = g_web.clients.load();
                w_.off_in_s = static_cast<uint16_t>(core::wifi::off_in_s(now, last));
                publish();
            }
        }
    }

private:
    void publish() { d_.slots->wifi.publish(w_); }

    // Today's password: the stored one while the local date is the day it
    // was made (or unknown), else a new one, stored with its day. Written
    // at most once a day and only stopped, since a flash write stalls core 0.
    void day_password(char* out) {
        struct Stored {
            char    pass[core::wifi::kPassLen + 1];
            int32_t day;
        } st{};
        const core::state::Gnss g = d_.slots->gnss.get();
        const int32_t today = core::wifi::local_day(g.year, g.month, g.day, g.utc_ms,
                                                    d_.settings->tz_offset_h);
        nvs_handle_t h;
        bool have = false;
        if (nvs_open(kPassNs, NVS_READONLY, &h) == ESP_OK) {
            size_t n = sizeof st;
            have = nvs_get_blob(h, kPassKey, &st, &n) == ESP_OK && n == sizeof st &&
                   st.pass[core::wifi::kPassLen] == '\0' &&
                   std::strlen(st.pass) == core::wifi::kPassLen;
            nvs_close(h);
        }
        if (core::wifi::keep_password(have, st.day, today)) {
            std::memcpy(out, st.pass, sizeof st.pass);
            return;
        }
        core::wifi::make_password(esp_random(), esp_random(), out);
        if (d_.slots->motion.get().best_mph >= core::flash::kStillWheelMph) return;
        std::memcpy(st.pass, out, sizeof st.pass);
        st.day = today;
        if (nvs_open(kPassNs, NVS_READWRITE, &h) != ESP_OK) return;
        nvs_set_blob(h, kPassKey, &st, sizeof st);
        nvs_commit(h);
        nvs_close(h);
    }
    static constexpr const char* kPassNs = "wifipw";
    static constexpr const char* kPassKey = "day";

    void start() {
        w_ = core::state::Wifi{};
        w_.state = core::wifi::State::Starting;
        publish();
        log_ram("before start");
        // The health slot, not the tracker: that is keeper's, and this is
        // another task.
        if (!d_.slots->health.get().ok(core::state::Dev::BleHost)) {
            ESP_LOGW(kTag, "no link to the C6, so no Wi-Fi");
            w_.state = core::wifi::State::Failed;
            publish();
            return;
        }

        day_password(w_.pass);
        const esp_err_t up = bring_up();
        if (up != ESP_OK) {
            if (up == ESP_ERR_NOT_SUPPORTED || ++refusals_ >= kRefusalsBeforeC6Update) {
                ESP_LOGW(kTag, "the C6 refuses Wi-Fi: replacing its firmware");
                w_.state = core::wifi::State::UpdatingC6;
                w_.pass[0] = '\0';
                publish();
                c6_firmware_push_now();           // restarts the dash on success
            }
            w_ = core::state::Wifi{};
            w_.state = core::wifi::State::Failed;
            publish();
            return;
        }
        refusals_ = 0;
        g_web.touch();
        g_web.clients.store(0);
        server_ = start_server();
        if (!server_) {
            ESP_LOGE(kTag, "web server did not start");
            radio_down();
            w_.state = core::wifi::State::Failed;
            publish();
            return;
        }
        w_.state = core::wifi::State::On;
        w_.off_in_s = static_cast<uint16_t>(core::wifi::kIdleOffMs / 1000u);
        ESP_LOGI(kTag, "hotspot \"%s\" up at 192.168.4.1", core::wifi::kSsid);
        log_ram("up");
        publish();
    }

    // The station the adapter is heard through, kept up while the setting
    // is on and the hotspot is not. Tried again every kListenRetryMs: the
    // C6 may not be up yet, or may be on a build without Wi-Fi.
    void listen_for_adapter(uint32_t now) {
        const bool want = d_.settings->ecu_on;
        if (!want) {
            if (sta_) radio_down();
            return;
        }
        if (sta_ || now - listen_tried_ms_ < kListenRetryMs) return;
        listen_tried_ms_ = now;
        if (!d_.slots->health.get().ok(core::state::Dev::BleHost)) return;
        esp_err_t e = init_wifi();
        if (e == ESP_OK) e = esp_wifi_set_mode(WIFI_MODE_STA);
        if (e == ESP_OK) e = esp_wifi_start();
        if (e == ESP_OK) e = esp_wifi_set_channel(core::ecu::kChannel, WIFI_SECOND_CHAN_NONE);
        demote_radio_tasks(false);
        if (e != ESP_OK) {
            ESP_LOGW(kTag, "not listening for the adapter: %s", esp_err_to_name(e));
            esp_wifi_stop();
            return;
        }
        sta_ = true;
        if (d_.engine) d_.engine->attach();
        ESP_LOGI(kTag, "listening for the K-line adapter on channel %u", core::ecu::kChannel);
        log_ram("adapter");
    }

    // The hotspot off: down to the adapter's station if that is wanted,
    // else the radio off.
    void radio_down() {
        if (sta_ && d_.settings->ecu_on) {
            esp_wifi_set_mode(WIFI_MODE_STA);
            esp_wifi_set_channel(core::ecu::kChannel, WIFI_SECOND_CHAN_NONE);
        } else {
            esp_wifi_stop();
            sta_ = false;
        }
    }

    esp_err_t init_wifi() {
        // The netif once per boot, whatever the C6 says: making the default
        // AP netif a second time asserts inside esp_netif.
        if (!netif_made_) {
            esp_netif_init();
            const esp_err_t ev = esp_event_loop_create_default();
            if (ev != ESP_OK && ev != ESP_ERR_INVALID_STATE) return ev;
            esp_netif_create_default_wifi_ap();
            esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_wifi_event, nullptr);
            netif_made_ = true;
        }
        if (!inited_) {
            wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
            const esp_err_t e = esp_wifi_init(&cfg);
            if (e != ESP_OK) {
                ESP_LOGW(kTag, "esp_wifi_init: %s", esp_err_to_name(e));
                return e;
            }
            inited_ = true;
        }
        return ESP_OK;
    }

    esp_err_t bring_up() {
        const esp_err_t init = init_wifi();
        if (init != ESP_OK) return init;
        wifi_config_t ap = {};
        std::snprintf(reinterpret_cast<char*>(ap.ap.ssid), sizeof ap.ap.ssid, "%s",
                      core::wifi::kSsid);
        ap.ap.ssid_len = static_cast<uint8_t>(std::strlen(core::wifi::kSsid));
        std::snprintf(reinterpret_cast<char*>(ap.ap.password), sizeof ap.ap.password, "%s",
                      w_.pass);
        ap.ap.channel = core::ecu::kChannel;
        ap.ap.max_connection = 2;
        ap.ap.authmode = WIFI_AUTH_WPA2_PSK;
        ap.ap.pmf_cfg.required = false;
        // Beside the adapter's station if that is up; alone otherwise.
        esp_err_t e = esp_wifi_set_mode(sta_ ? WIFI_MODE_APSTA : WIFI_MODE_AP);
        if (e == ESP_OK) e = esp_wifi_set_config(WIFI_IF_AP, &ap);
        if (e == ESP_OK) e = esp_wifi_start();
        // The event loop above, and whatever esp_wifi_init made on the
        // hosted side, come in above ctrl; take them down at once rather
        // than at ble's next once-a-second pass.
        demote_radio_tasks(false);
        if (e != ESP_OK) ESP_LOGW(kTag, "hotspot did not start: %s", esp_err_to_name(e));
        return e;
    }

    void stop(const char* why) {
        if (server_) {
            httpd_stop(server_);
            server_ = nullptr;
        }
        radio_down();
        ESP_LOGI(kTag, "hotspot off (%s)", why);
        log_ram("off");
        w_ = core::state::Wifi{};
        publish();
    }

    Deps& d_;
    core::state::Wifi w_;
    httpd_handle_t server_ = nullptr;
    bool netif_made_ = false;
    bool inited_ = false;
    int refusals_ = 0;
    bool sta_ = false;                // the adapter's station is up
    uint32_t listen_tried_ms_ = 0;
};

void wifi_task(void* arg) {
    Deps& d = *static_cast<Deps*>(arg);
    g_web.d = &d;
    static Hotspot hotspot(d);
    hotspot.run();
}

}  // namespace

void start_wifi(Deps& d) {
    d.slots->wifi.publish(core::state::Wifi{});
    xTaskCreatePinnedToCore(wifi_task, "wifi", 4096, &d, 3, nullptr, 1);
}

}  // namespace services
