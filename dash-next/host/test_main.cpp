#include <cstring>
#include "test.h"

int main(int argc, char** argv) {
    int run = 0;
    for (Test* t = Test::first; t; t = t->next) {
        if (argc > 1 && !strstr(t->name, argv[1])) continue;
        const int before = Test::failures;
        t->fn();
        run++;
        if (Test::failures != before) printf("FAILED %s\n", t->name);
    }
    printf("%d tests, %d failed checks\n", run, Test::failures);
    return Test::failures || !run;
}
