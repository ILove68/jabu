#ifndef JABU_PACKAGE_H
#define JABU_PACKAGE_H

/* jabu init: creates jabu.json (and main.jabu) in the current folder. */
int command_init(void);

/* jabu install [name[@version] ...]: with names, installs them and saves them in jabu.json.
   Without names, installs everything listed in jabu.json. */
int command_install(int count, char **names);

/* jabu remove name ...: removes packages from jabu_modules and jabu.json. */
int command_remove(int count, char **names);

/* The file that "import name" or "import "name/file"" means, inside jabu_modules,
   searching from folder upward. Returns a new string, or NULL if there is no such package. */
char *package_import_path(const char *folder, const char *path, int length);

#endif
