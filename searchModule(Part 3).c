#include <stdio.h>
#include <string.h>
#include <ctype.h>


//Data definition
#define MAX_INDEX 100
#define TOP_K 5

typedef struct {
    int docID;
    int score;
} SearchResult;

typedef struct {
    char term[20];
    int docID;
    int freq;
} IndexEntry;

IndexEntry myIndex[MAX_INDEX];
int totalEntries = 0;


//Data loading
void load_index() {
    FILE *fp = fopen("index.txt", "r");
    if (fp == NULL) {
        printf("Warning: index.txt not found.\n");
        return;
    }
    while (fscanf(fp, "%s %d %d", myIndex[totalEntries].term, &myIndex[totalEntries].docID, &myIndex[totalEntries].freq) == 3) {
        totalEntries++;
        if (totalEntries >= MAX_INDEX) break;
    }
    fclose(fp);
}



//String Processing and Scoring. 
void to_lowercase(char *str) {
    for (int i = 0; str[i] != '\0'; i++) {
        str[i] = tolower(str[i]);
    }
}

int perform_search(char *query, SearchResult results[]) {
    to_lowercase(query);
    int result_count = 0;
    
    char word[50];
    int word_idx = 0;
    for (int i = 0; ; i++) {
        if (query[i] == ' ' || query[i] == '-' || query[i] == '!' || 
            query[i] == '?' || query[i] == '\0' || query[i] == ',' || query[i] == '.') {
            if (word_idx > 0) {
                word[word_idx] = '\0';
                word_idx = 0;
                
                for (int j = 0; j < totalEntries; j++) {
                    if (strcmp(myIndex[j].term, word) == 0) {
                        
                        int found = 0;
                        for (int k = 0; k < result_count; k++) {
                            if (results[k].docID == myIndex[j].docID) {
                                results[k].score += myIndex[j].freq;
                                found = 1;
                                break;
                            }
                        }
                        if (!found) {
                            results[result_count].docID = myIndex[j].docID;
                            results[result_count].score = myIndex[j].freq;
                            result_count++;
                        }
                    }
                }
            }
            if (query[i] == '\0') break;
        } else {
            word[word_idx++] = query[i];
        }
    }
    return result_count;
}



//Sorting(Bubble Sort)
void sort_results(SearchResult results[], int count) {
    for (int i = 0; i < count - 1; i++) {
        for (int j = 0; j < count - i - 1; j++) {
            if (results[j].score < results[j+1].score || 
               (results[j].score == results[j+1].score && results[j].docID > results[j+1].docID)) {
                SearchResult temp = results[j];
                results[j] = results[j+1];
                results[j+1] = temp;
            }
        }
    }
}