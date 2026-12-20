// Streaming reader for the narrow v1 JSON schema produced by InkScore.exportCard.
// A fixed input window and a fixed call depth keep memory independent of song length.
#include "card_score.h"
#include "notation.h"
#include <stdlib.h>
#include <string.h>

typedef struct {
    FILE *file;
    const uint8_t *memory;
    score_step_t *steps;
    uint32_t capacity;
    unsigned char bytes[1024];
    size_t pos, len, total;
    int ch;
    bool failed;
} reader_t;

static void advance(reader_t *r)
{
    if (r->memory) {
        r->ch = r->pos < r->len ? r->memory[r->pos++] : EOF;
        return;
    }
    if (r->pos == r->len) {
        r->pos = 0;
        r->len = fread(r->bytes, 1, sizeof(r->bytes), r->file);
        r->total += r->len;
        if (!r->len || r->total > CARD_SCORE_MAX_BYTES) {
            r->failed = r->len != 0 || ferror(r->file);
            r->ch = EOF;
            return;
        }
    }
    r->ch = r->bytes[r->pos++];
}

static int peek(reader_t *r)
{
    while (r->ch == ' ' || r->ch == '\n' || r->ch == '\t' || r->ch == '\r') advance(r);
    return r->ch;
}

static bool take(reader_t *r, int token)
{
    if (peek(r) != token) return false;
    advance(r);
    return true;
}

// The exporter writes literal UTF-8. Reject truncated, overlong and surrogate sequences.
static bool printable_utf8(const char *text)
{
    const unsigned char *p = (const unsigned char *)text;
    bool nonblank = false;
    while (*p) {
        unsigned c = *p++;
        if (c < 32 || c == 127) return false;
        if (c != ' ') nonblank = true;
        if (c < 128) continue;
        if (c < 0xc2 || c > 0xf4 || (c == 0xe0 && *p < 0xa0) ||
            (c == 0xed && *p >= 0xa0) || (c == 0xf0 && *p < 0x90) ||
            (c == 0xf4 && *p >= 0x90)) return false;
        int more = c < 0xe0 ? 1 : c < 0xf0 ? 2 : 3;
        while (more--) {
            if ((*p++ & 0xc0) != 0x80) return false;
        }
    }
    return nonblank;
}

static bool read_text(reader_t *r, char *out, size_t capacity)
{
    if (!take(r, '"')) return false;
    size_t n = 0;
    while (r->ch != '"') {
        if (r->ch < 32 || n + 1 >= capacity) return false;
        if (r->ch == '\\') {
            advance(r);
            if (r->ch != '\\' && r->ch != '"' && r->ch != '/') return false;
        }
        out[n++] = (char)r->ch;
        advance(r);
    }
    advance(r);
    out[n] = 0;
    return printable_utf8(out);
}

// Keys may be reordered. Reject missing, duplicate or unknown fields in v1.
static int field(reader_t *r, const char *const *keys, unsigned *seen)
{
    char key[16];
    if (!read_text(r, key, sizeof(key)) || !take(r, ':')) return -1;
    for (int i = 0; keys[i]; ++i) {
        if (!strcmp(keys[i], key) && !(*seen & (1u << i))) {
            *seen |= 1u << i;
            return i;
        }
    }
    return -1;
}

static bool digit(int ch)
{
    return ch >= '0' && ch <= '9';
}

static int integer(reader_t *r, int min, int max)
{
    if (!digit(peek(r))) return -1;
    int n = 0;
    do {
        n = n * 10 + r->ch - '0';
        if (n > max) return -1;
        advance(r);
    } while (n && digit(r->ch));
    return n < min ? -1 : n;
}

static bool read_beat(reader_t *r, double *value)
{
    // The exported beat is a positive decimal, relative to this measure.
    char text[32];
    size_t n = 0;
    if (!digit(peek(r)) || r->ch == '0') return false;
    while (digit(r->ch) && n < sizeof(text) - 1) {
        text[n++] = (char)r->ch;
        advance(r);
    }
    if (r->ch == '.' && n < sizeof(text) - 1) {
        text[n++] = '.';
        advance(r);
        if (!digit(r->ch)) return false;
        while (digit(r->ch) && n < sizeof(text) - 1) {
            text[n++] = (char)r->ch;
            advance(r);
        }
    }
    text[n] = 0;
    *value = strtod(text, NULL);
    return true;
}

// Keep a sorted set for matching and drawing. Upper staff wins a unison,
// independently of the order of the fields in the JSON document.
static void add_pitch(score_step_t *step, uint8_t pitch, bool upper)
{
    unsigned i = 0;
    while (i < step->count && step->notes[i] < pitch) ++i;
    uint16_t bit = 1u << i;
    if (i == step->count || step->notes[i] != pitch) {
        memmove(step->notes + i + 1, step->notes + i, step->count - i);
        step->notes[i] = pitch;
        ++step->count;
        unsigned below = bit - 1;
        step->upper = (step->upper & below) | ((step->upper & ~below) << 1);
    }
    if (upper) step->upper |= bit;
}

static bool pitches(reader_t *r, score_step_t *step, bool upper, unsigned *staves)
{
    if (!take(r, '[')) return false;
    if (take(r, ']')) return true;
    *staves |= upper ? 1u : 2u;
    unsigned count = 0;
    do {
        int pitch = integer(r, 21, 108);
        if (++count > STEP_NOTES / 2 || pitch < 0) return false;
        add_pitch(step, pitch, upper);
    } while (take(r, ','));
    return take(r, ']');
}

static bool read_pair(reader_t *r, int8_t pair[2], int limit)
{
    if (!take(r, '[')) return false;
    for (unsigned i = 0; i < 2; ++i) {
        if (i && !take(r, ',')) return false;
        bool negative = take(r, '-');
        if (negative && !digit(r->ch)) return false;
        int n = integer(r, negative, limit);
        if (n < 0) return false;
        pair[i] = negative ? -n : n;
    }
    return take(r, ']');
}

static bool spell_pitches(score_step_t *s, const char *spell)
{
    if (strlen(spell) != s->count) return false;
    for (unsigned i = 0; i < s->count; ++i) {
        int natural = s->notes[i];
        if (spell[i] == 'b') {
            s->flats |= 1u << i;
            ++natural;
        } else if (spell[i] == '#') {
            s->sharps |= 1u << i;
            --natural;
        } else if (spell[i] != 'n') return false;
        if (black_key(natural)) return false;
    }
    return true;
}

// Optional flags must be the single JSON token true.
static bool flag(reader_t *r)
{
    if (peek(r) != 't') return false;
    for (const char *p = "true"; *p; ++p) {
        if (r->ch != *p) return false;
        advance(r);
    }
    return true;
}

static bool events(reader_t *r, card_score_t *out, double *first_beat, double *last_beat)
{
    static const char *const keys[] = {"beat", "right", "left", "grace", "spell", "octaves", "courtesy",
                                       "tuplet", "value", NULL};
    if (!take(r, '[')) return false;
    if (take(r, ']')) return true; // a measure of rests
    double previous = 0;
    bool awaiting_main = false;
    unsigned count = 0;
    do {
        if (++count > 256 || !take(r, '{')) return false;
        unsigned seen = 0;
        double beat = 0;
        unsigned staves = 0;
        char spell[STEP_NOTES+1];
        score_step_t step = {0};
        do {
            int k = field(r, keys, &seen);
            if (k < 0) return false;
            if (k == 0) {
                if (!read_beat(r, &beat)) return false;
                step.beat = (float)beat;
            } else if (k == 3) {
                // Only an explicit true enables a grace attack. Keep the
                // existing strict ordering for every ordinary onset.
                if (!flag(r)) return false;
                step.grace = true;
            } else if (k == 4) {
                if (!read_text(r, spell, sizeof(spell))) return false;
            } else if (k == 5) {
                if (!read_pair(r, step.octaves, 2)) return false;
                step.planned = true;
            } else if (k == 6) {
                int bits = integer(r, 1, (1 << STEP_NOTES)-1);
                if (bits < 0) return false;
                step.courtesy = bits;
            } else if (k == 7) {
                if (!take(r, '[')) return false;
                int actual = integer(r, 1, 255);
                if (actual < 0 || !take(r, ',')) return false;
                int normal = integer(r, 1, 255);
                if (normal < 0 || !take(r, ']')) return false;
                step.actual = actual;
                step.normal = normal;
            } else if (k == 8) {
                if (!take(r, '[')) return false;
                int unit = integer(r, 1, 1024);
                if (unit < 0 || (unit & (unit-1)) || !take(r, ',')) return false;
                int dots = integer(r, 0, 4);
                if (dots < 0 || (unit < 32 && dots < 2) || !take(r, ',')) return false;
                int staff = integer(r, 0, 2);
                if (staff < 0 || !take(r, ']')) return false;
                step.value = unit;
                step.dots = dots;
                step.value_staff = staff;
            } else if (!pitches(r, &step, k == 1, &staves)) {
                return false;
            }
        } while (take(r, ','));
        if ((seen & 7u) != 7u || !step.count || !take(r, '}')) return false;
        if ((seen & (1u << 4)) && !spell_pitches(&step, spell)) return false;
        if (step.courtesy >> step.count) return false;
        if (step.value_staff && staves != 3) return false;
        if (awaiting_main ? beat != previous : beat <= previous) return false;
        if (count == 1) *first_beat = beat;
        previous = beat;
        awaiting_main = step.grace;
        if (r->steps) {
            if (out->groups >= r->capacity) return false;
            r->steps[out->groups] = step;
        }
        ++out->groups;
    } while (take(r, ','));
    *last_beat = previous;
    return !awaiting_main && take(r, ']');
}

static bool measures(reader_t *r, card_score_t *out)
{
    static const char *const keys[] = {"number", "time", "events", "clefs", "fifths", "pickup", NULL};
    if (!take(r, '[')) return false;
    bool from_zero = false;
    do {
        if (++out->measures > 1500 || !take(r, '{')) return false;
        unsigned seen = 0;
        uint32_t first = out->groups;
        int number = -1, beats = 0, den = 0;
        bool pickup = false;
        double first_beat = 0, last_beat = 0;
        uint8_t clefs = 0;
        int8_t fifths[2] = {0};
        do {
            switch (field(r, keys, &seen)) {
            case 0:
                number = integer(r, 0, 1500);
                if (number < 0) return false;
                break;
            case 1: {
                if (!take(r, '[')) return false;
                beats = integer(r, 1, 32);
                if (beats < 0 || !take(r, ',')) return false;
                den = integer(r, 1, 32);
                if (den < 0 || (den & (den - 1)) || !take(r, ']')) return false;
                break;
            }
            case 2:
                if (!events(r, out, &first_beat, &last_beat)) return false;
                break;
            case 3: {
                char signs[3];
                if (!read_text(r, signs, sizeof signs) || strlen(signs) != 2 ||
                    strspn(signs, "GF") != 2) return false;
                if (signs[0] == 'F') clefs |= UPPER_F;
                if (signs[1] == 'G') clefs |= LOWER_G;
                break;
            }
            case 4:
                if (!read_pair(r, fifths, 7)) return false;
                break;
            case 5:
                if (out->measures != 1 || !flag(r)) return false;
                pickup = true;
                break;
            default:
                return false;
            }
        } while (take(r, ','));
        if ((seen & 7u) != 7u || !take(r, '}')) return false;
        if (pickup) {
            if (first != out->groups && (first_beat <= 1 || last_beat >= beats+1)) return false;
            out->pickup = true;
            from_zero = number == 0;
        }
        if (number != out->measures - from_zero) return false;
        // Measure fields can follow the events in a JSON object.
        if (r->steps) for (uint32_t i = first; i < out->groups; ++i) {
            r->steps[i].measure = pickup ? 0 : number;
            r->steps[i].beats = beats;
            r->steps[i].unit = den;
            r->steps[i].clefs = clefs;
            memcpy(r->steps[i].fifths, fifths, sizeof fifths);
        }
    } while (take(r, ','));
    return take(r, ']') && out->groups;
}

static bool parse(reader_t *r, card_score_t *out)
{
    static const char *const keys[] = {"version", "title", "bpm", "measures", NULL};
    card_score_t score = {0};
    unsigned seen = 0;
    advance(r);
    if (!take(r, '{')) return false;
    do {
        switch (field(r, keys, &seen)) {
        case 0:
            if (integer(r, 1, 1) != 1) return false;
            break;
        case 1:
            if (!read_text(r, score.title, sizeof(score.title))) return false;
            break;
        case 2: {
            int bpm = integer(r, 20, 300);
            if (bpm < 0) return false;
            score.bpm = bpm;
            break;
        }
        case 3:
            if (!measures(r, &score)) return false;
            break;
        default:
            return false;
        }
    } while (take(r, ','));
    if (seen != 15 || !take(r, '}') || peek(r) != EOF || r->failed) return false;
    *out = score;
    return true;
}

bool card_score_validate(const uint8_t *data, size_t length, card_score_t *out)
{
    if (!data || !length || length > CARD_SCORE_MAX_BYTES) return false;
    reader_t r = {.memory = data, .len = length};
    return parse(&r, out);
}

bool card_score_decode(FILE *file, card_score_t *out, score_step_t *steps, uint32_t capacity)
{
    reader_t r = {.file = file, .steps = steps, .capacity = capacity};
    return parse(&r, out);
}

bool card_score_read(FILE *file, card_score_t *out)
{
    return card_score_decode(file, out, NULL, 0);
}
