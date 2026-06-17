#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <ncurses.h>
#include <stdbool.h>

#define SIM_TEAMS 30
#define SIM_MAX_PLAYERS 600
#define SIM_MAX_FEATURES 20
#define SIM_NAME_LEN 64

static const char *const SIM_TEAM_LIST[SIM_TEAMS] = {
    "ATL", "BOS", "BRK", "CHI", "CHO", "CLE", "DAL", "DEN", "DET", "GSW",
    "HOU", "IND", "LAC", "LAL", "MEM", "MIA", "MIL", "MIN", "NOP", "NYK",
    "OKC", "ORL", "PHI", "PHX", "POR", "SAC", "SAS", "TOR", "UTA", "WAS"};

typedef struct
{
  char name[SIM_NAME_LEN];
  char team[8];
  char id[SIM_NAME_LEN];
  double score;
  double mp;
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

static bool load_model(SimModel *m, const char *path)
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

  m->n_terms = 0;
  m->bias = 0.0;

  while (fgets(line, sizeof(line), f))
  {
    char feat[32];
    double mean, std, weight;
    if (sscanf(line, " %31[^,],%lf,%lf,%lf", feat, &mean, &std, &weight) != 4)
      continue;

    if (strcmp(feat, "BIAS") == 0)
    {
      m->bias = weight;
      continue;
    }

    if (m->n_terms >= SIM_MAX_FEATURES)
      continue;

    strncpy(m->feature[m->n_terms], feat, sizeof(m->feature[m->n_terms]) - 1);
    m->mean[m->n_terms] = mean;
    m->std[m->n_terms] = std == 0.0 ? 1.0 : std;
    m->weight[m->n_terms] = weight;
    m->n_terms++;
  }

  fclose(f);
  return m->n_terms > 0;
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

static bool build_pool(struct draftCSV *d, SimModel *m, SimPool *sp)
{
  int col_player = csv_col_index(d, "Player");
  int col_team = csv_col_index(d, "team");
  int col_mp = csv_col_index(d, "MP");
  int col_id = csv_col_index(d, "Player-additional");

  if (col_player < 0 || col_team < 0 || col_mp < 0 || col_id < 0)
    return false;

  sp->pool_count = 0;

  for (int r = 0; r < d->num_rows; r++)
  {
    char name[SIM_NAME_LEN];
    char team[8];
    char id[SIM_NAME_LEN];
    strncpy(name, d->rows[r][col_player] ? d->rows[r][col_player] : "", SIM_NAME_LEN - 1);
    strncpy(team, d->rows[r][col_team] ? d->rows[r][col_team] : "", 7);
    strncpy(id, d->rows[r][col_id] ? d->rows[r][col_id] : "", SIM_NAME_LEN - 1);
    name[SIM_NAME_LEN - 1] = '\0';
    team[7] = '\0';
    id[SIM_NAME_LEN - 1] = '\0';
    trim(name);
    trim(team);
    trim(id);

    if (name[0] == '\0')
      continue;

    double mp = parse_double(d->rows[r][col_mp]);
    double score = score_row(d, r, m);

    int existing = -1;
    for (int i = 0; i < sp->pool_count; i++)
    {
      const char *key = sp->pool[i].id[0] ? sp->pool[i].id : sp->pool[i].name;
      const char *new_key = id[0] ? id : name;
      if (strcmp(key, new_key) == 0)
      {
        existing = i;
        break;
      }
    }

    if (existing >= 0)
    {
      if (mp > sp->pool[existing].mp)
      {
        sp->pool[existing].mp = mp;
        sp->pool[existing].score = score;
        strncpy(sp->pool[existing].team, team, 7);
        strncpy(sp->pool[existing].name, name, SIM_NAME_LEN - 1);
      }
    }
    else if (sp->pool_count < SIM_MAX_PLAYERS)
    {
      SimPlayer *p = &sp->pool[sp->pool_count++];
      strncpy(p->name, name, SIM_NAME_LEN - 1);
      strncpy(p->team, team, 7);
      strncpy(p->id, id, SIM_NAME_LEN - 1);
      p->mp = mp;
      p->score = score;
    }
  }

  qsort(sp->pool, (size_t)sp->pool_count, sizeof(SimPlayer), cmp_player_score);

  for (int i = 0; i < sp->pool_count; i++)
  {
    sp->drafted[i] = false;
    sp->order[i] = i;
  }
  sp->available_count = sp->pool_count;
  return sp->pool_count > 0;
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

static void ui_init(void)
{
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

  int player_cursor = 0;
  int player_scroll = 0;
  int ch;

  while (1)
  {
    rebuild_available(sp);

    int rows, cols;
    getmaxyx(stdscr, rows, cols);
    if (rows < 8)
      rows = 8;
    if (cols < 40)
      cols = 40;

    int footer_row = rows - 1;
    int body_top = 2;
    int body_bottom = footer_row - 1;
    int body_h = body_bottom - body_top + 1;
    if (body_h < 1)
      body_h = 1;

    int team_w = 14;
    if (team_w > cols / 3)
      team_w = cols / 3;
    if (team_w < 10)
      team_w = 10;

    int list_x = team_w + 2;
    int list_rows = body_h - 1; /* one row for column header */
    if (list_rows < 1)
      list_rows = 1;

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
    printw("  Your team: ");
    attron(COLOR_PAIR(3));
    printw("%s", user_team);
    attroff(COLOR_PAIR(3));
    printw("  |  %d/%d players undrafted", sp->available_count, sp->pool_count);

    mvprintw(1, 0, "Teams");
    mvprintw(1, list_x, "Players (ranked)");
    mvprintw(body_top, team_w, "|");
    for (int r = body_top; r <= body_bottom; r++)
      mvprintw(r, team_w, "|");

    for (int i = 0; i < SIM_TEAMS && i < body_h; i++)
    {
      int y = body_top + i;
      if (y > body_bottom)
        break;
      if (strcmp(SIM_TEAM_LIST[i], user_team) == 0)
        attron(COLOR_PAIR(3));
      mvprintw(y, 0, "%-*s", team_w - 1, SIM_TEAM_LIST[i]);
      if (strcmp(SIM_TEAM_LIST[i], user_team) == 0)
        attroff(COLOR_PAIR(3));
    }

    mvprintw(body_top, list_x, "%4s  %6s  %3s  Player", "#", "Score", "Tm");

    if (sp->available_count == 0)
    {
      mvprintw(body_top + 1, list_x, "(no players available)");
    }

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
      mvprintw(y, list_x, "%4d  %+6.2f  %3s  %.*s",
               ix + 1, p->score, p->team,
               cols - list_x - 1, p->name);
      if (ix == player_cursor)
        attroff(COLOR_PAIR(1));
    }

    mvprintw(footer_row, 0, "Up/Down scroll  Enter=draft  q=quit");

    refresh();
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
      int pi = sp->order[player_cursor];
      sp->drafted[pi] = true;
      if (player_cursor >= sp->available_count - 1 && player_cursor > 0)
        player_cursor--;
    }
  }

  endwin();
}

void run_draft_sim(void)
{
  struct draftCSV csv;
  SimModel model;
  SimPool pool;
  char user_team[8];

  memset(&csv, 0, sizeof(csv));
  memset(&model, 0, sizeof(model));
  memset(&pool, 0, sizeof(pool));

  if (!load_model(&model, "model/model_params.csv"))
  {
    printf("Could not load model/model_params.csv\n");
    return;
  }

  initDraftCSV(&csv, "model/player_pool_2026.csv");
  if (csv.num_rows <= 0 || csv.cols == NULL)
  {
    printf("Could not load model/player_pool_2026.csv\n");
    freeDraftCSV(&csv);
    return;
  }

  if (!build_pool(&csv, &model, &pool))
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
