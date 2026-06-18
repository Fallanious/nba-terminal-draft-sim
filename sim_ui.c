#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <locale.h>
#include <time.h>
#include <ncurses.h>
#include <stdbool.h>

#define SIM_TEAMS 30
#define SIM_ROUNDS 12
#define SIM_TOTAL_PICKS (SIM_TEAMS * SIM_ROUNDS)
#define SIM_MAX_PLAYERS 600
#define SIM_MAX_FEATURES 24
#define SIM_NAME_LEN 128

static const char *const SIM_TEAM_LIST[SIM_TEAMS] = {
    "ATL", "BOS", "BRK", "CHI", "CHO", "CLE", "DAL", "DEN", "DET", "GSW",
    "HOU", "IND", "LAC", "LAL", "MEM", "MIA", "MIL", "MIN", "NOP", "NYK",
    "OKC", "ORL", "PHI", "PHX", "POR", "SAC", "SAS", "TOR", "UTA", "WAS"};

typedef struct
{
  char name[SIM_NAME_LEN];
  char team[8];
  char id[SIM_NAME_LEN];
  char pos[4];
  double score;
  double mp;
  int rank; /* original rank at draft start, 1 = best */
} SimPlayer;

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
  int pick; /* next pick number, 1..SIM_TOTAL_PICKS+1 when done */
  char pick_teams[SIM_TOTAL_PICKS][8];
  int roster[SIM_TEAMS][SIM_ROUNDS]; /* pool index per pick slot, -1 empty */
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

static bool build_pool(struct draftCSV *d, SimModel *off, SimModel *def,
                       double def_trust, SimPool *sp)
{
  int col_player = csv_col_index(d, "Player");
  int col_team = csv_col_index(d, "team");
  int col_mp = csv_col_index(d, "MP");
  int col_id = csv_col_index(d, "player_id");
  int col_pos = csv_col_index(d, "Pos");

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
    sp->pool[i].score = off_preds[i] - def_adj;
  }

  qsort(sp->pool, (size_t)sp->pool_count, sizeof(SimPlayer), cmp_player_score);

  for (int i = 0; i < sp->pool_count; i++)
  {
    sp->pool[i].rank = i + 1;
    sp->drafted[i] = false;
    sp->order[i] = i;
  }
  sp->available_count = sp->pool_count;
  return true;
}

static void rebuild_available(SimPool *sp)
{
  int n = 0;
  for (int i = 0; i < sp->pool_count; i++)
  {
    if (!sp->drafted[i])
      sp->order[n++] = i;
  }
  sp->available_count = n;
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

static void draft_init_order(DraftState *dr, unsigned seed)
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
    for (int r = 0; r < SIM_ROUNDS; r++)
      dr->roster[t][r] = -1;
  }

  for (int p = 0; p < SIM_TOTAL_PICKS; p++)
  {
    int slot = p % SIM_TEAMS;
    strncpy(dr->pick_teams[p], SIM_TEAM_LIST[order[slot]], 7);
    dr->pick_teams[p][7] = '\0';
  }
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
  rebuild_available(sp);
  if (sp->available_count == 0)
    return -1;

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
  if (round_ix >= SIM_ROUNDS)
    return;

  sp->drafted[pool_ix] = true;
  dr->roster[team_ix][round_ix] = pool_ix;
  dr->roster_count[team_ix]++;
}

static void advance_cpu_picks(DraftState *dr, SimPool *sp, const char *user_team)
{
  while (dr->pick <= SIM_TOTAL_PICKS)
  {
    const char *on = dr->pick_teams[dr->pick - 1];
    if (strcmp(on, user_team) == 0)
      return;

    int team_ix = team_name_to_ix(on);
    if (team_ix < 0)
    {
      dr->pick++;
      continue;
    }

    int pi = cpu_pick(sp, dr, team_ix);
    if (pi < 0)
    {
      snprintf(dr->last_msg, sizeof(dr->last_msg), "Draft pool exhausted");
      dr->pick = SIM_TOTAL_PICKS + 1;
      return;
    }

    draft_apply_pick(dr, sp, team_ix, pi);
    snprintf(dr->last_msg, sizeof(dr->last_msg), "%s selects %s",
             on, sp->pool[pi].name);
    dr->pick++;
  }
}

static int draft_round(const DraftState *dr)
{
  if (dr->pick > SIM_TOTAL_PICKS)
    return SIM_ROUNDS;
  return (dr->pick - 1) / SIM_TEAMS + 1;
}

static int draft_pick_in_round(const DraftState *dr)
{
  if (dr->pick > SIM_TOTAL_PICKS)
    return SIM_TEAMS;
  return (dr->pick - 1) % SIM_TEAMS + 1;
}

static const char *draft_on_clock(const DraftState *dr)
{
  if (dr->pick > SIM_TOTAL_PICKS)
    return "";
  return dr->pick_teams[dr->pick - 1];
}

static bool draft_is_user_turn(const DraftState *dr, const char *user_team)
{
  if (dr->pick > SIM_TOTAL_PICKS)
    return false;
  return strcmp(dr->pick_teams[dr->pick - 1], user_team) == 0;
}

static bool draft_is_complete(const DraftState *dr)
{
  return dr->pick > SIM_TOTAL_PICKS;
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
    init_pair(1, COLOR_BLACK, COLOR_CYAN);
    init_pair(2, COLOR_CYAN, COLOR_BLACK);
    init_pair(3, COLOR_GREEN, COLOR_BLACK);
  }
}

static int ui_select_team(char *out_team, int out_len)
{
  ui_init();

  int cursor = 0;
  int scroll = 0;
  int ch;

  while (1)
  {
    int rows, cols;
    getmaxyx(stdscr, rows, cols);
    erase();

    mvprintw(0, 0, "Select your team");
    mvprintw(1, 0, "Up/Down  Enter=confirm  q=back");

    int list_top = 3;
    int list_h = rows - list_top - 1;
    if (list_h < 1)
      list_h = 1;

    if (cursor < scroll)
      scroll = cursor;
    if (cursor >= scroll + list_h)
      scroll = cursor - list_h + 1;

    for (int i = 0; i < list_h; i++)
    {
      int ix = scroll + i;
      if (ix >= SIM_TEAMS)
        break;
      int y = list_top + i;
      if (ix == cursor)
        attron(COLOR_PAIR(1));
      mvprintw(y, 2, "%s", SIM_TEAM_LIST[ix]);
      if (ix == cursor)
        attroff(COLOR_PAIR(1));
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
      if (cursor > 0)
        cursor--;
    }
    else if (ch == KEY_DOWN || ch == 'j')
    {
      if (cursor < SIM_TEAMS - 1)
        cursor++;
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

static void ui_run_draft(const char *user_team, SimPool *sp)
{
  ui_init();

  DraftState dr;
  draft_init_order(&dr, (unsigned)time(NULL));

  int player_cursor = 0;
  int player_scroll = 0;
  int ch;

  advance_cpu_picks(&dr, sp, user_team);

  while (!draft_is_complete(&dr))
  {
    rebuild_available(sp);

    int rows, cols;
    getmaxyx(stdscr, rows, cols);
    if (rows < 8)
      rows = 8;
    if (cols < 40)
      cols = 40;

    int footer_row = rows - 1;
    int body_top = 3;
    int body_bottom = footer_row - 1;
    int body_h = body_bottom - body_top + 1;
    if (body_h < 1)
      body_h = 1;

    int team_w = 10;
    if (team_w > cols / 5)
      team_w = cols / 5;
    if (team_w < 8)
      team_w = 8;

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
    mvprintw(0, 0, "DRAFT 2026");
    attroff(COLOR_PAIR(2));
    printw("  Round %d/%d  Pick %d/%d  ",
           draft_round(&dr), SIM_ROUNDS,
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

    int user_ix = team_name_to_ix(user_team);
    int n_picks = user_ix >= 0 ? dr.roster_count[user_ix] : 0;

    mvprintw(2, 0, "Teams");
    mvprintw(2, picks_x, "Your picks (%d/%d)", n_picks, SIM_ROUNDS);
    mvprintw(2, list_x, "Available players");

    mvprintw(body_top, team_w, "|");
    mvprintw(body_top, picks_x + picks_w, "|");
    for (int r = body_top; r <= body_bottom; r++)
    {
      mvprintw(r, team_w, "|");
      mvprintw(r, picks_x + picks_w, "|");
    }

    for (int i = 0; i < SIM_TEAMS && i < body_h; i++)
    {
      int y = body_top + i;
      if (y > body_bottom)
        break;
      const char *tm = SIM_TEAM_LIST[i];
      if (strcmp(tm, user_team) == 0)
        attron(COLOR_PAIR(3));
      if (strcmp(tm, on_clock) == 0 && !user_turn)
        attron(A_BOLD);
      mvprintw(y, 0, "%-*s", team_w - 1, tm);
      if (strcmp(tm, on_clock) == 0 && !user_turn)
        attroff(A_BOLD);
      if (strcmp(tm, user_team) == 0)
        attroff(COLOR_PAIR(3));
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

    mvprintw(body_top, list_x, "%4s  %6s  %3s  Player", "#", "Net", "Tm");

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
      mvprintw(y, list_x, "%4d  %+6.2f  %3s  ", p->rank, p->score, p->team);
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

    if (user_turn)
      mvprintw(footer_row, 0, "Up/Down scroll  Enter=draft  q=quit");
    else
      mvprintw(footer_row, 0, "CPU drafting...  q=quit");

    refresh();

    if (!user_turn)
    {
      advance_cpu_picks(&dr, sp, user_team);
      continue;
    }

    ch = getch();

    if (ch == 'q' || ch == 27)
      break;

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
      advance_cpu_picks(&dr, sp, user_team);
    }
  }

  clear();
  int user_ix = team_name_to_ix(user_team);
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
      mvprintw(3 + i, 2, "%2d.  %+6.2f  %3s  %s", i + 1, p->score, p->pos, p->name);
    }
  }
  mvprintw(3 + n_picks + 1, 0, "Press any key to exit.");
  refresh();
  getch();

  endwin();
}

void run_draft_sim(void)
{
  struct draftCSV csv;
  SimModel off_model;
  SimModel def_model;
  double def_trust;
  SimPool pool;
  char user_team[8];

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

  initDraftCSV(&csv, "model/player_features_2026.csv");
  if (csv.num_rows <= 0 || csv.cols == NULL)
  {
    printf("Could not load model/player_features_2026.csv\n");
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
