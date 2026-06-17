# ncurses UI

## Initialization

```c
initscr();
curs_set(0);           // hide cursor unless searching
noecho();
keypad(stdscr, TRUE);
start_color();         // optional: highlight user team, timer warning
```

Always call `endwin()` on exit (including Ctrl-C handler if added).

## Main loop pattern

```c
timeout(100);  // 100ms for timer ticks
for (;;) {
  draw_all_panels(state, ui);
  int ch = getch();
  if (ch == ERR) {
    timer_tick(&state);
    continue;
  }
  if (!handle_input(ch, &state, &ui))
    break;
}
timeout(-1);  // restore blocking before endwin
```

## Input map (draft screen)

| Key | Action |
|-----|--------|
| `↑` / `k` | Move highlight up |
| `↓` / `j` | Move highlight down |
| `PgUp` / `PgDn` | Page scroll |
| `/` | Enter search mode (echo on, type filter) |
| `Enter` | Confirm pick (user on clock only) |
| `q` | Quit draft (confirm?) |

## Panels

See [ui-layout.md](../specs/ui-layout.md). Each panel is a function:

```c
void draw_header(WINDOW *w, DraftState *d);
void draw_list(WINDOW *w, Player *pool, int n, int cursor, const char *filter);
void draw_card(WINDOW *w, Player *p);
void draw_roster(WINDOW *w, DraftState *d);
void draw_footer(WINDOW *w, int timer_ms, const char *msg);
```

Use `newwin` + `box` for sub-panels, or compute row/col offsets on `stdscr`.

## Search

- On `/`, set `ui.mode = SEARCH`, show prompt in footer
- Append printable chars to `ui.filter`
- Filter: case-insensitive substring match on `Player` name
- List shows only matching undrafted players; cursor resets to 0
- `Esc` clears filter, back to browse all

## Refresh

- Full redraw each frame is fine for MVP (~400 players)
- Later: `wnoutrefresh` + `doupdate` if flicker appears

## Terminal size

- Minimum: 80×24
- On `SIGWINCH` or small terminal: show message "Terminal too small"
- Face art panel may need 100×30 for comfortable layout

## Color (optional)

| Pair | Use |
|------|-----|
| 1 | Normal text |
| 2 | Highlighted list row |
| 3 | Timer < 10s (red) |
| 4 | User team name |
