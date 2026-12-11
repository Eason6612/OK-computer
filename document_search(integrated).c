// COMP1028 Document Search and Information Retrieval System: integrated loader, index, search and menu.
//
// Build: gcc -std=c11 -Wall -Wextra -Wpedantic document_search_en.c -o search
//
// Run the menu: load a collection, build the index, then search/save.
//
// manifest.txt lists one .txt file name per line; documents live in corpus.

#include <ctype.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define DOC_MAX_NAME  260
#define DOC_MAX_PATH  512
#define TERM_MAX_LEN   64
#define READ_CHUNK   4096
#define INIT_CAPACITY  16

#define HASH_SIZE     10007
#define WORD_MAX_LEN    256
#define DEFAULT_TOP_K     5
#define QUERY_MAX_LEN   512

// Document metadata.
typedef struct {
    int  id;
    char file_name[DOC_MAX_NAME];
    char file_path[DOC_MAX_PATH];
    long byte_size;
    long total_terms;
} Document;

// Document collection stored in a dynamic array.
typedef struct {
    Document *docs;
    int       count;
    int       capacity;
    long      total_terms;
    int       failed_loads;
} DocCollection;

// Tokenizer splits text into lowercase terms and emits them through a sink.
typedef void (*TokenSink)(void *ctx, const char *term, int len);

typedef struct {
    char      word[TERM_MAX_LEN];
    int       len;
    int       truncated;
    long      tokens;
    TokenSink sink;
    void     *ctx;
} Tokenizer;

// One posting stores a term frequency in one document.
typedef struct Posting {
    int doc_id;
    int tf;
    struct Posting *next;
} Posting;

// Hash-table node: one word and its posting list.
typedef struct WordNode {
    char *word;
    Posting *postings;
    int doc_count;
    int total_count;
    struct WordNode *next;
} WordNode;

// One search result.
typedef struct {
    int doc_id;
    int score;
} SearchResult;

// Temporary context used while processing a query.
typedef struct {
    SearchResult *results;
    int count;
    int capacity;
    int doc_count;
} SearchContext;

static WordNode *hashtable[HASH_SIZE];
static int g_term_count = 0;
static int g_posting_count = 0;
static int g_total_tokens = 0;

static SearchResult *g_last_results = NULL;
static int g_last_result_count = 0;
static int g_last_top_k = 0;
static char g_last_query[QUERY_MAX_LEN] = "";

/* ---------- Part A: document loading and tokenization ---------- */
static int is_term_char(unsigned char c);
static void tok_init(Tokenizer *t, TokenSink sink, void *ctx);
static void tok_emit(Tokenizer *t);
static void tok_feed(Tokenizer *t, const char *buf, size_t len);
int tokenize_buffer(const char *buf, size_t len, TokenSink sink, void *ctx);
int tokenize_file(FILE *fp, TokenSink sink, void *ctx);
int normalize_word(const char *src, int src_len, char *dst, int dst_size);
DocCollection *dc_create(void);
void dc_destroy(DocCollection *dc);
static int dc_reserve(DocCollection *dc, int need);
const Document *dc_get(const DocCollection *dc, int doc_id);
int dc_count(const DocCollection *dc);
long dc_total_terms(const DocCollection *dc);
static const char *base_name(const char *path);
static long file_size(FILE *fp);
static void count_sink(void *ctx, const char *term, int len);
static int dc_add_doc(DocCollection *dc, const char *name, const char *base_dir);
static int cmp_name(const void *a, const void *b);
static char *trim(char *s);
int dc_load_manifest(DocCollection *dc, const char *manifest_path, const char *base_dir);

/* ---------- Part B: inverted index ---------- */
static char *copy_string(const char *source);
static unsigned int BKDRHash(const char *word);
static void free_postings(Posting *posting);
WordNode *find_word(const char *word);
void add_word(const char *word, int doc_id);
Posting *get_postings(const char *word);
int get_doc_freq(const char *word);
int index_term_count(void);
int index_posting_count(void);
int index_total_tokens(void);
static int compare_words(const void *left, const void *right);
static int collect_words(WordNode ***out_array);
int save_index(const char *filename);
int load_index(const char *filename);
void free_index(void);
static void index_sink(void *ctx, const char *term, int len);
int build_index(const DocCollection *dc);

/* ---------- Part C: search ---------- */
static int compare_search_results(const void *a, const void *b);
static void search_sink(void *ctx, const char *term, int len);
int perform_search(const DocCollection *dc, const char *query, SearchResult **out_results);
void display_search_results(const DocCollection *dc, const SearchResult *results, int count, int top_k);

/* ---------- Part D: menu and helpers ---------- */
static int prompt_line(const char *prompt, char *buffer, size_t size);
static void copy_text(char *dst, size_t size, const char *src);
static void clear_last_search(void);
static void load_collection(DocCollection **collection, int *index_built);
static void print_statistics(const DocCollection *dc, int index_built);
static void view_document(const DocCollection *dc);
static void save_report(const DocCollection *dc, int index_built);
static void search_interactive(const DocCollection *dc, int index_built);
static void save_index_interactive(int index_built);
static void load_index_interactive(const DocCollection *dc, int *index_built);
static void display_menu(void);

/* ===================================================================== */
/* Part A: document loading and tokenization                             */
/* ===================================================================== */

// Return whether a character is part of a term.
static int is_term_char(unsigned char c)
{
    return isalpha(c) || isdigit(c);
}

// Initialize the tokenizer.
static void tok_init(Tokenizer *t, TokenSink sink, void *ctx)
{
    t->len = 0;
    t->truncated = 0;
    t->tokens = 0;
    t->sink = sink;
    t->ctx = ctx;
    t->word[0] = '\0';
}

// Emit the current word in the tokenizer buffer.
static void tok_emit(Tokenizer *t)
{
    if (t->len <= 0) {
        t->truncated = 0;
        return;
    }
    t->word[t->len] = '\0';
    if (t->sink != NULL) {
        t->sink(t->ctx, t->word, t->len);
    }
    t->tokens++;
    t->len = 0;
    t->truncated = 0;
}

// Feed characters and emit a word when a separator is found.
static void tok_feed(Tokenizer *t, const char *buf, size_t len)
{
    size_t i;

    for (i = 0; i < len; i++) {
        unsigned char c = (unsigned char)buf[i];
        if (is_term_char(c)) {
            if (t->len < TERM_MAX_LEN - 1) {
                t->word[t->len++] = (char)tolower(c);
            } else if (!t->truncated) {
                t->truncated = 1;
            }
        } else {
            tok_emit(t);
        }
    }
}

// Tokenize an in-memory string and return the token count.
int tokenize_buffer(const char *buf, size_t len, TokenSink sink, void *ctx)
{
    Tokenizer t;

    if (buf == NULL && len > 0) {
        return -1;
    }
    tok_init(&t, sink, ctx);
    tok_feed(&t, buf, len);
    tok_emit(&t);
    return (int)t.tokens;
}

// Tokenize a file, skip a UTF-8 BOM, and return the token count.
int tokenize_file(FILE *fp, TokenSink sink, void *ctx)
{
    Tokenizer t;
    char buf[READ_CHUNK];
    size_t n;
    int first = 1;

    if (fp == NULL) {
        return -1;
    }
    tok_init(&t, sink, ctx);

    while ((n = fread(buf, 1, sizeof buf, fp)) > 0) {
        const char *p = buf;
        if (first) {
            first = 0;
            if (n >= 3 && (unsigned char)p[0] == 0xEF &&
                (unsigned char)p[1] == 0xBB && (unsigned char)p[2] == 0xBF) {
                p += 3;
                n -= 3;
            }
        }
        tok_feed(&t, p, n);
    }
    if (ferror(fp)) {
        clearerr(fp);
        return -1;
    }
    tok_emit(&t);
    return (int)t.tokens;
}

// Normalize one word: lowercase it and keep letters/digits only.
int normalize_word(const char *src, int src_len, char *dst, int dst_size)
{
    int i;
    int n = 0;

    if (src == NULL || dst == NULL || dst_size <= 0) {
        return 0;
    }
    for (i = 0; i < src_len && n < dst_size - 1; i++) {
        unsigned char c = (unsigned char)src[i];
        if (!is_term_char(c)) {
            break;
        }
        dst[n++] = (char)tolower(c);
    }
    dst[n] = '\0';
    return n;
}

// Create an empty document collection.
DocCollection *dc_create(void)
{
    return (DocCollection *)calloc(1, sizeof(DocCollection));
}

// Destroy a document collection.
void dc_destroy(DocCollection *dc)
{
    if (dc == NULL) {
        return;
    }
    free(dc->docs);
    free(dc);
}

// Ensure the document array has enough capacity.
static int dc_reserve(DocCollection *dc, int need)
{
    Document *p;
    int cap;

    if (need <= dc->capacity) {
        return 1;
    }
    cap = (dc->capacity > 0) ? dc->capacity * 2 : INIT_CAPACITY;
    while (cap < need) {
        cap *= 2;
    }

    p = (Document *)realloc(dc->docs, (size_t)cap * sizeof *p);
    if (p == NULL) {
        return 0;
    }
    dc->docs = p;
    dc->capacity = cap;
    return 1;
}

// Get a document by ID.
const Document *dc_get(const DocCollection *dc, int doc_id)
{
    if (dc == NULL || doc_id < 0 || doc_id >= dc->count) {
        return NULL;
    }
    return &dc->docs[doc_id];
}

// Return the number of documents.
int dc_count(const DocCollection *dc)
{
    return (dc != NULL) ? dc->count : 0;
}

// Return total terms in the collection.
long dc_total_terms(const DocCollection *dc)
{
    return (dc != NULL) ? dc->total_terms : 0;
}

// Get the file name part of a path.
static const char *base_name(const char *path)
{
    const char *base = path;
    const char *p;

    for (p = path; *p != '\0'; p++) {
        if (*p == '/' || *p == '\\') {
            base = p + 1;
        }
    }
    return base;
}

// Get the file size.
static long file_size(FILE *fp)
{
    long size;

    if (fseek(fp, 0, SEEK_END) != 0) {
        return -1;
    }
    size = ftell(fp);
    if (size < 0) {
        return -1;
    }
    if (fseek(fp, 0, SEEK_SET) != 0) {
        return -1;
    }
    return size;
}

typedef struct {
    long n;
} CountCtx;

// Sink that counts tokens.
static void count_sink(void *ctx, const char *term, int len)
{
    CountCtx *c = (CountCtx *)ctx;
    (void)term;
    (void)len;
    c->n++;
}

// Open one document, count its terms, and add it to the collection.
static int dc_add_doc(DocCollection *dc, const char *name, const char *base_dir)
{
    char path[DOC_MAX_PATH];
    FILE *fp;
    long size;
    CountCtx cc;
    Document *d;
    const char *base;
    size_t len;

    if (base_dir != NULL && base_dir[0] != '\0') {
        snprintf(path, sizeof path, "%s/%s", base_dir, name);
    } else {
        snprintf(path, sizeof path, "%s", name);
    }

    fp = fopen(path, "rb");
    if (fp == NULL) {
        return 0;
    }

    size = file_size(fp);
    if (size < 0) {
        size = 0;
    }

    cc.n = 0;
    if (tokenize_file(fp, count_sink, &cc) < 0) {
        fclose(fp);
        return 0;
    }
    if (fclose(fp) != 0) {
        return 0;
    }

    if (!dc_reserve(dc, dc->count + 1)) {
        return 0;
    }

    d = &dc->docs[dc->count];
    d->id = dc->count;
    d->byte_size = size;
    d->total_terms = cc.n;

    base = base_name(path);
    len = strlen(base);
    if (len >= sizeof d->file_name) {
        len = sizeof d->file_name - 1;
    }
    memcpy(d->file_name, base, len);
    d->file_name[len] = '\0';
    snprintf(d->file_path, sizeof d->file_path, "%s", path);

    dc->count++;
    dc->total_terms += cc.n;
    return 1;
}

// qsort comparator for file-name strings.
static int cmp_name(const void *a, const void *b)
{
    return strcmp(*(const char *const *)a, *(const char *const *)b);
}

// Trim leading/trailing spaces and line endings.
static char *trim(char *s)
{
    char *p = s;
    size_t len;

    while (*p == ' ' || *p == '\t') {
        p++;
    }
    len = strlen(p);
    while (len > 0 && (p[len - 1] == '\n' || p[len - 1] == '\r' ||
                       p[len - 1] == ' ' || p[len - 1] == '\t')) {
        p[--len] = '\0';
    }
    return p;
}

// Read file names from a manifest and load all documents.
int dc_load_manifest(DocCollection *dc, const char *manifest_path, const char *base_dir)
{
    FILE *fp;
    char line[DOC_MAX_PATH];
    char **names = NULL;
    int n = 0;
    int cap = 0;
    int i;
    int loaded = 0;

    if (dc == NULL || manifest_path == NULL) {
        return -1;
    }

    fp = fopen(manifest_path, "r");
    if (fp == NULL) {
        return -2;
    }

    while (fgets(line, sizeof line, fp) != NULL) {
        char *name = trim(line);
        if (name[0] == '\0' || name[0] == '#') {
            continue;
        }
        if (n == cap) {
            int next = (cap > 0) ? cap * 2 : 32;
            char **tmp = (char **)realloc(names, (size_t)next * sizeof *tmp);
            if (tmp == NULL) {
                break;
            }
            names = tmp;
            cap = next;
        }
        names[n] = (char *)malloc(strlen(name) + 1);
        if (names[n] == NULL) {
            break;
        }
        strcpy(names[n], name);
        n++;
    }
    fclose(fp);

    if (n > 1) {
        qsort(names, (size_t)n, sizeof *names, cmp_name);
    }

    for (i = 0; i < n; i++) {
        if (dc_add_doc(dc, names[i], base_dir)) {
            loaded++;
        } else {
            dc->failed_loads++;
            fprintf(stderr, "[warn] cannot load document: %s\n", names[i]);
        }
        free(names[i]);
    }
    free(names);
    return loaded;
}

/* ===================================================================== */
/* Part B: inverted index                                                */
/* ===================================================================== */

// Copy a string without using non-standard strdup.
static char *copy_string(const char *source)
{
    size_t length = strlen(source);
    char *copy = (char *)malloc(length + 1);

    if (copy != NULL) {
        memcpy(copy, source, length + 1);
    }
    return copy;
}

// BKDR hash function returning a bucket index.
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

// Free a posting list.
static void free_postings(Posting *posting)
{
    while (posting != NULL) {
        Posting *next = posting->next;
        free(posting);
        posting = next;
    }
}

// Find a word node by hash lookup.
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

// Add one token: find/create the word and update/add its posting.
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

    previous = NULL;
    current = node->postings;
    while (current != NULL && current->doc_id < doc_id) {
        previous = current;
        current = current->next;
    }

    if (current != NULL && current->doc_id == doc_id) {
        ++current->tf;
    } else {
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

    if (is_new_word) {
        node->next = hashtable[bucket];
        hashtable[bucket] = node;
        ++g_term_count;
    }

    ++node->total_count;
    ++g_total_tokens;
}

// Return a word's posting list.
Posting *get_postings(const char *word)
{
    WordNode *node = find_word(word);
    return node != NULL ? node->postings : NULL;
}

// Return a word's document frequency (df).
int get_doc_freq(const char *word)
{
    WordNode *node = find_word(word);
    return node != NULL ? node->doc_count : 0;
}

// Return the number of unique terms.
int index_term_count(void)
{
    return g_term_count;
}

// Return the number of postings.
int index_posting_count(void)
{
    return g_posting_count;
}

// Return the number of indexed tokens.
int index_total_tokens(void)
{
    return g_total_tokens;
}

// qsort comparator for WordNode pointers by word.
static int compare_words(const void *left, const void *right)
{
    const WordNode *a = *(WordNode *const *)left;
    const WordNode *b = *(WordNode *const *)right;
    return strcmp(a->word, b->word);
}

// Collect and sort all word nodes for saving.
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

    if (count > 1) {
        qsort(array, (size_t)count, sizeof(*array), compare_words);
    }
    *out_array = array;
    return count;
}

// index.txt format: header + TERMS/POSTINGS/TOKENS + word df total doc:tf ...
// Save the index to a text file.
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

// Load an index from a text file in the save_index format.
int load_index(const char *filename)
{
    FILE *file;
    char magic[32];
    char key[32];
    int version;
    int terms;
    int postings;
    int tokens;
    int i;
    int j;
    int loaded_terms = 0;
    int loaded_postings = 0;
    long loaded_tokens = 0;

    if (filename == NULL) {
        return 0;
    }
    file = fopen(filename, "r");
    if (file == NULL) {
        printf("Cannot open index file: %s\n", filename);
        return 0;
    }

    if (fscanf(file, "%31s %d", magic, &version) != 2 ||
        strcmp(magic, "COMP1028-INDEX") != 0 || version != 1) {
        printf("Invalid index header.\n");
        fclose(file);
        return 0;
    }
    if (fscanf(file, "%31s %d", key, &terms) != 2 ||
        strcmp(key, "TERMS") != 0 || terms < 0) {
        printf("Invalid TERMS line.\n");
        fclose(file);
        return 0;
    }
    if (fscanf(file, "%31s %d", key, &postings) != 2 ||
        strcmp(key, "POSTINGS") != 0 || postings < 0) {
        printf("Invalid POSTINGS line.\n");
        fclose(file);
        return 0;
    }
    if (fscanf(file, "%31s %d", key, &tokens) != 2 ||
        strcmp(key, "TOKENS") != 0 || tokens < 0) {
        printf("Invalid TOKENS line.\n");
        fclose(file);
        return 0;
    }
    if (terms == 0 && (postings != 0 || tokens != 0)) {
        printf("Inconsistent index counts.\n");
        fclose(file);
        return 0;
    }
    if (terms > 0 && (postings < terms || tokens < postings)) {
        printf("Inconsistent index counts.\n");
        fclose(file);
        return 0;
    }

    free_index();

    for (i = 0; i < terms; ++i) {
        char word[WORD_MAX_LEN];
        int df;
        int total;
        WordNode *node;
        Posting *tail = NULL;
        unsigned int bucket;

        if (fscanf(file, "%255s %d %d", word, &df, &total) != 3 ||
            df <= 0 || total < df) {
            printf("Invalid term data at term %d.\n", i + 1);
            goto fail;
        }
        if (find_word(word) != NULL) {
            printf("Duplicate term in index: %s\n", word);
            goto fail;
        }
        if (df > postings - loaded_postings) {
            printf("Posting count exceeds header.\n");
            goto fail;
        }

        node = (WordNode *)calloc(1, sizeof(*node));
        if (node == NULL) {
            printf("Out of memory.\n");
            goto fail;
        }
        node->word = copy_string(word);
        if (node->word == NULL) {
            free(node);
            printf("Out of memory.\n");
            goto fail;
        }
        node->doc_count = df;
        node->total_count = total;

        bucket = BKDRHash(word);
        node->next = hashtable[bucket];
        hashtable[bucket] = node;
        ++loaded_terms;

        for (j = 0; j < df; ++j) {
            int doc_id;
            int tf;
            Posting *posting;

            if (fscanf(file, "%d:%d", &doc_id, &tf) != 2 ||
                doc_id < 0 || tf <= 0) {
                printf("Invalid posting for term: %s\n", word);
                goto fail;
            }
            if (loaded_tokens > (long)INT_MAX - tf) {
                printf("Token count overflow.\n");
                goto fail;
            }

            posting = (Posting *)malloc(sizeof(*posting));
            if (posting == NULL) {
                printf("Out of memory.\n");
                goto fail;
            }
            posting->doc_id = doc_id;
            posting->tf = tf;
            posting->next = NULL;

            if (tail != NULL) {
                tail->next = posting;
            } else {
                node->postings = posting;
            }
            tail = posting;

            ++loaded_postings;
            loaded_tokens += tf;
        }
    }

    if (loaded_terms != terms || loaded_postings != postings ||
        loaded_tokens != tokens) {
        printf("Index counts do not match the header.\n");
        goto fail;
    }

    {
        char extra;
        if (fscanf(file, " %c", &extra) == 1) {
            printf("Unexpected extra content in index file.\n");
            goto fail;
        }
    }
    if (ferror(file)) {
        printf("I/O error while reading index.\n");
        goto fail;
    }

    fclose(file);
    g_term_count = loaded_terms;
    g_posting_count = loaded_postings;
    g_total_tokens = (int)loaded_tokens;
    printf("Loaded index from %s.\n", filename);
    return 1;

fail:
    free_index();
    fclose(file);
    return 0;
}

// Free the whole inverted index.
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

// Token sink that passes one token to add_word.
static void index_sink(void *ctx, const char *term, int len)
{
    int *doc_id = (int *)ctx;
    (void)len;
    add_word(term, *doc_id);
}

// Reopen every document and build the inverted index.
int build_index(const DocCollection *dc)
{
    int indexed = 0;
    int i;

    free_index();
    if (dc == NULL) {
        return 0;
    }

    for (i = 0; i < dc_count(dc); ++i) {
        const Document *doc = dc_get(dc, i);
        FILE *file;
        int doc_id;

        if (doc == NULL) {
            continue;
        }
        file = fopen(doc->file_path, "rb");
        if (file == NULL) {
            fprintf(stderr, "[warn] cannot open %s\n", doc->file_path);
            continue;
        }

        doc_id = doc->id;
        if (tokenize_file(file, index_sink, &doc_id) < 0) {
            fprintf(stderr, "[warn] cannot read %s\n", doc->file_path);
        } else {
            ++indexed;
        }
        fclose(file);
    }
    return indexed;
}

/* ===================================================================== */
/* Part C: search                                                        */
/* ===================================================================== */

// Sort results by score descending, then doc_id ascending.
static int compare_search_results(const void *a, const void *b)
{
    const SearchResult *ra = (const SearchResult *)a;
    const SearchResult *rb = (const SearchResult *)b;

    if (ra->score != rb->score) {
        return (ra->score < rb->score) ? 1 : -1;
    }
    if (ra->doc_id != rb->doc_id) {
        return (ra->doc_id < rb->doc_id) ? -1 : 1;
    }
    return 0;
}

// Query sink that adds matching posting tf values to result scores.
static void search_sink(void *ctx, const char *term, int len)
{
    SearchContext *sc = (SearchContext *)ctx;
    WordNode *node;
    Posting *posting;
    int i;

    (void)len;
    node = find_word(term);
    if (node == NULL) {
        return;
    }

    for (posting = node->postings; posting != NULL; posting = posting->next) {
        int found = 0;

        if (posting->doc_id < 0 || posting->doc_id >= sc->doc_count) {
            continue;
        }
        for (i = 0; i < sc->count; ++i) {
            if (sc->results[i].doc_id == posting->doc_id) {
                sc->results[i].score += posting->tf;
                found = 1;
                break;
            }
        }
        if (!found && sc->count < sc->capacity) {
            sc->results[sc->count].doc_id = posting->doc_id;
            sc->results[sc->count].score = posting->tf;
            sc->count++;
        }
    }
}

// Run a query: tokenize, match postings, sum tf, and sort.
int perform_search(const DocCollection *dc, const char *query, SearchResult **out_results)
{
    int doc_count;
    SearchResult *results;
    SearchContext sc;

    if (out_results == NULL) {
        return 0;
    }
    *out_results = NULL;
    if (dc == NULL || query == NULL) {
        return 0;
    }

    doc_count = dc_count(dc);
    if (doc_count <= 0) {
        return 0;
    }

    results = (SearchResult *)calloc((size_t)doc_count, sizeof(*results));
    if (results == NULL) {
        return 0;
    }

    sc.results = results;
    sc.count = 0;
    sc.capacity = doc_count;
    sc.doc_count = doc_count;

    tokenize_buffer(query, strlen(query), search_sink, &sc);
    if (sc.count > 1) {
        qsort(results, (size_t)sc.count, sizeof(*results), compare_search_results);
    }

    *out_results = results;
    return sc.count;
}

// Print the first top_k search results.
void display_search_results(const DocCollection *dc, const SearchResult *results, int count, int top_k)
{
    int limit;
    int i;

    if (count <= 0 || results == NULL) {
        printf("No matching documents found.\n");
        return;
    }

    limit = (count < top_k) ? count : top_k;
    if (limit <= 0) {
        limit = (count < DEFAULT_TOP_K) ? count : DEFAULT_TOP_K;
    }

    printf("\n%-5s %-8s %-30s %8s\n", "Rank", "DocID", "File", "Score");
    printf("------------------------------------------------------\n");
    for (i = 0; i < limit; ++i) {
        const Document *d = dc_get(dc, results[i].doc_id);
        printf("%-5d %-8d %-30.30s %8d\n",
               i + 1, results[i].doc_id,
               d != NULL ? d->file_name : "(missing)",
               results[i].score);
    }
}

/* ===================================================================== */
/* Part D: menu and helpers                                              */
/* ===================================================================== */

// Print a prompt and read one line without the newline.
static int prompt_line(const char *prompt, char *buffer, size_t size)
{
    size_t len;

    printf("%s", prompt);
    fflush(stdout);

    if (fgets(buffer, (int)size, stdin) == NULL) {
        return 0;
    }

    len = strlen(buffer);
    if (len > 0 && buffer[len - 1] == '\n') {
        buffer[--len] = '\0';
    } else {
        int c;
        while ((c = getchar()) != '\n' && c != EOF) {
            /* discard the rest of an overlong line */
        }
    }
    if (len > 0 && buffer[len - 1] == '\r') {
        buffer[--len] = '\0';
    }
    return 1;
}

// Safely copy a string.
static void copy_text(char *dst, size_t size, const char *src)
{
    if (size == 0) {
        return;
    }
    snprintf(dst, size, "%s", src);
}

// Clear the previous search and free its results.
static void clear_last_search(void)
{
    free(g_last_results);
    g_last_results = NULL;
    g_last_result_count = 0;
    g_last_top_k = 0;
    g_last_query[0] = '\0';
}

// Reload the document collection and clear the old index.
static void load_collection(DocCollection **collection, int *index_built)
{
    char input[DOC_MAX_PATH];
    char manifest[DOC_MAX_PATH] = "manifest.txt";
    char corpus[DOC_MAX_PATH] = "corpus";
    DocCollection *new_collection;
    int loaded;

    if (!prompt_line("Manifest file [manifest.txt]: ", input, sizeof input)) {
        return;
    }
    if (input[0] != '\0') {
        copy_text(manifest, sizeof manifest, input);
    }

    if (!prompt_line("Corpus directory [corpus]: ", input, sizeof input)) {
        return;
    }
    if (input[0] != '\0') {
        copy_text(corpus, sizeof corpus, input);
    }

    new_collection = dc_create();
    if (new_collection == NULL) {
        printf("Out of memory.\n");
        return;
    }

    loaded = dc_load_manifest(new_collection, manifest, corpus);
    if (loaded < 0) {
        printf("Cannot open manifest: %s\n", manifest);
        dc_destroy(new_collection);
        return;
    }
    if (loaded == 0) {
        printf("No documents loaded. Keeping the previous collection.\n");
        dc_destroy(new_collection);
        return;
    }

    dc_destroy(*collection);
    *collection = new_collection;
    free_index();
    clear_last_search();
    *index_built = 0;

    printf("Loaded %d document(s), failed %d, total terms %ld.\n",
           dc_count(new_collection), new_collection->failed_loads,
           dc_total_terms(new_collection));
}

// Print collection, index, and per-document statistics.
static void print_statistics(const DocCollection *dc, int index_built)
{
    int i;

    if (dc == NULL) {
        printf("No collection loaded.\n");
        return;
    }

    printf("\n--- Collection statistics ---\n");
    printf("Documents loaded : %d\n", dc_count(dc));
    printf("Failed loads     : %d\n", dc->failed_loads);
    printf("Total terms (A)  : %ld\n", dc_total_terms(dc));

    printf("\n--- Index statistics ---\n");
    if (!index_built) {
        printf("Index not built or loaded.\n");
    } else {
        printf("Unique terms     : %d\n", index_term_count());
        printf("Postings         : %d\n", index_posting_count());
        printf("Indexed tokens   : %d\n", index_total_tokens());
    }

    printf("\n--- Per-document statistics ---\n");
    printf("%-6s %-30s %10s %10s\n", "ID", "File", "Bytes", "Terms");
    for (i = 0; i < dc_count(dc); ++i) {
        const Document *d = dc_get(dc, i);
        if (d != NULL) {
            printf("%-6d %-30.30s %10ld %10ld\n",
                   d->id, d->file_name, d->byte_size, d->total_terms);
        }
    }

    if (index_built && (long)g_total_tokens != dc_total_terms(dc)) {
        printf("Note: indexed tokens differ from collection total.\n");
    }
}

// Show one document's metadata and text by ID.
static void view_document(const DocCollection *dc)
{
    char line[64];
    int id;
    const Document *d;
    FILE *file;
    char buffer[1024];
    int any = 0;

    if (dc == NULL) {
        printf("No collection loaded.\n");
        return;
    }
    if (!prompt_line("Document ID (0-based): ", line, sizeof line)) {
        return;
    }
    if (sscanf(line, "%d", &id) != 1) {
        printf("Invalid document ID.\n");
        return;
    }

    d = dc_get(dc, id);
    if (d == NULL) {
        printf("Document ID out of range.\n");
        return;
    }

    printf("\nID: %d\nFile: %s\nPath: %s\nBytes: %ld\nTerms: %ld\n\n",
           d->id, d->file_name, d->file_path, d->byte_size, d->total_terms);

    file = fopen(d->file_path, "r");
    if (file == NULL) {
        printf("Cannot open file.\n");
        return;
    }
    while (fgets(buffer, sizeof buffer, file) != NULL) {
        fputs(buffer, stdout);
        any = 1;
    }
    if (!any) {
        printf("(empty document)\n");
    }
    fclose(file);
}

// Write statistics and the latest search results to a report file.
static void save_report(const DocCollection *dc, int index_built)
{
    char input[DOC_MAX_PATH];
    char path[DOC_MAX_PATH] = "report.txt";
    FILE *file;
    int i;
    int limit;

    if (dc == NULL) {
        printf("No collection loaded.\n");
        return;
    }
    if (!prompt_line("Report file [report.txt]: ", input, sizeof input)) {
        return;
    }
    if (input[0] != '\0') {
        copy_text(path, sizeof path, input);
    }

    file = fopen(path, "w");
    if (file == NULL) {
        printf("Cannot create report file: %s\n", path);
        return;
    }

    fprintf(file, "COMP1028 Document Search System - Report\n");
    fprintf(file, "========================================\n\n");
    fprintf(file, "Collection\n");
    fprintf(file, "  documents      : %d\n", dc_count(dc));
    fprintf(file, "  failed loads   : %d\n", dc->failed_loads);
    fprintf(file, "  total terms    : %ld\n\n", dc_total_terms(dc));

    fprintf(file, "Index\n");
    if (index_built) {
        fprintf(file, "  unique terms   : %d\n", index_term_count());
        fprintf(file, "  postings       : %d\n", index_posting_count());
        fprintf(file, "  indexed tokens : %d\n", index_total_tokens());
    } else {
        fprintf(file, "  not built or loaded\n");
    }
    fprintf(file, "  scoring        : sum of query-term tf (ties by doc_id)\n\n");

    fprintf(file, "Documents\n");
    for (i = 0; i < dc_count(dc); ++i) {
        const Document *d = dc_get(dc, i);
        if (d != NULL) {
            fprintf(file, "  %d  %s  bytes=%ld terms=%ld\n",
                    d->id, d->file_name, d->byte_size, d->total_terms);
        }
    }

    fprintf(file, "\nLast search\n");
    if (g_last_query[0] == '\0') {
        fprintf(file, "  no search has been run\n");
    } else {
        fprintf(file, "  query: %s\n", g_last_query);
        fprintf(file, "  top K: %d\n", g_last_top_k);
        if (g_last_result_count == 0 || g_last_results == NULL) {
            fprintf(file, "  no matching documents\n");
        } else {
            limit = (g_last_result_count < g_last_top_k)
                        ? g_last_result_count : g_last_top_k;
            fprintf(file, "  %-5s %-8s %-30s %8s\n",
                    "Rank", "DocID", "File", "Score");
            for (i = 0; i < limit; ++i) {
                const Document *d = dc_get(dc, g_last_results[i].doc_id);
                fprintf(file, "  %-5d %-8d %-30s %8d\n",
                        i + 1, g_last_results[i].doc_id,
                        d != NULL ? d->file_name : "(missing)",
                        g_last_results[i].score);
            }
        }
    }

    if (ferror(file)) {
        fclose(file);
        printf("Error writing report.\n");
        return;
    }
    fclose(file);
    printf("Report saved to %s\n", path);
}

// Interactive search: read query and K, display results, keep the latest.
static void search_interactive(const DocCollection *dc, int index_built)
{
    char query[QUERY_MAX_LEN];
    char line[64];
    int top_k = DEFAULT_TOP_K;
    int count;
    SearchResult *results = NULL;
    clock_t start;
    clock_t end;

    if (dc == NULL) {
        printf("No collection loaded.\n");
        return;
    }
    if (!index_built) {
        printf("Build or load an index first.\n");
        return;
    }
    if (!prompt_line("Query: ", query, sizeof query)) {
        return;
    }
    if (query[0] == '\0') {
        printf("Empty query.\n");
        return;
    }

    if (prompt_line("Top K [5]: ", line, sizeof line)) {
        if (line[0] != '\0') {
            if (sscanf(line, "%d", &top_k) != 1 || top_k <= 0) {
                printf("Invalid K, using %d.\n", DEFAULT_TOP_K);
                top_k = DEFAULT_TOP_K;
            }
        }
    }

    start = clock();
    count = perform_search(dc, query, &results);
    end = clock();
    printf("Search time: %.3f ms\n",
           1000.0 * (double)(end - start) / (double)CLOCKS_PER_SEC);

    display_search_results(dc, results, count, top_k);

    clear_last_search();
    g_last_results = results;
    g_last_result_count = count;
    g_last_top_k = top_k;
    copy_text(g_last_query, sizeof g_last_query, query);
}

// Interactive index saving.
static void save_index_interactive(int index_built)
{
    char input[DOC_MAX_PATH];
    char path[DOC_MAX_PATH] = "index.txt";

    if (!index_built) {
        printf("No index to save.\n");
        return;
    }
    if (!prompt_line("Index file [index.txt]: ", input, sizeof input)) {
        return;
    }
    if (input[0] != '\0') {
        copy_text(path, sizeof path, input);
    }

    if (save_index(path)) {
        printf("Saved %d terms and %d postings to %s.\n",
               index_term_count(), index_posting_count(), path);
    } else {
        printf("Could not save index.\n");
    }
}

// Interactive index loading.
static void load_index_interactive(const DocCollection *dc, int *index_built)
{
    char input[DOC_MAX_PATH];
    char path[DOC_MAX_PATH] = "index.txt";

    if (dc == NULL) {
        printf("Load a collection first.\n");
        return;
    }
    if (!prompt_line("Index file [index.txt]: ", input, sizeof input)) {
        return;
    }
    if (input[0] != '\0') {
        copy_text(path, sizeof path, input);
    }

    if (load_index(path)) {
        *index_built = 1;
        clear_last_search();
        printf("Unique terms: %d, postings: %d, tokens: %d.\n",
               index_term_count(), index_posting_count(), index_total_tokens());
    } else {
        *index_built = 0;
        printf("Could not load index.\n");
    }
}

// Display the main menu.
static void display_menu(void)
{
    printf("\n");
    printf("DOCUMENT SEARCH SYSTEM\n");
    printf("1. Load Document Collection\n");
    printf("2. Build Inverted Index\n");
    printf("3. Show Statistics\n");
    printf("4. Search Documents\n");
    printf("5. View Document\n");
    printf("6. Save Results / Report\n");
    printf("7. Save Index\n");
    printf("8. Load Index\n");
    printf("0. Exit\n");
}

// Program entry: menu loop, releasing all resources on exit.
int main(void)
{
    DocCollection *collection = NULL;
    int index_built = 0;
    int running = 1;
    char line[64];
    int choice;

    while (running) {
        display_menu();
        if (!prompt_line("Enter choice (0-8): ", line, sizeof line)) {
            break;
        }
        if (sscanf(line, "%d", &choice) != 1) {
            printf("Invalid input.\n");
            continue;
        }

        switch (choice) {
        case 1:
            load_collection(&collection, &index_built);
            break;

        case 2:
            if (collection == NULL) {
                printf("Load a collection first.\n");
                break;
            }
            {
                clock_t start = clock();
                int indexed = build_index(collection);
                clock_t end = clock();

                index_built = 1;
                clear_last_search();
                printf("Indexed %d/%d documents in %.3f ms.\n",
                       indexed, dc_count(collection),
                       1000.0 * (double)(end - start) / (double)CLOCKS_PER_SEC);
                printf("Unique terms: %d, postings: %d, tokens: %d.\n",
                       index_term_count(), index_posting_count(),
                       index_total_tokens());
            }
            break;

        case 3:
            print_statistics(collection, index_built);
            break;

        case 4:
            search_interactive(collection, index_built);
            break;

        case 5:
            view_document(collection);
            break;

        case 6:
            save_report(collection, index_built);
            break;

        case 7:
            save_index_interactive(index_built);
            break;

        case 8:
            load_index_interactive(collection, &index_built);
            break;

        case 0:
            printf("Exiting Document Search System.\n");
            running = 0;
            break;

        default:
            printf("Invalid choice. Enter 0-8.\n");
            break;
        }
    }

    free_index();
    dc_destroy(collection);
    clear_last_search();
    return 0;
}
