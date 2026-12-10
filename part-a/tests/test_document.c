/*
 * test_document.c -- A 模块的单元测试（对应分析文档 T1–T13）
 *
 * 用法：编译后直接运行，全部通过返回 0。
 * 测试数据在运行目录下临时生成，跑完自动删除。
 */
#include "document.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_pass = 0;
static int g_fail = 0;

static void check(const char *name, int cond, const char *detail) {
    printf("  [%s] %-38s %s\n", cond ? "PASS" : "FAIL", name, detail ? detail : "");
    if (cond) g_pass++;
    else      g_fail++;
}

/* ---------------- 收集 token 的回调 ---------------- */
typedef struct {
    int    n;
    char   all[4096];
    size_t alllen;
    char   last[256];
    int    lastlen;
} Collect;

static void collect_sink(void *ctx, const char *term, int len) {
    Collect *c = (Collect *)ctx;
    c->n++;
    if (c->alllen + (size_t)len + 1 < sizeof c->all) {
        memcpy(c->all + c->alllen, term, (size_t)len);
        c->alllen += (size_t)len;
        c->all[c->alllen++] = '|';
        c->all[c->alllen]   = '\0';
    }
    if (len > 0 && (size_t)len < sizeof c->last) {
        memcpy(c->last, term, (size_t)len);
        c->last[len] = '\0';
        c->lastlen   = len;
    }
}

static int write_file(const char *path, const char *content) {
    FILE *fp = fopen(path, "wb");
    if (fp == NULL) return 0;
    if (content[0] != '\0') fwrite(content, 1, strlen(content), fp);
    fclose(fp);
    return 1;
}

/* ---------------- 分词测试 ---------------- */
static void test_tokenizer(void) {
    Collect c;
    char    big[12000];

    printf("\n== 分词与归一化 ==\n");

    memset(&c, 0, sizeof c);
    tokenize_buffer("The quick brown fox. The QUICK dog!", strlen("The quick brown fox. The QUICK dog!"), collect_sink, &c);
    check("T1 普通文本 7 个 token", c.n == 7, c.all);
    check("T1 末词为 dog", strcmp(c.last, "dog") == 0, c.last);

    memset(&c, 0, sizeof c);
    tokenize_buffer("", 0, collect_sink, &c);
    check("T2 空缓冲 0 个 token", c.n == 0, "");

    memset(&c, 0, sizeof c);
    tokenize_buffer(" \t\r\n   \n", 8, collect_sink, &c);
    check("T3 纯空白 0 个 token", c.n == 0, "");

    memset(&c, 0, sizeof c);
    tokenize_buffer("!!! --- ??? ,,, ", 16, collect_sink, &c);
    check("T4 纯标点 0 个 token", c.n == 0, "");

    memset(&c, 0, sizeof c);
    tokenize_buffer("renewable-energy", strlen("renewable-energy"), collect_sink, &c);
    check("T10 连字符拆成 2 个词", c.n == 2 && strcmp(c.all, "renewable|energy|") == 0, c.all);

    memset(&c, 0, sizeof c);
    tokenize_buffer("Renewable RENEWABLE renewable", strlen("Renewable RENEWABLE renewable"), collect_sink, &c);
    check("T11 大小写归一 3 个同词", c.n == 3 && strcmp(c.all, "renewable|renewable|renewable|") == 0, c.all);

    memset(&c, 0, sizeof c);
    tokenize_buffer("in 2026 and 2027", strlen("in 2026 and 2027"), collect_sink, &c);
    check("T12 纯数字保留 4 个 token", c.n == 4, c.all);

    /* 超长词：10000 个 a，应截断为 TERM_MAX_LEN-1 = 63 */
    memset(big, 'a', sizeof big);
    memset(&c, 0, sizeof c);
    tokenize_buffer(big, 10000, collect_sink, &c);
    check("T6 超长词 1 个 token", c.n == 1, "");
    check("T6 截断到 63 字符", c.lastlen == TERM_MAX_LEN - 1, "");
}

/* ---------------- 跨块边界 + BOM ---------------- */
static void test_stream(void) {
    Collect c;
    FILE   *fp;
    char    pad[4201];
    int     rc;

    printf("\n== 文件流式读取 ==\n");

    /* 4090 个空格 + 12 字符长词：词正好跨过 4096 的块边界 */
    memset(pad, ' ', sizeof pad);
    memcpy(pad + 4090, "boundaryword", 12);
    pad[4200] = '\0';
    write_file("td_stream.txt", pad);   /* 注意：write_file 按 strlen，末尾有 '\0' 也无所谓 */

    fp = fopen("td_stream.txt", "rb");
    memset(&c, 0, sizeof c);
    rc = fp ? tokenize_file(fp, collect_sink, &c) : -1;
    if (fp) fclose(fp);
    check("T8 跨块长词不被拆开", rc == 1 && strcmp(c.last, "boundaryword") == 0, c.last);

    /* BOM + CRLF */
    write_file("td_bom.txt", "\xEF\xBB\xBFHello world\r\nrenewable energy\r\n");
    fp = fopen("td_bom.txt", "rb");
    memset(&c, 0, sizeof c);
    rc = fp ? tokenize_file(fp, collect_sink, &c) : -1;
    if (fp) fclose(fp);
    check("T9 BOM+CRLF 得 4 个干净词", rc == 4 && strcmp(c.all, "hello|world|renewable|energy|") == 0, c.all);

    /* 空文件 */
    write_file("td_empty.txt", "");
    fp = fopen("td_empty.txt", "rb");
    memset(&c, 0, sizeof c);
    rc = fp ? tokenize_file(fp, collect_sink, &c) : -1;
    if (fp) fclose(fp);
    check("T2b 空文件 0 个 token 且不报错", rc == 0, "");

    remove("td_stream.txt");
    remove("td_bom.txt");
    remove("td_empty.txt");
}

/* ---------------- normalize_word（给 C 用） ---------------- */
static void test_normalize(void) {
    char buf[TERM_MAX_LEN];
    int  n;

    printf("\n== 查询侧归一化 normalize_word ==\n");

    n = normalize_word("Renewable!", 10, buf, sizeof buf);
    check("T13 'Renewable!' -> 'renewable'", n == 9 && strcmp(buf, "renewable") == 0, buf);

    n = normalize_word("energy energy", 13, buf, sizeof buf);
    check("T13b 只取第一个词 'energy'", n == 6 && strcmp(buf, "energy") == 0, buf);

    n = normalize_word("---", 3, buf, sizeof buf);
    check("T13c 纯标点得空串", n == 0 && buf[0] == '\0', "");
}

/* ---------------- 文档集合 / 清单加载 ---------------- */
static void test_collection(void) {
    DocCollection  *dc;
    const Document *d;
    int             loaded;
    long            sum = 0;
    int             i;

    printf("\n== 文档加载与统计 ==\n");

    write_file("td_a.txt", "The quick brown fox. The QUICK dog!");   /* 7 词 */
    write_file("td_b.txt", "");                                      /* 空文件 */
    write_file("td_c.txt", "renewable-energy in 2026");              /* 4 词 */

    /* 清单故意乱序，还含注释、空行、一个不存在的文件 */
    write_file("td_manifest.txt",
               "td_b.txt\n"
               "# this is a comment\n"
               "\n"
               "td_missing.txt\n"
               "td_a.txt\n"
               "td_c.txt\n");

    dc = dc_create();
    check("T0 dc_create 返回非空", dc != NULL, "");
    if (dc == NULL) return;

    loaded = dc_load_manifest(dc, "td_manifest.txt", ".");
    printf("       (loaded=%d, failed=%d)\n", loaded, dc->failed_loads);

    check("T5 缺失文件不致命 loaded==3", loaded == 3, "");
    check("T5b failed_loads==1", dc->failed_loads == 1, "");
    check("T0b dc_count==3", dc_count(dc) == 3, "");

    d = dc_get(dc, 0);
    check("T7 id 按文件名排序(a 在 b 前)", d != NULL && strcmp(d->file_name, "td_a.txt") == 0,
          d ? d->file_name : "(null)");
    check("T1b 第 0 篇 7 词", d != NULL && d->total_terms == 7, "");

    d = dc_get(dc, 1);
    check("T3b 空文件登记为 0 词 0 字节",
          d != NULL && d->total_terms == 0 && d->byte_size == 0, "");

    d = dc_get(dc, 99);
    check("T14 越界 id 返回 NULL 不崩", d == NULL, "");

    for (i = 0; i < dc_count(dc); i++) sum += dc->docs[i].total_terms;
    check("T15 集合总词数 == 各篇之和", sum == dc_total_terms(dc), "");
    printf("       (total_terms=%ld)\n", dc_total_terms(dc));

    dc_destroy(dc);

    remove("td_a.txt");
    remove("td_b.txt");
    remove("td_c.txt");
    remove("td_manifest.txt");
}

int main(void) {
    printf("COMP1028 A 模块单元测试\n");
    printf("========================\n");

    test_tokenizer();
    test_stream();
    test_normalize();
    test_collection();

    printf("\n------------------------\n");
    printf("PASS %d / %d\n", g_pass, g_pass + g_fail);
    return g_fail == 0 ? 0 : 1;
}
