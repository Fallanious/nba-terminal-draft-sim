#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <locale.h>
#include <time.h>
#include <ncurses.h>
#include <stdbool.h>
#include <math.h>

#define SIM_TEAMS 30
#define SIM_TEAM_GRID_COLS 5
#define SIM_TEAM_GRID_ROWS 6
#define SIM_TEAM_CELL_W 7
#define SIM_TEAM_PANEL_W (SIM_TEAM_GRID_COLS * SIM_TEAM_CELL_W)
#define SIM_MAX_ROUNDS 12
#define SIM_MAX_PICKS (SIM_TEAMS * SIM_MAX_ROUNDS)
#define SIM_MAX_PLAYERS 600
#define SIM_MAX_FEATURES 24
#define SIM_NAME_LEN 128
#define SIM_FACE_W 24
#define SIM_FACE_H 14
#define SIM_FACE_LINE 128
#define SIM_SHOW_FACE 0
#if SIM_SHOW_FACE
#define SIM_PANEL_H (SIM_FACE_H + 2)
#else
#define SIM_PANEL_H 9
#endif
#define SIM_MIN_COLS 78
#define SIM_LOGO_LINES 5
#define FANTASY_CAT_PANEL_H 7

static const char *const SIM_BLOCK_LOGO[SIM_LOGO_LINES] = {
    "#####  #####   ###   ##### #####     #####  ###   #   #",
    "#   #  #   #  #   #  #       #       #       #    ## ##",
    "#   #  #####  #####  #####   #       #####   #    # # #",
    "#   #  #  #   #   #  #       #           #   #    #   #",
    "#####  #   #  #   #  #       #       #####  ###   #   #",
};

static const char *const SIM_TEAM_LIST[SIM_TEAMS] = {
    "ATL", "BOS", "BRK", "CHI", "CHO", "CLE", "DAL", "DEN", "DET", "GSW",
    "HOU", "IND", "LAC", "LAL", "MEM", "MIA", "MIL", "MIN", "NOP", "NYK",
    "OKC", "ORL", "PHI", "PHX", "POR", "SAC", "SAS", "TOR", "UTA", "WAS"};

static int team_grid_index(int row, int col)
{
  return col * SIM_TEAM_GRID_ROWS + row;
}

static int team_grid_row(int ix)
{
  return ix % SIM_TEAM_GRID_ROWS;
}

static int team_grid_col(int ix)
{
  return ix / SIM_TEAM_GRID_ROWS;
}

typedef struct
{
  char name[SIM_NAME_LEN];
  char team[8];
  char id[SIM_NAME_LEN];
  char pos[4];
  double score;   /* net = off - def_adj */
  double off;     /* predicted offensive on/off impact */
  double def_adj; /* predicted defensive cost (subtracted from net) */
  double mp;
  double games; /* games played (fantasy per-game pool) */
  int age;
  int height; /* inches */
  double ts_pct;
  /* per-36 box averages */
  double s2p, s2pa, s3p, s3pa, sft, sfta;
  double sorb, sdrb, sast, sstl, sblk, stov, spf;
  int rank;     /* league: global net rank; rookie: original draft pick # */
  int draft_pk; /* original draft slot (rookie sim), 0 if unknown */
} SimPlayer;

typedef enum
{
  SIM_SORT_NET = 0,
  SIM_SORT_OFF,
  SIM_SORT_DEF,
} SimSortMode;

typedef struct
{
  double bias;
  int n_terms;
  char feature[SIM_MAX_FEATURES][16];
  double mean[SIM_MAX_FEATURES];
  double std[SIM_MAX_FEATURES];
  double weight[SIM_MAX_FEATURES];
} SimModel;

typedef struct
{
  SimPlayer pool[SIM_MAX_PLAYERS];
  int pool_count;
  bool drafted[SIM_MAX_PLAYERS];
  int order[SIM_MAX_PLAYERS];
  int available_count;
} SimPool;

typedef struct
{
  int rounds;
  int total_picks;
  const char *title;
  const char *features_path;
  const char *order_csv; /* NULL = random order each round */
  bool list_by_draft_pk;
  bool rank_by_9cat; /* Yahoo H2H 9-cat z-score sum from per-game stats */
  bool snake_draft;  /* fantasy: snake pick order, slot labels T1..Tn */
} SimDraftConfig;

static SimDraftConfig sim_cfg = {
    12,
    SIM_MAX_PICKS,
    "DRAFT 2026",
    "model/player_features_2026.csv",
    NULL,
    false,
    false,
    false,
};

static int sim_draft_teams = SIM_TEAMS;
static char sim_draft_slots[SIM_TEAMS][8];

static int team_pick_cap[SIM_TEAMS];

typedef struct
{
  int pick; /* next pick number, 1..total_picks+1 when done */
  char pick_teams[SIM_MAX_PICKS][8];
  int pick_player[SIM_MAX_PICKS];        /* pool index per overall pick slot, -1 empty */
  int roster[SIM_TEAMS][SIM_MAX_ROUNDS]; /* pool index per pick slot, -1 empty */
  int roster_count[SIM_TEAMS];
  char last_msg[SIM_NAME_LEN + 32];
} DraftState;

static void trim(char *s)
{
  if (s == NULL)
    return;
  size_t n = strlen(s);
  while (n > 0 && (s[n - 1] == '\n' || s[n - 1] == '\r' || isspace((unsigned char)s[n - 1])))
  {
    s[n - 1] = '\0';
    n--;
  }
}

static int csv_col_index(struct draftCSV *d, const char *name)
{
  for (int i = 0; i < d->num_columns; i++)
  {
    if (d->cols[i] != NULL && strcmp(d->cols[i], name) == 0)
      return i;
  }
  return -1;
}

static double parse_double(const char *s)
{
  if (s == NULL || s[0] == '\0')
    return 0.0;
  return strtod(s, NULL);
}

static int draft_teams(void)
{
  return sim_draft_teams;
}

static void sim_init_draft_slots(int n)
{
  if (n < 2)
    n = 2;
  if (n > SIM_TEAMS)
    n = SIM_TEAMS;
  sim_draft_teams = n;
  for (int i = 0; i < n; i++)
    snprintf(sim_draft_slots[i], sizeof(sim_draft_slots[i]), "T%d", i + 1);
}

static const char *draft_slot_name(int ix)
{
  if (ix >= 0 && ix < sim_draft_teams)
    return sim_draft_slots[ix];
  return "?";
}

static int team_name_to_ix(const char *abbrev);

static double score_row(struct draftCSV *d, int row, SimModel *m);

static const char *sort_label(SimSortMode mode);

static void load_side_terms(SimModel *m, const char *feat, double mean, double std,
                            double weight)
{
  if (strcmp(feat, "BIAS") == 0)
  {
    m->bias = weight;
    return;
  }
  if (m->n_terms >= SIM_MAX_FEATURES)
    return;
  strncpy(m->feature[m->n_terms], feat, sizeof(m->feature[m->n_terms]) - 1);
  m->mean[m->n_terms] = mean;
  m->std[m->n_terms] = std == 0.0 ? 1.0 : std;
  m->weight[m->n_terms] = weight;
  m->n_terms++;
}

static bool load_player_models(SimModel *off, SimModel *def, double *def_trust,
                               const char *path)
{
  FILE *f = fopen(path, "r");
  if (f == NULL)
    return false;

  char line[256];
  if (fgets(line, sizeof(line), f) == NULL)
  {
    fclose(f);
    return false;
  }

  memset(off, 0, sizeof(*off));
  memset(def, 0, sizeof(*def));
  *def_trust = 0.25;

  while (fgets(line, sizeof(line), f))
  {
    char side[16];
    char feat[32];
    double mean, std, weight;
    if (sscanf(line, " %15[^,],%31[^,],%lf,%lf,%lf", side, feat, &mean, &std, &weight) != 5)
      continue;

    if (strcmp(side, "meta") == 0 && strcmp(feat, "DEF_TRUST") == 0)
    {
      *def_trust = weight;
      continue;
    }
    if (strcmp(side, "off") == 0)
      load_side_terms(off, feat, mean, std, weight);
    else if (strcmp(side, "def") == 0)
      load_side_terms(def, feat, mean, std, weight);
  }

  fclose(f);
  return off->n_terms > 0 && def->n_terms > 0;
}

static double score_row(struct draftCSV *d, int row, SimModel *m)
{
  double total = m->bias;
  for (int t = 0; t < m->n_terms; t++)
  {
    int col = csv_col_index(d, m->feature[t]);
    if (col < 0)
      continue;
    double val = parse_double(d->rows[row][col]);
    double z = (val - m->mean[t]) / m->std[t];
    total += z * m->weight[t];
  }
  return total;
}

static int cmp_player_score(const void *a, const void *b)
{
  const SimPlayer *pa = a;
  const SimPlayer *pb = b;
  if (pa->score > pb->score)
    return -1;
  if (pa->score < pb->score)
    return 1;
  return strcmp(pa->name, pb->name);
}

#define FANTASY_NCAT 9
#define FANTASY_FGA_REF 10.0
#define FANTASY_FTA_REF 4.0

/* Realism value V_real weights (tunable). Heavier counting cats first. */
#define FANTASY_W_A 1.00       /* PTS REB AST */
#define FANTASY_W_B 0.70       /* STL BLK 3PM */
#define FANTASY_W_C 0.10       /* FG% FT% TOV (TOV subtracts) */
#define FANTASY_STARDOM 0.00   /* scorers get over-drafted */
#define FANTASY_MIN_TRUST 0.15 /* minutes/role trust */
#define FANTASY_SCAR_K 0.40    /* position scarcity bump */

/* Expected Category Wins + punt detection (tunable). */
#define FANTASY_TENSION 0.80
#define FANTASY_PUNT_ENTER (-0.80)
#define FANTASY_PUNT_EXIT (-0.30)
#define FANTASY_PUNT_MIN_ROUND 3
#define FANTASY_MAX_PUNTS 3
#define FANTASY_R_FIT 5.0
#define FANTASY_FIT_SCALE 3.0
#define FANTASY_REACH_SIGMA 0.40
#define FANTASY_PI 3.14159265358979323846

static const char *const FANTASY_CAT_ABBR[FANTASY_NCAT] = {
    "PTS", "REB", "AST", "STL", "BLK", "3PM", "FG%", "FT%", "TOV"};

typedef struct
{
  double cat_mean[FANTASY_NCAT];
  double cat_std[FANTASY_NCAT];
  int pool_count;
} FantasyCtx;

static FantasyCtx fantasy_ctx;
static double fantasy_user_avg[FANTASY_NCAT];
static double fantasy_field_avg[FANTASY_NCAT];
static double fantasy_user_delta[FANTASY_NCAT];
static int fantasy_field_teams;
static int fantasy_cats_ahead;

/* V_real spread (for scaling CPU reach noise + fit term). */
static double fantasy_vreal_std = 1.0;
/* Per-team punt flags; persists within a draft. */
static bool fantasy_punt[SIM_TEAMS][FANTASY_NCAT];
static int fantasy_user_team_ix = -1;
/* Complement display lens + suggestions. */
static int fantasy_lens = 0; /* 0=Flip 1=Value 2=Stack */
static int fantasy_sugg[3];
static int fantasy_sugg_n = 0;

static void player_9cat_values(const SimPlayer *p, double out[FANTASY_NCAT])
{
  double fga = p->s2pa + p->s3pa;

  out[0] = 2.0 * p->s2p + 3.0 * p->s3p + p->sft;      /* PTS */
  out[1] = p->sorb + p->sdrb;                         /* REB */
  out[2] = p->sast;                                   /* AST */
  out[3] = p->sstl;                                   /* STL */
  out[4] = p->sblk;                                   /* BLK */
  out[5] = p->s3p;                                    /* 3PM */
  out[6] = fga > 0.0 ? (p->s2p + p->s3p) / fga : 0.0; /* FG% */
  out[7] = p->sfta > 0.0 ? p->sft / p->sfta : 0.0;    /* FT% */
  out[8] = p->stov;                                   /* TOV */
}

static double fantasy_pct_weight(double attempts, double ref)
{
  double w = attempts / ref;
  if (w > 1.0)
    return 1.0;
  if (w < 0.0)
    return 0.0;
  return w;
}

static void fantasy_col_z(const double vals[SIM_MAX_PLAYERS][FANTASY_NCAT], int n,
                          int col, double *mean, double *std)
{
  *mean = 0.0;
  for (int i = 0; i < n; i++)
    *mean += vals[i][col];
  *mean /= n;

  *std = 0.0;
  for (int i = 0; i < n; i++)
  {
    double d = vals[i][col] - *mean;
    *std += d * d;
  }
  *std = sqrt(*std / n);
  if (*std < 1e-9)
    *std = 1.0;
}

static void fantasy_series_z(const double *series, int n, double *mean, double *std)
{
  *mean = 0.0;
  for (int i = 0; i < n; i++)
    *mean += series[i];
  *mean /= n;

  *std = 0.0;
  for (int i = 0; i < n; i++)
  {
    double d = series[i] - *mean;
    *std += d * d;
  }
  *std = sqrt(*std / n);
  if (*std < 1e-9)
    *std = 1.0;
}

static int cmp_double_desc(const void *a, const void *b)
{
  double da = *(const double *)a;
  double db = *(const double *)b;
  if (da > db)
    return -1;
  if (da < db)
    return 1;
  return 0;
}

static void apply_9cat_ranking(SimPool *sp)
{
  int n = sp->pool_count;
  if (n <= 0)
    return;

  double vals[SIM_MAX_PLAYERS][FANTASY_NCAT];
  double mp_vals[SIM_MAX_PLAYERS];
  double base[SIM_MAX_PLAYERS];
  double sorted[SIM_MAX_PLAYERS];
  double mean[FANTASY_NCAT];
  double std[FANTASY_NCAT];
  double mp_mean, mp_std;

  for (int i = 0; i < n; i++)
  {
    player_9cat_values(&sp->pool[i], vals[i]);
    mp_vals[i] = sp->pool[i].mp;
  }

  for (int c = 0; c < FANTASY_NCAT; c++)
    fantasy_col_z(vals, n, c, &mean[c], &std[c]);
  fantasy_series_z(mp_vals, n, &mp_mean, &mp_std);

  fantasy_ctx.pool_count = n;
  for (int c = 0; c < FANTASY_NCAT; c++)
  {
    fantasy_ctx.cat_mean[c] = mean[c];
    fantasy_ctx.cat_std[c] = std[c];
  }

  /* Realism value V_real: tiered category weights + stardom + minutes trust. */
  for (int i = 0; i < n; i++)
  {
    const SimPlayer *p = &sp->pool[i];
    double z[FANTASY_NCAT];
    double fga = p->s2pa + p->s3pa;
    double v;

    for (int c = 0; c < FANTASY_NCAT; c++)
      z[c] = (vals[i][c] - mean[c]) / std[c];

    v = FANTASY_W_A * (z[0] + z[1] + z[2]);
    v += FANTASY_W_B * (z[3] + z[4] + z[5]);
    v += FANTASY_W_C * (z[6] * fantasy_pct_weight(fga, FANTASY_FGA_REF) +
                        z[7] * fantasy_pct_weight(p->sfta, FANTASY_FTA_REF) -
                        z[8]);
    if (z[0] > 1.0)
      v += FANTASY_STARDOM * (z[0] - 1.0);
    v += FANTASY_MIN_TRUST * ((mp_vals[i] - mp_mean) / mp_std);

    base[i] = v;
  }

  /* Position scarcity: thinner positions among the early-round tier get a bump. */
  for (int i = 0; i < n; i++)
    sorted[i] = base[i];
  qsort(sorted, (size_t)n, sizeof(double), cmp_double_desc);
  {
    int cut_ix = 5 * draft_teams() - 1;
    if (cut_ix >= n)
      cut_ix = n - 1;
    if (cut_ix < 0)
      cut_ix = 0;
    double cutoff = sorted[cut_ix];
    int supply_max = 1;

    for (int i = 0; i < n; i++)
    {
      const char *pos = sp->pool[i].pos;
      int supply = 0;
      for (int j = 0; j < n; j++)
      {
        if (base[j] < cutoff)
          continue;
        if (pos[0] == '\0' || strcmp(sp->pool[j].pos, pos) == 0)
          supply++;
      }
      if (supply > supply_max)
        supply_max = supply;
      sp->pool[i].score = base[i]; /* temp; scarcity added below */
      sp->pool[i].off = (double)supply;
      sp->pool[i].def_adj = 0.0;
    }

    for (int i = 0; i < n; i++)
    {
      double supply = sp->pool[i].off;
      sp->pool[i].score =
          base[i] + FANTASY_SCAR_K * (1.0 - supply / (double)supply_max);
      sp->pool[i].off = 0.0;
    }
  }

  /* Spread of V_real for CPU noise / fit scaling. */
  {
    double s_mean = 0.0;
    double s_std = 0.0;
    for (int i = 0; i < n; i++)
      s_mean += sp->pool[i].score;
    s_mean /= n;
    for (int i = 0; i < n; i++)
    {
      double d = sp->pool[i].score - s_mean;
      s_std += d * d;
    }
    s_std = sqrt(s_std / n);
    fantasy_vreal_std = s_std < 1e-9 ? 1.0 : s_std;
  }

  qsort(sp->pool, (size_t)n, sizeof(SimPlayer), cmp_player_score);
  for (int i = 0; i < n; i++)
    sp->pool[i].rank = i + 1;
}

static int fantasy_roster_indices(const DraftState *dr, int team_ix, int out[SIM_MAX_ROUNDS])
{
  int n = 0;

  if (team_ix < 0)
    return 0;
  for (int i = 0; i < dr->roster_count[team_ix]; i++)
  {
    int pi = dr->roster[team_ix][i];
    if (pi >= 0)
      out[n++] = pi;
  }
  return n;
}

static void fantasy_aggregate_players(SimPool *sp, const int *indices, int n,
                                      double raw[FANTASY_NCAT])
{
  double fgm = 0.0;
  double fga = 0.0;
  double ftm = 0.0;
  double fta = 0.0;

  for (int c = 0; c < FANTASY_NCAT; c++)
    raw[c] = 0.0;

  for (int i = 0; i < n; i++)
  {
    int pi = indices[i];
    double vals[FANTASY_NCAT];

    if (pi < 0 || pi >= sp->pool_count)
      continue;
    player_9cat_values(&sp->pool[pi], vals);
    for (int c = 0; c < 6; c++)
      raw[c] += vals[c];
    raw[8] += vals[8];
    fgm += sp->pool[pi].s2p + sp->pool[pi].s3p;
    fga += sp->pool[pi].s2pa + sp->pool[pi].s3pa;
    ftm += sp->pool[pi].sft;
    fta += sp->pool[pi].sfta;
  }

  raw[6] = fga > 0.0 ? fgm / fga : 0.0;
  raw[7] = fta > 0.0 ? ftm / fta : 0.0;
}

static void fantasy_team_roster_avg(SimPool *sp, const DraftState *dr, int team_ix,
                                    double avg[FANTASY_NCAT])
{
  int indices[SIM_MAX_ROUNDS];
  int n = fantasy_roster_indices(dr, team_ix, indices);
  double raw[FANTASY_NCAT];
  int c;

  for (c = 0; c < FANTASY_NCAT; c++)
    avg[c] = 0.0;
  if (n <= 0)
    return;

  fantasy_aggregate_players(sp, indices, n, raw);
  for (c = 0; c < 6; c++)
    avg[c] = raw[c] / (double)n;
  avg[6] = raw[6];
  avg[7] = raw[7];
  avg[8] = raw[8] / (double)n;
}

static bool fantasy_cat_lower_better(int cat)
{
  return cat == 8;
}

static double fantasy_favorable_delta(int cat, double user_v, double field_v)
{
  if (fantasy_cat_lower_better(cat))
    return field_v - user_v;
  return user_v - field_v;
}

static void fantasy_field_averages(const double team_avg[SIM_TEAMS][FANTASY_NCAT],
                                   const int roster_counts[SIM_TEAMS], int nteams,
                                   int user_ix, double field_avg[FANTASY_NCAT],
                                   int *field_count)
{
  int c;
  int t;
  int nfield = 0;

  for (c = 0; c < FANTASY_NCAT; c++)
    field_avg[c] = 0.0;

  for (t = 0; t < nteams; t++)
  {
    if (t == user_ix || roster_counts[t] <= 0)
      continue;
    nfield++;
    for (c = 0; c < FANTASY_NCAT; c++)
      field_avg[c] += team_avg[t][c];
  }

  if (nfield <= 0)
  {
    if (field_count != NULL)
      *field_count = 0;
    return;
  }

  for (c = 0; c < FANTASY_NCAT; c++)
    field_avg[c] /= (double)nfield;
  if (field_count != NULL)
    *field_count = nfield;
}

static double fantasy_margin_z(int cat, double user_v, double field_v)
{
  return fantasy_favorable_delta(cat, user_v, field_v) / fantasy_ctx.cat_std[cat];
}

static double fantasy_pwin(double m)
{
  return 1.0 / (1.0 + exp(-m / FANTASY_TENSION));
}

static void fantasy_avg_with(SimPool *sp, const int *idx, int n, int extra,
                             double avg[FANTASY_NCAT])
{
  int tmp[SIM_MAX_ROUNDS + 1];
  int m = 0;
  double raw[FANTASY_NCAT];

  for (int i = 0; i < n && m < SIM_MAX_ROUNDS + 1; i++)
    tmp[m++] = idx[i];
  if (extra >= 0 && m < SIM_MAX_ROUNDS + 1)
    tmp[m++] = extra;

  for (int c = 0; c < FANTASY_NCAT; c++)
    avg[c] = 0.0;
  if (m <= 0)
    return;

  fantasy_aggregate_players(sp, tmp, m, raw);
  for (int c = 0; c < 6; c++)
    avg[c] = raw[c] / (double)m;
  avg[6] = raw[6];
  avg[7] = raw[7];
  avg[8] = raw[8] / (double)m;
}

static double fantasy_ecw(const double avg[FANTASY_NCAT],
                          const double field[FANTASY_NCAT], const bool punt[FANTASY_NCAT])
{
  double s = 0.0;
  for (int c = 0; c < FANTASY_NCAT; c++)
  {
    if (punt != NULL && punt[c])
      continue;
    s += fantasy_pwin(fantasy_margin_z(c, avg[c], field[c]));
  }
  return s;
}

static double fantasy_decw(SimPool *sp, const int *idx, int n,
                           const double field[FANTASY_NCAT],
                           const bool punt[FANTASY_NCAT], int pi)
{
  double a0[FANTASY_NCAT];
  double a1[FANTASY_NCAT];

  fantasy_avg_with(sp, idx, n, -1, a0);
  fantasy_avg_with(sp, idx, n, pi, a1);
  return fantasy_ecw(a1, field, punt) - fantasy_ecw(a0, field, punt);
}

static double fantasy_player_z(SimPool *sp, int pi, int cat)
{
  double v[FANTASY_NCAT];
  double z;

  player_9cat_values(&sp->pool[pi], v);
  z = (v[cat] - fantasy_ctx.cat_mean[cat]) / fantasy_ctx.cat_std[cat];
  if (cat == 8)
    z = -z;
  return z;
}

static int fantasy_flip_count(SimPool *sp, const int *idx, int n,
                              const double field[FANTASY_NCAT],
                              const bool punt[FANTASY_NCAT], int pi)
{
  double a0[FANTASY_NCAT];
  double a1[FANTASY_NCAT];
  int f = 0;

  fantasy_avg_with(sp, idx, n, -1, a0);
  fantasy_avg_with(sp, idx, n, pi, a1);
  for (int c = 0; c < FANTASY_NCAT; c++)
  {
    if (punt != NULL && punt[c])
      continue;
    if (fantasy_margin_z(c, a0[c], field[c]) <= 0.0 &&
        fantasy_margin_z(c, a1[c], field[c]) > 0.0)
      f++;
  }
  return f;
}

static double fantasy_stack_score(SimPool *sp, const int *idx, int n,
                                  const double field[FANTASY_NCAT],
                                  const bool punt[FANTASY_NCAT], int pi)
{
  double a0[FANTASY_NCAT];
  double s = 0.0;

  fantasy_avg_with(sp, idx, n, -1, a0);
  for (int c = 0; c < FANTASY_NCAT; c++)
  {
    if (punt != NULL && punt[c])
      continue;
    if (fantasy_margin_z(c, a0[c], field[c]) > 0.0)
      s += fantasy_player_z(sp, pi, c);
  }
  return s;
}

static void fantasy_update_punts(int team, const double m[FANTASY_NCAT], int round)
{
  int cnt = 0;

  if (team < 0 || round < FANTASY_PUNT_MIN_ROUND)
    return;

  for (int c = 0; c < FANTASY_NCAT; c++)
  {
    if (fantasy_punt[team][c])
    {
      if (m[c] > FANTASY_PUNT_EXIT)
        fantasy_punt[team][c] = false;
    }
    else if (m[c] < FANTASY_PUNT_ENTER)
      fantasy_punt[team][c] = true;
  }

  for (int c = 0; c < FANTASY_NCAT; c++)
    if (fantasy_punt[team][c])
      cnt++;

  while (cnt > FANTASY_MAX_PUNTS)
  {
    int best_c = -1;
    double best_m = -1e18;
    for (int c = 0; c < FANTASY_NCAT; c++)
    {
      if (fantasy_punt[team][c] && m[c] > best_m)
      {
        best_m = m[c];
        best_c = c;
      }
    }
    if (best_c < 0)
      break;
    fantasy_punt[team][best_c] = false;
    cnt--;
  }
}

static void fantasy_punt_init(int user_ix)
{
  static const int seeds[6] = {8, 6, 7, 2, -1, -1};

  for (int t = 0; t < SIM_TEAMS; t++)
    for (int c = 0; c < FANTASY_NCAT; c++)
      fantasy_punt[t][c] = false;

  for (int t = 0; t < SIM_TEAMS; t++)
  {
    int s;
    if (t == user_ix)
      continue;
    s = seeds[rand() % 6];
    if (s >= 0)
      fantasy_punt[t][s] = true;
  }
}

static double fantasy_gauss(void)
{
  double u1 = (rand() + 1.0) / ((double)RAND_MAX + 2.0);
  double u2 = (rand() + 1.0) / ((double)RAND_MAX + 2.0);
  return sqrt(-2.0 * log(u1)) * cos(2.0 * FANTASY_PI * u2);
}

static void fantasy_compute_suggestions(SimPool *sp, const DraftState *dr, int user_ix)
{
  int idx[SIM_MAX_ROUNDS];
  int n = fantasy_roster_indices(dr, user_ix, idx);
  const bool *punt = user_ix >= 0 ? fantasy_punt[user_ix] : NULL;
  double best_val[3] = {-1e18, -1e18, -1e18};
  int best_pi[3] = {-1, -1, -1};

  fantasy_sugg_n = 0;
  fantasy_sugg[0] = fantasy_sugg[1] = fantasy_sugg[2] = -1;

  if (user_ix < 0 || n <= 0 || fantasy_field_teams <= 0)
    return;

  for (int pi = 0; pi < sp->pool_count; pi++)
  {
    double metric;

    if (sp->drafted[pi])
      continue;

    if (fantasy_lens == 2)
      metric = fantasy_stack_score(sp, idx, n, fantasy_field_avg, punt, pi);
    else if (fantasy_lens == 1)
      metric = fantasy_decw(sp, idx, n, fantasy_field_avg, punt, pi);
    else
      metric = 1000.0 * fantasy_flip_count(sp, idx, n, fantasy_field_avg, punt, pi) +
               fantasy_decw(sp, idx, n, fantasy_field_avg, punt, pi);

    for (int s = 0; s < 3; s++)
    {
      if (metric > best_val[s])
      {
        for (int k = 2; k > s; k--)
        {
          best_val[k] = best_val[k - 1];
          best_pi[k] = best_pi[k - 1];
        }
        best_val[s] = metric;
        best_pi[s] = pi;
        break;
      }
    }
  }

  for (int s = 0; s < 3; s++)
  {
    if (best_pi[s] >= 0)
      fantasy_sugg[fantasy_sugg_n++] = best_pi[s];
  }
}

static void fantasy_refresh_categories(SimPool *sp, const DraftState *dr, int user_ix)
{
  double team_avg[SIM_TEAMS][FANTASY_NCAT];
  int roster_counts[SIM_TEAMS];
  int nteams = draft_teams();
  int t;
  int c;

  for (t = 0; t < nteams; t++)
  {
    roster_counts[t] = dr->roster_count[t];
    fantasy_team_roster_avg(sp, dr, t, team_avg[t]);
  }

  fantasy_field_averages(team_avg, roster_counts, nteams, user_ix,
                         fantasy_field_avg, &fantasy_field_teams);
  fantasy_cats_ahead = 0;

  if (user_ix < 0 || roster_counts[user_ix] <= 0)
  {
    for (c = 0; c < FANTASY_NCAT; c++)
    {
      fantasy_user_avg[c] = 0.0;
      fantasy_user_delta[c] = 0.0;
    }
    return;
  }

  fantasy_user_team_ix = user_ix;

  for (c = 0; c < FANTASY_NCAT; c++)
  {
    fantasy_user_avg[c] = team_avg[user_ix][c];
    if (fantasy_field_teams <= 0)
      fantasy_user_delta[c] = 0.0;
    else
      fantasy_user_delta[c] =
          fantasy_favorable_delta(c, fantasy_user_avg[c], fantasy_field_avg[c]);
    if (fantasy_user_delta[c] > 1e-9)
      fantasy_cats_ahead++;
  }

  if (fantasy_field_teams > 0)
  {
    double m[FANTASY_NCAT];
    for (c = 0; c < FANTASY_NCAT; c++)
      m[c] = fantasy_margin_z(c, fantasy_user_avg[c], fantasy_field_avg[c]);
    fantasy_update_punts(user_ix, m, roster_counts[user_ix]);
  }

  fantasy_compute_suggestions(sp, dr, user_ix);
}

static void ui_draw_box(int y, int x, int w, int h);

static const char *ui_team_label(int ix);
static void ui_big_board(const DraftState *dr, const SimPool *sp,
                         const char *user_team);

static bool fantasy_user_is_punt(int cat)
{
  return fantasy_user_team_ix >= 0 && fantasy_punt[fantasy_user_team_ix][cat];
}

static void ui_fantasy_cat_cell(int y, int x, int cat, bool has_field)
{
  char val[16];
  char delta[16];
  double d = fantasy_user_delta[cat];
  bool punt = fantasy_user_is_punt(cat);

  if (!has_field)
  {
    mvprintw(y, x, "%-3s  --", FANTASY_CAT_ABBR[cat]);
    return;
  }

  if (cat == 6 || cat == 7)
  {
    snprintf(val, sizeof(val), "%4.1f%%", fantasy_user_avg[cat] * 100.0);
    snprintf(delta, sizeof(delta), "%+4.1f", d * 100.0);
  }
  else
  {
    snprintf(val, sizeof(val), "%4.1f", fantasy_user_avg[cat]);
    snprintf(delta, sizeof(delta), "%+4.1f", d);
  }

  if (punt)
  {
    attron(A_DIM);
    mvprintw(y, x, "%3s %s PUNT", FANTASY_CAT_ABBR[cat], val);
    attroff(A_DIM);
    return;
  }

  if (d > ((cat == 6 || cat == 7) ? 0.0005 : 0.05))
    attron(COLOR_PAIR(3));
  else if (d < ((cat == 6 || cat == 7) ? -0.0005 : -0.05))
    attron(A_DIM);
  mvprintw(y, x, "%3s %s %s", FANTASY_CAT_ABBR[cat], val, delta);
  if (d > ((cat == 6 || cat == 7) ? 0.0005 : 0.05))
    attroff(COLOR_PAIR(3));
  else if (d < ((cat == 6 || cat == 7) ? -0.0005 : -0.05))
    attroff(A_DIM);
}

static const char *fantasy_lens_name(void)
{
  switch (fantasy_lens)
  {
  case 1:
    return "Best value (dECW)";
  case 2:
    return "Stack strengths";
  default:
    return "Flip close cats";
  }
}

static void ui_fantasy_category_panel(int top, int w, int n_picks, SimPool *sp)
{
  int row;
  int cat_w;

  if (fantasy_ctx.pool_count <= 0 || w < 20)
    return;

  ui_draw_box(top, 0, w, FANTASY_CAT_PANEL_H);
  attron(COLOR_PAIR(2) | A_BOLD);
  mvprintw(top, 2, " CATEGORY TRACKER ");
  attroff(COLOR_PAIR(2) | A_BOLD);

  row = top + 1;
  if (n_picks <= 0)
  {
    attron(COLOR_PAIR(4));
    mvprintw(row, 2, "Roster averages vs other teams appear after your first pick.");
    attroff(COLOR_PAIR(4));
    return;
  }

  if (fantasy_field_teams <= 0)
    mvprintw(row, 2, "Your roster avg (%d drafted) - waiting on other teams", n_picks);
  else
    mvprintw(row, 2, "Your avg vs mean of %d other team(s) (%d drafted)",
             fantasy_field_teams, n_picks);
  row++;

  cat_w = (w - 4) / 5;
  if (cat_w < 14)
    cat_w = 14;
  for (int c = 0; c < 5; c++)
    ui_fantasy_cat_cell(row, 2 + c * cat_w, c, fantasy_field_teams > 0);
  row++;
  for (int c = 5; c < FANTASY_NCAT; c++)
    ui_fantasy_cat_cell(row, 2 + (c - 5) * cat_w, c, fantasy_field_teams > 0);
  row++;

  attron(COLOR_PAIR(4));
  if (fantasy_field_teams > 0)
    mvprintw(row, 2, "Ahead in %d/%d categories  |  value  delta vs draft avg",
             fantasy_cats_ahead, FANTASY_NCAT);
  else
    mvprintw(row, 2, "value = per-player roster avg  |  delta vs other teams");
  attroff(COLOR_PAIR(4));
  row++;

  attron(A_BOLD);
  mvprintw(row, 2, "Targets [%s]:", fantasy_lens_name());
  attroff(A_BOLD);
  if (fantasy_field_teams <= 0 || fantasy_sugg_n == 0)
    printw(" (draft more / waiting on field)");
  else
  {
    attron(COLOR_PAIR(3));
    for (int s = 0; s < fantasy_sugg_n; s++)
    {
      int pi = fantasy_sugg[s];
      if (pi < 0)
        break;
      printw("  %s", sp->pool[pi].name);
    }
    attroff(COLOR_PAIR(3));
  }
}

static int fantasy_team_cat_rank(const double team_avg[SIM_TEAMS][FANTASY_NCAT],
                                 const int roster_counts[SIM_TEAMS], int nteams,
                                 int team_ix, int cat)
{
  double v = team_avg[team_ix][cat];
  int rank = 1;
  int t;

  if (roster_counts[team_ix] <= 0)
    return 0;

  for (t = 0; t < nteams; t++)
  {
    if (t == team_ix || roster_counts[t] <= 0)
      continue;
    if (fantasy_cat_lower_better(cat))
    {
      if (team_avg[t][cat] < v - 1e-9)
        rank++;
    }
    else if (team_avg[t][cat] > v + 1e-9)
      rank++;
  }
  return rank;
}

static void ui_fantasy_avg_rank_cell(int y, int x, int cat, double avg, int rank,
                                     bool highlight_rank)
{
  char buf[16];

  if (rank <= 0)
  {
    mvprintw(y, x, "  -- ");
    return;
  }

  if (cat == 6 || cat == 7)
    snprintf(buf, sizeof(buf), "%3.0f#%-2d", avg * 100.0, rank);
  else
    snprintf(buf, sizeof(buf), "%4.1f#%-2d", avg, rank);

  if (highlight_rank && rank == 1)
    attron(COLOR_PAIR(3));
  mvprintw(y, x, "%-7s", buf);
  if (highlight_rank && rank == 1)
    attroff(COLOR_PAIR(3));
}

static void ui_fantasy_league_summary(const DraftState *dr, SimPool *sp,
                                      const char *user_team, int user_ix)
{
  double team_avg[SIM_TEAMS][FANTASY_NCAT];
  int team_rank[SIM_TEAMS][FANTASY_NCAT];
  int team_wins[SIM_TEAMS];
  int roster_counts[SIM_TEAMS];
  int order[SIM_TEAMS];
  int nteams = draft_teams();
  int n_active = 0;
  int scroll = 0;
  int ch;

  for (int t = 0; t < nteams; t++)
  {
    roster_counts[t] = dr->roster_count[t];
    fantasy_team_roster_avg(sp, dr, t, team_avg[t]);
    team_wins[t] = 0;
    for (int c = 0; c < FANTASY_NCAT; c++)
    {
      team_rank[t][c] = fantasy_team_cat_rank(team_avg, roster_counts, nteams, t, c);
      if (team_rank[t][c] == 1)
        team_wins[t]++;
    }
    if (roster_counts[t] > 0)
      order[n_active++] = t;
  }

  for (int i = 0; i < n_active; i++)
  {
    int best = i;
    for (int j = i + 1; j < n_active; j++)
    {
      if (team_wins[order[j]] > team_wins[order[best]])
        best = j;
      else if (team_wins[order[j]] == team_wins[order[best]] &&
               order[j] < order[best])
        best = j;
    }
    if (best != i)
    {
      int tmp = order[i];
      order[i] = order[best];
      order[best] = tmp;
    }
  }

  for (;;)
  {
    int rows, cols;
    int top = 3;
    int bottom;
    int list_h;
    int col_tm = 0;
    int col_w = 4;
    int col_n = 5;
    int col_cat = 9;
    int cat_step = 7;

    getmaxyx(stdscr, rows, cols);
    if (rows < 8)
      rows = 8;
    if (cols < 72)
      cols = 72;

    bottom = rows - 2;
    list_h = bottom - top + 1;
    if (list_h < 1)
      list_h = 1;

    if (scroll > n_active - list_h)
      scroll = n_active - list_h;
    if (scroll < 0)
      scroll = 0;

    clear();
    attron(COLOR_PAIR(2) | A_BOLD);
    mvprintw(0, 0, "DRAFT STANDINGS");
    attroff(COLOR_PAIR(2) | A_BOLD);
    printw("  per-player roster avg, rank within draft");
    mvprintw(1, 0, "Up/Down scroll  b=big board  q=exit");

    mvprintw(2, col_tm, "Tm");
    mvprintw(2, col_w, "W");
    mvprintw(2, col_n, "n");
    for (int c = 0; c < FANTASY_NCAT; c++)
      mvprintw(2, col_cat + c * cat_step, "%3s", FANTASY_CAT_ABBR[c]);

    if (n_active == 0)
      mvprintw(top, 0, "(no teams drafted)");

    for (int i = 0; i < list_h; i++)
    {
      int oix = scroll + i;
      int y = top + i;
      int t;

      if (oix >= n_active)
        break;
      t = order[oix];
      if (t == user_ix)
        attron(COLOR_PAIR(3));

      mvprintw(y, col_tm, "%-4s", ui_team_label(t));
      mvprintw(y, col_w, "%1d", team_wins[t]);
      mvprintw(y, col_n, "%2d", roster_counts[t]);
      for (int c = 0; c < FANTASY_NCAT; c++)
        ui_fantasy_avg_rank_cell(y, col_cat + c * cat_step, c, team_avg[t][c],
                                 team_rank[t][c], true);
      if (t == user_ix)
      {
        attroff(COLOR_PAIR(3));
        if (cols > 68)
          mvprintw(y, cols - 6, "(you)");
      }
    }

    if (user_ix >= 0 && roster_counts[user_ix] > 0)
    {
      attron(COLOR_PAIR(4));
      mvprintw(rows - 1, 0,
               "%s: %d category wins  |  avg#rank  (green = 1st in draft)",
               user_team, team_wins[user_ix]);
      attroff(COLOR_PAIR(4));
    }
    else
      mvprintw(rows - 1, 0, "avg#rank per category  (green = 1st in draft)");

    refresh();

    ch = getch();
    if (ch == 'q' || ch == 'Q' || ch == 27 || ch == '\n' || ch == KEY_ENTER)
      break;
    if (ch == 'b' || ch == 'B')
    {
      ui_big_board(dr, sp, user_team);
      continue;
    }
    if (ch == KEY_UP || ch == 'k')
    {
      if (scroll > 0)
        scroll--;
    }
    else if (ch == KEY_DOWN || ch == 'j')
    {
      if (scroll < n_active - list_h)
        scroll++;
    }
    else if (ch == KEY_PPAGE)
    {
      scroll -= list_h;
      if (scroll < 0)
        scroll = 0;
    }
    else if (ch == KEY_NPAGE)
    {
      scroll += list_h;
      if (scroll > n_active - list_h)
        scroll = n_active - list_h;
    }
  }
}

static int cmp_player_draft_pk(const void *a, const void *b)
{
  const SimPlayer *pa = a;
  const SimPlayer *pb = b;
  int pka = pa->draft_pk > 0 ? pa->draft_pk : 9999;
  int pkb = pb->draft_pk > 0 ? pb->draft_pk : 9999;

  if (pka != pkb)
    return pka - pkb;
  return strcmp(pa->name, pb->name);
}

static bool build_pool(struct draftCSV *d, SimModel *off, SimModel *def,
                       double def_trust, SimPool *sp)
{
  int col_player = csv_col_index(d, "Player");
  int col_team = csv_col_index(d, "team");
  int col_mp = csv_col_index(d, "MP");
  int col_id = csv_col_index(d, "player_id");
  int col_pos = csv_col_index(d, "Pos");
  int col_age = csv_col_index(d, "Age");
  int col_ht = csv_col_index(d, "Height");
  int col_ts = csv_col_index(d, "TS%");
  int col_2p = csv_col_index(d, "2P");
  int col_2pa = csv_col_index(d, "2PA");
  int col_3p = csv_col_index(d, "3P");
  int col_3pa = csv_col_index(d, "3PA");
  int col_ft = csv_col_index(d, "FT");
  int col_fta = csv_col_index(d, "FTA");
  int col_orb = csv_col_index(d, "ORB");
  int col_drb = csv_col_index(d, "DRB");
  int col_ast = csv_col_index(d, "AST");
  int col_stl = csv_col_index(d, "STL");
  int col_blk = csv_col_index(d, "BLK");
  int col_tov = csv_col_index(d, "TOV");
  int col_pf = csv_col_index(d, "PF");
  int col_g = csv_col_index(d, "G");
  int col_pk = csv_col_index(d, "draft_pk");

  if (col_player < 0 || col_team < 0 || col_mp < 0 || col_id < 0)
    return false;

  sp->pool_count = 0;

  double def_preds[SIM_MAX_PLAYERS];
  double off_preds[SIM_MAX_PLAYERS];

  for (int r = 0; r < d->num_rows && sp->pool_count < SIM_MAX_PLAYERS; r++)
  {
    char name[SIM_NAME_LEN];
    char team[8];
    char id[SIM_NAME_LEN];
    char pos[4];
    strncpy(name, d->rows[r][col_player] ? d->rows[r][col_player] : "", SIM_NAME_LEN - 1);
    strncpy(team, d->rows[r][col_team] ? d->rows[r][col_team] : "", 7);
    strncpy(id, d->rows[r][col_id] ? d->rows[r][col_id] : "", SIM_NAME_LEN - 1);
    pos[0] = '\0';
    if (col_pos >= 0 && d->rows[r][col_pos])
    {
      strncpy(pos, d->rows[r][col_pos], 3);
      pos[3] = '\0';
      trim(pos);
      if (strchr(pos, '-') != NULL)
        pos[strcspn(pos, "-")] = '\0';
    }
    name[SIM_NAME_LEN - 1] = '\0';
    team[7] = '\0';
    id[SIM_NAME_LEN - 1] = '\0';
    trim(name);
    trim(team);
    trim(id);

    if (name[0] == '\0')
      continue;

    int ix = sp->pool_count++;
    SimPlayer *p = &sp->pool[ix];
    strncpy(p->name, name, SIM_NAME_LEN - 1);
    strncpy(p->team, team, 7);
    strncpy(p->id, id, SIM_NAME_LEN - 1);
    strncpy(p->pos, pos, 3);
    p->pos[3] = '\0';
    p->mp = parse_double(d->rows[r][col_mp]);
    p->games = col_g >= 0 ? parse_double(d->rows[r][col_g]) : 0.0;
    p->age = col_age >= 0 ? (int)parse_double(d->rows[r][col_age]) : 0;
    p->height = col_ht >= 0 ? (int)parse_double(d->rows[r][col_ht]) : 0;
    p->ts_pct = col_ts >= 0 ? parse_double(d->rows[r][col_ts]) : 0.0;
    p->s2p = col_2p >= 0 ? parse_double(d->rows[r][col_2p]) : 0.0;
    p->s2pa = col_2pa >= 0 ? parse_double(d->rows[r][col_2pa]) : 0.0;
    p->s3p = col_3p >= 0 ? parse_double(d->rows[r][col_3p]) : 0.0;
    p->s3pa = col_3pa >= 0 ? parse_double(d->rows[r][col_3pa]) : 0.0;
    p->sft = col_ft >= 0 ? parse_double(d->rows[r][col_ft]) : 0.0;
    p->sfta = col_fta >= 0 ? parse_double(d->rows[r][col_fta]) : 0.0;
    p->sorb = col_orb >= 0 ? parse_double(d->rows[r][col_orb]) : 0.0;
    p->sdrb = col_drb >= 0 ? parse_double(d->rows[r][col_drb]) : 0.0;
    p->sast = col_ast >= 0 ? parse_double(d->rows[r][col_ast]) : 0.0;
    p->sstl = col_stl >= 0 ? parse_double(d->rows[r][col_stl]) : 0.0;
    p->sblk = col_blk >= 0 ? parse_double(d->rows[r][col_blk]) : 0.0;
    p->stov = col_tov >= 0 ? parse_double(d->rows[r][col_tov]) : 0.0;
    p->spf = col_pf >= 0 ? parse_double(d->rows[r][col_pf]) : 0.0;
    p->draft_pk = col_pk >= 0 ? (int)parse_double(d->rows[r][col_pk]) : 0;
    if (!sim_cfg.rank_by_9cat)
    {
      off_preds[ix] = score_row(d, r, off);
      def_preds[ix] = score_row(d, r, def);
    }
    p->score = 0.0;
  }

  if (sp->pool_count == 0)
    return false;

  if (sim_cfg.rank_by_9cat)
  {
    apply_9cat_ranking(sp);
  }
  else
  {
    double def_mean = 0.0;
    for (int i = 0; i < sp->pool_count; i++)
      def_mean += def_preds[i];
    def_mean /= sp->pool_count;

    for (int i = 0; i < sp->pool_count; i++)
    {
      double def_adj = def_mean + (def_preds[i] - def_mean) * def_trust;
      sp->pool[i].off = off_preds[i];
      sp->pool[i].def_adj = def_adj;
      sp->pool[i].score = off_preds[i] - def_adj;
    }

    if (sim_cfg.list_by_draft_pk)
      qsort(sp->pool, (size_t)sp->pool_count, sizeof(SimPlayer), cmp_player_draft_pk);
    else
      qsort(sp->pool, (size_t)sp->pool_count, sizeof(SimPlayer), cmp_player_score);

    for (int i = 0; i < sp->pool_count; i++)
    {
      sp->pool[i].rank = sim_cfg.list_by_draft_pk && sp->pool[i].draft_pk > 0
                             ? sp->pool[i].draft_pk
                             : (i + 1);
    }
  }

  for (int i = 0; i < sp->pool_count; i++)
  {
    sp->drafted[i] = false;
    sp->order[i] = i;
  }
  sp->available_count = sp->pool_count;
  return true;
}

static SimPool *sort_pool;
static SimSortMode sort_mode;

static double player_sort_value(const SimPlayer *p, SimSortMode mode)
{
  switch (mode)
  {
  case SIM_SORT_OFF:
    return p->off;
  case SIM_SORT_DEF:
    return -p->def_adj;
  default:
    return p->score;
  }
}

static int cmp_available(const void *a, const void *b)
{
  int ia = *(const int *)a;
  int ib = *(const int *)b;
  const SimPlayer *pa = &sort_pool->pool[ia];
  const SimPlayer *pb = &sort_pool->pool[ib];
  double va = player_sort_value(pa, sort_mode);
  double vb = player_sort_value(pb, sort_mode);
  if (va > vb)
    return -1;
  if (va < vb)
    return 1;
  return strcmp(pa->name, pb->name);
}

static const char *sort_label(SimSortMode mode)
{
  if (sim_cfg.rank_by_9cat)
    return "9Cat";
  switch (mode)
  {
  case SIM_SORT_OFF:
    return "Off";
  case SIM_SORT_DEF:
    return "Def";
  default:
    return "Net";
  }
}

static int cmp_draft_pk(const void *a, const void *b)
{
  int ia = *(const int *)a;
  int ib = *(const int *)b;
  const SimPlayer *pa = &sort_pool->pool[ia];
  const SimPlayer *pb = &sort_pool->pool[ib];
  int pka = pa->draft_pk > 0 ? pa->draft_pk : 9999;
  int pkb = pb->draft_pk > 0 ? pb->draft_pk : 9999;

  if (pka != pkb)
    return pka - pkb;
  return strcmp(pa->name, pb->name);
}

static void rebuild_available(SimPool *sp, SimSortMode mode)
{
  int n = 0;
  for (int i = 0; i < sp->pool_count; i++)
  {
    if (!sp->drafted[i])
      sp->order[n++] = i;
  }
  sp->available_count = n;
  if (n <= 1)
    return;
  sort_pool = sp;
  sort_mode = mode;
  if (sim_cfg.list_by_draft_pk)
    qsort(sp->order, (size_t)n, sizeof(int), cmp_draft_pk);
  else
    qsort(sp->order, (size_t)n, sizeof(int), cmp_available);
}

static void normalize_team_abbr(char *tm)
{
  if (tm == NULL || tm[0] == '\0')
    return;
  if (strcmp(tm, "PHO") == 0)
    strcpy(tm, "PHX");
}

static void draft_set_pick_caps_from_order(const DraftState *dr)
{
  for (int t = 0; t < SIM_TEAMS; t++)
    team_pick_cap[t] = 0;

  for (int p = 0; p < sim_cfg.total_picks; p++)
  {
    if (dr->pick_teams[p][0] == '\0')
      continue;
    int tix = team_name_to_ix(dr->pick_teams[p]);
    if (tix >= 0)
      team_pick_cap[tix]++;
  }

  for (int t = 0; t < SIM_TEAMS; t++)
  {
    if (team_pick_cap[t] == 0)
      team_pick_cap[t] = sim_cfg.rounds;
  }
}

static int team_max_picks(int team_ix)
{
  if (team_ix < 0)
    return sim_cfg.rounds;
  if (sim_cfg.order_csv != NULL)
    return team_pick_cap[team_ix];
  return sim_cfg.rounds;
}

static int team_name_to_ix(const char *abbrev)
{
  char tm[8];

  if (abbrev == NULL)
    return -1;
  strncpy(tm, abbrev, sizeof(tm) - 1);
  tm[sizeof(tm) - 1] = '\0';
  normalize_team_abbr(tm);

  if (sim_cfg.snake_draft)
  {
    for (int i = 0; i < sim_draft_teams; i++)
    {
      if (strcmp(sim_draft_slots[i], tm) == 0)
        return i;
    }
    return -1;
  }

  for (int i = 0; i < SIM_TEAMS; i++)
  {
    if (strcmp(SIM_TEAM_LIST[i], tm) == 0)
      return i;
  }
  return -1;
}

static void draft_init_order_snake(DraftState *dr)
{
  int n = sim_draft_teams;
  int order[SIM_TEAMS];

  /* T1 -> pick 1, T2 -> pick 2, ... snake reverses each round. */
  for (int i = 0; i < n; i++)
    order[i] = i;

  dr->pick = 1;
  dr->last_msg[0] = '\0';
  for (int t = 0; t < SIM_TEAMS; t++)
  {
    dr->roster_count[t] = 0;
    for (int r = 0; r < SIM_MAX_ROUNDS; r++)
      dr->roster[t][r] = -1;
  }

  for (int p = 0; p < sim_cfg.total_picks; p++)
  {
    int rnd = p / n;
    int pos = p % n;
    int slot = (rnd % 2 == 0) ? pos : (n - 1 - pos);
    int team_ix = order[slot];

    dr->pick_player[p] = -1;
    strncpy(dr->pick_teams[p], draft_slot_name(team_ix), 7);
    dr->pick_teams[p][7] = '\0';
  }
}

static void draft_init_order_random(DraftState *dr, unsigned seed)
{
  int n = draft_teams();
  int order[SIM_TEAMS];
  for (int i = 0; i < n; i++)
    order[i] = i;

  srand(seed);
  for (int i = n - 1; i > 0; i--)
  {
    int j = rand() % (i + 1);
    int tmp = order[i];
    order[i] = order[j];
    order[j] = tmp;
  }

  dr->pick = 1;
  dr->last_msg[0] = '\0';
  for (int t = 0; t < SIM_TEAMS; t++)
  {
    dr->roster_count[t] = 0;
    for (int r = 0; r < SIM_MAX_ROUNDS; r++)
      dr->roster[t][r] = -1;
  }

  for (int p = 0; p < sim_cfg.total_picks; p++)
  {
    dr->pick_player[p] = -1;
    int slot = p % n;
    strncpy(dr->pick_teams[p], SIM_TEAM_LIST[order[slot]], 7);
    dr->pick_teams[p][7] = '\0';
  }
}

static bool draft_init_order_csv(DraftState *dr, const char *path)
{
  struct draftCSV d;

  memset(&d, 0, sizeof(d));
  initDraftCSV(&d, (char *)path);
  if (d.num_rows <= 0)
  {
    freeDraftCSV(&d);
    return false;
  }

  int col_pk = csv_col_index(&d, "Pk");
  int col_tm = csv_col_index(&d, "Tm");
  if (col_pk < 0 || col_tm < 0)
  {
    freeDraftCSV(&d);
    return false;
  }

  dr->pick = 1;
  dr->last_msg[0] = '\0';
  for (int t = 0; t < SIM_TEAMS; t++)
  {
    dr->roster_count[t] = 0;
    for (int r = 0; r < SIM_MAX_ROUNDS; r++)
      dr->roster[t][r] = -1;
  }

  for (int p = 0; p < sim_cfg.total_picks; p++)
  {
    dr->pick_player[p] = -1;
    dr->pick_teams[p][0] = '\0';
  }

  for (int r = 0; r < d.num_rows; r++)
  {
    int pk = (int)parse_double(d.rows[r][col_pk]);
    if (pk < 1 || pk > sim_cfg.total_picks)
      continue;
    const char *tm = d.rows[r][col_tm];
    if (tm == NULL || tm[0] == '\0')
      continue;
    strncpy(dr->pick_teams[pk - 1], tm, 7);
    dr->pick_teams[pk - 1][7] = '\0';
    trim(dr->pick_teams[pk - 1]);
    normalize_team_abbr(dr->pick_teams[pk - 1]);
  }

  freeDraftCSV(&d);

  for (int p = 0; p < sim_cfg.total_picks; p++)
  {
    if (dr->pick_teams[p][0] == '\0')
      return false;
  }
  draft_set_pick_caps_from_order(dr);
  return true;
}

static void draft_init_order(DraftState *dr, unsigned seed)
{
  if (sim_cfg.order_csv != NULL && draft_init_order_csv(dr, sim_cfg.order_csv))
    return;
  if (sim_cfg.snake_draft)
    draft_init_order_snake(dr);
  else
    draft_init_order_random(dr, seed);
  draft_set_pick_caps_from_order(dr);
}

static int roster_pos_count(const DraftState *dr, const SimPool *sp, int team_ix,
                            const char *pos)
{
  if (pos == NULL || pos[0] == '\0')
    return 0;

  int n = 0;
  for (int i = 0; i < dr->roster_count[team_ix]; i++)
  {
    int pi = dr->roster[team_ix][i];
    if (pi >= 0 && strcmp(sp->pool[pi].pos, pos) == 0)
      n++;
  }
  return n;
}

static int cpu_pick(SimPool *sp, const DraftState *dr, int team_ix)
{
  rebuild_available(sp, SIM_SORT_NET);
  if (sp->available_count == 0)
    return -1;

  if (sim_cfg.list_by_draft_pk)
  {
    for (int i = 0; i < sp->available_count; i++)
    {
      int pi = sp->order[i];
      SimPlayer *p = &sp->pool[pi];
      if (p->pos[0] == '\0' || roster_pos_count(dr, sp, team_ix, p->pos) < 2)
        return pi;
    }
    return sp->order[0];
  }

  if (sim_cfg.rank_by_9cat)
  {
    static double team_avg[SIM_TEAMS][FANTASY_NCAT];
    int rc[SIM_TEAMS];
    double field[FANTASY_NCAT];
    double m[FANTASY_NCAT];
    int idx[SIM_MAX_ROUNDS];
    int nteams = draft_teams();
    int fcount = 0;
    int n;
    int round;
    double beta;
    double best = -1e18;
    int best_pi = -1;

    for (int t = 0; t < nteams; t++)
    {
      rc[t] = dr->roster_count[t];
      fantasy_team_roster_avg(sp, dr, t, team_avg[t]);
    }
    fantasy_field_averages(team_avg, rc, nteams, team_ix, field, &fcount);

    n = fantasy_roster_indices(dr, team_ix, idx);
    round = rc[team_ix];

    if (fcount > 0)
    {
      for (int c = 0; c < FANTASY_NCAT; c++)
        m[c] = fantasy_margin_z(c, team_avg[team_ix][c], field[c]);
      fantasy_update_punts(team_ix, m, round);
    }

    beta = (double)round / FANTASY_R_FIT;
    if (beta > 1.0)
      beta = 1.0;

    for (int i = 0; i < sp->available_count; i++)
    {
      int pi = sp->order[i];
      SimPlayer *p = &sp->pool[pi];
      double dec = 0.0;
      double noise;
      double sc;

      if (!(p->pos[0] == '\0' || roster_pos_count(dr, sp, team_ix, p->pos) < 2))
        continue;

      if (fcount > 0)
        dec = fantasy_decw(sp, idx, n, field, fantasy_punt[team_ix], pi);
      noise = fantasy_gauss() * FANTASY_REACH_SIGMA * fantasy_vreal_std;
      sc = (1.0 - beta) * p->score +
           beta * FANTASY_FIT_SCALE * dec * fantasy_vreal_std + noise;

      if (sc > best)
      {
        best = sc;
        best_pi = pi;
      }
    }

    if (best_pi >= 0)
      return best_pi;
    return sp->order[0];
  }

  for (int i = 0; i < sp->available_count; i++)
  {
    int pi = sp->order[i];
    SimPlayer *p = &sp->pool[pi];
    if (p->pos[0] == '\0' || roster_pos_count(dr, sp, team_ix, p->pos) < 2)
      return pi;
  }

  return sp->order[0];
}

static void draft_apply_pick(DraftState *dr, SimPool *sp, int team_ix, int pool_ix)
{
  if (pool_ix < 0 || pool_ix >= sp->pool_count || sp->drafted[pool_ix])
    return;

  int round_ix = dr->roster_count[team_ix];
  if (round_ix >= team_max_picks(team_ix))
    return;

  sp->drafted[pool_ix] = true;
  dr->roster[team_ix][round_ix] = pool_ix;
  dr->roster_count[team_ix]++;
  if (dr->pick >= 1 && dr->pick <= sim_cfg.total_picks)
    dr->pick_player[dr->pick - 1] = pool_ix;
}

static int draft_round(const DraftState *dr)
{
  int n = draft_teams();
  if (dr->pick > sim_cfg.total_picks)
    return sim_cfg.rounds;
  return (dr->pick - 1) / n + 1;
}

static int draft_pick_in_round(const DraftState *dr)
{
  int n = draft_teams();
  if (dr->pick > sim_cfg.total_picks)
    return n;
  return (dr->pick - 1) % n + 1;
}

static const char *draft_on_clock(const DraftState *dr)
{
  if (dr->pick > sim_cfg.total_picks)
    return "";
  return dr->pick_teams[dr->pick - 1];
}

static bool draft_is_user_turn(const DraftState *dr, const char *user_team)
{
  if (dr->pick > sim_cfg.total_picks)
    return false;
  return strcmp(dr->pick_teams[dr->pick - 1], user_team) == 0;
}

static bool draft_is_complete(const DraftState *dr)
{
  return dr->pick > sim_cfg.total_picks;
}

/* Number of picks already made (0 .. sim_cfg.total_picks). */
static int draft_picks_done(const DraftState *dr)
{
  int n = dr->pick - 1;
  if (n < 0)
    return 0;
  if (n > sim_cfg.total_picks)
    return sim_cfg.total_picks;
  return n;
}

/* Pool index for a completed pick slot (0-based), or -1 if not yet made. */
static int draft_pick_player(const DraftState *dr, int pick_ix)
{
  if (pick_ix < 0 || pick_ix >= sim_cfg.total_picks)
    return -1;
  if (pick_ix >= draft_picks_done(dr))
    return -1;
  return dr->pick_player[pick_ix];
}

static void mvprintw_utf8_col(int y, int x, int max_cols, const char *s)
{
  char buf[SIM_NAME_LEN];
  int bi = 0;
  int width = 0;
  const unsigned char *p = (const unsigned char *)s;

  if (max_cols < 1)
    return;

  while (*p && width < max_cols && bi < (int)sizeof(buf) - 4)
  {
    int char_len = 1;
    if (*p < 0x80)
      char_len = 1;
    else if ((*p & 0xE0) == 0xC0)
      char_len = 2;
    else if ((*p & 0xF0) == 0xE0)
      char_len = 3;
    else if ((*p & 0xF8) == 0xF0)
      char_len = 4;

    if (p[char_len - 1] == '\0')
      break;
    if (width + 1 > max_cols)
      break;

    for (int i = 0; i < char_len; i++)
      buf[bi++] = (char)p[i];
    p += char_len;
    width++;
  }

  buf[bi] = '\0';
  mvprintw(y, x, "%s", buf);
}

static void ui_big_board(const DraftState *dr, const SimPool *sp,
                         const char *user_team)
{
  int n_done = draft_picks_done(dr);
  int scroll = 0;
  if (n_done > 0)
  {
    int rows, cols;
    getmaxyx(stdscr, rows, cols);
    int list_h = rows - 4;
    if (list_h < 1)
      list_h = 1;
    scroll = n_done - list_h;
    if (scroll < 0)
      scroll = 0;
  }

  for (;;)
  {
    int rows, cols;
    getmaxyx(stdscr, rows, cols);
    if (rows < 6)
      rows = 6;
    if (cols < 40)
      cols = 40;

    int top = 3;
    int bottom = rows - 2;
    int list_h = bottom - top + 1;
    if (list_h < 1)
      list_h = 1;

    if (scroll > n_done - list_h)
      scroll = n_done - list_h;
    if (scroll < 0)
      scroll = 0;

    clear();
    attron(COLOR_PAIR(2));
    mvprintw(0, 0, "BIG BOARD");
    attroff(COLOR_PAIR(2));
    printw("  %d / %d picks", n_done, sim_cfg.total_picks);
    mvprintw(1, 0, "Up/Down scroll  b/Esc=close");

    const int col_pick = 0;
    const int col_rnd = 6;
    const int col_tm = 11;
    const int col_orig = 16;
    const int col_net = 22;
    const int col_name = 30;

    mvprintw(2, col_pick, "%4s", "#");
    mvprintw(2, col_rnd, "%3s", "Rnd");
    mvprintw(2, col_tm, "%3s", "Tm");
    if (sim_cfg.list_by_draft_pk)
    {
      mvprintw(2, col_orig, "%4s", "Pk");
      mvprintw(2, col_net, "%6s", "Net");
    }
    else
    {
      mvprintw(2, col_orig, "%4s", "Orig");
      mvprintw(2, col_net, "%6s", sim_cfg.rank_by_9cat ? "9Cat" : "Net");
    }
    mvprintw(2, col_name, "Player");

    if (n_done == 0)
      mvprintw(top, 0, "(no picks yet)");

    for (int i = 0; i < list_h; i++)
    {
      int pick_ix = scroll + i;
      if (pick_ix >= n_done)
        break;

      int pi = draft_pick_player(dr, pick_ix);
      if (pi < 0)
        continue;

      const SimPlayer *p = &sp->pool[pi];
      const char *tm = dr->pick_teams[pick_ix];
      int rnd = pick_ix / draft_teams() + 1;
      int y = top + i;

      bool yours = strcmp(tm, user_team) == 0;
      if (yours)
        attron(COLOR_PAIR(3));

      mvprintw(y, col_pick, "%4d", pick_ix + 1);
      mvprintw(y, col_rnd, "R%-2d", rnd);
      mvprintw(y, col_tm, "%3s", tm);
      if (sim_cfg.list_by_draft_pk)
        mvprintw(y, col_orig, "%4d", p->draft_pk > 0 ? p->draft_pk : 0);
      else
        mvprintw(y, col_orig, "%4d", p->rank);
      mvprintw(y, col_net, "%+6.2f", p->score);

      int name_cols = cols - col_name;
      if (name_cols < 1)
        name_cols = 1;
      mvprintw_utf8_col(y, col_name, name_cols, p->name);
      if (yours)
        attroff(COLOR_PAIR(3));
    }

    mvprintw(rows - 1, 0, "Showing picks %d-%d",
             n_done == 0 ? 0 : scroll + 1,
             scroll + list_h < n_done ? scroll + list_h : n_done);

    refresh();

    int ch = getch();
    if (ch == 'b' || ch == 'B' || ch == 27 || ch == 'q')
      break;
    if (ch == KEY_UP || ch == 'k')
    {
      if (scroll > 0)
        scroll--;
    }
    else if (ch == KEY_DOWN || ch == 'j')
    {
      if (scroll + list_h < n_done)
        scroll++;
    }
    else if (ch == KEY_PPAGE)
    {
      scroll -= list_h;
      if (scroll < 0)
        scroll = 0;
    }
    else if (ch == KEY_NPAGE)
    {
      scroll += list_h;
      if (scroll > n_done - list_h)
        scroll = n_done - list_h;
      if (scroll < 0)
        scroll = 0;
    }
  }
}

static void ui_init(void)
{
  setlocale(LC_ALL, "");
  initscr();
  cbreak();
  noecho();
  keypad(stdscr, TRUE);
  curs_set(0);
  if (has_colors())
  {
    start_color();
    use_default_colors();
    init_pair(1, COLOR_BLACK, COLOR_CYAN);  /* team cursor */
    init_pair(2, COLOR_CYAN, COLOR_BLACK);  /* draft header */
    init_pair(3, COLOR_GREEN, COLOR_BLACK); /* user highlight */
    init_pair(4, COLOR_WHITE, COLOR_BLACK); /* splash body */
    init_pair(5, COLOR_CYAN, COLOR_BLACK);  /* splash title / logo */
  }
}

static int ui_logo_width(void)
{
  int w = 0;
  for (int i = 0; i < SIM_LOGO_LINES; i++)
  {
    int len = (int)strlen(SIM_BLOCK_LOGO[i]);
    if (len > w)
      w = len;
  }
  return w;
}

static void ui_paint_black_screen(void)
{
  int rows, cols;
  getmaxyx(stdscr, rows, cols);
  if (has_colors())
    bkgd(COLOR_PAIR(4));
  for (int y = 0; y < rows; y++)
    for (int x = 0; x < cols; x++)
      mvaddch(y, x, ' ');
}

static void ui_draw_block_logo(int y, int cols)
{
  int logo_w = ui_logo_width();
  int x0 = (cols - logo_w) / 2;
  if (x0 < 0)
    x0 = 0;
  for (int i = 0; i < SIM_LOGO_LINES; i++)
  {
    if (has_colors())
      attron(COLOR_PAIR(5) | A_BOLD);
    mvprintw(y + i, x0, "%s", SIM_BLOCK_LOGO[i]);
    if (has_colors())
      attroff(COLOR_PAIR(5) | A_BOLD);
  }
}

static int ui_select_team_count(int min_teams, int max_teams, int default_teams)
{
  int count = default_teams;

  if (count < min_teams)
    count = min_teams;
  if (count > max_teams)
    count = max_teams;

  ui_init();

  for (;;)
  {
    int rows, cols;
    getmaxyx(stdscr, rows, cols);

    ui_paint_black_screen();

    int logo_y = 1;
    if (rows >= SIM_LOGO_LINES + 10)
      logo_y = 2;
    ui_draw_block_logo(logo_y, cols);

    const char *subtitle = "How many teams in your league?";
    int sub_x = (cols - (int)strlen(subtitle)) / 2;
    if (sub_x < 0)
      sub_x = 0;
    if (has_colors())
      attron(COLOR_PAIR(4));
    mvprintw(logo_y + SIM_LOGO_LINES + 1, sub_x, "%s", subtitle);
    attroff(COLOR_PAIR(4));

    char count_buf[16];
    snprintf(count_buf, sizeof(count_buf), "%d", count);
    int cx = (cols - (int)strlen(count_buf)) / 2;
    if (cx < 0)
      cx = 0;
    if (has_colors())
      attron(COLOR_PAIR(1) | A_BOLD);
    mvprintw(logo_y + SIM_LOGO_LINES + 4, cx, "%s", count_buf);
    attroff(COLOR_PAIR(1) | A_BOLD);

    const char *hint = "Up/Down adjust  Enter=start  q=cancel";
    int hint_x = (cols - (int)strlen(hint)) / 2;
    if (hint_x < 0)
      hint_x = 0;
    if (has_colors())
      attron(COLOR_PAIR(4));
    mvprintw(rows - 1, hint_x, "%s", hint);
    attroff(COLOR_PAIR(4));

    refresh();
    int ch = getch();

    if (ch == 'q' || ch == 27)
    {
      endwin();
      return 0;
    }
    if (ch == '\n' || ch == KEY_ENTER)
    {
      endwin();
      return count;
    }
    if (ch == KEY_UP || ch == KEY_RIGHT || ch == '+' || ch == 'k' || ch == 'l')
    {
      if (count < max_teams)
        count++;
    }
    else if (ch == KEY_DOWN || ch == KEY_LEFT || ch == '-' || ch == 'j' ||
             ch == 'h')
    {
      if (count > min_teams)
        count--;
    }
  }
}

static const char *ui_team_label(int ix)
{
  if (sim_cfg.snake_draft)
    return draft_slot_name(ix);
  return SIM_TEAM_LIST[ix];
}

static int ui_clamp_team_cursor(int cursor)
{
  int max_ix = draft_teams() - 1;
  if (cursor < 0)
    return 0;
  if (cursor > max_ix)
    return max_ix;
  return cursor;
}

static int ui_select_team(char *out_team, int out_len)
{
  ui_init();

  int cursor = 0;
  int ch;

  while (1)
  {
    int rows, cols;
    getmaxyx(stdscr, rows, cols);

    ui_paint_black_screen();

    int logo_y = 1;
    if (rows >= SIM_LOGO_LINES + 12)
      logo_y = 2;
    ui_draw_block_logo(logo_y, cols);

    int subtitle_y = logo_y + SIM_LOGO_LINES + 1;
    const char *subtitle =
        sim_cfg.snake_draft ? "Select your draft slot" : "Select your team";
    int sub_x = (cols - (int)strlen(subtitle)) / 2;
    if (sub_x < 0)
      sub_x = 0;
    if (has_colors())
      attron(COLOR_PAIR(4));
    mvprintw(subtitle_y, sub_x, "%s", subtitle);
    if (has_colors())
      attroff(COLOR_PAIR(4));

    int footer_y = rows - 1;
    const char *hint = "Arrows  Enter=confirm  q=back";
    int hint_x = (cols - (int)strlen(hint)) / 2;
    if (hint_x < 0)
      hint_x = 0;
    if (has_colors())
      attron(COLOR_PAIR(4));
    mvprintw(footer_y, hint_x, "%s", hint);
    if (has_colors())
      attroff(COLOR_PAIR(4));

    int cell_w = (cols - 4) / SIM_TEAM_GRID_COLS;
    if (cell_w < SIM_TEAM_CELL_W)
      cell_w = SIM_TEAM_CELL_W;
    int grid_w = SIM_TEAM_GRID_COLS * cell_w;
    int grid_x = (cols - grid_w) / 2;
    if (grid_x < 0)
      grid_x = 0;

    int grid_top = subtitle_y + 2;
    int grid_bottom = footer_y - 1;
    int grid_h = SIM_TEAM_GRID_ROWS;
    if (grid_bottom - grid_top + 1 < grid_h)
      grid_top = grid_bottom - grid_h + 1;
    if (grid_top < subtitle_y + 1)
      grid_top = subtitle_y + 1;
    int grid_y = grid_top + (grid_bottom - grid_top + 1 - grid_h) / 2;

    int cur_row = team_grid_row(cursor);
    int cur_col = team_grid_col(cursor);

    for (int r = 0; r < SIM_TEAM_GRID_ROWS; r++)
    {
      for (int c = 0; c < SIM_TEAM_GRID_COLS; c++)
      {
        int ix = team_grid_index(r, c);
        if (ix >= draft_teams())
          continue;
        int y = grid_y + r;
        int x = grid_x + c * cell_w;
        if (ix == cursor)
        {
          if (has_colors())
            attron(COLOR_PAIR(1) | A_BOLD);
          else
            attron(A_REVERSE);
        }
        else if (has_colors())
          attron(COLOR_PAIR(4));
        mvprintw(y, x, "%-*s", cell_w - 1, ui_team_label(ix));
        if (ix == cursor)
        {
          if (has_colors())
            attroff(COLOR_PAIR(1) | A_BOLD);
          else
            attroff(A_REVERSE);
        }
        else if (has_colors())
          attroff(COLOR_PAIR(4));
      }
    }

    refresh();
    ch = getch();

    cursor = ui_clamp_team_cursor(cursor);

    if (ch == 'q' || ch == 27)
    {
      endwin();
      return 0;
    }
    if (ch == KEY_UP || ch == 'k')
    {
      if (cur_row > 0)
        cursor = ui_clamp_team_cursor(team_grid_index(cur_row - 1, cur_col));
    }
    else if (ch == KEY_DOWN || ch == 'j')
    {
      if (cur_row < SIM_TEAM_GRID_ROWS - 1)
        cursor = ui_clamp_team_cursor(team_grid_index(cur_row + 1, cur_col));
    }
    else if (ch == KEY_LEFT || ch == 'h')
    {
      if (cur_col > 0)
        cursor = ui_clamp_team_cursor(team_grid_index(cur_row, cur_col - 1));
    }
    else if (ch == KEY_RIGHT || ch == 'l')
    {
      if (cur_col < SIM_TEAM_GRID_COLS - 1)
        cursor = ui_clamp_team_cursor(team_grid_index(cur_row, cur_col + 1));
    }
    else if (ch == '\n' || ch == KEY_ENTER)
    {
      strncpy(out_team, ui_team_label(cursor), (size_t)out_len - 1);
      out_team[out_len - 1] = '\0';
      endwin();
      return 1;
    }
  }
}

static void ui_hline(int y, int x, int len)
{
  for (int i = 0; i < len; i++)
    mvaddch(y, x + i, '-');
}

static void ui_vline(int y, int x, int len)
{
  for (int i = 0; i < len; i++)
    mvaddch(y + i, x, '|');
}

static void ui_draw_box(int y, int x, int w, int h)
{
  if (w < 2 || h < 2)
    return;
  mvaddch(y, x, '+');
  mvaddch(y, x + w - 1, '+');
  mvaddch(y + h - 1, x, '+');
  mvaddch(y + h - 1, x + w - 1, '+');
  ui_hline(y, x + 1, w - 2);
  ui_hline(y + h - 1, x + 1, w - 2);
  ui_vline(y + 1, x, h - 2);
  ui_vline(y + 1, x + w - 1, h - 2);
}

#if SIM_SHOW_FACE

static const char *ui_gray_half_char(int top_q, int bot_q)
{
  static const char *gray[8][8] = {
      {" ", " ", " ", "\xe2\x96\x91", "\xe2\x96\x91", "\xe2\x96\x92", "\xe2\x96\x92", "\xe2\x96\x84"},
      {" ", "\xe2\x96\x91", "\xe2\x96\x91", "\xe2\x96\x91", "\xe2\x96\x92", "\xe2\x96\x92", "\xe2\x96\x93", "\xe2\x96\x93"},
      {"\xe2\x96\x91", "\xe2\x96\x91", "\xe2\x96\x92", "\xe2\x96\x92", "\xe2\x96\x92", "\xe2\x96\x93", "\xe2\x96\x93", "\xe2\x96\x93"},
      {"\xe2\x96\x91", "\xe2\x96\x92", "\xe2\x96\x92", "\xe2\x96\x93", "\xe2\x96\x93", "\xe2\x96\x93", "\xe2\x96\x93", "\xe2\x96\x88"},
      {"\xe2\x96\x92", "\xe2\x96\x92", "\xe2\x96\x93", "\xe2\x96\x93", "\xe2\x96\x93", "\xe2\x96\x88", "\xe2\x96\x88", "\xe2\x96\x88"},
      {"\xe2\x96\x80", "\xe2\x96\x93", "\xe2\x96\x93", "\xe2\x96\x93", "\xe2\x96\x88", "\xe2\x96\x88", "\xe2\x96\x88", "\xe2\x96\x88"},
      {"\xe2\x96\x80", "\xe2\x96\x93", "\xe2\x96\x93", "\xe2\x96\x88", "\xe2\x96\x88", "\xe2\x96\x88", "\xe2\x96\x88", "\xe2\x96\x88"},
      {"\xe2\x96\x80", "\xe2\x96\x93", "\xe2\x96\x88", "\xe2\x96\x88", "\xe2\x96\x88", "\xe2\x96\x88", "\xe2\x96\x88", "\xe2\x96\x88"},
  };
  if (top_q < 0)
    top_q = 0;
  if (top_q > 7)
    top_q = 7;
  if (bot_q < 0)
    bot_q = 0;
  if (bot_q > 7)
    bot_q = 7;
  return gray[top_q][bot_q];
}

static int ui_silhouette_pixel_on(int col, int logical_row)
{
  double nx = (col - SIM_FACE_W / 2.0) / (SIM_FACE_W * 0.48);
  double ny = (logical_row - SIM_FACE_H * 0.72) / (SIM_FACE_H * 0.68);
  if (nx * nx + ny * ny < 1.0)
    return 1;
  if (logical_row >= SIM_FACE_H * 1.05 && logical_row < SIM_FACE_H * 1.55 &&
      fabs(nx) < 1.05 - (logical_row - SIM_FACE_H * 1.05) * 0.018)
    return 1;
  return 0;
}

static void ui_draw_face_silhouette(int y, int x)
{
  char line[SIM_FACE_LINE];
  for (int trow = 0; trow < SIM_FACE_H; trow++)
  {
    int pos = 0;
    for (int col = 0; col < SIM_FACE_W; col++)
    {
      int top_q = ui_silhouette_pixel_on(col, trow * 2) ? 7 : 0;
      int bot_q = ui_silhouette_pixel_on(col, trow * 2 + 1) ? 7 : 0;
      const char *hb = ui_gray_half_char(top_q, bot_q);
      size_t n = strlen(hb);
      if (pos + (int)n >= SIM_FACE_LINE - 1)
        break;
      memcpy(line + pos, hb, n);
      pos += (int)n;
    }
    line[pos] = '\0';
    mvprintw(y + trow, x, "%s", line);
  }
}

static int ui_load_face_lines(const char *player_id,
                              char lines[][SIM_FACE_LINE], int max_lines)
{
  char path[256];
  if (player_id == NULL || player_id[0] == '\0')
    return 0;
  snprintf(path, sizeof(path), "assets/faces/%s.txt", player_id);
  FILE *f = fopen(path, "r");
  if (f == NULL)
    return 0;

  int n = 0;
  char buf[SIM_FACE_LINE];
  while (n < max_lines && fgets(buf, sizeof(buf), f) != NULL)
  {
    buf[strcspn(buf, "\r\n")] = '\0';
    strncpy(lines[n], buf, SIM_FACE_LINE - 1);
    lines[n][SIM_FACE_LINE - 1] = '\0';
    n++;
  }
  fclose(f);
  return n;
}

static void ui_draw_face(int y, int x, const char *player_id)
{
  static char cached_id[SIM_NAME_LEN] = "";
  static char lines[SIM_FACE_H][SIM_FACE_LINE];
  static int line_count = -1;

  if (player_id == NULL)
    player_id = "";

  if (strcmp(player_id, cached_id) != 0)
  {
    line_count = ui_load_face_lines(player_id, lines, SIM_FACE_H);
    strncpy(cached_id, player_id, sizeof(cached_id) - 1);
    cached_id[sizeof(cached_id) - 1] = '\0';
  }

  if (line_count > 0)
  {
    for (int i = 0; i < line_count && i < SIM_FACE_H; i++)
      mvprintw_utf8_col(y + i, x, SIM_FACE_W, lines[i]);
  }
  else
    ui_draw_face_silhouette(y, x);
}

#endif /* SIM_SHOW_FACE */

static void ui_player_panel(int y, int x, int w, const SimPlayer *p)
{
  if (w < SIM_MIN_COLS || p == NULL)
    return;

  ui_draw_box(y, x, w, SIM_PANEL_H);

  int stat_x = x + 2;
  int stat_w = w - 4;
  if (stat_w < 20)
    stat_w = 20;

#if SIM_SHOW_FACE
  ui_draw_face(y + 1, x + 2, p->id);
  stat_x = x + 2 + SIM_FACE_W + 2;
  stat_w = w - (stat_x - x) - 2;
  if (stat_w < 20)
    stat_w = 20;
#endif

  int row = y + 1;

  attron(A_BOLD);
  mvprintw_utf8_col(row, stat_x, stat_w, p->name);
  attroff(A_BOLD);
  row++;

  if (sim_cfg.list_by_draft_pk && p->draft_pk > 0)
  {
    mvprintw(row, stat_x, "Pick #%d overall", p->draft_pk);
    row++;
  }

  char htbuf[16] = "";
  if (p->height > 0)
    snprintf(htbuf, sizeof(htbuf), "  %d'%d\"",
             p->height / 12, p->height % 12);

  mvprintw(row, stat_x, "%s  %s", p->team, p->pos[0] ? p->pos : "—");
  if (p->age > 0)
    printw("  Age %d", p->age);
  if (htbuf[0])
    printw("%s", htbuf);
  if (!sim_cfg.list_by_draft_pk)
  {
    if (sim_cfg.rank_by_9cat)
      printw("  %.0f G  %.1f MPG", p->games, p->mp);
    else
      printw("  %.0f MP", p->mp);
  }
  row++;

  if (!sim_cfg.list_by_draft_pk)
  {
    if (sim_cfg.rank_by_9cat)
      mvprintw(row, stat_x, "9Cat %+5.2f   (#%d)", p->score, p->rank);
    else
      mvprintw(row, stat_x,
               "Net %+5.1f   Off %+5.1f   Def %+5.1f   (#%d)",
               p->score, p->off, -p->def_adj, p->rank);
    row++;
  }

  if (p->ts_pct > 0.0 && p->ts_pct < 2.0)
    mvprintw(row, stat_x, "TS%% %5.1f", p->ts_pct * 100.0);
  else if (p->ts_pct > 0.0)
    mvprintw(row, stat_x, "TS%% %5.1f", p->ts_pct);
  row++;

  double pts = 2.0 * p->s2p + 3.0 * p->s3p + p->sft;
  double reb = p->sorb + p->sdrb;
  double fga = p->s2pa + p->s3pa;
  double fg_pct = fga > 0.0 ? (p->s2p + p->s3p) / fga : 0.0;
  double ft_pct = p->sfta > 0.0 ? p->sft / p->sfta : 0.0;

  mvprintw(row, stat_x,
           "PTS %4.1f  AST %4.1f  REB %4.1f  FT %4.1f  %s",
           pts, p->sast, reb, p->sft,
           sim_cfg.rank_by_9cat ? "(pg)" : "(p36)");
  row++;

  if (sim_cfg.rank_by_9cat)
  {
    mvprintw(row, stat_x,
             "3PM %4.1f  FG%% %5.1f  FT%% %5.1f  (pg)",
             p->s3p, fg_pct * 100.0, ft_pct * 100.0);
    row++;
  }

  mvprintw(row, stat_x,
           "TOV %4.1f  PF %4.1f  STL %4.1f  BLK %4.1f  %s",
           p->stov, p->spf, p->sstl, p->sblk,
           sim_cfg.rank_by_9cat ? "(pg)" : "(p36)");
}

static void ui_run_draft(const char *user_team, SimPool *sp)
{
  ui_init();

  DraftState dr;
  draft_init_order(&dr, (unsigned)time(NULL));

  int player_cursor = 0;
  int player_scroll = 0;
  SimSortMode list_sort = SIM_SORT_NET;
  int user_ix = team_name_to_ix(user_team);

  if (sim_cfg.rank_by_9cat)
  {
    srand((unsigned)time(NULL));
    fantasy_lens = 0;
    fantasy_punt_init(user_ix);
  }
  int ch;
  int header_row = sim_cfg.rank_by_9cat ? (2 + FANTASY_CAT_PANEL_H) : 2;
  int body_top_base = header_row + 1;

  while (!draft_is_complete(&dr))
  {
    rebuild_available(sp, list_sort);

    int rows, cols;
    getmaxyx(stdscr, rows, cols);
    if (rows < body_top_base + SIM_PANEL_H + 2)
      rows = body_top_base + SIM_PANEL_H + 2;
    if (cols < SIM_MIN_COLS)
      cols = SIM_MIN_COLS;

    int footer_row = rows - 1;
    int panel_top = footer_row - SIM_PANEL_H;
    int body_top = body_top_base;
    int body_bottom = panel_top - 2;
    if (body_bottom < body_top)
      body_bottom = body_top;
    int body_h = body_bottom - body_top + 1;
    if (body_h < 1)
      body_h = 1;

    int team_w = SIM_TEAM_PANEL_W;
    if (team_w > cols / 4)
      team_w = cols / 4;
    if (team_w < SIM_TEAM_CELL_W * 2)
      team_w = SIM_TEAM_CELL_W * 2;

    int cell_w = team_w / SIM_TEAM_GRID_COLS;
    if (cell_w < 5)
      cell_w = 5;

    int picks_w = 28;
    if (picks_w + team_w + 36 > cols)
      picks_w = cols - team_w - 36;
    if (picks_w < 16)
      picks_w = 16;

    int picks_x = team_w + 1;
    int list_x = picks_x + picks_w + 2;
    int list_rows = body_h - 1;
    if (list_rows < 1)
      list_rows = 1;

    bool user_turn = draft_is_user_turn(&dr, user_team);
    const char *on_clock = draft_on_clock(&dr);

    if (player_cursor >= sp->available_count)
    {
      if (sp->available_count > 0)
        player_cursor = sp->available_count - 1;
      else
        player_cursor = 0;
    }

    if (player_cursor < player_scroll)
      player_scroll = player_cursor;
    if (player_cursor >= player_scroll + list_rows)
      player_scroll = player_cursor - list_rows + 1;

    clear();

    attron(COLOR_PAIR(2));
    mvprintw(0, 0, "%s", sim_cfg.title);
    attroff(COLOR_PAIR(2));
    if (sim_cfg.list_by_draft_pk)
      printw("  Pick %d/%d  ",
             dr.pick <= sim_cfg.total_picks ? dr.pick : sim_cfg.total_picks,
             sim_cfg.total_picks);
    else
      printw("  Round %d/%d  Pick %d/%d  ",
             draft_round(&dr), sim_cfg.rounds,
             draft_pick_in_round(&dr), draft_teams());
    printw("On clock: ");
    if (user_turn)
      attron(COLOR_PAIR(3));
    printw("%s", on_clock);
    if (user_turn)
      attroff(COLOR_PAIR(3));
    if (user_turn)
      printw("  (YOUR PICK)");
    printw("  |  %d undrafted", sp->available_count);

    if (dr.last_msg[0] != '\0')
      mvprintw(1, 0, "%s", dr.last_msg);

    if (sim_cfg.rank_by_9cat)
    {
      int n_picks_early = user_ix >= 0 ? dr.roster_count[user_ix] : 0;
      fantasy_refresh_categories(sp, &dr, user_ix);
      ui_fantasy_category_panel(2, cols, n_picks_early, sp);
    }

    int n_picks = user_ix >= 0 ? dr.roster_count[user_ix] : 0;

    mvprintw(header_row, 0, sim_cfg.snake_draft ? "Slots" : "Teams");
    mvprintw(header_row, picks_x, "Your picks (%d/%d)", n_picks,
             user_ix >= 0 ? team_max_picks(user_ix) : sim_cfg.rounds);
    if (sim_cfg.list_by_draft_pk)
      mvprintw(header_row, list_x, "Available [draft order]");
    else
      mvprintw(header_row, list_x, "Available [%s]", sort_label(list_sort));

    mvprintw(body_top, team_w, "|");
    mvprintw(body_top, picks_x + picks_w, "|");
    for (int r = body_top; r <= body_bottom; r++)
    {
      mvprintw(r, team_w, "|");
      mvprintw(r, picks_x + picks_w, "|");
    }

    for (int r = 0; r < SIM_TEAM_GRID_ROWS; r++)
    {
      int y = body_top + r;
      if (y > body_bottom)
        break;
      for (int c = 0; c < SIM_TEAM_GRID_COLS; c++)
      {
        int i = team_grid_index(r, c);
        if (i >= draft_teams())
          continue;
        const char *tm = ui_team_label(i);
        int x = c * cell_w;
        if (strcmp(tm, user_team) == 0)
          attron(COLOR_PAIR(3));
        if (strcmp(tm, on_clock) == 0 && !user_turn)
          attron(A_BOLD);
        mvprintw(y, x, "%-*s", cell_w - 1, tm);
        if (strcmp(tm, on_clock) == 0 && !user_turn)
          attroff(A_BOLD);
        if (strcmp(tm, user_team) == 0)
          attroff(COLOR_PAIR(3));
      }
    }

    if (n_picks == 0)
      mvprintw(body_top, picks_x, "(none yet)");
    else
    {
      for (int i = 0; i < n_picks && i < list_rows; i++)
      {
        int pi = dr.roster[user_ix][i];
        if (pi < 0)
          continue;
        SimPlayer *p = &sp->pool[pi];
        int y = body_top + i;
        if (y > body_bottom)
          break;
        attron(COLOR_PAIR(3));
        mvprintw(y, picks_x, "%2d ", i + 1);
        attroff(COLOR_PAIR(3));
        int name_cols = picks_w - 3;
        if (name_cols < 1)
          name_cols = 1;
        mvprintw_utf8_col(y, picks_x + 3, name_cols, p->name);
      }
      if (n_picks > list_rows)
        mvprintw(body_bottom, picks_x, "+%d more", n_picks - list_rows);
    }

    if (sim_cfg.list_by_draft_pk)
      mvprintw(body_top, list_x, "%4s  %3s  Player", "Pk", "Pos");
    else
      mvprintw(body_top, list_x, "%4s  %6s  %3s  Player",
               "#", sort_label(list_sort), "Tm");

    if (sp->available_count == 0)
      mvprintw(body_top + 1, list_x, "(no players available)");

    for (int i = 0; i < list_rows; i++)
    {
      int ix = player_scroll + i;
      if (ix >= sp->available_count)
        break;

      SimPlayer *p = &sp->pool[sp->order[ix]];
      int y = body_top + 1 + i;
      if (y > body_bottom)
        break;

      if (ix == player_cursor)
        attron(COLOR_PAIR(1));
      if (sim_cfg.list_by_draft_pk)
        mvprintw(y, list_x, "%4d  %3s  ",
                 p->draft_pk > 0 ? p->draft_pk : 0,
                 p->pos[0] ? p->pos : "—");
      else
      {
        double val = player_sort_value(p, list_sort);
        mvprintw(y, list_x, "%4d  %+6.2f  %3s  ", p->rank, val, p->team);
      }
      if (ix == player_cursor)
        attroff(COLOR_PAIR(1));

      int name_x = list_x + (sim_cfg.list_by_draft_pk ? 12 : 18);
      int name_cols = cols - name_x;
      if (name_cols < 1)
        name_cols = 1;
      if (ix == player_cursor)
        attron(COLOR_PAIR(1));
      mvprintw_utf8_col(y, name_x, name_cols, p->name);
      if (ix == player_cursor)
        attroff(COLOR_PAIR(1));
    }

    if (sp->available_count > 0)
    {
      int hi = sp->order[player_cursor];
      ui_player_panel(panel_top, 0, cols, &sp->pool[hi]);
    }
    else
    {
      ui_draw_box(panel_top, 0, cols, SIM_PANEL_H);
      mvprintw(panel_top + 3, 2, "(select a player)");
    }

    if (user_turn)
    {
      if (sim_cfg.list_by_draft_pk)
        mvprintw(footer_row, 0, "Up/Down  Enter=draft  b=board  q=quit");
      else if (sim_cfg.rank_by_9cat)
        mvprintw(footer_row, 0,
                 "Up/Down  Enter=draft  c=views  b=board  q=quit");
      else
        mvprintw(footer_row, 0,
                 "Up/Down  Enter=draft  1=net 2=off 3=def  b=board  q=quit");
    }
    else
    {
      if (sim_cfg.list_by_draft_pk || sim_cfg.rank_by_9cat)
        mvprintw(footer_row, 0, "CPU drafting...  b=board  q=quit");
      else
        mvprintw(footer_row, 0,
                 "CPU drafting...  1=net 2=off 3=def  b=board  q=quit");
    }

    refresh();

    if (!user_turn)
    {
      timeout(120);
      ch = getch();
      timeout(-1);
      if (ch == 'b' || ch == 'B')
      {
        ui_big_board(&dr, sp, user_team);
        continue;
      }
      if (ch == 'q' || ch == 27)
        break;
      if (!sim_cfg.list_by_draft_pk && !sim_cfg.rank_by_9cat && ch == '1')
      {
        list_sort = SIM_SORT_NET;
        player_cursor = 0;
        player_scroll = 0;
        continue;
      }
      if (!sim_cfg.list_by_draft_pk && !sim_cfg.rank_by_9cat && ch == '2')
      {
        list_sort = SIM_SORT_OFF;
        player_cursor = 0;
        player_scroll = 0;
        continue;
      }
      if (!sim_cfg.list_by_draft_pk && !sim_cfg.rank_by_9cat && ch == '3')
      {
        list_sort = SIM_SORT_DEF;
        player_cursor = 0;
        player_scroll = 0;
        continue;
      }

      const char *on = dr.pick_teams[dr.pick - 1];
      int team_ix = team_name_to_ix(on);
      if (team_ix >= 0)
      {
        int pi = cpu_pick(sp, &dr, team_ix);
        if (pi < 0)
        {
          snprintf(dr.last_msg, sizeof(dr.last_msg), "Draft pool exhausted");
          dr.pick = sim_cfg.total_picks + 1;
        }
        else
        {
          draft_apply_pick(&dr, sp, team_ix, pi);
          snprintf(dr.last_msg, sizeof(dr.last_msg), "%s selects %s",
                   on, sp->pool[pi].name);
          dr.pick++;
        }
      }
      else
        dr.pick++;
      continue;
    }

    ch = getch();

    if (ch == 'q' || ch == 27)
      break;

    if (!sim_cfg.list_by_draft_pk && !sim_cfg.rank_by_9cat && ch == '1')
    {
      list_sort = SIM_SORT_NET;
      player_cursor = 0;
      player_scroll = 0;
      continue;
    }
    if (!sim_cfg.list_by_draft_pk && !sim_cfg.rank_by_9cat && ch == '2')
    {
      list_sort = SIM_SORT_OFF;
      player_cursor = 0;
      player_scroll = 0;
      continue;
    }
    if (!sim_cfg.list_by_draft_pk && !sim_cfg.rank_by_9cat && ch == '3')
    {
      list_sort = SIM_SORT_DEF;
      player_cursor = 0;
      player_scroll = 0;
      continue;
    }

    if (ch == 'b' || ch == 'B')
    {
      ui_big_board(&dr, sp, user_team);
      continue;
    }

    if (sim_cfg.rank_by_9cat && (ch == 'c' || ch == 'C'))
    {
      fantasy_lens = (fantasy_lens + 1) % 3;
      continue;
    }

    if (ch == KEY_UP || ch == 'k')
    {
      if (player_cursor > 0)
        player_cursor--;
    }
    else if (ch == KEY_DOWN || ch == 'j')
    {
      if (player_cursor < sp->available_count - 1)
        player_cursor++;
    }
    else if (ch == KEY_PPAGE)
    {
      player_cursor -= list_rows;
      if (player_cursor < 0)
        player_cursor = 0;
    }
    else if (ch == KEY_NPAGE)
    {
      player_cursor += list_rows;
      if (player_cursor >= sp->available_count)
        player_cursor = sp->available_count - 1;
    }
    else if ((ch == '\n' || ch == KEY_ENTER) && sp->available_count > 0)
    {
      int team_ix = team_name_to_ix(user_team);
      int pi = sp->order[player_cursor];
      draft_apply_pick(&dr, sp, team_ix, pi);
      snprintf(dr.last_msg, sizeof(dr.last_msg), "%s selects %s",
               user_team, sp->pool[pi].name);
      dr.pick++;
      if (player_cursor >= sp->available_count - 1 && player_cursor > 0)
        player_cursor--;
    }
  }

  if (sim_cfg.rank_by_9cat)
  {
    ui_fantasy_league_summary(&dr, sp, user_team, user_ix);
  }
  else
  {
    clear();
    int n_picks = user_ix >= 0 ? dr.roster_count[user_ix] : 0;

    mvprintw(0, 0, "Draft complete!  %s drafted %d players.", user_team, n_picks);
    mvprintw(2, 0, "Your roster:");
    if (n_picks == 0)
      mvprintw(3, 2, "(none)");
    else
    {
      for (int i = 0; i < n_picks; i++)
      {
        int pi = dr.roster[user_ix][i];
        if (pi < 0)
          continue;
        SimPlayer *p = &sp->pool[pi];
        if (sim_cfg.list_by_draft_pk)
          mvprintw(3 + i, 2, "%2d.  #%2d  %3s  %s", i + 1,
                   p->draft_pk > 0 ? p->draft_pk : 0, p->pos, p->name);
        else
          mvprintw(3 + i, 2, "%2d.  %+6.2f  %3s  %s", i + 1, p->score, p->pos,
                   p->name);
      }
    }
    mvprintw(3 + n_picks + 1, 0, "b=big board  any other key=exit");
    refresh();
    for (;;)
    {
      int ch = getch();
      if (ch == 'b' || ch == 'B')
        ui_big_board(&dr, sp, user_team);
      else
        break;
    }
  }

  endwin();
}

static void run_draft_sim_config(const SimDraftConfig *cfg);

void run_draft_sim(void)
{
  static const SimDraftConfig cfg = {
      12,
      SIM_TEAMS * 12,
      "DRAFT 2026",
      "model/player_features_2026.csv",
      NULL,
      false,
      false,
      false,
  };
  run_draft_sim_config(&cfg);
}

void run_fantasy_draft_sim(void)
{
  int n = ui_select_team_count(2, 30, 12);
  if (n <= 0)
  {
    printf("Draft cancelled.\n");
    return;
  }
  sim_init_draft_slots(n);

  SimDraftConfig cfg = {
      12,
      n * 12,
      "YAHOO 9-CAT DRAFT",
      "model/player_fantasy_2025.csv",
      NULL,
      false,
      true,
      true,
  };
  run_draft_sim_config(&cfg);
}

void run_rookie_draft_sim(void)
{
  /* Pick order and per-team pick counts come from order_csv (trades included). */
  static const SimDraftConfig cfg = {
      2, /* round labels only; caps come from CSV */
      SIM_TEAMS * 2,
      "ROOKIE DRAFT 2025",
      "model/player_features_rookie2025.csv",
      "drafts/nba2025.csv",
      true,
      false,
      false,
  };
  run_draft_sim_config(&cfg);
}

static void run_draft_sim_config(const SimDraftConfig *cfg)
{
  struct draftCSV csv;
  SimModel off_model;
  SimModel def_model;
  double def_trust;
  SimPool pool;
  char user_team[8];

  sim_cfg = *cfg;

  if (!cfg->snake_draft)
    sim_draft_teams = SIM_TEAMS;

  memset(&csv, 0, sizeof(csv));
  memset(&off_model, 0, sizeof(off_model));
  memset(&def_model, 0, sizeof(def_model));
  memset(&pool, 0, sizeof(pool));

  if (!cfg->rank_by_9cat &&
      !load_player_models(&off_model, &def_model, &def_trust,
                          "model/player_model_params.csv"))
  {
    printf("Could not load model/player_model_params.csv\n");
    printf("Run: python3 model/export_player_model.py\n");
    return;
  }

  initDraftCSV(&csv, (char *)cfg->features_path);
  if (csv.num_rows <= 0 || csv.cols == NULL)
  {
    printf("Could not load %s\n", cfg->features_path);
    if (strstr(cfg->features_path, "rookie") != NULL)
      printf("Run: python3 model/build_rookie_features.py 2025\n");
    else if (cfg->rank_by_9cat)
      printf("Run: python3 model/scrape_per_game.py 2025 && python3 model/build_fantasy_pool.py 2025\n");
    else
      printf("Run: python3 model/build_player_features.py 2026\n");
    freeDraftCSV(&csv);
    return;
  }

  if (!build_pool(&csv, &off_model, &def_model, def_trust, &pool))
  {
    printf("Could not build player pool\n");
    freeDraftCSV(&csv);
    return;
  }

  freeDraftCSV(&csv);

  if (!ui_select_team(user_team, sizeof(user_team)))
  {
    printf("Draft cancelled.\n");
    return;
  }

  ui_run_draft(user_team, &pool);
  printf("Draft session ended. Team: %s\n", user_team);
}
