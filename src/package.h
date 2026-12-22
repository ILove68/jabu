#ifndef JABU_PACKAGE_H
#define JABU_PACKAGE_H

#include <stddef.h>

/* jabu init: creates jabu.json (and main.jabu) in the current folder. */
int command_init(void);

/* jabu init template [folder]: a new project from a template, of a package of the registry
   ("jup", "jup:bot") or of a folder ("./base/"). With folder, the project goes there. */
int command_init_template(const char *source, const char *destination);

/* jabu install [name[@version] ...]: with names, installs them and saves them in jabu.json.
   Without names, installs everything listed in jabu.json. */
int command_install(int count, char **names);

/* jabu remove name ...: removes packages from jabu_modules and jabu.json. */
int command_remove(int count, char **names);

/* The file that "import name" or "import "name/file"" means, inside jabu_modules,
   searching from folder upward. Returns a new string, or NULL if there is no such package. */
char *package_import_path(const char *folder, const char *path, int length);

/* Runs the script called name from the "scripts" of jabu.json, with extra arguments after it.
   found is 0 when there is no such script. self is this jabu's path. Gives the exit status. */
int package_script(const char *self, const char *name, int count, char **extra, int *found);

/* The names of the project's scripts, "start, test"; gives how many. */
int package_script_names(char *out, size_t size);

#endif
