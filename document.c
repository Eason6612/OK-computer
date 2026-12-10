#include <ctype.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DOC_MAX_NAME  260
#define DOC_MAX_PATH  512
#define TERM_MAX_LEN   64
#define READ_CHUNK   4096
#define INIT_CAPACITY  16

typedef struct {
    int  id;
    char file_name[DOC_MAX_NAME];
    char file_path[DOC_MAX_PATH];
    long byte_size;
    long total_terms;
} Document;

typedef struct {
    Document *docs;
    int       count;
    int       capacity;
    long      total_terms;
    int       failed_loads;
} DocCollection;

typedef void (*TokenSink)(void *ctx, const char *term, int len);

typedef struct {
    char      word[TERM_MAX_LEN];
    int       len;
    int       truncated;
    long      tokens;
    TokenSink sink;
    void     *ctx;
} Tokenizer;

static int is_term_char(unsigned char c)
{
    return isalpha(c) || isdigit(c);
}

static void tok_init(Tokenizer *t, TokenSink sink, void *ctx)
{
    t->len       = 0;
    t->truncated = 0;
    t->tokens    = 0;
    t->sink      = sink;
    t->ctx       = ctx;
    t->word[0]   = '\0';
}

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
    t->len       = 0;
    t->truncated = 0;
}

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

int tokenize_file(FILE *fp, TokenSink sink, void *ctx)
{
    Tokenizer t;
    char      buf[READ_CHUNK];
    size_t    n;
    int       first = 1;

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

DocCollection *dc_create(void)
{
    return (DocCollection *)calloc(1, sizeof(DocCollection));
}

void dc_destroy(DocCollection *dc)
{
    if (dc == NULL) {
        return;
    }
    free(dc->docs);
    free(dc);
}

static int dc_reserve(DocCollection *dc, int need)
{
    Document *p;
    int       cap;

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
    dc->docs     = p;
    dc->capacity = cap;
    return 1;
}

const Document *dc_get(const DocCollection *dc, int doc_id)
{
    if (dc == NULL || doc_id < 0 || doc_id >= dc->count) {
        return NULL;
    }
    return &dc->docs[doc_id];
}

int dc_count(const DocCollection *dc)
{
    return (dc != NULL) ? dc->count : 0;
}

long dc_total_terms(const DocCollection *dc)
{
    return (dc != NULL) ? dc->total_terms : 0;
}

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

static void count_sink(void *ctx, const char *term, int len)
{
    CountCtx *c = (CountCtx *)ctx;

    (void)term;
    (void)len;
    c->n++;
}

static int dc_add_doc(DocCollection *dc, const char *name, const char *base_dir)
{
    char      path[DOC_MAX_PATH];
    FILE     *fp;
    long      size;
    CountCtx  cc;
    Document *d;
    const char *base;
    size_t    len;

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
    d->id          = dc->count;
    d->byte_size   = size;
    d->total_terms = cc.n;

    base = base_name(path);
    len  = strlen(base);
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

static int cmp_name(const void *a, const void *b)
{
    return strcmp(*(const char *const *)a, *(const char *const *)b);
}

static char *trim(char *s)
{
    char  *p = s;
    size_t len;

    while (*p == ' ' || *p == '\t') {
        p++;
    }
    len = strlen(p);
    while (len > 0 && (p[len - 1] == '\n' || p[len - 1] == '\r' ||
                       p[len - 1] == ' '  || p[len - 1] == '\t')) {
        p[--len] = '\0';
    }
    return p;
}

int dc_load_manifest(DocCollection *dc, const char *manifest_path, const char *base_dir)
{
    FILE  *fp;
    char   line[DOC_MAX_PATH];
    char **names = NULL;
    int    n = 0;
    int    cap = 0;
    int    i;
    int    loaded = 0;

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
            int    next = (cap > 0) ? cap * 2 : 32;
            char **tmp  = (char **)realloc(names, (size_t)next * sizeof *tmp);
            if (tmp == NULL) {
                break;
            }
            names = tmp;
            cap   = next;
        }
        names[n] = (char *)malloc(strlen(name) + 1);
        if (names[n] == NULL) {
            break;
        }
        strcpy(names[n], name);
        n++;
    }
    fclose(fp);

    qsort(names, (size_t)n, sizeof *names, cmp_name);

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

int main(int argc, char **argv)
{
    DocCollection *dc;
    int            i;

    if (argc < 3) {
        printf("usage: %s <manifest.txt> <corpus_dir>\n", argv[0]);
        return 2;
    }

    dc = dc_create();
    if (dc == NULL) {
        printf("out of memory\n");
        return 1;
    }

    if (dc_load_manifest(dc, argv[1], argv[2]) < 0) {
        printf("cannot open manifest: %s\n", argv[1]);
        dc_destroy(dc);
        return 1;
    }

    printf("%-4s %-26s %8s %8s\n", "ID", "FILE", "BYTES", "TERMS");
    printf("------------------------------------------------\n");
    for (i = 0; i < dc_count(dc); i++) {
        const Document *d = dc_get(dc, i);
        printf("%-4d %-26s %8ld %8ld\n", d->id, d->file_name, d->byte_size, d->total_terms);
    }
    printf("------------------------------------------------\n");
    printf("loaded %d document(s), failed %d, total terms %ld\n",
           dc_count(dc), dc->failed_loads, dc_total_terms(dc));

    dc_destroy(dc);
    return 0;
}
