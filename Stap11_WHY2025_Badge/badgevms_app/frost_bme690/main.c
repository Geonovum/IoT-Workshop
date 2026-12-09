/*
 * IoT Workshop - Stap 11: WHY2025 badge -> SensorThings API 2.0 (FROST)
 *
 * Native BadgeVMS-app. Na een keer installeren doet deze app alles zelf:
 *  1. verbinden met de WiFi die in de instellingen van de badge staat
 *  2. zichzelf aanmelden bij de FROST-server van de workshop:
 *     - Sensor "BME-690" zoeken (of aanmaken)
 *     - een Thing "WHY2025-<MAC-adres>" met Datastreams zoeken (of aanmaken)
 *  3. elke minuut de BME690 (en de stand van de BMI270) uitlezen en
 *     de waarden als Observations posten
 *
 * Op het scherm en op de seriele console (USB) zie je wat de app doet.
 * Afsluiten met ESC.
 */

#include <badgevms/device.h>
#include <badgevms/misc_funcs.h>
#include <badgevms/wifi.h>
#include <curl/curl.h>
#include <SDL3/SDL.h>

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* --- Instellingen ------------------------------------------------------- */

#define FROST_HOST_PATH  "stapi.delathouwer.me/FROST-Server/v2.0"
#define INTERVAL_MS      60000u   /* om de hoeveel ms meten en versturen */
#define RETRY_MS         15000u   /* wachttijd na een fout */
#define SENSOR_NAME      "BME-690"

/* ObservedProperty-id's op de workshopserver */
#define OP_TEMPERATURE   1
#define OP_HUMIDITY      2
#define OP_PRESSURE      4
#define OP_ANGLE         10
#define OP_RESISTANCE    16

/* --- Datastreams -------------------------------------------------------- */

typedef struct {
    char const *key;        /* korte naam op het scherm */
    char const *name;       /* naam van de Datastream in FROST */
    char const *description;
    int         op_id;
    char const *uom_code;   /* UCUM */
    char const *uom_label;
    char const *uom_symbol;
    char const *uom_href;   /* QUDT */
    char const *fmt;        /* opmaak van de waarde */
    long        id;         /* Datastream-id op de server, 0 = onbekend */
    float       value;
    int         valid;
} stream_t;

static stream_t streams[] = {
    {"temp", "Air Temperature DS", "Datastream for recording temperature", OP_TEMPERATURE,
     "Cel", "Degree Celsius", "\xC2\xB0" "C", "https://qudt.org/vocab/unit/DEG_C", "%.2f"},
    {"hum", "Rel. Humidity DS", "Datastream for recording relative humidity", OP_HUMIDITY,
     "%", "Percent relative humidity", "% rH", "https://qudt.org/vocab/unit/PERCENT_RH", "%.1f"},
    {"press", "Pressure DS", "Datastream for recording pressure", OP_PRESSURE,
     "hPa", "Hectopascal", "hPa", "https://qudt.org/vocab/unit/HectoPA", "%.2f"},
    {"gas", "Gas Resistance DS", "Datastream for recording gas sensor resistance", OP_RESISTANCE,
     "Ohm", "Ohm", "\xCE\xA9", "https://qudt.org/vocab/unit/OHM", "%.0f"},
    {"angle", "Orientation DS", "Datastream for recording the orientation of the badge", OP_ANGLE,
     "deg", "Degree", "\xC2\xB0", "https://qudt.org/vocab/unit/DEG", "%.0f"},
};
#define NUM_STREAMS ((int)(sizeof(streams) / sizeof(streams[0])))
#define STREAM_ANGLE 4

/* --- Log op scherm en console ------------------------------------------ */

#define LOG_LINES 14
#define LOG_WIDTH 44

static char log_buf[LOG_LINES][LOG_WIDTH + 1];
static int  log_next;
static char status_line[LOG_WIDTH + 1] = "Starten...";

static void logf_(char const *fmt, ...) {
    char    line[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    printf("[frost] %s\n", line);
    strncpy(log_buf[log_next], line, LOG_WIDTH);
    log_buf[log_next][LOG_WIDTH] = 0;
    log_next = (log_next + 1) % LOG_LINES;
}

static void set_status(char const *s) {
    strncpy(status_line, s, LOG_WIDTH);
    status_line[LOG_WIDTH] = 0;
    logf_("%s", s);
}

/* --- HTTP via libcurl --------------------------------------------------- */

static char base_url[128];
static char resp_buf[8192];
static size_t resp_len;
static char location_hdr[256];

static size_t write_cb(char *ptr, size_t size, size_t nmemb, void *userdata) {
    (void)userdata;
    size_t n = size * nmemb;
    if (resp_len + n >= sizeof(resp_buf)) n = sizeof(resp_buf) - 1 - resp_len;
    memcpy(resp_buf + resp_len, ptr, n);
    resp_len += n;
    resp_buf[resp_len] = 0;
    return size * nmemb;
}

static size_t header_cb(char *buf, size_t size, size_t nitems, void *userdata) {
    (void)userdata;
    size_t n = size * nitems;
    char const *key = "location:";
    size_t k = strlen(key);
    if (n > k) {
        size_t i;
        for (i = 0; i < k; i++) {
            char c = buf[i];
            if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
            if (c != key[i]) break;
        }
        if (i == k) {
            size_t start = k;
            while (start < n && buf[start] == ' ') start++;
            size_t len = n - start;
            while (len > 0 && (buf[start + len - 1] == '\r' || buf[start + len - 1] == '\n')) len--;
            if (len >= sizeof(location_hdr)) len = sizeof(location_hdr) - 1;
            memcpy(location_hdr, buf + start, len);
            location_hdr[len] = 0;
        }
    }
    return n;
}

/* Voert een HTTP-request uit op base_url + path. Geeft de HTTP-statuscode terug,
 * of een negatief curl-foutnummer. body == NULL betekent GET. */
static long http(char const *method, char const *path, char const *body) {
    char url[512];
    snprintf(url, sizeof(url), "%s%s", base_url, path);
    resp_len = 0;
    resp_buf[0] = 0;
    location_hdr[0] = 0;

    CURL *curl = curl_easy_init();
    if (!curl) return -1;

    struct curl_slist *headers = NULL;
    curl_easy_setopt(curl, CURLOPT_URL, url);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "IoT-Workshop-WHY2025-badge/1.0");
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 20L);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, write_cb);
    curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, header_cb);
    if (body) {
        headers = curl_slist_append(headers, "Content-Type: application/json");
        curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
        curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, method);
        curl_easy_setopt(curl, CURLOPT_POSTFIELDS, body);
    }

    CURLcode res = curl_easy_perform(curl);
    long code = 0;
    if (res == CURLE_OK) {
        curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &code);
    } else {
        printf("[frost] curl: %s\n", curl_easy_strerror(res));
        code = -(long)res;
    }
    if (headers) curl_slist_free_all(headers);
    curl_easy_cleanup(curl);

    /* Lukt HTTPS niet (certificaten), dan verder via HTTP. De workshopserver accepteert beide. */
    /* curl-foutcodes voor SSL-problemen, als getal omdat de curl-headers van BadgeVMS
     * niet alle namen kennen: 35 connect, 51/60 certificaat, 58 client cert, 77 CA-bestand */
    if (code == -35L || code == -51L || code == -58L || code == -60L || code == -77L) {
        if (strncmp(base_url, "https://", 8) == 0) {
            snprintf(base_url, sizeof(base_url), "http://%s", FROST_HOST_PATH);
            logf_("HTTPS faalt, verder via HTTP");
            return http(method, path, body);
        }
    }
    return code;
}

/* id uit een Location-header zoals .../Things(12) */
static long id_from_location(void) {
    char *open = strrchr(location_hdr, '(');
    return open ? strtol(open + 1, NULL, 10) : 0;
}

/* Eerste "id":<getal> in de response */
static long first_id(char const *json) {
    char const *p = strstr(json, "\"id\":");
    return p ? strtol(p + 5, NULL, 10) : 0;
}

/* Zoekt in de response een object met "name":"<name>" en geeft zijn "id" terug */
static long id_for_name(char const *json, char const *name) {
    char pattern[96];
    snprintf(pattern, sizeof(pattern), "\"name\":\"%s\"", name);
    char const *p = strstr(json, pattern);
    if (!p) return 0;
    char const *start = p;
    while (start > json && *start != '{') start--;
    char const *idp = strstr(start, "\"id\":");
    if (!idp || idp > p) return 0;
    return strtol(idp + 5, NULL, 10);
}

/* --- Aanmelden bij FROST ------------------------------------------------ */

static char thing_name[48];
static long thing_id;
static long sensor_id;
static int  have_orientation;

static int find_or_create_sensor(void) {
    long code = http("GET", "/Sensors?$filter=name%20eq%20%27" SENSOR_NAME "%27&$select=id", NULL);
    if (code != 200) {
        logf_("Sensors opvragen faalt (%ld)", code);
        return 0;
    }
    sensor_id = first_id(resp_buf);
    if (sensor_id) {
        logf_("Sensor %s: id %ld", SENSOR_NAME, sensor_id);
        return 1;
    }
    code = http("POST", "/Sensors",
                "{\"name\":\"" SENSOR_NAME "\","
                "\"description\":\"Bosch gas, pressure, temperature & humidity sensor (WHY2025 badge)\","
                "\"encodingType\":\"application/pdf\","
                "\"metadata\":\"https://www.bosch-sensortec.com/products/environmental-sensors/gas-sensors/bme690/\"}");
    sensor_id = id_from_location();
    if (code != 201 || !sensor_id) {
        logf_("Sensor aanmaken faalt (%ld)", code);
        return 0;
    }
    logf_("Sensor %s aangemaakt: id %ld", SENSOR_NAME, sensor_id);
    return 1;
}

/* Leest de Datastream-id's uit resp_buf. Geeft het aantal gevonden streams terug. */
static int match_streams(void) {
    int found = 0;
    for (int i = 0; i < NUM_STREAMS; i++) {
        streams[i].id = id_for_name(resp_buf, streams[i].name);
        if (streams[i].id) found++;
    }
    return found;
}

static int create_thing(void) {
    static char body[4096];
    size_t      n = 0;
    n += snprintf(body + n, sizeof(body) - n,
                  "{\"name\":\"%s\",\"description\":\"WHY2025 badge\",\"properties\":{},\"Datastreams\":[",
                  thing_name);
    int first = 1;
    for (int i = 0; i < NUM_STREAMS; i++) {
        if (i == STREAM_ANGLE && !have_orientation) continue;
        stream_t *s = &streams[i];
        n += snprintf(body + n, sizeof(body) - n,
                      "%s{\"name\":\"%s\",\"description\":\"%s\","
                      "\"resultType\":{\"type\":\"Quantity\",\"definition\":\"ObservedProperties(%d)\","
                      "\"uom\":{\"code\":\"%s\",\"label\":\"%s\",\"symbol\":\"%s\",\"href\":\"%s\"}},"
                      "\"Sensor\":{\"id\":%ld}}",
                      first ? "" : ",", s->name, s->description, s->op_id, s->uom_code, s->uom_label,
                      s->uom_symbol, s->uom_href, sensor_id);
        first = 0;
    }
    n += snprintf(body + n, sizeof(body) - n, "]}");
    if (n >= sizeof(body)) {
        logf_("Thing-body te groot");
        return 0;
    }

    long code = http("POST", "/Things", body);
    thing_id  = id_from_location();
    if (code != 201 || !thing_id) {
        logf_("Thing aanmaken faalt (%ld)", code);
        if (resp_len) logf_("%.40s", resp_buf);
        return 0;
    }
    logf_("Thing aangemaakt: id %ld", thing_id);

    char path[96];
    snprintf(path, sizeof(path), "/Things(%ld)/Datastreams?$select=id,name", thing_id);
    code = http("GET", path, NULL);
    if (code != 200) {
        logf_("Datastreams opvragen faalt (%ld)", code);
        return 0;
    }
    match_streams();
    return 1;
}

static int register_badge(void) {
    if (!find_or_create_sensor()) return 0;

    char path[256];
    char encoded[64];
    /* ':' in het MAC-adres URL-encoderen */
    size_t j = 0;
    for (size_t i = 0; thing_name[i] && j < sizeof(encoded) - 4; i++) {
        if (thing_name[i] == ':') {
            memcpy(encoded + j, "%3A", 3);
            j += 3;
        } else {
            encoded[j++] = thing_name[i];
        }
    }
    encoded[j] = 0;
    snprintf(path, sizeof(path),
             "/Things?$filter=name%%20eq%%20%%27%s%%27&$select=id&$expand=Datastreams($select=id,name)", encoded);

    long code = http("GET", path, NULL);
    if (code != 200) {
        logf_("Things opvragen faalt (%ld)", code);
        return 0;
    }
    thing_id = first_id(resp_buf);
    if (thing_id) {
        int found = match_streams();
        logf_("Thing %ld gevonden, %d Datastreams", thing_id, found);
        if (found == 0) logf_("Let op: geen bekende Datastreams");
        return 1;
    }
    logf_("Nieuw Thing %s", thing_name);
    return create_thing();
}

/* --- Meten en versturen ------------------------------------------------- */

static gas_device_t         *gas;
static orientation_device_t *orientation;

static void measure(void) {
    for (int i = 0; i < NUM_STREAMS; i++) streams[i].valid = 0;

    if (gas) {
        float t = gas->_get_temperature(gas);
        float h = gas->_get_humidity(gas);
        float p = gas->_get_pressure(gas) / 100.0f; /* Pa -> hPa */
        float g = gas->_get_gas_resistance(gas);
        /* De driver kan bij een fout onzin teruggeven: alleen plausibele waarden versturen */
        if (t > -40.0f && t < 85.0f) { streams[0].value = t; streams[0].valid = 1; }
        if (h >= 0.0f && h <= 100.0f) { streams[1].value = h; streams[1].valid = 1; }
        if (p > 300.0f && p < 1100.0f) { streams[2].value = p; streams[2].valid = 1; }
        if (g > 0.0f && g < 1.0e9f) { streams[3].value = g; streams[3].valid = 1; }
    }
    if (orientation) {
        int deg = orientation->_get_orientation_degrees(orientation);
        if (deg >= 0 && deg < 360) { streams[STREAM_ANGLE].value = (float)deg; streams[STREAM_ANGLE].valid = 1; }
    }
}

static int transmit(void) {
    int ok = 0, tried = 0;
    for (int i = 0; i < NUM_STREAMS; i++) {
        stream_t *s = &streams[i];
        if (!s->valid || !s->id) continue;
        char path[64], body[64], val[32];
        snprintf(val, sizeof(val), s->fmt, (double)s->value);
        snprintf(path, sizeof(path), "/Datastreams(%ld)/Observations", s->id);
        snprintf(body, sizeof(body), "{\"result\":%s}", val);
        long code = http("POST", path, body);
        tried++;
        if (code == 201) ok++;
        else logf_("%s: POST faalt (%ld)", s->key, code);
    }
    logf_("%d van %d metingen verstuurd", ok, tried);
    return tried > 0 && ok == tried;
}

/* --- Scherm --------------------------------------------------------------- */

static SDL_Window   *window;
static SDL_Renderer *renderer;

static void draw(void) {
    if (!renderer) return;
    SDL_SetRenderDrawColor(renderer, 10, 20, 40, 255);
    SDL_RenderClear(renderer);

    float y = 8;
    SDL_SetRenderDrawColor(renderer, 120, 200, 255, 255);
    SDL_RenderDebugText(renderer, 8, y, "WHY2025 badge -> FROST (STA 2.0)");
    y += 14;
    SDL_SetRenderDrawColor(renderer, 200, 200, 200, 255);
    SDL_RenderDebugText(renderer, 8, y, thing_name);
    y += 12;
    SDL_RenderDebugText(renderer, 8, y, status_line);
    y += 18;

    for (int i = 0; i < NUM_STREAMS; i++) {
        stream_t *s = &streams[i];
        if (i == STREAM_ANGLE && !have_orientation) continue;
        char line[64], val[32];
        if (s->valid) snprintf(val, sizeof(val), s->fmt, (double)s->value);
        else snprintf(val, sizeof(val), "-");
        /* het debug-lettertype kent alleen ASCII, dus de code in plaats van het symbool */
        snprintf(line, sizeof(line), "%-6s %10s %-4s  DS %ld", s->key, val, s->uom_code, s->id);
        SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255);
        SDL_RenderDebugText(renderer, 8, y, line);
        y += 12;
    }
    y += 10;

    SDL_SetRenderDrawColor(renderer, 150, 150, 150, 255);
    for (int i = 0; i < LOG_LINES; i++) {
        char const *l = log_buf[(log_next + i) % LOG_LINES];
        if (l[0]) {
            SDL_RenderDebugText(renderer, 8, y, l);
            y += 10;
        }
    }
    SDL_SetRenderDrawColor(renderer, 120, 200, 255, 255);
    SDL_RenderDebugText(renderer, 8, 345, "ESC = afsluiten");
    SDL_RenderPresent(renderer);
}

/* Houdt het scherm bij en verwerkt toetsen terwijl we wachten. Geeft 0 bij afsluiten. */
static int wait_ms(Uint32 ms) {
    Uint64 until = SDL_GetTicks() + ms;
    do {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_EVENT_QUIT) return 0;
            if (e.type == SDL_EVENT_KEY_DOWN && e.key.key == SDLK_ESCAPE) return 0;
        }
        draw();
        SDL_Delay(50);
    } while (SDL_GetTicks() < until);
    return 1;
}

/* --- Hoofdprogramma ------------------------------------------------------ */

int main(int argc, char *argv[]) {
    (void)argc;
    (void)argv;

    snprintf(base_url, sizeof(base_url), "https://%s", FROST_HOST_PATH);
    snprintf(thing_name, sizeof(thing_name), "WHY2025-%s", get_mac_address());

    printf("[frost] start\n");
    /* Venster (fullscreen) en renderer apart aanmaken, net als de Settings-app van BadgeVMS.
     * SDL_CreateWindowAndRenderer faalde op de badge met "Parameter 'props' is invalid". */
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        printf("[frost] SDL_Init mislukt: %s\n", SDL_GetError());
    } else if (!(window = SDL_CreateWindow("FROST BME690", 720, 720, SDL_WINDOW_FULLSCREEN))) {
        printf("[frost] SDL_CreateWindow mislukt: %s\n", SDL_GetError());
    } else if (!(renderer = SDL_CreateRenderer(window, NULL))) {
        printf("[frost] SDL_CreateRenderer mislukt: %s\n", SDL_GetError());
    } else {
        SDL_SetRenderScale(renderer, 2.0f, 2.0f); /* 360x360 logisch, beter leesbaar */
        set_status("Starten...");
        draw();
    }

    logf_("Thing-naam: %s", thing_name);

    gas = (gas_device_t *)device_get("GAS0");
    orientation = (orientation_device_t *)device_get("ORIENTATION0");
    have_orientation = orientation != NULL;
    logf_("BME690 %s, BMI270 %s", gas ? "gevonden" : "NIET gevonden",
          orientation ? "gevonden" : "niet gevonden");

    curl_global_init(CURL_GLOBAL_DEFAULT);

    int registered = 0;
    for (;;) {
        if (wifi_get_connection_status() != WIFI_CONNECTED) {
            set_status("WiFi verbinden...");
            draw();
            wifi_connection_status_t ws = wifi_connect();
            if (ws != WIFI_CONNECTED) {
                set_status(ws == WIFI_ERROR_WRONG_CREDENTIALS ? "WiFi: verkeerd wachtwoord"
                                                              : "WiFi: geen verbinding");
                if (!wait_ms(RETRY_MS)) break;
                continue;
            }
            logf_("WiFi verbonden");
        }

        if (!registered) {
            set_status("Aanmelden bij FROST...");
            draw();
            registered = register_badge();
            if (!registered) {
                set_status("Aanmelden mislukt, opnieuw...");
                if (!wait_ms(RETRY_MS)) break;
                continue;
            }
        }

        set_status("Meten...");
        draw();
        measure();
        set_status("Versturen...");
        draw();
        int ok = transmit();
        set_status(ok ? "Verstuurd, wacht 1 minuut" : "Niet alles verstuurd");
        if (!wait_ms(INTERVAL_MS)) break;
    }

    if (renderer) SDL_DestroyRenderer(renderer);
    if (window) SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
