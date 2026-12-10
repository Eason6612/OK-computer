#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define HASH_SIZE 10007      /* prime number: fewer hash collisions */
#define WORD_MAX_LEN 256     /* maximum token buffer size, including '\0' */

//One posting = one document that contains a word.
typedef struct Posting {
    int doc_id;
    int tf;
    struct Posting *next;
} Posting;

/*
 * One hash-table entry = one unique word and its posting list.
 * doc_count is the number of documents containing the word (df).
 * total_count is the sum of tf over all documents.
 */
typedef struct WordNode {
    char *word;
    Posting *postings;
    int doc_count;
    int total_count;
    struct WordNode *next;  /* next word in the same hash bucket */
} WordNode;

/* Global hash table, using chaining for collisions. */
static WordNode *hashtable[HASH_SIZE];

/* Index statistics, updated by add_word(). */
static int g_term_count = 0;
static int g_posting_count = 0;
static int g_total_tokens = 0;




void add_word(const char *word, int doc_id);


WordNode *find_word(const char *word);
Posting *get_postings(const char *word);
int get_doc_freq(const char *word);


int save_index(const char *filename);

/* Optional helpers for the console demo. */
void print_index(void);
void free_index(void);


/* Standard C does not guarantee strdup(), so copy the string manually. */
static char *copy_string(const char *source)
{
    size_t length = strlen(source);
    char *copy = (char *)malloc(length + 1);

    if (copy != NULL) {
        memcpy(copy, source, length + 1);
    }
    return copy;
}

/* BKDR hash function: hash = hash * 131 + character. */
static unsigned int BKDRHash(const char *word)
{
    unsigned int hash = 0;
    const unsigned char *p = (const unsigned char *)word;

    while (*p != '\0') {
        hash = hash * 131u + (unsigned int)(*p);
        ++p;
    }
    return hash % HASH_SIZE;
}

static void free_postings(Posting *posting)
{
    while (posting != NULL) {
        Posting *next = posting->next;
        free(posting);
        posting = next;
    }
}

/* qsort comparator, defined below collect_words(). */
static int compare_words(const void *left, const void *right);

/* Collect all WordNodes into an array and sort them alphabetically. */
static int collect_words(WordNode ***out_array)
{
    WordNode **array;
    int count = 0;
    int bucket;

    *out_array = NULL;
    if (g_term_count == 0) {
        return 0;
    }

    array = (WordNode **)malloc((size_t)g_term_count * sizeof(*array));
    if (array == NULL) {
        return -1;
    }

    for (bucket = 0; bucket < HASH_SIZE; ++bucket) {
        WordNode *node;
        for (node = hashtable[bucket]; node != NULL; node = node->next) {
            array[count++] = node;
        }
    }

    /* Alphabetical order makes the saved file deterministic and readable. */
    qsort(array, (size_t)count, sizeof(*array), compare_words);
    *out_array = array;
    return count;
}

/* qsort comparator for WordNode pointers. */
static int compare_words(const void *left, const void *right)
{
    const WordNode *a = *(WordNode *const *)left;
    const WordNode *b = *(WordNode *const *)right;

    return strcmp(a->word, b->word);
}

//Part A
void add_word(const char *word, int doc_id)
{
    unsigned int bucket;
    WordNode *node;
    Posting *previous;
    Posting *current;
    Posting *posting;
    int is_new_word = 0;

    if (word == NULL || *word == '\0' || doc_id < 0) {
        return;
    }

    bucket = BKDRHash(word);
    node = find_word(word);

    /* No existing word: create a new WordNode, but do not link it yet. */
    if (node == NULL) {
        node = (WordNode *)calloc(1, sizeof(*node));
        if (node == NULL) {
            return;
        }
        node->word = copy_string(word);
        if (node->word == NULL) {
            free(node);
            return;
        }
        is_new_word = 1;
    }

    /*
     * Find the posting for this document.  Keep postings sorted by doc_id,
     * which gives deterministic output and easier merging in Part C.
     */
    previous = NULL;
    current = node->postings;
    while (current != NULL && current->doc_id < doc_id) {
        previous = current;
        current = current->next;
    }

    if (current != NULL && current->doc_id == doc_id) {
        /* This word already has a record for this document. */
        ++current->tf;
    } else {
        /* This word appears in this document for the first time. */
        posting = (Posting *)malloc(sizeof(*posting));
        if (posting == NULL) {
            if (is_new_word) {
                free(node->word);
                free(node);
            }
            return;
        }
        posting->doc_id = doc_id;
        posting->tf = 1;
        posting->next = current;

        if (previous != NULL) {
            previous->next = posting;
        } else {
            node->postings = posting;
        }

        ++node->doc_count;
        ++g_posting_count;
    }

    /* Link the new word only after its first posting was allocated. */
    if (is_new_word) {
        node->next = hashtable[bucket];
        hashtable[bucket] = node;
        ++g_term_count;
    }

    ++node->total_count;
    ++g_total_tokens;
}

//Part C
WordNode *find_word(const char *word)
{
    unsigned int bucket;
    WordNode *node;

    if (word == NULL || *word == '\0') {
        return NULL;
    }

    bucket = BKDRHash(word);
    for (node = hashtable[bucket]; node != NULL; node = node->next) {
        if (strcmp(node->word, word) == 0) {
            return node;
        }
    }
    return NULL;
}

Posting *get_postings(const char *word)
{
    WordNode *node = find_word(word);

    return node != NULL ? node->postings : NULL;
}

int get_doc_freq(const char *word)
{
    WordNode *node = find_word(word);

    return node != NULL ? node->doc_count : 0;
}

//Part D
int save_index(const char *filename)
{
    FILE *file;
    WordNode **array = NULL;
    int count;
    int i;
    int ok = 1;

    if (filename == NULL) {
        return 0;
    }

    file = fopen(filename, "w");
    if (file == NULL) {
        printf("Cannot create file: %s\n", filename);
        return 0;
    }

    count = collect_words(&array);
    if (count < 0) {
        printf("Out of memory while saving the index.\n");
        fclose(file);
        return 0;
    }

    if (fprintf(file, "COMP1028-INDEX 1\n") < 0) {
        ok = 0;
    }
    if (fprintf(file, "TERMS %d\n", count) < 0) {
        ok = 0;
    }
    if (fprintf(file, "POSTINGS %d\n", g_posting_count) < 0) {
        ok = 0;
    }
    if (fprintf(file, "TOKENS %d\n", g_total_tokens) < 0) {
        ok = 0;
    }

    for (i = 0; ok && i < count; ++i) {
        WordNode *node = array[i];
        Posting *posting;

        if (fprintf(file, "%s %d %d",
                    node->word, node->doc_count, node->total_count) < 0) {
            ok = 0;
            break;
        }

        for (posting = node->postings; posting != NULL; posting = posting->next) {
            if (fprintf(file, " %d:%d", posting->doc_id, posting->tf) < 0) {
                ok = 0;
                break;
            }
        }

        if (ok && fputc('\n', file) == EOF) {
            ok = 0;
        }
    }

    free(array);

    if (ferror(file)) {
        ok = 0;
    }
    if (fclose(file) != 0) {
        ok = 0;
    }
    return ok;
}

/* =====================================================================
 * OPTIONAL DEMO HELPERS
 * ===================================================================== */

void print_index(void)
{
    WordNode **array = NULL;
    int count = collect_words(&array);
    int i;

    if (count < 0) {
        printf("Out of memory while printing the index.\n");
        return;
    }

    printf("\n--- Inverted index ---\n");
    printf("%-20s %4s %6s  %s\n", "WORD", "DF", "TOTAL", "POSTINGS (doc:tf)");

    for (i = 0; i < count; ++i) {
        WordNode *node = array[i];
        Posting *posting;

        printf("%-20s %4d %6d  ",
               node->word, node->doc_count, node->total_count);
        for (posting = node->postings; posting != NULL; posting = posting->next) {
            printf("%d:%d ", posting->doc_id, posting->tf);
        }
        printf("\n");
    }

    printf("\nTerms: %d, postings: %d, tokens: %d\n",
           g_term_count, g_posting_count, g_total_tokens);
    free(array);
}

void free_index(void)
{
    int bucket;

    for (bucket = 0; bucket < HASH_SIZE; ++bucket) {
        WordNode *node = hashtable[bucket];

        while (node != NULL) {
            WordNode *next = node->next;
            free_postings(node->postings);
            free(node->word);
            free(node);
            node = next;
        }
        hashtable[bucket] = NULL;
    }

    g_term_count = 0;
    g_posting_count = 0;
    g_total_tokens = 0;
}

int index_file(const char *filename, int doc_id)
{
    FILE *file;
    char word[WORD_MAX_LEN];
    int length = 0;
    int ch;

    file = fopen(filename, "r");
    if (file == NULL) {
        printf("Cannot open file: %s\n", filename);
        return 0;
    }

    while ((ch = fgetc(file)) != EOF) {
        if (isalpha((unsigned char)ch)) {
            if (length >= 0) {
                if (length < WORD_MAX_LEN - 1) {
                    word[length++] = (char)tolower((unsigned char)ch);
                } else {
                    /* Token is too long: skip it instead of truncating it. */
                    length = -1;
                }
            }
        } else if (length != 0) {
            if (length > 0) {
                word[length] = '\0';
                add_word(word, doc_id);
            }
            length = 0;
        }
    }

    if (length > 0) {
        word[length] = '\0';
        add_word(word, doc_id);
    }

    fclose(file);
    return 1;
}


int main(void)
{
    int document_count;
    int document_id = 1;
    int i;
    char filename[256];

    printf("COMP1028 Part B - Simple Inverted Index\n");
    printf("Number of documents: ");
    if (scanf("%d", &document_count) != 1 || document_count <= 0) {
        printf("Invalid number of documents.\n");
        return 1;
    }

    for (i = 0; i < document_count; ++i) {
        printf("Document %d file name: ", document_id);
        if (scanf("%255s", filename) != 1) {
            printf("Input error.\n");
            break;
        }
        if (index_file(filename, document_id)) {
            ++document_id;
        } else {
            printf("Skipped: %s\n", filename);
        }
    }

    print_index();

    if (save_index("index.txt")) {
        printf("\nIndex saved to index.txt\n");
    } else {
        printf("\nCould not save index.txt\n");
    }

    free_index();
    return 0;
}
