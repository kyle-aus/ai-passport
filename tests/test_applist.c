// Host test for main/applist.c: cc -Imain tests/test_applist.c main/applist.c
#include <stdio.h>
#include <string.h>
#include "applist.h"

static int failures;

#define CHECK(cond) do { if (!(cond)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); failures++; } } while (0)

static bool look(const char *buf, size_t len, const char *label, char *out, size_t n)
{
    strcpy(out, "untouched");
    return applist_lookup(buf, len, label, out, n);
}

int main(void)
{
    char name[32];
    const char list[] =
        "# AI Passport menu\n"
        "ota_0 dino-hop Dino Hop\n"
        "ota_1 pixel-aquarium Pixel Aquarium  \r\n"
        "ota_10 big-one Not Slot One\n";

    CHECK(look(list, sizeof list - 1, "ota_0", name, sizeof name) && strcmp(name, "Dino Hop") == 0);
    CHECK(look(list, sizeof list - 1, "ota_1", name, sizeof name) && strcmp(name, "Pixel Aquarium") == 0);
    CHECK(look(list, sizeof list - 1, "ota_10", name, sizeof name) && strcmp(name, "Not Slot One") == 0);
    CHECK(!look(list, sizeof list - 1, "ota_2", name, sizeof name) && strcmp(name, "untouched") == 0);
    CHECK(!look(list, sizeof list - 1, "ota", name, sizeof name));

    // erased flash ends the list, as does running out of buffer
    char flash[64];
    memset(flash, 0xFF, sizeof flash);
    memcpy(flash, "ota_0 a A\n", 10);
    CHECK(look(flash, sizeof flash, "ota_0", name, sizeof name) && strcmp(name, "A") == 0);
    CHECK(!look(flash, sizeof flash, "ota_1", name, sizeof name));
    memset(flash, 0xFF, sizeof flash);
    CHECK(!look(flash, sizeof flash, "ota_0", name, sizeof name));
    CHECK(look("ota_3 x Last line", 17, "ota_3", name, sizeof name) && strcmp(name, "Last line") == 0);
    CHECK(!look("ota_3 x Last line", 7, "ota_3", name, sizeof name));

    // missing name or id, comments, long names
    CHECK(!look("ota_0 only-id\n", 14, "ota_0", name, sizeof name));
    CHECK(!look("ota_0\n", 6, "ota_0", name, sizeof name));
    CHECK(!look("#ota_0 x Hidden\n", 16, "ota_0", name, sizeof name));
    char small[6];
    CHECK(look(list, sizeof list - 1, "ota_1", small, sizeof small) && strcmp(small, "Pixel") == 0);

    CHECK(applist_pretty_project("dino-hop", name, sizeof name) && strcmp(name, "DINO HOP") == 0);
    CHECK(applist_pretty_project("space_dodge", name, sizeof name) && strcmp(name, "SPACE DODGE") == 0);
    CHECK(!applist_pretty_project("FoloToy-AI-Passport", name, sizeof name));
    CHECK(!applist_pretty_project("", name, sizeof name));

    if (failures) return 1;
    printf("test_applist: all passed\n");
    return 0;
}
