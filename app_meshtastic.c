/*
 * Meshtastic: chat over LoRa with every Meshtastic device in range. The OS
 * runs the node (service mc_mtastic) and keeps the messages (on the microSD
 * card), so they also come in while the app is closed.
 *
 * Screens: chats (channels first, then direct messages by latest message,
 * unread counts), a chat (date and unread dividers, quick messages, drafts),
 * message details (signal, hops, encryption, state, reply, resend, delete),
 * nodes (filter, sort, search), node details (signal, battery, position with
 * distance and direction, key, favourite, mute, ignore, ask for info and
 * position, traceroute with the route there and back, forget), channels
 * (share as QR code and link, notifications, rename, clear, remove), adding
 * a channel (new with a random key, or from a link or clipboard.txt), search
 * over all messages and the settings (names, preset, relaying, hops, own
 * position, announcing, quick messages, airtime).
 */
#include <stdio.h>
#include <string.h>

#include "app_meshtastic.h"
#include "meshtastic_texts.h"

static mc_app_t *s_app;
#define T(id) mc_gate_text(s_app, &meshtastic_texts, T_##id)

const mc_app_manifest_t app_meshtastic_manifest = {
    .id = "os.mosscode.meshtastic",
    .name = "Meshtastic",
    .version = "0.2.0",
    .caps = MC_CAP_LORA_TX | MC_CAP_LORA_RX | MC_CAP_SD, /* SD: links in clipboard.txt */
    .psram_kib = 48,
    .stack_kib = 8,
    .icon = MC_ICON_COMMENT,
    .texts = &meshtastic_texts,
    .name_text = T_TITLE,
};

enum {
    MAX_TAPS = 48,
    MAX_CHATS = 20,
    NODES_PAGE = 15,      /* nodes per page of the list */
    CHAT_PAGE = 8,        /* messages per page of a chat */
    SEARCH_HITS = 12,
    QUICK_MAX = 6,
    QUICK_LEN = 48,
    PREVIEW = 40,         /* bytes of a message shown in the chat list */
    POLL_MS = 1000,
    CLIP_MAX = 1024,      /* bytes of clipboard.txt read */
    ONLINE_S = 2 * 3600,
};

#define CLIPBOARD "clipboard.txt"

typedef enum {
    S_HOME, S_CHAT, S_MESSAGE, S_NODES, S_NODE, S_CHANNEL, S_ADD, S_SETTINGS, S_QUICK, S_SEARCH, S_PRESET,
} screen_t;

typedef enum {
    A_NONE, A_BACK, A_CHAT, A_NODES, A_ADD, A_SEARCH, A_SETTINGS, A_UNREAD_ONLY,
    A_MESSAGE, A_OLDER, A_QUICK_PICK, A_CHAT_INFO, A_REPLY, A_RESEND, A_DELETE, A_SENDER,
    A_NODE, A_FILTER, A_SORT, A_MORE_NODES, A_WRITE, A_FAVOURITE, A_MUTE, A_IGNORE, A_ASK_INFO, A_ASK_POS,
    A_TRACE, A_FORGET, A_NOTIFY, A_CLEAR, A_REMOVE_CHANNEL, A_SHARE, A_CLIPBOARD,
    A_PRESETS, A_PRESET, A_RELAY, A_HOPS, A_SHARE_POS, A_INFO_HOURS, A_NEW_NODES, A_ANNOUNCE, A_EDIT_QUICK,
} action_t;

typedef enum { F_ALL, F_FAVOURITES, F_ONLINE, F_KEY, F_COUNT_ } filter_t;

typedef struct {
    mc_ui_id_t id;
    uint8_t action;
    int32_t arg;
} tap_t;

typedef struct {
    uint8_t channel;  /* slot, MC_GATE_MT_DIRECT or MC_GATE_MT_GONE */
    uint32_t peer;    /* direct: the node */
    char name[MC_GATE_MT_LONG_MAX];
    char short_name[MC_GATE_MT_SHORT_MAX];
    uint32_t newest;  /* seq of its newest message, 0 none */
    uint16_t unread;
    bool mention;
    char preview[PREVIEW + 8];
} chat_t;

typedef struct {
    mc_app_t *app;
    screen_t screen;
    mc_ui_id_t root[MAX_TAPS];   /* widgets on the page */
    int n_root;
    tap_t taps[MAX_TAPS];
    int n_taps;
    mc_ui_id_t input, input2, input3; /* inputs of the screen, 0 none */
    mc_ui_id_t confirm;          /* tapped once, waiting for the second tap */
    const char *hint;            /* result of the last action, shown once */
    char hint_buf[160];
    uint32_t seen;               /* signature of what the page shows */

    /* the open chat */
    uint8_t chat_channel;
    uint32_t chat_peer;
    char chat_name[MC_GATE_MT_LONG_MAX];
    int older;                   /* pages back from the newest */
    uint32_t msg_seq;            /* message of the details screen */
    char reply[48];              /* prefilled text of the compose input */
    char compose[MC_UI_TEXTAREA_BUF];   /* text of the compose area */
    char compose_old[MC_UI_TEXTAREA_BUF]; /* its saved draft */

    /* nodes */
    bool unread_only;
    uint8_t filter, sort;        /* sort: 0 heard, 1 name, 2 distance */
    int node_page;
    char node_query[32];
    uint32_t node_num;           /* node of the details screen */
    screen_t node_from;
    bool tracing;                /* a traceroute of this node was started here */
    uint8_t trace_seen;
    uint8_t channel_slot;        /* channel of the channel screen */
    bool share_shown;
    char query[MC_UI_INPUT_BUF];
    char quick[QUICK_MAX][QUICK_LEN];
    int n_quick;
    uint32_t nums[NODES_PAGE];

    chat_t chats[MAX_CHATS];
    int n_chats;
    mc_gate_mt_message_t msg;    /* scratch, too big for the stack */
    mc_gate_mt_node_t node;
    mc_gate_mt_trace_t trace;
    char text[512];
    char url[MC_GATE_MT_URL_MAX];
    char clip[CLIP_MAX + 1];
} page_t;

static const unsigned FILTER_NAMES[F_COUNT_] = {T_FILTER_ALL, T_FILTER_FAVOURITES, T_FILTER_ONLINE, T_FILTER_KEY};
static const unsigned DEFAULT_QUICK[] = {T_QUICK_OK, T_QUICK_OMW, T_QUICK_FINE, T_QUICK_LATER, T_QUICK_WHERE};
static const unsigned DAYS_SHORT[7] = {T_DAY_SHORT_MO, T_DAY_SHORT_TU, T_DAY_SHORT_WE, T_DAY_SHORT_TH,
                                       T_DAY_SHORT_FR, T_DAY_SHORT_SA, T_DAY_SHORT_SU};
static const unsigned DAYS_LONG[7] = {T_DAY_LONG_MO, T_DAY_LONG_TU, T_DAY_LONG_WE, T_DAY_LONG_TH,
                                      T_DAY_LONG_FR, T_DAY_LONG_SA, T_DAY_LONG_SU};
static const unsigned DIRS[8] = {T_DIR_N, T_DIR_NE, T_DIR_E, T_DIR_SE, T_DIR_S, T_DIR_SW, T_DIR_W, T_DIR_NW};
/* presets from far and slow to near and fast, with what they are for */
static const struct {
    uint8_t preset;
    unsigned about;
} PRESETS[] = {
    {MC_GATE_MT_LONG_SLOW, T_PRESET_LONG_SLOW},     {MC_GATE_MT_LONG_MODERATE, T_PRESET_LONG_MOD},
    {MC_GATE_MT_LONG_FAST, T_PRESET_LONG_FAST},     {MC_GATE_MT_MEDIUM_SLOW, T_PRESET_MEDIUM_SLOW},
    {MC_GATE_MT_MEDIUM_FAST, T_PRESET_MEDIUM_FAST}, {MC_GATE_MT_SHORT_SLOW, T_PRESET_SHORT_SLOW},
    {MC_GATE_MT_SHORT_FAST, T_PRESET_SHORT_FAST},
};
#define PRESET_N (sizeof(PRESETS) / sizeof(PRESETS[0]))
static const uint8_t INFO_HOURS[] = {0, 1, 3, 6, 12};

typedef struct {
    uint16_t id;
    const char *name;
} hw_t;

/* Common devices (Meshtastic HardwareModel); others show their number. */
static const hw_t HW[] = {
    {1, "T-LoRa V2"},        {4, "T-Beam"},           {7, "T-Echo"},
    {9, "RAK4631"},          {25, "Station G1"},      {31, "Station G2"},
    {42, "M5Stack"},         {43, "Heltec V3"},       {44, "Heltec WSL V3"},
    {50, "T-Deck"},          {51, "T-Watch S3"},      {66, "Heltec Vision Master T190"},
    {67, "Heltec Vision Master E213"}, {68, "Heltec Vision Master E290"}, {69, "Heltec Mesh Node T114"},
    {70, "SenseCAP Indicator"}, {71, "SenseCAP T1000-E"}, {81, "Seeed XIAO S3"},
    {94, "Heltec Mesh Pocket"}, {99, "Wio Tracker L1"}, {102, "T-Deck Pro"},
    {103, "T-LoRa Pager"},   {105, "WisMesh Tag"},     {110, "Heltec V4"},
    {255, "Mosscode / eigenes Gerät"},
};

/* ---- helpers --------------------------------------------------------------- */

static const char *text(unsigned id)
{
    return mc_gate_text(s_app, &meshtastic_texts, id);
}

static const char *ustr(char *b, unsigned long v)
{
    snprintf(b, 16, "%lu", v);
    return b;
}

static const char *sstr(char *b, long v)
{
    snprintf(b, 16, "%ld", v);
    return b;
}

#define NUM(n) ustr((char[16]){0}, (unsigned long)(n))
#define SNUM(n) sstr((char[16]){0}, (long)(n))

static void count_text(char *out, size_t size, unsigned n, unsigned one, unsigned other)
{
    mc_text_fmt(out, size, mc_gate_text_n(s_app, &meshtastic_texts, one, other, n), NUM(n));
}

static void hops_text(char *out, size_t size, unsigned n)
{
    if (n == 0xFF) {
        mc_text_copy(out, size, T(HOPS_UNKNOWN));
    } else if (n == 0) {
        mc_text_copy(out, size, T(HOPS_DIRECT));
    } else {
        count_text(out, size, n, T_HOPS_ONE, T_HOPS_OTHER);
    }
}

static void id_text(uint32_t num, char out[12])
{
    snprintf(out, 12, "!%08x", (unsigned)num);
}

static void copy(char *dst, size_t size, const char *src)
{
    size_t n = strlen(src);
    if (n >= size) {
        n = size - 1;
        while (n > 0 && ((unsigned char)src[n] & 0xC0) == 0x80) {
            n--;
        }
    }
    memcpy(dst, src, n);
    dst[n] = '\0';
}

/* Shortens @p s to @p max bytes with "…" (at a character boundary). */
static void cut(char *s, size_t max)
{
    if (strlen(s) <= max) {
        return;
    }
    size_t n = max - 3;
    while (n > 0 && ((unsigned char)s[n] & 0xC0) == 0x80) {
        n--;
    }
    memcpy(s + n, "\xE2\x80\xA6", 4);
}

static char lower(char c)
{
    return c >= 'A' && c <= 'Z' ? (char)(c - 'A' + 'a') : c;
}

static bool contains(const char *hay, const char *needle)
{
    size_t n = strlen(needle);
    if (!n) {
        return true;
    }
    for (; *hay; hay++) {
        size_t i = 0;
        while (i < n && hay[i] && lower(hay[i]) == lower(needle[i])) {
            i++;
        }
        if (i == n) {
            return true;
        }
    }
    return false;
}

static bool same_day(const mc_datetime_t *a, const mc_datetime_t *b)
{
    return a->year == b->year && a->month == b->month && a->day == b->day;
}

/* A timestamp as local time; false if it is unknown. */
static bool local_time(page_t *p, uint32_t epoch, mc_datetime_t *out)
{
    return epoch > 1735689600u /* 2025 */ && mc_gate_time_from_epoch(p->app, epoch, out) == MC_OK;
}

/* "14:05" today, else "Mo 23.11. 14:05". */
static void when(page_t *p, uint32_t epoch, char *out, size_t size)
{
    mc_datetime_t t, now;
    if (!local_time(p, epoch, &t)) {
        mc_text_copy(out, size, T(TIME_UNKNOWN));
    } else if (mc_gate_time_local(p->app, &now) == MC_OK && same_day(&t, &now)) {
        snprintf(out, size, "%02d:%02d", t.hour, t.minute);
    } else {
        char hm[16];
        snprintf(hm, sizeof(hm), "%02d:%02d", t.hour, t.minute);
        mc_text_fmt(out, size, T(TIME_DATED), text(DAYS_SHORT[t.weekday % 7]), NUM(t.day), NUM(t.month), hm);
    }
}

/* SNR in quarters of a dB as "7,5". */
static void snr_text(char *out, size_t size, int8_t x4)
{
    int t = x4 * 10 / 4;
    snprintf(out, size, "%s%d%s%d", t < 0 ? "-" : "", (t < 0 ? -t : t) / 10, T(DECIMAL), (t < 0 ? -t : t) % 10);
}

/* Degrees in 1e-7 as "52,520008" (six places are about 10 cm). */
static void coord(char *out, size_t size, int32_t e7)
{
    long a = e7 < 0 ? -(long)e7 : e7;
    snprintf(out, size, "%s%ld%s%06ld", e7 < 0 ? "-" : "", a / 10000000, T(DECIMAL), a % 10000000 / 10);
}

/* One coordinate of "52.52, 13.405" (point or comma between two numbers
 * with a space); moves @p sp past it. */
static bool parse_coord(const char **sp, int32_t limit_deg, int32_t *out)
{
    const char *s = *sp;
    while (*s == ' ' || *s == ';' || (*s == ',' && s[1] == ' ')) {
        s++;
    }
    bool neg = *s == '-';
    if (*s == '-' || *s == '+') {
        s++;
    }
    if (*s < '0' || *s > '9') {
        return false;
    }
    int64_t v = 0;
    for (; *s >= '0' && *s <= '9'; s++) {
        v = v * 10 + (*s - '0');
        if (v > limit_deg) {
            return false;
        }
    }
    v *= 10000000;
    if ((*s == '.' || *s == ',') && s[1] >= '0' && s[1] <= '9') {
        int64_t f = 1000000;
        for (s++; *s >= '0' && *s <= '9'; s++) {
            v += (*s - '0') * f;
            f /= 10;
        }
    }
    if (v > (int64_t)limit_deg * 10000000) {
        return false;
    }
    *out = (int32_t)(neg ? -v : v);
    *sp = s;
    return true;
}

static double cos_deg(double d)
{
    double x = d * 3.14159265358979 / 180.0, x2 = x * x;
    return 1 - x2 / 2 * (1 - x2 / 12 * (1 - x2 / 30 * (1 - x2 / 56 * (1 - x2 / 90 * (1 - x2 / 132)))));
}

static double sqrt_d(double v)
{
    if (v <= 0) {
        return 0;
    }
    double r = v > 1 ? v / 2 : 1;
    for (int i = 0; i < 64; i++) {
        r = 0.5 * (r + v / r);
    }
    return r;
}

/* Metres and compass direction from @p a to @p b (flat earth, fine in radio range). */
static uint32_t distance(int32_t lat_a, int32_t lon_a, int32_t lat_b, int32_t lon_b, const char **dir)
{
    double dlat = (lat_b - lat_a) / 1e7, dlon = ((double)lon_b - lon_a) / 1e7;
    if (dlon > 180) {
        dlon -= 360;
    } else if (dlon < -180) {
        dlon += 360;
    }
    double north = dlat * 111195.0, east = dlon * 111195.0 * cos_deg(((double)lat_a + lat_b) / 2e7);
    double ax = east < 0 ? -east : east, ay = north < 0 ? -north : north;
    int s;
    if (ax <= ay * 0.41421) {
        s = north >= 0 ? 0 : 4;
    } else if (ay <= ax * 0.41421) {
        s = east >= 0 ? 2 : 6;
    } else {
        s = east >= 0 ? (north >= 0 ? 1 : 3) : (north >= 0 ? 7 : 5);
    }
    if (dir) {
        *dir = text(DIRS[s]);
    }
    double m = sqrt_d(north * north + east * east);
    return m > 4e9 ? 4000000000u : (uint32_t)m;
}

static void distance_text(char *out, size_t size, uint32_t m)
{
    if (m < 1000) {
        snprintf(out, size, "%u m", (unsigned)m);
    } else if (m < 10000) {
        snprintf(out, size, "%u%s%u km", (unsigned)(m / 1000), T(DECIMAL), (unsigned)(m % 1000 / 100));
    } else {
        snprintf(out, size, "%u km", (unsigned)((m + 500) / 1000));
    }
}

static const char *hw_name(uint16_t id, char *buf, size_t size)
{
    for (size_t i = 0; i < sizeof(HW) / sizeof(HW[0]); i++) {
        if (HW[i].id == id) {
            return id == 255 ? T(HW_PRIVATE) : HW[i].name;
        }
    }
    if (!id) {
        return T(HW_UNKNOWN);
    }
    mc_text_fmt(buf, size, T(HW_NUMBER), NUM(id));
    return buf;
}

static const char *preset_name(uint8_t preset)
{
    switch (preset) {
    case MC_GATE_MT_LONG_SLOW: return "LongSlow";
    case MC_GATE_MT_LONG_MODERATE: return "LongMod";
    case MC_GATE_MT_MEDIUM_SLOW: return "MediumSlow";
    case MC_GATE_MT_MEDIUM_FAST: return "MediumFast";
    case MC_GATE_MT_SHORT_SLOW: return "ShortSlow";
    case MC_GATE_MT_SHORT_FAST: return "ShortFast";
    default: return "LongFast";
    }
}

/* Name of a channel: slot 0 without a name is the preset's ("LongFast"). */
static void channel_title(page_t *p, uint8_t slot, const mc_gate_mt_channel_t *ch, char *out, size_t size)
{
    if (ch->name[0]) {
        copy(out, size, ch->name);
        return;
    }
    mc_gate_mt_prefs_t pr;
    copy(out, size, slot == 0 && mc_gate_mt_prefs(p->app, &pr) == MC_OK ? preset_name(pr.preset) : "?");
}

/* What protects a channel: the default key everyone knows, an own key, or none. */
static const char *channel_key_text(const mc_gate_mt_channel_t *ch)
{
    if (ch->psk_len == 0 || (ch->psk_len == 1 && ch->psk[0] == 0)) {
        return T(KEY_NONE);
    }
    if (ch->psk_len == 1) {
        return T(KEY_DEFAULT);
    }
    return ch->psk_len == 32 ? T(KEY_AES256) : T(KEY_AES128);
}

/* ---- page building --------------------------------------------------------- */

static mc_ui_id_t add(page_t *p, mc_ui_id_t parent, mc_ui_kind_t kind, const char *txt)
{
    mc_ui_id_t id = 0;
    if (mc_gate_ui_add(p->app, parent, kind, txt, &id) == MC_OK && parent == MC_UI_ROOT && p->n_root < MAX_TAPS) {
        p->root[p->n_root++] = id;
    }
    return id;
}

static void on_tap(page_t *p, mc_ui_id_t id, action_t action, int32_t arg)
{
    if (id && p->n_taps < MAX_TAPS) {
        p->taps[p->n_taps++] = (tap_t){id, (uint8_t)action, arg};
    }
}

static mc_ui_id_t item(page_t *p, mc_ui_id_t list, const char *txt, action_t action, int32_t arg)
{
    mc_ui_id_t id = 0;
    if (mc_gate_ui_add(p->app, list, MC_UI_LIST_ITEM, txt, &id) == MC_OK) {
        on_tap(p, id, action, arg);
    }
    return id;
}

static mc_ui_id_t icon_item(page_t *p, mc_ui_id_t list, const char *txt, const char *icon, action_t action,
                            int32_t arg)
{
    mc_ui_id_t id = item(p, list, txt, action, arg);
    if (id && icon) {
        mc_gate_ui_set_icon(p->app, id, icon);
    }
    return id;
}

static mc_ui_id_t toggle(page_t *p, mc_ui_id_t parent, const char *txt, const char *icon, bool on, action_t action)
{
    mc_ui_id_t id = add(p, parent, MC_UI_SWITCH, txt);
    mc_gate_ui_set_value(p->app, id, on);
    if (icon) {
        mc_gate_ui_set_icon(p->app, id, icon);
    }
    on_tap(p, id, action, 0);
    return id;
}

static mc_ui_id_t choice(page_t *p, mc_ui_id_t parent, const char *options, int32_t value, action_t action)
{
    mc_ui_id_t id = add(p, parent, MC_UI_CHOICE, options);
    mc_gate_ui_set_value(p->app, id, value);
    on_tap(p, id, action, 0);
    return id;
}

/* Initials for a round icon: the short name, else the first letters of two words. */
static void initials(const char *short_name, const char *name, char out[8])
{
    if (short_name && short_name[0]) {
        copy(out, 8, short_name);
        /* the circle holds two characters */
        size_t n = 0, chars = 0;
        while (out[n] && chars < 2) {
            n++;
            while (((unsigned char)out[n] & 0xC0) == 0x80) {
                n++;
            }
            chars++;
        }
        out[n] = '\0';
        return;
    }
    size_t o = 0;
    const char *c = name;
    for (int word = 0; word < 2 && o < 6; word++) {
        while (*c == ' ' || *c == '#' || *c == '@' || *c == '-') {
            c++;
        }
        if (!*c) {
            break;
        }
        size_t n = 1;
        while (((unsigned char)c[n] & 0xC0) == 0x80) {
            n++;
        }
        memcpy(out + o, c, n);
        o += n;
        const char *sp = strchr(c, ' ');
        if (!sp) {
            break;
        }
        c = sp;
    }
    out[o] = '\0';
    for (size_t i = 0; i < o; i++) {
        if (out[i] >= 'a' && out[i] <= 'z') {
            out[i] = (char)(out[i] - 'a' + 'A');
        }
    }
    if (!o) {
        memcpy(out, "?", 2);
    }
}

static void clear(page_t *p, screen_t screen)
{
    for (int i = 0; i < p->n_root; i++) {
        mc_gate_ui_remove(p->app, p->root[i]);
    }
    p->n_root = p->n_taps = 0;
    p->input = p->input2 = p->input3 = p->confirm = 0;
    p->screen = screen;
}

static void hint(page_t *p)
{
    if (p->hint) {
        add(p, MC_UI_ROOT, MC_UI_TEXT, p->hint);
        p->hint = NULL;
    }
}

static void hint_fmt1(page_t *p, unsigned id, const char *arg)
{
    mc_text_fmt(p->hint_buf, sizeof(p->hint_buf), text(id), arg);
    p->hint = p->hint_buf;
}

/* First tap asks, the second one acts. */
static bool confirmed(page_t *p, mc_ui_id_t id, const char *question)
{
    if (p->confirm == id) {
        p->confirm = 0;
        return true;
    }
    p->confirm = id;
    mc_gate_ui_set_text(p->app, id, question);
    return false;
}

/* ---- drafts and quick messages ------------------------------------------------- */

static bool chat_direct(const page_t *p)
{
    return p->chat_channel == MC_GATE_MT_DIRECT;
}

static void draft_key(const page_t *p, char out[16])
{
    snprintf(out, 16, "d%02X%08X", p->chat_channel, chat_direct(p) ? (unsigned)p->chat_peer : 0u);
}

static void draft_load(page_t *p, char *out, size_t size)
{
    char k[16];
    draft_key(p, k);
    size_t len = size;
    if (mc_gate_kv_get(p->app, k, out, &len) != MC_OK || len == 0) {
        out[0] = '\0';
    }
    out[size - 1] = '\0';
}

static void draft_save(page_t *p)
{
    if (p->screen != S_CHAT || !p->input) {
        return;
    }
    char k[16];
    draft_key(p, k);
    p->compose[0] = '\0';
    mc_gate_ui_get_text(p->app, p->input, p->compose, sizeof(p->compose));
    draft_load(p, p->compose_old, sizeof(p->compose_old));
    if (strcmp(p->compose, p->compose_old) != 0) { /* flash: write only changes */
        mc_gate_kv_set(p->app, k, p->compose, strlen(p->compose) + 1);
    }
}

static void quick_load(page_t *p)
{
    size_t len = sizeof(p->quick);
    p->n_quick = 0;
    if (mc_gate_kv_get(p->app, "quick", p->quick, &len) == MC_OK) {
        p->n_quick = (int)(len / QUICK_LEN);
        for (int i = 0; i < p->n_quick; i++) {
            p->quick[i][QUICK_LEN - 1] = '\0';
        }
        return;
    }
    for (size_t i = 0; i < sizeof(DEFAULT_QUICK) / sizeof(DEFAULT_QUICK[0]); i++) {
        copy(p->quick[p->n_quick++], QUICK_LEN, text(DEFAULT_QUICK[i]));
    }
}

static void quick_save(page_t *p)
{
    mc_gate_kv_set(p->app, "quick", p->quick, (size_t)p->n_quick * QUICK_LEN);
}

/* ---- chats ---------------------------------------------------------------- */

static chat_t *chat_find(page_t *p, uint8_t channel, uint32_t peer)
{
    for (int i = 0; i < p->n_chats; i++) {
        chat_t *c = &p->chats[i];
        if (c->channel == channel && (channel != MC_GATE_MT_DIRECT || c->peer == peer)) {
            return c;
        }
    }
    return NULL;
}

static chat_t *chat_add(page_t *p, uint8_t channel, uint32_t peer)
{
    if (p->n_chats == MAX_CHATS) {
        return NULL;
    }
    chat_t *c = &p->chats[p->n_chats++];
    memset(c, 0, sizeof(*c));
    c->channel = channel;
    c->peer = peer;
    return c;
}

/* Channels in slot order, then direct chats and removed channels by their newest message. */
static void chats_collect(page_t *p)
{
    p->n_chats = 0;
    mc_gate_mt_channel_t ch;
    for (uint8_t s = 0; s < MC_GATE_MT_CHANNELS; s++) {
        if (mc_gate_mt_channel(p->app, s, &ch) == MC_OK) {
            chat_t *c = chat_add(p, s, 0);
            channel_title(p, s, &ch, c->name, sizeof(c->name));
        }
    }
    for (uint32_t i = 0; mc_gate_mt_message(p->app, i, &p->msg) == MC_OK; i++) {
        const mc_gate_mt_message_t *m = &p->msg;
        chat_t *c = chat_find(p, m->channel, m->peer);
        if (!c && (m->channel == MC_GATE_MT_DIRECT || m->channel == MC_GATE_MT_GONE)) {
            c = chat_add(p, m->channel, m->channel == MC_GATE_MT_DIRECT ? m->peer : 0);
            if (c && m->channel == MC_GATE_MT_GONE) {
                copy(c->name, sizeof(c->name), T(CHAT_REMOVED));
            } else if (c) {
                if (mc_gate_mt_node_find(p->app, m->peer, &p->node) == MC_OK) {
                    copy(c->name, sizeof(c->name), p->node.long_name);
                    copy(c->short_name, sizeof(c->short_name), p->node.short_name);
                } else if (m->peer_name[0] && m->state == MC_GATE_MT_MSG_IN) {
                    copy(c->name, sizeof(c->name), m->peer_name);
                } else {
                    id_text(m->peer, c->name);
                }
            }
        }
        if (!c) {
            continue;
        }
        if (!c->newest) {
            c->newest = m->seq;
            const char *who = m->state != MC_GATE_MT_MSG_IN ? T(ME) : NULL;
            char from[MC_GATE_MT_LONG_MAX] = "";
            if (!who && m->channel != MC_GATE_MT_DIRECT) {
                if (mc_gate_mt_node_find(p->app, m->peer, &p->node) == MC_OK) {
                    copy(from, sizeof(from), p->node.short_name);
                } else {
                    copy(from, sizeof(from), m->peer_name);
                }
                who = from;
            }
            snprintf(p->text, sizeof(p->text), "%s%s%s", who ? who : "", who ? ": " : "", m->text);
            copy(c->preview, sizeof(c->preview), p->text);
            for (char *x = c->preview; *x; x++) {
                if (*x == '\n') {
                    *x = ' ';
                }
            }
            cut(c->preview, PREVIEW);
        }
        if (m->flags & MC_GATE_MT_MSGF_UNREAD) {
            c->unread++;
            c->mention |= (m->flags & MC_GATE_MT_MSGF_MENTION) != 0;
        }
    }
    /* direct chats by their newest message (channels stay first) */
    int first = 0;
    while (first < p->n_chats && p->chats[first].channel < MC_GATE_MT_CHANNELS) {
        first++;
    }
    for (int i = first + 1; i < p->n_chats; i++) {
        chat_t c = p->chats[i];
        int k = i;
        while (k > first && p->chats[k - 1].newest < c.newest) {
            p->chats[k] = p->chats[k - 1];
            k--;
        }
        p->chats[k] = c;
    }
}

/* What the screen shows depends on: its messages, the nodes, a running traceroute. */
static uint32_t signature(page_t *p)
{
    mc_gate_mt_info_t info;
    if (mc_gate_mt_info(p->app, &info) != MC_OK) {
        return 0;
    }
    uint32_t h = info.newest * 2654435761u ^ info.messages * 40503u ^ (uint32_t)info.ready;
    for (uint32_t i = 0; i < 24 && mc_gate_mt_message(p->app, i, &p->msg) == MC_OK; i++) {
        h = h * 31u + p->msg.seq * 7u + p->msg.state * 3u + p->msg.flags + p->msg.attempt;
    }
    if (p->screen == S_NODES || p->screen == S_NODE || p->screen == S_HOME) {
        h ^= info.nodes * 0x9E3779B9u ^ info.nodes_online * 977u;
    }
    if (p->screen == S_NODE) {
        if (mc_gate_mt_node_find(p->app, p->node_num, &p->node) == MC_OK) {
            h = h * 31u + p->node.heard + (uint32_t)p->node.has_key * 5u + (uint32_t)p->node.has_pos * 11u +
                p->node.battery + p->node.flags * 13u;
        }
        mc_gate_mt_trace(p->app, &p->trace);
        h = h * 31u + p->trace.state;
    }
    return h;
}

/* ---- screens ---------------------------------------------------------------- */

static void show(page_t *p, screen_t screen);

static void chat_icon(const chat_t *c, char out[8])
{
    if (c->channel == 0) {
        memcpy(out, MC_ICON_TOWER, sizeof(MC_ICON_TOWER));
    } else if (c->channel == MC_GATE_MT_GONE) {
        memcpy(out, MC_ICON_TRASH, sizeof(MC_ICON_TRASH));
    } else if (c->channel != MC_GATE_MT_DIRECT) {
        memcpy(out, MC_ICON_HASHTAG, sizeof(MC_ICON_HASHTAG));
    } else {
        initials(c->short_name, c->name, out);
    }
}

static void show_home(page_t *p)
{
    mc_gate_mt_info_t info;
    mc_err_t err = mc_gate_mt_info(p->app, &info);
    add(p, MC_UI_ROOT, MC_UI_HEADING, T(TITLE));
    if (err != MC_OK || !info.ready) {
        add(p, MC_UI_ROOT, MC_UI_TEXT, T(HOME_NORADIO));
        return;
    }
    char id[12], nodes[40];
    id_text(info.num, id);
    count_text(nodes, sizeof(nodes), info.nodes, T_NODES_COUNT_ONE, T_NODES_COUNT_OTHER);
    mc_text_fmt(p->text, sizeof(p->text), T(HOME_ME), info.long_name, id, nodes, NUM(info.nodes_online));
    add(p, MC_UI_ROOT, MC_UI_TEXT, p->text);
    hint(p);
    chats_collect(p);
    int unread_chats = 0;
    for (int i = 0; i < p->n_chats; i++) {
        unread_chats += p->chats[i].unread > 0;
    }
    if (unread_chats || p->unread_only) {
        mc_text_fmt(p->text, sizeof(p->text), T(HOME_UNREAD), NUM(unread_chats));
        toggle(p, MC_UI_ROOT, p->text, MC_ICON_BELL, p->unread_only, A_UNREAD_ONLY);
    }
    mc_ui_id_t list = add(p, MC_UI_ROOT, MC_UI_LIST, NULL);
    for (int i = 0; i < p->n_chats; i++) {
        const chat_t *c = &p->chats[i];
        if (p->unread_only && !c->unread) {
            continue;
        }
        char icon[8];
        chat_icon(c, icon);
        const char *sub = c->preview[0] ? c->preview
                          : c->channel == 0 ? T(HOME_PRIMARY)
                                            : T(HOME_NOMSG);
        snprintf(p->text, sizeof(p->text), "%s%s\n%s", c->name, c->mention ? " @" : "", sub);
        mc_ui_id_t row = icon_item(p, list, p->text, icon, A_CHAT, i);
        mc_gate_ui_set_value(p->app, row, c->unread);
    }
    mc_ui_id_t nav = add(p, MC_UI_ROOT, MC_UI_LIST, NULL);
    mc_text_fmt(p->text, sizeof(p->text), T(HOME_NODES), NUM(info.nodes));
    icon_item(p, nav, p->text, MC_ICON_USER, A_NODES, 0);
    icon_item(p, nav, T(HOME_ADD_CHANNEL), MC_ICON_HASHTAG, A_ADD, 0);
    icon_item(p, nav, T(HOME_SEARCH), MC_ICON_SEARCH, A_SEARCH, 0);
    icon_item(p, nav, T(SETTINGS_TITLE), MC_ICON_SETTINGS, A_SETTINGS, 0);
}

static bool in_chat(const page_t *p, const mc_gate_mt_message_t *m)
{
    return m->channel == p->chat_channel && (!chat_direct(p) || m->peer == p->chat_peer);
}

/* Name of a message's sender on a channel: its short name now, or the name it had. */
static void sender(page_t *p, const mc_gate_mt_message_t *m, char *out, size_t size, bool long_name)
{
    if (mc_gate_mt_node_find(p->app, m->peer, &p->node) == MC_OK) {
        copy(out, size, long_name ? p->node.long_name : p->node.short_name);
    } else if (m->peer_name[0]) {
        copy(out, size, m->peer_name);
    } else {
        char id[12];
        id_text(m->peer, id);
        copy(out, size, id);
    }
}

static void state_text(page_t *p, const mc_gate_mt_message_t *m, char *out, size_t size)
{
    (void)p;
    out[0] = '\0';
    switch (m->state) {
    case MC_GATE_MT_MSG_DELIVERED: mc_text_copy(out, size, T(MSG_DELIVERED)); break;
    case MC_GATE_MT_MSG_HEARD: mc_text_copy(out, size, T(MSG_HEARD)); break;
    case MC_GATE_MT_MSG_FAILED: mc_text_copy(out, size, T(MSG_FAILED)); break;
    case MC_GATE_MT_MSG_SENT:
        if (m->attempt > 1) {
            mc_text_fmt(out, size, T(MSG_ATTEMPT), NUM(m->attempt));
        } else {
            mc_text_copy(out, size, T(MSG_SENT));
        }
        break;
    default: break;
    }
}

/* Small line under a bubble: sender (channels), time, state or hops. */
static void caption(page_t *p, const mc_gate_mt_message_t *m, char *out, size_t size)
{
    bool own = m->state != MC_GATE_MT_MSG_IN;
    size_t o = 0;
    out[0] = '\0';
    if (!own && m->channel != MC_GATE_MT_DIRECT) {
        char who[MC_GATE_MT_LONG_MAX];
        sender(p, m, who, sizeof(who), false);
        o += (size_t)snprintf(out + o, size - o, "%s · ", who);
    }
    mc_datetime_t dt;
    if (o < size && local_time(p, m->time, &dt)) {
        o += (size_t)snprintf(out + o, size - o, "%02d:%02d", dt.hour, dt.minute);
    }
    if (o >= size) {
        return;
    }
    char tail[48];
    if (own) {
        state_text(p, m, tail, sizeof(tail));
    } else {
        hops_text(tail, sizeof(tail), m->hops);
    }
    if (tail[0]) {
        snprintf(out + o, size - o, "%s%s", o ? " · " : "", tail);
    }
}

static void show_chat(page_t *p)
{
    bool direct = chat_direct(p), gone = p->chat_channel == MC_GATE_MT_GONE;
    mc_gate_mt_channel_t ch = {0};
    char sub[80];
    if (direct) {
        if (mc_gate_mt_node_find(p->app, p->chat_peer, &p->node) == MC_OK) {
            copy(p->chat_name, sizeof(p->chat_name), p->node.long_name);
            mc_text_copy(sub, sizeof(sub), p->node.has_key ? T(CHAT_SUB_PKI) : T(CHAT_SUB_NOKEY));
        } else {
            mc_text_copy(sub, sizeof(sub), T(CHAT_SUB_GONE));
        }
    } else if (gone) {
        mc_text_copy(sub, sizeof(sub), T(CHAT_SUB_REMOVED));
    } else {
        if (mc_gate_mt_channel(p->app, p->chat_channel, &ch) != MC_OK) {
            show(p, S_HOME); /* the channel is gone */
            return;
        }
        channel_title(p, p->chat_channel, &ch, p->chat_name, sizeof(p->chat_name));
        mc_text_fmt(sub, sizeof(sub), T(CHAT_SUB_CHANNEL), channel_key_text(&ch));
    }
    chat_t self = {.channel = p->chat_channel, .peer = p->chat_peer};
    copy(self.name, sizeof(self.name), p->chat_name);
    if (direct && mc_gate_mt_node_find(p->app, p->chat_peer, &p->node) == MC_OK) {
        copy(self.short_name, sizeof(self.short_name), p->node.short_name);
    }
    char icon[8];
    chat_icon(&self, icon);
    mc_ui_id_t head = add(p, MC_UI_ROOT, MC_UI_LIST, NULL);
    snprintf(p->text, sizeof(p->text), "%s\n%s", p->chat_name, sub);
    icon_item(p, head, p->text, icon, gone ? A_NONE : A_CHAT_INFO, 0);
    hint(p);

    /* indices of this chat's messages, newest first */
    uint32_t idx[CHAT_PAGE + 1];
    int n = 0, skip = p->older * CHAT_PAGE;
    for (uint32_t i = 0; n <= CHAT_PAGE && mc_gate_mt_message(p->app, i, &p->msg) == MC_OK; i++) {
        if (in_chat(p, &p->msg) && skip-- <= 0) {
            idx[n++] = i;
        }
    }
    bool more = n > CHAT_PAGE;
    n = more ? CHAT_PAGE : n;
    if (more) {
        on_tap(p, add(p, MC_UI_ROOT, MC_UI_BUTTON, T(CHAT_OLDER)), A_OLDER, 1);
    }
    if (n == 0) {
        add(p, MC_UI_ROOT, MC_UI_TEXT, direct || gone ? T(CHAT_EMPTY) : T(CHAT_EMPTY_CHANNEL));
    }
    mc_datetime_t prev = {0}, dt, now;
    bool have_now = mc_gate_time_local(p->app, &now) == MC_OK, unread_mark = false;
    for (int k = n - 1; k >= 0; k--) {
        if (mc_gate_mt_message(p->app, idx[k], &p->msg) != MC_OK) {
            continue;
        }
        if (local_time(p, p->msg.time, &dt) && !same_day(&dt, &prev)) {
            if (have_now && same_day(&dt, &now)) {
                mc_text_copy(p->text, sizeof(p->text), T(TIME_TODAY));
            } else {
                mc_text_fmt(p->text, sizeof(p->text), T(TIME_DAY_LONG), text(DAYS_LONG[dt.weekday % 7]),
                            NUM(dt.day), NUM(dt.month));
            }
            add(p, MC_UI_ROOT, MC_UI_DIVIDER, p->text);
            prev = dt;
        }
        if ((p->msg.flags & MC_GATE_MT_MSGF_UNREAD) && !unread_mark) {
            add(p, MC_UI_ROOT, MC_UI_DIVIDER, T(CHAT_UNREAD));
            unread_mark = true;
        }
        char cap[120];
        caption(p, &p->msg, cap, sizeof(cap));
        snprintf(p->text, sizeof(p->text), "%s%s%s%s", (p->msg.flags & MC_GATE_MT_MSGF_MENTION) ? "@ " : "",
                 p->msg.text, cap[0] ? "\n" : "", cap);
        mc_ui_id_t b = add(p, MC_UI_ROOT, MC_UI_BUBBLE, p->text);
        mc_gate_ui_set_value(p->app, b, p->msg.state != MC_GATE_MT_MSG_IN);
        on_tap(p, b, A_MESSAGE, (int32_t)p->msg.seq);
    }
    if (p->older) {
        on_tap(p, add(p, MC_UI_ROOT, MC_UI_BUTTON, T(CHAT_NEWER)), A_OLDER, -1);
    }
    if (!gone) {
        if (p->n_quick) {
            char chips[QUICK_MAX * (QUICK_LEN + 1)] = "";
            for (int i = 0; i < p->n_quick; i++) {
                size_t o = strlen(chips);
                snprintf(chips + o, sizeof(chips) - o, "%s%s", i ? "|" : "", p->quick[i]);
            }
            on_tap(p, add(p, MC_UI_ROOT, MC_UI_CHIPS, chips), A_QUICK_PICK, -1);
        }
        p->input = add(p, MC_UI_ROOT, MC_UI_TEXTAREA, direct ? T(CHAT_INPUT) : T(CHAT_INPUT_CHANNEL));
        if (p->reply[0]) {
            mc_gate_ui_set_text(p->app, p->input, p->reply);
            p->reply[0] = '\0';
        } else {
            draft_load(p, p->compose, sizeof(p->compose));
            if (p->compose[0]) {
                mc_gate_ui_set_text(p->app, p->input, p->compose);
            }
        }
    }
    mc_ui_id_t menu = add(p, MC_UI_ROOT, MC_UI_LIST, NULL);
    if (gone) {
        icon_item(p, menu, T(CHAT_CLEAR), MC_ICON_TRASH, A_CLEAR, 0);
    }
    item(p, menu, T(NAV_CHATS), A_BACK, 0);
    mc_gate_mt_mark_read(p->app, p->chat_channel, p->chat_peer); /* what is on screen counts as read */
}

static bool find_message(page_t *p, uint32_t seq)
{
    for (uint32_t i = 0; mc_gate_mt_message(p->app, i, &p->msg) == MC_OK; i++) {
        if (p->msg.seq == seq) {
            return true;
        }
    }
    return false;
}

static const char *error_text(uint8_t error)
{
    switch (error) {
    case 0: return T(ERR_NO_ANSWER);
    case 1: return T(ERR_NO_ROUTE);
    case 2: return T(ERR_NAK);
    case 5: return T(ERR_NO_ANSWER);
    case 6: return T(ERR_NO_CHANNEL);
    case 7: return T(ERR_TOO_LARGE);
    case 34:
    case 35: return T(ERR_PKI);
    default: return T(ERR_OTHER);
    }
}

static void show_message(page_t *p)
{
    if (!find_message(p, p->msg_seq)) {
        show(p, S_CHAT);
        return;
    }
    const mc_gate_mt_message_t *m = &p->msg;
    bool own = m->state != MC_GATE_MT_MSG_IN;
    add(p, MC_UI_ROOT, MC_UI_HEADING, T(MSG_TITLE));
    hint(p);
    mc_ui_id_t b = add(p, MC_UI_ROOT, MC_UI_BUBBLE, m->text);
    mc_gate_ui_set_value(p->app, b, own);
    mc_ui_id_t card = add(p, MC_UI_ROOT, MC_UI_CARD, NULL);
    char t[64], who[MC_GATE_MT_LONG_MAX], id[12];
    when(p, m->time, t, sizeof(t));
    if (own) {
        mc_text_fmt(p->text, sizeof(p->text), T(MSG_SENT_AT), t);
    } else {
        sender(p, m, who, sizeof(who), true);
        id_text(m->peer, id);
        mc_text_fmt(p->text, sizeof(p->text), T(MSG_FROM), who, id, t);
    }
    add(p, card, MC_UI_TEXT, p->text);
    if (own) {
        char st[48];
        state_text(p, m, st, sizeof(st));
        if (m->state == MC_GATE_MT_MSG_FAILED) {
            mc_text_fmt(p->text, sizeof(p->text), T(MSG_STATE_FAILED), error_text(m->error));
        } else if (m->state == MC_GATE_MT_MSG_SENT && m->channel != MC_GATE_MT_DIRECT) {
            mc_text_copy(p->text, sizeof(p->text), T(MSG_STATE_CHANNEL));
        } else {
            mc_text_fmt(p->text, sizeof(p->text), T(MSG_STATE), st);
        }
        add(p, card, MC_UI_TEXT, p->text);
    } else {
        char hops[32], snr[16];
        hops_text(hops, sizeof(hops), m->hops);
        snr_text(snr, sizeof(snr), m->snr_x4);
        mc_text_fmt(p->text, sizeof(p->text), T(MSG_SIGNAL), hops, snr, SNUM(m->rssi));
        add(p, card, MC_UI_TEXT, p->text);
    }
    add(p, card, MC_UI_TEXT,
        m->channel == MC_GATE_MT_DIRECT ? ((m->flags & MC_GATE_MT_MSGF_PKI) ? T(MSG_PKI) : T(MSG_LEGACY))
                                        : T(MSG_CHANNEL_KEY));
    mc_ui_id_t menu = add(p, MC_UI_ROOT, MC_UI_LIST, NULL);
    if (!own && m->channel != MC_GATE_MT_DIRECT) {
        icon_item(p, menu, T(MSG_REPLY_MENTION), MC_ICON_COMMENT, A_REPLY, 0);
        icon_item(p, menu, T(MSG_REPLY_DIRECT), MC_ICON_LOCK, A_WRITE, (int32_t)m->peer);
    }
    if (!own) {
        icon_item(p, menu, T(MSG_SENDER), MC_ICON_USER, A_SENDER, (int32_t)m->peer);
    }
    if (own && m->state != MC_GATE_MT_MSG_IN && m->channel != MC_GATE_MT_GONE) {
        icon_item(p, menu, T(MSG_RESEND), MC_ICON_REFRESH, A_RESEND, 0);
    }
    icon_item(p, menu, T(MSG_DELETE), MC_ICON_TRASH, A_DELETE, 0);
    item(p, menu, T(NAV_BACK), A_BACK, 0);
}

/* ---- nodes ------------------------------------------------------------------ */

static bool own_position(page_t *p, int32_t *lat, int32_t *lon)
{
    mc_gate_mt_prefs_t pr;
    if (mc_gate_mt_prefs(p->app, &pr) != MC_OK || (!pr.lat_e7 && !pr.lon_e7)) {
        return false;
    }
    *lat = pr.lat_e7;
    *lon = pr.lon_e7;
    return true;
}

static bool node_matches(page_t *p, const mc_gate_mt_node_t *n, uint32_t now_ok_since)
{
    switch (p->filter) {
    case F_FAVOURITES:
        if (!(n->flags & MC_GATE_MT_NF_FAVOURITE)) {
            return false;
        }
        break;
    case F_ONLINE:
        if (!now_ok_since || n->heard < now_ok_since) {
            return false;
        }
        break;
    case F_KEY:
        if (!n->has_key) {
            return false;
        }
        break;
    default: break;
    }
    char id[12];
    id_text(n->num, id);
    return contains(n->long_name, p->node_query) || contains(n->short_name, p->node_query) ||
           contains(id, p->node_query);
}

/* "Moos Bert\n!1234abcd · 14:05 · 2 Sprünge · 87 %" */
static void node_line(page_t *p, const mc_gate_mt_node_t *n, char *out, size_t size, bool have_pos, int32_t lat,
                      int32_t lon)
{
    char id[12], t[48], hops[32], extra[48] = "";
    id_text(n->num, id);
    when(p, n->heard, t, sizeof(t));
    hops_text(hops, sizeof(hops), n->hops);
    if (have_pos && n->has_pos) {
        const char *dir;
        char d[24];
        distance_text(d, sizeof(d), distance(lat, lon, n->lat_e7, n->lon_e7, &dir));
        snprintf(extra, sizeof(extra), " · %s %s", d, dir);
    } else if (n->battery) {
        if (n->battery > 100) {
            snprintf(extra, sizeof(extra), " · %s", T(BATTERY_POWERED));
        } else {
            snprintf(extra, sizeof(extra), " · %u %%", n->battery);
        }
    }
    snprintf(out, size, "%s%s\n%s · %s · %s%s", n->long_name, (n->flags & MC_GATE_MT_NF_FAVOURITE) ? " ★" : "",
             id, t, hops, extra);
}

typedef struct {
    uint32_t num;
    uint32_t key; /* sort key, smaller first */
    char name[16];
} sort_t;

static void show_nodes(page_t *p)
{
    mc_gate_mt_info_t info;
    mc_gate_mt_info(p->app, &info);
    mc_text_fmt(p->text, sizeof(p->text), T(NODES_TITLE), NUM(info.nodes));
    add(p, MC_UI_ROOT, MC_UI_HEADING, p->text);
    hint(p);
    char opts[128] = "";
    for (int i = 0; i < F_COUNT_; i++) {
        size_t o = strlen(opts);
        snprintf(opts + o, sizeof(opts) - o, "%s%s", i ? "|" : "", text(FILTER_NAMES[i]));
    }
    choice(p, MC_UI_ROOT, opts, p->filter, A_FILTER);
    int32_t lat = 0, lon = 0;
    bool have_pos = own_position(p, &lat, &lon);
    mc_text_fmt(opts, sizeof(opts), have_pos ? T(NODES_SORT_POS) : T(NODES_SORT), "");
    choice(p, MC_UI_ROOT, opts, p->sort, A_SORT);
    p->input = add(p, MC_UI_ROOT, MC_UI_INPUT, T(NODES_SEARCH));
    if (p->node_query[0]) {
        mc_gate_ui_set_text(p->app, p->input, p->node_query);
    }

    /* online: heard in the last two hours (by the newest node's clock) */
    mc_gate_mt_node_t first;
    uint32_t online_since = mc_gate_mt_node(p->app, 0, &first) == MC_OK && first.heard > ONLINE_S
                                ? first.heard - ONLINE_S : 0;
    static sort_t order[96];
    int n = 0;
    for (uint32_t i = 0; n < 96 && mc_gate_mt_node(p->app, i, &p->node) == MC_OK; i++) {
        if (!node_matches(p, &p->node, online_since)) {
            continue;
        }
        sort_t *s = &order[n++];
        s->num = p->node.num;
        s->key = i; /* most recently heard first */
        copy(s->name, sizeof(s->name), p->node.long_name);
        if (p->sort == 2 && have_pos) {
            s->key = p->node.has_pos ? distance(lat, lon, p->node.lat_e7, p->node.lon_e7, NULL) : 0xFFFFFFFFu;
        }
    }
    for (int i = 1; i < n; i++) { /* insertion sort: few nodes */
        sort_t s = order[i];
        int k = i;
        while (k > 0 && (p->sort == 1 ? strcmp(order[k - 1].name, s.name) > 0 : order[k - 1].key > s.key)) {
            order[k] = order[k - 1];
            k--;
        }
        order[k] = s;
    }
    if (n == 0) {
        add(p, MC_UI_ROOT, MC_UI_TEXT, info.nodes ? T(NODES_NONE_MATCH) : T(NODES_EMPTY));
    }
    int start = p->node_page * NODES_PAGE;
    if (start >= n) {
        start = 0;
        p->node_page = 0;
    }
    mc_ui_id_t list = n ? add(p, MC_UI_ROOT, MC_UI_LIST, NULL) : 0;
    for (int i = start; i < n && i < start + NODES_PAGE; i++) {
        if (mc_gate_mt_node_find(p->app, order[i].num, &p->node) != MC_OK) {
            continue;
        }
        char icon[8];
        initials(p->node.short_name, p->node.long_name, icon);
        node_line(p, &p->node, p->text, sizeof(p->text), have_pos, lat, lon);
        p->nums[i - start] = p->node.num;
        icon_item(p, list, p->text, icon, A_NODE, i - start);
    }
    if (n > NODES_PAGE) {
        mc_text_fmt(p->text, sizeof(p->text), T(NODES_PAGE), NUM(start / NODES_PAGE + 1),
                    NUM((n + NODES_PAGE - 1) / NODES_PAGE));
        on_tap(p, add(p, MC_UI_ROOT, MC_UI_BUTTON, p->text), A_MORE_NODES, 0);
    }
    mc_ui_id_t menu = add(p, MC_UI_ROOT, MC_UI_LIST, NULL);
    icon_item(p, menu, T(NODES_ANNOUNCE), MC_ICON_TOWER, A_ANNOUNCE, 0);
    item(p, menu, T(NAV_CHATS), A_BACK, 0);
}

static void route_line(page_t *p, const uint32_t *nodes, uint8_t n, const int8_t *snr, uint8_t n_snr, uint32_t from,
                       uint32_t to, char *out, size_t size)
{
    /* "Ich → C (6 dB) → B (7,5 dB)" */
    size_t o = 0;
    char name[MC_GATE_MT_LONG_MAX];
    for (int i = -1; i <= n && o < size; i++) {
        uint32_t num = i < 0 ? from : i == n ? to : nodes[i];
        if (num == MC_GATE_MT_BROADCAST) {
            copy(name, sizeof(name), "?");
        } else if (mc_gate_mt_node_find(p->app, num, &p->node) == MC_OK) {
            copy(name, sizeof(name), p->node.short_name);
        } else {
            mc_gate_mt_info_t info;
            if (mc_gate_mt_info(p->app, &info) == MC_OK && info.num == num) {
                copy(name, sizeof(name), T(ME));
            } else {
                id_text(num, name);
            }
        }
        o += (size_t)snprintf(out + o, size - o, "%s%s", i >= 0 ? " → " : "", name);
        if (i >= 0 && o < size && i < n_snr && snr[i] != MC_GATE_MT_SNR_UNKNOWN) {
            char s[16];
            snr_text(s, sizeof(s), snr[i]);
            o += (size_t)snprintf(out + o, size - o, " (%s dB)", s);
        }
    }
}

static void trace_card(page_t *p)
{
    mc_gate_mt_trace(p->app, &p->trace);
    p->trace_seen = p->trace.state;
    if (!p->tracing || p->trace.target != p->node_num) {
        return;
    }
    mc_ui_id_t card = add(p, MC_UI_ROOT, MC_UI_CARD, NULL);
    add(p, card, MC_UI_DIVIDER, T(TRACE_TITLE));
    mc_gate_mt_info_t info;
    mc_gate_mt_info(p->app, &info);
    switch (p->trace.state) {
    case MC_GATE_MT_TRACE_WAITING: add(p, card, MC_UI_TEXT, T(WAITING)); break;
    case MC_GATE_MT_TRACE_NO_ANSWER: add(p, card, MC_UI_TEXT, T(TRACE_NO_ANSWER)); break;
    case MC_GATE_MT_TRACE_DONE: {
        char line[256];
        route_line(p, p->trace.towards, p->trace.n_towards, p->trace.snr_towards, p->trace.n_towards + 1, info.num,
                   p->node_num, line, sizeof(line));
        mc_text_fmt(p->text, sizeof(p->text), T(TRACE_THERE), line);
        add(p, card, MC_UI_TEXT, p->text);
        route_line(p, p->trace.back, p->trace.n_back, p->trace.snr_back, p->trace.n_back + 1, p->node_num, info.num,
                   line, sizeof(line));
        mc_text_fmt(p->text, sizeof(p->text), T(TRACE_BACK), line);
        add(p, card, MC_UI_TEXT, p->text);
        char s[24];
        snprintf(s, sizeof(s), "%u%s%u", (unsigned)(p->trace.rtt_ms / 1000), T(DECIMAL),
                 (unsigned)(p->trace.rtt_ms % 1000 / 100));
        mc_text_fmt(p->text, sizeof(p->text), T(TRACE_TIME), s);
        add(p, card, MC_UI_TEXT, p->text);
        break;
    }
    default: break;
    }
}

static void duration(char *out, size_t size, uint32_t secs)
{
    if (secs >= 86400) {
        mc_text_fmt(out, size, T(DURATION_DAYS), NUM(secs / 86400), NUM(secs / 3600 % 24));
    } else {
        mc_text_fmt(out, size, T(DURATION_HOURS), NUM(secs / 3600), NUM(secs / 60 % 60));
    }
}

static void show_node(page_t *p)
{
    if (mc_gate_mt_node_find(p->app, p->node_num, &p->node) != MC_OK) {
        show(p, p->node_from);
        return;
    }
    mc_gate_mt_node_t n = p->node; /* p->node is scratch for lookups below */
    char icon[8], id[12], hwbuf[40], t[48];
    initials(n.short_name, n.long_name, icon);
    id_text(n.num, id);
    mc_ui_id_t head = add(p, MC_UI_ROOT, MC_UI_LIST, NULL);
    snprintf(p->text, sizeof(p->text), "%s\n%s · %s", n.long_name, n.short_name, id);
    icon_item(p, head, p->text, icon, A_NONE, 0);
    hint(p);

    mc_ui_id_t card = add(p, MC_UI_ROOT, MC_UI_CARD, NULL);
    when(p, n.heard, t, sizeof(t));
    char hops[32], snr[16];
    hops_text(hops, sizeof(hops), n.hops);
    snr_text(snr, sizeof(snr), n.snr_x4);
    mc_text_fmt(p->text, sizeof(p->text), T(NODE_HEARD), t, hops, snr, SNUM(n.rssi));
    add(p, card, MC_UI_TEXT, p->text);
    mc_text_fmt(p->text, sizeof(p->text), T(NODE_DEVICE), hw_name(n.hw_model, hwbuf, sizeof(hwbuf)),
                n.role == 0 ? T(ROLE_CLIENT) : n.role == 1 ? T(ROLE_MUTE) : n.role == 2 ? T(ROLE_ROUTER) : T(ROLE_OTHER));
    add(p, card, MC_UI_TEXT, p->text);
    if (n.battery || n.voltage_mv || n.uptime_s) {
        char bat[32] = "", up[48] = "";
        if (n.battery > 100) {
            mc_text_copy(bat, sizeof(bat), T(BATTERY_POWERED));
        } else if (n.battery) {
            snprintf(bat, sizeof(bat), "%u %%", n.battery);
        } else {
            mc_text_copy(bat, sizeof(bat), "?");
        }
        if (n.voltage_mv) {
            size_t o = strlen(bat);
            snprintf(bat + o, sizeof(bat) - o, " (%u%s%02u V)", n.voltage_mv / 1000, T(DECIMAL),
                     n.voltage_mv % 1000 / 10);
        }
        duration(up, sizeof(up), n.uptime_s);
        mc_text_fmt(p->text, sizeof(p->text), T(NODE_BATTERY), bat, up, NUM(n.chan_util), NUM(n.air_util_tx));
        add(p, card, MC_UI_TEXT, p->text);
    }
    if (n.has_pos) {
        char la[20], lo[20], d[64] = "";
        coord(la, sizeof(la), n.lat_e7);
        coord(lo, sizeof(lo), n.lon_e7);
        int32_t lat, lon;
        if (own_position(p, &lat, &lon)) {
            const char *dir;
            char dist[24];
            distance_text(dist, sizeof(dist), distance(lat, lon, n.lat_e7, n.lon_e7, &dir));
            mc_text_fmt(d, sizeof(d), T(NODE_DISTANCE), dist, dir);
        }
        mc_text_fmt(p->text, sizeof(p->text), T(NODE_POSITION), la, lo, SNUM(n.alt_m), d);
        add(p, card, MC_UI_TEXT, p->text);
    }
    if (n.has_key) {
        char fp[24];
        snprintf(fp, sizeof(fp), "%02X%02X %02X%02X %02X%02X %02X%02X", n.pub[0], n.pub[1], n.pub[2], n.pub[3],
                 n.pub[4], n.pub[5], n.pub[6], n.pub[7]);
        mc_text_fmt(p->text, sizeof(p->text), T(NODE_KEY), fp);
    } else {
        mc_text_copy(p->text, sizeof(p->text), T(NODE_NOKEY));
    }
    add(p, card, MC_UI_TEXT, p->text);

    mc_ui_id_t flags = add(p, MC_UI_ROOT, MC_UI_CARD, NULL);
    toggle(p, flags, T(NODE_FAVOURITE), MC_ICON_STAR, n.flags & MC_GATE_MT_NF_FAVOURITE, A_FAVOURITE);
    toggle(p, flags, T(NODE_MUTE), MC_ICON_MOON, n.flags & MC_GATE_MT_NF_MUTED, A_MUTE);
    toggle(p, flags, T(NODE_IGNORE), MC_ICON_WARNING, n.flags & MC_GATE_MT_NF_IGNORED, A_IGNORE);

    mc_ui_id_t ask = add(p, MC_UI_ROOT, MC_UI_LIST, NULL);
    icon_item(p, ask, T(NODE_TRACE), MC_ICON_SEARCH, A_TRACE, 0);
    icon_item(p, ask, T(NODE_ASK_INFO), MC_ICON_INFO, A_ASK_INFO, 0);
    icon_item(p, ask, T(NODE_ASK_POS), MC_ICON_GPS, A_ASK_POS, 0);
    trace_card(p);

    mc_ui_id_t menu = add(p, MC_UI_ROOT, MC_UI_LIST, NULL);
    icon_item(p, menu, n.has_key ? T(NODE_WRITE) : T(NODE_WRITE_NOKEY), MC_ICON_COMMENT, A_WRITE, (int32_t)n.num);
    icon_item(p, menu, T(NODE_FORGET), MC_ICON_TRASH, A_FORGET, 0);
    item(p, menu, T(NAV_BACK), A_BACK, 0);
}

/* ---- channels --------------------------------------------------------------- */

static void share_card(page_t *p, uint8_t slot)
{
    if (mc_gate_mt_channel_url(p->app, slot, p->url, sizeof(p->url)) != MC_OK) {
        return;
    }
    mc_ui_id_t card = add(p, MC_UI_ROOT, MC_UI_CARD, NULL);
    add(p, card, MC_UI_DIVIDER, T(CHANNEL_SHARE_TITLE));
    add(p, card, MC_UI_QR, p->url);
    add(p, card, MC_UI_TEXT, p->url);
}

static void show_channel(page_t *p)
{
    mc_gate_mt_channel_t ch;
    if (mc_gate_mt_channel(p->app, p->channel_slot, &ch) != MC_OK) {
        show(p, S_HOME);
        return;
    }
    char name[MC_GATE_MT_CHANNEL_NAME_MAX + 8];
    channel_title(p, p->channel_slot, &ch, name, sizeof(name));
    add(p, MC_UI_ROOT, MC_UI_HEADING, name);
    hint(p);
    mc_ui_id_t card = add(p, MC_UI_ROOT, MC_UI_CARD, NULL);
    mc_text_fmt(p->text, sizeof(p->text), p->channel_slot == 0 ? T(CHANNEL_PRIMARY) : T(CHANNEL_SECONDARY),
                channel_key_text(&ch));
    add(p, card, MC_UI_TEXT, p->text);
    p->input = add(p, card, MC_UI_INPUT, p->channel_slot == 0 ? T(CHANNEL_RENAME_PRIMARY) : T(CHANNEL_RENAME));
    add(p, card, MC_UI_DIVIDER, T(CHANNEL_NOTIFY));
    char opts[96];
    snprintf(opts, sizeof(opts), "%s|%s|%s", T(NOTIFY_ALL), T(NOTIFY_MENTIONS), T(NOTIFY_NONE));
    choice(p, card, opts, ch.notify, A_NOTIFY);
    mc_ui_id_t menu = add(p, MC_UI_ROOT, MC_UI_LIST, NULL);
    if (!p->share_shown) {
        icon_item(p, menu, T(CHANNEL_SHARE), MC_ICON_SEND, A_SHARE, 0);
    }
    icon_item(p, menu, T(CHAT_CLEAR), MC_ICON_TRASH, A_CLEAR, 0);
    if (p->channel_slot != 0) {
        icon_item(p, menu, T(CHANNEL_REMOVE), MC_ICON_TRASH, A_REMOVE_CHANNEL, 0);
    }
    item(p, menu, T(NAV_BACK), A_BACK, 0);
    if (p->share_shown) {
        share_card(p, p->channel_slot);
    }
}

static void show_add(page_t *p)
{
    add(p, MC_UI_ROOT, MC_UI_HEADING, T(ADD_TITLE));
    hint(p);
    mc_ui_id_t card = add(p, MC_UI_ROOT, MC_UI_CARD, NULL);
    add(p, card, MC_UI_DIVIDER, T(ADD_NEW));
    add(p, card, MC_UI_TEXT, T(ADD_NEW_HINT));
    p->input = add(p, card, MC_UI_INPUT, T(ADD_NEW_INPUT));
    card = add(p, MC_UI_ROOT, MC_UI_CARD, NULL);
    add(p, card, MC_UI_DIVIDER, T(ADD_LINK));
    add(p, card, MC_UI_TEXT, T(ADD_LINK_HINT));
    p->input2 = add(p, card, MC_UI_INPUT, T(ADD_LINK_INPUT));
    mc_ui_id_t menu = add(p, MC_UI_ROOT, MC_UI_LIST, NULL);
    icon_item(p, menu, T(ADD_CLIPBOARD), MC_ICON_FILE, A_CLIPBOARD, 0);
    item(p, menu, T(NAV_CHATS), A_BACK, 0);
}

/* ---- settings ----------------------------------------------------------------- */

static void show_settings(page_t *p)
{
    mc_gate_mt_info_t info = {0};
    mc_gate_mt_prefs_t pr = {0};
    mc_gate_mt_info(p->app, &info);
    mc_gate_mt_prefs(p->app, &pr);
    add(p, MC_UI_ROOT, MC_UI_HEADING, T(SETTINGS_TITLE));
    hint(p);

    mc_ui_id_t card = add(p, MC_UI_ROOT, MC_UI_CARD, NULL);
    char id[12];
    id_text(info.num, id);
    mc_text_fmt(p->text, sizeof(p->text), T(SETTINGS_NAME), pr.long_name, pr.short_name, id);
    add(p, card, MC_UI_TEXT, p->text);
    p->input = add(p, card, MC_UI_INPUT, T(SETTINGS_LONG_INPUT));
    p->input2 = add(p, card, MC_UI_INPUT, T(SETTINGS_SHORT_INPUT));
    toggle(p, card, T(SETTINGS_NOTIFY_NEW), MC_ICON_BELL, pr.notify_new_nodes, A_NEW_NODES);

    card = add(p, MC_UI_ROOT, MC_UI_CARD, NULL);
    add(p, card, MC_UI_DIVIDER, T(SETTINGS_RADIO));
    char mhz[24];
    snprintf(mhz, sizeof(mhz), "%u%s%03u", (unsigned)(info.freq_khz / 1000), T(DECIMAL),
             (unsigned)(info.freq_khz % 1000));
    char used[16], limit[16];
    snprintf(used, sizeof(used), "%u", (unsigned)(info.tx_air_ms_hour / 1000));
    snprintf(limit, sizeof(limit), "%u", (unsigned)(info.duty_limit_ms / 1000));
    mc_text_fmt(p->text, sizeof(p->text), T(SETTINGS_RADIO_NOW), preset_name(pr.preset), mhz, used, limit,
                NUM(info.relayed));
    add(p, card, MC_UI_TEXT, p->text);
    mc_ui_id_t pl = add(p, card, MC_UI_LIST, NULL);
    mc_text_fmt(p->text, sizeof(p->text), T(SETTINGS_PRESET), preset_name(pr.preset));
    icon_item(p, pl, p->text, MC_ICON_SLIDERS, A_PRESETS, 0);
    toggle(p, card, T(SETTINGS_RELAY), MC_ICON_TOWER, pr.role == MC_GATE_MT_ROLE_CLIENT, A_RELAY);
    add(p, card, MC_UI_DIVIDER, T(SETTINGS_HOPS));
    choice(p, card, "1|2|3|4|5|6|7", pr.hop_limit ? pr.hop_limit - 1 : 2, A_HOPS);

    card = add(p, MC_UI_ROOT, MC_UI_CARD, NULL);
    add(p, card, MC_UI_DIVIDER, T(SETTINGS_POSITION));
    if (pr.lat_e7 || pr.lon_e7) {
        char la[20], lo[20];
        coord(la, sizeof(la), pr.lat_e7);
        coord(lo, sizeof(lo), pr.lon_e7);
        mc_text_fmt(p->text, sizeof(p->text), T(SETTINGS_POS_OWN), la, lo);
    } else {
        mc_text_copy(p->text, sizeof(p->text), T(SETTINGS_POS_NONE));
    }
    add(p, card, MC_UI_TEXT, p->text);
    p->input3 = add(p, card, MC_UI_INPUT, T(SETTINGS_POS_INPUT));
    toggle(p, card, T(SETTINGS_SHARE_POS), MC_ICON_GPS, pr.share_position, A_SHARE_POS);
    add(p, card, MC_UI_DIVIDER, T(SETTINGS_INFO_EVERY));
    int32_t every = 2;
    for (size_t k = 0; k < sizeof(INFO_HOURS); k++) {
        if (INFO_HOURS[k] == pr.nodeinfo_hours) {
            every = (int32_t)k;
        }
    }
    choice(p, card, T(SETTINGS_INFO_HOURS), every, A_INFO_HOURS);

    mc_ui_id_t menu = add(p, MC_UI_ROOT, MC_UI_LIST, NULL);
    icon_item(p, menu, T(NODES_ANNOUNCE), MC_ICON_TOWER, A_ANNOUNCE, 0);
    icon_item(p, menu, T(SETTINGS_QUICK), MC_ICON_COMMENT, A_EDIT_QUICK, 0);
    item(p, menu, T(NAV_CHATS), A_BACK, 0);
    char fp[24];
    snprintf(fp, sizeof(fp), "%02X%02X %02X%02X %02X%02X %02X%02X", info.pub[0], info.pub[1], info.pub[2],
             info.pub[3], info.pub[4], info.pub[5], info.pub[6], info.pub[7]);
    mc_text_fmt(p->text, sizeof(p->text), T(SETTINGS_ABOUT), fp);
    add(p, MC_UI_ROOT, MC_UI_TEXT, p->text);
}

static void show_preset(page_t *p)
{
    mc_gate_mt_prefs_t pr = {0};
    mc_gate_mt_prefs(p->app, &pr);
    add(p, MC_UI_ROOT, MC_UI_HEADING, T(PRESET_TITLE));
    add(p, MC_UI_ROOT, MC_UI_TEXT, T(SETTINGS_PRESET_HINT));
    mc_ui_id_t list = add(p, MC_UI_ROOT, MC_UI_LIST, NULL);
    for (size_t i = 0; i < PRESET_N; i++) {
        bool on = PRESETS[i].preset == pr.preset;
        snprintf(p->text, sizeof(p->text), "%s\n%s", preset_name(PRESETS[i].preset), text(PRESETS[i].about));
        icon_item(p, list, p->text, on ? MC_ICON_CHECK : MC_ICON_TOWER, A_PRESET, (int32_t)i);
    }
    mc_ui_id_t menu = add(p, MC_UI_ROOT, MC_UI_LIST, NULL);
    item(p, menu, T(NAV_BACK), A_BACK, 0);
}

static void show_quick(page_t *p)
{
    add(p, MC_UI_ROOT, MC_UI_HEADING, T(QUICK_TITLE));
    hint(p);
    add(p, MC_UI_ROOT, MC_UI_TEXT, T(QUICK_HINT));
    mc_ui_id_t list = add(p, MC_UI_ROOT, MC_UI_LIST, NULL);
    for (int i = 0; i < p->n_quick; i++) {
        icon_item(p, list, p->quick[i], MC_ICON_TRASH, A_QUICK_PICK, i);
    }
    if (p->n_quick < QUICK_MAX) {
        p->input = add(p, MC_UI_ROOT, MC_UI_INPUT, T(QUICK_INPUT));
    }
    mc_ui_id_t menu = add(p, MC_UI_ROOT, MC_UI_LIST, NULL);
    item(p, menu, T(NAV_BACK), A_BACK, 0);
}

static void show_search(page_t *p)
{
    add(p, MC_UI_ROOT, MC_UI_HEADING, T(SEARCH_TITLE));
    p->input = add(p, MC_UI_ROOT, MC_UI_INPUT, T(SEARCH_INPUT));
    if (p->query[0]) {
        mc_gate_ui_set_text(p->app, p->input, p->query);
        mc_ui_id_t list = 0;
        int hits = 0;
        for (uint32_t i = 0; hits < SEARCH_HITS && mc_gate_mt_message(p->app, i, &p->msg) == MC_OK; i++) {
            if (!contains(p->msg.text, p->query)) {
                continue;
            }
            if (!list) {
                list = add(p, MC_UI_ROOT, MC_UI_LIST, NULL);
            }
            char who[MC_GATE_MT_LONG_MAX], t[48], body[MC_GATE_MT_TEXT_MAX + 1];
            if (p->msg.state != MC_GATE_MT_MSG_IN) {
                copy(who, sizeof(who), T(ME));
            } else {
                sender(p, &p->msg, who, sizeof(who), false);
            }
            when(p, p->msg.time, t, sizeof(t));
            copy(body, sizeof(body), p->msg.text);
            cut(body, 60);
            snprintf(p->text, sizeof(p->text), "%s · %s\n%s", who, t, body);
            item(p, list, p->text, A_MESSAGE, (int32_t)p->msg.seq);
            hits++;
        }
        if (!hits) {
            add(p, MC_UI_ROOT, MC_UI_TEXT, T(SEARCH_NONE));
        }
    }
    mc_ui_id_t menu = add(p, MC_UI_ROOT, MC_UI_LIST, NULL);
    item(p, menu, T(NAV_CHATS), A_BACK, 0);
}

static void show(page_t *p, screen_t screen)
{
    draft_save(p);
    clear(p, screen);
    switch (screen) {
    case S_HOME: show_home(p); break;
    case S_CHAT: show_chat(p); break;
    case S_MESSAGE: show_message(p); break;
    case S_NODES: show_nodes(p); break;
    case S_NODE: show_node(p); break;
    case S_CHANNEL: show_channel(p); break;
    case S_ADD: show_add(p); break;
    case S_SETTINGS: show_settings(p); break;
    case S_QUICK: show_quick(p); break;
    case S_SEARCH: show_search(p); break;
    case S_PRESET: show_preset(p); break;
    }
    p->seen = signature(p);
}

/* ---- actions ------------------------------------------------------------------ */

static void open_chat(page_t *p, uint8_t channel, uint32_t peer, const char *name)
{
    p->chat_channel = channel;
    p->chat_peer = channel == MC_GATE_MT_DIRECT ? peer : 0;
    copy(p->chat_name, sizeof(p->chat_name), name ? name : "");
    p->older = 0;
    show(p, S_CHAT);
}

static void open_node(page_t *p, uint32_t num)
{
    p->node_from = p->screen;
    p->node_num = num;
    p->tracing = false;
    show(p, S_NODE);
}

static void back(page_t *p)
{
    p->share_shown = false;
    switch (p->screen) {
    case S_MESSAGE:
    case S_CHANNEL:
        show(p, S_CHAT);
        break;
    case S_NODE:
        show(p, p->node_from == S_NODE ? S_NODES : p->node_from);
        break;
    case S_QUICK:
    case S_PRESET:
        show(p, S_SETTINGS);
        break;
    default:
        show(p, S_HOME);
    }
}

static void send_text(page_t *p, const char *t)
{
    size_t len = strlen(t);
    if (len > MC_GATE_MT_TEXT_MAX) { /* keep the draft and say by how much */
        mc_text_fmt(p->hint_buf, sizeof(p->hint_buf), T(HINT_TOO_LONG), NUM(len), NUM(MC_GATE_MT_TEXT_MAX));
        p->hint = p->hint_buf;
        show(p, S_CHAT);
        return;
    }
    mc_err_t err = chat_direct(p) ? mc_gate_mt_send_direct(p->app, p->chat_peer, t)
                                  : mc_gate_mt_send_channel(p->app, p->chat_channel, t);
    if (err == MC_OK) {
        if (p->screen == S_CHAT && p->input) {
            mc_gate_ui_set_text(p->app, p->input, ""); /* the draft is sent */
        }
        p->older = 0;
    } else if (err == MC_ERR_NOT_FOUND && chat_direct(p)) {
        p->hint = T(HINT_NOKEY);
    } else if (err == MC_ERR_FULL) {
        p->hint = T(HINT_BUSY);
    } else {
        p->hint = T(HINT_SEND_FAILED);
    }
    show(p, S_CHAT);
}

/* A new channel with this name and a random 256-bit key (made by the OS). */
static void new_channel(page_t *p, const char *name)
{
    uint32_t slot = 0;
    mc_err_t err = mc_gate_mt_channel_new(p->app, name, &slot);
    if (err != MC_OK) {
        p->hint = err == MC_ERR_FULL ? T(HINT_CHANNELS_FULL) : err == MC_ERR_INVALID_ARG ? T(HINT_NAME_LONG)
                                                                                      : T(HINT_FAILED);
        show(p, S_ADD);
        return;
    }
    p->channel_slot = (uint8_t)slot;
    p->chat_channel = (uint8_t)slot;
    p->chat_peer = 0;
    p->share_shown = true;
    hint_fmt1(p, T_HINT_CHANNEL_NEW, name);
    show(p, S_CHANNEL);
}

static void import_link(page_t *p, const char *url, bool from_clip)
{
    uint32_t added = 0;
    mc_err_t err = mc_gate_mt_channel_import(p->app, url, &added);
    if (err == MC_OK && added) {
        mc_text_fmt(p->hint_buf, sizeof(p->hint_buf), T(HINT_IMPORTED), NUM(added));
        p->hint = p->hint_buf;
        show(p, S_HOME);
        return;
    }
    p->hint = err == MC_OK ? T(HINT_IMPORT_KNOWN) : err == MC_ERR_FULL ? T(HINT_CHANNELS_FULL)
              : from_clip ? T(HINT_CLIP_NOLINK) : T(HINT_LINK_BAD);
    show(p, S_ADD);
}

static void import_clipboard(page_t *p)
{
    size_t got = 0;
    mc_err_t err = mc_gate_fs_read(p->app, MC_FS_AREA_DATA, CLIPBOARD, 0, p->clip, CLIP_MAX, &got);
    if (err != MC_OK) {
        p->hint = err == MC_ERR_NOT_SUPPORTED ? T(HINT_NOCARD) : T(HINT_NOCLIP);
        show(p, S_ADD);
        return;
    }
    p->clip[got] = '\0';
    char *start = strstr(p->clip, "meshtastic.org/e/");
    if (!start) {
        p->hint = T(HINT_CLIP_NOLINK);
        show(p, S_ADD);
        return;
    }
    while (start > p->clip && start[-1] != ' ' && start[-1] != '\n') {
        start--;
    }
    char *end = start;
    while (*end && *end != ' ' && *end != '\n' && *end != '\r') {
        end++;
    }
    *end = '\0';
    import_link(p, start, true);
}

static void set_prefs(page_t *p, const mc_gate_mt_prefs_t *pr, const char *ok)
{
    mc_err_t err = mc_gate_mt_set_prefs(p->app, pr);
    p->hint = err == MC_OK ? ok : T(HINT_FAILED);
    show(p, p->screen);
}

static void on_input(page_t *p)
{
    if (p->screen == S_CHAT) {
        if (mc_gate_ui_get_text(p->app, p->input, p->compose, sizeof(p->compose)) == MC_OK && p->compose[0]) {
            send_text(p, p->compose);
        }
        return;
    }
    char t[MC_UI_INPUT_BUF] = "";
    if (mc_gate_ui_get_text(p->app, p->input, t, sizeof(t)) != MC_OK && p->screen != S_NODES) {
        return;
    }
    switch (p->screen) {
    case S_NODES:
        copy(p->node_query, sizeof(p->node_query), t);
        p->node_page = 0;
        show(p, S_NODES);
        break;
    case S_SEARCH:
        copy(p->query, sizeof(p->query), t);
        show(p, S_SEARCH);
        break;
    case S_QUICK:
        if (t[0] && p->n_quick < QUICK_MAX) {
            copy(p->quick[p->n_quick++], QUICK_LEN, t);
            quick_save(p);
        }
        show(p, S_QUICK);
        break;
    case S_ADD:
        if (t[0]) {
            new_channel(p, t);
        }
        break;
    case S_CHANNEL: {
        mc_gate_mt_channel_t ch;
        if (mc_gate_mt_channel(p->app, p->channel_slot, &ch) != MC_OK) {
            break;
        }
        if ((!t[0] && p->channel_slot) || strlen(t) >= sizeof(ch.name)) {
            p->hint = T(HINT_NAME_LONG);
        } else {
            copy(ch.name, sizeof(ch.name), t);
            p->hint = mc_gate_mt_channel_set(p->app, p->channel_slot, &ch) == MC_OK ? T(HINT_SAVED) : T(HINT_FAILED);
        }
        show(p, S_CHANNEL);
        break;
    }
    case S_SETTINGS: {
        mc_gate_mt_prefs_t pr;
        mc_gate_mt_prefs(p->app, &pr);
        if (!t[0] || strlen(t) >= sizeof(pr.long_name)) {
            p->hint = T(HINT_NAME_LONG);
            show(p, S_SETTINGS);
            break;
        }
        copy(pr.long_name, sizeof(pr.long_name), t);
        set_prefs(p, &pr, T(HINT_SAVED));
        break;
    }
    default: break;
    }
}

static void on_input2(page_t *p)
{
    char t[MC_UI_INPUT_BUF];
    if (mc_gate_ui_get_text(p->app, p->input2, t, sizeof(t)) != MC_OK || !t[0]) {
        return;
    }
    if (p->screen == S_ADD) {
        import_link(p, t, false);
    } else if (p->screen == S_SETTINGS) {
        mc_gate_mt_prefs_t pr;
        mc_gate_mt_prefs(p->app, &pr);
        if (strlen(t) >= sizeof(pr.short_name)) {
            p->hint = T(HINT_SHORT_LONG);
            show(p, S_SETTINGS);
            return;
        }
        copy(pr.short_name, sizeof(pr.short_name), t);
        set_prefs(p, &pr, T(HINT_SAVED));
    }
}

/* Own position "52,52 13,405" or "52.52, 13.405"; "-" removes it. */
static void on_input3(page_t *p)
{
    char t[MC_UI_INPUT_BUF];
    if (p->screen != S_SETTINGS || mc_gate_ui_get_text(p->app, p->input3, t, sizeof(t)) != MC_OK || !t[0]) {
        return;
    }
    mc_gate_mt_prefs_t pr;
    mc_gate_mt_prefs(p->app, &pr);
    if (strcmp(t, "-") == 0) {
        pr.lat_e7 = pr.lon_e7 = pr.alt_m = 0;
        pr.share_position = false;
        set_prefs(p, &pr, T(HINT_POS_REMOVED));
        return;
    }
    const char *s = t;
    int32_t lat, lon;
    if (!parse_coord(&s, 90, &lat) || !parse_coord(&s, 180, &lon) || (lat == 0 && lon == 0)) {
        p->hint = T(HINT_POS_FORMAT);
        show(p, S_SETTINGS);
        return;
    }
    pr.lat_e7 = lat;
    pr.lon_e7 = lon;
    set_prefs(p, &pr, pr.share_position ? T(HINT_POS_SHARED) : T(HINT_POS_SAVED));
}

static void on_click(page_t *p, mc_ui_id_t id, const tap_t *tap, int32_t value)
{
    mc_gate_mt_prefs_t pr;
    switch ((action_t)tap->action) {
    case A_BACK: back(p); break;
    case A_CHAT:
        if (tap->arg >= 0 && tap->arg < p->n_chats) {
            const chat_t *c = &p->chats[tap->arg];
            open_chat(p, c->channel, c->peer, c->name);
        }
        break;
    case A_NODES: p->node_page = 0; show(p, S_NODES); break;
    case A_ADD: show(p, S_ADD); break;
    case A_SEARCH: show(p, S_SEARCH); break;
    case A_SETTINGS: show(p, S_SETTINGS); break;
    case A_UNREAD_ONLY: p->unread_only = !p->unread_only; show(p, S_HOME); break;
    case A_MESSAGE:
        p->msg_seq = (uint32_t)tap->arg;
        if (p->screen == S_SEARCH && find_message(p, p->msg_seq)) {
            p->chat_channel = p->msg.channel;
            p->chat_peer = p->msg.channel == MC_GATE_MT_DIRECT ? p->msg.peer : 0;
            p->older = 0;
        }
        show(p, S_MESSAGE);
        break;
    case A_OLDER:
        p->older += tap->arg;
        if (p->older < 0) {
            p->older = 0;
        }
        show(p, S_CHAT);
        break;
    case A_QUICK_PICK:
        if (p->screen == S_CHAT && value >= 0 && value < p->n_quick) {
            send_text(p, p->quick[value]);
        } else if (p->screen == S_QUICK && tap->arg >= 0 && tap->arg < p->n_quick) {
            memmove(p->quick[tap->arg], p->quick[tap->arg + 1], (size_t)(p->n_quick - tap->arg - 1) * QUICK_LEN);
            p->n_quick--;
            quick_save(p);
            show(p, S_QUICK);
        }
        break;
    case A_CHAT_INFO:
        if (chat_direct(p)) {
            open_node(p, p->chat_peer);
        } else {
            p->channel_slot = p->chat_channel;
            p->share_shown = false;
            show(p, S_CHANNEL);
        }
        break;
    case A_REPLY:
        if (find_message(p, p->msg_seq)) {
            char who[MC_GATE_MT_LONG_MAX];
            sender(p, &p->msg, who, sizeof(who), false);
            snprintf(p->reply, sizeof(p->reply), "@%s ", who);
        }
        show(p, S_CHAT);
        break;
    case A_RESEND:
        p->hint = mc_gate_mt_resend(p->app, p->msg_seq) == MC_OK ? T(HINT_RESENT) : T(HINT_SEND_FAILED);
        show(p, S_CHAT);
        break;
    case A_DELETE:
        if (confirmed(p, id, T(CONFIRM_DELETE))) {
            mc_gate_mt_message_delete(p->app, p->msg_seq);
            show(p, S_CHAT);
        }
        break;
    case A_SENDER:
        open_node(p, (uint32_t)tap->arg);
        break;
    case A_NODE:
        if (tap->arg >= 0 && tap->arg < NODES_PAGE) {
            open_node(p, p->nums[tap->arg]);
        }
        break;
    case A_FILTER: p->filter = (uint8_t)(value < F_COUNT_ && value >= 0 ? value : 0); p->node_page = 0; show(p, S_NODES); break;
    case A_SORT: p->sort = (uint8_t)(value >= 0 && value <= 2 ? value : 0); show(p, S_NODES); break;
    case A_MORE_NODES: p->node_page++; show(p, S_NODES); break;
    case A_WRITE: {
        uint32_t num = (uint32_t)tap->arg;
        if (mc_gate_mt_node_find(p->app, num, &p->node) == MC_OK && !p->node.has_key) {
            mc_gate_mt_request(p->app, num, 0);
            p->hint = T(HINT_NOKEY_ASKED);
        }
        char name[MC_GATE_MT_LONG_MAX];
        copy(name, sizeof(name), mc_gate_mt_node_find(p->app, num, &p->node) == MC_OK ? p->node.long_name : "");
        open_chat(p, MC_GATE_MT_DIRECT, num, name);
        break;
    }
    case A_FAVOURITE:
    case A_MUTE:
    case A_IGNORE:
        if (mc_gate_mt_node_find(p->app, p->node_num, &p->node) == MC_OK) {
            uint8_t bit = tap->action == A_FAVOURITE ? MC_GATE_MT_NF_FAVOURITE
                          : tap->action == A_MUTE    ? MC_GATE_MT_NF_MUTED
                                                     : MC_GATE_MT_NF_IGNORED;
            uint8_t f = value ? (uint8_t)(p->node.flags | bit) : (uint8_t)(p->node.flags & ~bit);
            mc_gate_mt_node_set_flags(p->app, p->node_num, f);
        }
        show(p, S_NODE);
        break;
    case A_ASK_INFO:
    case A_ASK_POS:
        p->hint = mc_gate_mt_request(p->app, p->node_num, tap->action == A_ASK_POS) == MC_OK ? T(HINT_ASKED)
                                                                                              : T(HINT_SEND_FAILED);
        show(p, S_NODE);
        break;
    case A_TRACE:
        p->tracing = mc_gate_mt_traceroute(p->app, p->node_num) == MC_OK;
        if (!p->tracing) {
            p->hint = T(HINT_SEND_FAILED);
        }
        show(p, S_NODE);
        break;
    case A_FORGET:
        if (confirmed(p, id, T(CONFIRM_FORGET))) {
            mc_gate_mt_node_remove(p->app, p->node_num);
            p->hint = T(HINT_FORGOTTEN);
            show(p, S_NODES);
        }
        break;
    case A_NOTIFY: {
        mc_gate_mt_channel_t ch;
        if (mc_gate_mt_channel(p->app, p->channel_slot, &ch) == MC_OK && value >= 0 && value <= 2) {
            ch.notify = (uint8_t)value;
            mc_gate_mt_channel_set(p->app, p->channel_slot, &ch);
        }
        show(p, S_CHANNEL);
        break;
    }
    case A_SHARE: p->share_shown = true; show(p, p->screen); break;
    case A_CLEAR:
        if (confirmed(p, id, T(CONFIRM_CLEAR))) {
            mc_gate_mt_chat_clear(p->app, p->screen == S_CHANNEL ? p->channel_slot : p->chat_channel, p->chat_peer);
            show(p, p->screen == S_CHANNEL ? S_CHAT : S_HOME);
        }
        break;
    case A_REMOVE_CHANNEL:
        if (confirmed(p, id, T(CONFIRM_REMOVE))) {
            p->hint = mc_gate_mt_channel_remove(p->app, p->channel_slot) == MC_OK ? T(HINT_REMOVED) : T(HINT_FAILED);
            show(p, S_HOME);
        }
        break;
    case A_CLIPBOARD: import_clipboard(p); break;
    case A_PRESETS: show(p, S_PRESET); break;
    case A_PRESET:
        if (tap->arg >= 0 && (size_t)tap->arg < PRESET_N && mc_gate_mt_prefs(p->app, &pr) == MC_OK) {
            pr.preset = PRESETS[tap->arg].preset;
            if (mc_gate_mt_set_prefs(p->app, &pr) == MC_OK) {
                hint_fmt1(p, T_HINT_PRESET, preset_name(pr.preset));
            } else {
                p->hint = T(HINT_FAILED);
            }
            show(p, S_SETTINGS);
        }
        break;
    case A_RELAY:
        if (mc_gate_mt_prefs(p->app, &pr) == MC_OK) {
            pr.role = value ? MC_GATE_MT_ROLE_CLIENT : MC_GATE_MT_ROLE_CLIENT_MUTE;
            set_prefs(p, &pr, T(HINT_SAVED));
        }
        break;
    case A_HOPS:
        if (value >= 0 && value < 7 && mc_gate_mt_prefs(p->app, &pr) == MC_OK) {
            pr.hop_limit = (uint8_t)(value + 1);
            set_prefs(p, &pr, T(HINT_SAVED));
        }
        break;
    case A_SHARE_POS:
        if (mc_gate_mt_prefs(p->app, &pr) == MC_OK) {
            if (value && !pr.lat_e7 && !pr.lon_e7) {
                p->hint = T(HINT_POS_FIRST);
                show(p, S_SETTINGS);
                break;
            }
            pr.share_position = value != 0;
            set_prefs(p, &pr, value ? T(HINT_POS_SHARED) : T(HINT_SAVED));
        }
        break;
    case A_INFO_HOURS:
        if (value >= 0 && (size_t)value < sizeof(INFO_HOURS) && mc_gate_mt_prefs(p->app, &pr) == MC_OK) {
            pr.nodeinfo_hours = INFO_HOURS[value];
            set_prefs(p, &pr, T(HINT_SAVED));
        }
        break;
    case A_NEW_NODES:
        if (mc_gate_mt_prefs(p->app, &pr) == MC_OK) {
            pr.notify_new_nodes = value != 0;
            set_prefs(p, &pr, T(HINT_SAVED));
        }
        break;
    case A_ANNOUNCE:
        p->hint = mc_gate_mt_announce(p->app) == MC_OK ? T(HINT_ANNOUNCED) : T(HINT_SEND_FAILED);
        show(p, p->screen);
        break;
    case A_EDIT_QUICK: show(p, S_QUICK); break;
    default: break;
    }
}

mc_err_t app_meshtastic_main(mc_app_t *app)
{
    s_app = app;
    page_t *p = mc_gate_mem_alloc(app, MC_GATE_MEM_PSRAM, sizeof(*p));
    if (!p) {
        return MC_ERR_NO_MEM;
    }
    memset(p, 0, sizeof(*p));
    p->app = app;
    mc_ui_id_t probe = 0;
    mc_err_t err = mc_gate_ui_add(app, MC_UI_ROOT, MC_UI_TEXT, "", &probe);
    if (err != MC_OK) {
        mc_gate_mem_free(app, p);
        return err == MC_ERR_NOT_SUPPORTED ? MC_OK : err;
    }
    mc_gate_ui_remove(app, probe);
    quick_load(p);
    show(p, S_HOME);

    for (;;) {
        mc_ui_event_t ev;
        err = mc_gate_ui_next_event(app, &ev, POLL_MS);
        if (err == MC_ERR_TIMEOUT) {
            /* new, read or delivered messages, nodes, a traceroute: show them (not while typing) */
            if (p->screen != S_ADD && p->screen != S_SEARCH && p->screen != S_SETTINGS &&
                p->screen != S_QUICK && signature(p) != p->seen) {
                show(p, p->screen);
            }
            continue;
        }
        if (err != MC_OK || ev.kind == MC_UI_EV_QUIT) {
            break;
        }
        if (ev.kind == MC_UI_EV_FOREGROUND) {
            show(p, p->screen);
        } else if (ev.kind == MC_UI_EV_CHANGE && ev.id == p->input && p->input) {
            on_input(p);
        } else if (ev.kind == MC_UI_EV_CHANGE && ev.id == p->input2 && p->input2) {
            on_input2(p);
        } else if (ev.kind == MC_UI_EV_CHANGE && ev.id == p->input3 && p->input3) {
            on_input3(p);
        } else if (ev.kind == MC_UI_EV_CLICK || ev.kind == MC_UI_EV_CHANGE) {
            for (int i = 0; i < p->n_taps; i++) {
                if (p->taps[i].id == ev.id) {
                    tap_t t = p->taps[i]; /* the page may be rebuilt */
                    if (p->confirm && p->confirm != ev.id) {
                        p->confirm = 0;
                    }
                    on_click(p, ev.id, &t, ev.value);
                    break;
                }
            }
        }
    }
    draft_save(p);
    mc_gate_mem_free(app, p);
    return err == MC_OK ? MC_OK : err;
}
