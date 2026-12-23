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
#define chdir _chdir
#else
#include <sys/wait.h>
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

static void tool(const char *name, char *out, size_t size) {
    if (!find_tool(name, out, size)) snprintf(out, size, "%s", name);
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
            fputs("build/\njabu_modules/\n.env\n.env.*\n", out);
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

/* Scripts: "scripts" in jabu.json, run with "jabu run name" or "jabu name". */

#define MAX_WORDS 64

/* Splits a script into words. "a b" and 'a b' stay one word. Gives the count. */
static int split_words(const char *text, char words[][1024], int max) {
    int count = 0;
    const char *p = text;
    while (*p != '\0' && count < max) {
        while (*p == ' ' || *p == '\t') p++;
        if (*p == '\0') break;
        size_t n = 0;
        while (*p != '\0' && *p != ' ' && *p != '\t') {
            if (*p == '"' || *p == '\'') {
                char quote = *p++;
                while (*p != '\0' && *p != quote) {
                    if (n + 1 < 1024) words[count][n++] = *p;
                    p++;
                }
                if (*p == quote) p++;
            } else {
                if (n + 1 < 1024) words[count][n++] = *p;
                p++;
            }
        }
        words[count][n] = '\0';
        count++;
    }
    return count;
}

/* "NAME=value": a variable set before the command, like in a terminal. */
static int is_assignment(const char *word) {
    const char *equals = strchr(word, '=');
    if (equals == NULL || equals == word) return 0;
    for (const char *p = word; p < equals; p++) {
        if (!isalnum((unsigned char)*p) && *p != '_') return 0;
    }
    return !isdigit((unsigned char)word[0]);
}

static int set_variable(const char *assignment) {
    char name[256];
    const char *equals = strchr(assignment, '=');
    size_t length = (size_t)(equals - assignment);
    if (length >= sizeof(name)) return 0;
    memcpy(name, assignment, length);
    name[length] = '\0';
#ifdef _WIN32
    return _putenv_s(name, equals + 1) == 0;
#else
    return setenv(name, equals + 1, 1) == 0;
#endif
}

/* The scripts of the project, or NULL. folder gets the project's folder. */
static Json *read_scripts(char *folder, size_t size, Json **project) {
    int found = 0;
    *project = NULL;
    if (!project_folder(folder, size, &found) || !found) return NULL;
    char path[1100];
    join(path, sizeof(path), folder, "jabu.json");
    *project = read_json(path, 1);
    if (*project == NULL) return NULL;
    Json *scripts = json_get(*project, "scripts");
    if (scripts == NULL || scripts->kind != JSON_OBJECT) return NULL;
    return scripts;
}

int package_script_names(char *out, size_t size) {
    char folder[1024];
    Json *project;
    Json *scripts = read_scripts(folder, sizeof(folder), &project);
    out[0] = '\0';
    int count = 0;
    for (int i = 0; scripts != NULL && i < scripts->count; i++) {
        size_t used = strlen(out);
        snprintf(out + used, size - used, "%s%s", count > 0 ? ", " : "", scripts->keys[i]);
        count++;
    }
    json_free(project);
    return count;
}

/* The script with "jabu" at the start of each command written as this jabu's path,
   so "jabu a && jabu b" works even if jabu isn't in the PATH. */
static char *with_own_jabu(const char *self, const char *script) {
    size_t self_size = strlen(self) + 2;
    size_t size = strlen(script) + 1;
    for (const char *p = script; (p = strstr(p, "jabu")) != NULL; p++) size += self_size;
    char *out = malloc(size);
    if (out == NULL) return NULL;
    size_t n = 0;
    int command_start = 1;
    for (const char *p = script; *p != '\0';) {
        if (command_start && strncmp(p, "jabu", 4) == 0 && (p[4] == ' ' || p[4] == '\0')) {
            n += (size_t)snprintf(out + n, size - n, "\"%s\"", self);
            p += 4;
            command_start = 0;
            continue;
        }
        char c = *p++;
        out[n++] = c;
        if (c == '&' || c == '|' || c == ';' || c == '(') {
            command_start = 1;
        } else if (c != ' ' && c != '\t') {
            command_start = 0;
        }
    }
    out[n] = '\0';
    return out;
}

int package_script(const char *self, const char *name, int count, char **extra, int *found) {
    *found = 0;
    char folder[1024];
    Json *project;
    Json *scripts = read_scripts(folder, sizeof(folder), &project);
    const char *script = scripts != NULL ? json_string(scripts, name) : NULL;
    if (script == NULL) {
        json_free(project);
        return 1;
    }
    *found = 1;

    /* a script that runs itself ("start": "jabu start") would never end */
    const char *depth_text = getenv("JABU_SCRIPT_DEPTH");
    int depth = depth_text != NULL ? atoi(depth_text) : 0;
    if (depth >= 8) {
        fprintf(stderr, "error: the script '%s' keeps calling scripts in a loop\n", name);
        json_free(project);
        return 1;
    }
    char depth_value[32];
    snprintf(depth_value, sizeof(depth_value), "JABU_SCRIPT_DEPTH=%d", depth + 1);
    set_variable(depth_value);

    /* jabu test looks at this: in the script "test", it is the command and not the script again */
    char script_value[300];
    snprintf(script_value, sizeof(script_value), "JABU_SCRIPT=%s", name);
    set_variable(script_value);

    printf("> %s: %s\n", name, script);
    fflush(stdout);
    if (chdir(folder) != 0) {
        fprintf(stderr, "error: could not go to %s\n", folder);
        json_free(project);
        return 1;
    }

    /* &&, |, > and ; need a real terminal: the system's shell runs those */
    int shell = strstr(script, "&&") != NULL || strstr(script, "||") != NULL || strchr(script, '|') != NULL ||
                strchr(script, '>') != NULL || strchr(script, '<') != NULL || strchr(script, ';') != NULL;
    int status;
    if (shell) {
        /* "jabu a && jabu b": each "jabu" that starts a command is this same jabu */
        char *line_script = with_own_jabu(self, script);
        if (line_script == NULL) {
            json_free(project);
            return 1;
        }
        script = line_script;
        size_t size = strlen(script) + 1;
        for (int i = 0; i < count; i++) size += strlen(extra[i]) + 3;
        char *line = malloc(size);
        if (line == NULL) {
            json_free(project);
            return 1;
        }
        snprintf(line, size, "%s", script);
        for (int i = 0; i < count; i++) {
            strcat(line, " \"");
            strcat(line, extra[i]);
            strcat(line, "\"");
        }
#ifdef _WIN32
        /* cmd.exe drops the first and last quote of a line that starts with one */
        size_t wrapped_size = strlen(line) + 3;
        char *wrapped = malloc(wrapped_size);
        if (wrapped != NULL) {
            snprintf(wrapped, wrapped_size, "\"%s\"", line);
            status = system(wrapped);
            free(wrapped);
        } else {
            status = 1;
        }
#else
        status = system(line);
#endif
        free(line);
        free(line_script);
#ifndef _WIN32
        if (status != -1) status = WIFEXITED(status) ? WEXITSTATUS(status) : 1;
#endif
    } else {
        static char words[MAX_WORDS][1024];
        int total = split_words(script, words, MAX_WORDS);
        int first = 0;
        while (first < total && is_assignment(words[first])) set_variable(words[first++]);
        if (first == total) {
            fprintf(stderr, "error: the script '%s' has no command after the variables\n", name);
            json_free(project);
            return 1;
        }
        char *args[MAX_WORDS + 64];
        int n = 0;
        for (int i = first; i < total; i++) args[n++] = words[i];
        /* "jabu ..." is this same jabu, even if it isn't in the PATH */
        if (strcmp(args[0], "jabu") == 0) args[0] = (char *)self;
        for (int i = 0; i < count && n < MAX_WORDS + 63; i++) args[n++] = extra[i];
        args[n] = NULL;
        status = run_program(args);
    }
    json_free(project);
    return status;
}

/* jabu init with a template: a package of the registry ("jup", "jup:bot", "jup@0.2.0:bot")
   whose jabu.json lists "templates", or a folder of yours ("./base/"). */

static int copy_file(const char *from, const char *to) {
    FILE *in = fopen(from, "rb");
    if (in == NULL) return 0;
    FILE *out = fopen(to, "wb");
    if (out == NULL) {
        fclose(in);
        return 0;
    }
    char buffer[65536];
    size_t got;
    int ok = 1;
    while ((got = fread(buffer, 1, sizeof(buffer), in)) > 0) {
        if (fwrite(buffer, 1, got, out) != got) ok = 0;
    }
    fclose(in);
    if (fclose(out) != 0) ok = 0;
    return ok;
}

typedef struct {
    const char *from;
    const char *to;
    int copied;
    int kept;     /* files that were already there and stayed as they were */
    int failed;
} CopyTree;

static void copy_tree(const char *from, const char *to, CopyTree *state);

static void copy_entry(const char *name, void *data) {
    CopyTree *state = data;
    if (strcmp(name, ".git") == 0 || strcmp(name, "jabu_modules") == 0 || strcmp(name, "build") == 0 ||
        strcmp(name, ".jabu-package") == 0) {
        return;
    }
    char from[1200];
    char to[1200];
    join(from, sizeof(from), state->from, name);
    join(to, sizeof(to), state->to, name);
    if (folder_exists(from)) {
        if (!make_folders(to)) {
            state->failed++;
            return;
        }
        copy_tree(from, to, state);
    } else if (file_exists(to)) {
        state->kept++;
    } else if (copy_file(from, to)) {
        state->copied++;
    } else {
        state->failed++;
    }
}

static void copy_tree(const char *from, const char *to, CopyTree *state) {
    const char *outer_from = state->from;
    const char *outer_to = state->to;
    state->from = from;
    state->to = to;
    list_folder(from, copy_entry, state);
    state->from = outer_from;
    state->to = outer_to;
}

/* Downloads a package of the registry into folder. Fills version. */
static int fetch_package(const char *name, char *version, size_t version_size, const char *temp, const char *folder) {
    const char *registry = getenv("JABU_REGISTRY");
    if (registry == NULL || registry[0] == '\0') registry = REGISTRY;
    char url[1200];
    char manifest_path[1200];
    snprintf(url, sizeof(url), "%s/%s/manifest.json", registry, name);
    join(manifest_path, sizeof(manifest_path), temp, "manifest.json");
    if (!download(url, manifest_path, 0)) {
        fprintf(stderr, "error: there is no template or package called '%s' in the registry\n", name);
        return 0;
    }
    Json *manifest = read_json(manifest_path, 0);
    remove(manifest_path);
    if (manifest == NULL) return 0;
    Json *versions = json_get(manifest, "versions");
    Json *entry = NULL;
    for (int i = 0; versions != NULL && versions->kind == JSON_ARRAY && i < versions->count; i++) {
        const char *v = json_string(versions->items[i], "version");
        if (version[0] == '\0' || (v != NULL && strcmp(v, version) == 0)) entry = versions->items[i];
    }
    char source[1200];
    if (entry == NULL || json_string(entry, "version") == NULL || !archive_url(manifest, entry, source, sizeof(source))) {
        fprintf(stderr, "error: '%s' has no version %s\n", name, version[0] != '\0' ? version : "to download");
        json_free(manifest);
        return 0;
    }
    snprintf(version, version_size, "%s", json_string(entry, "version"));
    json_free(manifest);

    char archive[1200];
    join(archive, sizeof(archive), temp, "template.tar.gz");
    printf("Downloading %s %s\n", name, version);
    if (!download(source, archive, 1)) {
        fprintf(stderr, "error: could not download '%s'\n", name);
        return 0;
    }
    if (!make_folders(folder) || !extract(archive, folder)) {
        fprintf(stderr, "error: could not unpack '%s'\n", name);
        return 0;
    }
    return 1;
}

/* The folder of the template inside the package, from "templates" in its jabu.json. */
static int find_template(const char *package, const char *name, const char *wanted, char *out, size_t size) {
    char path[1200];
    join(path, sizeof(path), package, "jabu.json");
    Json *info = read_json(path, 1);
    Json *templates = info != NULL ? json_get(info, "templates") : NULL;
    if (templates == NULL || templates->kind != JSON_OBJECT || templates->count == 0) {
        fprintf(stderr, "error: the package '%s' has no templates (\"templates\" in its jabu.json)\n", name);
        json_free(info);
        return 0;
    }
    int chosen = -1;
    for (int i = 0; i < templates->count; i++) {
        if (wanted[0] == '\0' ? i == 0 : strcmp(templates->keys[i], wanted) == 0) chosen = i;
    }
    if (chosen < 0) {
        char list[1024] = "";
        for (int i = 0; i < templates->count; i++) {
            size_t used = strlen(list);
            snprintf(list + used, sizeof(list) - used, "%s%s:%s", i > 0 ? ", " : "", name, templates->keys[i]);
        }
        fprintf(stderr, "error: '%s' has no template called '%s'. It has: %s\n", name, wanted, list);
        json_free(info);
        return 0;
    }
    const Json *value = templates->items[chosen];
    const char *relative = value->kind == JSON_STRING ? value->text : NULL;
    if (relative == NULL || relative[0] == '/' || relative[0] == '\\' || strstr(relative, "..") != NULL ||
        strchr(relative, ':') != NULL) {
        fprintf(stderr, "error: the template '%s' of '%s' must be a folder inside the package, like \"./templates/bot/\"\n",
                templates->keys[chosen], name);
        json_free(info);
        return 0;
    }
    while (relative[0] == '.' && (relative[1] == '/' || relative[1] == '\\')) relative += 2;
    join(out, size, package, relative);
    size_t length = strlen(out);
    while (length > 1 && (out[length - 1] == '/' || out[length - 1] == '\\')) out[--length] = '\0';
    printf("Template %s:%s\n", name, templates->keys[chosen]);
    json_free(info);
    if (!folder_exists(out)) {
        fprintf(stderr, "error: the template folder %s is not in the package\n", relative);
        return 0;
    }
    return 1;
}

int command_init_template(const char *source, const char *destination) {
    setvbuf(stdout, NULL, _IONBF, 0);
    char here[1024];
    if (getcwd(here, (int)sizeof(here)) == NULL) return 1;
    char target[1100];
    if (destination != NULL) {
        join(target, sizeof(target), here, destination);
        if (!make_folders(target)) {
            fprintf(stderr, "error: could not create the folder %s\n", destination);
            return 1;
        }
    } else {
        snprintf(target, sizeof(target), "%s", here);
    }
    char project_path[1200];
    join(project_path, sizeof(project_path), target, "jabu.json");
    if (file_exists(project_path)) {
        fprintf(stderr, "error: there is already a jabu.json in %s\n", destination != NULL ? destination : "this folder");
        return 1;
    }

    char temp[1100] = "";
    char template_folder[1200];
    if (folder_exists(source)) {
        snprintf(template_folder, sizeof(template_folder), "%s", source);
    } else {
        /* "jup", "jup:bot", "jup@0.2.0", "jup@0.2.0:bot" */
        char name[64] = "";
        char version[32] = "";
        char wanted[64] = "";
        const char *colon = strchr(source, ':');
        const char *at = strchr(source, '@');
        size_t name_end = strlen(source);
        if (at != NULL && at - source < (ptrdiff_t)name_end) name_end = (size_t)(at - source);
        if (colon != NULL && colon - source < (ptrdiff_t)name_end) name_end = (size_t)(colon - source);
        if (name_end < sizeof(name)) {
            memcpy(name, source, name_end);
            name[name_end] = '\0';
        }
        if (at != NULL) {
            size_t end = colon != NULL && colon > at ? (size_t)(colon - at - 1) : strlen(at + 1);
            if (end < sizeof(version)) {
                memcpy(version, at + 1, end);
                version[end] = '\0';
            }
        }
        if (colon != NULL) snprintf(wanted, sizeof(wanted), "%s", colon + 1);
        if (!valid_name(name)) {
            fprintf(stderr, "error: '%s' is not a folder or a package name. Use 'jabu init jup', 'jabu init jup:bot' or 'jabu init ./my-template/'\n", source);
            return 1;
        }
        const char *home = home_folder();
        if (home != NULL) {
            snprintf(temp, sizeof(temp), "%s" DIR_SEPARATOR ".jabu" DIR_SEPARATOR "cache" DIR_SEPARATOR "init-%s", home, name);
        } else {
            join(temp, sizeof(temp), target, ".jabu-init");
        }
        remove_tree(temp);
        if (!make_folders(temp)) {
            fprintf(stderr, "error: could not create %s\n", temp);
            return 1;
        }
        char package[1200];
        join(package, sizeof(package), temp, "package");
        if (!fetch_package(name, version, sizeof(version), temp, package) ||
            !find_template(package, name, wanted, template_folder, sizeof(template_folder))) {
            remove_tree(temp);
            return 1;
        }
    }

    CopyTree state = { template_folder, target, 0, 0, 0 };
    copy_tree(template_folder, target, &state);
    if (temp[0] != '\0') remove_tree(temp);
    if (state.failed > 0) {
        fprintf(stderr, "error: %d files could not be copied\n", state.failed);
        return 1;
    }
    printf("Copied %d file%s", state.copied, state.copied == 1 ? "" : "s");
    if (state.kept > 0) printf(" (%d were already here and stayed as they were)", state.kept);
    printf("\n");

    /* The project gets the folder's name. */
    char name[64];
    name_from_folder(target, name, sizeof(name));
    Json *project = file_exists(project_path) ? read_json(project_path, 0) : NULL;
    if (project == NULL) project = new_project(target);
    json_set(project, "name", json_new_string(name));
    json_remove(project, "templates");
    if (!json_write_file(project, project_path)) {
        fprintf(stderr, "error: could not write %s\n", project_path);
        json_free(project);
        return 1;
    }
    char ignore_path[1200];
    join(ignore_path, sizeof(ignore_path), target, ".gitignore");
    if (!file_exists(ignore_path)) {
        FILE *out = fopen(ignore_path, "wb");
        if (out != NULL) {
            fputs("build/\njabu_modules/\n.env\n.env.*\n", out);
            fclose(out);
        }
    }

    Json *dependencies = json_get(project, "dependencies");
    int has_dependencies = dependencies != NULL && dependencies->kind == JSON_OBJECT && dependencies->count > 0;
    Json *scripts = json_get(project, "scripts");
    int has_start = scripts != NULL && json_string(scripts, "start") != NULL;
    int has_dev = scripts != NULL && json_string(scripts, "dev") != NULL;
    json_free(project);

    if (has_dependencies) {
        printf("\nInstalling the packages of the template\n");
        if (chdir(target) != 0 || command_install(0, NULL) != 0) return 1;
    }
    printf("\nReady! Now:\n");
    if (destination != NULL) printf("  cd %s\n", destination);
    printf("  %s\n", has_dev ? "jabu dev" : has_start ? "jabu start" : "jabu run");
    return 0;
}
