#ifndef S1LCD_CONFIG_H
#define S1LCD_CONFIG_H
#include "panel.h"
#ifndef CONFIG_PATH
#define CONFIG_PATH "/usr/local/etc/s1lcd.conf"
#endif

struct options {
    struct rotation rotation;
    int interval, reverse, beastie;
    char nic[16];
};
#define DEFAULT_OPTIONS {.rotation = DEFAULT_ROTATION, .interval = 2, .beastie = 1}
int option_set(struct options *, const char *, const char *);
int config_load(struct options *, const char *, int);
void config_print(const struct options *);
#endif
