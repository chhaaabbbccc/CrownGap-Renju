/* CrownGap two-file distribution. File-local helpers below are used by chess.c. */
#ifndef CROWNGAP_CHESS_H
#define CROWNGAP_CHESS_H


/* --- renju.h --- */

#ifndef RENJU_H
#define RENJU_H

#include <stdint.h>

#define BOARD_N 15
#define BOARD_CELLS (BOARD_N * BOARD_N)

enum { EMPTY = 0, BLACK = 1, WHITE = 2 };
enum { RESULT_NONE = 0, RESULT_BLACK = BLACK, RESULT_WHITE = WHITE, RESULT_DRAW = 3 };

static inline int in_board(int r, int c) {
    return r >= 0 && r < BOARD_N && c >= 0 && c < BOARD_N;
}
static inline int cell_of(int r, int c) { return r * BOARD_N + c; }
static inline int row_of(int idx) { return idx / BOARD_N; }
static inline int col_of(int idx) { return idx % BOARD_N; }

/* Direction table: horizontal, vertical, diagonal down-right, diagonal down-left. */
extern const int DIR_DR[4];
extern const int DIR_DC[4];

void board_clear(int8_t *b);

/* Number of consecutive stones of the color at (r,c) through (r,c), inclusive. */
int consecutive_through(const int8_t *b, int r, int c, int dr, int dc);

/* True if the player who just placed at (r,c) has a winning line. White needs
 * >=5, black needs exactly 5 (an overline is not a win for black). */
int win_at(const int8_t *b, int r, int c, int color);

/* True if the given side has any five-in-a-row on the board. */
int has_five(const int8_t *b, int color);

/* Exact RIF forbidden-move test for black at empty (r,c). The board is not modified. */
int is_forbidden_black(const int8_t *b, int r, int c);

/* Same, but may temporarily mutate b and restores it; avoids a board copy. */
int is_forbidden_black_inplace(int8_t *b, int r, int c);

/* sizeof-BOARD_CELLS array acts as a board; color is BLACK or WHITE. */
int is_legal_move(const int8_t *b, int r, int c, int color);

/* Count distinct fours / threes created by a black stone at empty (r,c).
 * Exact (recursive extension legality for threes). Used by tests and diagnostics. */
int count_four_sets_black(const int8_t *b, int r, int c);
int count_three_sets_black(const int8_t *b, int r, int c);

/* Number of empty cells. */
int count_empty(const int8_t *b);

#endif


/* --- search.h --- */

#ifndef SEARCH_H
#define SEARCH_H

/* Local module integrated: renju.h */


#define SEARCH_INF 20000000
#define SEARCH_WIN 10000000
#define SEARCH_WIN_THRESHOLD 9000000

typedef struct {
    const char *name;
    int pvs;          /* principal variation search */
    int root_vcf;     /* run a root VCF prove-out before the main search */
    int leaf_vcf;     /* small VCF probe at horizon nodes */
    int root_check;   /* counter-VCF verification of top root moves */
    int max_depth;    /* hard depth cap */
    int vcf_depth;    /* root VCF ply cap */
    int counter_depth;/* defensive VCF ply cap */
    int counter_nodes;/* node cap per defensive VCF check */
    int root_vcf_pct; /* percent of the budget offered to the root VCF */
    int root_vcf_nodes;/* node cap for the root VCF */
    int def_weight;   /* opponent eval weight in percent (100 = symmetric) */
    int def_order_pct;/* defensive move-ordering weight in percent */
    int lmr;          /* late-move reductions on quiet moves */
    int white_no_vcf; /* skip root VCF and counter-check when playing white */
    int width;        /* candidate cap at the root and shallow nodes; 0 = all */
    int deep_width;   /* candidate cap at depth >= deep_from */
    int deep_from;
    int shape_eval;   /* weight distinct open threes rather than overlapping windows */
    int pattern_order;/* favor genuine multi-directional threats in ordering and LMR */
    int guard;        /* check opposing VCF before cutting the root list */
    int partial_root; /* retain a completed root improvement from an interrupted depth */
    int leaf_nodes;   /* capped continuous-four proof at volatile leaves */
    int independent;  /* use the independent threat-map search */
    int white_pressure;
    int white_width;
    int white_quiet;
    int white_tactical;
    int white_defense; /* opponent-threat weight in white move ordering, percent */
    int white_extend;  /* extend forced four sequences in the independent search */
    int white_guard;   /* drop white moves that leave a proven black VCF, 0/1/2 */
    int white_cover;   /* retain identified defenses beyond the normal beam */
    int white_replay;  /* verify a previous VCF before searching for a new one */
    int white_risk;    /* extra opponent four-source danger weight, percent */
    int white_leafvcf; /* node cap for a leaf VCF probe, 0 = off */
    int white_rescue; /* find defenses outside the root beam */
    int white_eval;   /* directional development and tempo evaluation */
    int white_vct;    /* bounded proof with exhaustive defender replies */
    int white_lmr;    /* 0 original, 1 protect defensive moves, 2 disable */
    int white_subtree;/* order root alternatives by previous iteration work */
    int white_pvs_cut;/* accept a full-depth null-window cutoff */
    int white_root_extra;
    int white_adaptive; /* 1 opening expansion, 2 shallow screening, 3 learned prior */
    int white_history; /* reorder selected non-root quiet moves */
    int white_root_rank;
    int white_label;  /* offline full-window score for each root move */
    int white_label_start, white_label_limit;
    int white_node_limit;
    int white_counter;/* post-search white defense against a proved black VCF */
    int white_probe;  /* offline counterproof for one indexed white move */
    int white_probe_start; /* optional forced setup in offline probe */
#if defined(JOIN_BLOCK) && JOIN_BLOCK >= 3
    int opening_choices[4];
    int opening_choice_count;
#endif
    int opening_prior; /* preferred root location plus one, or zero */
    int root_trace;   /* diagnostics for offline position review */
    int fast_rules;    /* screen harmless black moves before the exact rule checker */
    int black_lmr;
    int black_node_limit;
    int safety_ms;    /* reserve from the budget for output/handover */
    int verbose;
} EngineConfig;

typedef struct {
    int move;         /* -1 when no move */
    int score;
    int depth;
    long long nodes;
    double elapsed_ms;
    int used_root_vcf;
    int short_proof;
    int forcing_win;
    int counter_dropped;
    int covered_defenses;
    int replayed_proofs;
    int black_setups;
    int audit_changed;
    int fallback;
} SearchStats;

void engine_init(void);
void engine_shutdown(void);

int config_by_name(const char *name, EngineConfig *c);

/* Chooses a legal move for `color` given a raw board. Returns -1 only when the
 * board has no empty cell. `budget_ms` is the internal search budget. */
int engine_choose_move(const int8_t *board, int color, int budget_ms,
                       const EngineConfig *cfg, SearchStats *stats);

/* Rule helpers reused by the application layer. */
/* Nine-cell geometric upper bounds by unique stone set, center occupied.
 * Fours occupy the high bits and open-three starts the low five bits. */
unsigned geometric_rule_bounds(unsigned own, unsigned blockers);
int engine_is_legal(const int8_t *board, int r, int c, int color);
int white_choose_move(const int8_t *board, int color, int ms, const EngineConfig *cfg,
                      SearchStats *stats);

/* Internal consistency check: incremental make/unmake must reproduce a
 * from-scratch position at every step. Returns the number of mismatches. */
int engine_selfcheck(int trials);
int white_selfcheck(int trials);

#endif


/* --- platform.h --- */

#ifndef PLATFORM_H
#define PLATFORM_H

#include <stdint.h>

double now_ms(void);

static inline unsigned count_bits(uint32_t v) {
    v -= (v >> 1) & UINT32_C(0x55555555);
    v = (v & UINT32_C(0x33333333)) + ((v >> 2) & UINT32_C(0x33333333));
    v = (v + (v >> 4)) & UINT32_C(0x0f0f0f0f);
    return (uint32_t)(v * UINT32_C(0x01010101)) >> 24;
}

/* The bitset passed by a caller is nonzero. */
static inline int first_bit(uint64_t v) {
    v = (v & (UINT64_C(0) - v)) - 1;
    v -= (v >> 1) & UINT64_C(0x5555555555555555);
    v = (v & UINT64_C(0x3333333333333333)) + ((v >> 2) & UINT64_C(0x3333333333333333));
    v = (v + (v >> 4)) & UINT64_C(0x0f0f0f0f0f0f0f0f);
    return (int)((v * UINT64_C(0x0101010101010101)) >> 56);
}

#endif


#endif /* CROWNGAP_CHESS_H */
