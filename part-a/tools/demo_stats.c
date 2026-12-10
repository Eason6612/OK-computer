/*
 * demo_stats.c -- A 模块的最小演示程序
 * 用法：demo_stats <清单文件> <语料目录>
 * 作用：加载语料并打印每篇文档的统计，用于自测和截图取证。
 */
#include "document.h"

#include <stdio.h>

int main(int argc, char **argv) {
    DocCollection *dc;
    int            loaded, i;

    if (argc < 3) {
        printf("usage: %s <manifest.txt> <corpus_dir>\n", argv[0]);
        return 2;
    }

    dc = dc_create();
    if (dc == NULL) {
        printf("out of memory\n");
        return 1;
    }

    loaded = dc_load_manifest(dc, argv[1], argv[2]);
    if (loaded < 0) {
        printf("cannot open manifest: %s\n", argv[1]);
        dc_destroy(dc);
        return 1;
    }

    printf("\n%-4s %-28s %10s %10s\n", "ID", "FILE", "BYTES", "TERMS");
    printf("--------------------------------------------------------\n");
    for (i = 0; i < dc_count(dc); i++) {
        const Document *d = dc_get(dc, i);
        printf("%-4d %-28s %10ld %10ld\n", d->id, d->file_name, d->byte_size, d->total_terms);
    }
    printf("--------------------------------------------------------\n");
    printf("loaded %d document(s), failed %d, total terms %ld\n",
           dc_count(dc), dc->failed_loads, dc_total_terms(dc));

    dc_destroy(dc);
    return 0;
}
