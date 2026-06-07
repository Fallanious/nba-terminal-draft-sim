#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ncurses.h>
#include <stdbool.h>
#include <ctype.h>
#include "set.c"
#include "filehelpers.c"

#define PLAYERS_LENGTH 60
#define TEAMS_LENGTH 30
#define COLUMNS_LENGTH 22

static const char *const teams[TEAMS_LENGTH] = {
    "ATL", "BOS", "BRK", "CHI", "CHO", "CLE", "DAL", "DEN", "DET", "GSW",
    "HOU", "IND", "LAC", "LAL", "MEM", "MIA", "MIL", "MIN", "NOP", "NYK",
    "OKC", "ORL", "PHI", "PHX", "POR", "SAC", "SAS", "TOR", "UTA", "WAS"};

char *getPlayerName(void)
{
  char *name = malloc(30 * sizeof(char));
  printf("Enter player name: ");
  fgets(name, 30, stdin);
  printf("player is: %s", name);
  if (name == NULL)
    return NULL;
  return name;
}

void printPlayers(char *players[], struct HashSet *drafted, int max_width)

{
  int curr_width = 0;
  for (int i = 0; i < PLAYERS_LENGTH; i++)
  {
    if (players[i] != NULL && !contains(drafted, players[i]))
    {
      if (curr_width < max_width)
        printf("%s, ", players[i]);
      else
      {
        printf("%s\n", players[i]);
        curr_width = 0;
      }
    }
    curr_width++;
  }
  printf("\n\n");
}

// using static const teams
void printTeams()
{
  int columns = 0;
  for (int i = 0; i < TEAMS_LENGTH; i++)
  {
    if (columns < 5)
    {
      printf("%s,", teams[i]);
      columns++;
    }
    else
    {
      printf("%s\n", teams[i]);
      columns = 0;
    }
  }
  printf("\n");
}

bool playerNameComparison(char *player_name, char *pick_name)
{
  if (pick_name == NULL || player_name == NULL)
  {
    return false;
  }

  int index = 0;
  while (player_name[index] != '\0')
  {
    if (pick_name[index] == '\0')
      return false;
    if (tolower(player_name[index]) != tolower(pick_name[index]))
      return false;
    index++;
  }
  return true;
}

int freeCharacterArray(char *to_free[], int length)
{
  for (int i = 0; i < length; i++)
  {
    free(to_free[i]);
  }
  return 0;
}

int main()
{

  char *command = malloc(20 * sizeof(char));
  if (command == NULL)
  {
    printf("command could not be allocated. terminating...\n");
    return 0;
  }

  printf("Welcome to Draft sim\n");
  do
  {
    printf("Enter command: ");
    fgets(command, 20, stdin);
    char *newline = strchr(command, '\n');
    if (newline != NULL)
      *newline = '\0';
    printf("command is: %s\n", command);

    if (strcmp(command, "draft") == 0)
    {
      initscr();
      printw("hello world !");
      refresh();
      getch();
      endwin();
    }

    if (strcmp(command, "sim") == 0)
    {
      struct draftCSV sim;
      initDraftCSV(&sim, "model/player_pool_2026.csv");
      printf("initalized draftCSV with rows: %d and cols: %d\n\n", sim.num_rows, sim.num_columns);

      for (int i = 0; i < sim.num_rows; i++)
      {
        for (int j = 0; j < sim.num_columns; j++)
        {
          printf("data row: %d, col: %d  : %s", i, j, sim.rows[i][j]);
        }
        printf("\n\n");
      }
      freeDraftCSV(&sim);
    }

    if (strcmp(command, "2025") == 0)
    {
      FILE *draftCSV = fopen("drafts/nba2025.csv", "r");
      if (draftCSV == NULL)
      {
        printf("Unable to open file nba2025.csv\n");
        continue;
      }

      char buffer[250];
      int lineNumber = 1;
      char *columns[COLUMNS_LENGTH] = {0};
      char *players[PLAYERS_LENGTH] = {0};
      char *on_the_clock[PLAYERS_LENGTH] = {0};
      while (fgets(buffer, sizeof(buffer), draftCSV))
      {
        char *tok = strtok(buffer, ",");
        int col = 0;
        while (tok != NULL)
        {
          if (lineNumber == 1)
          {
            columns[col] = strdup(tok);
          }
          if (lineNumber > 1)
          {
            if (col == 2)
            {
              on_the_clock[lineNumber - 2] = strdup(tok);
            }
            if (col == 3)
            {
              players[lineNumber - 2] = strdup(tok);
            }
          }
          tok = strtok(NULL, ",");
          col++;
        }
        lineNumber++;
      }

      struct HashSet drafted;
      initHashSet(&drafted, 60);

      printf("Available players: \n\n");
      printPlayers(players, &drafted, 5);

      int pick = 1;

      char player_name[60];
      // use the teams 3 letter abbrev. ex. PHI or SAS
      char team_select[16];
      printf("Select your team to run: ");
      fgets(team_select, sizeof team_select, stdin);
      team_select[strcspn(team_select, "\r\n")] = '\0'; // strip from the RIGHT buffer
      printTeams();

      printf("Team is %s\n", team_select);
      do
      {
        if (strcmp(team_select, on_the_clock[pick - 1]) == 0)
        {
          printf("In '2025' - Enter pick for %s (current spot is #%d): ", on_the_clock[pick - 1], pick);
          fgets(player_name, 60, stdin);
          char *newline = strchr(player_name, '\n');
          if (newline != NULL)
            *newline = '\0';

          for (int i = 0; i < PLAYERS_LENGTH; i++)
          {
            if (players[i] == NULL)
              continue;
            if (!playerNameComparison(players[i], player_name))
              continue;
            if (!contains(&drafted, players[i]))
            {
              addValue(&drafted, players[i]);
              printf("\n\nSelected %s\n\n", players[i]);
              pick++;
              break;
            }
            else
            {
              printf("Player: %s is not available\n\n", players[i]);
            }
          }
        }
        else
        {
          // computer needs to pick
          // for now pick based on original order
          for (int i = 0; i < PLAYERS_LENGTH; i++)
          {
            if (players[i] != NULL && !contains(&drafted, players[i]))
            {
              addValue(&drafted, players[i]);
              printf("\nPlayer selected: %s\n\n", players[i]);
              pick++;
              break;
            }
          }
        }
        printf("Drafted: \n");
        printSet(&drafted);
      } while (strcmp(player_name, "quit") != 0 && pick <= 59);

      printf("Draft complete\n\n");

      freeSet(&drafted);
      fclose(draftCSV);
      freeCharacterArray(players, 60);
      freeCharacterArray(columns, 22);
      freeCharacterArray(on_the_clock, 60);
    }

  } while (strcmp(command, "quit") != 0);

  free(command);

  return 0;
}
