/* std/fs: files and folders. */
#ifndef JABU_RUNTIME
#include "../editor.h"
#include "../gc.c"
#include "../text.c"
#include "core.c"
#endif

#ifdef _WIN32
/* kernel32, declared here so TinyCC needs no Windows headers */
typedef struct {
    unsigned long attributes;
    unsigned long times[6];
    unsigned long size_high, size_low, reserved0, reserved1;
    char name[260];
    char short_name[14];
} JabuFindData;
void *FindFirstFileA(const char *pattern, JabuFindData *data);
int FindNextFileA(void *handle, JabuFindData *data);
int FindClose(void *handle);
int CreateDirectoryA(const char *path, void *security);
unsigned long GetFileAttributesA(const char *path);
#else
#include <dirent.h>
#include <sys/stat.h>
#endif

JABU_STD_ERRORS(fs)

static const char *jabu_std__fs__read_raw(const char *path) {
    jabu_std_ok();
    errno = 0;
    FILE *file = fopen(path, "rb");
    if (file == NULL) {
        jabu_std_fail(jabu_concat_n(3, "could not open ", path, jabu_std_reason()));
        return "";
    }
    size_t capacity = 4096;
    size_t length = 0;
    char *text = jabu_alloc(capacity);
    for (;;) {
        if (length + 1 >= capacity) {
            capacity *= 2;
            text = jabu_gc_realloc(text, capacity);
        }
        size_t read = fread(text + length, 1, capacity - length - 1, file);
        if (read == 0) break;
        length += read;
    }
    fclose(file);
    text[length] = '\0';
    return text;
}

static void jabu_std_fs_write(const char *path, const char *text, const char *mode) {
    jabu_std_ok();
    errno = 0;
    FILE *file = fopen(path, mode);
    if (file == NULL) {
        jabu_std_fail(jabu_concat_n(3, "could not write ", path, jabu_std_reason()));
        return;
    }
    size_t length = strlen(text);
    if (fwrite(text, 1, length, file) != length || fclose(file) != 0) {
        jabu_std_fail(jabu_concat_n(3, "could not write ", path, jabu_std_reason()));
    }
}

static void jabu_std__fs__write_raw(const char *path, const char *text) {
    jabu_std_fs_write(path, text, "wb");
}

static void jabu_std__fs__append_raw(const char *path, const char *text) {
    jabu_std_fs_write(path, text, "ab");
}

static bool jabu_std__fs__exists(const char *path) {
#ifdef _WIN32
    return GetFileAttributesA(path) != 0xFFFFFFFFul;
#else
    struct stat info;
    return stat(path, &info) == 0;
#endif
}

static bool jabu_std__fs__is_folder(const char *path) {
#ifdef _WIN32
    unsigned long attributes = GetFileAttributesA(path);
    return attributes != 0xFFFFFFFFul && (attributes & 0x10) != 0;
#else
    struct stat info;
    return stat(path, &info) == 0 && (info.st_mode & S_IFMT) == S_IFDIR;
#endif
}

static bool jabu_make_one_folder(const char *path) {
#ifdef _WIN32
    return CreateDirectoryA(path, NULL) != 0;
#else
    return mkdir(path, 0755) == 0;
#endif
}

/* Creates the folder and the ones above it, like mkdir -p. */
static void jabu_std__fs__make_folder_raw(const char *path) {
    jabu_std_ok();
    size_t length = strlen(path);
    char *part = jabu_alloc(length + 1);
    for (size_t i = 0; i <= length; i++) {
        char c = path[i];
        bool cut = (c == '/' || c == '\\' || c == '\0') && i > 0 && path[i - 1] != ':';
        if (cut) {
            memcpy(part, path, i);
            part[i] = '\0';
            if (!jabu_std__fs__is_folder(part)) {
                errno = 0;
                if (!jabu_make_one_folder(part) && !jabu_std__fs__is_folder(part)) {
                    jabu_std_fail(jabu_concat_n(3, "could not create the folder ", part, jabu_std_reason()));
                    return;
                }
            }
        }
    }
}

/* The names inside a folder, one per line, sorted by the Jabu side. */
static const char *jabu_std__fs__list_raw(const char *path) {
    jabu_std_ok();
    size_t capacity = 256, length = 0;
    char *names = jabu_alloc(capacity);
    names[0] = '\0';
#ifdef _WIN32
    const char *pattern = jabu_concat_n(2, path, "\\*");
    JabuFindData entry;
    void *handle = FindFirstFileA(pattern, &entry);
    if (handle == (void *)(intptr_t)-1) {
        jabu_std_fail(jabu_concat_n(2, "could not open the folder ", path));
        return "";
    }
    do {
        const char *name = entry.name;
#else
    errno = 0;
    DIR *folder = opendir(path);
    if (folder == NULL) {
        jabu_std_fail(jabu_concat_n(3, "could not open the folder ", path, jabu_std_reason()));
        return "";
    }
    struct dirent *entry;
    while ((entry = readdir(folder)) != NULL) {
        const char *name = entry->d_name;
#endif
        if (strcmp(name, ".") != 0 && strcmp(name, "..") != 0) {
            size_t size = strlen(name);
            while (length + size + 2 > capacity) {
                capacity *= 2;
                names = jabu_gc_realloc(names, capacity);
            }
            memcpy(names + length, name, size);
            length += size;
            names[length++] = '\n';
            names[length] = '\0';
        }
#ifdef _WIN32
    } while (FindNextFileA(handle, &entry) != 0);
    FindClose(handle);
#else
    }
    closedir(folder);
#endif
    return names;
}

static void jabu_std__fs__remove_raw(const char *path) {
    jabu_std_ok();
    errno = 0;
    if (remove(path) != 0) jabu_std_fail(jabu_concat_n(3, "could not remove ", path, jabu_std_reason()));
}

/* Files as bytes: a block from the garbage collector, kept by Jabu as an int (see std/image.c). */
static int64_t jabu_std_fs_bytes_size = 0;

static int64_t jabu_std__fs__read_bytes_raw(const char *path) {
    jabu_std_ok();
    errno = 0;
    jabu_std_fs_bytes_size = 0;
    FILE *file = fopen(path, "rb");
    if (file == NULL) {
        jabu_std_fail(jabu_concat_n(3, "could not open ", path, jabu_std_reason()));
        return 0;
    }
    size_t capacity = 4096;
    size_t length = 0;
    unsigned char *bytes = (unsigned char *)jabu_alloc(capacity);
    for (;;) {
        if (length == capacity) {
            capacity *= 2;
            bytes = (unsigned char *)jabu_gc_realloc(bytes, capacity);
        }
        size_t read = fread(bytes + length, 1, capacity - length, file);
        if (read == 0) break;
        length += read;
    }
    fclose(file);
    jabu_std_fs_bytes_size = (int64_t)length;
    return (int64_t)(intptr_t)bytes;
}

static int64_t jabu_std__fs__bytes_size_raw(void) { return jabu_std_fs_bytes_size; }

static int64_t jabu_std__fs__byte_raw(int64_t data, int64_t at) {
    return ((const unsigned char *)(intptr_t)data)[at];
}

static int64_t jabu_std__fs__bytes_new_raw(int64_t size) {
    return (int64_t)(intptr_t)jabu_alloc(size > 0 ? (size_t)size : 1);
}

static void jabu_std__fs__byte_set_raw(int64_t data, int64_t at, int64_t value) {
    ((unsigned char *)(intptr_t)data)[at] = (unsigned char)value;
}

static void jabu_std__fs__write_bytes_raw(const char *path, int64_t data, int64_t size) {
    jabu_std_ok();
    errno = 0;
    FILE *file = fopen(path, "wb");
    if (file == NULL) {
        jabu_std_fail(jabu_concat_n(3, "could not write ", path, jabu_std_reason()));
        return;
    }
    size_t wrote = size > 0 ? fwrite((const void *)(intptr_t)data, 1, (size_t)size, file) : 0;
    if (fclose(file) != 0 || wrote != (size_t)(size > 0 ? size : 0)) {
        jabu_std_fail(jabu_concat_n(3, "could not write ", path, jabu_std_reason()));
    }
}
