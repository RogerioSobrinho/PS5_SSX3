/* Run only against a scratch destination. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
extern int disc_ready(const char *);
extern const char *disc_check_image(const char *);
extern const char *disc_install(const char *, const char *, int (*)(int));
static int last, cancel;
static int progress(int p)
{
    assert(p >= last && p <= 100);
    last = p;
    return !cancel || p < 1;
}
int main(int argc, char **argv)
{
    assert(argc == 4 && !disc_ready(argv[2]));
    assert(disc_check_image(argv[3]) && !disc_check_image(argv[1]));
    assert(disc_install(argv[3], argv[2], progress));
    assert(!disc_ready(argv[2]));
    cancel = 1;
    const char *err = disc_install(argv[1], argv[2], progress);
    assert(err && !strcmp(err, "Install cancelled") && !disc_ready(argv[2]));
    cancel = last = 0;
    err = disc_install(argv[1], argv[2], progress);
    if (err) fprintf(stderr, "%s\n", err);
    assert(!err && last == 100 && disc_ready(argv[2]));
    puts("Invalid image, cancellation, extraction and readiness passed.");
}
