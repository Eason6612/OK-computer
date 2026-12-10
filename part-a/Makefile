# Part A — document loading and text processing
# Usage: make test | make demo | make bench | make clean

CC     = gcc
CFLAGS = -std=c11 -Wall -Wextra -O2 -Isrc
BUILD  = build

all: $(BUILD)/test_document $(BUILD)/demo_stats $(BUILD)/bench_load

$(BUILD):
	mkdir -p $(BUILD)

$(BUILD)/test_document: src/document.c tests/test_document.c src/document.h | $(BUILD)
	$(CC) $(CFLAGS) src/document.c tests/test_document.c -o $@

$(BUILD)/demo_stats: src/document.c tools/demo_stats.c src/document.h | $(BUILD)
	$(CC) $(CFLAGS) src/document.c tools/demo_stats.c -o $@

$(BUILD)/bench_load: src/document.c tools/bench_load.c src/document.h | $(BUILD)
	$(CC) $(CFLAGS) src/document.c tools/bench_load.c -o $@

test: $(BUILD)/test_document
	./$(BUILD)/test_document

demo: $(BUILD)/demo_stats
	./$(BUILD)/demo_stats data/corpus_manifest.txt data/corpus

bench: $(BUILD)/bench_load
	./$(BUILD)/bench_load data/corpus_manifest.txt data/corpus

clean:
	rm -rf $(BUILD)

.PHONY: all test demo bench clean
