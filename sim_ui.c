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
#define SIM_PANEL_H 8
#endif
#define SIM_MIN_COLS 78
#define SIM_LOGO_LINES 5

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
  int age;
  int height; /* inches */
  double ts_pct;
  /* per-36 box averages */
  double s2p, s3p, sft;
  double sorb, sdrb, sast, sstl, sblk, stov, spf;
  int rank; /* league: global net rank; rookie: fit rank for your team */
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
  const char *roster_features; /* prior-season CSV for team-specific fit */
} SimDraftConfig;

static SimDraftConfig sim_cfg = {
    12,
    SIM_MAX_PICKS,
    "DRAFT 2026",
    "model/player_features_2026.csv",
    NULL,
    false,
    NULL,
};

typedef struct
{
  int pick; /* next pick number, 1..total_picks+1 when done */
  char pick_teams[SIM_MAX_PICKS][8];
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

static int team_name_to_ix(const char *abbrev);

static double score_row(struct draftCSV *d, int row, SimModel *m);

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

#define SIM_POS_BUCKETS 3

static double team_pos_baseline[SIM_TEAMS][SIM_POS_BUCKETS];
static bool team_baselines_ready = false;

static int pos_bucket_ix(const char *pos)
{
  char p[8];

  if (pos == NULL || pos[0] == '\0')
    return -1;
  strncpy(p, pos, sizeof(p) - 1);
  p[sizeof(p) - 1] = '\0';
  trim(p);
  {
    char *dash = strchr(p, '-');
    if (dash != NULL)
      *dash = '\0';
  }
  for (int i = 0; p[i]; i++)
    p[i] = (char)toupper((unsigned char)p[i]);

  if (strcmp(p, "PG") == 0 || strcmp(p, "SG") == 0 || strcmp(p, "G") == 0)
    return 0;
  if (strcmp(p, "SF") == 0 || strcmp(p, "F") == 0)
    return 1;
  if (strcmp(p, "PF") == 0 || strcmp(p, "C") == 0)
    return 2;
  return -1;
}

static int team_name_to_ix(const char *abbrev);

static bool load_team_rotation_baselines(const char *path, SimModel *off,
                                         SimModel *def, double def_trust)
{
  struct draftCSV d;
  double off_preds[SIM_MAX_PLAYERS];
  double def_preds[SIM_MAX_PLAYERS];
  double net_sum[SIM_TEAMS][SIM_POS_BUCKETS];
  double mp_sum[SIM_TEAMS][SIM_POS_BUCKETS];
  int nrows;

  memset(&d, 0, sizeof(d));
  memset(net_sum, 0, sizeof(net_sum));
  memset(mp_sum, 0, sizeof(mp_sum));
  memset(team_pos_baseline, 0, sizeof(team_pos_baseline));
  team_baselines_ready = false;

  initDraftCSV(&d, (char *)path);
  if (d.num_rows <= 0)
  {
    freeDraftCSV(&d);
    return false;
  }

  nrows = d.num_rows;
  if (nrows > SIM_MAX_PLAYERS)
    nrows = SIM_MAX_PLAYERS;

  int col_team = csv_col_index(&d, "team");
  int col_mp = csv_col_index(&d, "MP");
  int col_pos = csv_col_index(&d, "Pos");
  if (col_team < 0 || col_mp < 0)
  {
    freeDraftCSV(&d);
    return false;
  }

  for (int r = 0; r < nrows; r++)
  {
    off_preds[r] = score_row(&d, r, off);
    def_preds[r] = score_row(&d, r, def);
  }

  double def_mean = 0.0;
  for (int r = 0; r < nrows; r++)
    def_mean += def_preds[r];
  def_mean /= nrows;

  for (int r = 0; r < nrows; r++)
  {
    const char *team = d.rows[r][col_team];
    double mp = parse_double(d.rows[r][col_mp]);
    char pos[8] = "";
    int team_ix;
    int bucket;
    double def_adj;
    double net;

    if (mp <= 0.0)
      continue;
    team_ix = team_name_to_ix(team);
    if (team_ix < 0)
      continue;
    if (col_pos >= 0 && d.rows[r][col_pos])
      strncpy(pos, d.rows[r][col_pos], sizeof(pos) - 1);
    pos[sizeof(pos) - 1] = '\0';
    bucket = pos_bucket_ix(pos);
    if (bucket < 0)
      continue;

    def_adj = def_mean + (def_preds[r] - def_mean) * def_trust;
    net = off_preds[r] - def_adj;
    net_sum[team_ix][bucket] += net * mp;
    mp_sum[team_ix][bucket] += mp;
  }

  freeDraftCSV(&d);

  for (int t = 0; t < SIM_TEAMS; t++)
  {
    for (int b = 0; b < SIM_POS_BUCKETS; b++)
    {
      if (mp_sum[t][b] > 0.0)
        team_pos_baseline[t][b] = net_sum[t][b] / mp_sum[t][b];
    }
  }

  team_baselines_ready = true;
  return true;
}

static double player_team_fit(const SimPlayer *p, int team_ix)
{
  int bucket;

  if (!team_baselines_ready || team_ix < 0 || p == NULL)
    return p->score;
  bucket = pos_bucket_ix(p->pos);
  if (bucket < 0)
    return p->score;
  return p->score - team_pos_baseline[team_ix][bucket];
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
  int col_3p = csv_col_index(d, "3P");
  int col_ft = csv_col_index(d, "FT");
  int col_orb = csv_col_index(d, "ORB");
  int col_drb = csv_col_index(d, "DRB");
  int col_ast = csv_col_index(d, "AST");
  int col_stl = csv_col_index(d, "STL");
  int col_blk = csv_col_index(d, "BLK");
  int col_tov = csv_col_index(d, "TOV");
  int col_pf = csv_col_index(d, "PF");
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
    p->age = col_age >= 0 ? (int)parse_double(d->rows[r][col_age]) : 0;
    p->height = col_ht >= 0 ? (int)parse_double(d->rows[r][col_ht]) : 0;
    p->ts_pct = col_ts >= 0 ? parse_double(d->rows[r][col_ts]) : 0.0;
    p->s2p = col_2p >= 0 ? parse_double(d->rows[r][col_2p]) : 0.0;
    p->s3p = col_3p >= 0 ? parse_double(d->rows[r][col_3p]) : 0.0;
    p->sft = col_ft >= 0 ? parse_double(d->rows[r][col_ft]) : 0.0;
    p->sorb = col_orb >= 0 ? parse_double(d->rows[r][col_orb]) : 0.0;
    p->sdrb = col_drb >= 0 ? parse_double(d->rows[r][col_drb]) : 0.0;
    p->sast = col_ast >= 0 ? parse_double(d->rows[r][col_ast]) : 0.0;
    p->sstl = col_stl >= 0 ? parse_double(d->rows[r][col_stl]) : 0.0;
    p->sblk = col_blk >= 0 ? parse_double(d->rows[r][col_blk]) : 0.0;
    p->stov = col_tov >= 0 ? parse_double(d->rows[r][col_tov]) : 0.0;
    p->spf = col_pf >= 0 ? parse_double(d->rows[r][col_pf]) : 0.0;
    p->draft_pk = col_pk >= 0 ? (int)parse_double(d->rows[r][col_pk]) : 0;
    off_preds[ix] = score_row(d, r, off);
    def_preds[ix] = score_row(d, r, def);
    p->score = 0.0;
  }

  if (sp->pool_count == 0)
    return false;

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

  if (!sim_cfg.list_by_draft_pk)
    qsort(sp->pool, (size_t)sp->pool_count, sizeof(SimPlayer), cmp_player_score);

  for (int i = 0; i < sp->pool_count; i++)
  {
    sp->pool[i].rank = sim_cfg.list_by_draft_pk ? 0 : (i + 1);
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

static int fit_sort_team_ix;

static int cmp_team_fit_ix(const void *a, const void *b)
{
  int ia = *(const int *)a;
  int ib = *(const int *)b;
  double fa = player_team_fit(&sort_pool->pool[ia], fit_sort_team_ix);
  double fb = player_team_fit(&sort_pool->pool[ib], fit_sort_team_ix);

  if (fa > fb)
    return -1;
  if (fa < fb)
    return 1;
  return strcmp(sort_pool->pool[ia].name, sort_pool->pool[ib].name);
}

static void update_fit_ranks(SimPool *sp, int team_ix)
{
  int tmp[SIM_MAX_PLAYERS];
  int n = 0;

  if (team_ix < 0)
    return;

  for (int i = 0; i < sp->pool_count; i++)
  {
    if (!sp->drafted[i])
      tmp[n++] = i;
  }
  if (n <= 1)
  {
    if (n == 1)
      sp->pool[tmp[0]].rank = 1;
    return;
  }

  sort_pool = sp;
  fit_sort_team_ix = team_ix;
  qsort(tmp, (size_t)n, sizeof(int), cmp_team_fit_ix);
  for (int j = 0; j < n; j++)
    sp->pool[tmp[j]].rank = j + 1;
}

static void rebuild_available(SimPool *sp, SimSortMode mode, int fit_team_ix)
{
  int n = 0;
  for (int i = 0; i < sp->pool_count; i++)
  {
    if (!sp->drafted[i])
      sp->order[n++] = i;
  }
  sp->available_count = n;
  if (n <= 1)
  {
    if (n == 1 && sim_cfg.roster_features != NULL && fit_team_ix >= 0)
      sp->pool[sp->order[0]].rank = 1;
    return;
  }
  sort_pool = sp;
  sort_mode = mode;
  if (sim_cfg.list_by_draft_pk)
    qsort(sp->order, (size_t)n, sizeof(int), cmp_draft_pk);
  else
    qsort(sp->order, (size_t)n, sizeof(int), cmp_available);
  if (sim_cfg.roster_features != NULL && fit_team_ix >= 0)
    update_fit_ranks(sp, fit_team_ix);
}

static int team_name_to_ix(const char *abbrev)
{
  for (int i = 0; i < SIM_TEAMS; i++)
  {
    if (strcmp(SIM_TEAM_LIST[i], abbrev) == 0)
      return i;
  }
  return -1;
}

static void draft_init_order_random(DraftState *dr, unsigned seed)
{
  int order[SIM_TEAMS];
  for (int i = 0; i < SIM_TEAMS; i++)
    order[i] = i;

  srand(seed);
  for (int i = SIM_TEAMS - 1; i > 0; i--)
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
    int slot = p % SIM_TEAMS;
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
    dr->pick_teams[p][0] = '\0';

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
  }

  freeDraftCSV(&d);

  for (int p = 0; p < sim_cfg.total_picks; p++)
  {
    if (dr->pick_teams[p][0] == '\0')
      return false;
  }
  return true;
}

static void draft_init_order(DraftState *dr, unsigned seed)
{
  if (sim_cfg.order_csv != NULL && draft_init_order_csv(dr, sim_cfg.order_csv))
    return;
  draft_init_order_random(dr, seed);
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
  rebuild_available(sp, SIM_SORT_NET, -1);
  if (sp->available_count == 0)
    return -1;

  int best_ix = -1;
  double best_val = -1e9;
  bool use_fit = sim_cfg.roster_features != NULL;

  for (int i = 0; i < sp->available_count; i++)
  {
    int pi = sp->order[i];
    SimPlayer *p = &sp->pool[pi];
    double val = use_fit ? player_team_fit(p, team_ix) : p->score;

    if (p->pos[0] != '\0' && roster_pos_count(dr, sp, team_ix, p->pos) >= 2)
      continue;
    if (val > best_val)
    {
      best_val = val;
      best_ix = pi;
    }
  }

  if (best_ix >= 0)
    return best_ix;

  return sp->order[0];
}

static void draft_apply_pick(DraftState *dr, SimPool *sp, int team_ix, int pool_ix)
{
  if (pool_ix < 0 || pool_ix >= sp->pool_count || sp->drafted[pool_ix])
    return;

  int round_ix = dr->roster_count[team_ix];
  if (round_ix >= sim_cfg.rounds)
    return;

  sp->drafted[pool_ix] = true;
  dr->roster[team_ix][round_ix] = pool_ix;
  dr->roster_count[team_ix]++;
}

static int draft_round(const DraftState *dr)
{
  if (dr->pick > sim_cfg.total_picks)
    return sim_cfg.rounds;
  return (dr->pick - 1) / SIM_TEAMS + 1;
}

static int draft_pick_in_round(const DraftState *dr)
{
  if (dr->pick > sim_cfg.total_picks)
    return SIM_TEAMS;
  return (dr->pick - 1) % SIM_TEAMS + 1;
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

  const char *team = dr->pick_teams[pick_ix];
  int team_ix = team_name_to_ix(team);
  if (team_ix < 0)
    return -1;

  int round_ix = pick_ix / SIM_TEAMS;
  if (round_ix >= dr->roster_count[team_ix])
    return -1;
  return dr->roster[team_ix][round_ix];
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
      mvprintw(2, col_net, "%6s", "Net");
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
      int rnd = pick_ix / SIM_TEAMS + 1;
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
    const char *subtitle = "Select your team";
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
        if (ix >= SIM_TEAMS)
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
        mvprintw(y, x, "%-*s", cell_w - 1, SIM_TEAM_LIST[ix]);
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

    if (ch == 'q' || ch == 27)
    {
      endwin();
      return 0;
    }
    if (ch == KEY_UP || ch == 'k')
    {
      if (cur_row > 0)
        cursor = team_grid_index(cur_row - 1, cur_col);
    }
    else if (ch == KEY_DOWN || ch == 'j')
    {
      if (cur_row < SIM_TEAM_GRID_ROWS - 1)
        cursor = team_grid_index(cur_row + 1, cur_col);
    }
    else if (ch == KEY_LEFT || ch == 'h')
    {
      if (cur_col > 0)
        cursor = team_grid_index(cur_row, cur_col - 1);
    }
    else if (ch == KEY_RIGHT || ch == 'l')
    {
      if (cur_col < SIM_TEAM_GRID_COLS - 1)
        cursor = team_grid_index(cur_row, cur_col + 1);
    }
    else if (ch == '\n' || ch == KEY_ENTER)
    {
      strncpy(out_team, SIM_TEAM_LIST[cursor], (size_t)out_len - 1);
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

static void ui_player_panel(int y, int x, int w, const SimPlayer *p, int user_team_ix)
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
    printw("  %.0f MP", p->mp);
  row++;

  if (sim_cfg.roster_features != NULL && user_team_ix >= 0)
  {
    double fit = player_team_fit(p, user_team_ix);
    mvprintw(row, stat_x, "Team fit %+5.1f   Fit #%d", fit, p->rank);
    if (p->draft_pk > 0)
      printw("   Drafted #%d", p->draft_pk);
    row++;
    mvprintw(row, stat_x, "Proj vs %s last season %s rotation",
             user_team_ix >= 0 ? SIM_TEAM_LIST[user_team_ix] : "",
             p->pos[0] ? p->pos : "—");
    row++;
  }
  else
  {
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

  mvprintw(row, stat_x,
           "PTS %4.1f  AST %4.1f  REB %4.1f  FT %4.1f",
           pts, p->sast, reb, p->sft);
  row++;

  mvprintw(row, stat_x,
           "TOV %4.1f  PF %4.1f  STL %4.1f  BLK %4.1f  (p36)",
           p->stov, p->spf, p->sstl, p->sblk);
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
  int ch;

  while (!draft_is_complete(&dr))
  {
    rebuild_available(sp, list_sort, user_ix);

    int rows, cols;
    getmaxyx(stdscr, rows, cols);
    if (rows < 3 + SIM_PANEL_H + 2)
      rows = 3 + SIM_PANEL_H + 2;
    if (cols < SIM_MIN_COLS)
      cols = SIM_MIN_COLS;

    int footer_row = rows - 1;
    int panel_top = footer_row - SIM_PANEL_H;
    int body_top = 3;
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
    printw("  Round %d/%d  Pick %d/%d  ",
           draft_round(&dr), sim_cfg.rounds,
           draft_pick_in_round(&dr), SIM_TEAMS);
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

    int n_picks = user_ix >= 0 ? dr.roster_count[user_ix] : 0;

    mvprintw(2, 0, "Teams");
    mvprintw(2, picks_x, "Your picks (%d/%d)", n_picks, sim_cfg.rounds);
    if (sim_cfg.list_by_draft_pk)
      mvprintw(2, list_x, "Available [draft order]");
    else
      mvprintw(2, list_x, "Available [%s]", sort_label(list_sort));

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
        if (i >= SIM_TEAMS)
          continue;
        const char *tm = SIM_TEAM_LIST[i];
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
      mvprintw(body_top, list_x, "%4s  %6s  %3s  Player", "Fit#", "Team+", "Pk");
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

      double val = sim_cfg.roster_features != NULL && user_ix >= 0
                       ? player_team_fit(p, user_ix)
                       : player_sort_value(p, list_sort);
      if (ix == player_cursor)
        attron(COLOR_PAIR(1));
      if (sim_cfg.list_by_draft_pk)
        mvprintw(y, list_x, "%4d  %+6.2f  %3d  ", p->rank, val,
                 p->draft_pk > 0 ? p->draft_pk : 0);
      else
        mvprintw(y, list_x, "%4d  %+6.2f  %3s  ", p->rank, val, p->team);
      if (ix == player_cursor)
        attroff(COLOR_PAIR(1));

      int name_x = list_x + 18;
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
      ui_player_panel(panel_top, 0, cols, &sp->pool[hi], user_ix);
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
      else
        mvprintw(footer_row, 0,
                 "Up/Down  Enter=draft  1=net 2=off 3=def  b=board  q=quit");
    }
    else
    {
      if (sim_cfg.list_by_draft_pk)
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
      if (!sim_cfg.list_by_draft_pk && ch == '1')
      {
        list_sort = SIM_SORT_NET;
        player_cursor = 0;
        player_scroll = 0;
        continue;
      }
      if (!sim_cfg.list_by_draft_pk && ch == '2')
      {
        list_sort = SIM_SORT_OFF;
        player_cursor = 0;
        player_scroll = 0;
        continue;
      }
      if (!sim_cfg.list_by_draft_pk && ch == '3')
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

    if (!sim_cfg.list_by_draft_pk && ch == '1')
    {
      list_sort = SIM_SORT_NET;
      player_cursor = 0;
      player_scroll = 0;
      continue;
    }
    if (!sim_cfg.list_by_draft_pk && ch == '2')
    {
      list_sort = SIM_SORT_OFF;
      player_cursor = 0;
      player_scroll = 0;
      continue;
    }
    if (!sim_cfg.list_by_draft_pk && ch == '3')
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
      mvprintw(3 + i, 2, "%2d.  %+6.2f  %3s  %s", i + 1,
               sim_cfg.roster_features != NULL && user_ix >= 0
                   ? player_team_fit(p, user_ix)
                   : p->score,
               p->pos, p->name);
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
      NULL,
  };
  run_draft_sim_config(&cfg);
}

void run_rookie_draft_sim(void)
{
  static const SimDraftConfig cfg = {
      2,
      SIM_TEAMS * 2,
      "ROOKIE DRAFT 2025",
      "model/player_features_rookie2025.csv",
      "drafts/nba2025.csv",
      true,
      "model/player_features_2025.csv",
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

  memset(&csv, 0, sizeof(csv));
  memset(&off_model, 0, sizeof(off_model));
  memset(&def_model, 0, sizeof(def_model));
  memset(&pool, 0, sizeof(pool));

  if (!load_player_models(&off_model, &def_model, &def_trust,
                          "model/player_model_params.csv"))
  {
    printf("Could not load model/player_model_params.csv\n");
    printf("Run: python3 model/export_player_model.py\n");
    return;
  }

  if (cfg->roster_features != NULL &&
      !load_team_rotation_baselines(cfg->roster_features, &off_model, &def_model,
                                    def_trust))
  {
    printf("Warning: could not load team baselines from %s\n", cfg->roster_features);
  }

  initDraftCSV(&csv, (char *)cfg->features_path);
  if (csv.num_rows <= 0 || csv.cols == NULL)
  {
    printf("Could not load %s\n", cfg->features_path);
    if (strstr(cfg->features_path, "rookie") != NULL)
      printf("Run: python3 model/build_rookie_features.py 2025\n");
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
