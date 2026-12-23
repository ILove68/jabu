#ifndef JABU_TEST_H
#define JABU_TEST_H

/* jabu test [folder or file]: compiles and runs every .test.jabu file of the folder,
   and adds up the results. self is this jabu's path, and temp a folder to compile in.
   Gives the exit status: 0 only when everything passed. */
int command_test(const char *self, const char *temp, const char *path);

#endif
