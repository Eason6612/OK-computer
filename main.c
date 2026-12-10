#include <stdio.h>

#define MAX_RESULTS 5

void displayMenu(void);
void displaySearchResults(int documentIDs[],
                          float scores[],
                          int count);

int main(void)
{
    int choice = -1;
    int sampleDocumentIDs[MAX_RESULTS] = {12, 7, 24, 0, 0};
    float sampleScores[MAX_RESULTS] = {8.0f, 6.5f, 4.0f, 0.0f, 0.0f};

    do
    {
        displayMenu();

        printf("Enter your choice (0-6): ");

        if (scanf("%d  ", &choice) != 1)
        {
            printf("Invalid input. Please enter a whole number.\n");
            printf("The program will close safely.\n");
            break;
        }

        if (choice < 0 || choice > 6)
        {
            printf("Invalid choice. Please enter a number from 0 to 6.\n");
        }
        else
        {
            switch (choice)
            {
                case 1:
                    printf("Load Collection: waiting for Member A's function.\n");
                    break;

                case 2:
                    printf("Build Index: waiting for Member B's function.\n");
                    break;

                case 3:
                    printf("Statistics: waiting for statistics from Members A and B.\n");
                    break;

                case 4:
                    printf("Search Results Display Test (sample data only)\n");
                    displaySearchResults(sampleDocumentIDs, sampleScores, 3);
                    break;

                case 5:
                    printf("View Document: waiting for Member A's function.\n");
                    break;

                case 6:
                    printf("Report export will be connected after the file interface is agreed.\n");
                    break;

                case 0:
                    printf("Exiting Document Search System. Goodbye!\n");
                    break;
            }
        }

    } while (choice != 0);

    return 0;
}


void displayMenu(void)
{
    printf("\n");
    printf("DOCUMENT SEARCH SYSTEM\n");
    printf("1. Load Document Collection\n");
    printf("2. Build Inverted Index\n");
    printf("3. Show Statistics\n");
    printf("4. Search Documents\n");
    printf("5. View Document\n");
    printf("6. Save Results / Report\n");
    printf("0. Exit\n");
}


void displaySearchResults(int documentIDs[],
                          float scores[],
                          int count)
{
    int i;
    int *idPtr = documentIDs;
    float *scorePtr = scores;

    if (count <= 0)
    {
        printf("No matching documents found.\n");
        return;
    }

    if (count > MAX_RESULTS)
    {
        count = MAX_RESULTS;
    }

    printf("\n%-10s %-10s\n", "Document ID", "Score");
    printf("----------------------\n");

    for (i = 0; i < count; i++)
    {
        printf("%-10d %-10.2f\n", *(idPtr + i), *(scorePtr + i));
    }
}
