/*
 * document.h -- A 模块（文档与文本处理）的公共接口
 *
 * 契约规则：
 *   1. 谁 malloc 谁 free。dc_* 返回的结构由 dc_destroy 释放。
 *   2. TokenSink 回调里的 term 指针只在本次调用期间有效，
 *      调用方若要长期保存，必须自己复制（见 doc_strdup 示例）。
 *   3. 归一化规则只在本模块实现一次，C 模块处理查询时必须调用
 *      normalize_word()，不得复制规则。
 */
#ifndef DOCUMENT_H
#define DOCUMENT_H

#include <stddef.h>
#include <stdio.h>

#define DOC_MAX_NAME    260   /* 文件名缓冲 */
#define DOC_MAX_PATH    512   /* 完整路径缓冲 */
#define TERM_MAX_LEN     64   /* 归一化后单词最大长度(含'\0')，超长截断 */

typedef struct {
    int  id;                       /* 0..n-1，按文件名排序后顺序分配 */
    char file_name[DOC_MAX_NAME];  /* 仅文件名，用于结果展示 */
    char file_path[DOC_MAX_PATH];  /* 相对路径，用于"查看文档" */
    long byte_size;                /* 文件字节数；0 表示空文件 */
    long total_terms;              /* 归一化后 token 总数（不去重） */
} Document;

typedef struct {
    Document *docs;         /* 动态数组 */
    int       count;        /* 已加载文档数 */
    int       capacity;     /* 已分配容量 */
    long      total_terms;  /* 全集合 token 总数 */
    int       failed_loads; /* 读取失败的文档数 */
} DocCollection;

/* ---- 生命周期 ---- */
DocCollection *dc_create(void);
void           dc_destroy(DocCollection *dc);

/* ---- 加载 ----
 * 清单文件每行一个文件名；空行与 '#' 开头为注释。
 * 文件名先排序再分配 id，保证两次运行结果完全一致。
 * 返回成功加载的文档数；-1 参数错误；-2 清单打不开。
 */
int dc_load_manifest(DocCollection *dc, const char *manifest_path, const char *base_dir);

/* ---- 访问 ---- */
const Document *dc_get(const DocCollection *dc, int doc_id);
int             dc_count(const DocCollection *dc);
long            dc_total_terms(const DocCollection *dc);

/* ---- 文本处理（B 与 C 共用）---- */

/* 每产出一个归一化 token 调用一次；term 以 '\0' 结尾 */
typedef void (*TokenSink)(void *ctx, const char *term, int len);

/* 对内存缓冲分词，返回 token 数 */
int tokenize_buffer(const char *buf, size_t len, TokenSink sink, void *ctx);

/* 对已打开的文件流式分词，返回 token 数；-1 表示读错误。
 * 文件指针从哪里开始就从哪里读，读完停在 EOF。 */
int tokenize_file(FILE *fp, TokenSink sink, void *ctx);

/* 把 src 的第一个词归一化写入 dst，返回写入长度。供 C 处理查询用。 */
int normalize_word(const char *src, int src_len, char *dst, int dst_size);

#endif /* DOCUMENT_H */
