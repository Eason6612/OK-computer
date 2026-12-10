/*
 * document.c -- A 模块实现：文档加载 + 分词归一化 + 文档统计
 *
 * 设计要点（报告 §4 的素材）：
 *   - 字符分类集中在 is_term_char()，整个项目只有一处定义，
 *     改规则只改这里（文档侧与查询侧因此不可能不一致）。
 *   - 分词用单遍状态机 + 跨缓冲块 carry：4KB 一块读文件，
 *     一个长词被块边界切成两半时不会产生碎片 token。
 *   - 文档集合用动态数组 (realloc 倍增)：按 id 随机访问 O(1)，
 *     遍历时缓存友好；N 只有几百到几千，扩容成本可忽略。
 *   - 内存峰值是 O(单篇最大文件) 而不是 O(全语料)。
 */
#include "document.h"

#include <ctype.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>

#define DC_INIT_CAPACITY 16
#define READ_CHUNK       4096

/* =====================================================================
 * 1. 字符规则：全项目唯一定义处
 * ===================================================================== */
static int is_term_char(unsigned char c) {
    return isalpha(c) || isdigit(c);
}

/* =====================================================================
 * 2. 分词状态机
 * ===================================================================== */
typedef struct {
    char      word[TERM_MAX_LEN]; /* 当前正在累积的词 */
    int       len;                /* 已累积长度 */
    int       over;               /* 当前词是否已被截断 */
    long      tokens;             /* 已产出 token 数 */
    long      truncated;          /* 被截断的词数，统计用 */
    TokenSink sink;
    void     *ctx;
} Tokenizer;

static void tok_init(Tokenizer *t, TokenSink sink, void *ctx) {
    t->len       = 0;
    t->over      = 0;
    t->tokens    = 0;
    t->truncated = 0;
    t->sink      = sink;
    t->ctx       = ctx;
    t->word[0]   = '\0';
}

/* 把当前累积的词交给回调（空词不产出） */
static void tok_emit(Tokenizer *t) {
    if (t->len <= 0) {
        t->over = 0;
        return;
    }
    t->word[t->len] = '\0';
    if (t->sink != NULL) {
        t->sink(t->ctx, t->word, t->len);
    }
    t->tokens++;
    t->len  = 0;
    t->over = 0;
}

/* 喂入一段字节；状态跨调用保留，所以可以在块边界处断开 */
static void tok_feed(Tokenizer *t, const char *buf, size_t len) {
    size_t i;
    for (i = 0; i < len; i++) {
        unsigned char c = (unsigned char)buf[i];
        if (is_term_char(c)) {
            if (t->len < TERM_MAX_LEN - 1) {
                t->word[t->len++] = (char)tolower(c);
            } else if (!t->over) {
                t->over = 1;
                t->truncated++;
            }
        } else {
            tok_emit(t);   /* 分隔符：先收尾当前词 */
        }
    }
}

int tokenize_buffer(const char *buf, size_t len, TokenSink sink, void *ctx) {
    Tokenizer t;
    if (buf == NULL && len > 0) return -1;
    tok_init(&t, sink, ctx);
    tok_feed(&t, buf, len);
    tok_emit(&t);
    return (int)t.tokens;
}

int tokenize_file(FILE *fp, TokenSink sink, void *ctx) {
    Tokenizer t;
    char   buf[READ_CHUNK];
    size_t n;
    int    first = 1;

    if (fp == NULL) return -1;
    tok_init(&t, sink, ctx);

    while ((n = fread(buf, 1, sizeof buf, fp)) > 0) {
        const char *p = buf;
        if (first) {
            first = 0;
            /* 跳过 UTF-8 BOM */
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
    tok_emit(&t);   /* 文件结尾还有未收尾的词 */
    return (int)t.tokens;
}

int normalize_word(const char *src, int src_len, char *dst, int dst_size) {
    int i, n = 0;
    if (src == NULL || dst == NULL || dst_size <= 0) return 0;
    for (i = 0; i < src_len && n < dst_size - 1; i++) {
        unsigned char c = (unsigned char)src[i];
        if (!is_term_char(c)) break;   /* 只取第一个词 */
        dst[n++] = (char)tolower(c);
    }
    dst[n] = '\0';
    return n;
}

/* =====================================================================
 * 3. 文档集合
 * ===================================================================== */
DocCollection *dc_create(void) {
    DocCollection *dc = (DocCollection *)calloc(1, sizeof *dc);
    return dc;   /* docs = NULL, count = capacity = 0 */
}

void dc_destroy(DocCollection *dc) {
    if (dc == NULL) return;
    free(dc->docs);   /* Document 内部是定长数组，无需逐个释放 */
    free(dc);
}

static int dc_reserve(DocCollection *dc, int need) {
    Document *p;
    int       cap;
    if (need <= dc->capacity) return 1;
    cap = (dc->capacity > 0) ? dc->capacity * 2 : DC_INIT_CAPACITY;
    while (cap < need) cap *= 2;
    /* 注意：先存临时指针，失败时不能丢掉原数组 */
    p = (Document *)realloc(dc->docs, (size_t)cap * sizeof *p);
    if (p == NULL) return 0;
    dc->docs     = p;
    dc->capacity = cap;
    return 1;
}

const Document *dc_get(const DocCollection *dc, int doc_id) {
    if (dc == NULL || doc_id < 0 || doc_id >= dc->count) return NULL;
    return &dc->docs[doc_id];
}

int dc_count(const DocCollection *dc) { return dc ? dc->count : 0; }

long dc_total_terms(const DocCollection *dc) { return dc ? dc->total_terms : 0; }

/* 取路径最后一段 */
static const char *base_name(const char *path) {
    const char *base = path;
    const char *p;
    for (p = path; *p != '\0'; p++) {
        if (*p == '/' || *p == '\\') base = p + 1;
    }
    return base;
}

/* 用 fseek/ftell 求文件大小，并把读写位置复位到开头 */
static long file_size(FILE *fp) {
    long size;
    if (fseek(fp, 0, SEEK_END) != 0) return -1;
    size = ftell(fp);
    if (size < 0) return -1;
    if (fseek(fp, 0, SEEK_SET) != 0) return -1;
    return size;
}

typedef struct { long n; } CountCtx;

static void count_sink(void *ctx, const char *term, int len) {
    CountCtx *c = (CountCtx *)ctx;
    (void)term;
    (void)len;
    c->n++;
}

/* 读入一篇文档并登记；成功返回 1，任何失败返回 0（不崩） */
static int dc_add_doc(DocCollection *dc, const char *name, const char *base_dir) {
    char      path[DOC_MAX_PATH];
    FILE     *fp;
    long      size;
    CountCtx  cc;
    Document *d;

    if (base_dir != NULL && base_dir[0] != '\0') {
        snprintf(path, sizeof path, "%s/%s", base_dir, name);
    } else {
        snprintf(path, sizeof path, "%s", name);
    }

    fp = fopen(path, "rb");
    if (fp == NULL) return 0;                 /* 缺失 / 不可读 */

    size = file_size(fp);
    if (size < 0) {                            /* 不可 seek（如管道），就当 0 */
        size = 0;
    }

    cc.n = 0;
    if (tokenize_file(fp, count_sink, &cc) < 0) {   /* 读错误 */
        fclose(fp);
        return 0;
    }
    if (fclose(fp) != 0) return 0;

    if (!dc_reserve(dc, dc->count + 1)) return 0;

    d = &dc->docs[dc->count];
    d->id          = dc->count;
    d->byte_size   = size;
    d->total_terms = cc.n;
    {
        /* 文件名可能比缓冲长（深层路径），显式截断，避免 -Wformat-truncation */
        const char *base = base_name(path);
        size_t      n    = strlen(base);
        if (n >= sizeof d->file_name) n = sizeof d->file_name - 1;
        memcpy(d->file_name, base, n);
        d->file_name[n] = '\0';
    }
    snprintf(d->file_path, sizeof d->file_path, "%s", path);

    dc->count++;
    dc->total_terms += cc.n;
    return 1;
}

static int cmp_name(const void *a, const void *b) {
    return strcmp(*(const char *const *)a, *(const char *const *)b);
}

/* 去掉行尾 \r \n 与首尾空白 */
static char *trim(char *s) {
    char  *p = s;
    size_t len;
    while (*p == ' ' || *p == '\t') p++;
    len = strlen(p);
    while (len > 0 && (p[len - 1] == '\n' || p[len - 1] == '\r' ||
                       p[len - 1] == ' '  || p[len - 1] == '\t')) {
        p[--len] = '\0';
    }
    return p;
}

int dc_load_manifest(DocCollection *dc, const char *manifest_path, const char *base_dir) {
    FILE  *fp;
    char   line[DOC_MAX_PATH];
    char **names = NULL;
    int    n = 0, cap = 0, i, loaded = 0;

    if (dc == NULL || manifest_path == NULL) return -1;

    fp = fopen(manifest_path, "r");
    if (fp == NULL) return -2;

    while (fgets(line, sizeof line, fp) != NULL) {
        char *name = trim(line);
        if (name[0] == '\0' || name[0] == '#') continue;

        if (n == cap) {
            int    nc  = (cap > 0) ? cap * 2 : 32;
            char **tmp = (char **)realloc(names, (size_t)nc * sizeof *tmp);
            if (tmp == NULL) break;
            names = tmp;
            cap   = nc;
        }
        names[n] = (char *)malloc(strlen(name) + 1);
        if (names[n] == NULL) break;
        strcpy(names[n], name);
        n++;
    }
    fclose(fp);

    /* 排序后再分配 id：保证同一份清单每次运行 id 完全一致 */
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
