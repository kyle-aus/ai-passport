// applist.h - the names shown in the menu, kept in the "applist" partition.
//
// The passport tool writes one line per installed app:
//     ota_1 pixel-aquarium Pixel Aquarium
// i.e. slot label, app id, display name (the rest of the line). Lines starting
// with '#' are comments. Erased flash (0xFF) or a NUL ends the list. Pure C so
// the parser is unit-tested on the host (tests/test_applist.c).
#pragma once

#include <stdbool.h>
#include <stddef.h>

// Copies the display name for slot `label` into name (always NUL-terminated,
// cut to fit). Returns false, leaving name untouched, if the slot has no entry.
bool applist_lookup(const char *buf, size_t len, const char *label, char *name, size_t name_len);

// Fallback when a slot has no entry: an app's project name made readable,
// "dino-hop" -> "DINO HOP". Returns false for the template's default name,
// which says nothing about the app.
bool applist_pretty_project(const char *project, char *name, size_t name_len);
