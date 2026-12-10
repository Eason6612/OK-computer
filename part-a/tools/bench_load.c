/*
 * bench_load.c -- A 模块的规模与性能测量
 * 用法：bench_load <manifest.txt> <corpus_dir>
 * 输出加载+分词耗时、吞吐、元数据占用，用于报告 §5 的基准表。
 */
#include "document.h"

#include <stdio.h>
#include <time.h>

int main(int argc, char **argv) {
    DocCollection *dc;
    clock_t        t0, t1;
    double         ms;
    long           terms;
    int            loaded;

    if (argc < 3) {
        printf("usage: %s <manifest.txt> <corpus_dir>\n", argv[0]);
        return 2;
    }

    t0 = clock();
    dc = dc_create();
    loaded = dc_load_manifest(dc, argv[1], argv[2]);
    t1 = clock();

    if (dc == NULL || loaded < 0) {
        printf("cannot load corpus\n");
        dc_destroy(dc);
        return 1;
    }

    ms    = (double)(t1 - t0) * 1000.0 / (double)CLOCKS_PER_SEC;
    terms = dc_total_terms(dc);

    printf("documents       : %d\n", dc_count(dc));
    printf("failed loads    : %d\n", dc->failed_loads);
    printf("total terms     : %ld\n", terms);
    printf("load+tokenize   : %.1f ms\n", ms);
    printf("throughput      : %.0f terms/sec\n",
           (ms > 0.0) ? (double)terms / (ms / 1000.0) : 0.0);
    printf("metadata bytes  : %ld  (%lu bytes/doc)\n",
           (long)dc_count(dc) * (long)sizeof(Document), (unsigned long)sizeof(Document));

    dc_destroy(dc);
    return 0;
}
