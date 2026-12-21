#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif

#include "package.h"
#include "json.h"
#include "system.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <direct.h>
#define getcwd _getcwd
#else
#include <unistd.h>
#endif

#define REGISTRY "https://raw.githubusercontent.com/jabulang/packages/main/packages"
#define MAX_PACKAGES 256
#define MAX_DOWNLOAD "20M"

typedef struct {
    char name[64];
    char version[32];   /* empty means the latest */
    char needed_by[64]; /* empty for the project itself */
    char commit[64];
    int staged;         /* unpacked in jabu_modules/.download, moved into place at the end */
} Package;

static Package packages[MAX_PACKAGES];
static int package_count;

/* Helpers */

static int valid_name(const char *name) {
    if (!islower((unsigned char)name[0])) return 0;
    size_t length = strlen(name);
    if (length > 32) return 0;
    for (size_t i = 0; i < length; i++) {
        char c = name[i];
        if (!islower((unsigned char)c) && !isdigit((unsigned char)c) && c != '_') return 0;
    }
    return 1;
}

static void join(char *out, size_t size, const char *a, const char *b) {
    size_t length = strlen(a);
    int slash = length > 0 && (a[length - 1] == '/' || a[length - 1] == '\\');
    snprintf(out, size, "%s%s%s", a, slash ? "" : DIR_SEPARATOR, b);
}

/* On Windows, use the curl and tar that come with Windows: the ones from Git for Windows
   read "C:\..." as a remote address. */
static void tool(const char *name, char *out, size_t size) {
#ifdef _WIN32
    const char *root = getenv("SystemRoot");
    if (root != NULL) {
        snprintf(out, size, "%s\\System32\\%s.exe", root, name);
        if (file_exists(out)) return;
    }
#endif
    snprintf(out, size, "%s", name);
}

static int download(const char *url, const char *destination, int progress) {
    char curl[600];
    tool("curl", curl, sizeof(curl));
    char *const args[] = { curl, "-fL", progress ? "-#" : "-s", "--retry", "2", "--max-filesize", MAX_DOWNLOAD,
                           "-o", (char *)destination, (char *)url, NULL };
    return run_process(args) == 0;
}

static int extract(const char *archive, const char *folder) {
    char tar[600];
    tool("tar", tar, sizeof(tar));
    char *const args[] = { tar, "-xzf", (char *)archive, "-C", (char *)folder, "--strip-components=1", NULL };
    return run_process(args) == 0;
}

/* The folder with jabu.json, looking from the current folder upward.
   If there is none, the current folder, and found is 0. */
static int project_folder(char *out, size_t size, int *found) {
    if (getcwd(out, (int)size) == NULL) return 0;
    char probe[1100];
    char folder[1024];
    snprintf(folder, sizeof(folder), "%s", out);
    for (;;) {
        join(probe, sizeof(probe), folder, "jabu.json");
        if (file_exists(probe)) {
            snprintf(out, size, "%s", folder);
            *found = 1;
            return 1;
        }
        char *last = NULL;
        for (char *p = folder; *p != '\0'; p++) {
            if (*p == '/' || *p == '\\') last = p;
        }
        if (last == NULL || last == folder || (last == folder + 2 && folder[1] == ':')) break;
        *last = '\0';
    }
    *found = 0;
    return 1;
}

static Json *read_json(const char *path, int quiet) {
    char *text = read_file(path);
    if (text == NULL) {
        if (!quiet) fprintf(stderr, "error: could not read %s\n", path);
        return NULL;
    }
    char error[200];
    Json *json = json_parse(text, error, sizeof(error));
    free(text);
    if (json == NULL) {
        fprintf(stderr, "error: %s is not valid JSON (%s)\n", path, error);
    } else if (json->kind != JSON_OBJECT) {
        fprintf(stderr, "error: %s should be a JSON object\n", path);
        json_free(json);
        json = NULL;
    }
    return json;
}

/* A project name from the folder name: "Meu App" becomes "meu_app". */
static void name_from_folder(const char *folder, char *out, size_t size) {
    const char *base = folder;
    for (const char *p = folder; *p != '\0'; p++) {
        if ((*p == '/' || *p == '\\') && p[1] != '\0') base = p + 1;
    }
    size_t length = 0;
    for (const char *p = base; *p != '\0' && *p != '/' && *p != '\\' && length + 1 < size; p++) {
        char c = (char)tolower((unsigned char)*p);
        out[length++] = (isalnum((unsigned char)c) && (unsigned char)c < 128) ? c : '_';
    }
    out[length] = '\0';
    if (length == 0 || !islower((unsigned char)out[0])) snprintf(out, size, "app");
}

static Json *new_project(const char *folder) {
    char name[64];
    name_from_folder(folder, name, sizeof(name));
    Json *project = json_new_object();
    json_set(project, "name", json_new_string(name));
    json_set(project, "version", json_new_string("0.1.0"));
    json_set(project, "main", json_new_string("main.jabu"));
    json_set(project, "dependencies", json_new_object());
    return project;
}

/* jabu init */

int command_init(void) {
    char folder[1024];
    int found = 0;
    if (!project_folder(folder, sizeof(folder), &found)) {
        fprintf(stderr, "error: could not find the current folder\n");
        return 1;
    }
    if (getcwd(folder, (int)sizeof(folder)) == NULL) return 1;

    char path[1100];
    join(path, sizeof(path), folder, "jabu.json");
    if (file_exists(path)) {
        fprintf(stderr, "error: there is already a jabu.json here\n");
        return 1;
    }
    Json *project = new_project(folder);
    int ok = json_write_file(project, path);
    printf("Created jabu.json for '%s'\n", json_string(project, "name"));
    json_free(project);
    if (!ok) {
        fprintf(stderr, "error: could not write %s\n", path);
        return 1;
    }

    char main_path[1100];
    join(main_path, sizeof(main_path), folder, "main.jabu");
    if (!file_exists(main_path)) {
        FILE *out = fopen(main_path, "wb");
        if (out != NULL) {
            fputs("fn main() {\n    print(\"Olá, Jabu!\")\n}\n", out);
            fclose(out);
            printf("Created main.jabu\n");
        }
    }
    char ignore_path[1100];
    join(ignore_path, sizeof(ignore_path), folder, ".gitignore");
    if (!file_exists(ignore_path)) {
        FILE *out = fopen(ignore_path, "wb");
        if (out != NULL) {
            fputs("build/\njabu_modules/\n", out);
            fclose(out);
            printf("Created .gitignore\n");
        }
    }
    printf("\nRun it with:\n  jabu run main.jabu\n");
    return 0;
}

/* jabu install */

static Package *find_package(const char *name) {
    for (int i = 0; i < package_count; i++) {
        if (strcmp(packages[i].name, name) == 0) return &packages[i];
    }
    return NULL;
}

/* Adds a package to the list. Returns 0 if two packages want different versions of it. */
static int want(const char *name, const char *version, const char *needed_by) {
    Package *existing = find_package(name);
    if (existing != NULL) {
        if (version[0] == '\0' || strcmp(existing->version, version) == 0) return 1;
        if (existing->version[0] == '\0') {
            snprintf(existing->version, sizeof(existing->version), "%s", version);
            return 1;
        }
        fprintf(stderr, "error: two versions of '%s' are needed: %s (by %s) and %s (by %s)\n", name,
                existing->version, existing->needed_by[0] != '\0' ? existing->needed_by : "this project", version,
                needed_by[0] != '\0' ? needed_by : "this project");
        return 0;
    }
    if (package_count == MAX_PACKAGES) {
        fprintf(stderr, "error: too many packages\n");
        return 0;
    }
    Package *package = &packages[package_count++];
    memset(package, 0, sizeof(*package));
    snprintf(package->name, sizeof(package->name), "%s", name);
    snprintf(package->version, sizeof(package->version), "%s", version);
    snprintf(package->needed_by, sizeof(package->needed_by), "%s", needed_by);
    return 1;
}

static int split_request(const char *request, char *name, size_t name_size, char *version, size_t version_size) {
    const char *at = strchr(request, '@');
    size_t length = at != NULL ? (size_t)(at - request) : strlen(request);
    if (length == 0 || length >= name_size) return 0;
    memcpy(name, request, length);
    name[length] = '\0';
    snprintf(version, version_size, "%s", at != NULL ? at + 1 : "");
    return valid_name(name) && (at == NULL || version[0] != '\0');
}

/* The .tar.gz address of a version: "archive" if given, otherwise GitHub's archive of the commit. */
static int archive_url(const Json *manifest, const Json *entry, char *out, size_t size) {
    const char *archive = json_string(entry, "archive");
    if (archive != NULL) {
        snprintf(out, size, "%s", archive);
        return 1;
    }
    const char *repository = json_string(manifest, "repository");
    const char *commit = json_string(entry, "commit");
    const char *github = "https://github.com/";
    if (repository == NULL || commit == NULL || strncmp(repository, github, strlen(github)) != 0) return 0;

    char owner_repo[300];
    snprintf(owner_repo, sizeof(owner_repo), "%s", repository + strlen(github));
    size_t length = strlen(owner_repo);
    while (length > 0 && owner_repo[length - 1] == '/') owner_repo[--length] = '\0';
    if (length > 4 && strcmp(owner_repo + length - 4, ".git") == 0) owner_repo[length - 4] = '\0';
    snprintf(out, size, "https://codeload.github.com/%s/tar.gz/%s", owner_repo, commit);
    return 1;
}

static int same_install(const char *marker, const char *version, const char *commit) {
    char *text = read_file(marker);
    if (text == NULL) return 0;
    char expected[200];
    snprintf(expected, sizeof(expected), "%s %s\n", version, commit);
    int same = strcmp(text, expected) == 0;
    free(text);
    return same;
}

static int install_one(Package *package, const char *project, const char *temp, int number) {
    /* 1. The manifest from the registry */
    const char *registry = getenv("JABU_REGISTRY");
    if (registry == NULL || registry[0] == '\0') registry = REGISTRY;
    char url[1200];
    snprintf(url, sizeof(url), "%s/%s/manifest.json", registry, package->name);
    char manifest_path[1200];
    snprintf(manifest_path, sizeof(manifest_path), "%s" DIR_SEPARATOR "%s.manifest.json", temp, package->name);
    if (!download(url, manifest_path, 0)) {
        fprintf(stderr, "error: package '%s' was not found in the registry\n", package->name);
        return 0;
    }
    Json *manifest = read_json(manifest_path, 0);
    remove(manifest_path);
    if (manifest == NULL) return 0;

    /* 2. The version: the one asked for, or the last one listed */
    Json *versions = json_get(manifest, "versions");
    Json *entry = NULL;
    if (versions != NULL && versions->kind == JSON_ARRAY && versions->count > 0) {
        if (package->version[0] == '\0') {
            entry = versions->items[versions->count - 1];
        } else {
            for (int i = 0; i < versions->count; i++) {
                const char *version = json_string(versions->items[i], "version");
                if (version != NULL && strcmp(version, package->version) == 0) entry = versions->items[i];
            }
        }
    }
    if (entry == NULL || json_string(entry, "version") == NULL || json_string(entry, "commit") == NULL) {
        fprintf(stderr, "error: '%s' has no version %s\n", package->name,
                package->version[0] != '\0' ? package->version : "to install");
        json_free(manifest);
        return 0;
    }
    snprintf(package->version, sizeof(package->version), "%s", json_string(entry, "version"));
    snprintf(package->commit, sizeof(package->commit), "%s", json_string(entry, "commit"));

    char folder[1100];
    char modules[1100];
    join(modules, sizeof(modules), project, "jabu_modules");
    join(folder, sizeof(folder), modules, package->name);
    char marker[1200];
    join(marker, sizeof(marker), folder, ".jabu-package");

    /* 3. Already there with the same version: nothing to do */
    if (same_install(marker, package->version, package->commit)) {
        package->staged = 0;
        printf("  [%d] %s %s (already installed)\n", number, package->name, package->version);
    } else {
        char archive[1200];
        const char *home = home_folder();
        int cached = 0;
        if (home != NULL) {
            char cache[1100];
            snprintf(cache, sizeof(cache), "%s" DIR_SEPARATOR ".jabu" DIR_SEPARATOR "cache", home);
            if (make_folders(cache)) {
                char file[200];
                snprintf(file, sizeof(file), "%s-%s-%.12s.tar.gz", package->name, package->version, package->commit);
                join(archive, sizeof(archive), cache, file);
                cached = file_exists(archive);
            } else {
                snprintf(archive, sizeof(archive), "%s" DIR_SEPARATOR "%s.tar.gz", temp, package->name);
            }
        } else {
            snprintf(archive, sizeof(archive), "%s" DIR_SEPARATOR "%s.tar.gz", temp, package->name);
        }

        if (cached) {
            printf("  [%d] %s %s (from cache)\n", number, package->name, package->version);
        } else {
            char source[1200];
            if (!archive_url(manifest, entry, source, sizeof(source))) {
                fprintf(stderr, "error: '%s' does not say where to download it\n", package->name);
                json_free(manifest);
                return 0;
            }
            printf("  [%d] %s %s\n", number, package->name, package->version);
            fflush(stdout);
            char partial[1300];
            snprintf(partial, sizeof(partial), "%s.part", archive);
            if (!download(source, partial, 1)) {
                remove(partial);
                fprintf(stderr, "error: could not download '%s'\n", package->name);
                json_free(manifest);
                return 0;
            }
            remove(archive);
            if (rename(partial, archive) != 0) {
                fprintf(stderr, "error: could not save the download of '%s'\n", package->name);
                json_free(manifest);
                return 0;
            }
        }

        /* Unpacked next to the others first; it only replaces the installed one if everything works. */
        join(folder, sizeof(folder), temp, package->name);
        join(marker, sizeof(marker), folder, ".jabu-package");
        remove_tree(folder);
        if (!make_folders(folder) || !extract(archive, folder)) {
            fprintf(stderr, "error: could not unpack '%s'\n", package->name);
            json_free(manifest);
            return 0;
        }
        package->staged = 1;
        FILE *out = fopen(marker, "wb");
        if (out != NULL) {
            fprintf(out, "%s %s\n", package->version, package->commit);
            fclose(out);
        }
    }
    json_free(manifest);

    /* 4. Its own dependencies */
    char package_file[1200];
    join(package_file, sizeof(package_file), folder, "jabu.json");
    Json *info = read_json(package_file, 1);
    if (info == NULL) return file_exists(package_file) ? 0 : 1;
    Json *dependencies = json_get(info, "dependencies");
    int ok = 1;
    if (dependencies != NULL && dependencies->kind == JSON_OBJECT) {
        for (int i = 0; i < dependencies->count && ok; i++) {
            const Json *version = dependencies->items[i];
            if (version->kind != JSON_STRING || !valid_name(dependencies->keys[i])) {
                fprintf(stderr, "error: '%s' has a bad dependency '%s'\n", package->name, dependencies->keys[i]);
                ok = 0;
            } else {
                ok = want(dependencies->keys[i], version->text, package->name);
            }
        }
    }
    json_free(info);
    return ok;
}

/* Removes folders in jabu_modules that no package of the project uses anymore. */
typedef struct {
    const char *modules;
    char names[MAX_PACKAGES][64];
    int count;
} Unused;

static void collect(const char *name, void *data) {
    Unused *unused = data;
    if (name[0] == '.' || unused->count == MAX_PACKAGES) return;
    snprintf(unused->names[unused->count++], 64, "%s", name);
}

static void remove_unused(const char *project, const Json *dependencies) {
    char modules[1100];
    join(modules, sizeof(modules), project, "jabu_modules");

    /* What the project uses, and what those packages use, read from the installed jabu.json files. */
    char used[MAX_PACKAGES][64];
    int used_count = 0;
    for (int i = 0; dependencies != NULL && i < dependencies->count && used_count < MAX_PACKAGES; i++) {
        snprintf(used[used_count++], 64, "%s", dependencies->keys[i]);
    }
    for (int i = 0; i < used_count; i++) {
        char folder[1200];
        char file[1300];
        join(folder, sizeof(folder), modules, used[i]);
        join(file, sizeof(file), folder, "jabu.json");
        Json *info = read_json(file, 1);
        Json *needs = json_get(info, "dependencies");
        for (int j = 0; needs != NULL && j < needs->count; j++) {
            int seen = 0;
            for (int k = 0; k < used_count; k++) {
                if (strcmp(used[k], needs->keys[j]) == 0) seen = 1;
            }
            if (!seen && used_count < MAX_PACKAGES) snprintf(used[used_count++], 64, "%s", needs->keys[j]);
        }
        json_free(info);
    }

    static Unused installed;
    installed.modules = modules;
    installed.count = 0;
    list_folder(modules, collect, &installed);
    for (int i = 0; i < installed.count; i++) {
        int keep = 0;
        for (int k = 0; k < used_count; k++) {
            if (strcmp(used[k], installed.names[i]) == 0) keep = 1;
        }
        if (keep) continue;
        char folder[1200];
        join(folder, sizeof(folder), modules, installed.names[i]);
        remove_tree(folder);
        printf("  removed %s (no longer used)\n", installed.names[i]);
    }
}

int command_install(int count, char **names) {
    double start = now_seconds();
    setvbuf(stdout, NULL, _IONBF, 0);
    char project[1024];
    int found = 0;
    if (!project_folder(project, sizeof(project), &found)) {
        fprintf(stderr, "error: could not find the current folder\n");
        return 1;
    }

    char project_file[1100];
    join(project_file, sizeof(project_file), project, "jabu.json");
    Json *info = found ? read_json(project_file, 0) : new_project(project);
    if (info == NULL) return 1;
    Json *dependencies = json_get(info, "dependencies");
    if (dependencies == NULL || dependencies->kind != JSON_OBJECT) {
        json_set(info, "dependencies", json_new_object());
        dependencies = json_get(info, "dependencies");
    }

    package_count = 0;
    int ok = 1;
    if (count == 0) {
        if (!found) {
            fprintf(stderr, "error: there is no jabu.json here. Create one with 'jabu init', or install a package with 'jabu install <name>'\n");
            json_free(info);
            return 1;
        }
        for (int i = 0; i < dependencies->count && ok; i++) {
            const Json *version = dependencies->items[i];
            if (version->kind != JSON_STRING || !valid_name(dependencies->keys[i])) {
                fprintf(stderr, "error: bad dependency '%s' in jabu.json\n", dependencies->keys[i]);
                ok = 0;
            } else {
                ok = want(dependencies->keys[i], version->text, "");
            }
        }
        if (ok && package_count == 0) {
            printf("Nothing to install: jabu.json has no dependencies\n");
            json_free(info);
            return 0;
        }
    } else {
        for (int i = 0; i < count && ok; i++) {
            char name[64];
            char version[32];
            if (!split_request(names[i], name, sizeof(name), version, sizeof(version))) {
                fprintf(stderr, "error: '%s' is not a package name. Names use a-z, 0-9 and '_', like 'discord' or 'discord@0.1.0'\n", names[i]);
                ok = 0;
            } else {
                ok = want(name, version, "");
            }
        }
        /* The project's other packages too, so a new version that breaks one of them is caught. */
        int asked = package_count;
        for (int i = 0; i < dependencies->count && ok; i++) {
            const Json *version = dependencies->items[i];
            int named = 0;
            for (int j = 0; j < asked; j++) {
                if (strcmp(packages[j].name, dependencies->keys[i]) == 0) named = 1;
            }
            if (!named && version->kind == JSON_STRING && valid_name(dependencies->keys[i])) {
                ok = want(dependencies->keys[i], version->text, "");
            }
        }
    }
    if (!ok) {
        json_free(info);
        return 1;
    }

    char temp[1100];
    char modules[1100];
    join(modules, sizeof(modules), project, "jabu_modules");
    join(temp, sizeof(temp), modules, ".download");
    if (!make_folders(temp)) {
        fprintf(stderr, "error: could not create %s\n", temp);
        json_free(info);
        return 1;
    }

    printf("Installing in %s\n", project);
    /* The list grows while packages bring their own dependencies. */
    for (int i = 0; i < package_count && ok; i++) {
        ok = install_one(&packages[i], project, temp, i + 1);
    }
    for (int i = 0; i < package_count && ok; i++) {
        if (!packages[i].staged) continue;
        char staged[1200];
        char final[1200];
        join(staged, sizeof(staged), temp, packages[i].name);
        join(final, sizeof(final), modules, packages[i].name);
        remove_tree(final);
        if (rename(staged, final) != 0) {
            fprintf(stderr, "error: could not move '%s' into jabu_modules\n", packages[i].name);
            ok = 0;
        }
    }
    remove_tree(temp);

    if (ok && count > 0) {
        for (int i = 0; i < count; i++) {
            char name[64];
            char version[32];
            split_request(names[i], name, sizeof(name), version, sizeof(version));
            Package *package = find_package(name);
            if (package != NULL) json_set(dependencies, name, json_new_string(package->version));
        }
        if (!json_write_file(info, project_file)) {
            fprintf(stderr, "error: could not write %s\n", project_file);
            ok = 0;
        } else if (!found) {
            printf("Created jabu.json\n");
        }
    }
    if (ok) remove_unused(project, dependencies);
    json_free(info);

    char took[32];
    format_time(now_seconds() - start, took, sizeof(took));
    if (!ok) {
        fprintf(stderr, "Install failed after %s\n", took);
        return 1;
    }
    printf("Installed %d package%s in %s\n", package_count, package_count == 1 ? "" : "s", took);
    return 0;
}

/* jabu remove */

int command_remove(int count, char **names) {
    char project[1024];
    int found = 0;
    if (!project_folder(project, sizeof(project), &found) || !found) {
        fprintf(stderr, "error: there is no jabu.json here\n");
        return 1;
    }
    char project_file[1100];
    join(project_file, sizeof(project_file), project, "jabu.json");
    Json *info = read_json(project_file, 0);
    if (info == NULL) return 1;
    Json *dependencies = json_get(info, "dependencies");

    int status = 0;
    for (int i = 0; i < count; i++) {
        if (!valid_name(names[i]) || json_get(dependencies, names[i]) == NULL) {
            fprintf(stderr, "error: '%s' is not in jabu.json\n", names[i]);
            status = 1;
            continue;
        }
        json_remove(dependencies, names[i]);
        char modules[1100];
        char folder[1200];
        join(modules, sizeof(modules), project, "jabu_modules");
        join(folder, sizeof(folder), modules, names[i]);
        remove_tree(folder);
        printf("Removed %s\n", names[i]);
    }
    remove_unused(project, dependencies);
    if (!json_write_file(info, project_file)) {
        fprintf(stderr, "error: could not write %s\n", project_file);
        status = 1;
    }
    json_free(info);
    return status;
}

/* import */

char *package_import_path(const char *folder, const char *path, int length) {
    int first = 0;
    while (first < length && path[first] != '/' && path[first] != '\\') first++;
    if (first == 0 || first >= 64) return NULL;
    char name[64];
    memcpy(name, path, (size_t)first);
    name[first] = '\0';
    if (!valid_name(name)) return NULL;

    char current[1024];
    snprintf(current, sizeof(current), "%s", folder);
    for (;;) {
        char modules[1100];
        char package[1200];
        join(modules, sizeof(modules), current, "jabu_modules");
        join(package, sizeof(package), modules, name);
        if (folder_exists(package)) {
            char file[1600];
            if (first < length) {
                /* import "discord/commands" */
                const char *rest = path + first + 1;
                int rest_length = length - first - 1;
                int extension = rest_length > 5 && memcmp(rest + rest_length - 5, ".jabu", 5) == 0;
                snprintf(file, sizeof(file), "%s" DIR_SEPARATOR "%.*s%s", package, rest_length, rest,
                         extension ? "" : ".jabu");
            } else {
                /* import discord: the "main" of its jabu.json, or discord.jabu */
                char info_path[1300];
                join(info_path, sizeof(info_path), package, "jabu.json");
                Json *info = read_json(info_path, 1);
                const char *main_file = json_string(info, "main");
                char fallback[80];
                snprintf(fallback, sizeof(fallback), "%s.jabu", name);
                join(file, sizeof(file), package, main_file != NULL ? main_file : fallback);
                json_free(info);
            }
            size_t size = strlen(file) + 1;
            char *result = malloc(size);
            if (result != NULL) memcpy(result, file, size);
            return result;
        }

        char *last = NULL;
        for (char *p = current; *p != '\0'; p++) {
            if (*p == '/' || *p == '\\') last = p;
        }
        if (last == NULL) return NULL;
        if (last == current || (last == current + 2 && current[1] == ':')) {
            if (last[1] == '\0') return NULL;
            last[1] = '\0';
        } else {
            *last = '\0';
        }
    }
}
