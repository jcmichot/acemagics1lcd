#include "config.h"
#include <ctype.h>
#include <err.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

/* The same validation applies to the file and command line. */
static int positive(const char *text, int maximum)
{
    char *end;
    errno = 0;
    long n = strtol(text, &end, 10);
    if (errno || *end || n < 1 || n > maximum)
        return -1;
    return (int)n;
}
int option_set(struct options *out, const char *key, const char *value)
{
    if (!*value)
        return -1;
    if (!strcmp(key, "modes"))
        return set_modes(&out->rotation, value);
    if (!strcmp(key, "rotation") || !strcmp(key, "interval")) {
        int refresh = !strcmp(key, "interval");
        int n = positive(value, refresh ? 60 : INT_MAX);
        if (n < 0)
            return -1;
        if (refresh)
            out->interval = n;
        else
            out->rotation.duration = n;
    } else if (!strcmp(key, "interface")) {
        if (strlen(value) >= sizeof out->nic || strpbrk(value, " \t\r\n"))
            return -1;
        strcpy(out->nic, !strcmp(value, "auto") ? "" : value);
    } else if (!strcmp(key, "reverse") || !strcmp(key, "beastie")) {
        int *flag = !strcmp(key, "reverse") ? &out->reverse : &out->beastie;
        if (!strcasecmp(value, "yes"))
            *flag = 1;
        else if (!strcasecmp(value, "no"))
            *flag = 0;
        else
            return -1;
    } else
        return -1;
    return 0;
}
static char *trim(char *s)
{
    while (isspace((unsigned char)*s))
        s++;
    char *end = s + strlen(s);
    while (end > s && isspace((unsigned char)end[-1]))
        *--end = 0;
    return s;
}
/* Treat configuration as data. No shell expansion or command execution. */
int config_load(struct options *out, const char *path, int required)
{
    FILE *f = fopen(path, "r");
    if (!f) {
        if (!required && errno == ENOENT)
            return 0;
        warn("%s", path);
        return -1;
    }
    char *line = NULL;
    size_t cap = 0;
    unsigned number = 0;
    ssize_t len;
    int rc = -1;
    while ((len = getline(&line, &cap, f)) >= 0) {
        number++;
        if (memchr(line, 0, (size_t)len))
            goto invalid;
        line[strcspn(line, "#")] = 0;
        char *key = trim(line);
        if (!*key)
            continue;
        char *eq = strchr(key, '=');
        if (!eq)
            goto invalid;
        *eq = 0;
        key = trim(key);
        char *val = trim(eq + 1);
        size_t n = strlen(val);
        if (n >= 2 && (val[0] == '"' || val[0] == '\'') && val[n - 1] == val[0]) {
            val[n - 1] = 0;
            val++;
        }
        if (option_set(out, key, val))
            goto invalid;
    }
    if (ferror(f) || !feof(f))
        warn("%s", path);
    else
        rc = 0;
    goto done;
invalid:
    warnx("%s:%u: invalid setting (expected modes, rotation, interval, interface, reverse or "
          "beastie)",
          path, number);
done:
    free(line);
    fclose(f);
    return rc;
}
void config_print(const struct options *o)
{
    printf("modes=");
    for (unsigned i = 0; i < o->rotation.count; i++)
        printf("%s%s", i ? "," : "", modes[o->rotation.order[i]]);
    printf("\nrotation=%u\ninterval=%d\ninterface=%s\nreverse=%s\n", o->rotation.duration,
           o->interval, o->nic[0] ? o->nic : "auto", o->reverse ? "yes" : "no");
    printf("beastie=%s\n", o->beastie ? "yes" : "no");
}
