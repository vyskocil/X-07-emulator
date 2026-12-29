// See sd_port.h. The X-07 gives a name, never a path: it is compared with the names found in the
// folder. A new file is only made of letters that cannot lead out of the folder, see goodName().
//
// SPDX-License-Identifier: GPL-3.0-or-later
#include "sd_port.h"
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define LETTERS 26                  // of a name in the list
#define RECORD (LETTERS + 2)        // ... with its size after them
#define PATH_SIZE 1024
#define MOST 32768                  // bytes written: more than the memory of an X-07
#define DRAFT ".x720sd.tmp"         // what is written before it takes its name
enum { NAME = 1, SAVE = 2, OPEN = 3, CLOSE = 4, LIST = 5, KEEP = 6 };
enum { GOOD = 0, NO_FILE = 1, NO_CARD = 2, READ_ERROR = 3, BAD_NAME = 4, FULL = 5 };

static char Folder[PATH_SIZE];
static uint8_t Wanted[LETTERS];     // zeros after the last letter
static int WantedLength;
static uint8_t *Bytes;              // what is read at port 9Dh
static size_t Size, At;
static uint8_t Result;
static int Writing;                 // Bytes is what is written at port 9Dh
static char Target[PATH_SIZE + 512];

static uint8_t upper(uint8_t c) {
    return c >= 'a' && c <= 'z' ? c - 32 : c;
}

// The name without .cas, in the characters of the X-07, cut or filled with zeros: 0 if it is not
// a .cas file, or a hidden one
static int shownName(const char *file, uint8_t *shown) {
    const uint8_t *c = (const uint8_t *)file, *end;
    size_t length = strlen(file);
    int n = 0;
    if (length < 5 || file[0] == '.' || file[length - 4] != '.' || upper(file[length - 3]) != 'C' ||
        upper(file[length - 2]) != 'A' || upper(file[length - 1]) != 'S') {
        return 0;
    }
    memset(shown, 0, LETTERS);
    for (end = c + length - 4; c < end && n < LETTERS; n++) {
        uint8_t letter = '?';
        if (*c >= 0x20 && *c < 0x7F) {
            letter = *c++;
            // macOS writes an accent after its letter
            if (c + 1 < end && c[0] == 0xCC && (c[1] & 0xC0) == 0x80) {
                letter = letter == 'e' && c[1] == 0x81 ? 0x9C : letter == 'e' && c[1] == 0x80 ? 0x9A
                       : letter == 'c' && c[1] == 0xA7 ? 0xE5 : '?';
                c += 2;
            }
        } else {
            if (c + 1 < end && c[0] == 0xC3) {
                letter = c[1] == 0xA9 ? 0x9C : c[1] == 0xA8 ? 0x9A : c[1] == 0xA7 ? 0xE5 : '?';
            }
            do {
                c++;
            } while (c < end && (*c & 0xC0) == 0x80);
        }
        shown[n] = letter;
    }
    return 1;
}

static int byName(const void *a, const void *b) {
    return memcmp(a, b, RECORD);
}

// Reads the folder: the list of its files, or, with "path", the path of the one that is wanted
static int readFolder(char *path) {
    DIR *folder = Folder[0] ? opendir(Folder) : NULL;
    struct dirent *entry;
    if (!folder) {
        Result = Folder[0] ? NO_FILE : NO_CARD;
        return 0;
    }
    while ((entry = readdir(folder))) {
        uint8_t shown[RECORD];
        char full[PATH_SIZE + 512];
        struct stat info;
        if (!shownName(entry->d_name, shown)) {
            continue;
        }
        snprintf(full, sizeof(full), "%s/%s", Folder, entry->d_name);
        if (stat(full, &info) || !S_ISREG(info.st_mode) || info.st_size < 1 || info.st_size > 0xFFFF) {
            continue;
        }
        if (path) {
            int i = 0;
            while (i < LETTERS && upper(shown[i]) == upper(Wanted[i])) {
                i++;
            }
            if (i == LETTERS) {
                strcpy(path, full);
                closedir(folder);
                return 1;
            }
        } else {
            uint8_t *more = realloc(Bytes, Size + RECORD);
            if (!more) {
                break;
            }
            Bytes = more;
            shown[LETTERS] = info.st_size & 0xFF;
            shown[LETTERS + 1] = (info.st_size >> 8) & 0xFF;
            memcpy(Bytes + Size, shown, RECORD);
            Size += RECORD;
        }
    }
    closedir(folder);
    if (path) {
        Result = NO_FILE;
    } else if (Size) {
        qsort(Bytes, Size / RECORD, RECORD, byName);
    }
    return 0;
}

static void openWanted(void) {
    char path[PATH_SIZE + 512];
    FILE *file;
    if (!readFolder(path)) {
        return;
    }
    file = fopen(path, "rb");
    Bytes = file ? malloc(0xFFFF) : NULL;
    if (Bytes) {
        Size = fread(Bytes, 1, 0xFFFF, file);
    }
    if (!Bytes || !Size || ferror(file)) {
        Size = 0;
        Result = READ_ERROR;
    }
    if (file) {
        fclose(file);
    }
}

// The same letters as src/save/save.mc
static int goodName(void) {
    int i;
    for (i = 0; i < WantedLength; i++) {
        uint8_t c = Wanted[i];
        if (c < 0x20 || strchr("\"*/:<>?\\|", c) || (c >= 0x7F && c != 0x9C && c != 0x9A && c != 0xE5)) {
            return 0;
        }
    }
    return WantedLength && Wanted[0] != '.' && Wanted[0] != ' ';
}

// The file to write: the one that has this name, or a new one
static void openTarget(void) {
    DIR *folder = Folder[0] ? opendir(Folder) : NULL;
    struct dirent *entry;
    char *end;
    int i;
    if (!goodName()) {
        Result = BAD_NAME;
    } else if (!folder) {
        Result = Folder[0] ? NO_FILE : NO_CARD;
    }
    Target[0] = 0;
    while (Result == GOOD && !Target[0] && (entry = readdir(folder))) {
        uint8_t shown[RECORD];
        struct stat info;
        if (!shownName(entry->d_name, shown)) {
            continue;
        }
        for (i = 0; i < LETTERS && upper(shown[i]) == upper(Wanted[i]); i++) {
        }
        if (i == LETTERS) {
            snprintf(Target, sizeof(Target), "%s/%s", Folder, entry->d_name);
            // nothing that LOAD would not show for its kind or its size, nothing locked
            if (stat(Target, &info) || !S_ISREG(info.st_mode) || info.st_size > 0xFFFF || access(Target, W_OK)) {
                Result = BAD_NAME;
            }
        }
    }
    if (folder) {
        closedir(folder);
    }
    if (Result == GOOD && !Target[0]) {
        end = Target + snprintf(Target, PATH_SIZE + 1, "%s/", Folder);
        for (i = 0; i < WantedLength; i++) {
            uint8_t c = Wanted[i];
            if (c < 0x7F) {
                *end++ = c;
            } else {
                *end++ = '\xC3';
                *end++ = c == 0x9C ? '\xA9' : c == 0x9A ? '\xA8' : '\xA7';
            }
        }
        strcpy(end, ".cas");
    }
    if (Result == GOOD) {
        Bytes = malloc(MOST);
        Writing = Bytes != NULL;
        Result = Writing ? GOOD : READ_ERROR;
    }
}

// All the bytes are there. A file cut half way never takes the place of a good one
static void keepTarget(void) {
    char draft[PATH_SIZE + 512];
    FILE *file;
    int good;
    snprintf(draft, sizeof(draft), "%s/%s", Folder, DRAFT);
    Writing = 0;
    if (!Size) {
        Result = BAD_NAME;
        return;
    }
    file = fopen(draft, "wb");
    good = file && fwrite(Bytes, 1, Size, file) == Size;
    if (file) {
        good = !fclose(file) && good;
    }
#ifdef _WIN32
    if (good) {
        remove(Target);             // rename() does not replace there
    }
#endif
    if (!good || rename(draft, Target)) {
        remove(draft);
        Result = READ_ERROR;
    }
    At = Size;                      // nothing to read
}

void sdPortReset(void) {
    free(Bytes);
    Bytes = NULL;
    Size = At = 0;
    Result = GOOD;
    Writing = 0;
}

void sdPortSetFolder(const char *path) {
    sdPortReset();
    snprintf(Folder, sizeof(Folder), "%s", path ? path : "");
}

void sdPortOut(uint8_t port, uint8_t value) {
    if (port == 0x9D && Writing) {
        if (Size < MOST) {
            Bytes[Size++] = value;
        } else {
            Writing = 0;
            At = Size;
            Result = FULL;
        }
        return;
    }
    if (port == 0x9D) {
        if (WantedLength < LETTERS) {
            Wanted[WantedLength++] = value;
        }
        return;
    }
    if (value == NAME) {
        memset(Wanted, 0, LETTERS);
        WantedLength = 0;
    }
    if (value == KEEP && Writing) {
        keepTarget();
    }
    if (value == NAME || value == SAVE || value == OPEN || value == CLOSE || value == LIST) {
        sdPortReset();
    }
    if (value == SAVE) {
        openTarget();
    } else if (value == OPEN) {
        openWanted();
    } else if (value == LIST) {
        readFolder(NULL);
    }
}

uint8_t sdPortIn(uint8_t port) {
    if (port == 0x9C) {
        return (Writing || At >= Size ? 0x40 : 0) | (Writing ? 0x20 : 0) | Result;      // never busy
    }
    return At < Size && !Writing ? Bytes[At++] : 0;
}
