#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include <string.h>
// used to define a hashet set for quick lookup

struct Node
{
  char *value;
  struct Node *next;
};

void initNode(struct Node *node, char *value)
{
  node->value = value;
  node->next = NULL;
}

struct HashSet
{
  // needs an iterable of values
  // needs a size
  int size;
  int capacity;
  struct Node **buckets;
};

void initHashSet(struct HashSet *hs, int capacity)
{
  hs->size = 0;
  hs->capacity = capacity;

  hs->buckets = malloc((size_t)capacity * sizeof(struct Node *));
  for (int i = 0; i < capacity; i++)
  {
    hs->buckets[i] = NULL;
  }
}

unsigned long generateHash(char *value)
{
  unsigned long hash = 5381;
  while (*value != '\0')
  {
    unsigned char c = (unsigned char)*value;
    hash = ((hash << 5) + hash) + c;
    value++;
  }

  return hash;
}

bool contains(struct HashSet *set, char *value)
{
  int index = generateHash(value) % (size_t)set->capacity;
  struct Node *curr = set->buckets[index];
  while (curr != NULL)
  {
    if (strcmp(curr->value, value) == 0)
      return true;
    curr = curr->next;
  }
  return false;
}

void addValue(struct HashSet *set, char *value)
{
  // generate hash find bucket via hash and then loop until next of bucket node is null
  if (contains(set, value))
    return;
  int index = generateHash(value) % (size_t)set->capacity;
  struct Node *to_add = malloc(sizeof(struct Node));
  if (to_add != NULL)
  {
    initNode(to_add, value);
    to_add->next = set->buckets[index];
    set->buckets[index] = to_add;
    set->size++;
  }
}

void freeSet(struct HashSet *set)
{
  for (int i = 0; i < set->capacity; i++)
  {
    struct Node *currNode = set->buckets[i];
    while (currNode != NULL)
    {
      struct Node *old = currNode;
      currNode = currNode->next;
      free(old);
    }
  }
  free(set->buckets);
}

void printSet(struct HashSet *set)
{
  printf("{ ");
  int bucket = 0;
  while (bucket < set->capacity)
  {
    struct Node *copy = set->buckets[bucket];
    while (copy != NULL)
    {
      printf(" %s ", copy->value);
      copy = copy->next;
    }
    bucket++;
  }
  printf(" }\n\n");
}