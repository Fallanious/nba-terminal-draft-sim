#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ncurses.h>
#include <stdbool.h>
#include <ctype.h>

#define PLAYERS_LENGTH 60
#define TEAMS_LENGTH 30
#define COLUMNS_LENGTH 22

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

void printPlayers(char *players[], bool available[], int max_width)

{
  int curr_width = 0;
  for (int i = 0; i < PLAYERS_LENGTH; i++)
  {
    if (available[i])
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

void printTeams(char *teams[])
{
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
      char *columns[COLUMNS_LENGTH];
      char *players[PLAYERS_LENGTH];
      char *on_the_clock[PLAYERS_LENGTH];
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
      // printf("first pick: %s\n", players[0]);
      bool available[60];
      for (int i = 0; i < 60; i++)
      {
        available[i] = true;
      }

      printf("Available players: \n\n");
      printPlayers(players, available, 5);

      int pick = 1;

      char *player_name = malloc(60 * sizeof(char));
      // use the teams 3 letter abbrev. ex. PHI or SAS
      char *team_select = malloc(3 * sizeof(char));
      printf("Select your team to run: ");
      printTeams(teams) do
      {
        printf("In '2025' - Enter pick for %s (current spot is #%d): ", on_the_clock[pick - 1], pick);
        fgets(player_name, 60, stdin);
        char *newline = strchr(player_name, '\n');
        if (newline != NULL)
          *newline = '\0';

        for (int i = 0; i < PLAYERS_LENGTH; i++)
        {
          if (available[i] && playerNameComparison(players[i], player_name))
          {
            available[i] = false;
            printf("\n\nSelected %s\n\n", players[i]);
            pick++;
            break;
          }
        }
        printPlayers(players, available, 5);
      }
      while (strcmp(player_name, "quit") != 0 || pick > 60)
        ;

      free(player_name);

      fclose(draftCSV);
      freeCharacterArray(players, 60);
      freeCharacterArray(columns, 22);
      freeCharacterArray(on_the_clock, 60);
    }

  } while (strcmp(command, "quit") != 0);

  free(command);

  return 0;
}
