#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

struct draftCSV
{

  // we want to have a strcut that holds the columns and rows
  // so user passes the filename and number of columns
  // struct stores the columns and
  int num_columns;
  int num_rows;
  char **cols;
  char ***rows;
};

static void strip_field(char *s)
{
  if (s == NULL)
    return;
  char *p = s + strlen(s);
  while (p > s && (p[-1] == '\n' || p[-1] == '\r' || isspace((unsigned char)p[-1])))
    *--p = '\0';
}

static char *dup_field(const char *tok)
{
  char buf[512];
  size_t n;

  if (tok == NULL)
    return NULL;
  strncpy(buf, tok, sizeof(buf) - 1);
  buf[sizeof(buf) - 1] = '\0';
  strip_field(buf);
  n = strlen(buf);
  if (n == 0)
    return strdup("");
  return strdup(buf);
}

void allocDraftCSV(struct draftCSV *d, int columns, int rows)
{
  d->num_columns = columns;
  d->num_rows = rows;
  d->cols = malloc(columns * sizeof(char *));
  for (int i = 0; i < columns; i++)
  {
    d->cols[i] = NULL;
  }
  d->rows = malloc(rows * sizeof(char *));
  for (int i = 0; i < rows; i++)
  {
    d->rows[i] = calloc(columns, sizeof(char *));
  }
}

void initDraftCSV(struct draftCSV *d, char *filename)
{
  FILE *file = fopen(filename, "r");
  if (file == NULL)
  {
    printf("unable to open %s\n", filename);
    return;
  }
  int lineNumber = 0;
  int cols = 0;
  char buffer[512];
  while (fgets(buffer, sizeof(buffer), file))
  {
    if (lineNumber == 0)
    {
      char *tok = strtok(buffer, ",");
      while (tok != NULL)
      {
        tok = strtok(NULL, ",");
        cols++;
      }
    }

    lineNumber++;
  }

  allocDraftCSV(d, cols, lineNumber - 1);

  rewind(file);

  char buffer2[512];
  int lineNumber2 = 0;
  while (fgets(buffer2, sizeof(buffer2), file))
  {
    int col2 = 0;
    if (lineNumber2 == 0)
    {
      char *tok = strtok(buffer2, ",");
      while (tok != NULL)
      {
        d->cols[col2] = dup_field(tok);
        tok = strtok(NULL, ",");
        col2++;
      }
    }
    else
    {
      char *tok = strtok(buffer2, ",");
      while (tok != NULL && col2 < d->num_columns)
      {
        d->rows[lineNumber2 - 1][col2] = dup_field(tok);
        tok = strtok(NULL, ",");
        col2++;
      }
    }

    lineNumber2++;
  }
  fclose(file);
}

void freeDraftCSV(struct draftCSV *d)
{
  for (int i = 0; i < d->num_columns; i++)
  {
    free(d->cols[i]);
  }

  for (int i = 0; i < d->num_rows; i++)
  {
    for (int j = 0; j < d->num_columns; j++)
    {
      free(d->rows[i][j]);
    }
    free(d->rows[i]);
  }
  free(d->cols);
  free(d->rows);
}
