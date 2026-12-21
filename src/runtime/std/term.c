/* std/term: the terminal key by key, for menus, games and interfaces like Ink.
 *
 * term.start() turns off the line mode: keys arrive one at a time, nothing is echoed
 * and the cursor hides. The terminal always goes back to normal when the program ends,
 * even on an error or Ctrl+C, so a program never leaves the user's terminal broken.
 *
 * Linux and macOS use termios. Windows uses the console API, declared here by hand
 * like the rest of the runtime, so programs need no extra headers or libraries.
 */
#ifndef JABU_RUNTIME
#include "../editor.h"
#include "../gc.c"
#include "../text.c"
#include "core.c"
#endif

#include <signal.h>

#ifdef _WIN32
typedef struct {
    unsigned short type;        /* 1 is a key */
    unsigned short padding;
    int key_down;
    unsigned short repeat;
    unsigned short virtual_key;
    unsigned short scan_code;
    unsigned short character;   /* UTF-16 */
    unsigned long control;
} JabuInputRecord;              /* INPUT_RECORD with a KEY_EVENT_RECORD inside: 20 bytes */

typedef struct {
    short size_x, size_y;
    short cursor_x, cursor_y;
    unsigned short attributes;
    short left, top, right, bottom;
    short max_x, max_y;
} JabuScreenInfo;               /* CONSOLE_SCREEN_BUFFER_INFO */

void *GetStdHandle(unsigned long which);
int GetConsoleMode(void *handle, unsigned long *mode);
int SetConsoleMode(void *handle, unsigned long mode);
unsigned long WaitForSingleObject(void *handle, unsigned long milliseconds);
int ReadConsoleInputW(void *handle, JabuInputRecord *records, unsigned long length, unsigned long *read);
int GetConsoleScreenBufferInfo(void *handle, JabuScreenInfo *info);

static void *jabu_term_in = NULL;
static void *jabu_term_out = NULL;
static unsigned long jabu_term_in_mode = 0;
static unsigned long jabu_term_out_mode = 0;
static unsigned short jabu_term_surrogate = 0;
#else
#include <sys/ioctl.h>
#include <sys/select.h>
#include <termios.h>
#include <unistd.h>

static struct termios jabu_term_saved;
#endif

static bool jabu_term_on = false;
static bool jabu_term_console = false;   /* a real terminal, not a file or a pipe */
static bool jabu_term_hooked = false;
static bool jabu_term_capture = false;   /* Ctrl+C comes back as "ctrl+c" instead of ending the program */

static void jabu_std__term__stop_raw(void) {
    if (!jabu_term_on) return;
    jabu_term_on = false;
    fputs("\033[0m\033[?25h", stdout);    /* normal colors, cursor back */
    fflush(stdout);
#ifdef _WIN32
    if (jabu_term_console) {
        SetConsoleMode(jabu_term_in, jabu_term_in_mode);
        SetConsoleMode(jabu_term_out, jabu_term_out_mode);
    }
#else
    if (jabu_term_console) tcsetattr(0, TCSAFLUSH, &jabu_term_saved);
#endif
}

static void jabu_term_on_signal(int number) {
    jabu_std__term__stop_raw();
    signal(number, SIG_DFL);
    raise(number);
}

static void jabu_std__term__start_raw(void) {
    if (jabu_term_on) return;
    if (!jabu_term_hooked) {
        jabu_term_hooked = true;
        atexit(jabu_std__term__stop_raw);
        signal(SIGTERM, jabu_term_on_signal);
        signal(SIGINT, jabu_term_on_signal);
#ifndef _WIN32
        signal(SIGHUP, jabu_term_on_signal);
#endif
    }
#ifdef _WIN32
    jabu_term_in = GetStdHandle((unsigned long)-10);
    jabu_term_out = GetStdHandle((unsigned long)-11);
    jabu_term_console = GetConsoleMode(jabu_term_in, &jabu_term_in_mode) != 0;
    if (jabu_term_console) {
        /* no line mode (2), no echo (4) and Ctrl+C as a key (1) */
        SetConsoleMode(jabu_term_in, jabu_term_in_mode & ~(1UL | 2UL | 4UL));
    }
    if (GetConsoleMode(jabu_term_out, &jabu_term_out_mode)) {
        SetConsoleMode(jabu_term_out, jabu_term_out_mode | 1UL | 4UL);   /* colors and cursor codes */
    }
#else
    jabu_term_console = isatty(0) && tcgetattr(0, &jabu_term_saved) == 0;
    if (jabu_term_console) {
        struct termios raw = jabu_term_saved;
        raw.c_lflag &= ~(tcflag_t)(ECHO | ICANON | ISIG | IEXTEN);
        raw.c_iflag &= ~(tcflag_t)(IXON | ICRNL);
        raw.c_cc[VMIN] = 1;
        raw.c_cc[VTIME] = 0;
        tcsetattr(0, TCSAFLUSH, &raw);
    }
#endif
    jabu_term_on = true;
    fputs("\033[?25l", stdout);            /* hide the cursor */
    fflush(stdout);
}

static void jabu_std__term__capture_raw(void) {
    jabu_term_capture = true;
}

static bool jabu_std__term__is_terminal_raw(void) {
#ifdef _WIN32
    unsigned long mode;
    return GetConsoleMode(GetStdHandle((unsigned long)-10), &mode) != 0;
#else
    return isatty(0) && isatty(1);
#endif
}

static void jabu_std__term__write_raw(const char *text) {
    fputs(text, stdout);
    fflush(stdout);
}

static int64_t jabu_term_size(bool wide) {
#ifdef _WIN32
    JabuScreenInfo info;
    if (GetConsoleScreenBufferInfo(GetStdHandle((unsigned long)-11), &info)) {
        return wide ? info.right - info.left + 1 : info.bottom - info.top + 1;
    }
#else
    struct winsize size;
    if (ioctl(1, TIOCGWINSZ, &size) == 0 && size.ws_col > 0) return wide ? size.ws_col : size.ws_row;
#endif
    const char *env = getenv(wide ? "COLUMNS" : "LINES");
    int64_t value = env != NULL ? atoi(env) : 0;
    return value > 0 ? value : (wide ? 80 : 24);
}

static int64_t jabu_std__term__width_raw(void) {
    return jabu_term_size(true);
}

static int64_t jabu_std__term__height_raw(void) {
    return jabu_term_size(false);
}

/* What a key is called: "up", "enter", "ctrl+a", or the character itself. */
static const char *jabu_term_name(int code) {
    if (code == 3) {
        if (!jabu_term_capture) {
            jabu_std__term__stop_raw();
            exit(130);
        }
        return "ctrl+c";
    }
    if (code == '\r' || code == '\n') return "enter";
    if (code == '\t') return "tab";
    if (code == 127 || code == 8) return "backspace";
    if (code == 27) return "escape";
    if (code == ' ') return "space";
    if (code >= 1 && code <= 26) {
        char name[8];
        snprintf(name, sizeof(name), "ctrl+%c", 'a' + code - 1);
        return jabu_str_part(name, strlen(name));
    }
    return NULL;
}

#ifdef _WIN32
static const char *jabu_term_utf8(unsigned long code) {
    char out[5];
    size_t length;
    if (code < 0x80) {
        out[0] = (char)code;
        length = 1;
    } else if (code < 0x800) {
        out[0] = (char)(0xC0 | (code >> 6));
        out[1] = (char)(0x80 | (code & 0x3F));
        length = 2;
    } else if (code < 0x10000) {
        out[0] = (char)(0xE0 | (code >> 12));
        out[1] = (char)(0x80 | ((code >> 6) & 0x3F));
        out[2] = (char)(0x80 | (code & 0x3F));
        length = 3;
    } else {
        out[0] = (char)(0xF0 | (code >> 18));
        out[1] = (char)(0x80 | ((code >> 12) & 0x3F));
        out[2] = (char)(0x80 | ((code >> 6) & 0x3F));
        out[3] = (char)(0x80 | (code & 0x3F));
        length = 4;
    }
    return jabu_str_part(out, length);
}
#endif

static int jabu_term_pending = -1;   /* a byte read too early, after an Escape */

/* Waits up to the given milliseconds (-1 for ever) for one byte. Returns -1 when none came. */
static int jabu_term_byte(int64_t milliseconds) {
    if (jabu_term_pending >= 0) {
        int c = jabu_term_pending;
        jabu_term_pending = -1;
        return c;
    }
#ifdef _WIN32
    (void)milliseconds;
    int c = getchar();
    return c == EOF ? -2 : c;
#else
    if (milliseconds >= 0) {
        fd_set ready;
        FD_ZERO(&ready);
        FD_SET(0, &ready);
        struct timeval wait = { (time_t)(milliseconds / 1000), (suseconds_t)((milliseconds % 1000) * 1000) };
        if (select(1, &ready, NULL, NULL, &wait) <= 0) return -1;
    }
    unsigned char c;
    ssize_t got = read(0, &c, 1);
    if (got == 0) return -2;   /* the input ended */
    return got == 1 ? c : -1;
#endif
}

/* The keys that come as bytes: a terminal on Linux and macOS, or any pipe. */
static const char *jabu_term_read_bytes(int64_t milliseconds) {
    int c = jabu_term_byte(milliseconds);
    if (c == -1) return "";
    if (c == -2) return "eof";   /* the input ended: a pipe or a file, never a person typing */

    if (c == 27) {
        /* alone it is Escape; followed by [ or O it is an arrow or another special key */
        int next = jabu_term_byte(30);
        if (next != '[' && next != 'O') {
            if (next >= 0) jabu_term_pending = next;   /* the next key, not part of this one */
            return "escape";
        }
        char sequence[16];
        int length = 0;
        int last;
        do {
            last = jabu_term_byte(30);
            if (last < 0) break;
            if (length < 15) sequence[length++] = (char)last;
        } while (!(last >= 0x40 && last <= 0x7E));
        sequence[length] = '\0';
        switch (last) {
            case 'A': return "up";
            case 'B': return "down";
            case 'C': return "right";
            case 'D': return "left";
            case 'H': return "home";
            case 'F': return "end";
            case 'Z': return "shift+tab";
            case '~':
                if (strcmp(sequence, "3~") == 0) return "delete";
                if (strcmp(sequence, "5~") == 0) return "page_up";
                if (strcmp(sequence, "6~") == 0) return "page_down";
                if (strcmp(sequence, "1~") == 0 || strcmp(sequence, "7~") == 0) return "home";
                if (strcmp(sequence, "4~") == 0 || strcmp(sequence, "8~") == 0) return "end";
                return "";
            default:
                return "";
        }
    }

    const char *name = jabu_term_name(c);
    if (name != NULL) return name;

    /* a letter, maybe with accent or an emoji: one to four UTF-8 bytes */
    char bytes[4] = { (char)c, 0, 0, 0 };
    int length = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;
    for (int i = 1; i < length; i++) {
        int more = jabu_term_byte(30);
        if (more < 0) {
            length = i;
            break;
        }
        bytes[i] = (char)more;
    }
    return jabu_str_part(bytes, (size_t)length);
}

#ifdef _WIN32
static const char *jabu_term_read_console(int64_t milliseconds) {
    for (;;) {
        unsigned long wait = milliseconds < 0 ? 0xFFFFFFFFUL : (unsigned long)milliseconds;
        if (WaitForSingleObject(jabu_term_in, wait) != 0) return "";
        JabuInputRecord record;
        unsigned long read = 0;
        if (!ReadConsoleInputW(jabu_term_in, &record, 1, &read) || read == 0) return "";
        if (record.type != 1 || !record.key_down) continue;   /* mouse, resize, key released */

        switch (record.virtual_key) {
            case 0x26: return "up";
            case 0x28: return "down";
            case 0x25: return "left";
            case 0x27: return "right";
            case 0x24: return "home";
            case 0x23: return "end";
            case 0x2E: return "delete";
            case 0x21: return "page_up";
            case 0x22: return "page_down";
            case 0x09: return (record.control & 0x10) ? "shift+tab" : "tab";
            default: break;
        }
        unsigned short ch = record.character;
        if (ch == 0) continue;   /* Shift, Ctrl and Alt alone */
        if (ch >= 0xD800 && ch <= 0xDBFF) {
            jabu_term_surrogate = ch;   /* the first half of an emoji */
            continue;
        }
        if (ch >= 0xDC00 && ch <= 0xDFFF && jabu_term_surrogate != 0) {
            unsigned long code = 0x10000 + (((unsigned long)jabu_term_surrogate - 0xD800) << 10) + (ch - 0xDC00);
            jabu_term_surrogate = 0;
            return jabu_term_utf8(code);
        }
        const char *name = jabu_term_name(ch);
        if (name != NULL) return name;
        return jabu_term_utf8(ch);
    }
}
#endif

static const char *jabu_std__term__key_raw(int64_t milliseconds) {
    fflush(stdout);
#ifdef _WIN32
    if (jabu_term_on && jabu_term_console) return jabu_term_read_console(milliseconds);
#endif
    return jabu_term_read_bytes(milliseconds);
}
