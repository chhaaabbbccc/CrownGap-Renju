/* CrownGap Gen9: standalone C11 Renju program, consolidated from the same release source. */
/* Build: gcc -std=c11 -O3 chess.c -o chess.  Define CHESS_NO_MAIN for test harnesses. */
#define RENJU_SPRINT_DEFAULT 1
#define OPENING_INTERCEPT 2
#define STRATEGIC_SEARCH 2
#define WHITE_PEAK_PVS 1
#define COURSE_BLACK_MODEL 1
#define ROOT_ESCAPE 1
#define WHITE_WORST_REPLY 1
#define COMPACT_RAYS 1
#define BLACK_PROOF 1
#define JOIN_BLOCK 1
#define BLACK_JOIN 4
#define WHITE_JOIN 2
#define GENERATION_STYLE 1
#define FAST_TRAVERSAL 1
#define RULE_CACHE 1
#define SHAPE_LOOKUP 1
#include "chess.h"


/* ========== 01 Standard C clock ========== */


/* Local module integrated: platform.h */


#include <time.h>

double now_ms(void) {
#ifdef TIME_UTC
    static double previous, wall_adjustment;
    static struct timespec origin;
    static int ready;
    struct timespec time;
    if (timespec_get(&time, TIME_UTC) != TIME_UTC) {
        double ticks = (double)clock() * 1000.0 / CLOCKS_PER_SEC;
        return ticks > previous ? ticks : previous;
    }
    if (!ready) {
        origin = time;
        ready = 1;
    }
    double now = ((double)time.tv_sec - (double)origin.tv_sec) * 1000.0 +
                 (time.tv_nsec - origin.tv_nsec) / 1000000.0 + wall_adjustment;
    if (now < previous) {
        wall_adjustment += previous - now;
        return previous;
    }
    return previous = now;
#else
    return (double)clock() * 1000.0 / CLOCKS_PER_SEC;
#endif
}


/* ========== 02 Board and exact Renju rules ========== */


/* Local module integrated: renju.h */


#include <string.h>

const int DIR_DR[4] = {0, 1, 1, 1};
const int DIR_DC[4] = {1, 0, 1, -1};

void board_clear(int8_t *b) { memset(b, EMPTY, BOARD_CELLS); }

int consecutive_through(const int8_t *b, int r, int c, int dr, int dc) {
    int color = b[cell_of(r, c)];
    if (color == EMPTY) return 0;
    int n = 1;
    int rr = r + dr, cc = c + dc;
    while (in_board(rr, cc) && b[cell_of(rr, cc)] == color) {
        n++;
        rr += dr;
        cc += dc;
    }
    rr = r - dr;
    cc = c - dc;
    while (in_board(rr, cc) && b[cell_of(rr, cc)] == color) {
        n++;
        rr -= dr;
        cc -= dc;
    }
    return n;
}

int win_at(const int8_t *b, int r, int c, int color) {
    if (!in_board(r, c) || b[cell_of(r, c)] != color) return 0;
    for (int d = 0; d < 4; d++) {
        int n = consecutive_through(b, r, c, DIR_DR[d], DIR_DC[d]);
        if (color == WHITE) {
            if (n >= 5) return 1;
        } else {
            if (n == 5) return 1;
        }
    }
    return 0;
}

int has_five(const int8_t *b, int color) {
    for (int r = 0; r < BOARD_N; r++) {
        for (int c = 0; c < BOARD_N; c++) {
            if (b[cell_of(r, c)] != color) continue;
            for (int d = 0; d < 4; d++) {
                int pr = r - DIR_DR[d], pc = c - DIR_DC[d];
                if (in_board(pr, pc) && b[cell_of(pr, pc)] == color) continue;
                int n = 1;
                int rr = r + DIR_DR[d], cc = c + DIR_DC[d];
                while (in_board(rr, cc) && b[cell_of(rr, cc)] == color) {
                    n++;
                    rr += DIR_DR[d];
                    cc += DIR_DC[d];
                }
                if (color == WHITE ? n >= 5 : n == 5) return 1;
            }
        }
    }
    return 0;
}

static uint32_t pack3(const int idx[3]) {
    int a[3] = {idx[0], idx[1], idx[2]};
    for (int i = 0; i < 2; i++) {
        for (int j = i + 1; j < 3; j++) {
            if (a[j] < a[i]) {
                int t = a[i];
                a[i] = a[j];
                a[j] = t;
            }
        }
    }
    return (uint32_t)a[0] | ((uint32_t)a[1] << 8) | ((uint32_t)a[2] << 16);
}

static uint32_t pack4(const int idx[4]) {
    int a[4] = {idx[0], idx[1], idx[2], idx[3]};
    for (int i = 0; i < 3; i++) {
        for (int j = i + 1; j < 4; j++) {
            if (a[j] < a[i]) {
                int t = a[i];
                a[i] = a[j];
                a[j] = t;
            }
        }
    }
    return (uint32_t)a[0] | ((uint32_t)a[1] << 8) | ((uint32_t)a[2] << 16) |
           ((uint32_t)a[3] << 24);
}

static int key_seen(const uint32_t *keys, int nk, uint32_t key) {
    for (int i = 0; i < nk; i++) {
        if (keys[i] == key) return 1;
    }
    return 0;
}

/* Count distinct sets of four black stones created by the black stone at (r,c).
 * The stone at (r,c) is already present in b. A four is a 5-cell window with
 * four black stones and one empty cell; the same four-stone set is counted once
 * (this is what makes an open four one four rather than two). */
static int count_four_sets_black_impl(int8_t *b, int r, int c) {
    uint32_t keys[24];
    int nk = 0;
    for (int d = 0; d < 4; d++) {
        int dr = DIR_DR[d], dc = DIR_DC[d];
        for (int s = -4; s <= 0; s++) {
            int lr = r + (s - 1) * dr, lc = c + (s - 1) * dc;
            int hr = r + (s + 5) * dr, hc = c + (s + 5) * dc;
            if (in_board(lr, lc) && b[cell_of(lr, lc)] == BLACK) continue;
            if (in_board(hr, hc) && b[cell_of(hr, hc)] == BLACK) continue;
            int ok = 1;
            int blacks[4];
            int nb = 0, ne = 0;
            for (int k = 0; k < 5; k++) {
                int rr = r + (s + k) * dr;
                int cc = c + (s + k) * dc;
                if (!in_board(rr, cc)) {
                    ok = 0;
                    break;
                }
                int v = b[cell_of(rr, cc)];
                if (v == BLACK) {
                    blacks[nb++] = cell_of(rr, cc);
                } else if (v == EMPTY) {
                    ne++;
                } else {
                    ok = 0; /* white stone in window: cannot become five */
                    break;
                }
            }
            if (!ok || nb != 4 || ne != 1) continue;
            uint32_t key = pack4(blacks);
            if (!key_seen(keys, nk, key)) keys[nk++] = key;
        }
    }
    return nk;
}

enum { BLACK_LEGAL, BLACK_FORBIDDEN, BLACK_WINNING };

static int black_status(int8_t *b, int r, int c);

/* Count distinct sets of three black stones created by the black move at (r,c)
 * that can legally be extended to a straight (open) four. The stone at (r,c)
 * is already present. An extension is legal when the extension point itself is
 * not a forbidden black move (recursive RIF nested-fake-three check). */
static int count_three_sets_black_impl(int8_t *b, int r, int c, int limit) {
    uint32_t keys[32];
    int nk = 0;
    int count = 0;
    for (int d = 0; d < 4; d++) {
        int dr = DIR_DR[d], dc = DIR_DC[d];
        for (int s = -3; s <= 0; s++) {
            int ok = 1;
            int blacks[3];
            int nb = 0, ne = 0;
            int er = -1, ec = -1;
            for (int k = 0; k < 4; k++) {
                int rr = r + (s + k) * dr;
                int cc = c + (s + k) * dc;
                if (!in_board(rr, cc)) {
                    ok = 0;
                    break;
                }
                int v = b[cell_of(rr, cc)];
                if (v == BLACK) {
                    if (nb < 3) blacks[nb] = cell_of(rr, cc);
                    nb++;
                } else if (v == EMPTY) {
                    ne++;
                    er = rr;
                    ec = cc;
                } else {
                    ok = 0;
                    break;
                }
            }
            if (!ok || nb != 3 || ne != 1) continue;
            /* A straight four must be open on both outer ends. */
            int lr = r + (s - 1) * dr, lc = c + (s - 1) * dc;
            int hr = r + (s + 4) * dr, hc = c + (s + 4) * dc;
            if (!in_board(lr, lc) || b[cell_of(lr, lc)] != EMPTY) continue;
            if (!in_board(hr, hc) || b[cell_of(hr, hc)] != EMPTY) continue;
            /* Filling either end must create precisely five on this line. */
            if (in_board(lr - dr, lc - dc) && b[cell_of(lr - dr, lc - dc)] == BLACK) continue;
            if (in_board(hr + dr, hc + dc) && b[cell_of(hr + dr, hc + dc)] == BLACK) continue;
            uint32_t key = pack3(blacks);
            if (key_seen(keys, nk, key)) continue;
            /* A move that already wins cannot be the extension of a three. */
            if (black_status(b, er, ec) == BLACK_LEGAL) {
                keys[nk++] = key;
                count++;
                if (count >= limit) return count;
            }
        }
    }
    return count;
}

/* The target is empty. Every recursive step adds a stone to the board, and
 * restores it on return, so even nested fake threes terminate. */
static int black_status(int8_t *b, int r, int c) {
    int idx = cell_of(r, c);
    b[idx] = BLACK;
    int exact5 = 0, overline = 0;
    for (int d = 0; d < 4; d++) {
        int n = consecutive_through(b, r, c, DIR_DR[d], DIR_DC[d]);
        if (n == 5) {
            exact5 = 1;
        } else if (n > 5) {
            overline = 1;
        }
    }
    int status = BLACK_LEGAL;
    if (exact5) {
        status = BLACK_WINNING;
    } else if (overline || count_four_sets_black_impl(b, r, c) >= 2 ||
               count_three_sets_black_impl(b, r, c, 2) >= 2) {
        status = BLACK_FORBIDDEN;
    }
    b[idx] = EMPTY;
    return status;
}

int is_forbidden_black(const int8_t *b, int r, int c) {
    if (!in_board(r, c) || b[cell_of(r, c)] != EMPTY) return 0;
    int8_t tmp[BOARD_CELLS];
    memcpy(tmp, b, BOARD_CELLS);
    return black_status(tmp, r, c) == BLACK_FORBIDDEN;
}

int is_forbidden_black_inplace(int8_t *b, int r, int c) {
    if (!in_board(r, c) || b[cell_of(r, c)] != EMPTY) return 0;
    return black_status(b, r, c) == BLACK_FORBIDDEN;
}

int is_legal_move(const int8_t *b, int r, int c, int color) {
    if (!in_board(r, c) || b[cell_of(r, c)] != EMPTY) return 0;
    if (color == WHITE) return 1;
    if (color != BLACK) return 0;
    return !is_forbidden_black(b, r, c);
}

int count_empty(const int8_t *b) {
    int n = 0;
    for (int i = 0; i < BOARD_CELLS; i++) {
        if (b[i] == EMPTY) n++;
    }
    return n;
}

/* Public exact wrappers used by tests/diagnostics. They place the stone first. */
int count_four_sets_black(const int8_t *b, int r, int c) {
    if (!in_board(r, c) || b[cell_of(r, c)] != EMPTY) return 0;
    int8_t tmp[BOARD_CELLS];
    memcpy(tmp, b, BOARD_CELLS);
    tmp[cell_of(r, c)] = BLACK;
    return count_four_sets_black_impl(tmp, r, c);
}

int count_three_sets_black(const int8_t *b, int r, int c) {
    if (!in_board(r, c) || b[cell_of(r, c)] != EMPTY) return 0;
    int8_t tmp[BOARD_CELLS];
    memcpy(tmp, b, BOARD_CELLS);
    tmp[cell_of(r, c)] = BLACK;
    return count_three_sets_black_impl(tmp, r, c, 16);
}


/* ========== 03 Core engine, profiles and tactical search ========== */


/* Local module integrated: search.h */


/* Local module integrated: platform.h */


#include <stdint.h>
#include <stdio.h>
#include <assert.h>
#include <stdlib.h>
#include <string.h>

#ifndef CONTEXT_ORDER
#define CONTEXT_ORDER 0
#endif

#define MAX_LINES 72
#define MAX_CANDS 256
#define MAX_PLY 128
#define POINT_WORDS ((BOARD_CELLS + 63) / 64)
#define TT_BITS 20
#define TT_SIZE (1u << TT_BITS)
#define TT_MASK (TT_SIZE - 1)
#define TT_NONE 255

typedef struct {
    int len;
    uint8_t cells[BOARD_N];
} LineDef;

typedef struct {
    int8_t b[BOARD_CELLS];
    uint16_t lm[3][MAX_LINES];
    uint8_t wp[3][BOARD_CELLS];
    uint16_t wp_cells[3];
    uint64_t winning_points[3][POINT_WORDS];
    uint8_t four_sources[3][BOARD_CELLS];
    uint64_t four_points[3][POINT_WORDS];
    int score[3];
    int four_wins[3];
    int three_wins[3];
    int open_threes[3];
    int center[3];
    uint64_t hash;
    int stones;
    int turn;
    uint8_t near[BOARD_CELLS];
} Pos;

typedef struct {
    uint64_t key;
    int32_t value;
    int16_t depth;
    uint8_t flag;
    uint8_t move;
} TTEntry;

enum { TT_EXACT = 0, TT_LOWER = 1, TT_UPPER = 2 };

typedef struct {
    int idx;
    int score;
    int f4, f3, f5;
    int tactical;
    int critical;
} Cand;

typedef struct {
    EngineConfig cfg;
    double deadline;
    uint64_t nodes;
    int aborted;
    int killer[MAX_PLY][2];
#if CONTEXT_ORDER
    int16_t counter_move[3][BOARD_CELLS];
    int16_t variation[MAX_PLY];
#endif
    int histh[3][BOARD_CELLS];
    uint64_t zob[3][BOARD_CELLS];
    uint64_t side_key;
    uint64_t policy_key;
    LineDef lines[MAX_LINES];
    int nlines;
    int8_t line_id[BOARD_CELLS][4];
    int8_t line_pos[BOARD_CELLS][4];
    uint8_t line_edge[BOARD_CELLS][4];
    uint8_t neighbor_count[BOARD_CELLS];
    uint8_t neighbors[BOARD_CELLS][25];
    int center_w[BOARD_CELLS];
    uint64_t vcf_nodes;
    uint64_t vcf_limit;
} Engine;

static Engine E;
static TTEntry TT[TT_SIZE];
static int g_inited = 0;

/* Four five-bit window counts, then two three-bit direction counts. */
static uint32_t threat_table[256][256];
static uint16_t rule_bounds[256][256];

static unsigned omit_center(unsigned mask) {
    return (mask & 15u) | ((mask >> 1) & 240u);
}

/* Bits mark the starts of straight or broken open-three patterns. */
static unsigned open_three_starts(unsigned own, unsigned empty) {
    unsigned ordered = empty & (own >> 1) & (own >> 2) & (own >> 3);
    unsigned straight = ordered & (empty >> 4) & ((empty << 1) | (empty >> 5));
    unsigned broken = empty & (own >> 1) & (own >> 4) & (empty >> 5);
    broken &= ((own >> 2) & (empty >> 3)) | ((empty >> 2) & (own >> 3));
    return straight | broken;
}

/* This table bounds the number of distinct fours and candidate threes.
 * It deliberately counts even those ruined by an overline or a forbidden
 * continuation. The expensive recursive verifier handles ambiguous points. */
unsigned geometric_rule_bounds(unsigned own, unsigned blockers) {
    unsigned four[5], three[4];
    unsigned nf = 0, nt = 0;
    for (unsigned s = 0; s < 5; s++) {
        unsigned span = 31u << s, set = own & span;
        if ((span & blockers) || count_bits(set) != 4) continue;
        unsigned j = 0;
        while (j < nf && four[j] != set) j++;
        if (j == nf) four[nf++] = set;
    }
    unsigned occupied = own | blockers;
    for (unsigned s = 1; s <= 4; s++) {
        unsigned span = 15u << s, set = own & span;
        if ((span & blockers) || (occupied & ((1u << (s - 1)) | (1u << (s + 4)))) ||
            count_bits(set) != 3) continue;
        unsigned j = 0;
        while (j < nt && three[j] != set) j++;
        if (j == nt) three[nt++] = set;
    }
    return (nf << 5) | nt;
}

static void build_threat_table(void) {
    for (unsigned own = 0; own < 256; own++) {
        for (unsigned opp = 0; opp < 256; opp++) {
            if (own & opp) continue;
            unsigned stones = (own & 15u) | ((own & 240u) << 1);
            unsigned blockers = (opp & 15u) | ((opp & 240u) << 1);
            uint32_t result = 0;
            for (unsigned s = 0; s < 5; s++) {
                if ((blockers >> s) & 31u) continue;
                unsigned count = count_bits((stones >> s) & 31u);
                if (count > 0) result += 1u << ((count - 1) * 5);
            }
            unsigned placed = stones | 16u;
            rule_bounds[own][opp] = (uint16_t)geometric_rule_bounds(placed, blockers);
            unsigned empty = 511u ^ (placed | blockers);
            if (open_three_starts(placed, empty) & 15u) result |= 1u << 20;
            if (result & (31u << 10)) result |= 1u << 23;
            threat_table[own][opp] = result;
        }
    }
}

static int vcf_search(Pos *p, int side, int depth, int *winmove);

/* SplitMix64 mixing formula by Sebastiano Vigna, public domain (CC0).
 * https://github.com/svaarala/duktape/blob/master/misc/splitmix64.c */
static uint64_t splitmix64(uint64_t *s) {
    uint64_t z = (*s += 0x9e3779b97f4a7c15ULL);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
    return z ^ (z >> 31);
}

static void build_lines(void) {
    E.nlines = 0;
    for (int i = 0; i < BOARD_CELLS; i++) {
        for (int d = 0; d < 4; d++) {
            E.line_id[i][d] = -1;
            E.line_pos[i][d] = -1;
        }
    }
    for (int d = 0; d < 4; d++) {
        int dr = DIR_DR[d], dc = DIR_DC[d];
        for (int r = 0; r < BOARD_N; r++) {
            for (int c = 0; c < BOARD_N; c++) {
                if (in_board(r - dr, c - dc)) continue;
                int len = 0;
                int rr = r, cc = c;
                while (in_board(rr, cc)) {
                    len++;
                    rr += dr;
                    cc += dc;
                }
                if (len < 5) continue;
                if (E.nlines >= MAX_LINES) return;
                int lid = E.nlines++;
                E.lines[lid].len = len;
                rr = r;
                cc = c;
                for (int k = 0; k < len; k++) {
                    int idx = cell_of(rr, cc);
                    E.lines[lid].cells[k] = (uint8_t)idx;
                    E.line_id[idx][d] = (int8_t)lid;
                    E.line_pos[idx][d] = (int8_t)k;
                    unsigned aligned = (((1u << len) - 1u) << 4) >> k;
                    E.line_edge[idx][d] = (uint8_t)omit_center(~aligned);
                    rr += dr;
                    cc += dc;
                }
            }
        }
    }
}

void engine_init(void) {
    if (g_inited) return;
    build_lines();
    build_threat_table();
    uint64_t seed = 0x1234abcd5678ef90ULL;
    for (int color = 1; color <= 2; color++) {
        for (int i = 0; i < BOARD_CELLS; i++) {
            E.zob[color][i] = splitmix64(&seed);
        }
    }
    E.side_key = splitmix64(&seed);
    for (int r = 0; r < BOARD_N; r++) {
        for (int c = 0; c < BOARD_N; c++) {
            int idx = cell_of(r, c);
            int count = 0;
            for (int rr = r - 2; rr <= r + 2; rr++) {
                for (int cc = c - 2; cc <= c + 2; cc++) {
                    if (in_board(rr, cc)) E.neighbors[idx][count++] = (uint8_t)cell_of(rr, cc);
                }
            }
            E.neighbor_count[idx] = (uint8_t)count;
            int dist = abs(r - 7);
            int d2 = abs(c - 7);
            if (d2 > dist) dist = d2;
            E.center_w[idx] = 14 - dist;
        }
    }
    memset(TT, 0, sizeof(TT));
    for (int i = 0; i < MAX_PLY; i++) {
        E.killer[i][0] = -1;
        E.killer[i][1] = -1;
    }
    g_inited = 1;
}

void engine_shutdown(void) { g_inited = 0; }

static const int WSCORE[6] = {0, 10, 400, 8000, 100000, 10000000};
static const uint8_t WINDOW_POP[32] = {
    0, 1, 1, 2, 1, 2, 2, 3, 1, 2, 2, 3, 2, 3, 3, 4,
    1, 2, 2, 3, 2, 3, 3, 4, 2, 3, 3, 4, 3, 4, 4, 5
};

static void winpt(Pos *p, int color, int cell, int delta) {
    int v = p->wp[color][cell];
    assert(delta > 0 || v > 0);
    if (v == 0 && delta > 0) {
        p->winning_points[color][cell / 64] |= UINT64_C(1) << (cell % 64);
        p->wp_cells[color]++;
    } else if (v == 1 && delta < 0) {
        p->winning_points[color][cell / 64] &= ~(UINT64_C(1) << (cell % 64));
        p->wp_cells[color]--;
    }
    p->wp[color][cell] = (uint8_t)(v + delta);
}

static void four_source(Pos *p, int color, int point, int delta) {
    int count = p->four_sources[color][point];
    assert(delta > 0 || count > 0);
    uint64_t mask = UINT64_C(1) << (point % 64);
    if (count == 0) p->four_points[color][point / 64] |= mask;
    if (count + delta == 0) p->four_points[color][point / 64] &= ~mask;
    p->four_sources[color][point] = (uint8_t)(count + delta);
}

static void window_apply(Pos *p, int lid, int s, int sign) {
    unsigned black = (p->lm[BLACK][lid] >> s) & 31u;
    unsigned white = (p->lm[WHITE][lid] >> s) & 31u;
    if (!!black == !!white) return; /* A mixed or empty window contributes nothing. */
    int color = black ? BLACK : WHITE;
    unsigned own = black | white;
    int cnt = WINDOW_POP[own];
    int value = WSCORE[cnt];
    p->score[color] += sign * value;
    if (cnt == 4) {
        p->four_wins[color] += sign;
        if (color == BLACK) {
            unsigned mask = p->lm[BLACK][lid];
            int len = E.lines[lid].len;
            if ((s > 0 && ((mask >> (s - 1)) & 1u)) ||
                (s + 5 < len && ((mask >> (s + 5)) & 1u))) return;
        }
        int z = first_bit(31u ^ own);
        int cell = E.lines[lid].cells[s + z];
        winpt(p, color, cell, sign);
    } else if (cnt == 3) {
        p->three_wins[color] += sign;
        unsigned empty = 31u ^ own;
        int first = first_bit(empty);
        int second = first_bit(empty & (empty - 1));
        four_source(p, color, E.lines[lid].cells[s + first], sign);
        four_source(p, color, E.lines[lid].cells[s + second], sign);
    }
}

/* Outside a five-cell span, a placement can affect only black's exact-five
 * completion, so no positional score or white count needs updating. */
static void apply_outside_wp(Pos *p, int lid, int start, int sign) {
    unsigned row = p->lm[BLACK][lid];
    unsigned own = (row >> start) & 31u;
    if (WINDOW_POP[own] != 4 || ((p->lm[WHITE][lid] >> start) & 31u)) return;
    if ((start > 0 && ((row >> (start - 1)) & 1u)) ||
        (start + 5 < E.lines[lid].len && ((row >> (start + 5)) & 1u))) return;
    int z = first_bit(31u ^ own);
    winpt(p, BLACK, E.lines[lid].cells[start + z], sign);
}

/* Count each open three once per line. Straight threes need at least one
 * extra empty space beyond their two ends. Broken threes fill their gap. */
static void update_around(Pos *p, int idx, int color, int sign) {
    for (int d = 0; d < 4; d++) {
        int lid = E.line_id[idx][d];
        if (lid < 0) continue;
        int pos = E.line_pos[idx][d];
        int len = E.lines[lid].len;
        if (E.cfg.shape_eval && len >= 6) {
            unsigned black = p->lm[BLACK][lid], white = p->lm[WHITE][lid];
            unsigned empty = ((1u << len) - 1) ^ (black | white);
            p->open_threes[BLACK] += sign * count_bits(open_three_starts(black, empty));
            p->open_threes[WHITE] += sign * count_bits(open_three_starts(white, empty));
        }
        int lo = pos - 4;
        int hi = pos;
        if (color == BLACK) {
            if (pos >= 5) apply_outside_wp(p, lid, pos - 5, sign);
            if (pos + 6 <= len) apply_outside_wp(p, lid, pos + 1, sign);
        }
        if (lo < 0) lo = 0;
        if (hi > len - 5) hi = len - 5;
        for (int s = lo; s <= hi; s++) {
            window_apply(p, lid, s, sign);
        }
    }
}

/* The same path handles make and unmake so all affected caches stay in sync. */
static inline void change_stone(Pos *p, int idx, int color, int delta) {
    update_around(p, idx, color, -1);
    for (int d = 0; d < 4; d++) {
        int lid = E.line_id[idx][d];
        if (lid >= 0) {
            int pos = E.line_pos[idx][d];
            p->lm[color][lid] ^= (uint16_t)(1u << pos);
        }
    }
    p->b[idx] = delta > 0 ? (int8_t)color : EMPTY;
    update_around(p, idx, color, +1);
    for (int i = 0; i < E.neighbor_count[idx]; i++) {
        int near = E.neighbors[idx][i];
        p->near[near] += delta;
    }
    p->center[color] += delta * E.center_w[idx];
    p->stones += delta;
    p->hash ^= E.zob[color][idx] ^ E.side_key;
    p->turn = delta > 0 ? 3 - color : color;
}

static void pos_make(Pos *p, int idx, int color) { change_stone(p, idx, color, 1); }
static void pos_unmake(Pos *p, int idx, int color) { change_stone(p, idx, color, -1); }

static void pos_from_board(Pos *p, const int8_t *board, int turn) {
    memset(p, 0, sizeof(*p));
    for (int i = 0; i < BOARD_CELLS; i++) {
        int v = board[i];
        if (v == BLACK || v == WHITE) pos_make(p, i, v);
    }
    if ((p->stones & 1) != (turn == WHITE)) p->hash ^= E.side_key;
    p->turn = turn;
}

static int find_wp(const Pos *p, int color) {
    for (int word = 0; word < POINT_WORDS; word++) {
        uint64_t mask = p->winning_points[color][word];
        if (mask) return word * 64 + first_bit(mask);
    }
    return -1;
}

static int mate_from_tt(int value, int ply) {
    if (value > SEARCH_WIN_THRESHOLD) return value - ply;
    if (value < -SEARCH_WIN_THRESHOLD) return value + ply;
    return value;
}

static int eval_pos(const Pos *p, int side) {
    int opp = 3 - side;
    int w = E.cfg.def_weight;
    int s = p->score[side] - (w == 100 ? p->score[opp] : (int)((long long)p->score[opp] * w / 100));
    int fs = p->four_wins[side], fo = p->four_wins[opp];
    int ts = p->three_wins[side], to = p->three_wins[opp];
    if (E.cfg.shape_eval) {
        int bs = p->score[BLACK] / 3 + 32000 * p->open_threes[BLACK];
        int ws = p->score[WHITE] / 3 + 32000 * p->open_threes[WHITE];
        if (p->open_threes[BLACK] >= 2) bs += 19000;
        if (p->open_threes[WHITE] >= 2) ws += 19000;
        s = side == WHITE ? ws - bs : bs - ws;
        ts = p->open_threes[side];
        to = p->open_threes[opp];
    }
    if (fs >= 2) s += 1500000;
    if (fo >= 2) s -= (2000000 * w) / 100;
    if (fs >= 1 && ts >= 1) s += 250000;
    if (fo >= 1 && to >= 1) s -= (300000 * w) / 100;
    if (!E.cfg.shape_eval) {
        if (ts >= 2) s += 40000;
        if (to >= 2) s -= (50000 * w) / 100;
    }
    s += (p->center[side] * 2) - (p->center[opp] * 2 * w) / 100;
    s += 100;
    if (s > SEARCH_WIN_THRESHOLD) s = SEARCH_WIN_THRESHOLD;
    if (s < -SEARCH_WIN_THRESHOLD) s = -SEARCH_WIN_THRESHOLD;
    return s;
}

/* Read both colors from each line once. Each counter occupies five bits. */
static void point_threats(const Pos *p, int idx, int color, uint32_t *attack, uint32_t *defense) {
    uint32_t own_threat = 0, opp_threat = 0;
    for (int d = 0; d < 4; d++) {
        int lid = E.line_id[idx][d];
        if (lid < 0) continue;
        unsigned pos = (unsigned)E.line_pos[idx][d];
        unsigned own = omit_center(((unsigned)p->lm[color][lid] << 4) >> pos);
        unsigned opp = omit_center(((unsigned)p->lm[3 - color][lid] << 4) >> pos);
        unsigned edge = E.line_edge[idx][d];
        own_threat += threat_table[own][opp | edge];
        opp_threat += threat_table[opp][own | edge];
    }
    *attack = own_threat;
    *defense = opp_threat;
}

static int is_legal_cand(Pos *p, const Cand *c, int side) {
    int idx = c->idx;
    if (p->b[idx] != EMPTY) return 0;
    if (side == WHITE) return 1;
    if (c->f5 == 0 && c->f4 < 2 && c->f3 < 2) return 1;
    if (E.cfg.fast_rules && c->f5 == 0) {
        unsigned count = 0;
        for (int d = 0; d < 4; d++) {
            int lid = E.line_id[idx][d];
            if (lid < 0) continue;
            unsigned pos = (unsigned)E.line_pos[idx][d];
            unsigned own = omit_center(((unsigned)p->lm[BLACK][lid] << 4) >> pos);
            unsigned opp = omit_center(((unsigned)p->lm[WHITE][lid] << 4) >> pos);
            count += rule_bounds[own][opp | E.line_edge[idx][d]];
        }
        if ((count >> 5) < 2 && (count & 31u) < 2) return 1;
    }
    return !is_forbidden_black_inplace(p->b, row_of(idx), col_of(idx));
}

static void score_candidate(Pos *p, int idx, int side, int ply, int ttmove, Cand *c) {
    uint32_t ours, theirs;
    point_threats(p, idx, side, &ours, &theirs);
    int f4 = (ours >> 10) & 31u, f3 = (ours >> 5) & 31u, f5 = (ours >> 15) & 31u;
    int s = 0;
    if (idx == ttmove) s += 100000000;
    if (ply >= 0 && ply < MAX_PLY) {
#if CONTEXT_ORDER
        if (idx == E.killer[ply][0]) s += 2800;
        else if (idx == E.killer[ply][1]) s += 1800;
        if (ply > 0 && idx == E.counter_move[side][E.variation[ply - 1]]) s += 3200;
#else
        if (idx == E.killer[ply][0]) s += 4000000;
        else if (idx == E.killer[ply][1]) s += 3000000;
#endif
    }
    long long attack = (long long)f5 * 40000000 + (long long)f4 * 120000 +
                       (long long)f3 * 9000 + (ours & 31u) * 350;
    long long defense = (long long)((theirs >> 15) & 31u) * 35000000 +
                        ((theirs >> 10) & 31u) * 110000 + ((theirs >> 5) & 31u) * 8000 +
                        (theirs & 31u) * 300;
    int tactical = f5 || f4 || f3;
    if (E.cfg.pattern_order) {
        int a3 = (ours >> 20) & 7u, a4 = (ours >> 23) & 7u;
        int d3 = (theirs >> 20) & 7u, d4 = (theirs >> 23) & 7u;
        attack += a3 * 32000 + (a3 && a4 ? 500000 : 0) + (a3 >= 2 ? 230000 : 0);
        defense += d3 * 38000 + (d3 && d4 ? 570000 : 0) + (d3 >= 2 ? 210000 : 0);
        tactical = f4 || f5 || a3 || d3 || d4;
        /* White need not spend moves on geometrically strong but illegal black
         * points. Full forbidden checks here are limited to the root. */
        if (!ply && side == WHITE && (d3 + d4 >= 2 || ((theirs >> 15) & 31u)) &&
            is_forbidden_black_inplace(p->b, row_of(idx), col_of(idx))) defense /= 8;
    }
    int pct = E.cfg.def_order_pct;
    long long total = s + attack + (pct == 100 ? defense : defense * pct / 100) +
                      E.histh[side][idx] / 16;
    if (total > 1900000000LL) total = 1900000000LL;
    if (total < -1900000000LL) total = -1900000000LL;
    c->idx = idx;
    c->score = (int)total;
    c->f4 = f4;
    c->f3 = f3;
    c->f5 = f5;
    c->tactical = tactical;
    c->critical = f5 || f4 || ((ours >> 20) & 7u) || ((theirs >> 10) & 31u) ||
                  ((theirs >> 20) & 7u);
}

static void sort_cands(Cand *c, int n) {
    for (int i = 1; i < n; i++) {
        Cand key = c[i];
        int j = i - 1;
        while (j >= 0 && c[j].score < key.score) {
            c[j + 1] = c[j];
            j--;
        }
        c[j + 1] = key;
    }
}

/* Internal nodes often stop after just a few candidates. A heap generates the
 * same order as the stable sort without sorting moves that are never visited. */
static int ranks_before(Cand a, Cand b) {
    return a.score > b.score || (a.score == b.score && a.idx < b.idx);
}

static void sift_candidate(Cand *heap, int n, int i) {
    Cand item = heap[i];
    for (int child = 2 * i + 1; child < n; child = 2 * i + 1) {
        if (child + 1 < n && ranks_before(heap[child + 1], heap[child])) child++;
        if (!ranks_before(heap[child], item)) break;
        heap[i] = heap[child];
        i = child;
    }
    heap[i] = item;
}

static int candidate_heap(Pos *p, int side, int ply, int ttmove, Cand *out) {
    int n = 0;
    if (p->stones == 0) {
        out[0].idx = cell_of(7, 7);
        out[0].score = 0;
        out[0].f4 = out[0].f3 = out[0].f5 = 0;
        out[0].tactical = 0;
        out[0].critical = 0;
        return 1;
    }
    for (int i = 0; i < BOARD_CELLS; i++) {
        if (p->b[i] != EMPTY) continue;
        if (p->near[i] == 0) continue;
        score_candidate(p, i, side, ply, ttmove, &out[n]);
        n++;
    }
    if (n == 0) {
        for (int i = 0; i < BOARD_CELLS; i++) {
            if (p->b[i] == EMPTY) {
                score_candidate(p, i, side, ply, ttmove, &out[0]);
                return 1;
            }
        }
    }
    for (int i = n / 2 - 1; i >= 0; i--) sift_candidate(out, n, i);
    return n;
}

static int gen_four_candidates(Pos *p, int side, int required, Cand *out) {
    int n = 0;
    if (required >= 0) {
        if (!p->four_sources[side][required]) return 0;
        score_candidate(p, required, side, 0, -1, out);
        return 1;
    }
    for (int word = 0; word < (BOARD_CELLS + 63) / 64; word++) {
        uint64_t remaining = p->four_points[side][word];
        while (remaining) {
            int point = word * 64 + first_bit(remaining);
            remaining &= remaining - 1;
            score_candidate(p, point, side, 0, -1, &out[n++]);
        }
    }
    sort_cands(out, n);
    return n;
}

static int negamax(Pos *p, int depth, int alpha, int beta, int ply) {
    if ((E.cfg.black_node_limit && E.nodes >= (uint64_t)E.cfg.black_node_limit) ||
        ((E.nodes & 127u) == 0 && now_ms() >= E.deadline)) {
        E.aborted = 1;
        return 0;
    }
    E.nodes++;
    if (ply >= MAX_PLY) return eval_pos(p, p->turn);
    int side = p->turn;
    int opp = 3 - side;
    int win_now = SEARCH_WIN - ply - 1;
    int lose_next = -(SEARCH_WIN - ply - 2);
    if (p->wp_cells[side] > 0) return win_now;
    if (p->wp_cells[opp] >= 2) return lose_next;
    /* The course scores a full-board draw as a win for white. */
    if (p->stones >= BOARD_CELLS) return side == WHITE ? SEARCH_WIN - ply : ply - SEARCH_WIN;
    if (p->wp_cells[opp] == 1) {
        int q = find_wp(p, opp);
        if (!is_legal_move(p->b, row_of(q), col_of(q), side)) return lose_next;
#if CONTEXT_ORDER
        E.variation[ply] = (int16_t)q;
#endif
        pos_make(p, q, side);
        int nd = depth > 0 ? depth - 1 : 0;
        int v = -negamax(p, nd, -beta, -alpha, ply + 1);
        pos_unmake(p, q, side);
        return v;
    }

    uint64_t key = p->hash ^ E.policy_key;
    TTEntry *te = &TT[key & TT_MASK];
    int ttmove = -1;
    if (te->key == key) {
        if (te->move != TT_NONE) ttmove = te->move;
        if (te->depth >= depth) {
            int v = te->value;
            v = mate_from_tt(v, ply);
            if (te->flag == TT_EXACT) return v;
            if (te->flag == TT_LOWER && v >= beta) return v;
            if (te->flag == TT_UPPER && v <= alpha) return v;
        }
    }

    if (depth <= 0) {
        /* Only probe volatile leaves. A two-four proof is cheap with the
         * incremental set, and a capped failure falls back to static eval. */
        if (p->three_wins[side] >= 2) {
            E.vcf_nodes = 0;
            E.vcf_limit = E.cfg.leaf_nodes ? (uint64_t)E.cfg.leaf_nodes : 12;
            int cap = E.cfg.leaf_nodes ? 5 : 2;
            if (vcf_search(p, side, cap, NULL)) return SEARCH_WIN - ply - 2 * cap - 1;
        }
        if (E.cfg.leaf_vcf && p->three_wins[side] > 0 && p->stones > 4) {
            E.vcf_nodes = 0;
            E.vcf_limit = 2500;
            if (vcf_search(p, side, E.cfg.vcf_depth, NULL)) return SEARCH_WIN - ply;
        }
        return eval_pos(p, side);
    }

    Cand cands[MAX_CANDS];
    int n = candidate_heap(p, side, ply, ttmove, cands);
    int limit = 0;
    if (E.cfg.width > 0) {
        limit = (depth >= E.cfg.deep_from) ? E.cfg.deep_width : E.cfg.width;
    }

    int alpha0 = alpha;
    int beta0 = beta;
    int best = -SEARCH_INF;
    int bestmove = -1;
    int legal = 0;
    while (n > 0) {
        if (limit > 0 && legal >= limit) break;
        Cand move = cands[0];
        if (--n > 0) {
            cands[0] = cands[n];
            sift_candidate(cands, n, 0);
        }
        Cand *c = &move;
        if (!is_legal_cand(p, c, side)) continue;
        legal++;
#if CONTEXT_ORDER
        E.variation[ply] = (int16_t)c->idx;
#endif
        pos_make(p, c->idx, side);
        int red = 0;
        if (E.cfg.lmr && legal >= 3 && depth >= 3 &&
            !(E.cfg.black_lmr ? c->critical : c->tactical))
            red = 1 + (E.cfg.black_lmr > 1 && depth >= 5 && legal >= 7);
        int v;
        if (legal == 1 || !E.cfg.pvs) {
            if (red) {
                v = -negamax(p, depth - 1 - red, -beta, -alpha, ply + 1);
                if (!E.aborted && v > alpha) {
                    v = -negamax(p, depth - 1, -beta, -alpha, ply + 1);
                }
            } else {
                v = -negamax(p, depth - 1, -beta, -alpha, ply + 1);
            }
        } else {
            int nd = depth - 1 - red;
            v = -negamax(p, nd, -alpha - 1, -alpha, ply + 1);
            if (!E.aborted && red && v > alpha) {
                v = -negamax(p, depth - 1, -beta, -alpha, ply + 1);
            } else if (!E.aborted && v > alpha && v < beta) {
                v = -negamax(p, depth - 1, -beta, -alpha, ply + 1);
            }
        }
        pos_unmake(p, c->idx, side);
        if (E.aborted) return 0;
        if (v > best) {
            best = v;
            bestmove = c->idx;
            if (v > alpha) {
                alpha = v;
                if (alpha >= beta) {
                    if (ply >= 0 && ply < MAX_PLY) {
                        E.killer[ply][1] = E.killer[ply][0];
                        E.killer[ply][0] = c->idx;
                    }
#if CONTEXT_ORDER
                    if (ply > 0) E.counter_move[side][E.variation[ply - 1]] = (int16_t)c->idx;
                    if (!c->critical) {
                        int h = E.histh[side][c->idx];
                        int bonus = depth * depth < 240 ? depth * depth : 240;
                        E.histh[side][c->idx] = h + bonus * (16000 - h) / 16000;
                    }
#else
                    int h = E.histh[side][c->idx] + depth * depth;
                    if (h > 1000000000) h >>= 1;
                    E.histh[side][c->idx] = h;
#endif
                    break;
                }
            }
        }
    }
    if (legal == 0) return 0;
    if (!E.aborted) {
        uint8_t flag;
        if (best <= alpha0) {
            flag = TT_UPPER;
        } else if (best >= beta0) {
            flag = TT_LOWER;
        } else {
            flag = TT_EXACT;
        }
        if (te->key != key || te->depth <= depth) {
            te->key = key;
            te->value = mate_from_tt(best, -ply);
            te->depth = (int16_t)depth;
            te->flag = flag;
            te->move = (uint8_t)(bestmove < 0 ? TT_NONE : bestmove);
        }
    }
    return best;
}

/* VCF: side makes only fours (moves that create a five threat). The opponent
 * must block the single five point or win immediately. Returns 1 on a proven
 * win, 0 on unknown/failure. */
static int vcf_search(Pos *p, int side, int depth, int *winmove) {
    if (E.vcf_nodes >= E.vcf_limit) return 0;
    if ((E.vcf_nodes & 15u) == 0 && now_ms() >= E.deadline) return 0;
    E.vcf_nodes++;
    if (p->turn != side) return 0;
    if (p->wp_cells[side] > 0) {
        if (winmove) *winmove = find_wp(p, side);
        return 1;
    }
    if (depth <= 0) return 0;
    Cand cands[MAX_CANDS];
    int opp_count = p->wp_cells[3 - side];
    if (opp_count >= 2) return 0;
    int required = opp_count == 1 ? find_wp(p, 3 - side) : -1;
    int n = gen_four_candidates(p, side, required, cands);
    for (int i = 0; i < n; i++) {
        if ((E.vcf_nodes >= E.vcf_limit || now_ms() >= E.deadline)) break;
        Cand *c = &cands[i];
        if (!is_legal_cand(p, c, side)) continue;
        int m = c->idx;
        pos_make(p, m, side);
        int opp = 3 - side;
        if (p->wp_cells[opp] > 0) {
            pos_unmake(p, m, side);
            continue;
        }
        int cnt = p->wp_cells[side];
        if (cnt >= 2) {
            if (winmove) *winmove = m;
            pos_unmake(p, m, side);
            return 1;
        }
        if (cnt == 1) {
            int q = find_wp(p, side);
            if (!is_legal_move(p->b, row_of(q), col_of(q), opp)) {
                if (winmove) *winmove = m;
                pos_unmake(p, m, side);
                return 1;
            }
            pos_make(p, q, opp);
            int oppwins = win_at(p->b, row_of(q), col_of(q), opp);
            if (oppwins) {
                pos_unmake(p, q, opp);
                pos_unmake(p, m, side);
                continue;
            }
            int child = vcf_search(p, side, depth - 1, NULL);
            pos_unmake(p, q, opp);
            pos_unmake(p, m, side);
            if (child) {
                if (winmove) *winmove = m;
                return 1;
            }
        } else {
            pos_unmake(p, m, side);
        }
    }
    return 0;
}

static int fallback_move(Pos *p, int side) {
    for (int i = 0; i < BOARD_CELLS; i++) {
        if (p->b[i] != EMPTY) continue;
        if (p->near[i] == 0) continue;
        if (is_legal_move(p->b, row_of(i), col_of(i), side)) return i;
    }
    for (int i = 0; i < BOARD_CELLS; i++) {
        if (p->b[i] == EMPTY && is_legal_move(p->b, row_of(i), col_of(i), side)) return i;
    }
    return -1;
}

/* Find short wins starting with a non-four. A candidate is accepted only if
 * every legal reply leaves an immediate win or a verified double-five threat.
 * The continuations found before the defender moves are a search subset. */
static int prove_three_move_win(Pos *p, int side, const Cand *root, double deadline) {
    int opp = 3 - side;
    int continuations[BOARD_CELLS];
    int count = 0;
    pos_make(p, root->idx, side);
    if (p->wp_cells[side] || p->wp_cells[opp]) goto unproven;

    Cand fours[MAX_CANDS];
    int n = gen_four_candidates(p, side, -1, fours);
    for (int i = 0; i < n; i++) {
        if (fours[i].f4 < 2 || !is_legal_cand(p, &fours[i], side)) continue;
        int point = fours[i].idx;
        pos_make(p, point, side);
        if (p->wp_cells[side] >= 2) continuations[count++] = point;
        pos_unmake(p, point, side);
        p->turn = opp;
    }
    if (count < 2) goto unproven;

    /* Try immediate counterthreats and direct blocks first for early refutation. */
    Cand replies[MAX_CANDS];
    int nr = 0;
    for (int i = 0; i < BOARD_CELLS; i++) {
        if (p->b[i] == EMPTY) score_candidate(p, i, opp, 0, -1, &replies[nr++]);
    }
    sort_cands(replies, nr);
    for (int i = 0; i < nr; i++) {
        if ((i & 7) == 0 && now_ms() >= deadline) goto unproven;
        if (!is_legal_cand(p, &replies[i], opp)) continue;
        int reply = replies[i].idx;
        pos_make(p, reply, opp);
        int proven = p->wp_cells[side] > 0;
        for (int j = 0; j < count && !proven; j++) {
            int point = continuations[j];
            if (p->b[point] != EMPTY ||
                (side == BLACK && is_forbidden_black_inplace(p->b, row_of(point), col_of(point)))) {
                continue;
            }
            pos_make(p, point, side);
            proven = !p->wp_cells[opp] && p->wp_cells[side] >= 2;
            pos_unmake(p, point, side);
        }
        pos_unmake(p, reply, opp);
        if (!proven) goto unproven;
    }
    pos_unmake(p, root->idx, side);
    return 1;

unproven:
    pos_unmake(p, root->idx, side);
    return 0;
}

/* Start from a concrete opponent VCF after a hypothetical pass. On each
 * candidate play the actual move and rerun the proof with the real board.
 * Only proved losses are removed. A budget-limited probe is inconclusive. */
static int guard_root(Pos *p, Cand *cands, int n, int budget_ms, SearchStats *stats) {
    int side = p->turn, opp = 3 - side;
    if (p->three_wins[opp] == 0 || p->stones < 6) return n;
    double saved = E.deadline;
    double slice = now_ms() + budget_ms * 0.12;
    if (slice < saved) E.deadline = slice;
    p->turn = opp;
    p->hash ^= E.side_key;
    E.vcf_nodes = 0;
    E.vcf_limit = 8000;
    int threat = -1;
    vcf_search(p, opp, E.cfg.counter_depth, &threat);
    p->hash ^= E.side_key;
    p->turn = side;
    if (threat < 0) {
        E.deadline = saved;
        return n;
    }

    Cand kept[MAX_CANDS];
    int count = 0;
    for (int i = 0; i < n; i++) {
        Cand *c = &cands[i];
        if (!is_legal_cand(p, c, side)) continue;
        int refuted = 0;
        if (now_ms() < E.deadline) {
            pos_make(p, c->idx, side);
            E.vcf_nodes = 0;
            E.vcf_limit = (uint64_t)E.cfg.counter_nodes;
            refuted = vcf_search(p, opp, E.cfg.counter_depth, NULL);
            pos_unmake(p, c->idx, side);
        }
        if (refuted) stats->counter_dropped++;
        else kept[count++] = *c;
    }
    E.deadline = saved;
    if (count == 0) return n;
    memcpy(cands, kept, (size_t)count * sizeof(*cands));
    return count;
}

static int root_search(Pos *p, int budget_ms, SearchStats *stats) {
    int side = p->turn;
    int opp = 3 - side;
    stats->used_root_vcf = 0;
    stats->counter_dropped = 0;
    stats->fallback = 0;
    stats->move = -1;
    stats->score = 0;
    stats->depth = 0;
    if (p->stones == 0) {
        stats->move = cell_of(7, 7);
        stats->fallback = 1;
        return stats->move;
    }
    if (p->wp_cells[side] > 0) {
        int q = find_wp(p, side);
        if (q >= 0 && is_legal_move(p->b, row_of(q), col_of(q), side)) {
            stats->move = q;
            stats->score = SEARCH_WIN;
            return q;
        }
    }
    if (p->wp_cells[opp] >= 1) {
        int q = find_wp(p, opp);
        if (q >= 0 && is_legal_move(p->b, row_of(q), col_of(q), side)) {
            stats->move = q;
            stats->score = (p->wp_cells[opp] >= 2) ? -SEARCH_WIN : 0;
            return q;
        }
    }

    if (E.cfg.root_vcf && !(E.cfg.white_no_vcf && side == WHITE)) {
        E.vcf_nodes = 0;
        E.vcf_limit = E.cfg.root_vcf_nodes > 0 ? (uint64_t)E.cfg.root_vcf_nodes : 250000;
        double saved = E.deadline;
        int pct = E.cfg.root_vcf_pct > 0 ? E.cfg.root_vcf_pct : 30;
        if (pct > 80) pct = 80;
        double slice = now_ms() + (double)budget_ms * (double)pct / 100.0;
        if (slice > saved) slice = saved;
        E.deadline = slice;
        int wm = -1;
        int win = vcf_search(p, side, E.cfg.vcf_depth, &wm);
        E.deadline = saved;
        if (win && wm >= 0) {
            stats->move = wm;
            stats->score = SEARCH_WIN;
            stats->used_root_vcf = 1;
            return wm;
        }
    }

    int fallback = fallback_move(p, side);
    int best = fallback;
    int best_score = -SEARCH_INF;
    int best_depth = 0;

    Cand cands[MAX_CANDS];
    int nc = 0;
    for (int i = 0; i < BOARD_CELLS; i++) {
        if (p->b[i] != EMPTY || p->near[i] == 0) continue;
        score_candidate(p, i, side, 0, -1, &cands[nc]);
        nc++;
    }
    if (nc == 0 && fallback >= 0) {
        score_candidate(p, fallback, side, 0, -1, &cands[0]);
        nc = 1;
    }
    sort_cands(cands, nc);
    if (E.cfg.guard) nc = guard_root(p, cands, nc, budget_ms, stats);
    int root_limit = E.cfg.width > 0 ? E.cfg.width * 2 : 0;
    if (root_limit > 0 && nc > root_limit) nc = root_limit;

    if (E.cfg.root_vcf && p->stones >= 6 && fallback >= 0 && !p->wp_cells[opp]) {
        double deadline = now_ms() + (double)budget_ms * 0.05;
        if (deadline > E.deadline) deadline = E.deadline;
        for (int i = 0; i < nc && i < 12 && now_ms() < deadline; i++) {
            Cand *c = &cands[i];
            if (c->f3 < 2 || c->f4 || !is_legal_cand(p, c, side)) continue;
            if (prove_three_move_win(p, side, c, deadline)) {
                stats->move = c->idx;
                stats->score = SEARCH_WIN - 5;
                stats->short_proof = 1;
                return c->idx;
            }
        }
    }

    int last_score[MAX_CANDS];
    for (int i = 0; i < MAX_CANDS; i++) last_score[i] = -SEARCH_INF;

    double hard_deadline = E.deadline;
    if (E.cfg.root_check && !(E.cfg.white_no_vcf && side == WHITE)) {
        E.deadline -= (double)budget_ms * (E.cfg.guard == 2 ? 0.08 : 0.04);
    }
    for (int depth = 1; depth <= E.cfg.max_depth; depth++) {
        if (now_ms() >= E.deadline) break;
        if (depth > 1) {
            /* Order root moves by the previous iteration's scores. */
            for (int i = 1; i < nc; i++) {
                Cand key = cands[i];
                int ks = last_score[i];
                int j = i - 1;
                while (j >= 0 && last_score[j] < ks) {
                    cands[j + 1] = cands[j];
                    last_score[j + 1] = last_score[j];
                    j--;
                }
                cands[j + 1] = key;
                last_score[j + 1] = ks;
            }
        }
        int alpha = -SEARCH_INF;
        int beta = SEARCH_INF;
        int iter_best = -1;
        int iter_score = -SEARCH_INF;
        int searched = 0;
        int scores[MAX_CANDS];
        for (int i = 0; i < nc; i++) scores[i] = -SEARCH_INF;
        for (int i = 0; i < nc; i++) {
            Cand *c = &cands[i];
            if (!is_legal_cand(p, c, side)) continue;
#if CONTEXT_ORDER
            E.variation[0] = (int16_t)c->idx;
#endif
            pos_make(p, c->idx, side);
            int old_alpha = alpha;
            int v;
            if (!searched || !E.cfg.pvs) {
                v = -negamax(p, depth - 1, -beta, -alpha, 1);
            } else {
                v = -negamax(p, depth - 1, -alpha - 1, -alpha, 1);
                if (!E.aborted && v > alpha && v < beta) {
                    v = -negamax(p, depth - 1, -beta, -alpha, 1);
                }
            }
            pos_unmake(p, c->idx, side);
            if (E.aborted) break;
            searched++;
            scores[i] = v;
            if (E.cfg.root_trace)
                fprintf(stderr, "ROOTSCORE %d %d %d %s\n", depth, c->idx, v,
                        searched > 1 && v <= old_alpha ? "upper" : "value");
            if (v > iter_score) {
                iter_score = v;
                iter_best = c->idx;
            }
            if (v > alpha) alpha = v;
        }
        if (E.cfg.root_trace)
            fprintf(stderr, "ROOTDONE %d %d %d %d %llu\n", depth, searched, nc, E.aborted,
                    (unsigned long long)E.nodes);
        if (E.aborted) {
            if (E.cfg.partial_root && searched >= 2 && iter_best != best &&
                iter_score > -SEARCH_WIN_THRESHOLD) {
                best = iter_best;
                best_score = iter_score;
                best_depth = depth;
                memcpy(last_score, scores, (size_t)nc * sizeof(*scores));
            }
            break;
        }
        if (iter_best >= 0) {
            best = iter_best;
            best_score = iter_score;
            best_depth = depth;
        } else {
            break;
        }
        for (int i = 0; i < nc; i++) last_score[i] = scores[i];
    }
    E.deadline = hard_deadline;

    if (best_depth > 0) {
        /* The last completed iteration may have promoted a new first move. */
        for (int i = 1; i < nc; i++) {
            Cand candidate = cands[i];
            int score = last_score[i];
            int j = i;
            while (j > 0 && last_score[j - 1] < score) {
                cands[j] = cands[j - 1];
                last_score[j] = last_score[j - 1];
                j--;
            }
            cands[j] = candidate;
            last_score[j] = score;
        }
    }

    /* If the preferred line is losing to an actual black VCF, check lower
     * ranked alternatives in order until finding one without a proof. */
    if (E.cfg.guard == 2 && E.cfg.root_check && best_depth > 0 && best >= 0 &&
        best_score < SEARCH_WIN_THRESHOLD && p->three_wins[opp] > 0) {
        for (int i = 0; i < nc && now_ms() < E.deadline; i++) {
            Cand *c = &cands[i];
            if (!is_legal_cand(p, c, side)) continue;
            pos_make(p, c->idx, side);
            E.vcf_nodes = 0;
            E.vcf_limit = (uint64_t)E.cfg.counter_nodes;
            int refuted = vcf_search(p, opp, E.cfg.counter_depth, NULL);
            pos_unmake(p, c->idx, side);
            if (refuted) {
                stats->counter_dropped++;
            } else {
                if (now_ms() < E.deadline) {
                    best = c->idx;
                    best_score = last_score[i];
                }
                break;
            }
        }
    }

    /* Defensive counter-VCF check on the top root moves. */
    if (E.cfg.guard != 2 && E.cfg.root_check && !(E.cfg.white_no_vcf && side == WHITE) &&
        best_score < SEARCH_WIN_THRESHOLD &&
        best_score > -SEARCH_WIN_THRESHOLD && now_ms() < E.deadline) {
        int refuted[MAX_CANDS];
        for (int i = 0; i < nc; i++) refuted[i] = 0;
        for (int i = 0; i < nc && i < 3; i++) {
            if (now_ms() >= E.deadline) break;
            Cand *c = &cands[i];
            if (last_score[i] < best_score - 150000) break;
            if (!is_legal_cand(p, c, side)) continue;
            pos_make(p, c->idx, side);
            E.vcf_nodes = 0;
            E.vcf_limit = E.cfg.counter_nodes > 0 ? (uint64_t)E.cfg.counter_nodes : 4000;
            int wm = -1;
            int oppwin = vcf_search(p, opp, E.cfg.counter_depth, &wm);
            pos_unmake(p, c->idx, side);
            if (oppwin) {
                refuted[i] = 1;
                stats->counter_dropped++;
            }
        }
        int top_refuted = 0;
        for (int i = 0; i < nc && i < 3; i++) top_refuted |= refuted[i];
        if (top_refuted) {
            int chosen = -1;
            int chosen_score = -SEARCH_INF;
            for (int i = 0; i < nc; i++) {
                if (refuted[i]) continue;
                if (!is_legal_cand(p, &cands[i], side)) continue;
                if (last_score[i] > chosen_score) {
                    chosen_score = last_score[i];
                    chosen = cands[i].idx;
                }
            }
            if (chosen >= 0) {
                best = chosen;
                best_score = chosen_score;
            }
        }
    }

    if (best < 0) best = fallback;
    stats->move = best;
    stats->score = best_score;
    stats->depth = best_depth;
    stats->fallback = (best == fallback && best_score == -SEARCH_INF) ? 1 : 0;
    return best;
}

/* A bound computed under one set of search rules cannot stand in for a
 * bound computed under another, even if the same board recurs. */
static uint64_t search_policy_key(const EngineConfig *c) {
    const int options[] = {c->pvs, c->lmr, c->width, c->deep_width, c->deep_from,
                           c->leaf_vcf, c->vcf_depth, c->leaf_nodes, c->def_weight,
                           c->def_order_pct, c->shape_eval, c->pattern_order, c->black_lmr};
    uint64_t key = UINT64_C(14695981039346656037);
    for (size_t i = 0; i < sizeof(options) / sizeof(*options); i++)
        key = (key ^ (unsigned)options[i]) * UINT64_C(1099511628211);
    return key;
}

#if defined(COLOR_SPLIT) && COLOR_SPLIT
int black_choose_move(const int8_t *board, int side, int ms, const EngineConfig *cfg,
                      SearchStats *stats);
#endif

int engine_choose_move(const int8_t *board, int color, int budget_ms,
                       const EngineConfig *cfg, SearchStats *stats) {
    if (cfg->independent) {
        SearchStats local = {0};
        if (!stats) stats = &local;
        else memset(stats, 0, sizeof(*stats));
#if defined(COLOR_SPLIT) && COLOR_SPLIT
        if (color == BLACK) return black_choose_move(board, color, budget_ms, cfg, stats);
#endif
        return white_choose_move(board, color, budget_ms, cfg, stats);
    }
    engine_init();
    E.cfg = *cfg;
    if (E.cfg.def_weight < 50) E.cfg.def_weight = 50;
    if (E.cfg.def_weight > 200) E.cfg.def_weight = 200;
    if (E.cfg.def_order_pct < 10) E.cfg.def_order_pct = 10;
    if (E.cfg.def_order_pct > 300) E.cfg.def_order_pct = 300;
    E.policy_key = search_policy_key(&E.cfg);
    memset(E.killer, 0xff, sizeof(E.killer));
#if CONTEXT_ORDER
    memset(E.counter_move, 0xff, sizeof(E.counter_move));
    memset(E.histh, 0, sizeof(E.histh));
#endif
    E.nodes = 0;
    E.aborted = 0;
    E.vcf_nodes = 0;
    E.vcf_limit = 0;
    double t0 = now_ms();
    int safety = cfg->safety_ms;
    if (budget_ms < 200) safety = 10;
    if (safety < 1) safety = 1;
    E.deadline = t0 + (double)(budget_ms > safety ? budget_ms - safety : budget_ms / 2);
    Pos pos;
    pos_from_board(&pos, board, color);
    SearchStats local;
    if (!stats) stats = &local;
    memset(stats, 0, sizeof(*stats));
    int mv = root_search(&pos, budget_ms, stats);
    stats->elapsed_ms = now_ms() - t0;
    stats->nodes = (long long)E.nodes;
    return mv;
}

int engine_is_legal(const int8_t *board, int r, int c, int color) {
    return is_legal_move(board, r, c, color);
}

enum { PVS = 1, ROOT_VCF = 2, LEAF_VCF = 4, ROOT_CHECK = 8, LMR = 16, WHITE_NO_VCF = 32 };

/* Compact catalog of runtime presets, all sharing the same KQ search core. */
static const struct {
    const char *key, *name;
    int width, deep_width, deep_from;
    int max_depth, vcf_depth, counter_depth, safety_ms;
    unsigned flags;
} presets[] = {
    {"competition", "Competition", 16, 12, 4, 64, 10, 10, 40, PVS | ROOT_VCF | ROOT_CHECK | LMR},
    {"g0", "G0",                  12,  8, 5,  1, 10,  8, 20, 0},
    {"g1", "G1",                  30, 22, 5, 64, 10,  8, 40, 0},
    {"a", "A",                    30, 22, 4, 64, 10,  8, 40, PVS},
    {"b", "B",                    26, 18, 5, 64, 12,  8, 40, PVS | ROOT_VCF | LEAF_VCF},
    {"c", "C",                    28, 20, 5, 64, 10, 10, 40, PVS | ROOT_VCF | ROOT_CHECK},
    {"c2", "C2",                  28, 20, 5, 64, 10, 10, 80, PVS | ROOT_VCF | ROOT_CHECK | LMR},
    {"c3", "C3",                  28, 20, 5, 64, 10, 10, 40, PVS | ROOT_VCF | ROOT_CHECK | WHITE_NO_VCF},
    {"fused", "FUSED",            26, 18, 5, 64, 12, 10, 40, PVS | ROOT_VCF | LEAF_VCF | ROOT_CHECK},
};

int config_by_name(const char *name, EngineConfig *c) {
    int kq_black = name && strcmp(name, "kq-black") == 0;
    int kq_fast = name && strcmp(name, "kq-fast") == 0;
    int white = name && strcmp(name, "white") == 0;
    int white_new = name && strcmp(name, "white-new") == 0;
    int white_v2 = name && strcmp(name, "white-v2") == 0;
    if (kq_black || kq_fast || white || white_new || white_v2) name = "competition";
    for (size_t i = 0; i < sizeof(presets) / sizeof(presets[0]); i++) {
        if (name && strcmp(name, presets[i].key) != 0) continue;
        unsigned flags = presets[i].flags;
        *c = (EngineConfig){
            .name = presets[i].name,
            .pvs = !!(flags & PVS), .root_vcf = !!(flags & ROOT_VCF),
            .leaf_vcf = !!(flags & LEAF_VCF), .root_check = !!(flags & ROOT_CHECK),
            .lmr = !!(flags & LMR), .white_no_vcf = !!(flags & WHITE_NO_VCF),
            .width = presets[i].width, .deep_width = presets[i].deep_width,
            .deep_from = presets[i].deep_from, .max_depth = presets[i].max_depth,
            .vcf_depth = presets[i].vcf_depth, .counter_depth = presets[i].counter_depth,
            .safety_ms = presets[i].safety_ms, .counter_nodes = 4000,
            .root_vcf_pct = 30, .root_vcf_nodes = 250000, .def_weight = 100, .def_order_pct = 100,
            .white_pressure = 120, .white_width = 10, .white_quiet = 2,
            .white_defense = 100, .white_extend = 0, .white_guard = 0,
            .white_risk = 0, .white_leafvcf = 0,
        };
        if (kq_black) {
            c->name = "KQ-Black";
            c->partial_root = 1;
            c->leaf_nodes = 40;
        }
        if (kq_fast) {
            c->name = "KQ-Fast";
            c->fast_rules = 1;
        }
        if (white) {
            c->name = "White";
            c->guard = 2;
            c->def_order_pct = 135;
            c->counter_depth = 14;
            c->counter_nodes = 9000;
        }
        if (white_new) {
            c->name = "White-New";
            c->independent = 1;
        }
        if (white_v2) {
            /* Locked candidate from the 2026-12-02 experiments: independent
             * threat-map search, risk 150, continuous-four extension. */
            c->name = "White-V2";
            c->independent = 1;
            c->white_tactical = 2;
            c->white_risk = 150;
            c->white_extend = 1;
            c->white_defense = 100;
            c->white_guard = 0;
            c->white_leafvcf = 0;
        }
        return 1;
    }
    return 0;
}

static int pos_same(const Pos *a, const Pos *b) {
    if (a->turn != b->turn || a->stones != b->stones || a->hash != b->hash) return 0;
    if (memcmp(a->b, b->b, BOARD_CELLS) != 0) return 0;
    if (memcmp(a->lm, b->lm, sizeof(a->lm)) != 0) return 0;
    if (memcmp(a->wp, b->wp, sizeof(a->wp)) != 0) return 0;
    if (memcmp(a->wp_cells, b->wp_cells, sizeof(a->wp_cells)) != 0) return 0;
    if (memcmp(a->winning_points, b->winning_points, sizeof(a->winning_points)) != 0) return 0;
    if (memcmp(a->four_sources, b->four_sources, sizeof(a->four_sources)) != 0) return 0;
    if (memcmp(a->four_points, b->four_points, sizeof(a->four_points)) != 0) return 0;
    if (memcmp(a->score, b->score, sizeof(a->score)) != 0) return 0;
    if (memcmp(a->four_wins, b->four_wins, sizeof(a->four_wins)) != 0) return 0;
    if (memcmp(a->three_wins, b->three_wins, sizeof(a->three_wins)) != 0) return 0;
    if (memcmp(a->open_threes, b->open_threes, sizeof(a->open_threes)) != 0) return 0;
    if (memcmp(a->center, b->center, sizeof(a->center)) != 0) return 0;
    if (memcmp(a->near, b->near, BOARD_CELLS) != 0) return 0;
    return 1;
}

static int win_points_match(Pos *p) {
    for (int point = 0; point < BOARD_CELLS; point++) {
        if (p->b[point] != EMPTY) continue;
        for (int color = BLACK; color <= WHITE; color++) {
            p->b[point] = (int8_t)color;
            int wins = win_at(p->b, row_of(point), col_of(point), color);
            p->b[point] = EMPTY;
            if (wins != (p->wp[color][point] > 0)) return 0;
        }
    }
    return 1;
}

int engine_selfcheck(int trials) {
    engine_init();
    int saved_shape_eval = E.cfg.shape_eval;
    int saved_fast_rules = E.cfg.fast_rules;
    E.cfg.shape_eval = 1;
    E.cfg.fast_rules = 1;
    int fails = 0;
    unsigned state = 0x13572468u;
    for (int t = 0; t < trials; t++) {
        int8_t board[BOARD_CELLS];
        board_clear(board);
        int turn = BLACK;
        for (int ply = 0; ply < 45; ply++) {
            Pos a;
            pos_from_board(&a, board, turn);
            Pos a0 = a;
            int cand[BOARD_CELLS];
            int n = 0;
            for (int i = 0; i < BOARD_CELLS; i++) {
                if (board[i] != EMPTY) continue;
                int legal = is_legal_move(board, row_of(i), col_of(i), turn);
                if (turn == BLACK) {
                    Cand point;
                    score_candidate(&a, i, BLACK, 0, -1, &point);
                    if (is_legal_cand(&a, &point, BLACK) != legal) fails++;
                }
                if (legal) cand[n++] = i;
            }
            if (n == 0) break;
            state = state * 1103515245u + 12345u;
            int mv = cand[(state >> 16) % (unsigned)n];
            pos_make(&a, mv, turn);
            if (!win_points_match(&a)) fails++;
            board[mv] = (int8_t)turn;
            int nt = (turn == BLACK) ? WHITE : BLACK;
            Pos b;
            pos_from_board(&b, board, nt);
            if (!pos_same(&a, &b)) fails++;
            pos_unmake(&a, mv, turn);
            if (!pos_same(&a, &a0)) fails++;
            turn = nt;
            if (win_at(board, row_of(mv), col_of(mv), (turn == BLACK) ? WHITE : BLACK)) break;
        }
    }
    E.cfg.shape_eval = saved_shape_eval;
    E.cfg.fast_rules = saved_fast_rules;
    return fails;
}

#undef CONTEXT_ORDER
#undef MAX_CANDS
#undef MAX_LINES
#undef MAX_PLY
#undef POINT_WORDS
#undef TT_BITS
#undef TT_MASK
#undef TT_NONE
#undef TT_SIZE

/* ========== 04 Independent threat-map search ========== */


/* Local module integrated: search.h */


/* Local module integrated: platform.h */


#include <stdint.h>
#if defined(ROOT_ESCAPE) && ROOT_ESCAPE
#include <stdlib.h>
#endif
#include <stdio.h>
#include <string.h>

#ifndef WHITE_PEAK_TT
#define WHITE_PEAK_TT 0
#endif
#ifndef WHITE_PEAK_PVS
#define WHITE_PEAK_PVS 0
#endif
#ifndef WHITE_WIN_BITS
#define WHITE_WIN_BITS 1
#endif
#ifndef WHITE_INCREMENTAL_KEYS
#define WHITE_INCREMENTAL_KEYS 1
#endif
#ifndef WHITE_WORST_REPLY
#define WHITE_WORST_REPLY 0
#endif
#ifndef ROOT_ESCAPE
#define ROOT_ESCAPE 0
#endif
#ifndef STRATEGIC_SEARCH
#define STRATEGIC_SEARCH 0
#endif
#ifndef BLACK_PROOF
#define BLACK_PROOF 0
#endif
#ifndef RULE_VALUE
#define RULE_VALUE 0
#endif
#ifndef FAST_TRAVERSAL
#define FAST_TRAVERSAL 0
#endif
#ifndef PROTECTED_LMR
#define PROTECTED_LMR 0
#endif
#ifndef TURN_MEMORY
#define TURN_MEMORY 0
#endif
#ifndef LEAF_DEFENCE
#define LEAF_DEFENCE 0
#endif
#ifndef CROSS_SHAPES
#define CROSS_SHAPES 2
#endif
#ifndef TACTICAL_REUSE
#define TACTICAL_REUSE 0
#endif
#ifndef COMPACT_RAYS
#define COMPACT_RAYS 0
#endif
#ifndef ACTIVE_MASKS
#define ACTIVE_MASKS 1
#endif
#ifndef THREAT_HORIZON
#define THREAT_HORIZON 2
#endif

/* The white engine evaluates the best threats each empty point could create.
 * A placement changes only the points on its four lines, within five cells. */
enum { RADIUS = 5, WINDOW = 11, CENTER = 1 << RADIUS, MASK = (1 << WINDOW) - 1,
       PATTERNS = 177147, LINES = 88, MAX_BRANCH = 43, PROOF_STEPS = 10,
       CACHE_SIZE = 1 << 18, MAX_WPLY = 96,
       POINT_WORDS = (BOARD_CELLS + 63) / 64, TYPE_CODES = 9 * 9 * 9 * 9 };
enum { DEAD, ONE, TWO, ROOM_TWO, CLOSED_THREE, OPEN_THREE, FOUR, OPEN_FOUR, FIVE };
enum { QUIET, BUILD, DEVELOP, BLOCKED, OPEN3, DOUBLE3, FOUR1, FOUR3, FORK4, WIN1, TYPES };

typedef struct {
    uint8_t len;
    uint8_t cell[BOARD_N];
} Ray;

typedef struct {
    int8_t board[BOARD_CELLS];
    uint64_t packed[8];
#if COMPACT_RAYS || WHITE_INCREMENTAL_KEYS
    uint32_t ray_key[BOARD_CELLS][4];
#else
    uint16_t bits[3][LINES];
#endif
    uint16_t type_code[3][BOARD_CELLS];
    uint8_t category[3][BOARD_CELLS][4];
    uint8_t threat[3][BOARD_CELLS];
    int count[3][TYPES];
#if RULE_VALUE
    uint64_t black_checks[POINT_WORDS];
#endif
#if CROSS_SHAPES
    int cross_total[3];
#endif
#if WHITE_WIN_BITS
    uint64_t winning_points[3][POINT_WORDS];
#endif
#if ACTIVE_MASKS
    uint64_t active_points[POINT_WORDS];
    uint64_t four_candidates[3][POINT_WORDS];
#endif
    uint64_t hash;
    int occupied;
} WhitePosition;

typedef struct {
    uint64_t hash;
    int score;
    uint8_t depth, move, flag, epoch;
} Entry;

enum { RANK_FEATURES = TYPES * 2 + (WIN1 - DEVELOP + 1) * 2 + 1 };
#if defined(LEARNED_ROOT_ORDER) && LEARNED_ROOT_ORDER
#if LEARNED_ROOT_ORDER == 2

/* Local module integrated: root_order_weights_crown.h */

#else

/* Local module integrated: root_order_weights.h */

#endif
_Static_assert(RANK_FEATURES == 37, "root-order feature layout changed");
#endif

typedef struct { int point, order; } Ranked;

typedef struct {
    uint8_t moves[PROOF_STEPS];
    int length;
} FourLine;

static Ray rays[LINES];
static uint8_t ray_id[BOARD_CELLS][4], ray_offset[BOARD_CELLS][4];
#if COMPACT_RAYS
/* Number of patterns summed over the 36 possible distances to the ends. */
#define COMPACT_KEYS 132496
#define MAX_INFLUENCE (8 * RADIUS)
typedef struct {
    uint16_t weight;
    uint8_t point, axis;
} Influence;
static uint8_t packed_shapes[COMPACT_KEYS];
static uint16_t foul_bounds[COMPACT_KEYS];
static uint32_t lookup_base[BOARD_CELLS][4];
static uint8_t influence_count[BOARD_CELLS];
static Influence influences[BOARD_CELLS][MAX_INFLUENCE];
#else
static unsigned room_padding[BOARD_N + 1][BOARD_N];
static unsigned trits[1 << WINDOW];
#if WHITE_INCREMENTAL_KEYS
static unsigned ray_delta[WINDOW];
#endif
static uint8_t patterns[3][PATTERNS];
/* Low five bits count three sets, the next five count four sets.
 * A six containing the center uses the next bit. These are upper bounds,
 * so ambiguous placements still use the recursive rule engine. */
static uint16_t foul_bounds[PATTERNS];
#endif
static uint8_t combined_type[3][TYPE_CODES];
#if RULE_VALUE
static uint8_t ambiguity[TYPE_CODES];
#endif
#if CROSS_SHAPES
static uint16_t joint_value[TYPE_CODES];
#endif
static const int ray_place_value[4] = {1, 9, 81, 729};
static uint64_t zobrist[3][BOARD_CELLS], turn_key;
static Entry cache[CACHE_SIZE];
enum { TACTICAL_CACHE_SIZE = 1 << 15 };
static Entry tactical_cache[TACTICAL_CACHE_SIZE];
static int use_tactical_cache;
#if defined(RULE_CACHE) && RULE_CACHE
enum { LEGAL_CACHE_SIZE = 1 << 14 };
typedef struct {
    uint64_t position;
    uint8_t point, answer;
} LegalEntry;
static LegalEntry legal_cache[LEGAL_CACHE_SIZE];
#endif
static uint8_t tt_epoch;
#if TURN_MEMORY
static uint64_t search_domain;
static int persistent_hits;
#endif
#if LEAF_DEFENCE
static int leaf_defence_nodes;
#endif
#if WHITE_PEAK_TT
/* Two slots per bucket, same total bytes: favor retaining deeper exact
 * results while still saving the most recent result for the second slot. */
static int tt_priority(const Entry *e) {
    return 2 * (int)e->depth + (e->flag == 0);
}
#endif
static double deadline;
static uint64_t nodes;
/* Exact same-turn cache of forced-response subtree bounds. */
#define FORCE_SLOTS_BITS 13
typedef struct {
    uint64_t hash;
    uint64_t board[8];
    int value;
    unsigned char role, ply, valid, bound;
} ForcedSlot;
static ForcedSlot forced_table[1u << FORCE_SLOTS_BITS];
static int stop, pressure, quiet_depth, width, tactical;
static int defense_weight, extend_level, guard_level, risk_weight;
static int cover_level, replay_level, covered_defenses;
static int eval_level, shape_eval;
static int lmr_mode, quiet_pvs;
static int history_enabled;
#if STRATEGIC_SEARCH
static int strategic_root;
static int contested_development;
#endif
static uint16_t cutoff_history[3][BOARD_CELLS];
static int16_t cutoff_moves[MAX_WPLY][2];
static uint64_t node_limit;
static int proof_nodes, vcf_cap, proof_use_time;
static long leaf_budget;
static double proof_end;
static const int value[TYPES] = {0, 6, 34, 84, 380, 1000, 510, 1750, 3800, 10000};
#if defined(SHAPE_LOOKUP) && SHAPE_LOOKUP
static int shape_values[3][TYPES][BOARD_CELLS + 1];

static void init_shape_values(void) {
    for (int color = BLACK; color <= WHITE; ++color) {
        for (int type = BUILD; type <= FORK4; ++type) {
            int weight = value[type];
            if (type == DOUBLE3) weight += color == WHITE ? 340 : 120;
            if (type == FOUR3 || type == FORK4) weight += 260;
            for (int count = 1; count <= BOARD_CELLS; ++count) {
                int score = weight;
                if (count > 1) score += 2 * weight / 3;
                if (count > 2) score += (count - 2) * weight / 3;
                shape_values[color][type][count] = score;
            }
        }
    }
}
#endif
#if FAST_TRAVERSAL
static int quiet_order[TYPES][TYPES];
static uint8_t center_order[BOARD_CELLS];
static uint8_t bit_number[64];
static const uint64_t bit_cycle = UINT64_C(0x03f79d71b4cb0a89);

static inline int low_index(uint64_t bits) {
    uint64_t lowest = bits & (UINT64_C(0) - bits);
    return bit_number[(lowest * bit_cycle) >> 58];
}
#endif

static int classify_ray(unsigned own, unsigned other, int color) {
    own |= CENTER;
    unsigned free = MASK ^ (own | other);
    unsigned five_points = 0;
    int best = DEAD;
    for (int start = 1; start <= 5; start++) {
        unsigned segment = 31u << start;
        if (segment & other) continue;
        int stones = count_bits(segment & own);
        unsigned ends = (1u << (start - 1)) | (1u << (start + 5));
        if (color == BLACK && (stones >= 4) && (ends & own)) {
            if (best < CLOSED_THREE) best = CLOSED_THREE;
            continue;
        }
        if (stones == 5) return FIVE;
        if (stones == 4) five_points |= segment & free;
        if (stones > best) best = stones;
    }
    if (five_points) return (five_points & (five_points - 1)) ? OPEN_FOUR : FOUR;
    for (int start = 2; start <= 5; start++) {
        unsigned segment = 15u << start;
        unsigned ends = (1u << (start - 1)) | (1u << (start + 4));
        if ((free & ends) != ends || (other & segment)) continue;
        unsigned outside = (1u << (start - 2)) | (1u << (start + 5));
        if (color == BLACK && (own & outside)) continue;
        int stones = count_bits(segment & own);
        if (stones == 3) return OPEN_THREE;
        if (stones == 2 && best < ROOM_TWO) best = ROOM_TWO;
    }
    if (best == 3 && (own & (own - 1))) {
        /* ROOM_TWO can share the same numerical count as a closed three. */
        for (int start = 1; start <= 5; start++) {
            unsigned segment = 31u << start;
            if (!(segment & other) && count_bits(segment & own) >= 3)
                return CLOSED_THREE;
        }
    }
    return best == ONE ? DEAD : best;
}

static uint64_t hash_next(uint64_t *state) {
    uint64_t n = *state;
    n ^= n << 13;
    n ^= n >> 7;
    n ^= n << 17;
    return *state = n;
}

static int type_of(uint32_t code, int color);

#if COMPACT_RAYS
static void build_compact_rays(int ray_count) {
    int base[RADIUS + 1][RADIUS + 1];
    int powers[2 * RADIUS + 1] = {1};
    for (int i = 1; i <= 2 * RADIUS; ++i) powers[i] = 3 * powers[i - 1];
    int written = 0;
    for (int left = 0; left <= RADIUS; ++left) {
        for (int right = 0; right <= RADIUS; ++right) {
            int cells = left + right;
            base[left][right] = written;
            unsigned edge = MASK ^ (((2u << cells) - 1) << (RADIUS - left));
            for (int key = 0; key < powers[cells]; ++key) {
                unsigned black = 0, white = 0;
                int next = key;
                for (int i = -left; i <= right; ++i) {
                    if (!i) continue;
                    unsigned bit = 1u << (RADIUS + i);
                    int digit = next % 3;
                    next /= 3;
                    if (digit == BLACK) black |= bit;
                    if (digit == WHITE) white |= bit;
                }
                unsigned own = black | CENTER;
                unsigned bounds = geometric_rule_bounds((own >> 1) & 511u,
                                                          ((white | edge) >> 1) & 511u);
                for (int i = 0; i <= 5; ++i)
                    if ((own & (63u << i)) == (63u << i)) bounds |= 1024u;
                foul_bounds[written] = (uint16_t)bounds;
                int a = classify_ray(black, white | edge, BLACK);
                int b = classify_ray(white, black | edge, WHITE);
                packed_shapes[written++] = (uint8_t)(a | (b << 4));
            }
        }
    }
    for (int ray = 0; ray < ray_count; ++ray) {
        const Ray *r = &rays[ray];
        if (r->len < 5) continue;
        for (int k = 0; k < r->len; ++k) {
            int q = r->cell[k], axis = 0;
            while (ray_id[q][axis] != ray) ++axis;
            int left = k < RADIUS ? k : RADIUS;
            int right = r->len - k - 1;
            if (right > RADIUS) right = RADIUS;
            lookup_base[q][axis] = (uint32_t)base[left][right];
            for (int index = -left; index <= right; ++index) {
                if (!index) continue;
                int from = r->cell[k + index];
                int digit = left + index - (index > 0);
                influences[from][influence_count[from]++] =
                    (Influence){(uint16_t)powers[digit], (uint8_t)q, (uint8_t)axis};
            }
        }
    }
}
#endif

static void white_init(void) {
    static int initialized;
    if (initialized) return;
    initialized = 1;
#if defined(SHAPE_LOOKUP) && SHAPE_LOOKUP
    init_shape_values();
#endif
#if FAST_TRAVERSAL
    for (int i = 0; i < 64; ++i)
        bit_number[((UINT64_C(1) << i) * bit_cycle) >> 58] = (uint8_t)i;
    for (int q = 0; q < BOARD_CELLS; ++q) {
        int row = row_of(q) - 7, col = col_of(q) - 7;
        center_order[q] = (uint8_t)(28 - (row < 0 ? -row : row) - (col < 0 ? -col : col));
    }
#endif
#if !COMPACT_RAYS
    for (unsigned mask = 1, scale = 1; mask <= (1u << (WINDOW - 1)); mask *= 2, scale *= 3)
        for (unsigned i = mask; i < mask * 2; i++) trits[i] = trits[i - mask] + scale;
#if WHITE_INCREMENTAL_KEYS
    for (int i = 0; i < WINDOW; i++) ray_delta[i] = trits[1u << i];
#endif
    for (int key = 0; key < PATTERNS; key++) {
        unsigned stones[3] = {0};
        int num = key;
        for (int i = 0; i < WINDOW; i++, num /= 3) stones[num % 3] |= 1u << i;
        if (!(stones[0] & CENTER)) continue;
        unsigned own = stones[BLACK] | CENTER;
        unsigned g = geometric_rule_bounds((own >> 1) & 511u, (stones[WHITE] >> 1) & 511u);
        unsigned overline = 0;
        for (int i = 0; i <= 5; i++)
            if ((own & (63u << i)) == (63u << i)) overline = 1024u;
        foul_bounds[key] = (uint16_t)(overline | ((g >> 5) << 5) | (g & 31u));
        for (int color = BLACK; color <= WHITE; color++)
            patterns[color][key] = (uint8_t)classify_ray(stones[color], stones[3 - color], color);
    }
#endif
    int nrays = 0;
    for (int d = 0; d < 4; d++) {
        int dr = DIR_DR[d], dc = DIR_DC[d];
        for (int r = 0; r < BOARD_N; r++) for (int c = 0; c < BOARD_N; c++) {
            if (in_board(r - dr, c - dc)) continue;
            Ray *ray = &rays[nrays];
            for (int y = r, x = c; in_board(y, x); y += dr, x += dc) {
                int i = cell_of(y, x);
                ray_id[i][d] = (uint8_t)nrays;
                ray_offset[i][d] = ray->len;
                ray->cell[ray->len++] = (uint8_t)i;
            }
            nrays++;
        }
    }
#if COMPACT_RAYS
    build_compact_rays(nrays);
#else
    for (int len = 1; len <= BOARD_N; len++) for (int pos = 0; pos < len; pos++) {
        unsigned edge = MASK & ~((((1u << len) - 1) << RADIUS) >> pos);
        room_padding[len][pos] = trits[edge];
    }
#endif
    /* Each base-nine digit is one ray's category. Compose the four rays
     * once, then update a single digit whenever a placement affects a ray. */
    for (int key = 0; key < TYPE_CODES; key++) {
        uint32_t histogram = 0;
        int remaining = key;
        for (int d = 0; d < 4; d++, remaining /= 9)
            histogram += 1u << ((remaining % 9) * 3);
        for (int c = BLACK; c <= WHITE; c++)
            combined_type[c][key] = (uint8_t)type_of(histogram, c);
#if RULE_VALUE
        int open_threes = (histogram >> (3 * OPEN_THREE)) & 7u;
        int closed = (histogram >> (3 * CLOSED_THREE)) & 7u;
        int type = combined_type[BLACK][key];
        ambiguity[key] = (uint8_t)(type >= OPEN3 && type < WIN1 &&
                                   (open_threes >= 2 || (closed && type >= FOUR1)));
#endif
#if CROSS_SHAPES
        /* Two useful axes can keep a threat alive after a single block.
         * Each pair appears once, including two equal categories. */
        static const int potential[] = {0, 0, 4, 6, 8, 16, 9, 11, 0};
        int sum = 0, square = 0;
        for (int t = TWO; t <= OPEN_FOUR; ++t) {
            int amount = (histogram >> (3 * t)) & 7u;
            sum += amount * potential[t];
            square += amount * potential[t] * potential[t];
        }
        joint_value[key] = (uint16_t)((sum * sum - square) / 2);
#endif
    }
    uint64_t seed = UINT64_C(88901431758871);
    for (int c = BLACK; c <= WHITE; c++) for (int i = 0; i < BOARD_CELLS; i++)
        zobrist[c][i] = hash_next(&seed);
    turn_key = hash_next(&seed);
}

static int type_of(uint32_t code, int color) {
    int f3 = (code >> (3 * OPEN_THREE)) & 7u;
    int f4 = (code >> (3 * FOUR)) & 7u;
    int open4 = (code >> (3 * OPEN_FOUR)) & 7u;
    if (code >> (3 * FIVE)) return WIN1;
    if (color == BLACK && f4 + open4 > 1) return BLOCKED;
    if (open4 || f4 >= 2) return FORK4;
    if (f4 && f3) return FOUR3;
    if (f4) return FOUR1;
    if (f3 >= 2 && color == WHITE) return DOUBLE3;
    if (f3) return OPEN3;
    if (code >> (3 * CLOSED_THREE)) return BLOCKED;
    int twos = (code >> (3 * TWO)) & 7u;
    if ((code >> (3 * ROOM_TWO)) || twos >= 2) return DEVELOP;
    return twos ? BUILD : QUIET;
}

#if WHITE_WIN_BITS
static inline void toggle_win(WhitePosition *p, int side, int point) {
    p->winning_points[side][point / 64] ^= UINT64_C(1) << (point % 64);
}
#endif

#if ACTIVE_MASKS
static inline void update_active(WhitePosition *p, int point, int empty) {
    const uint64_t bit = UINT64_C(1) << (point & 63);
    const int word = point / 64;
    const int black = p->threat[BLACK][point], white = p->threat[WHITE][point];
#if FAST_TRAVERSAL
    p->active_points[word] = (p->active_points[word] & ~bit) |
                             (empty && (black || white) ? bit : 0);
    p->four_candidates[BLACK][word] = (p->four_candidates[BLACK][word] & ~bit) |
                                       (empty && black >= FOUR1 ? bit : 0);
    p->four_candidates[WHITE][word] = (p->four_candidates[WHITE][word] & ~bit) |
                                       (empty && white >= FOUR1 ? bit : 0);
#else
    p->active_points[word] &= ~bit;
    p->four_candidates[BLACK][word] &= ~bit;
    p->four_candidates[WHITE][word] &= ~bit;
    if (!empty) return;
    if (black || white) p->active_points[word] |= bit;
    if (black >= FOUR1) p->four_candidates[BLACK][word] |= bit;
    if (white >= FOUR1) p->four_candidates[WHITE][word] |= bit;
#endif
}

static inline int next_point(const uint64_t *mask, int start) {
    int word = start / 64;
    if (word >= POINT_WORDS) return BOARD_CELLS;
    uint64_t set = mask[word] & (UINT64_MAX << (start & 63));
    while (!set && ++word < POINT_WORDS) set = mask[word];
#if FAST_TRAVERSAL
    return set ? word * 64 + low_index(set) : BOARD_CELLS;
#else
    return set ? word * 64 + first_bit(set) : BOARD_CELLS;
#endif
}
#endif

#if RULE_VALUE
static inline void update_rule_check(WhitePosition *p, int point, int empty) {
    uint64_t bit = UINT64_C(1) << (point & 63);
    int word = point / 64;
    p->black_checks[word] = (p->black_checks[word] & ~bit) |
                             (empty && ambiguity[p->type_code[BLACK][point]] ? bit : 0);
}
#endif

static inline void refresh(WhitePosition *p, int a, int dir, unsigned key,
                    unsigned padding) {
#if COMPACT_RAYS
    (void)padding;
    uint8_t packed = packed_shapes[key];
#else
    unsigned keys[3] = {0, key + 2 * padding, key + padding};
#endif
#if ACTIVE_MASKS
    int changed = 0;
#endif
    for (int c = BLACK; c <= WHITE; c++) {
#if COMPACT_RAYS
        int next = (packed >> (4 * (c - 1))) & 15;
#else
        int next = patterns[c][keys[c]];
#endif
        int was = p->category[c][a][dir];
        if (next == was) continue;
        p->category[c][a][dir] = (uint8_t)next;
        int old_code = p->type_code[c][a];
        int code = old_code + (next - was) * ray_place_value[dir];
#if CROSS_SHAPES
        p->cross_total[c] += (int)joint_value[code] - (int)joint_value[old_code];
#endif
        p->type_code[c][a] = (uint16_t)code;
#if RULE_VALUE
        if (c == BLACK && ambiguity[code] != ambiguity[old_code]) update_rule_check(p, a, 1);
#endif
        int type = combined_type[c][code];
        int previous = p->threat[c][a];
        if (type != previous) {
#if ACTIVE_MASKS
            changed = 1;
#endif
#if WHITE_WIN_BITS
            if (type == WIN1 || previous == WIN1) toggle_win(p, c, a);
#endif
            p->count[c][previous]--;
            p->threat[c][a] = (uint8_t)type;
            p->count[c][type]++;
        }
    }
#if ACTIVE_MASKS
    if (changed) update_active(p, a, 1);
#endif
}

static void set_stone(WhitePosition *p, int point, int color, int place) {
    p->board[point] = place ? (int8_t)color : EMPTY;
    const unsigned shift = ((unsigned)point & 31u) << 1;
    if (place) p->packed[(unsigned)point >> 5] |= (uint64_t)color << shift;
    else p->packed[(unsigned)point >> 5] &= ~(UINT64_C(3) << shift);
    p->occupied += place ? 1 : -1;
    p->hash ^= zobrist[color][point];
#if RULE_VALUE
    update_rule_check(p, point, !place);
#endif
#if ACTIVE_MASKS
    update_active(p, point, !place);
#endif
    for (int c = BLACK; c <= WHITE; c++) {
        int type = p->threat[c][point];
        p->count[c][type] += place ? -1 : 1;
#if CROSS_SHAPES
        int joint = joint_value[p->type_code[c][point]];
        p->cross_total[c] += place ? -joint : joint;
#endif
#if WHITE_WIN_BITS
        if (type == WIN1) toggle_win(p, c, point);
#endif
    }
#if COMPACT_RAYS
    int delta = place ? color : -color;
    const Influence *list = influences[point];
    for (int i = 0; i < influence_count[point]; ++i) {
        const Influence change = list[i];
        int q = change.point, axis = change.axis;
        if (p->board[q]) continue;
        unsigned key = (p->ray_key[q][axis] += delta * change.weight);
        refresh(p, q, axis, key, 0);
    }
#else
    for (int d = 0; d < 4; d++) {
        int id = ray_id[point][d], off = ray_offset[point][d];
        const Ray *r = &rays[id];
        if (r->len < 5) continue;
        int lo = off > RADIUS ? off - RADIUS : 0;
        int hi = off + RADIUS + 1 < r->len ? off + RADIUS + 1 : r->len;
#if WHITE_INCREMENTAL_KEYS
        unsigned delta = (unsigned)(place ? color : -color);
#else
        p->bits[color][id] ^= (uint16_t)(1u << off);
        unsigned black = (unsigned)p->bits[BLACK][id] << RADIUS;
        unsigned white = (unsigned)p->bits[WHITE][id] << RADIUS;
#endif
        for (int i = lo; i < hi; i++) {
            int a = r->cell[i];
            if (p->board[a]) continue;
#if WHITE_INCREMENTAL_KEYS
            /* The center is implicitly empty. Its saved key already represents
             * the restored position when the last placement is undone. */
            if (i == off) continue;
            unsigned key = (p->ray_key[a][d] += delta * ray_delta[RADIUS + off - i]);
#else
            unsigned key = trits[(black >> i) & MASK] + 2 * trits[(white >> i) & MASK];
#endif
            refresh(p, a, d, key, room_padding[r->len][i]);
        }
    }
#endif
}

static int legal(WhitePosition *p, int point, int side) {
    if (side == WHITE) return 1;
    const uint8_t *line = p->category[BLACK][point];
    if (line[0] <= ROOM_TWO && line[1] <= ROOM_TWO && line[2] <= ROOM_TWO && line[3] <= ROOM_TWO)
        return 1;
    if (p->threat[BLACK][point] == WIN1) return 1;
    unsigned total = 0;
    for (int d = 0; d < 4; d++) {
        int id = ray_id[point][d];
#if !COMPACT_RAYS
        int off = ray_offset[point][d];
#endif
        if (rays[id].len < 5) continue;
#if COMPACT_RAYS
        total += foul_bounds[p->ray_key[point][d]];
#else
#if WHITE_INCREMENTAL_KEYS
        unsigned key = p->ray_key[point][d];
#else
        unsigned b = (((unsigned)p->bits[BLACK][id] << RADIUS) >> off) & MASK;
        unsigned w = (((unsigned)p->bits[WHITE][id] << RADIUS) >> off) & MASK;
        unsigned key = trits[b] + 2 * trits[w];
#endif
        total += foul_bounds[key + 2 * room_padding[rays[id].len][off]];
#endif
    }
    if (total < 64u && (total & 31u) < 2u) return 1;
#if defined(RULE_CACHE) && RULE_CACHE
    uint64_t key = p->hash ^ zobrist[BLACK][point];
    LegalEntry *entry = &legal_cache[key & (LEGAL_CACHE_SIZE - 1)];
    if (entry->answer && entry->position == p->hash && entry->point == point)
        return entry->answer == 1;
    int allowed = !is_forbidden_black_inplace(p->board, row_of(point), col_of(point));
    *entry = (LegalEntry){p->hash, (uint8_t)point, (uint8_t)(allowed ? 1 : 2)};
    return allowed;
#else
    return !is_forbidden_black_inplace(p->board, row_of(point), col_of(point));
#endif
}

static int win_point_from(const WhitePosition *p, int c, int start) {
    if (!p->count[c][WIN1]) return -1;
#if WHITE_WIN_BITS
    int word = start / 64;
    for (int i = word; i < POINT_WORDS; i++) {
        uint64_t points = p->winning_points[c][i];
        if (i == word) points &= UINT64_MAX << (start % 64);
#if FAST_TRAVERSAL
        if (points) return i * 64 + low_index(points);
#else
        if (points) return i * 64 + first_bit(points);
#endif
    }
#else
    for (int i = start; i < BOARD_CELLS; i++)
        if (!p->board[i] && p->threat[c][i] == WIN1) return i;
#endif
    return -1;
}

static int win_point(const WhitePosition *p, int c) { return win_point_from(p, c, 0); }

static int fork_points(WhitePosition *p, int side, int points[3]) {
    if (!p->count[side][FORK4]) return 0;
#if THREAT_HORIZON && ACTIVE_MASKS
    const uint64_t *fours = p->four_candidates[side];
    for (int i = next_point(fours, 0); i < BOARD_CELLS; i = next_point(fours, i + 1)) {
#else
    for (int i = 0; i < BOARD_CELLS; i++) {
#endif
        if (p->board[i] || p->threat[side][i] != FORK4 || !legal(p, i, side)) continue;
        set_stone(p, i, side, 1);
        int wins = p->count[side][WIN1] >= 2 && p->count[3 - side][WIN1] == 0;
        if (wins && points) {
            points[0] = i;
            points[1] = win_point(p, side);
            points[2] = win_point_from(p, side, points[1] + 1);
        }
        set_stone(p, i, side, 0);
        if (wins) return 1;
    }
    return 0;
}

static int four_geometry(const WhitePosition *p, int point, int side) {
    const uint8_t *line = p->category[side][point];
    return line[0] >= FOUR || line[1] >= FOUR || line[2] >= FOUR || line[3] >= FOUR;
}

/* Black's four-three is legal and effectively winning unless white answers:
 * the four forces a block, then the open three converts. Collect those points
 * so the search can defend them instead of stopping at a static score. */
static int four_three_points(WhitePosition *p, int side, int points[3]) {
    if (!p->count[side][FOUR3]) return 0;
    int n = 0;
#if THREAT_HORIZON && ACTIVE_MASKS
    const uint64_t *fours = p->four_candidates[side];
    for (int i = next_point(fours, 0); i < BOARD_CELLS && n < 3; i = next_point(fours, i + 1))
#else
    for (int i = 0; i < BOARD_CELLS && n < 3; i++)
#endif
        if (!p->board[i] && p->threat[side][i] == FOUR3 && legal(p, i, side))
            points[n++] = i;
    for (int i = n; i < 3; i++) points[i] = -1;
    return n > 0;
}

/* A positive result is a proof. A failed or capped attempt leaves the
 * outcome unknown. An optional trace keeps just the attacking moves. */
static int prove_fours_from(WhitePosition *p, int attacker, int attacks, int *first,
                           FourLine *line, int step, int required) {
    int defender = 3 - attacker;
    if (++proof_nodes > vcf_cap) return 0;
    if (proof_use_time && (proof_nodes & 15) == 0 && now_ms() >= proof_end) return 0;
    int win = win_point(p, attacker);
    if (win >= 0) {
        if (required >= 0) {
            if (p->threat[attacker][required] != WIN1 || !legal(p, required, attacker)) return 0;
            win = required;
        }
        if (first) *first = win;
        if (line) line->length = step;
        return 1;
    }
    if (!attacks || p->count[defender][WIN1] >= 2) return 0;
    if (!p->count[attacker][FOUR1] && !p->count[attacker][FOUR3] &&
        !p->count[attacker][FORK4]) return 0;
    int must = win_point(p, defender);
    if (required >= 0) {
        if (must >= 0 && required != must) return 0;
        must = required;
    }
    const int stop_at = must < 0 ? BOARD_CELLS : must + 1;
#if ACTIVE_MASKS
    const uint64_t *attack_set = p->four_candidates[attacker];
    for (int i = next_point(attack_set, must < 0 ? 0 : must); i < stop_at;
         i = next_point(attack_set, i + 1)) {
#else
    for (int i = must < 0 ? 0 : must; i < stop_at; i++) {
#endif
        if (p->board[i] || p->threat[attacker][i] < FOUR1) continue;
        if (!legal(p, i, attacker)) continue;
        set_stone(p, i, attacker, 1);
        int proof = 0, terminal = 0;
        if (!p->count[defender][WIN1]) {
            if (p->count[attacker][WIN1] >= 2) proof = terminal = 1;
            else if (p->count[attacker][WIN1] == 1) {
                int forced = win_point(p, attacker);
                if (!legal(p, forced, defender)) proof = terminal = 1;
                else {
                    set_stone(p, forced, defender, 1);
                    proof = prove_fours_from(p, attacker, attacks - 1, NULL, line, step + 1, -1);
                    set_stone(p, forced, defender, 0);
                }
            }
        }
        set_stone(p, i, attacker, 0);
        if (proof) {
            if (first) *first = i;
            if (line) {
                line->moves[step] = (uint8_t)i;
                if (terminal) line->length = step + 1;
            }
            return 1;
        }
        if (proof_nodes > vcf_cap || (proof_use_time && now_ms() >= proof_end)) break;
    }
    return 0;
}

static int prove_fours(WhitePosition *p, int attacker, int attacks, int *first,
                      FourLine *line, int step) {
    return prove_fours_from(p, attacker, attacks, first, line, step, -1);
}

static int vcf_proof(WhitePosition *p, int attacker, int attacks, int *first) {
    return prove_fours(p, attacker, attacks, first, NULL, 0);
}

/* Recompute the only legal reply to every four on the new board. A change
 * in the winning squares or in black's restrictions can refute the line. */
static int replay_black_line(WhitePosition *p, const FourLine *line, int step) {
    if (now_ms() >= proof_end) return 0;
    if (p->count[BLACK][WIN1]) return 1;
    if (step >= line->length) return 0;
    int q = line->moves[step];
    if (p->board[q] || !legal(p, q, BLACK)) return 0;
    set_stone(p, q, BLACK, 1);
    int win = 0;
    if (!p->count[WHITE][WIN1]) {
        int threats = p->count[BLACK][WIN1];
        if (threats >= 2) win = 1;
        else if (threats == 1) {
            int block = win_point(p, BLACK);
            set_stone(p, block, WHITE, 1);
            win = replay_black_line(p, line, step + 1);
            set_stone(p, block, WHITE, 0);
        }
    }
    set_stone(p, q, BLACK, 0);
    return win;
}

/* With a concrete white fork, a reply outside its three cells and outside
 * black geometric fours cannot stop that fork or create a black winning point.
 * Every remaining legal reply is tested on the actual board. */
static int white_three(WhitePosition *p, int point) {
    set_stone(p, point, WHITE, 1);
    int fork[3];
    int proven = p->count[WHITE][WIN1] == 0 && p->count[BLACK][WIN1] == 0 &&
                 fork_points(p, WHITE, fork);
    for (int i = 0; proven && i < BOARD_CELLS; i++) {
        if (p->board[i] || (i != fork[0] && i != fork[1] && i != fork[2] &&
            !four_geometry(p, i, BLACK)) || !legal(p, i, BLACK)) continue;
        set_stone(p, i, BLACK, 1);
        proven = vcf_proof(p, WHITE, 3, NULL);
        set_stone(p, i, BLACK, 0);
    }
    set_stone(p, point, WHITE, 0);
    return proven && now_ms() < proof_end;
}


#if RULE_VALUE && STRATEGIC_SEARCH
static int evaluate(WhitePosition *p, int side) {
    const int *counts[3] = {p->count[0], p->count[BLACK], p->count[WHITE]};
    int verified[TYPES];
    if (strategic_root && p->occupied >= 7) {
        int changed = 0;
        for (int word = 0; word < POINT_WORDS; ++word) {
            for (uint64_t checks = p->black_checks[word]; checks; checks &= checks - 1) {
                int q = word * 64 + first_bit(checks);
                if (legal(p, q, BLACK)) continue;
                if (!changed) memcpy(verified, p->count[BLACK], sizeof(verified));
                changed = 1;
                --verified[p->threat[BLACK][q]];
            }
        }
        if (changed) counts[BLACK] = verified;
    }
#else
static int evaluate(const WhitePosition *p, int side) {
    const int (*counts)[TYPES] = p->count;
#endif
    int white = 0, black = 0;
    for (int i = BUILD; i <= FORK4; i++) {
        white += value[i] * counts[WHITE][i];
        black += value[i] * counts[BLACK][i];
    }
    int score = white - black * pressure / 100;
    if (shape_eval) {
        /* Repeated entries frequently share the same blocking move.
         * Discount repeats within each strength class but keep multiple
         * threat classes, which offer different continuations. */
        int score_by_color[3] = {0};
        for (int color = BLACK; color <= WHITE; color++) {
            const int *n = counts[color];
            for (int i = BUILD; i <= FORK4; ++i) {
                int count = n[i];
#if defined(SHAPE_LOOKUP) && SHAPE_LOOKUP
                score_by_color[color] += shape_values[color][i][count];
#else
                int weight = value[i];
                if (i == DOUBLE3) weight += color == WHITE ? 340 : 120;
                if (i == FOUR3 || i == FORK4) weight += 260;
                if (count > 0) score_by_color[color] += weight;
                if (count > 1) score_by_color[color] += 2 * weight / 3;
                if (count > 2) score_by_color[color] += (count - 2) * weight / 3;
#endif
            }
            if (color == side && (n[FOUR1] || n[FOUR3])) score_by_color[color] += 260;
        }
        score = (score + 2 * (score_by_color[WHITE] -
                              score_by_color[BLACK] * pressure / 100)) / 3;
    }
    if (eval_level) {
        /* Threats on one crowded line often share the same defensive reply.
         * Discount excess single threats, reward joins that survive a block,
         * and use a tempo adjustment for the side that may start a four. */
        int adjustment[3] = {0};
        for (int color = BLACK; color <= WHITE; color++) {
            const int *n = counts[color];
            adjustment[color] = 23 * n[DEVELOP] + 14 * n[BUILD] -
                                76 * (n[OPEN3] > 2 ? n[OPEN3] - 2 : 0) +
                                360 * n[DOUBLE3] + 220 * n[FOUR3];
            if (side == color && (n[FOUR1] || n[FOUR3])) adjustment[color] += 410;
        }
        score += (adjustment[WHITE] - adjustment[BLACK] * pressure / 100) * eval_level;
    }
    if (risk_weight) {
        /* One four is a tempo; several independent four-sources on the board
         * can chain into a continuous-four win. Score that risk superlinearly
         * for both colors so the search prefers denying the chain early. */
        int b4 = counts[BLACK][FOUR1] + counts[BLACK][FOUR3] + counts[BLACK][FORK4];
        int w4 = counts[WHITE][FOUR1] + counts[WHITE][FOUR3] + counts[WHITE][FORK4];
        if (b4 > 2) score -= (b4 - 2) * (b4 - 2) * 2500 * risk_weight / 100;
        if (w4 > 2) score += (w4 - 2) * (w4 - 2) * 2500 * risk_weight / 100;
    }
#if CROSS_SHAPES
    if (shape_eval || CROSS_SHAPES == 2)
        score += (p->cross_total[WHITE] - p->cross_total[BLACK] * pressure / 100) / 3;
#endif
    if (contested_development && p->occupied <= 17) {
        /* A burst of quiet potential in a single direction is not the
         * same as multiple ways to get the initiative. Absolute counts
         * saturate; let the existing verified tactical terms dominate. */
        int quiet[3] = {0};
        for (int color = BLACK; color <= WHITE; ++color) {
            const int *n = counts[color];
            int build = n[BUILD], develop = n[DEVELOP];
            int raw = build * value[BUILD] + develop * value[DEVELOP];
            int capped = (build < 4 ? build : 4) * value[BUILD] +
                         (develop < 6 ? develop : 6) * value[DEVELOP];
            quiet[color] = (capped - raw) * 2 / 3;
            if (n[OPEN3] && color == side) quiet[color] += 300;
        }
        score += quiet[WHITE] - quiet[BLACK] * pressure / 100;
    }
    return (side == WHITE ? score : -score) + 22;
}

static int candidates(WhitePosition *p, int side, int count, int hint, const int *danger,
                      int only_fours, Ranked *list) {
    int n = 0, opp = 3 - side;
#if THREAT_HORIZON >= 2
    int minimum = only_fours == 2 ? OPEN3 : FOUR1;
#else
    const int minimum = FOUR1;
#endif
#if ACTIVE_MASKS
    uint64_t set[POINT_WORDS];
#if THREAT_HORIZON >= 2
    memcpy(set, only_fours == 1 ? p->four_candidates[side] : p->active_points, sizeof(set));
#else
    memcpy(set, only_fours ? p->four_candidates[side] : p->active_points, sizeof(set));
#endif
    if (!only_fours && hint >= 0 && hint < BOARD_CELLS && !p->board[hint])
        set[hint / 64] |= UINT64_C(1) << (hint & 63);
#if FAST_TRAVERSAL
    for (int word = 0; word < POINT_WORDS; ++word)
        for (uint64_t bits = set[word]; bits; bits &= bits - 1) {
            int i = 64 * word + low_index(bits);
#else
    for (int i = next_point(set, 0); i < BOARD_CELLS; i = next_point(set, i + 1)) {
#endif
#else
    for (int i = 0; i < BOARD_CELLS; i++) {
#endif
        if (p->board[i]) continue;
        int a = p->threat[side][i], b = p->threat[opp][i];
        if (only_fours && a < minimum) continue;
#if STRATEGIC_SEARCH
        if (strategic_root && opp == BLACK && b >= OPEN3 && b < WIN1 &&
            !legal(p, i, BLACK)) b = QUIET;
#endif
        if (a == QUIET && b == QUIET && i != hint) continue;
#if FAST_TRAVERSAL
        int priority = quiet_order[a][b] + center_order[i] + (i == hint ? 1000000 : 0);
#else
        int r = row_of(i) - 7, c = col_of(i) - 7;
        int prior = 28 - (r < 0 ? -r : r) - (c < 0 ? -c : c);
        int priority = 9 * value[a] + 7 * value[b] * defense_weight / 100 + prior +
                       (i == hint ? 1000000 : 0);
#endif
#if CROSS_SHAPES == 2
        if (!only_fours) {
            priority += 2 * joint_value[p->type_code[side][i]];
            if (b > QUIET) priority += joint_value[p->type_code[opp][i]];
        }
#endif
        if (danger && (i == danger[0] || i == danger[1] || i == danger[2] || a >= FOUR1))
            priority += 110000;
        if (n == count && priority <= list[n - 1].order) continue;
        if (!legal(p, i, side)) continue;
        int j = n < count ? n++ : n - 1;
        for (; j > 0 && priority > list[j - 1].order; j--) list[j] = list[j - 1];
        list[j] = (Ranked){i, priority};
    }
    if (!n && !only_fours) for (int i = 0; i < BOARD_CELLS; i++) {
        if (!p->board[i] && legal(p, i, side)) {
            list[n++] = (Ranked){i, 0};
            break;
        }
    }
    if (cover_level && danger) for (int k = 0; k < 3; k++) {
        int q = danger[k];
        if (q < 0 || p->board[q]) continue;
        int already = 0;
        for (int i = 0; i < n; i++) if (list[i].point == q) { already = 1; break; }
        if (already || !legal(p, q, side)) continue;
        list[n++] = (Ranked){q, 0};
        covered_defenses++;
    }
    return n;
}

/* Keep the normal beam membership and tactical ordering. History is
 * learned within one search and only promotes its quiet alternatives. */
static void order_quiet(WhitePosition *p, Ranked *moves, int n, int side, int ply) {
    for (int i = 0; i < n; i++) {
        Ranked move = moves[i];
        int q = move.point;
        if (p->threat[side][q] <= BLOCKED && p->threat[3 - side][q] <= BLOCKED) {
            move.order += cutoff_history[side][q];
            if (q == cutoff_moves[ply][0]) move.order += 512;
            else if (q == cutoff_moves[ply][1]) move.order += 256;
        }
        int j = i;
        for (; j > 0 && move.order > moves[j - 1].order; j--) moves[j] = moves[j - 1];
        moves[j] = move;
    }
}

static int search(WhitePosition *p, int side, int depth, int alpha, int beta, int ply) {
    if (node_limit && nodes >= node_limit) { stop = 1; return 0; }
    if ((nodes++ & 63u) == 0 && now_ms() >= deadline) { stop = 1; return 0; }
    int opp = 3 - side;
    int win_now = SEARCH_WIN - 1, loss_next = -SEARCH_WIN + 2;
#if STRATEGIC_SEARCH
    if (strategic_root) {
        win_now -= ply;
        loss_next += ply;
    }
#endif
    if (p->count[side][WIN1]) return win_now;
    if (p->count[opp][WIN1] >= 2) return loss_next;
    if (p->occupied == BOARD_CELLS) return side == WHITE ? win_now : -win_now;
    if (ply >= MAX_WPLY) return evaluate(p, side);
    if (p->count[opp][WIN1] == 1) {
        int block = win_point(p, opp);
        if (!legal(p, block, side)) return loss_next;
        ForcedSlot *slot = NULL;
        unsigned char role = 0;
        if (depth <= 0 && depth >= -63 && leaf_budget == 0 && !LEAF_DEFENCE) {
            role = (unsigned char)((-depth << 2) | side);
            const uint64_t k = p->hash ^ (UINT64_C(0x9e3779b97f4a7c15) * ((unsigned)ply * 256u + role));
            slot = &forced_table[(k ^ (k >> 32)) & ((1u << FORCE_SLOTS_BITS) - 1)];
            if (slot->valid && slot->hash == p->hash && slot->role == role && slot->ply == ply &&
                (!slot->bound || (slot->bound == 1 && slot->value >= beta) ||
                                 (slot->bound == 2 && slot->value <= alpha)) &&
                memcmp(slot->board, p->packed, sizeof slot->board) == 0) {
                return slot->value;
            }
        }
        set_stone(p, block, side, 1);
        int v = -search(p, opp, depth > 0 ? depth - 1 : depth, -beta, -alpha, ply + 1);
        set_stone(p, block, side, 0);
        if (slot && !stop) {
            slot->hash = p->hash;
            slot->value = v;
            slot->role = role;
            slot->ply = (unsigned char)ply;
            slot->bound = (unsigned char)(v >= beta ? 1 : v <= alpha ? 2 : 0);
            slot->valid = 1;
            memcpy(slot->board, p->packed, sizeof slot->board);
        }
        return v;
    }
    uint64_t key = p->hash ^ (side == BLACK ? turn_key : 0);
#if TURN_MEMORY
    /* The first opponent reply has a wider beam. A bound from a later
     * interior node must not suppress those extra replies on the next turn. */
    unsigned role = ply == 1 ? 1u : ply <= 3 ? 2u : 3u;
    key ^= search_domain ^ (UINT64_C(0x8b8a8940e407fdc7) * role);
#endif
#if WHITE_PEAK_TT
    Entry *bucket = &cache[key & (CACHE_SIZE - 2)];
    Entry *entry = &bucket[0];
    if (depth > 0 && bucket[1].epoch == tt_epoch && bucket[1].hash == key)
        entry = &bucket[1];
#else
    Entry *entry = &cache[key & (CACHE_SIZE - 1)];
#endif
    int hint = -1;
    if (depth > 0 && (TURN_MEMORY || entry->epoch == tt_epoch) && entry->hash == key && entry->depth) {
#if TURN_MEMORY
        persistent_hits += entry->epoch != tt_epoch;
#endif
        hint = entry->move;
        int known = entry->score;
#if STRATEGIC_SEARCH
        if (strategic_root) {
            if (known >= SEARCH_WIN_THRESHOLD) known -= ply;
            else if (known <= -SEARCH_WIN_THRESHOLD) known += ply;
        }
#endif
        if (entry->depth >= depth && (entry->flag == 0 ||
            (entry->flag == 1 && known >= beta) ||
            (entry->flag == 2 && known <= alpha))) return known;
    }
    int best = -SEARCH_INF;
    const int original_alpha = alpha;
    int danger[3];
    int must_defend = 0;
    int forcing_only = 1, require_fork = 0;
    if (depth <= 0) {
        best = evaluate(p, side);
        if (leaf_budget > 0 && depth == 0 &&
            p->count[side][FOUR1] + p->count[side][FOUR3] + p->count[side][FORK4] >= 2) {
            /* A bounded continuous-four probe at volatile leaves: prove the
             * side to move wins, or fall through to the static score. */
            int saved_cap = vcf_cap, saved_time = proof_use_time;
            double saved_end = proof_end;
            vcf_cap = 200;
            proof_use_time = 0;
            proof_nodes = 0;
            int win = vcf_proof(p, side, 4, NULL);
            leaf_budget -= proof_nodes;
            vcf_cap = saved_cap;
            proof_use_time = saved_time;
            proof_end = saved_end;
            if (win) return SEARCH_WIN - 4;
        }
        if (depth <= -quiet_depth) return best;
        if (tactical && p->count[side][FORK4] && fork_points(p, side, NULL))
            return SEARCH_WIN - 3;
        must_defend = tactical && depth >= -1 &&
                      (fork_points(p, opp, danger) || four_three_points(p, opp, danger));
#if THREAT_HORIZON >= 2
        if (!must_defend && tactical && depth == 0 && p->occupied >= 6 && quiet_depth >= 2) {
            int threes = p->count[side][OPEN3];
            if (p->count[side][DOUBLE3] || (threes && p->count[side][FOUR1])) {
                forcing_only = 2;
            } else if (strategic_root && side == WHITE && p->occupied <= 23 && threes) {
                /* A white three is a forcing move only if its fork survives
                 * on the actual board. Look at that case once at the horizon. */
                forcing_only = 2;
                require_fork = 1;
            }
        }
#endif
#if LEAF_DEFENCE
        if (!must_defend && strategic_root && side == WHITE && depth == 0 &&
            p->occupied >= 10 && leaf_defence_nodes < 44000 &&
            p->count[BLACK][FOUR1] + p->count[BLACK][FOUR3] >= 2) {
            int saved_cap = vcf_cap, saved_time = proof_use_time, saved_nodes = proof_nodes;
            vcf_cap = 38;
            proof_use_time = 0;
            proof_nodes = 0;
            FourLine line = {{0}, 0};
            must_defend = prove_fours(p, BLACK, 3, NULL, &line, 0);
            leaf_defence_nodes += proof_nodes;
            proof_nodes = saved_nodes;
            vcf_cap = saved_cap;
            proof_use_time = saved_time;
            if (must_defend) for (int k = 0; k < 3; ++k)
                danger[k] = k < line.length ? line.moves[k] : -1;
        }
#endif
        if (!must_defend) {
            if (forcing_only == 1 && !p->count[side][FOUR1] &&
                !p->count[side][FOUR3] && !p->count[side][FORK4])
                return best;
            if (best >= beta) return best;
            if (best > alpha) alpha = best;
        } else best = -SEARCH_INF;
    }
#if THREAT_HORIZON
    /* Search the actual interception points before quiet replies when the
     * opponent can create two distinct winning points on the next turn. */
    if (depth > 0 && tactical && (ply <= 5 || depth <= 2))
        must_defend = fork_points(p, opp, danger) || four_three_points(p, opp, danger);
#endif
    /* Only cache leaves that reached tactical move generation. Match
     * the absolute ply because some mate scores include its distance. */
    Entry *tactical_result = NULL;
    uint64_t tactical_key = 0;
    if (depth <= 0 && depth >= -1 && use_tactical_cache) {
        tactical_key = key ^ (UINT64_C(0x8b8a8940e407fdc7) * (unsigned)ply);
        if (depth < 0) tactical_key ^= UINT64_C(0x5e2a4b618376b4df);
        tactical_result = &tactical_cache[tactical_key & (TACTICAL_CACHE_SIZE - 1)];
        if (tactical_result->epoch == tt_epoch && tactical_result->hash == tactical_key) {
            int score = tactical_result->score;
            if (tactical_result->flag == 0 || (tactical_result->flag == 1 && score >= beta) ||
                (tactical_result->flag == 2 && score <= alpha))
                return score;
        }
    }
    int start_alpha = alpha;
    Ranked moves[MAX_BRANCH];
    int local_width = depth <= 0 ? 6 : width;
#if STRATEGIC_SEARCH
    if (strategic_root && depth >= 2 && ply <= 3 &&
        (p->occupied <= 17 || p->count[opp][OPEN3] >= 2))
        local_width += STRATEGIC_SEARCH == 2 ? 5 : 3;
    if (strategic_root && depth <= 0 && must_defend) local_width += 4;
#endif
#if WHITE_WORST_REPLY && STRATEGIC_SEARCH
    if (strategic_root && side == BLACK && ply == 1 && depth >= 1) {
        local_width = p->occupied <= 21 ? 18 : 14;
        /* Widen the strongest opponent reply, not every descendant, when
         * Black has multiple independent ways to develop an immediate threat.
         * Exact winning threats still use the verified forced-move path. */
        if (p->occupied >= 6 && p->occupied <= 20 && depth >= 2) {
            int active = p->count[BLACK][OPEN3] + 2 * p->count[BLACK][DOUBLE3] +
                         2 * p->count[BLACK][FOUR1] + 3 * p->count[BLACK][FOUR3];
            if (active >= 4) {
                int extra = active - 2;
                if (extra > 8) extra = 8;
                local_width += extra;
            }
        }
    }
#endif
    int opening_reply = !strategic_root && side == WHITE && ply == 1 && depth >= 6 &&
                        p->occupied >= 5 && p->occupied <= 11 && !must_defend &&
                        local_width <= MAX_BRANCH - 10;
    int count = candidates(p, side, local_width + (opening_reply ? 10 : 0),
                           hint, must_defend ? danger : NULL,
                           depth <= 0 && !must_defend ? forcing_only : 0, moves);
    if (opening_reply && count > local_width) {
        /* Keep every ordinary reply and sample two omitted White moves
         * with live development on more than one axis. */
        int retained = local_width;
        unsigned last_axes = 0;
        for (int i = local_width; i < count && retained < local_width + 2; ++i) {
            const uint8_t *ray = p->category[WHITE][moves[i].point];
            unsigned axes = 0;
            for (int d = 0; d < 4; ++d)
                if (ray[d] >= ROOM_TWO) axes |= 1u << d;
            if (!(axes & (axes - 1)) || axes == last_axes) continue;
            last_axes = axes;
            moves[retained++] = moves[i];
        }
        count = retained;
    }
    if (!count) return depth <= 0 && !must_defend ? best : -SEARCH_WIN;
    if (history_enabled && depth >= 2) order_quiet(p, moves, count, side, ply);
    if (strategic_root && side == BLACK && ply == 1 && depth >= 4 &&
        p->occupied >= 4 && p->occupied <= 16 && !must_defend) {
        /* Score the attack Black can build after each plausible reply.
         * Keep the TT hint and any immediate tactics in their existing
         * slots. Reorder only the other replies; minimax still judges them. */
        int slot[MAX_BRANCH], key_order[MAX_BRANCH], used = 0;
        Ranked ordered[MAX_BRANCH];
        int cap = count < 12 ? count : 12;
        for (int i = 0; i < cap; ++i) {
            int q = moves[i].point;
            if (q == hint || p->threat[BLACK][q] >= OPEN3 ||
                p->threat[WHITE][q] >= FOUR1) continue;
            set_stone(p, q, BLACK, 1);
            int threes = p->count[BLACK][OPEN3], four = p->count[BLACK][FOUR1];
            int force = 4 * p->count[BLACK][FOUR3] + 5 * p->count[BLACK][FORK4] +
                        3 * p->count[BLACK][DOUBLE3] + (threes > 3 ? 3 : threes) +
                        (four > 3 ? 3 : four);
            if (threes && four) force += 3;
            int danger_white = p->count[WHITE][WIN1] ||
                               p->count[WHITE][FOUR3] || p->count[WHITE][FORK4];
            set_stone(p, q, BLACK, 0);
            int order = moves[i].order + (danger_white ? 0 : force * 190);
            slot[used] = i;
            int j = used++;
            for (; j > 0 && order > key_order[j - 1]; --j) {
                key_order[j] = key_order[j - 1];
                ordered[j] = ordered[j - 1];
            }
            key_order[j] = order;
            ordered[j] = moves[i];
        }
        for (int i = 0; i < used; ++i) moves[slot[i]] = ordered[i];
    }
    int mv = moves[0].point;
#if defined(FORK_CUT) && FORK_CUT
    int fork_witness = must_defend && danger[0] >= 0 && danger[1] >= 0 && danger[2] >= 0 &&
                       p->threat[opp][danger[0]] == FORK4;
#endif
    for (int i = 0; i < count; i++) {
        int q = moves[i].point, type = p->threat[side][q];
        int reduce = depth >= 3 && i >= 4 && type <= DEVELOP && lmr_mode != 2 &&
                     (!lmr_mode || p->threat[opp][q] < OPEN3);
#if THREAT_HORIZON
        if (must_defend && (q == danger[0] || q == danger[1] || q == danger[2])) reduce = 0;
#endif
#if PROTECTED_LMR && STRATEGIC_SEARCH
        if (lmr_mode == 2 && strategic_root) {
            /* Leave the broad verified search intact around any live attack.
             * Only a weak late move in a quiet position gets a shorter probe. */
            reduce = depth >= 5 && i >= 6 && type <= BUILD &&
                     p->threat[opp][q] <= BUILD && !must_defend &&
                     !p->count[side][FOUR1] && !p->count[opp][FOUR1] &&
                     !p->count[side][OPEN3] && !p->count[opp][OPEN3];
        }
#endif
        set_stone(p, q, side, 1);
        if (require_fork && type == OPEN3 && !fork_points(p, side, NULL)) {
            set_stone(p, q, side, 0);
            continue;
        }
#if defined(FORK_CUT) && FORK_CUT
        /* Both winning points remain open unless this reply takes one of
         * them or the fork itself. Check black's legality again on the
         * actual board. A counter-four still gets the normal search. */
        if (fork_witness && q != danger[0] && q != danger[1] && q != danger[2] &&
            !p->count[side][WIN1] && legal(p, danger[0], opp)) {
            set_stone(p, q, side, 0);
            int loss = -SEARCH_WIN + 4;
#if STRATEGIC_SEARCH
            if (strategic_root) loss += ply;
#endif
            if (loss > best) { best = loss; mv = q; }
            if (best > alpha) alpha = best;
            if (alpha >= beta) break;
            continue;
        }
#endif
        /* Forcing fours cannot be evaluated statically: extend them so a
         * continuous-four chain is followed to its terminal win or block. */
        int nd = depth - 1;
        if (extend_level && depth > 0 && ply + 1 < MAX_WPLY && type >= FOUR1) nd = depth;
        else if (extend_level >= 2 && depth > 0 && (type == OPEN3 || type == DOUBLE3))
            nd = depth;
        int v;
        if (i == 0 || depth <= 0) v = -search(p, opp, nd, -beta, -alpha, ply + 1);
        else {
            v = -search(p, opp, nd - reduce, -alpha - 1, -alpha, ply + 1);
#if WHITE_PEAK_PVS && STRATEGIC_SEARCH
            if (strategic_root) {
                if (!stop && v > alpha && reduce)
                    v = -search(p, opp, nd, -alpha - 1, -alpha, ply + 1);
                if (!stop && v > alpha && v < beta)
                    v = -search(p, opp, nd, -beta, -alpha, ply + 1);
            } else
#endif
            if (!stop && v > alpha && (!quiet_pvs || reduce || v < beta))
                v = -search(p, opp, nd, -beta, -alpha, ply + 1);
        }
        set_stone(p, q, side, 0);
        if (stop) return 0;
        if (v > best) { best = v; mv = q; }
        if (best > alpha) alpha = best;
        if (alpha >= beta) {
            if (history_enabled && depth >= 2 && type <= BLOCKED &&
                p->threat[opp][q] <= BLOCKED) {
                int h = cutoff_history[side][q];
                int bonus = depth >= 8 ? 256 : 4 * depth * depth;
                cutoff_history[side][q] = (uint16_t)(h + bonus * (512 - h) / 512);
                if (cutoff_moves[ply][0] != q) {
                    cutoff_moves[ply][1] = cutoff_moves[ply][0];
                    cutoff_moves[ply][0] = (int16_t)q;
                }
            }
            break;
        }
    }
    int stored_score = best;
#if STRATEGIC_SEARCH
    if (strategic_root) {
        if (stored_score >= SEARCH_WIN_THRESHOLD) stored_score += ply;
        else if (stored_score <= -SEARCH_WIN_THRESHOLD) stored_score -= ply;
    }
#endif
#if WHITE_PEAK_TT
    if (depth > 0) {
        Entry next = {key, stored_score, (uint8_t)depth, (uint8_t)mv,
                      (uint8_t)(best <= start_alpha ? 2 : best >= beta ? 1 : 0), tt_epoch};
        Entry *target = NULL;
        if (bucket[0].epoch == tt_epoch && bucket[0].hash == key) target = &bucket[0];
        else if (bucket[1].epoch == tt_epoch && bucket[1].hash == key) target = &bucket[1];
        if (target) {
            if (tt_priority(&next) >= tt_priority(target)) *target = next;
        } else if (bucket[0].epoch != tt_epoch || tt_priority(&next) >= tt_priority(&bucket[0])) {
            if (bucket[0].epoch == tt_epoch) bucket[1] = bucket[0];
            bucket[0] = next;
        } else {
            bucket[1] = next;
        }
    }
#else
    if (depth > 0 && (entry->hash != key || entry->depth <= depth ||
                      (!TURN_MEMORY && entry->epoch != tt_epoch))) {
        *entry = (Entry){key, stored_score, (uint8_t)depth, (uint8_t)mv,
                        best <= start_alpha ? 2 : best >= beta ? 1 : 0, tt_epoch};
    }
#endif
    if (tactical_result) {
        uint8_t bound = (uint8_t)(best <= original_alpha ? 2 : best >= beta ? 1 : 0);
        *tactical_result = (Entry){tactical_key, best, 0, 0, bound, tt_epoch};
    }
    return best;
}

#if ROOT_ESCAPE
/* A complete iteration losing by force makes the usual root shortlist
 * insufficient. Search the previously omitted replies at that same depth. */
static int escape_root(WhitePosition *p, Ranked *moves, int n, int d, int ms,
                       Ranked *escape, int *score) {
    uint8_t omitted[BOARD_CELLS];
    memset(omitted, 1, sizeof(omitted));
    for (int i = 0; i < n; ++i) omitted[moves[i].point] = 0;
    Ranked ordered[BOARD_CELLS];
    int count = 0;
    for (int q = 0; q < BOARD_CELLS; ++q) {
        if (!omitted[q] || p->board[q]) continue;
        int a = p->threat[WHITE][q], b = p->threat[BLACK][q];
        int center = abs(row_of(q) - 7) + abs(col_of(q) - 7);
        ordered[count++] = (Ranked){q, 9 * value[a] + 10 * value[b] - center};
    }
    double old_end = deadline;
    double slice = now_ms() + ms * 0.23;
    if (slice < deadline) deadline = slice;
    int found = 0;
    *score = -SEARCH_WIN_THRESHOLD;
    for (int i = 0; i < count && !stop && now_ms() < deadline; ++i) {
        int next = i;
        for (int j = i + 1; j < count; ++j)
            if (ordered[j].order > ordered[next].order) next = j;
        Ranked candidate = ordered[next];
        ordered[next] = ordered[i];
        set_stone(p, candidate.point, WHITE, 1);
        int result = -search(p, BLACK, d - 1, -SEARCH_INF, -*score, 1);
        set_stone(p, candidate.point, WHITE, 0);
        if (!stop && result > *score) {
            *escape = candidate;
            *score = result;
            found = 1;
            if (result >= 0) break;
        }
    }
    deadline = old_end;
    stop = 0;
    return found;
}
#endif

/* If black already owns a continuous-four threat, a white move is only safe
 * when the threat is gone after it. Test each candidate on the real board and
 * drop only those with a proven black VCF; a capped probe keeps the move. */
static int white_guard_root(WhitePosition *p, Ranked *moves, int n, int budget_ms,
                      SearchStats *stats) {
    if (!guard_level) return n;
    if (!p->count[BLACK][FOUR1] && !p->count[BLACK][FOUR3] && !p->count[BLACK][FORK4])
        return n;
    double saved_end = proof_end;
    int saved_cap = vcf_cap, saved_time = proof_use_time;
    double slice = now_ms() + (double)budget_ms * 0.12;
    if (slice > deadline) slice = deadline;
    proof_end = slice;
    vcf_cap = 12000;
    proof_use_time = 1;
    proof_nodes = 0;
    FourLine threat = {{0}, 0};
    int found = prove_fours(p, BLACK, PROOF_STEPS, NULL, replay_level ? &threat : NULL, 0);
    if (found) {
        Ranked kept[MAX_BRANCH];
        int count = 0;
        for (int i = 0; i < n; i++) {
            if (now_ms() >= proof_end) {
                for (; i < n; i++) kept[count++] = moves[i];
                break;
            }
            int q = moves[i].point;
            set_stone(p, q, WHITE, 1);
            proof_nodes = 0;
            vcf_cap = 6000;
            int refuted = replay_level && replay_black_line(p, &threat, 0);
            if (refuted) {
                if (stats) stats->replayed_proofs++;
            } else {
                refuted = prove_fours(p, BLACK, PROOF_STEPS, NULL,
                                      replay_level ? &threat : NULL, 0);
            }
            set_stone(p, q, WHITE, 0);
            if (refuted) {
                if (stats) stats->counter_dropped++;
            } else {
                kept[count++] = moves[i];
            }
        }
        if (count > 0) {
            memcpy(moves, kept, (size_t)count * sizeof(*moves));
            n = count;
        }
    }
    proof_end = saved_end;
    vcf_cap = saved_cap;
    proof_use_time = saved_time;
    return n;
}

/* Check the existing beam first. If a demonstrated black attack eliminates
 * nearly all of it, search for new defenses, including white counter-fours.
 * A failed proof never eliminates a move. */
static int rescue_root(WhitePosition *p, Ranked *moves, int n, int ms,
                       int level, SearchStats *stats) {
    double until = now_ms() + (double)ms * (level == 2 ? 0.22 : 0.10);
    proof_end = until < deadline ? until : deadline;
    proof_use_time = 1;
    vcf_cap = level == 2 ? 16000 : 7000;
    proof_nodes = 0;
    FourLine threat = {{0}, 0};
    if (!prove_fours(p, BLACK, PROOF_STEPS, NULL, &threat, 0)) return n;
    Ranked kept[MAX_BRANCH];
    uint8_t seen[BOARD_CELLS] = {0};
    int count = 0;
    for (int i = 0; i < n; i++) {
        int q = moves[i].point;
        seen[q] = 1;
        int loses = 0;
        if (now_ms() < proof_end) {
            set_stone(p, q, WHITE, 1);
            loses = replay_black_line(p, &threat, 0);
            if (loses) stats->replayed_proofs++;
            else {
                proof_nodes = 0;
                vcf_cap = level == 2 ? 2400 : 1000;
                loses = vcf_proof(p, BLACK, PROOF_STEPS, NULL);
            }
            set_stone(p, q, WHITE, 0);
        }
        if (loses) stats->counter_dropped++;
        else kept[count++] = moves[i];
    }
    if (count < 3) {
        for (int tier = 0; tier < 3 && count < 8 && now_ms() < proof_end; tier++) {
            for (int q = 0; q < BOARD_CELLS && count < 8 && now_ms() < proof_end; q++) {
                if (p->board[q] || seen[q]) continue;
                int related = p->threat[WHITE][q] >= FOUR1 || p->threat[BLACK][q] >= FOUR1;
                for (int j = 0; j < threat.length; j++) related |= threat.moves[j] == q;
                int active = p->threat[WHITE][q] > QUIET || p->threat[BLACK][q] > QUIET;
                if (tier != (related ? 0 : active ? 1 : 2)) continue;
                seen[q] = 1;
                set_stone(p, q, WHITE, 1);
                int loses = replay_black_line(p, &threat, 0);
                if (!loses && now_ms() < proof_end) {
                    proof_nodes = 0;
                    vcf_cap = 1600;
                    loses = vcf_proof(p, BLACK, PROOF_STEPS, NULL);
                }
                set_stone(p, q, WHITE, 0);
                if (!loses) {
                    kept[count++] = (Ranked){q, 0};
                    covered_defenses++;
                }
            }
        }
    }
    if (!count) return n;
    memcpy(moves, kept, (size_t)count * sizeof(*moves));
    return count;
}

#if TACTICAL_REUSE
/* Recheck a saved white attack on the real position. All intervening forced
 * replies are recomputed, including the possibility of an illegal black block. */
static int replay_white_line(WhitePosition *p, const FourLine *line, int step) {
    if (++proof_nodes > vcf_cap || now_ms() >= proof_end) return 0;
    if (p->count[WHITE][WIN1]) return 1;
    if (step >= line->length) return 0;
    int attack = line->moves[step];
    if (p->board[attack] || p->threat[WHITE][attack] < FOUR1) return 0;
    set_stone(p, attack, WHITE, 1);
    int won = 0;
    if (!p->count[BLACK][WIN1]) {
        int wins = p->count[WHITE][WIN1];
        if (wins >= 2) won = 1;
        else if (wins == 1) {
            int reply = win_point(p, WHITE);
            if (!legal(p, reply, BLACK)) won = 1;
            else {
                set_stone(p, reply, BLACK, 1);
                won = replay_white_line(p, line, step + 1);
                set_stone(p, reply, BLACK, 0);
            }
        }
    }
    set_stone(p, attack, WHITE, 0);
    return won;
}
#endif

/* Bounded OR at the root, exhaustive AND over legal black replies. A null
 * reply only supplies a promising white four sequence to try first. */
static int prove_white_vct(WhitePosition *p, int q, int attacks) {
    set_stone(p, q, WHITE, 1);
#if TACTICAL_REUSE
    FourLine base_line = {{0}, 0};
    int proven = !p->count[BLACK][WIN1] && !p->count[WHITE][WIN1] &&
                 prove_fours(p, WHITE, attacks, NULL, &base_line, 0);
#else
    int proven = !p->count[BLACK][WIN1] && !p->count[WHITE][WIN1] &&
                 vcf_proof(p, WHITE, attacks, NULL);
#endif
    for (int b = 0; proven && b < BOARD_CELLS; b++) {
        if (now_ms() >= proof_end || proof_nodes > vcf_cap) { proven = 0; break; }
        if (p->board[b] || !legal(p, b, BLACK)) continue;
        set_stone(p, b, BLACK, 1);
#if TACTICAL_REUSE
        proven = replay_white_line(p, &base_line, 0) || vcf_proof(p, WHITE, attacks, NULL);
#else
        proven = vcf_proof(p, WHITE, attacks, NULL);
#endif
        set_stone(p, b, BLACK, 0);
    }
    set_stone(p, q, WHITE, 0);
    return proven && now_ms() < proof_end;
}

static void clear_position(WhitePosition *p) {
    memset(p, 0, sizeof(*p));
#if COMPACT_RAYS
    /* Start each empty ray at the pattern table offset for its boundaries. */
    memcpy(p->ray_key, lookup_base, sizeof p->ray_key);
#endif
    for (int color = BLACK; color <= WHITE; color++)
        p->count[color][QUIET] = BOARD_CELLS;
}

/* The caller has made q. Count deltas are clipped so one branching
 * tactical position cannot dominate the scale learned on quiet positions. */
static void root_features(const WhitePosition *p, int side, Ranked move, int own,
                          int opposing, const int *before_own, const int *before_opp,
                          int features[RANK_FEATURES]) {
    memset(features, 0, RANK_FEATURES * sizeof(*features));
    features[own] = 1;
    features[TYPES + opposing] = 1;
    int at = TYPES * 2;
    for (int i = DEVELOP; i <= WIN1; i++) {
        int a = p->count[side][i] - before_own[i];
        int b = p->count[3 - side][i] - before_opp[i];
        features[at++] = a < -4 ? -4 : a > 4 ? 4 : a;
        features[at++] = b < -4 ? -4 : b > 4 ? 4 : b;
    }
    int r = row_of(move.point) - 7, c = col_of(move.point) - 7;
    features[at] = (r < 0 ? -r : r) + (c < 0 ? -c : c);
}

static void rank_root(WhitePosition *p, int side, Ranked *moves, int n,
                      int rank_level, const int *danger) {
    const int before = evaluate(p, side);
#if defined(LEARNED_ROOT_ORDER) && LEARNED_ROOT_ORDER
    int before_own[TYPES], before_opp[TYPES];
    memcpy(before_own, p->count[side], sizeof(before_own));
    memcpy(before_opp, p->count[3 - side], sizeof(before_opp));
#endif
    for (int i = 0; i < n; i++) {
        Ranked move = moves[i];
        int q = move.point, own = p->threat[side][q];
#if defined(LEARNED_ROOT_ORDER) && LEARNED_ROOT_ORDER
        int opposing = p->threat[3 - side][q];
#endif
        set_stone(p, q, side, 1);
        int gain = evaluate(p, side) - before;
#if defined(LEARNED_ROOT_ORDER) && LEARNED_ROOT_ORDER
        int features[RANK_FEATURES], prior = 0;
        root_features(p, side, move, own, opposing, before_own, before_opp, features);
        for (int j = 0; j < RANK_FEATURES; ++j) prior += root_order_weights[j] * features[j];
        prior = prior < -1228 ? -1228 : prior > 1228 ? 1228 : prior;
#endif
        set_stone(p, q, side, 0);
        if (gain > 12000) gain = 12000;
        if (gain < -12000) gain = -12000;
#if defined(LEARNED_ROOT_ORDER) && LEARNED_ROOT_ORDER == 2
        if (side == WHITE && !danger) move.order += 4 * prior;
        else move.order = move.order / 4 + rank_level * gain;
#else
        move.order = move.order / 4 + rank_level * gain;
#if defined(LEARNED_ROOT_ORDER) && LEARNED_ROOT_ORDER
        if (side == WHITE && !danger) move.order += prior;
#endif
#endif
        if (danger && (q == danger[0] || q == danger[1] || q == danger[2] || own >= FOUR1))
            move.order += 5000000;
        int j = i;
        for (; j > 0 && move.order > moves[j - 1].order; j--) moves[j] = moves[j - 1];
        moves[j] = move;
    }
}

static void advance_cache(void) {
    if (++tt_epoch == 0) {
        memset(cache, 0, sizeof(cache));
        memset(tactical_cache, 0, sizeof(tactical_cache));
        tt_epoch = 1;
    }
}

static int label_root(WhitePosition *p, int side, const Ranked *moves, int n, int depth,
                      SearchStats *stats) {
    int before_own[TYPES], before_opp[TYPES], best = moves[0].point, best_score = -SEARCH_INF;
    memcpy(before_own, p->count[side], sizeof(before_own));
    memcpy(before_opp, p->count[3 - side], sizeof(before_opp));
    int done = 0;
    for (; done < n && now_ms() < deadline; done++) {
        Ranked move = moves[done];
        int q = move.point, own = p->threat[side][q], opp = p->threat[3 - side][q];
        int features[RANK_FEATURES];
        advance_cache();
        uint64_t start_nodes = nodes;
        set_stone(p, q, side, 1);
        root_features(p, side, move, own, opp, before_own, before_opp, features);
        int score = -search(p, 3 - side, depth - 1, -SEARCH_INF, SEARCH_INF, 1);
        set_stone(p, q, side, 0);
        if (stop) break;
        fprintf(stderr, "LABEL %d %d %d %llu", q, move.order, score,
                (unsigned long long)(nodes - start_nodes));
        for (int j = 0; j < RANK_FEATURES; j++) fprintf(stderr, " %d", features[j]);
        fputc('\n', stderr);
        if (score > best_score) { best_score = score; best = q; }
    }
    fprintf(stderr, "LABELDONE %d %d %d\n", depth, done, n);
    if (done == n) {
        stats->depth = depth;
        stats->score = best_score;
    }
    return best;
}

/* Keep the highest shallow scores and a share of the independent prior.
 * A one-ply preference alone must not eject all of the engine's main threats. */
static int shortlist(WhitePosition *p, int side, Ranked *moves, const int *scores,
                     int n, int keep, int index, const int *danger) {
    int order[MAX_BRANCH];
    uint8_t included[BOARD_CELLS] = {0};
    Ranked selected[MAX_BRANCH];
    int count = 0;
    selected[count++] = moves[index];
    included[moves[index].point] = 1;
    for (int i = 0; i < n; i++) {
        int q = moves[i].point;
        if (!included[q] && danger && (q == danger[0] || q == danger[1] || q == danger[2] ||
                                      p->threat[side][q] >= FOUR1)) {
            selected[count++] = moves[i];
            included[q] = 1;
        }
        int j = i;
        for (; j > 0 && scores[order[j - 1]] < scores[i]; j--) order[j] = order[j - 1];
        order[j] = i;
    }
    for (int i = 0; i < n && count < keep / 2; i++) {
        int q = moves[i].point;
        if (included[q]) continue;
        selected[count++] = moves[i];
        included[q] = 1;
    }
    for (int i = 0; i < n && count < keep; i++) {
        Ranked move = moves[order[i]];
        if (included[move.point]) continue;
        selected[count++] = move;
        included[move.point] = 1;
    }
    memcpy(moves, selected, (size_t)count * sizeof(*moves));
    return count;
}

static int setup_reply(WhitePosition *p, int q, const FourLine *line, int *replies) {
    if (now_ms() >= proof_end || proof_nodes >= vcf_cap) return 0;
    set_stone(p, q, WHITE, 1);
    int win = line && replay_black_line(p, line, 0);
    if (win) proof_nodes++;
    else win = vcf_proof(p, BLACK, 5, NULL);
    set_stone(p, q, WHITE, 0);
    (*replies)++;
    return win;
}

/* A quiet setup needs a witness after every real white reply. Try the
 * strongest defenses first, then replay the null VCF on the other boards. */
static int setup_wins(WhitePosition *p, int point, int *replies, int ordered) {
    set_stone(p, point, BLACK, 1);
    FourLine line = {{0}, 0};
    int first = -1;
    int proven = !p->count[WHITE][WIN1] &&
                 prove_fours(p, BLACK, 5, &first, ordered ? &line : NULL, 0);
    *replies = 0;
    uint8_t checked[BOARD_CELLS] = {0};
    if (proven && ordered) {
        Ranked defences[MAX_BRANCH];
        int n = candidates(p, WHITE, 8, first, NULL, 0, defences);
        for (int i = 0; proven && i < n; i++) {
            int q = defences[i].point;
            checked[q] = 1;
            proven = setup_reply(p, q, &line, replies);
        }
        for (int i = 0; proven && i < line.length; i++) {
            int q = line.moves[i];
            if (checked[q] || p->board[q]) continue;
            checked[q] = 1;
            proven = setup_reply(p, q, &line, replies);
        }
    }
    for (int q = 0; proven && q < BOARD_CELLS; q++) {
        if (p->board[q] || checked[q]) continue;
        proven = setup_reply(p, q, ordered ? &line : NULL, replies);
    }
    set_stone(p, point, BLACK, 0);
    return proven && *replies > 0 && now_ms() < proof_end;
}

static int black_setup(WhitePosition *p, int *replies, int max_tries) {
    if (p->occupied >= BOARD_CELLS - 2 || p->count[WHITE][WIN1]) return -1;
    Ranked attacks[MAX_BRANCH];
    int n = candidates(p, BLACK, max_tries, -1, NULL, 0, attacks);
    for (int i = 0; i < n && now_ms() < proof_end && proof_nodes < vcf_cap; i++) {
        int q = attacks[i].point;
        if (p->threat[BLACK][q] >= OPEN3 && setup_wins(p, q, replies, 0)) return q;
    }
    return -1;
}

/* Order setup moves by the threats they actually create. A closed three
 * may be the best way to join two later fours, so keep those starts too. */
static int setup_by_continuations(WhitePosition *p, int *replies, int ordered) {
    if (p->occupied >= BOARD_CELLS - 2 || p->count[WHITE][WIN1]) return -1;
    enum { SETUP_CANDIDATES = 30 };
    Ranked attacks[SETUP_CANDIDATES];
    int n = 0;
    for (int q = 0; q < BOARD_CELLS; q++) {
        if ((q & 15) == 0 && now_ms() >= proof_end) return -1;
        int threat = p->threat[BLACK][q];
        if (p->board[q] || (threat < BUILD && p->threat[WHITE][q] < OPEN3) ||
            !legal(p, q, BLACK)) continue;
        set_stone(p, q, BLACK, 1);
        const int *counts = p->count[BLACK];
        int order = p->count[WHITE][WIN1] ? 0 :
                    200 * counts[WIN1] + 48 * counts[FORK4] + 24 * counts[FOUR3] +
                    9 * counts[FOUR1] + 2 * counts[OPEN3] + threat;
        set_stone(p, q, BLACK, 0);
        if (!order || (n == SETUP_CANDIDATES && order <= attacks[n - 1].order)) continue;
        int i = n < SETUP_CANDIDATES ? n++ : n - 1;
        for (; i > 0 && order > attacks[i - 1].order; i--) attacks[i] = attacks[i - 1];
        attacks[i] = (Ranked){q, order};
    }
    for (int i = 0; i < n && now_ms() < proof_end && proof_nodes < vcf_cap; i++)
        if (setup_wins(p, attacks[i].point, replies, ordered)) return attacks[i].point;
    return -1;
}

static int counter_root(WhitePosition *p, int chosen, const Ranked *moves, int n,
                        double hard_end, int mode, int trace, SearchStats *stats) {
    int forks = p->count[BLACK][FOUR1] + p->count[BLACK][FOUR3] + p->count[BLACK][FORK4];
    if ((mode == 1 && forks < 2) || now_ms() >= hard_end) return chosen;
    proof_end = hard_end;
    proof_use_time = 1;
    vcf_cap = mode >= 2 ? 7500 : 3500;
    proof_nodes = 0;
    FourLine line = {{0}, 0};
    set_stone(p, chosen, WHITE, 1);
    int refuted = prove_fours(p, BLACK, PROOF_STEPS, NULL, &line, 0);
    int setup = -1, replies = 0;
    if (mode >= 2 && !refuted)
        setup = mode >= 3 ? setup_by_continuations(p, &replies, mode == 4)
                          : black_setup(p, &replies, 12);
    set_stone(p, chosen, WHITE, 0);
    if (!refuted && setup < 0) return chosen;
    if (setup >= 0) {
        stats->black_setups++;
        if (trace) fprintf(stderr, "BLACKSETUP %d %d %d\n", chosen, setup, replies);
    }
    stats->counter_dropped++;
    for (int i = 0; i < n && now_ms() < hard_end; i++) {
        int q = moves[i].point;
        if (q == chosen) continue;
        set_stone(p, q, WHITE, 1);
        proof_nodes = 0;
        int replayed = refuted && replay_black_line(p, &line, 0);
        int loses = replayed || vcf_proof(p, BLACK, PROOF_STEPS, NULL);
        if (!loses && setup >= 0 && !p->board[setup] && legal(p, setup, BLACK))
            loses = setup_wins(p, setup, &replies, mode == 4);
        set_stone(p, q, WHITE, 0);
        if (!loses && proof_nodes <= vcf_cap && now_ms() < hard_end) {
            stats->score = 0;
            stats->depth = 0;
            stats->audit_changed++;
            if (trace) fprintf(stderr, "AUDITMOVE %d %d\n", chosen, q);
            return q;
        }
        if (loses) stats->counter_dropped++;
        if (replayed) stats->replayed_proofs++;
    }
    return chosen;
}

#if BLACK_PROOF
/* The black search uses the same rules as the white search. Recheck the
 * chosen move for an actual white four-chain before replacing it. */
static int defend_black(WhitePosition *p, int best, const Ranked *moves, int count,
                        double end, SearchStats *stats) {
    if (best < 0 || now_ms() >= end) return best;
    proof_end = end;
    proof_use_time = 1;
    vcf_cap = 5000;
    proof_nodes = 0;
    set_stone(p, best, BLACK, 1);
    int refuted = vcf_proof(p, WHITE, 8, NULL);
    set_stone(p, best, BLACK, 0);
    if (!refuted) return best;
    ++stats->counter_dropped;
    for (int i = 0; i < count && now_ms() < end; ++i) {
        int q = moves[i].point;
        if (q == best || p->board[q] || !legal(p, q, BLACK)) continue;
        set_stone(p, q, BLACK, 1);
        proof_nodes = 0;
        refuted = vcf_proof(p, WHITE, 8, NULL);
        set_stone(p, q, BLACK, 0);
        if (refuted) ++stats->counter_dropped;
        else if (proof_nodes <= vcf_cap && now_ms() < end) {
            ++stats->audit_changed;
            stats->depth = 0;
            stats->score = 0;
            return q;
        }
    }
    return best;
}
#endif

static int course_perpendicular;
#if defined(ROOT_SCORE_ORDER) && ROOT_SCORE_ORDER == 2
static int opening_white_unaligned;
#endif
void course_shape(int n,const int *h) {
    course_perpendicular=0;
#if defined(ROOT_SCORE_ORDER) && ROOT_SCORE_ORDER == 2
    opening_white_unaligned = 0;
    if (n >= 4 && h[1] >= 0 && h[1] < BOARD_CELLS && h[3] >= 0 && h[3] < BOARD_CELLS) {
        int dr = abs(row_of(h[1]) - row_of(h[3]));
        int dc = abs(col_of(h[1]) - col_of(h[3]));
        opening_white_unaligned = dr && dc && dr != dc;
    }
#endif
    if(n<3 || h[0]<0 || h[0]>=225 || h[1]<0 || h[1]>=225 || h[2]<0 || h[2]>=225)return;
    int a=row_of(h[1])-row_of(h[0]), b=col_of(h[1])-col_of(h[0]);
    int c=row_of(h[2])-row_of(h[0]), d=col_of(h[2])-col_of(h[0]);
    if(a*c+b*d==0 && (a*d-b*c)!=0) course_perpendicular=1;
}
/* Prefer a connected development when quiet white options
 * are close. Threat replies keep the same allowance. */
static int white_link_bonus(const WhitePosition *p, int point) {
    if (p->threat[BLACK][point] >= OPEN3 || p->threat[WHITE][point] >= OPEN3)
        return 600;
    int links = 0;
    for (int axis = 0; axis < 4; ++axis) {
        const Ray *ray = &rays[ray_id[point][axis]];
        int offset = ray_offset[point][axis];
        for (int step = -1; step <= 1; step += 2) {
            for (int distance = 1; distance <= 3; ++distance) {
                int visit = offset + step * distance;
                if (visit < 0 || visit >= ray->len) break;
                int color = p->board[ray->cell[visit]];
                if (!color) continue;
                if (color == WHITE) links += distance < 3 ? 2 : 1;
                break;
            }
        }
    }
    return 280 * (links < 4 ? links : 4);
}

static int course_transform(int q,int flags) {
    int r=row_of(q), c=col_of(q);
    if(flags&4){int t=r;r=c;c=t;}
    if(flags&1)r=14-r;
    if(flags&2)c=14-c;
    return cell_of(r,c);
}

/* The two opening stones can leave a reflection of the board intact.
 * Keep one representative of each exact orbit, in normal root order. */
static int distinct_opening_roots(const WhitePosition *p, Ranked *moves, int n) {
    unsigned symmetries = 1;
    for (int mode = 1; mode < 8; ++mode) {
        int preserved = 1;
        for (int point = 0; point < BOARD_CELLS; ++point) {
            int color = p->board[point];
            if (color && p->board[course_transform(point, mode)] != color) {
                preserved = 0;
                break;
            }
        }
        if (preserved) symmetries |= 1u << mode;
    }
    uint8_t seen[BOARD_CELLS] = {0};
    int distinct = 0;
    for (int i = 0; i < n; ++i) {
        int point = moves[i].point;
        if (seen[point]) continue;
        moves[distinct++] = moves[i];
        for (int mode = 0; mode < 8; ++mode) {
            if (symmetries & (1u << mode))
                seen[course_transform(point, mode)] = 1;
        }
    }
    return distinct;
}


/* A fixed seed reproduces the ordering of the same position. By default
 * the process picks a seed once. Unequal priorities keep their order. */
static unsigned long opening_seed(void) {
    static unsigned long saved;
    if (saved) return saved;
    const char *requested = getenv("RENJU_OPENING_SEED");
    if (requested && *requested) {
        char *end;
        unsigned long value = strtoul(requested, &end, 10);
        if (!*end && value && value <= 0x7fffffffUL) saved = value;
    }
    if (!saved) {
        uint64_t state = UINT64_C(0x81ac3318) ^ (uint64_t)clock();
#ifdef UINTPTR_MAX
        /* A coarse wall clock can assign the same tick to several
         * processes. Include local stack placement in the default seed. */
        state ^= (uint64_t)(uintptr_t)&state;
#endif
#ifdef TIME_UTC
        struct timespec stamp;
        if (timespec_get(&stamp, TIME_UTC) == TIME_UTC)
            state ^= ((uint64_t)stamp.tv_sec << 32) ^ (uint64_t)stamp.tv_nsec;
#endif
        saved = (unsigned long)(hash_next(&state) & UINT64_C(0x7fffffff));
        if (!saved) saved = 1;
    }
    return saved;
}

static int opening_score_margin(int score) {
    /* Preserve at least two thirds of the measured advantage, with a
     * cap on how much can be spent on any one alternative. */
    int margin = score / 3;
    if (margin < 700) return 700;
    return margin < 3500 ? margin : 3500;
}

static int white_has_two_attack_lines(WhitePosition *p, double limit) {
    unsigned confirmed = 0;
    for (int q = 0; q < BOARD_CELLS; ++q) {
        if (p->board[q] || p->threat[WHITE][q] != OPEN3) continue;
        if (now_ms() >= limit) return -1;
        unsigned new_lines = 0;
        for (int axis = 0; axis < 4; ++axis)
            if (p->category[WHITE][q][axis] == OPEN_THREE) new_lines |= 1u << axis;
        new_lines &= ~confirmed;
        if (!new_lines) continue;

        set_stone(p, q, WHITE, 1);
        if (!p->count[BLACK][WIN1] && p->count[WHITE][FORK4]) {
            for (int axis = 0; axis < 4; ++axis) {
                if (!(new_lines & (1u << axis))) continue;
                const Ray *line = &rays[ray_id[q][axis]];
                for (int i = 0; i < line->len; ++i) {
                    int r = line->cell[i];
                    if (p->board[r] || p->category[WHITE][r][axis] != OPEN_FOUR ||
                        p->threat[WHITE][r] != FORK4) continue;
                    confirmed |= 1u << axis;
                    break;
                }
            }
        }
        set_stone(p, q, WHITE, 0);
        if (confirmed & (confirmed - 1)) return 1;
    }
    return 0;
}

static int black_four_endings(WhitePosition *p, int move, double end, int require_fork) {
    uint64_t endings[POINT_WORDS] = {0};
    set_stone(p, move, BLACK, 1);
    /* A live five changes whose reply is forced. Leave that case to
     * the existing tactical search, without comparing quiet support. */
    if (p->count[BLACK][WIN1] || p->count[WHITE][WIN1] ||
        (require_fork && !fork_points(p, BLACK, NULL))) {
        set_stone(p, move, BLACK, 0);
        return -1;
    }
    for (int q = next_point(p->four_candidates[BLACK], 0); q < BOARD_CELLS;
         q = next_point(p->four_candidates[BLACK], q + 1)) {
        if (now_ms() >= end) {
            set_stone(p, move, BLACK, 0);
            return -1;
        }
        if (p->threat[BLACK][q] >= WIN1 || !legal(p, q, BLACK)) continue;
        set_stone(p, q, BLACK, 1);
        if (!p->count[WHITE][WIN1])
            for (int word = 0; word < POINT_WORDS; ++word)
                endings[word] |= p->winning_points[BLACK][word];
        set_stone(p, q, BLACK, 0);
    }
    set_stone(p, move, BLACK, 0);
    if (now_ms() >= end) return -1;
    int count = 0;
    for (int word = 0; word < POINT_WORDS; ++word)
        for (uint64_t bits = endings[word]; bits; bits &= bits - 1) ++count;
    return count;
}

static int diagonal_opening_contact(const WhitePosition *p) {
    int black = -1, white = -1;
    for (int q = 0; q < BOARD_CELLS; ++q) {
        if (p->board[q] == BLACK) black = q;
        if (p->board[q] == WHITE) white = q;
    }
    return black >= 0 && white >= 0 && abs(row_of(black) - row_of(white)) == 1 &&
           abs(col_of(black) - col_of(white)) == 1;
}

int white_choose_move(const int8_t *board, int side, int ms, const EngineConfig *cfg,
                      SearchStats *stats) {
    double start = now_ms();
#if STRATEGIC_SEARCH
    strategic_root = side == WHITE;
#endif
    white_init();
    /* A new generation invalidates every old entry. Clear on wrap before
     * generation 1 is reused. Entries never carry scores across turns. */
    advance_cache();
    WhitePosition p;
    clear_position(&p);
    for (int i = 0; i < BOARD_CELLS; i++) if (board[i]) set_stone(&p, i, board[i], 1);
    /* Multiple four-making placements change what quiet development is worth.
     * Assess the actual board once and keep the policy fixed through search. */
    contested_development = 0;
    if (side == WHITE && p.occupied <= 17) {
        const uint64_t *fours = p.four_candidates[BLACK];
        int legal_fours = 0;
        for (int q = next_point(fours, 0); q < BOARD_CELLS && legal_fours < 2;
             q = next_point(fours, q + 1)) {
            if (p.threat[BLACK][q] != WIN1 && legal(&p, q, BLACK)) ++legal_fours;
        }
        contested_development = legal_fours >= 2;
    }
    EngineConfig local;
    if (side==WHITE && !cfg->white_label && !cfg->white_probe && course_perpendicular) {
        local=*cfg;
        local.white_pressure=105; local.white_defense=95;
        local.white_root_extra=8; local.white_width=10;
        local.white_risk=150;
        local.white_adaptive=4;local.white_cover=1;
        local.white_tactical=2; local.white_history=0; local.white_replay=0;
        local.white_vct=0; local.white_quiet=4;
        local.white_counter=3; local.white_node_limit=180000;
        cfg=&local;
    }
    if(side==WHITE && !cfg->white_label && !cfg->white_probe && !course_perpendicular &&
       p.occupied>=5 && p.occupied<=17) {
        local=*cfg;
        local.white_adaptive=4;
        local.white_history=1;
        local.white_cover=1;
        local.white_replay=1;
        cfg=&local;
    }
    if (side == WHITE && !cfg->white_label && !cfg->white_probe &&
        p.occupied >= 5 && p.occupied <= 19) {
        int sharp = p.count[BLACK][FOUR1] + p.count[BLACK][FOUR3] +
                    p.count[BLACK][FORK4] + p.count[BLACK][OPEN3];
        if (sharp >= 2) {
            local = *cfg;
            local.white_counter = 4;
            if (local.white_node_limit == 180000) local.white_node_limit = 820000;
            cfg = &local;
        }
    }
    if (side == WHITE && !course_perpendicular && !cfg->white_label &&
        !cfg->white_probe && p.occupied >= 3 && p.occupied <= 17) {
        int active = p.count[BLACK][OPEN3] + p.count[BLACK][DOUBLE3] +
                     p.count[BLACK][FOUR1] + p.count[BLACK][FOUR3];
        local = *cfg;
        local.white_pressure += 12 + (active >= 2 ? 14 : 0);
        local.white_defense += active > 0 ? 15 : 5;
        cfg = &local;
    }
#if STRATEGIC_SEARCH == 2
    if (side == WHITE && !cfg->white_label && !cfg->white_probe && p.occupied <= 17) {
        local = *cfg;
        local.white_adaptive = 4;
        local.white_node_limit = 0;
        local.white_root_extra = 6;
        local.white_width = 10;
        local.white_counter = 4;
        local.white_history = 1;
        cfg = &local;
    }
#endif
#if TACTICAL_REUSE
    if (side == WHITE && !cfg->white_label && !cfg->white_probe && p.occupied >= 9 &&
        p.count[WHITE][OPEN3] + p.count[WHITE][DOUBLE3] + p.count[WHITE][FOUR3] >= 2) {
        local = *cfg;
        if (!local.white_vct) local.white_vct = TACTICAL_REUSE;
        cfg = &local;
    }
#endif
    pressure = cfg->white_pressure;
    quiet_depth = cfg->white_quiet;
    width = cfg->white_width;
    tactical = cfg->white_tactical;
    defense_weight = cfg->white_defense > 0 ? cfg->white_defense : 100;
#if FAST_TRAVERSAL
    for (int a = QUIET; a < TYPES; ++a) for (int b = QUIET; b < TYPES; ++b)
        quiet_order[a][b] = 9 * value[a] + 7 * value[b] * defense_weight / 100;
#endif
    extend_level = cfg->white_extend;
    guard_level = cfg->white_guard;
    cover_level = cfg->white_cover;
    replay_level = cfg->white_replay;
    covered_defenses = 0;
    risk_weight = cfg->white_risk;
    eval_level = cfg->white_eval;
    shape_eval = (side == WHITE && !course_perpendicular && p.occupied >= 3);
    memset(forced_table, 0, sizeof forced_table);
    leaf_budget = cfg->white_leafvcf;
    /* Cutoffs reached under a mutable proof quota are context-dependent. */
    use_tactical_cache = side == WHITE && p.occupied >= 15 &&
                         !cfg->white_leafvcf && !LEAF_DEFENCE;
    lmr_mode = cfg->white_lmr;
    quiet_pvs = cfg->white_pvs_cut;
    history_enabled = cfg->white_history;
    if (history_enabled) {
        memset(cutoff_history, 0, sizeof(cutoff_history));
        memset(cutoff_moves, 0xff, sizeof(cutoff_moves));
    }
    node_limit = (uint64_t)cfg->white_node_limit;
#if LEAF_DEFENCE
    leaf_defence_nodes = 0;
#endif
#if TURN_MEMORY
    const int policy[] = {side, pressure, quiet_depth, width, tactical, defense_weight,
        extend_level, cover_level, risk_weight, eval_level, shape_eval, lmr_mode, quiet_pvs,
        history_enabled, cfg->white_leafvcf, cfg->white_label, cfg->white_probe};
    search_domain = UINT64_C(14695981039346656037);
    for (size_t i = 0; i < sizeof(policy) / sizeof(*policy); ++i)
        search_domain = (search_domain ^ (uint64_t)policy[i]) * UINT64_C(1099511628211);
    if (leaf_budget || LEAF_DEFENCE || cfg->white_label || cfg->white_probe ||
        (TURN_MEMORY == 2 && side == WHITE))
        search_domain ^= UINT64_C(0x558db1db8d1ea909) * tt_epoch;
    persistent_hits = 0;
#endif
    vcf_cap = 4000;
    proof_use_time = 1;
    deadline = start + (ms > 45 ? ms - 40 : ms / 2.0);
    nodes = 0;
    stop = 0;
    int opp = 3 - side;
    if (cfg->white_probe && side == WHITE) {
        int point = cfg->white_probe - 1;
        Ranked move = {point, 0};
        int probe = point >= 0 && point < BOARD_CELLS && !p.board[point];
        int mode = cfg->white_counter >= 2 ? cfg->white_counter : 2;
        int best_probe = -1;
        if (probe && cfg->white_probe_start) {
            int first = cfg->white_probe_start - 1, replies = 0, proved = 0;
            proof_end = deadline;
            vcf_cap = 7500;
            proof_nodes = 0;
            set_stone(&p, point, WHITE, 1);
            if (first >= 0 && first < BOARD_CELLS && !p.board[first] && legal(&p, first, BLACK))
                proved = setup_wins(&p, first, &replies, mode == 4);
            set_stone(&p, point, WHITE, 0);
            fprintf(stderr, "FORCEDSETUP %d %d %d %d %d\n",
                    point, first, proved, replies, proof_nodes);
            best_probe = point;
        } else if (probe) {
            best_probe = counter_root(&p, point, &move, 1, deadline, mode, 1, stats);
        }
        stats->move = best_probe;
        stats->elapsed_ms = now_ms() - start;
        return best_probe;
    }
    int best = win_point(&p, side);
    if (best >= 0) { stats->score = SEARCH_WIN; goto finished; }
    best = win_point(&p, opp);
    if (best >= 0 && legal(&p, best, side)) goto finished;
    if (!p.occupied) { best = cell_of(7, 7); goto finished; }
    Ranked moves[MAX_BRANCH];
    int danger[3];
    int threatened = tactical &&
                     (fork_points(&p, opp, danger) || four_three_points(&p, opp, danger));
    int cap = width * 2 + cfg->white_root_extra;
    if (cfg->white_root_rank && cap < width * 2 + 8) cap = width * 2 + 8;
    if (cap > MAX_BRANCH - 3) cap = MAX_BRANCH - 3;
    int adaptive = side == WHITE && !cfg->white_label ? cfg->white_adaptive : 0;
    /* Peak opening trial: pay for broad shallow screening only in the
     * first six white decisions. Keep the established 28-move root later. */
    if (adaptive == 4) adaptive = p.occupied <= 11 ? 2 : 0;
    int opening = p.occupied <= 15;
    int forcing = p.count[opp][FOUR1] + p.count[opp][FOUR3] + p.count[opp][FORK4];
    /* Connected development is useful while the opponent still
     * needs to build an attack. Keep the tactical score intact
     * when several forcing moves already threaten the board. */
    int link_bias = side == WHITE && !threatened && forcing < 2 &&
                    p.occupied >= 5 && p.occupied <= 13;
    int wide = adaptive >= 2 || (adaptive && (opening || threatened || forcing >= 2));
    int n = candidates(&p, side, wide ? MAX_BRANCH - 3 : cap, cfg->opening_prior - 1,
                       threatened ? danger : NULL, 0, moves);
    if (side == BLACK && p.occupied == 2 && cfg->opening_prior > 0)
        n = distinct_opening_roots(&p, moves, n);
    if (!n) { best = -1; goto finished; }
#if defined(JOIN_BLOCK) && JOIN_BLOCK >= 3
    if (cfg->opening_choice_count > 0) {
#if JOIN_BLOCK == 4
        Ranked backups[5];
        int backup_count = n < 5 ? n : 5;
        memcpy(backups, moves, (size_t)backup_count * sizeof(*backups));
#endif
        n = cfg->opening_choice_count;
        for (int i = 0; i < n; ++i) moves[i] = (Ranked){cfg->opening_choices[i], 0};
#if JOIN_BLOCK == 4
        /* Include replies the regular ordering rates highly even when they
         * do not directly cross the two opening stones. */
        for (int i = 0; i < backup_count; ++i) {
            int seen = 0;
            for (int j = 0; j < n; ++j) seen |= moves[j].point == backups[i].point;
            if (!seen) moves[n++] = backups[i];
        }
#endif
        adaptive = 0;
    }
#endif
    if (cfg->white_label) {
        int offset = cfg->white_label_start;
        if (offset < 0 || offset >= n) {
            best = moves[0].point;
            fprintf(stderr, "LABELDONE %d 0 0\n", cfg->max_depth);
            goto finished;
        }
        int count = n - offset;
        if (cfg->white_label_limit > 0 && cfg->white_label_limit < count)
            count = cfg->white_label_limit;
        best = label_root(&p, side, moves + offset, count, cfg->max_depth, stats);
        goto finished;
    }
#if defined(LEARNED_ROOT_ORDER) && LEARNED_ROOT_ORDER
    if (side == WHITE && p.occupied >= 5 && p.occupied <= 35 && !threatened)
        rank_root(&p, side, moves, n, 1, NULL);
    else
#endif
    if (adaptive == 3) {
        rank_root(&p, side, moves, n, 1, threatened ? danger : NULL);
    } else if (cfg->white_root_rank) {
        rank_root(&p, side, moves, n, cfg->white_root_rank, threatened ? danger : NULL);
        if (n > width * 2) n = width * 2;
    }
    if (side == WHITE && cfg->white_rescue && p.occupied < BOARD_CELLS - 3)
        n = rescue_root(&p, moves, n, ms, cfg->white_rescue, stats);
    else
        n = white_guard_root(&p, moves, n, ms, stats);
    if (cfg->root_trace) {
        fputs("ROOT", stderr);
        for (int i = 0; i < n; i++) fprintf(stderr, " %d", moves[i].point);
        fputc('\n', stderr);
    }
    best = moves[0].point;
#if BLACK_PROOF
    if (side == BLACK && ms >= 250 && p.occupied >= 6 &&
        p.count[BLACK][FOUR1] + p.count[BLACK][FOUR3] + p.count[BLACK][FORK4] > 0) {
        int win = -1;
        proof_end = start + ms * 0.10;
        if (proof_end > deadline) proof_end = deadline;
        proof_nodes = 0;
        vcf_cap = 6500;
        FourLine line = {{0}, 0};
        if (prove_fours(&p, BLACK, 9, &win, &line, 0)) {
            best = win;
            if (ms >= 250 && line.length > 1) {
                double refine_end = now_ms() + 12.0;
                if (refine_end < proof_end) proof_end = refine_end;
                if (proof_nodes + 700 < vcf_cap) vcf_cap = proof_nodes + 700;
                int length = line.length;
                for (int depth = 1; depth < length && proof_nodes < vcf_cap &&
                     now_ms() < proof_end; ++depth) {
                    int shorter = -1;
                    if (!vcf_proof(&p, BLACK, depth, &shorter)) continue;
                    best = shorter;
                    length = depth;
                    break;
                }
                uint64_t random = p.hash ^ opening_seed();
                unsigned shares = 1;
                int reference = best;
                for (int q = 0; q < BOARD_CELLS && proof_nodes < vcf_cap &&
                     now_ms() < proof_end; ++q) {
                    if (q == reference || p.board[q] || p.threat[BLACK][q] < FOUR1) continue;
                    if (prove_fours_from(&p, BLACK, length, NULL, NULL, 0, q) &&
                        hash_next(&random) % ++shares == 0) best = q;
                }
                if (cfg->root_trace)
                    fprintf(stderr, "ROOTPROOFSHORT %d %d %d %d %u\n",
                            win, best, line.length, length, shares);
            }
            stats->used_root_vcf = 1;
            stats->score = SEARCH_WIN;
            goto finished;
        }
    }
#endif
    if (tactical >= 2 && side == WHITE && p.occupied >= 6) {
        proof_nodes = 0;
        proof_end = start + ms * 0.10;
        vcf_cap = 4000;
        int win = -1;
        FourLine line = {{0}, 0};
        if (prove_fours(&p, WHITE, 8, &win, &line, 0)) {
            best = win;
            if (ms >= 250 && line.length > 1) {
                double refine_end = now_ms() + 12.0;
                if (refine_end < proof_end) proof_end = refine_end;
                if (proof_nodes + 700 < vcf_cap) vcf_cap = proof_nodes + 700;
                int length = line.length;
                for (int depth = 1; depth < length && proof_nodes < vcf_cap &&
                     now_ms() < proof_end; ++depth) {
                    int shorter = -1;
                    if (!vcf_proof(&p, WHITE, depth, &shorter)) continue;
                    best = shorter;
                    length = depth;
                    break;
                }
                uint64_t random = p.hash ^ opening_seed();
                unsigned shares = 1;
                int reference = best;
                for (int q = 0; q < BOARD_CELLS && proof_nodes < vcf_cap &&
                     now_ms() < proof_end; ++q) {
                    if (q == reference || p.board[q] || p.threat[WHITE][q] < FOUR1) continue;
                    if (prove_fours_from(&p, WHITE, length, NULL, NULL, 0, q) &&
                        hash_next(&random) % ++shares == 0) best = q;
                }
                if (cfg->root_trace)
                    fprintf(stderr, "ROOTWHITEPROOFSHORT %d %d %d %d %u\n",
                            win, best, line.length, length, shares);
            }
            stats->used_root_vcf = 1;
            stats->score = SEARCH_WIN;
            goto finished;
        }
        for (int i = 0; i < n && now_ms() < proof_end && proof_nodes <= 4000; i++) {
            int point = moves[i].point;
            int type = p.threat[WHITE][point];
            if ((type == OPEN3 || type == DOUBLE3) && white_three(&p, point)) {
                best = point;
                stats->forcing_win = 1;
                stats->score = SEARCH_WIN - 7;
                goto finished;
            }
        }
    }
    if (cfg->white_vct && side == WHITE && p.occupied >= 8 && p.occupied < BOARD_CELLS - 3) {
        proof_nodes = 0;
        proof_end = now_ms() + ms * (cfg->white_vct == 2 ? 0.15 : 0.07);
        if (proof_end > deadline) proof_end = deadline;
        vcf_cap = cfg->white_vct == 2 ? 11000 : 5000;
        for (int i = 0; i < n && now_ms() < proof_end && proof_nodes <= vcf_cap; i++) {
            int point = moves[i].point;
            if (p.threat[WHITE][point] < OPEN3) continue;
            if (prove_white_vct(&p, point, cfg->white_vct + 2)) {
                best = point;
                stats->short_proof = 3;
                stats->score = SEARCH_WIN - 10;
                goto finished;
            }
        }
    }
    double hard_end = deadline;
#if BLACK_PROOF
    int audit_black = side == BLACK && p.occupied >= 8 && ms >= 700 &&
                      (forcing >= 1 || p.count[WHITE][OPEN3] >= 2 || p.count[WHITE][DOUBLE3]);
    if (audit_black) deadline -= ms * 0.055;
#endif
    int audit = side == WHITE && ms >= 200 &&
                ((cfg->white_counter == 1 && forcing >= 2) ||
                 (cfg->white_counter >= 2 && p.occupied >= (cfg->white_counter == 4 ? 5 : 9) &&
                  (forcing >= 1 || p.count[BLACK][OPEN3] >= (cfg->white_counter == 4 ? 2 : 3))));
    if (audit) {
        double reserve = cfg->white_counter == 4 ? (ms < 1600 ? 0.12 * ms : 240)
                         : cfg->white_counter == 2 ? (ms < 1600 ? 0.06 * ms : 96)
                                                   : (ms < 1600 ? 0.04 * ms : 64);
        /* Most early probes check a single threat and stop. Spend
         * that part of the clock in minimax, and reserve the
         * full proof allowance for compound or later attacks. */
        if (cfg->white_counter == 4 && p.occupied <= 17 && forcing <= 1 &&
            !p.count[BLACK][FOUR3] && !p.count[BLACK][FORK4] &&
            p.count[BLACK][OPEN3] <= 2) {
            double early_reserve = ms * (forcing ? 0.065 : 0.04);
            if (early_reserve < reserve) reserve = early_reserve;
        }
        deadline -= reserve;
        if (cfg->root_trace) fprintf(stderr, "AUDITCLOCK %.1f\n", reserve);
    }
#if ROOT_ESCAPE
    int escape_tried = 0;
#endif
#if defined(ROOT_ASPIRATION) && ROOT_ASPIRATION
    int previous_change = 0;
#endif
    const int repertoire = side == BLACK && p.occupied >= 2 && p.occupied <= 10 &&
                           !threatened && forcing <= 2 && ms >= 900;
    const int repertoire_floor = forcing ? 20000 : 700;
    const int compare_opening_pair = repertoire && p.occupied == 2 && diagonal_opening_contact(&p);
    int previous_opening_exact[BOARD_CELLS] = {0};
    uint8_t early_opening_sound[BOARD_CELLS] = {0};
    const int white_plans = side == WHITE && p.occupied >= 7 && p.occupied <= 13 &&
                            !threatened && forcing <= 1 && ms >= 900 &&
                            p.count[BLACK][OPEN3] >= 4 && !p.count[WHITE][FOUR1];
    const int contested_lanes = side == WHITE && !threatened && ms >= 900 &&
        p.occupied >= 11 && p.occupied <= 15 && forcing == 2 && p.count[BLACK][FOUR1] == 2 &&
        p.count[BLACK][OPEN3] >= 4 && !p.count[WHITE][FOUR1];
    uint8_t compare_white[BOARD_CELLS] = {0};
    uint8_t near_depth[BOARD_CELLS] = {0};
    int earlier_black_bounds[BOARD_CELLS];
    int earlier_black_lead = 0;
    int alternate = -1, alternate_score = 0, alternate_depth = 0;
    uint8_t weak_at_root[BOARD_CELLS] = {0};
    int lane_bias[BOARD_CELLS] = {0};
    uint8_t guarded_lanes[BOARD_CELLS] = {0};
    int open_lane_count = 0;
    uint64_t open_replies[BOARD_CELLS][POINT_WORDS] = {{0}};
    /* A block which removes a complete attacking lane is useful even
     * without making a counter-threat. Count only legal Black placements,
     * using the same incremental map as the normal tactical search. */
    if (side == WHITE && p.occupied >= 5 && p.occupied <= 17 &&
        p.count[BLACK][OPEN3] >= 4 && !threatened) {
        int before = 0;
        int previous_balance = p.cross_total[WHITE] - p.cross_total[BLACK];
        for (int q = 0; q < BOARD_CELLS; ++q)
            before += !p.board[q] && p.threat[BLACK][q] == OPEN3 && legal(&p, q, BLACK);
        open_lane_count = before;
        for (int i = 0; i < n; ++i) {
            if (now_ms() >= deadline) break;
            int q = moves[i].point, after = 0;
            set_stone(&p, q, WHITE, 1);
            for (int x = 0; x < BOARD_CELLS; ++x) {
                if (p.board[x] || p.threat[BLACK][x] != OPEN3 || !legal(&p, x, BLACK)) continue;
                ++after;
                if (white_plans || contested_lanes)
                    open_replies[q][x >> 6] |= UINT64_C(1) << (x & 63);
            }
            /* Existing threat counts may tie when one move keeps
             * more intersecting follow-ups available. Give a capped
             * tie-break to those real connections if White can attack. */
            int gain = p.cross_total[WHITE] - p.cross_total[BLACK] - previous_balance;
            if (gain > 0 && !p.count[BLACK][WIN1] &&
                (p.count[WHITE][OPEN3] || p.count[WHITE][DOUBLE3] ||
                 p.count[WHITE][FOUR1] || p.count[WHITE][FOUR3] || p.count[WHITE][FORK4]))
                lane_bias[q] = 2 * (gain < 750 ? gain : 750);
            set_stone(&p, q, WHITE, 0);
            int blocked = before - after;
            if (p.occupied >= 6 && blocked >= 2) {
                lane_bias[q] += 460 * (blocked < 5 ? blocked : 5);
                guarded_lanes[q] = (uint8_t)blocked;
            }
        }
    }
    int prior_value[BOARD_CELLS];
    uint64_t prior_effort[BOARD_CELLS] = {0};
    for (int q = 0; q < BOARD_CELLS; ++q) prior_value[q] = -SEARCH_INF;
    uint8_t counter_lines[BOARD_CELLS] = {0};
    int counters = 0;
    if (side == WHITE && p.occupied >= 7 && p.occupied <= 15 &&
        p.count[BLACK][OPEN3] >= 4 && p.count[WHITE][FOUR1] && !threatened && ms >= 900) {
        double limit = now_ms() + 12.0;
        if (limit > deadline) limit = deadline;
        for (int i = 0; i < n && now_ms() < limit; ++i) {
            int q = moves[i].point;
            set_stone(&p, q, WHITE, 1);
            int check = white_has_two_attack_lines(&p, limit);
            set_stone(&p, q, WHITE, 0);
            if (check < 0) break;
            counter_lines[q] = (uint8_t)check;
            counters += check;
        }
    }
    int previous_full_lead = -1, lead_layers = 0, deferred = -1;
    int defense_lead = -1, defense_alternative = -1;
    const int order_guards = side == WHITE && !threatened && !counters && forcing <= 1 &&
                             p.occupied >= 11 && p.occupied <= 15 && open_lane_count >= 6;
    int defense_depth = 0, defense_score = 0;
    int retry_full = 0;
    for (int d = 1; d <= cfg->max_depth && now_ms() < deadline; d++) {
        int alpha = -SEARCH_INF, index = 0, done = 0;
        uint64_t effort[MAX_BRANCH];
        int scores[MAX_BRANCH];
        uint8_t exact[MAX_BRANCH];
        int full = adaptive >= 2 && d == 2;
        if (order_guards && !retry_full && d >= 9 && stats->depth == d - 1 &&
            stats->score < -4500 && stats->score > -SEARCH_WIN_THRESHOLD &&
            guarded_lanes[moves[0].point] < 3) {
            /* Preserve the principal. Search two alternatives that close
             * actual Black lanes while the clock can still compare them. */
            for (int slot = 1; slot < n && slot <= 2; ++slot) {
                int pick = -1, priority = -SEARCH_INF;
                for (int j = slot; j < n; ++j) {
                    int q = moves[j].point;
                    if (guarded_lanes[q] < 3 || prior_value[q] <= -SEARCH_WIN_THRESHOLD) continue;
                    int order = prior_value[q] + 500 * guarded_lanes[q];
                    if (order > priority) { pick = j; priority = order; }
                }
                if (pick < 0) break;
                Ranked guarded = moves[pick];
                memmove(moves + slot + 1, moves + slot, (size_t)(pick - slot) * sizeof(*moves));
                moves[slot] = guarded;
                if (cfg->root_trace)
                    fprintf(stderr, "ROOTGUARDORDER %d %d %d %d\n",
                            d, slot, guarded.point, guarded_lanes[guarded.point]);
            }
        }
        int deep_counter_probe = counters && d >= 10 && stats->score < -12000;
        int probe_leader = !retry_full && (contested_development || deep_counter_probe) &&
                           opening && d >= 7 &&
                           !threatened && stats->depth == d - 1 &&
                           stats->score <= -1500 && stats->score > -SEARCH_WIN_THRESHOLD + 5000;
        int leader_is_upper = 0;
        retry_full = 0;
        for (int i = 0; i < n; i++) {
            int point = moves[i].point;
            int bias = (deep_counter_probe ||
                        (!link_bias && d >= 10 && stats->score < -12000) ||
                        alpha >= SEARCH_WIN_THRESHOLD) ? 0
                       : (!link_bias && d == 9 && stats->score < -12000)
                             ? 500 * (guarded_lanes[point] < 5 ? guarded_lanes[point] : 5)
                             : (link_bias ? white_link_bonus(&p, point) : 0) + lane_bias[point];
            int bound = alpha;
            if (abs(alpha) < SEARCH_WIN_THRESHOLD - bias) bound -= bias;
            /* A near-principal plan deserves an exact score. Use a
             * narrow comparison for only the first few quiet alternatives. */
            if (alpha >= SEARCH_WIN_THRESHOLD && i > 0 && i <= 11 &&
                (alpha < SEARCH_WIN - 2 || p.occupied <= 24)) {
                int win_floor = alpha < SEARCH_WIN - 2 ? alpha - 6 : alpha;
                if (win_floor < SEARCH_WIN_THRESHOLD) win_floor = SEARCH_WIN_THRESHOLD;
                bound = win_floor - 1;
            }
            if (repertoire && d >= 5 && i > 0 && i <= 9 &&
                alpha > repertoire_floor && alpha < SEARCH_WIN_THRESHOLD &&
                p.threat[BLACK][point] <= OPEN3 && p.threat[WHITE][point] <= OPEN3)
                bound -= opening_score_margin(alpha);
            if (white_plans && d >= 6 && i > 0 && compare_white[point] &&
                alpha > -50000 && alpha < SEARCH_WIN_THRESHOLD)
                bound -= 2400;
            uint64_t start_nodes = nodes;
            set_stone(&p, point, side, 1);
            int previous_alpha = alpha;
            int v;
            /* A large horizon drop is often a cheap refutation.
             * Try other moves before finding the leader's exact loss. */
            if (i == 0 && probe_leader) {
                int floor = stats->score - 4500 - bias;
                if (deep_counter_probe) floor -= 6600;
                v = -search(&p, opp, d - 1, -floor, 1 - floor, 1);
                leader_is_upper = !stop && v < floor;
                if (!stop && !leader_is_upper)
                    v = -search(&p, opp, d - 1, -SEARCH_INF, SEARCH_INF, 1);
            } else
#if defined(ROOT_ASPIRATION) && ROOT_ASPIRATION
            if (!bias && !i && !full && d >= 5 && stats->depth == d - 1 &&
                abs(stats->score) < SEARCH_WIN_THRESHOLD) {
                int margin = 1400 + 2 * previous_change;
                int floor = stats->score - margin, ceiling = stats->score + margin;
                v = -search(&p, opp, d - 1, -ceiling, -floor, 1);
                if (!stop && (v <= floor || v >= ceiling))
                    v = -search(&p, opp, d - 1, -SEARCH_INF, SEARCH_INF, 1);
            } else
#endif
            v = full ? -search(&p, opp, d - 1, -SEARCH_INF, SEARCH_INF, 1)
                     : -search(&p, opp, d - 1, i ? -bound - 1 : -SEARCH_INF, -bound, 1);
            if (!full && i && !stop && v > bound)
                v = -search(&p, opp, d - 1, -SEARCH_INF, -bound, 1);
            if (abs(v) < SEARCH_WIN_THRESHOLD - bias) v += bias;
            set_stone(&p, point, side, 0);
            if (stop) break;
            effort[i] = nodes - start_nodes;
            scores[i] = v;
            exact[i] = (uint8_t)(full || (i == 0 ? !leader_is_upper : v > bound + bias));
            if (cfg->root_trace)
                fprintf(stderr, "ROOTSCORE %d %d %d %s\n", d, point, v,
                        alternate_depth || repertoire ? (exact[i] ? "value" : "upper") :
                        (i == 0 && leader_is_upper) || (!full && i && v <= previous_alpha)
                            ? "upper" : "value");
            done++;
            if (v > alpha) { alpha = v; index = i; }
            if (i == 0 && contested_lanes && !deep_counter_probe && leader_is_upper &&
                d >= 10 && stats->depth == d - 1 && guarded_lanes[point]) {
                int first = -1, second = -1;
                for (int j = 1; j < n; ++j) {
                    int q = moves[j].point;
                    if (!guarded_lanes[q] || prior_value[q] < stats->score - 2400 ||
                        memcmp(open_replies[q], open_replies[point], sizeof open_replies[q]) == 0)
                        continue;
                    for (int k = j + 1; k < n; ++k) {
                        int r = moves[k].point;
                        if (!guarded_lanes[r] || prior_value[r] < stats->score - 2400 ||
                            memcmp(open_replies[q], open_replies[r], sizeof open_replies[q]) != 0)
                            continue;
                        if (first >= 0 && prior_value[q] + prior_value[r] <=
                                          prior_value[first] + prior_value[second]) continue;
                        first = q;
                        second = r;
                    }
                }
                if (first >= 0) {
                    if (prior_effort[second] < prior_effort[first] ||
                        (prior_effort[second] == prior_effort[first] && prior_value[second] > prior_value[first])) {
                        int temp = first;
                        first = second;
                        second = temp;
                    }
                    int pair[2] = {first, second};
                    for (int slot = 1; slot <= 2; ++slot) {
                        int j = slot;
                        while (moves[j].point != pair[slot - 1]) ++j;
                        Ranked candidate = moves[j];
                        memmove(moves + slot + 1, moves + slot, (size_t)(j - slot) * sizeof(*moves));
                        moves[slot] = candidate;
                    }
                    /* Bounds choose the search order only. Both candidates
                     * use the original comparison and proof logic below. */
                    if (cfg->root_trace)
                        fprintf(stderr, "ROOTCONTESTEDLANE %d %d %d\n", d, first, second);
                }
            }
            if (i == 0 && n > 1 && deep_counter_probe && stats->depth == d - 1 &&
                v < stats->score - 6000 && v > -SEARCH_WIN_THRESHOLD) {
                for (int slot = 1; slot < n && slot <= 4; ++slot) {
                    int pick = -1, priority = -SEARCH_INF;
                    for (int j = slot; j < n; ++j) {
                        int q = moves[j].point;
                        if (prior_value[q] < stats->score - 2600) continue;
                        int order = prior_value[q] + 900 * counter_lines[q];
                        if (order > priority) { pick = j; priority = order; }
                    }
                    if (pick < 0) break;
                    Ranked reply = moves[pick];
                    memmove(moves + slot + 1, moves + slot,
                            (size_t)(pick - slot) * sizeof(*moves));
                    moves[slot] = reply;
                }
                if (cfg->root_trace)
                    fprintf(stderr, "ROOTFRONTIER %d %d %d\n", d, v, moves[1].point);
            }
            /* A loose refutation can make every comparison fail despite
             * a viable runner-up. After the first six candidates, spend
             * the remaining clock on the exact principal search. */
            if (leader_is_upper && index == 0 && done >= 6) break;
        }
        /* Retry every candidate after establishing the principal value. */
        if (!stop && leader_is_upper && index == 0) {
            if (cfg->root_trace) fprintf(stderr, "ROOTRETRY %d %d %d\n", d, done, n);
            retry_full = 1;
            --d;
            continue;
        }
        /* Once the former lead has a verified refutation, a close
         * choice can still turn on whether White has two counterattack
         * directions. Compare only exact results from this layer. */
        if (deep_counter_probe && done >= 2 && index > 0 && !counter_lines[moves[index].point] &&
            stats->depth == d - 1 && scores[0] < stats->score - 6000 &&
            alpha < -8000 && alpha > -SEARCH_WIN_THRESHOLD) {
            int strongest_counter = -1;
            for (int i = 1; i < done; ++i) {
                int counter_margin = 1000 + (-alpha) / 20;
                if (!exact[i] || !counter_lines[moves[i].point] || scores[i] < alpha - counter_margin)
                    continue;
                if (strongest_counter < 0 || scores[i] > scores[strongest_counter])
                    strongest_counter = i;
            }
            if (strongest_counter >= 0) {
                if (cfg->root_trace)
                    fprintf(stderr, "ROOTCOUNTERCHOICE %d %d %d %d\n", d, moves[index].point,
                            moves[strongest_counter].point, alpha - scores[strongest_counter]);
                index = strongest_counter;
                alpha = scores[index];
            }
        }
        /* Remember both exact scores. Preserve the actual principal
         * and its ordering until no further iteration can compare them. */
        if (side == WHITE && done >= 2 && index > 0 && d >= 8 &&
            p.occupied >= 7 && p.occupied <= 13 && !threatened && !counters &&
            stats->depth == d - 1 && moves[0].point == previous_full_lead &&
            exact[0] && exact[index] && guarded_lanes[moves[0].point] &&
            guarded_lanes[moves[index].point] && scores[0] > -SEARCH_WIN_THRESHOLD &&
            alpha < SEARCH_WIN_THRESHOLD && alpha - scores[0] <= 350) {
            defense_lead = moves[index].point;
            defense_alternative = moves[0].point;
            defense_depth = d;
            defense_score = scores[0];
        }
        /* Opening alternatives were compared jointly at the last
         * completed layer. An unfinished layer can displace that move
         * when it proves a win, or after the opening comparison is over. */
        int keep_completed = side == BLACK && p.occupied <= 8 && !forcing &&
                             !threatened && stats->depth >= 5 &&
                             alpha < SEARCH_WIN_THRESHOLD;
        if (compare_opening_pair && stop && done >= 2 && d >= 8 && index == 0 &&
            stats->depth == d - 1 && moves[0].point == previous_full_lead &&
            exact[0] && scores[0] > 700 && scores[0] < SEARCH_WIN_THRESHOLD &&
            stats->score > 700 && stats->score < SEARCH_WIN_THRESHOLD) {
            /* Keep the fully compared principal. A second plan may
             * compete only if the previous complete layer judged it
             * sound and this layer compared it to the same principal. */
            uint64_t state = p.hash ^ opening_seed();
            int shares = 3;
            int prior_floor = stats->score / 4;
            if (prior_floor < 700) prior_floor = 700;
            for (int i = 1; i < done; ++i) {
                int q = moves[i].point;
                if (!exact[i] || scores[i] <= 700 || previous_opening_exact[q] < prior_floor ||
                    scores[i] < scores[0] - opening_score_margin(scores[0])) continue;
                if (hash_next(&state) % (unsigned)++shares != 0) continue;
                alternate = q;
                alternate_score = scores[i];
                alternate_depth = d;
            }
            if (alternate >= 0 && alternate_depth == d) {
                stats->depth = d;
                if (cfg->root_trace)
                    fprintf(stderr, "ROOTOPENPAIR %d %d %d\n", d, moves[0].point, alternate);
            }
        }
        if ((!stop && done && (!leader_is_upper || index > 0)) ||
            (!keep_completed && done >= 2 && index > 0 && alpha > -SEARCH_WIN_THRESHOLD)) {
            /* One small reversal against a losing static score is
             * weaker evidence than two prior completed principal moves.
             * Repeating the same challenge on the next level can displace it. */
            if (side == WHITE && p.occupied >= 15 && index > 0 && !leader_is_upper &&
                lead_layers >= 2 && moves[0].point == previous_full_lead &&
                alpha < -12000 && scores[0] > -SEARCH_WIN_THRESHOLD &&
                alpha - scores[0] <= 450 && moves[index].point != deferred) {
                deferred = moves[index].point;
                if (cfg->root_trace)
                    fprintf(stderr, "ROOTSTEADY %d %d %d %d\n",
                            d, moves[0].point, deferred, alpha - scores[0]);
                index = 0;
                alpha = scores[0];
            }
            /* A simple leaf surplus can overrate a quiet challenger
             * against a verified legal fork. At a narrow exact reversal
             * of a stable positive Black principal, require a second
             * layer of agreement if the two moves differ tactically. */
            if (side == BLACK && p.occupied >= 12 && p.occupied <= 24 &&
                stats->depth >= 6 && index > 0 && exact[0] && exact[index] &&
                !threatened && lead_layers >= 2 && moves[0].point == previous_full_lead &&
                d == stats->depth + 1 && moves[index].point != deferred &&
                scores[0] > 0 && stats->score > 0 && alpha < SEARCH_WIN_THRESHOLD &&
                alpha - scores[0] <= stats->score / 10) {
                int old_move = moves[0].point, new_move = moves[index].point;
                set_stone(&p, old_move, BLACK, 1);
                int old_fork = !p.count[WHITE][WIN1] && !fork_points(&p, WHITE, NULL) &&
                               fork_points(&p, BLACK, NULL);
                set_stone(&p, old_move, BLACK, 0);
                if (old_fork) {
                    set_stone(&p, new_move, BLACK, 1);
                    int new_fork = p.count[BLACK][WIN1] || fork_points(&p, BLACK, NULL);
                    set_stone(&p, new_move, BLACK, 0);
                    if (!new_fork) {
                        deferred = new_move;
                        if (cfg->root_trace)
                            fprintf(stderr, "ROOTFORKPARITY %d %d %d %d\n",
                                    d, old_move, new_move, alpha - scores[0]);
                        index = 0;
                        alpha = scores[0];
                    }
                }
            }
            /* In a counterattack race, a single late reversal can
             * abandon several real continuations. Require corroboration
             * if the score difference is small relative to the old lead. */
            if (side == BLACK && p.occupied >= 12 && p.occupied <= 24 &&
                index > 0 && !leader_is_upper && !threatened && lead_layers >= 2 &&
                moves[0].point == previous_full_lead && moves[index].point != deferred &&
                p.count[BLACK][FOUR1] >= 3 && p.count[WHITE][OPEN3] >= 4 &&
                stats->score > 16000 && stats->score < SEARCH_WIN_THRESHOLD &&
                scores[0] > 16000 && alpha < SEARCH_WIN_THRESHOLD &&
                alpha - scores[0] <= stats->score / 7 && now_ms() + 35.0 < hard_end) {
                double probe_end = now_ms() + 8.0;
                int incumbent = black_four_endings(&p, moves[0].point, probe_end, 1);
                int challenger = incumbent < 0 ? -1 :
                                 black_four_endings(&p, moves[index].point, probe_end, 0);
                if (challenger >= 0 && incumbent >= challenger + 2) {
                    deferred = moves[index].point;
                    if (cfg->root_trace)
                        fprintf(stderr, "ROOTENDINGS %d %d %d %d %d\n",
                                d, moves[0].point, deferred, incumbent, challenger);
                    index = 0;
                    alpha = scores[0];
                }
            }
            best = moves[index].point;
            if (!stop && done == n) {
                lead_layers = best == previous_full_lead ? lead_layers + 1 : 1;
                previous_full_lead = best;
                if (best == deferred) deferred = -1;
            }
#if defined(ROOT_ASPIRATION) && ROOT_ASPIRATION
            previous_change = abs(alpha - stats->score);
            if (previous_change > 16000) previous_change = 16000;
#endif
            stats->score = alpha;
            stats->depth = d;
        }
        if (cfg->root_trace)
            fprintf(stderr, "ROOTDONE %d %d %d %d %llu\n", d, done, n, stop,
                    (unsigned long long)nodes);
        if (stop && side == WHITE && !threatened && !link_bias && d >= 10 &&
            done >= 1 && index == 0 && leader_is_upper && !guarded_lanes[moves[0].point] &&
            stats->depth == d - 1 && stats->score < -12000 &&
            stats->score > -SEARCH_WIN_THRESHOLD) {
            int pick = -1;
            for (int j = done; j < n; ++j) {
                int q = moves[j].point;
                if (guarded_lanes[q] < 3 || prior_value[q] < stats->score - 2000) continue;
                if (pick < 0 || prior_value[q] > prior_value[moves[pick].point]) pick = j;
            }
            if (pick >= 0) {
                best = moves[pick].point;
                if (cfg->root_trace)
                    fprintf(stderr, "ROOTREFUTEDGUARD %d %d %d %d\n",
                            d, moves[0].point, best, guarded_lanes[best]);
            }
        }
        if (stop) break;
        if (compare_opening_pair && done == n)
            for (int i = 0; i < n; ++i)
                previous_opening_exact[moves[i].point] = exact[i] ? scores[i] : 0;
        if ((counters || contested_lanes || order_guards || (side == WHITE && !link_bias)) &&
            done == n) {
            for (int i = 0; i < n; ++i) {
                int q = moves[i].point;
                prior_value[q] = scores[i];
                if (contested_lanes) prior_effort[q] = effort[i];
            }
        }
        if (!stop && done == n && alpha >= SEARCH_WIN_THRESHOLD &&
            (alpha < SEARCH_WIN - 2 || p.occupied <= 24)) {
            int win_floor = alpha < SEARCH_WIN - 2 ? alpha - 6 : alpha;
            if (win_floor < SEARCH_WIN_THRESHOLD) win_floor = SEARCH_WIN_THRESHOLD;
            uint64_t mstate = p.hash ^ opening_seed();
            unsigned mshares = 1;
            int mpick = index;
            for (int i = 0; i < n; ++i) {
                if (i != index && exact[i] && scores[i] >= win_floor &&
                    hash_next(&mstate) % ++mshares == 0)
                    mpick = i;
            }
            if (mpick != index) {
                best = moves[mpick].point;
                if (cfg->root_trace)
                    fprintf(stderr, "ROOTMATESHARE %d %d %d %u\n", d, moves[index].point, best, mshares);
            }
        }
        if (repertoire && done == n && d >= 5) {
            int prev_alt = alternate, prev_alt_depth = alternate_depth;
            alternate = -1;
            alternate_depth = d;
            int principal = moves[index].point;
            int principal_three = p.threat[BLACK][principal] == OPEN3;
            if (alpha > repertoire_floor && alpha < SEARCH_WIN_THRESHOLD &&
                p.threat[BLACK][principal] <= OPEN3 && p.threat[WHITE][principal] <= OPEN3) {
                /* A quiet move must stay near the principal score in two
                 * successive completed searches. Keep two shares for the PV. */
                int principal_support = 0;
                if (p.occupied == 2 && !compare_opening_pair) {
                    set_stone(&p, principal, BLACK, 1);
                    principal_support = p.cross_total[BLACK];
                    set_stone(&p, principal, BLACK, 0);
                }
                int shares = p.occupied == 2 ? 1 : 2;
                uint64_t state = p.hash ^ opening_seed();
                for (int i = 0; i < n; ++i) {
                    int q = moves[i].point;
                    int type = p.threat[BLACK][q];
                    if (!exact[i] || scores[i] < alpha - opening_score_margin(alpha) ||
                        scores[i] <= repertoire_floor || type > OPEN3 || p.threat[WHITE][q] > OPEN3 ||
                        (principal_three && type != OPEN3)) continue;
                    if (q != principal && type == OPEN3) {
                        /* A geometrical three may lead only to illegal
                         * Black fours. Check the actual board first. */
                        set_stone(&p, q, BLACK, 1);
                        int legal_fork = fork_points(&p, BLACK, NULL);
                        set_stone(&p, q, BLACK, 0);
                        if (!legal_fork) continue;
                    }
                    if (q != principal && principal_support > 0) {
                        /* A near score alone is weak evidence when two
                         * stones have very few linked follow-up squares. */
                        set_stone(&p, q, BLACK, 1);
                        int support = p.cross_total[BLACK];
                        set_stone(&p, q, BLACK, 0);
                        if (3 * support < 2 * principal_support) continue;
                    }
                    if (q != principal && d >= 7 &&
                        (near_depth[q] == d - 1 || (d >= 9 && near_depth[q] == d - 2)) &&
                        hash_next(&state) % (unsigned)++shares == 0) {
                        alternate = q;
                        alternate_score = scores[i];
                    }
                    near_depth[q] = (uint8_t)d;
                }
                if (compare_opening_pair && d >= 7 && d <= 8) {
                    for (int i = 0; i < n; ++i)
                        if (exact[i] && scores[i] > 700 && scores[i] >= alpha / 2)
                            early_opening_sound[moves[i].point] = 1;
                }
                if (compare_opening_pair && d >= 10 && alternate < 0 && exact[index]) {
                    set_stone(&p, principal, BLACK, 1);
                    int support = p.cross_total[BLACK];
                    set_stone(&p, principal, BLACK, 0);
                    int challenger = -1;
                    for (int i = 0; i < n; ++i) {
                        int q = moves[i].point;
                        if (i == index || !exact[i] || !early_opening_sound[q] ||
                            scores[i] <= 700 || scores[i] < alpha - opening_score_margin(alpha) ||
                            (challenger >= 0 && scores[i] <= scores[challenger])) continue;
                        set_stone(&p, q, BLACK, 1);
                        int links = p.cross_total[BLACK];
                        set_stone(&p, q, BLACK, 0);
                        /* Different connection counts distinguish the new
                         * plan from a reflection of the principal. */
                        if (links > support) challenger = i;
                    }
                    if (challenger >= 0 && hash_next(&state) % 3 == 0) {
                        alternate = moves[challenger].point;
                        alternate_score = scores[challenger];
                        if (cfg->root_trace)
                            fprintf(stderr, "ROOTOPENFINAL %d %d %d\n", d, principal, alternate);
                    }
                }
                if (alternate < 0 && prev_alt >= 0 && prev_alt_depth == d - 1 &&
                    (d & 1) == 0 && d >= 10 && earlier_black_lead > repertoire_floor &&
                    alpha - earlier_black_lead >= 4000) {
                    for (int i = 0; i < n; ++i) {
                        if (moves[i].point == prev_alt &&
                            scores[i] > repertoire_floor && scores[i] >= alpha / 2) {
                            alternate = prev_alt;
                            alternate_score = scores[i];
                            if (cfg->root_trace)
                                fprintf(stderr, "ROOTOPENKEEP %d %d %d %d\n",
                                        d, principal, alternate, scores[i]);
                            break;
                        }
                    }
                }
            }
        }
        if (white_plans && done == n && d >= 5) {
            alternate = -1;
            alternate_depth = d;
            memset(compare_white, 0, sizeof(compare_white));
            if (alpha > -50000 && alpha < SEARCH_WIN_THRESHOLD) {
                int shares = 3;
                uint64_t state = p.hash ^ opening_seed();
                for (int i = 0; i < n; ++i) {
                    int point = moves[i].point;
                    if (lane_bias[point] < 700 || !exact[i] ||
                        scores[i] < alpha - 2400) continue;
                    if (i != index && d >= 7 && near_depth[point] == d - 1 &&
                        hash_next(&state) % (unsigned)++shares == 0) {
                        alternate = point;
                        alternate_score = scores[i];
                    }
                    near_depth[point] = (uint8_t)d;
                }
                /* A competitive bound earns a comparison at the next
                 * level. Only a full result can earn a place in play. */
                int reserved = 0;
                if (d >= 7) {
                    int anchor = -1;
                    for (int i = 0; i < n; ++i) {
                        int q = moves[i].point;
                        if (guarded_lanes[q] && exact[i] && scores[i] >= alpha - 2000 &&
                            (anchor < 0 || scores[i] > scores[anchor])) anchor = i;
                    }
                    if (anchor >= 0) {
                        int lead = moves[anchor].point;
                        int sibling = -1;
                        for (int i = 0; i < n; ++i) {
                            int q = moves[i].point;
                            if (i != anchor && guarded_lanes[q] && scores[i] >= alpha - 2000 &&
                                memcmp(open_replies[lead], open_replies[q], sizeof open_replies[q]) == 0 &&
                                (sibling < 0 || scores[i] > scores[sibling])) sibling = i;
                        }
                        if (sibling >= 0) {
                            /* Use the existing comparison slots. The upper bound only
                             * qualifies a move for verification on the following layer. */
                            compare_white[lead] = (uint8_t)(anchor != index);
                            compare_white[moves[sibling].point] = (uint8_t)(sibling != index);
                            reserved = (anchor != index) + (sibling != index);
                            if (cfg->root_trace)
                                fprintf(stderr, "ROOTLANECOMPARE %d %d %d\n", d + 1, lead, moves[sibling].point);
                        }
                    }
                }
                for (int slot = reserved; slot < 2; ++slot) {
                    int next = -1;
                    for (int i = 0; i < n; ++i) {
                        int point = moves[i].point;
                        if (i == index || compare_white[point] || lane_bias[point] < 700 ||
                            scores[i] < alpha - 6000) continue;
                        if (next < 0 || scores[i] > scores[next]) next = i;
                    }
                    if (next < 0) break;
                    compare_white[moves[next].point] = 1;
                }
            }
        }
#if ROOT_ESCAPE
        if (!escape_tried && side == WHITE && d >= 3 && alpha <= -SEARCH_WIN_THRESHOLD &&
            ms >= 800 && deadline - now_ms() >= 60) {
            Ranked alternative;
            int alternative_score;
            escape_tried = 1;
            if (escape_root(&p, moves, n, d, ms, &alternative, &alternative_score)) {
                if (n < MAX_BRANCH) ++n;
                memmove(moves + 1, moves, (size_t)(n - 1) * sizeof(*moves));
                moves[0] = alternative;
                best = alternative.point;
                stats->score = alternative_score;
                stats->depth = d;
                covered_defenses++;
                continue;
            }
        }
#endif
        /* Sample the cost of this proof before the deepest pass. A
         * quick clean audit supports a smaller final reservation, while a
         * detected attack or exhausted probe keeps the full reservation. */
        if (audit && d == 5 && forcing <= 1 && p.occupied <= 17 && cfg->white_counter == 4 &&
            !stats->counter_dropped && abs(stats->score) < SEARCH_WIN_THRESHOLD &&
            hard_end - deadline >= 140 && deadline - now_ms() >= 150) {
            double probe_start = now_ms();
            double probe_end = probe_start + 30.0;
            int saved_cap = vcf_cap, saved_nodes = proof_nodes;
            int saved_time = proof_use_time;
            double saved_end = proof_end;
            SearchStats probe = *stats;
            int reviewed = counter_root(&p, best, moves, n, probe_end, cfg->white_counter, 0, &probe);
            int cheap = reviewed == best && probe.counter_dropped == stats->counter_dropped &&
                        proof_nodes <= vcf_cap && now_ms() < probe_end;
            vcf_cap = saved_cap;
            proof_nodes = saved_nodes;
            proof_use_time = saved_time;
            proof_end = saved_end;
            if (cheap) {
                double reserve = 60.0 + 3.0 * (now_ms() - probe_start);
                if (hard_end - reserve > deadline) deadline = hard_end - reserve;
                if (cfg->root_trace)
                    fprintf(stderr, "AUDITPROBE %.1f\n", hard_end - deadline);
            }
        }
        if (full) {
            int runner_up = -SEARCH_INF;
            for (int i = 0; i < n; i++)
                if (i != index && scores[i] > runner_up) runner_up = scores[i];
            int keep = cap;
            if (opening || threatened || forcing >= 2 || alpha - runner_up <= 1600)
                keep = cap < 36 ? 36 : cap;
#if WHITE_WORST_REPLY
            if (!threatened && !forcing && keep > 21) keep = 21;
#endif
            n = shortlist(&p, side, moves, scores, n, keep, index, threatened ? danger : NULL);
            if (cfg->root_trace) {
                fputs("SHORTLIST", stderr);
                for (int i = 0; i < n; i++) fprintf(stderr, " %d", moves[i].point);
                fputc('\n', stderr);
            }
            continue;
        }
        /* An upper bound can rule a candidate out at one depth.
         * Use two successive horizons before shrinking the root,
         * and protect any plausible attack or defensive square. */
        int filter_root = side == WHITE && opening && !threatened && d >= 4 &&
                          d <= 7 && n > 18 && abs(alpha) < SEARCH_WIN_THRESHOLD;
        if (filter_root) for (int i = 0; i < n; ++i) {
            int point = moves[i].point;
            int weak = scores[i] <= alpha - 2900 && p.threat[WHITE][point] < OPEN3 &&
                       p.threat[BLACK][point] < OPEN3;
            weak_at_root[point] = weak ? weak_at_root[point] + 1 : 0;
        }
        if (counters && d == 8 && n > 14 &&
            alpha < 0 && alpha > -SEARCH_WIN_THRESHOLD) {
            int compared[MAX_BRANCH];
            for (int i = 0; i < n; ++i) {
                int q = moves[i].point;
                compared[i] = scores[i] + 900 * counter_lines[q];
            }
            n = shortlist(&p, side, moves, compared, n, 14, index, NULL);
            if (cfg->root_trace) fprintf(stderr, "ROOTFINALISTS %d %d\n", d, n);
            continue;
        }
        if (compare_opening_pair && d == 9 && n > 6 &&
            alpha > 700 && alpha < SEARCH_WIN_THRESHOLD) {
            /* Preserve the earlier ordering and the best current bounds.
             * The next layers still have to verify the kept candidates. */
            for (int i = 0; i < n; ++i) earlier_black_bounds[moves[i].point] = scores[i];
            earlier_black_lead = alpha;
            n = shortlist(&p, side, moves, scores, n, 6, index, NULL);
            if (cfg->root_trace) fprintf(stderr, "OPENPAIRCANDIDATES %d %d\n", d, n);
            continue;
        }
        Ranked lead = moves[index];
#if defined(ROOT_SCORE_ORDER) && ROOT_SCORE_ORDER
        int order_by_bounds = side == WHITE && d >= 2 && n > 2;
#if ROOT_SCORE_ORDER == 2
        order_by_bounds = order_by_bounds && opening_white_unaligned;
#endif
        if (order_by_bounds) {
            /* Keep the principal move first. Among the other moves, try
             * those with the strongest previous search bounds first. */
            for (int i = index; i > 0; --i) {
                moves[i] = moves[i - 1];
                scores[i] = scores[i - 1];
            }
            for (int i = 2; i < n; ++i) {
                Ranked move = moves[i];
                int score = scores[i];
                int j = i;
                for (; j > 1 && score > scores[j - 1]; --j) {
                    moves[j] = moves[j - 1];
                    scores[j] = scores[j - 1];
                }
                moves[j] = move;
                scores[j] = score;
            }
            moves[0] = lead;
            continue;
        }
#endif
        if (repertoire) {
            /* The leaf side alternates each depth. When the earlier
             * horizon changed the lead sharply, prefer bounds from the
             * matching horizon for the next layer's first comparisons.
             * Every move still has to improve the current search bound. */
            int priorities[MAX_BRANCH];
            int matching_parity = d >= 8 && n > 1 && p.occupied <= 8 &&
                                  abs(alpha - earlier_black_lead) >= 12000 &&
                                  alpha > 700 && earlier_black_lead > 700 &&
                                  alpha < SEARCH_WIN_THRESHOLD &&
                                  earlier_black_lead < SEARCH_WIN_THRESHOLD;
            for (int i = 0; i < n; ++i) {
                int point = moves[i].point;
                priorities[i] = matching_parity ? earlier_black_bounds[point] : scores[i];
                earlier_black_bounds[point] = scores[i];
            }
            earlier_black_lead = alpha;
            for (int i = index; i > 0; --i) {
                moves[i] = moves[i - 1];
                priorities[i] = priorities[i - 1];
            }
            moves[0] = lead;
            for (int i = 2; i < n; ++i) {
                Ranked move = moves[i];
                int priority = priorities[i], j = i;
                for (; j > 1 && priority > priorities[j - 1]; --j) {
                    moves[j] = moves[j - 1];
                    priorities[j] = priorities[j - 1];
                }
                moves[j] = move;
                priorities[j] = priority;
            }
            if (matching_parity && cfg->root_trace)
                fprintf(stderr, "ROOTPARITY %d %d\n", d, moves[1].point);
            continue;
        }
        if (cfg->white_subtree) {
            for (int i = index; i > 0; i--) {
                moves[i] = moves[i - 1];
                effort[i] = effort[i - 1];
            }
            for (int i = 2; i < n; i++) {
                Ranked move = moves[i];
                uint64_t cost = effort[i];
                int j = i;
                for (; j > 1 && cost > effort[j - 1]; j--) {
                    moves[j] = moves[j - 1];
                    effort[j] = effort[j - 1];
                }
                moves[j] = move;
                effort[j] = cost;
            }
        } else {
            memmove(moves + 1, moves, (size_t)index * sizeof(*moves));
        }
        moves[0] = lead;
        if (white_plans) {
            int slot = 1;
            for (int i = 1; i < n; ++i) {
                if (!compare_white[moves[i].point]) continue;
                Ranked candidate = moves[i];
                memmove(moves + slot + 1, moves + slot, (size_t)(i - slot) * sizeof(*moves));
                moves[slot++] = candidate;
            }
        }
        if (filter_root) {
            int count = 1, spare = n - 18;
            for (int i = 1; i < n; ++i) {
                if (spare && weak_at_root[moves[i].point] >= 2) {
                    --spare;
                    continue;
                }
                moves[count++] = moves[i];
            }
            n = count;
        }
    }
    if (alternate >= 0 && stats->depth == alternate_depth) {
        if (cfg->root_trace)
            fprintf(stderr, "OPENREPERTOIRE %d %d %d %d %d\n", alternate_depth,
                    best, alternate, stats->score, alternate_score);
        best = alternate;
        stats->score = alternate_score;
    }
    if (best == defense_lead && defense_alternative >= 0 && stats->depth == defense_depth) {
        uint64_t state = p.hash ^ opening_seed();
        if (hash_next(&state) % 3 == 0) {
            if (cfg->root_trace)
                fprintf(stderr, "ROOTDEFENSEPAIR %d %d %d %d\n", defense_depth, defense_alternative,
                        defense_lead, stats->score - defense_score);
            best = defense_alternative;
            stats->score = defense_score;
        }
    }
    if (audit && stats->score < SEARCH_WIN_THRESHOLD)
        best = counter_root(&p, best, moves, n, hard_end, cfg->white_counter,
                            cfg->root_trace, stats);
#if BLACK_PROOF
    if (audit_black && stats->score < SEARCH_WIN_THRESHOLD)
        best = defend_black(&p, best, moves, n, hard_end, stats);
#endif
finished:
    stats->move = best;
    stats->nodes = (long long)nodes;
    stats->covered_defenses = covered_defenses;
    stats->elapsed_ms = now_ms() - start;
#if TURN_MEMORY
    if (cfg->root_trace) fprintf(stderr, "REUSED %d\n", persistent_hits);
#endif
    return best;
}

#if defined(FORK_CUT) && FORK_CUT
static int check_fork_cuts(void) {
    int failures = 0;
    for (int attacker = BLACK; attacker <= WHITE; ++attacker) {
        WhitePosition p;
        clear_position(&p);
        int defender = 3 - attacker;
        for (int col = 6; col <= 8; ++col) set_stone(&p, cell_of(7, col), attacker, 1);
        for (int col = 6; col <= 8; ++col) set_stone(&p, cell_of(2, col), defender, 1);
        int witness[3], checked = 0, counters = 0;
        if (!fork_points(&p, attacker, witness)) { ++failures; continue; }
        uint64_t hash = p.hash;
        for (int q = 0; q < BOARD_CELLS; ++q) {
            if (p.board[q] || q == witness[0] || q == witness[1] || q == witness[2] ||
                !legal(&p, q, defender)) continue;
            set_stone(&p, q, defender, 1);
            if (p.count[defender][WIN1]) ++counters;
            else if (legal(&p, witness[0], attacker)) {
                set_stone(&p, witness[0], attacker, 1);
                failures += p.count[attacker][WIN1] < 2 || p.count[defender][WIN1] != 0;
                set_stone(&p, witness[0], attacker, 0);
                ++checked;
            }
            set_stone(&p, q, defender, 0);
        }
        failures += !checked || !counters || p.hash != hash;
    }
    return failures;
}
#endif

static int check_defenses(void) {
    WhitePosition p;
    clear_position(&p);
    for (int col = 6; col <= 8; col++) set_stone(&p, cell_of(7, col), BLACK, 1);
    int danger[3];
    if (!fork_points(&p, BLACK, danger)) return 1;
    cover_level = 1;
#if FAST_TRAVERSAL
    for (int a = QUIET; a < TYPES; ++a) for (int b = QUIET; b < TYPES; ++b)
        quiet_order[a][b] = 9 * value[a] + 7 * value[b] * defense_weight / 100;
#endif
    Ranked list[MAX_BRANCH];
    int count = candidates(&p, WHITE, 1, -1, danger, 0, list);
    cover_level = 0;
    if (count < 3) return 1;
    for (int k = 0; k < 3; k++) {
        int found = 0;
        for (int i = 0; i < count; i++) found |= list[i].point == danger[k];
        if (!found) return 1;
    }

    FourLine line = {{0}, 0};
    proof_end = now_ms() + 1000;
    proof_nodes = 0;
    proof_use_time = 1;
    vcf_cap = 4000;
    if (!prove_fours(&p, BLACK, PROOF_STEPS, NULL, &line, 0) || !line.length) return 1;
    uint64_t hash = p.hash;
    set_stone(&p, cell_of(0, 0), WHITE, 1);
    int still_wins = replay_black_line(&p, &line, 0);
    set_stone(&p, cell_of(0, 0), WHITE, 0);
    int blocked_point = line.moves[0];
    set_stone(&p, blocked_point, WHITE, 1);
    int blocked = !replay_black_line(&p, &line, 0);
    set_stone(&p, blocked_point, WHITE, 0);
    return !(still_wins && blocked && p.hash == hash);
}

int white_selfcheck(int trials) {
    white_init();
    int failures = check_defenses();
#if defined(FORK_CUT) && FORK_CUT
    failures += check_fork_cuts();
#endif
    uint64_t rng = UINT64_C(37533575325);
    for (int trial = 0; trial < trials; trial++) {
        WhitePosition p;
        clear_position(&p);
        for (int ply = 0; ply < 36; ply++) {
            int turn = 1 + ply % 2;
            int choices[BOARD_CELLS], n = 0;
            int hist[3][TYPES] = {{0}};
#if WHITE_WIN_BITS
            uint64_t winning_ref[3][POINT_WORDS] = {{0}};
#endif
            for (int i = 0; i < BOARD_CELLS; i++) {
                if (p.board[i]) continue;
                for (int side = BLACK; side <= WHITE; side++) {
                    int exact = is_legal_move(p.board, row_of(i), col_of(i), side);
                    if (exact != legal(&p, i, side)) failures++;
                    if (side == turn && exact) choices[n++] = i;
                    p.board[i] = (int8_t)side;
                    int wins = win_at(p.board, row_of(i), col_of(i), side);
                    p.board[i] = EMPTY;
                    int type = p.threat[side][i];
                    hist[side][type]++;
                    uint32_t ray_hist = 0;
                    for (int d = 0; d < 4; d++) ray_hist += 1u << (3 * p.category[side][i][d]);
                    if (type != type_of(ray_hist, side)) failures++;
#if WHITE_WIN_BITS
                    if (wins) winning_ref[side][i / 64] |= UINT64_C(1) << (i % 64);
#endif
                    if ((type == WIN1) != wins) failures++;
                }
            }
            if (memcmp(hist, p.count, sizeof(hist))) failures++;
#if WHITE_WIN_BITS
            if (memcmp(winning_ref, p.winning_points, sizeof(winning_ref))) failures++;
#endif
            if (!n) break;
            int move = choices[hash_next(&rng) % (unsigned)n];
            WhitePosition previous = p;
            set_stone(&p, move, turn, 1);
            set_stone(&p, move, turn, 0);
            if (memcmp(previous.count, p.count, sizeof(p.count)) || previous.hash != p.hash ||
                memcmp(previous.threat, p.threat, sizeof(p.threat)) ||
                memcmp(previous.type_code, p.type_code, sizeof(p.type_code)) ||
                memcmp(previous.category, p.category, sizeof(p.category))) failures++;
#if WHITE_INCREMENTAL_KEYS
            if (memcmp(previous.ray_key, p.ray_key, sizeof(p.ray_key))) failures++;
#endif
#if WHITE_WIN_BITS
            if (memcmp(previous.winning_points, p.winning_points, sizeof(p.winning_points))) failures++;
#endif
            set_stone(&p, move, turn, 1);
        }
    }
    return failures;
}

#undef ACTIVE_MASKS
#undef COMPACT_KEYS
#undef CROSS_SHAPES
#undef LEAF_DEFENCE
#undef MAX_INFLUENCE
#undef PROTECTED_LMR
#undef RULE_VALUE
#undef TACTICAL_REUSE
#undef THREAT_HORIZON
#undef TURN_MEMORY
#undef WHITE_INCREMENTAL_KEYS
#undef WHITE_PEAK_TT
#undef WHITE_WIN_BITS

/* ========== 05 Opening dispatch, UI, replay and protocol ========== */

#ifndef CHESS_NO_MAIN
extern void course_shape(int n,const int *hist);

/* Local module integrated: search.h */


/* Local module integrated: platform.h */


#include <ctype.h>
#include <limits.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef OPENING_INTERCEPT
#define OPENING_INTERCEPT 1
#endif
#ifndef COURSE_BLACK_MODEL
#define COURSE_BLACK_MODEL 0
#endif
#ifndef BLACK_JOIN
#define BLACK_JOIN 0
#endif
#ifndef JOIN_BLOCK
#define JOIN_BLOCK 0
#endif
#ifndef WHITE_JOIN
#define WHITE_JOIN JOIN_BLOCK
#endif
#ifndef JOIN_MIN_DENY
#define JOIN_MIN_DENY 2
#endif
#ifndef GENERATION_STYLE
#define GENERATION_STYLE 0
#endif
#ifndef COURSE_SHARP_WHITE
#define COURSE_SHARP_WHITE 0
#endif
#ifndef COURSE_ADAPT_WHITE
#define COURSE_ADAPT_WHITE 0
#endif

typedef struct {
    int8_t b[BOARD_CELLS];
    int hist[BOARD_CELLS];
    int n;
    int turn;
    int result;      /* 0 none, BLACK, WHITE, RESULT_DRAW */
    int last;
    const char *reason;
    int human_color; /* 0 = both human; BLACK/WHITE = AI plays the other */
    int ai_ms;
} Session;

static EngineConfig g_cfg[3];
static int g_dual;
static const char *g_dual_profile;
#ifndef RENJU_DEFAULT_PROFILE
#ifdef RENJU_SPRINT_DEFAULT
#define RENJU_DEFAULT_PROFILE "sprint"
#else
#define RENJU_DEFAULT_PROFILE "dual"
#endif
#endif
static int g_ai_ms = 1200;

static void trim(char *s) {
    size_t n = strlen(s);
    while (n > 0 && (s[n - 1] == '\n' || s[n - 1] == '\r' || s[n - 1] == ' ' ||
                     s[n - 1] == '\t')) {
        s[--n] = '\0';
    }
    char *p = s;
    while (*p == ' ' || *p == '\t') p++;
    if (p != s) memmove(s, p, strlen(p) + 1);
}


#if OPENING_INTERCEPT
/* One black stone supplies no threats yet. Count the still-available
 * length-five segments it could develop, and occupy the widest intersection. */
#if OPENING_INTERCEPT == 6 && JOIN_BLOCK == 3
static int intercept_first_stone(int first, EngineConfig *options) {
#else
static int intercept_first_stone(int first) {
#endif
    int coverage[BOARD_CELLS] = {0};
    int row = row_of(first), col = col_of(first);
    for (int dir = 0; dir < 4; ++dir) {
        const int dr = DIR_DR[dir], dc = DIR_DC[dir];
        for (int offset = -4; offset <= 0; ++offset) {
            int r = row + offset * dr, c = col + offset * dc;
            if (!in_board(r, c) || !in_board(r + 4 * dr, c + 4 * dc)) continue;
            for (int j = 0; j < 5; ++j) {
                int q = cell_of(r + j * dr, c + j * dc);
                if (q != first) ++coverage[q];
            }
        }
    }
    int best = -1, maximum = -1;
#if OPENING_INTERCEPT == 6 && JOIN_BLOCK == 3
    int representatives[4] = {-1, -1, -1, -1};
    int quality[4] = {INT_MIN, INT_MIN, INT_MIN, INT_MIN};
#endif
    for (int q = 0; q < BOARD_CELLS; ++q) {
        if (q == first) continue;
        int distance = abs(row_of(q) - row) + abs(col_of(q) - col);
#if OPENING_INTERCEPT == 6 && JOIN_BLOCK == 3
        int dr = abs(row_of(q) - row), dc = abs(col_of(q) - col);
        int span = dr > dc ? dr : dc;
        if (span > 2 || distance < 2) continue;
        int shape = distance == 2 ? span - 1 : distance - 1;
        int center = abs(row_of(q) - 7) + abs(col_of(q) - 7);
        int score = 64 * coverage[q] - center;
        if (score > quality[shape]) {
            quality[shape] = score;
            representatives[shape] = q;
        }
#elif OPENING_INTERCEPT == 2
        int score = 64 * coverage[q] - abs(row_of(q) - 7) - abs(col_of(q) - 7)
                    + (row_of(q) != row && col_of(q) != col ? 8 : 0);
        (void)distance;
#elif OPENING_INTERCEPT >= 3
        int dr = abs(row_of(q) - row), dc = abs(col_of(q) - col);
        int span = dr > dc ? dr : dc;
        int lane = span == 2 && distance == (OPENING_INTERCEPT == 3 ? 2 : OPENING_INTERCEPT == 4 ? 3 : 4);
        int score = 320 * lane + 64 * coverage[q] - distance;
#else
        int score = 64 * coverage[q] - distance;
#endif
        if (score > maximum) {
            maximum = score;
            best = q;
        }
    }
#if OPENING_INTERCEPT == 6 && JOIN_BLOCK == 3
    options->opening_choice_count = 0;
    for (int i = 0; i < 4; ++i) {
        if (representatives[i] >= 0)
            options->opening_choices[options->opening_choice_count++] = representatives[i];
    }
#endif
    return best;
}
#endif

#if JOIN_BLOCK && (WHITE_JOIN || BLACK_JOIN)
/* On the fourth turn the first pair exposes how black plans to connect.
 * Count actual five-cell windows. An intercept is useful here only if it
 * also joins the existing white stone along a surviving window. */
static void pair_windows(const int8_t *board, int first, int second, int blocker,
                         int stops[BOARD_CELLS]) {
    int y = row_of(first), x = col_of(first);
    for (int axis = 0; axis < 4; ++axis) {
        int dy = DIR_DR[axis], dx = DIR_DC[axis];
        for (int offset = -4; offset <= 0; ++offset) {
            int r = y + offset * dy, c = x + offset * dx;
            if (!in_board(r, c) || !in_board(r + 4 * dy, c + 4 * dx)) continue;
            int contains = 0, blocked = 0;
            for (int k = 0; k < 5; ++k) {
                int point = cell_of(r + k * dy, c + k * dx);
                contains |= point == second;
                blocked |= board[point] == blocker;
            }
            if (!contains || blocked) continue;
            for (int k = 0; k < 5; ++k) ++stops[cell_of(r + k * dy, c + k * dx)];
        }
    }
}
#endif

#if JOIN_BLOCK && WHITE_JOIN
static int opening_join_block(const int8_t *board, int first, int white, int second
#if JOIN_BLOCK >= 3
                              , EngineConfig *search_options
#endif
                              ) {
#if WHITE_JOIN == 2
    /* An axial pair one empty cell apart creates a useful common defence
     * and development point. Adjacent pairs keep the ordinary deep search. */
    int dr = abs(row_of(first) - row_of(second));
    int dc = abs(col_of(first) - col_of(second));
    if (dr + dc != 2 || (dr && dc)) return -1;
#endif
    int deny[BOARD_CELLS] = {0}, join[BOARD_CELLS] = {0};
    pair_windows(board, first, second, WHITE, deny);
    pair_windows(board, white, white, BLACK, join);
    int best = -1, best_score = 0;
    for (int q = 0; q < BOARD_CELLS; ++q) {
        if (board[q] || deny[q] < JOIN_MIN_DENY || join[q] < 2) continue;
        int distance = abs(row_of(q) - 7) + abs(col_of(q) - 7);
        int score = 24 * deny[q] + 16 * join[q] - distance;
        if (score > best_score) {
            best_score = score;
            best = q;
        }
    }
#if JOIN_BLOCK == 2
    if (best < 0) {
        for (int q = 0; q < BOARD_CELLS; ++q) {
            if (board[q] || deny[q] < 3) continue;
            int contact = abs(row_of(q) - row_of(white)) + abs(col_of(q) - col_of(white));
            if (contact > 3) continue;
            int score = 16 * deny[q] - contact;
            if (score > best_score) {
                best_score = score;
                best = q;
            }
        }
    }
#endif
#if JOIN_BLOCK >= 3
    /* Resolve equal window counts by searching the black replies. Keep
     * the central choice first as the fallback at very small budgets. */
    if (best >= 0) {
        int window_score = 24 * deny[best] + 16 * join[best];
        int count = 1;
        search_options->opening_choices[0] = best;
        for (int q = 0; q < BOARD_CELLS && count < 4; ++q) {
            if (q == best || board[q] || deny[q] < JOIN_MIN_DENY || join[q] < 2) continue;
            if (24 * deny[q] + 16 * join[q] == window_score)
                search_options->opening_choices[count++] = q;
        }
        search_options->opening_choice_count = count;
    }
#endif
    return best;
}
#endif

#if BLACK_JOIN && JOIN_BLOCK
static int opening_black_support(const int8_t *board, int black, int white) {
    int dr = abs(row_of(black) - row_of(white)), dc = abs(col_of(black) - col_of(white));
#if BLACK_JOIN >= 4
    if (dr + dc < 2 || dr + dc > 3 || dr > 2 || dc > 2) return -1;
#if BLACK_JOIN == 6 || BLACK_JOIN == 7
    if (dr == 1 && dc == 1) return -1;
#endif
#elif BLACK_JOIN == 3
    if (dr + dc != 2) return -1;
#elif BLACK_JOIN == 2
    /* Two squares of separation on one axis leave crossing windows for both colors. */
    if (dr + dc != 2 || (dr && dc)) return -1;
#else
    if (dr != 1 || dc != 1) return -1;
#endif
    int support[BOARD_CELLS] = {0}, deny[BOARD_CELLS] = {0};
    pair_windows(board, black, black, WHITE, support);
    pair_windows(board, white, white, BLACK, deny);
    int best = -1, maximum = 0;
    for (int q = 0; q < BOARD_CELLS; ++q) {
        if (board[q] || support[q] < 3 || deny[q] < 3) continue;
        int central = abs(row_of(q) - 7) + abs(col_of(q) - 7);
        int score = 28 * support[q] + 16 * deny[q] - central;
        if (score > maximum && is_legal_move(board, row_of(q), col_of(q), BLACK)) {
            maximum = score;
            best = q;
        }
    }
    return best;
}
#endif

static int course_move(const int8_t *b,int side,int ms,const EngineConfig *cfg,SearchStats *st,
                       int n,const int *h) {
    course_shape(n,h);
#if BLACK_JOIN && JOIN_BLOCK
    if (side == BLACK && n == 2 && b[h[0]] == BLACK && b[h[1]] == WHITE) {
        int point = opening_black_support(b, h[0], h[1]);
        if (point >= 0) {
            /* Black's near-center support is a candidate to
             * investigate when there is time for a real search. */
            if (ms >= 300) {
                EngineConfig options = *cfg;
                options.opening_prior = point + 1;
                return engine_choose_move(b, side, ms, &options, st);
            }
#if (BLACK_JOIN == 5 || BLACK_JOIN == 7) && JOIN_BLOCK >= 3
            int dr = row_of(h[1]) - row_of(h[0]);
            int dc = col_of(h[1]) - col_of(h[0]);
            if (ms >= 300 && abs(dr) + abs(dc) == 2 && (!dr || !dc)) {
                /* Compare crossing and perpendicular development against
                 * real replies when white keeps an axial two-square distance. */
                EngineConfig choices = *cfg;
                choices.opening_choices[0] = point;
                choices.opening_choice_count = 1;
                for (int sign = -1; sign <= 1; sign += 2) {
                    int row = row_of(h[0]) + sign * dc;
                    int col = col_of(h[0]) - sign * dr;
                    if (!in_board(row, col) || !is_legal_move(b, row, col, BLACK)) continue;
                    int reply = cell_of(row, col);
                    if (reply != point) choices.opening_choices[choices.opening_choice_count++] = reply;
                }
                if (choices.opening_choice_count > 1)
                    return engine_choose_move(b, side, ms, &choices, st);
            }
#endif
            if (st) *st = (SearchStats){.move = point};
            return point;
        }
    }
#endif
#if JOIN_BLOCK && WHITE_JOIN
    if (side == WHITE && n == 3 && b[h[0]] == BLACK && b[h[1]] == WHITE && b[h[2]] == BLACK) {
#if JOIN_BLOCK >= 3
        EngineConfig choices = *cfg;
        int point = opening_join_block(b, h[0], h[1], h[2], &choices);
#if JOIN_BLOCK == 4
        if (point >= 0 && ms >= 200)
#else
        if (point >= 0 && choices.opening_choice_count > 1 && ms >= 200)
#endif
            return engine_choose_move(b, side, ms, &choices, st);
#else
        int point = opening_join_block(b, h[0], h[1], h[2]);
#endif
        if (point >= 0) {
            if (st) *st = (SearchStats){.move = point};
            return point;
        }
    }
#endif
#if COURSE_ADAPT_WHITE
    EngineConfig selected;
    if (side == WHITE && n >= 3 && b[h[0]] == BLACK && b[h[2]] == BLACK &&
        !cfg->white_probe && !cfg->white_label && !strcmp(g_dual_profile, "sprint")) {
        const int dr = abs(row_of(h[2]) - row_of(h[0]));
        const int dc = abs(col_of(h[2]) - col_of(h[0]));
        /* Widely separated first stones leave time to create threats on
         * several rays. A touching pair calls for the regular defensive beam. */
        if (dr > 1 || dc > 1) {
            selected = *cfg;
            selected.white_width = 12;
            selected.white_risk = 100;
            selected.white_pressure = 92;
            selected.white_subtree = 1;
            selected.white_lmr = 1;
            cfg = &selected;
        }
    }
#endif
#if OPENING_INTERCEPT
    if (side == WHITE && n == 1 && b[h[0]] == BLACK) {
#if OPENING_INTERCEPT == 6 && JOIN_BLOCK == 3
        EngineConfig choices = *cfg;
        int q = intercept_first_stone(h[0], &choices);
        if (choices.opening_choice_count > 1 && ms >= 200)
            return engine_choose_move(b, side, ms, &choices, st);
#else
        int q = intercept_first_stone(h[0]);
#endif
        if (st) *st = (SearchStats){.move = q};
        return q;
    }
#endif
    /* When the entire board is one central stone, use a work cap so
     * different CPUs do not choose different search depths. Unify the
     * selected square only across exactly equivalent board symmetries. */
    if (side == WHITE && n == 1 && h[0] == cell_of(7, 7)) {
        EngineConfig first = *cfg;
        if (ms >= 2100 && !first.white_node_limit) first.white_node_limit = 1650000;
        int q = engine_choose_move(b, side, ms, &first, st);
        if (q < 0 || q >= BOARD_CELLS) return q;
        int best = q;
        for (int k = 1; k < 8; ++k) {
            int t = course_transform(q, k);
            if (t < best) best = t;
        }
        if (st) st->move = best;
        return best;
    }
    int flags=0;
    if(side==WHITE && n>=3) {
        int a=row_of(h[1])-row_of(h[0]),bb=col_of(h[1])-col_of(h[0]);
        int c=row_of(h[2])-row_of(h[0]),d=col_of(h[2])-col_of(h[0]);
        if(a*c+bb*d==0 && a*d-bb*c) {
            /* Canonicalize a perpendicular opening for consistent
             * tie breaks across rotations/reflections. */
            for(int k=0;k<8;++k) {
                int b0=course_transform(h[0],k), w0=course_transform(h[1],k);
                int b1=course_transform(h[2],k);
                if(row_of(w0)>row_of(b0) && col_of(w0)==col_of(b0) &&
                   col_of(b1)<col_of(b0) && row_of(b1)==row_of(b0)) {flags=k;break;}
            }
        }
    }
    if(!flags)return engine_choose_move(b,side,ms,cfg,st);
    int8_t mapped[225];
    int inverse[225];
    for(int q=0;q<225;++q){int x=course_transform(q,flags);mapped[x]=b[q];inverse[x]=q;}
    int j=engine_choose_move(mapped,side,ms,cfg,st);
    if(j<0||j>=225)return -1;
    if(st)st->move=inverse[j];
    return inverse[j];
}

static void session_clear(Session *s) {
    memset(s, 0, sizeof(*s));
    s->turn = BLACK;
    s->last = -1;
    s->result = 0;
    s->reason = "进行中";
    s->human_color = 0;
    s->ai_ms = 1200;
}

static void print_cell(int v, int is_last) {
    if (v == BLACK) {
        printf(is_last ? "x " : "X ");
    } else if (v == WHITE) {
        printf(is_last ? "o " : "O ");
    } else {
        printf(". ");
    }
}

static void print_board(const Session *s) {
    printf("\n    ");
    for (int c = 0; c < BOARD_N; c++) printf("%2d", c);
    printf("\n");
    for (int r = 0; r < BOARD_N; r++) {
        printf("%3d ", r);
        for (int c = 0; c < BOARD_N; c++) {
            int idx = cell_of(r, c);
            print_cell(s->b[idx], idx == s->last);
        }
        printf("\n");
    }
    printf("    X=黑 O=白 小写=最后一步\n");
    printf("手数: %d  轮到: %s\n", s->n, s->turn == BLACK ? "黑" : "白");
}

static int session_place(Session *s, int r, int c, int color, int validate) {
    if (!in_board(r, c)) return -1;
    int idx = cell_of(r, c);
    if (s->b[idx] != EMPTY) return -2;
    if (validate && !is_legal_move(s->b, r, c, color)) return -3;
    s->b[idx] = (int8_t)color;
    s->hist[s->n++] = idx;
    s->last = idx;
    if (win_at(s->b, r, c, color)) {
        s->result = color;
        s->reason = (color == BLACK) ? "黑棋五连" : "白棋五连";
    } else if (count_empty(s->b) == 0) {
        s->result = WHITE;
        s->reason = "满盘白胜";
    } else {
        s->turn = 3 - color;
    }
    return 0;
}

static void session_undo(Session *s, int plies) {
    while (plies-- > 0 && s->n > 0) {
        int idx = s->hist[--s->n];
        s->b[idx] = EMPTY;
        s->last = s->n > 0 ? s->hist[s->n - 1] : -1;
        s->turn = (s->n % 2 == 0) ? BLACK : WHITE;
        s->result = 0;
        s->reason = "进行中";
    }
}

static int save_game(const Session *s, const char *path) {
    FILE *f = fopen(path, "w");
    if (!f) return -1;
    fprintf(f, "RENJU_SAVE 1\n");
    fprintf(f, "SIZE %d\n", BOARD_N);
    fprintf(f, "RULES RIF\n");
    fprintf(f, "AI_MS %d\n", s->ai_ms);
    fprintf(f, "MOVES %d\n", s->n);
    for (int i = 0; i < s->n; i++) {
        int idx = s->hist[i];
        int color = (i % 2 == 0) ? BLACK : WHITE;
        fprintf(f, "%c %d %d\n", color == BLACK ? 'B' : 'W', row_of(idx), col_of(idx));
    }
    const char *res = "none";
    if (s->result == BLACK) {
        res = "B five";
    } else if (s->result == WHITE) {
        res = count_empty(s->b) == 0 &&
              !win_at(s->b, row_of(s->last), col_of(s->last), WHITE) ? "W full" : "W five";
    } else if (s->result == RESULT_DRAW) {
        res = "D draw";
    }
    fprintf(f, "RESULT %s\n", res);
    fclose(f);
    return 0;
}

static int load_game(Session *s, const char *path) {
    FILE *f = fopen(path, "r");
    if (!f) return -1;
    char line[256];
    int declared_moves = -1;
    Session tmp;
    session_clear(&tmp);
    tmp.ai_ms = 0;
    int line_no = 0;
    int loaded = 0;
    while (fgets(line, sizeof(line), f)) {
        line_no++;
        trim(line);
        if (!*line || line[0] == '#') continue;
        if (strncmp(line, "RENJU_SAVE", 10) == 0) continue;
        if (strncmp(line, "SIZE", 4) == 0) continue;
        if (strncmp(line, "RULES", 5) == 0) continue;
        if (strncmp(line, "AI_MS", 5) == 0) {
            sscanf(line, "AI_MS %d", &tmp.ai_ms);
            continue;
        }
        if (strncmp(line, "MOVES", 5) == 0) {
            sscanf(line, "MOVES %d", &declared_moves);
            continue;
        }
        if (strncmp(line, "RESULT", 6) == 0) continue;
        char cb = 0;
        int r = -1, c = -1;
        if (sscanf(line, "%c %d %d", &cb, &r, &c) != 3) {
            fclose(f);
            return -2;
        }
        cb = (char)toupper((unsigned char)cb);
        int color = cb == 'B' ? BLACK : (cb == 'W' ? WHITE : 0);
        if (color == 0 || color != tmp.turn) {
            fclose(f);
            return -2;
        }
        if (tmp.result != 0) {
            fclose(f);
            return -2;
        }
        if (session_place(&tmp, r, c, color, 1) != 0) {
            fclose(f);
            return -2;
        }
        loaded++;
    }
    fclose(f);
    if (declared_moves >= 0 && declared_moves != loaded) return -2;
    if (loaded == 0) return -2;
    tmp.human_color = 0;
    *s = tmp;
    return 0;
}

static int is_ai_turn(const Session *s) {
    return s->human_color != 0 && s->turn != s->human_color && s->result == 0;
}

static void ai_move(Session *s) {
    if (s->result != 0) return;
    int mv = course_move(s->b, s->turn, s->ai_ms, &g_cfg[s->turn], NULL, s->n, s->hist);
    if (mv < 0) {
        s->result = 3 - s->turn;
        s->reason = "无合法落点";
        return;
    }
    int r = row_of(mv), c = col_of(mv);
    int color = s->turn;
    session_place(s, r, c, color, 0);
    printf("AI 落子: %d %d (%s)\n", r, c, color == BLACK ? "黑" : "白");
}

static void show_help(void) {
    printf("命令: 行 列 (如 7 7) 落子 | u 悔棋 | s 保存 | r 复盘 | h 帮助 | q 返回菜单\n");
}

static void do_undo(Session *s) {
    if (s->n == 0) {
        printf("没有可悔的棋。\n");
        return;
    }
    int ask = 1;
    printf("悔棋手数 (1-3, 回车=1): ");
    fflush(stdout);
    char buf[32];
    if (fgets(buf, sizeof(buf), stdin)) {
        trim(buf);
        if (*buf) {
            int v = atoi(buf);
            if (v >= 1 && v <= 3) ask = v;
        }
    }
    if (ask > s->n) ask = s->n;
    session_undo(s, ask);
    printf("已悔棋 %d 手。\n", ask);
    if (is_ai_turn(s)) {
        printf("轮到 AI，重新落子...\n");
        ai_move(s);
    }
}

static int replay_session(const Session *src) {
    if (src->n == 0) {
        printf("当前没有棋谱可复盘。\n");
        return 0;
    }
    Session r;
    session_clear(&r);
    int step = 0;
    char buf[32];
    while (1) {
        printf("\n=== 复盘 第 %d / %d 手 ===\n", step, src->n);
        print_board(&r);
        if (r.result != 0) printf("终局: %s (%s)\n", r.result == BLACK ? "黑胜" :
                                  (r.result == WHITE ? "白胜" : "和棋"), r.reason);
        printf("[回车]下一步 [p]上一步 [a]自动到底 [q]退出复盘 > ");
        fflush(stdout);
        if (!fgets(buf, sizeof(buf), stdin)) return 0;
        trim(buf);
        if (buf[0] == 'q' || buf[0] == 'Q') break;
        if (buf[0] == 'a' || buf[0] == 'A') {
            while (step < src->n) {
                int idx = src->hist[step];
                int color = (step % 2 == 0) ? BLACK : WHITE;
                session_place(&r, row_of(idx), col_of(idx), color, 0);
                step++;
                printf("\n=== 复盘 第 %d / %d 手 ===\n", step, src->n);
                print_board(&r);
            }
            printf("\n复盘结束。\n");
            continue;
        }
        if (buf[0] == 'p' || buf[0] == 'P') {
            if (step > 0) {
                session_clear(&r);
                step--;
                for (int i = 0; i < step; i++) {
                    int idx = src->hist[i];
                    int color = (i % 2 == 0) ? BLACK : WHITE;
                    session_place(&r, row_of(idx), col_of(idx), color, 0);
                }
            }
            continue;
        }
        if (step < src->n) {
            int idx = src->hist[step];
            int color = (step % 2 == 0) ? BLACK : WHITE;
            session_place(&r, row_of(idx), col_of(idx), color, 0);
            step++;
        }
    }
    return 0;
}

static void play_game(Session *s) {
    char buf[256];
    while (s->result == 0) {
        print_board(s);
        if (is_ai_turn(s)) {
            printf("AI 思考中...\n");
            fflush(stdout);
            ai_move(s);
            if (s->result != 0) break;
            continue;
        }
        printf("%s> ", s->turn == BLACK ? "黑" : "白");
        fflush(stdout);
        if (!fgets(buf, sizeof(buf), stdin)) return;
        trim(buf);
        if (!*buf) continue;
        if (buf[0] == 'q' || buf[0] == 'Q') {
            printf("返回菜单（当前对局未自动保存）。\n");
            return;
        }
        if (buf[0] == 'h' || buf[0] == 'H') {
            show_help();
            continue;
        }
        if (buf[0] == 'u' || buf[0] == 'U') {
            do_undo(s);
            continue;
        }
        if (buf[0] == 's' || buf[0] == 'S') {
            char path[200];
            printf("保存到文件 (回车=game.txt): ");
            fflush(stdout);
            if (!fgets(path, sizeof(path), stdin)) continue;
            trim(path);
            if (!*path) snprintf(path, sizeof(path), "game.txt");
            if (save_game(s, path) == 0) {
                printf("已保存: %s\n", path);
            } else {
                printf("保存失败: %s\n", path);
            }
            continue;
        }
        if (buf[0] == 'r' || buf[0] == 'R') {
            replay_session(s);
            continue;
        }
        int r = -1, c = -1;
        if (sscanf(buf, "%d %d", &r, &c) != 2) {
            printf("输入无效。输入 \"行 列\"，或 h 查看命令。\n");
            continue;
        }
        int rc = session_place(s, r, c, s->turn, 1);
        if (rc == -1) {
            printf("坐标越界（0-14）。\n");
        } else if (rc == -2) {
            printf("该点已有棋子。\n");
        } else if (rc == -3) {
            printf("黑棋禁手或非法着法，请另择一点。\n");
        }
    }
    if (s->result != 0) {
        print_board(s);
        printf("终局: %s (%s)\n", s->result == BLACK ? "黑胜" :
               (s->result == WHITE ? "白胜" : "和棋"), s->reason);
        printf("可输入 s 保存棋谱；返回菜单后也可加载复盘。\n");
    }
}

static void start_new_game(int human_color) {
    Session s;
    session_clear(&s);
    s.human_color = human_color;
    s.ai_ms = g_ai_ms;
    if (human_color == 0) {
        printf("人人对战开始。\n");
    } else {
        printf("人机对战开始，玩家执%s，AI 执%s。\n",
               human_color == BLACK ? "黑" : "白",
               human_color == BLACK ? "白" : "黑");
    }
    show_help();
    play_game(&s);
}

static void load_and_play(void) {
    char path[200];
    printf("棋谱文件路径: ");
    fflush(stdout);
    if (!fgets(path, sizeof(path), stdin)) return;
    trim(path);
    if (!*path) {
        printf("未输入路径。\n");
        return;
    }
    Session s;
    int rc = load_game(&s, path);
    if (rc != 0) {
        printf("加载失败（文件不存在、格式错误或含非法着法）。\n");
        return;
    }
    printf("加载成功：%d 手。\n", s.n);
    print_board(&s);
    if (s.result != 0) {
        printf("该棋谱终局: %s (%s)\n", s.result == BLACK ? "黑胜" :
               (s.result == WHITE ? "白胜" : "和棋"), s.reason);
    }
    printf("输入 r 逐步复盘，或回车返回菜单: ");
    fflush(stdout);
    char buf[32];
    if (fgets(buf, sizeof(buf), stdin)) {
        trim(buf);
        if (buf[0] == 'r' || buf[0] == 'R') replay_session(&s);
    }
}

static void builtin_demo(void) {
    Session s;
    session_clear(&s);
    const int demo[][2] = {{7, 7}, {6, 6}, {6, 7}, {8, 8}, {8, 7}, {6, 8},
                           {7, 8}, {8, 6}, {9, 7}, {5, 7}, {10, 7}};
    int n = (int)(sizeof(demo) / sizeof(demo[0]));
    for (int i = 0; i < n; i++) {
        if (s.result != 0) break;
        session_place(&s, demo[i][0], demo[i][1], s.turn, 0);
    }
    printf("内置演示棋谱：%d 手。\n", s.n);
    replay_session(&s);
}

static void print_menu(void) {
    printf("\n===== 五子棋（连珠）课程程序 =====\n");
    printf("1. 人人对战\n");
    printf("2. 人机对战（玩家执黑）\n");
    printf("3. 人机对战（玩家执白）\n");
    printf("4. 加载棋谱并复盘\n");
    printf("5. 内置棋谱逐步复盘\n");
    printf("6. 手动比赛模式\n");
    printf("0. 退出\n");
    printf("选择 > ");
    fflush(stdout);
}

static void print_about(void) {
    const EngineConfig *c = &g_cfg[BLACK];
    if (g_dual) {
        printf("ID Dual profile=%s black=%s white=%s\n", g_dual_profile, c->name, g_cfg[WHITE].name);
    } else {
        printf("ID %s profile=%s pvs=%d rootvcf=%d leafvcf=%d rootcheck=%d "
               "vcfdepth=%d counter=%d width=%d deepwidth=%d deepfrom=%d depthcap=%d\n",
               c->name, c->name, c->pvs, c->root_vcf, c->leaf_vcf, c->root_check,
               c->vcf_depth, c->counter_depth, c->width, c->deep_width, c->deep_from, c->max_depth);
    }
    fflush(stdout);
}

/* The referee validates exposed positions. PUT also accepts synthetic boards
 * so rule fixtures and fixed-depth benchmarks use the same search entry. */
static void run_protocol(void) {
    int hist[BOARD_CELLS], hn=0;
    int8_t board[BOARD_CELLS] = {0};
    int turn = BLACK;
    char line[256], cmd[32];
    while (fgets(line, sizeof(line), stdin)) {
        if (sscanf(line, "%31s", cmd) != 1) continue;
        for (char *p = cmd; *p; p++) *p = (char)toupper((unsigned char)*p);
        if (strcmp(cmd, "QUIT") == 0) break;
        if (strcmp(cmd, "RESET") == 0) {
            board_clear(board);
            hn=0;
            turn = BLACK;
        } else if (strcmp(cmd, "PUT") == 0) {
            int r, c;
            char token[8] = "";
            if (sscanf(line, "%*s %d %d %7s", &r, &c, token) < 2) {
                fprintf(stderr, "ERR PUT syntax\n");
            } else if (!in_board(r, c)) {
                fprintf(stderr, "ERR PUT out of board %d %d\n", r, c);
            } else if (board[cell_of(r, c)] != EMPTY) {
                fprintf(stderr, "ERR PUT occupied %d %d\n", r, c);
            } else {
                int ch = toupper((unsigned char)token[0]);
                int color = (ch == 'B' || ch == '1') ? BLACK :
                            (ch == 'W' || ch == '2') ? WHITE : turn;
                board[cell_of(r, c)] = (int8_t)color;
                if(hn<BOARD_CELLS) hist[hn++]=cell_of(r,c);
                turn = 3 - color;
            }
        } else if (strcmp(cmd, "GO") == 0) {
            int budget = 2400;
            if (sscanf(line, "%*s %d", &budget) != 1) budget = 2400;
            budget = budget < 1 ? 1 : budget > 2700 ? 2700 : budget;
            SearchStats st;
            const EngineConfig *cfg = &g_cfg[turn];
            int mv = course_move(board, turn, budget, cfg, &st, hn, hist);
            if (cfg->verbose) {
                fprintf(stderr, "INFO move=%d score=%d depth=%d nodes=%lld time=%.1f "
                        "rootvcf=%d counter=%d shortproof=%d forcing=%d cover=%d replay=%d setup=%d audit=%d strategy=%s route=opening-seed-%lu\n", mv, st.score, st.depth,
                        st.nodes, st.elapsed_ms, st.used_root_vcf, st.counter_dropped, st.short_proof,
                        st.forcing_win, st.covered_defenses, st.replayed_proofs, st.black_setups,
                        st.audit_changed, cfg->name, opening_seed());
                fflush(stderr);
            }
            printf("MOVE %d %d\n", mv < 0 ? -1 : row_of(mv), mv < 0 ? -1 : col_of(mv));
            fflush(stdout);
        } else if (strcmp(cmd, "ABOUT") == 0) {
            print_about();
        } else if (strcmp(cmd, "BOARD") == 0) {
            for (int i = 0; i < BOARD_CELLS; i++) {
                fputc(".BW"[board[i]], stderr);
                if (col_of(i) == BOARD_N - 1) fputc('\n', stderr);
            }
        } else {
            fprintf(stderr, "ERR unknown command %s\n", cmd);
        }
    }
}

static void start_manual(int budget) {
    const int saved = g_ai_ms;
    g_ai_ms = budget;
    char choice[32];
    printf("比赛模式。选择程序执棋（1 = 黑，2 = 白）> ");
    fflush(stdout);
    if (fgets(choice, sizeof(choice), stdin)) {
        trim(choice);
        if (strcmp(choice, "1") == 0) start_new_game(WHITE);
        if (strcmp(choice, "2") == 0) start_new_game(BLACK);
    }
    g_ai_ms = saved;
}

static void run_menu(int manual_budget) {
    char choice[64];
    while (1) {
        print_menu();
        if (!fgets(choice, sizeof(choice), stdin)) break;
        trim(choice);
        switch (choice[0]) {
        case '\0': break;
        case '0': case 'q': case 'Q': puts("再见。"); return;
        case '1': start_new_game(0); break;
        case '2': start_new_game(BLACK); break;
        case '3': start_new_game(WHITE); break;
        case '4': load_and_play(); break;
        case '5': builtin_demo(); break;
        case '6': start_manual(manual_budget); break;
        default: puts("无效选择。"); break;
        }
    }
    puts("再见。");
}

/* One option table serves the console and automated runs. Read the profile
 * first and then apply overrides so argument order does not change results. */
#define OPTION(flag, field, lo, hi) {flag, offsetof(EngineConfig, field), lo, hi}
static const struct {
    const char *flag;
    size_t offset;
    int min, max;
} number_options[] = {
    OPTION("--depth", max_depth, 1, 128),
    OPTION("--width", width, 1, BOARD_CELLS),
    OPTION("--deepwidth", deep_width, 1, BOARD_CELLS),
    OPTION("--deepfrom", deep_from, 1, 128),
    OPTION("--pvs", pvs, 0, 1),
    OPTION("--lmr", lmr, 0, 1),
    OPTION("--rootvcf", root_vcf, 0, 1),
    OPTION("--leafvcf", leaf_vcf, 0, 1),
    OPTION("--rootcheck", root_check, 0, 1),
    OPTION("--wnv", white_no_vcf, 0, 1),
    OPTION("--vcfdepth", vcf_depth, 1, 112),
    OPTION("--counter", counter_depth, 1, 112),
    OPTION("--counternodes", counter_nodes, 1, INT_MAX),
    OPTION("--vcfpct", root_vcf_pct, 1, 100),
    OPTION("--defw", def_weight, 1, 200),
    OPTION("--deforder", def_order_pct, 1, 300),
    OPTION("--shape", shape_eval, 0, 1),
    OPTION("--patterns", pattern_order, 0, 1),
    OPTION("--guard", guard, 0, 2),
    OPTION("--w-pressure", white_pressure, 50, 240),
    OPTION("--w-width", white_width, 3, 20),
    OPTION("--w-quiet", white_quiet, 0, 6),
    OPTION("--w-tactical", white_tactical, 0, 2),
    OPTION("--w-defense", white_defense, 50, 300),
    OPTION("--w-extend", white_extend, 0, 2),
    OPTION("--w-guard", white_guard, 0, 2),
    OPTION("--w-cover", white_cover, 0, 1),
    OPTION("--w-replay", white_replay, 0, 1),
    OPTION("--w-risk", white_risk, 0, 400),
    OPTION("--w-leafvcf", white_leafvcf, 0, 200000),
    OPTION("--w-rescue", white_rescue, 0, 2),
    OPTION("--w-eval", white_eval, 0, 2),
    OPTION("--w-vct", white_vct, 0, 2),
    OPTION("--w-lmr", white_lmr, 0, 2),
    OPTION("--w-subtree", white_subtree, 0, 1),
    OPTION("--w-pvs-cut", white_pvs_cut, 0, 1),
    OPTION("--w-root-extra", white_root_extra, 0, 20),
    OPTION("--w-adaptive", white_adaptive, 0, 4),
    OPTION("--w-history", white_history, 0, 1),
    OPTION("--w-root-rank", white_root_rank, 0, 2),
    OPTION("--w-label", white_label, 0, 1),
    OPTION("--w-label-start", white_label_start, 0, BOARD_CELLS - 1),
    OPTION("--w-label-limit", white_label_limit, 1, BOARD_CELLS),
    OPTION("--w-node-limit", white_node_limit, 0, 200000000),
    OPTION("--w-counter", white_counter, 0, 4),
    OPTION("--w-probe", white_probe, 1, BOARD_CELLS),
    OPTION("--w-probe-start", white_probe_start, 1, BOARD_CELLS),
    OPTION("--root-trace", root_trace, 0, 1),
    OPTION("--fast-rules", fast_rules, 0, 1),
    OPTION("--black-lmr", black_lmr, 0, 2),
    OPTION("--b-node-limit", black_node_limit, 0, 200000000),
    OPTION("--partial", partial_root, 0, 1),
    OPTION("--leafnodes", leaf_nodes, 0, 2500),
    OPTION("--safety", safety_ms, 0, 10000),
};
#undef OPTION

static void usage(void) {
    puts("renju [--manual | --engine] [--ai-ms MS] [--profile NAME] [--verbose] [--about]");
    puts("Profiles: dual, sprint, kq-fast, kq-black, white, white-new, white-v2, competition, g0, g1, a, b, c, c2, c3, fused");
    fputs("Numeric search parameters:", stdout);
    for (size_t i = 0; i < sizeof(number_options) / sizeof(number_options[0]); i++)
        printf(" %s", number_options[i].flag);
    putchar('\n');
}

static int parse_int(const char *text, int min, int max, int *out) {
    char *end;
    long value = strtol(text, &end, 10);
    if (end == text || *end || value < min || value > max) return 0;
    *out = (int)value;
    return 1;
}

int main(int argc, char **argv) {
    enum { PARAM_COUNT = sizeof(number_options) / sizeof(number_options[0]) };
    int values[PARAM_COUNT];
    for (int i = 0; i < PARAM_COUNT; i++) values[i] = -1;
    const char *profile = RENJU_DEFAULT_PROFILE, *engine_name = NULL;
    int protocol = 0, manual = 0, verbose = 0, about = 0, ai_budget = 0;
    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (strcmp(arg, "--engine") == 0) protocol = 1;
        else if (strcmp(arg, "--manual") == 0) manual = 1;
        else if (strcmp(arg, "--verbose") == 0) verbose = 1;
        else if (strcmp(arg, "--about") == 0) about = 1;
        else if (strcmp(arg, "--help") == 0) { usage(); return 0; }
        else if (strcmp(arg, "--profile") == 0 && i + 1 < argc) profile = argv[++i];
        else if (strcmp(arg, "--name") == 0 && i + 1 < argc) engine_name = argv[++i];
        else if (strcmp(arg, "--ai-ms") == 0 && i + 1 < argc &&
                 parse_int(argv[i + 1], 0, INT_MAX, &ai_budget)) i++;
        else {
            int k = 0;
            while (k < PARAM_COUNT && strcmp(arg, number_options[k].flag) != 0) k++;
            if (k == PARAM_COUNT || i + 1 == argc ||
                !parse_int(argv[++i], number_options[k].min, number_options[k].max, &values[k])) {
                fprintf(stderr, "invalid option or value: %s\n", arg);
                return 2;
            }
        }
    }
    int ultimate = strcmp(profile, "ultimate") == 0;
    int initiative = strcmp(profile, "initiative") == 0;
    int sprint = strcmp(profile, "sprint") == 0;
    g_dual = ultimate || initiative || sprint || strcmp(profile, "dual") == 0;
    g_dual_profile = profile;
    if ((protocol && manual) ||
        !config_by_name(g_dual ? "kq-fast" : profile, &g_cfg[BLACK]) ||
        !config_by_name(g_dual ? "white-v2" : profile, &g_cfg[WHITE])) {
        fprintf(stderr, "invalid mode or profile: %s\n", profile);
        return 2;
    }
    if (sprint) {
#if COURSE_BLACK_MODEL
        EngineConfig *black = &g_cfg[BLACK];
        config_by_name("white-v2", black);
        black->name = "Course-ThreatMap-Black";
        black->white_width = 11;
        black->white_pressure = 130;
        black->white_history = 1;
        black->white_eval = 1;
#endif
        g_cfg[WHITE].white_root_extra = 0;
        g_cfg[WHITE].name = "White-ShapeInitiative";
        g_cfg[WHITE].white_pressure=86;
        g_cfg[WHITE].white_risk=70;
        g_cfg[WHITE].white_width=8;
#if GENERATION_STYLE
        EngineConfig *white = &g_cfg[WHITE];
        white->name = "Course-Verified-White";
        white->white_width = 14;
        white->white_quiet = 4;
        white->white_root_extra = 8;
        white->white_subtree = 1;
        white->white_lmr = 2;
#endif
#if GENERATION_STYLE == 2
        white->white_pressure = 62;
        white->white_defense = 85;
        white->white_risk = 30;
        white->white_eval = 1;
#endif
#if COURSE_SHARP_WHITE
        g_cfg[WHITE].name = "Course-White-Sharp";
        g_cfg[WHITE].white_width = 12;
        g_cfg[WHITE].white_risk = 100;
        g_cfg[WHITE].white_pressure = 92;
        g_cfg[WHITE].white_subtree = 1;
        g_cfg[WHITE].white_lmr = 1;
#endif
#ifdef RENJU_NIMBUS_OPENING_DEFAULT
        g_cfg[WHITE].white_adaptive = 4;
        g_cfg[WHITE].name = "White-Opening36";
#endif
#ifdef RENJU_ADAPTIVE_DEFAULT
        g_cfg[WHITE].white_adaptive = 2;
        g_cfg[WHITE].name = "White-Shallow36";
#endif
    } else if (ultimate) {
        g_cfg[WHITE].name = "Ultimate-White";
        g_cfg[WHITE].white_pressure = 103;
        g_cfg[WHITE].white_defense = 130;
        g_cfg[WHITE].white_rescue = 1;
        g_cfg[WHITE].white_vct = 1;
    } else if (initiative) {
        g_cfg[WHITE].name = "White-Initiative";
        g_cfg[WHITE].white_pressure = 86;
        g_cfg[WHITE].white_risk = 70;
        g_cfg[WHITE].white_width = 8;
    }
    for (int color = BLACK; color <= WHITE; color++) {
        EngineConfig *cfg = &g_cfg[color];
        for (int i = 0; i < PARAM_COUNT; i++) {
            if (values[i] >= 0) *(int *)((char *)cfg + number_options[i].offset) = values[i];
        }
        if (engine_name && !g_dual) cfg->name = engine_name;
        cfg->verbose = verbose;
    }
    if (about) { print_about(); return 0; }
    if (ai_budget > 0) g_ai_ms = ai_budget < 50 ? 50 : ai_budget > 2400 ? 2400 : ai_budget;
    int manual_budget = ai_budget > 0 ? g_ai_ms : 2400;
    engine_init();
    if (protocol) run_protocol();
    else if (manual) start_manual(manual_budget);
    else run_menu(manual_budget);
    engine_shutdown();
    return 0;
}

#undef COURSE_ADAPT_WHITE
#undef COURSE_SHARP_WHITE
#undef JOIN_MIN_DENY
#undef OPTION
#undef RENJU_DEFAULT_PROFILE
#endif /* CHESS_NO_MAIN */
