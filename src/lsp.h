#ifndef JABU_LSP_H
#define JABU_LSP_H

/* "jabu lsp": serves an editor on stdin and stdout until it says exit.
   jabu is this program's own path, and temp a folder for scratch files. */
int lsp_main(const char *jabu, const char *temp);

#endif
