/* std/ws: WebSocket client (ws:// and wss://).
 *
 * Linux and Termux: TCP sockets, and for wss:// the system OpenSSL, loaded with dlopen when the
 * first wss:// connection opens, so programs that do not use it need nothing.
 * Windows: WinHTTP, which comes with Windows and does WebSocket and TLS by itself.
 *
 * There are no threads in Jabu, so receive() waits at most the time it is given and then answers
 * "timeout". A bot can send its heartbeat between two calls. */
#ifndef JABU_RUNTIME
#include "../editor.h"
#include "../gc.c"
#include "../text.c"
#include "core.c"
#endif

JABU_STD_ERRORS(ws)

#define JABU_WS_MAX 64
#define JABU_WS_MAX_MESSAGE (16 * 1024 * 1024)

/* What receive_raw gives the Jabu side: "text\n<message>", "close\n<code>\n<reason>" or "timeout\n". */
static const char *jabu_ws_answer(const char *kind, const char *text, size_t length) {
    size_t kind_length = strlen(kind);
    char *out = jabu_alloc(kind_length + length + 2);
    memcpy(out, kind, kind_length);
    out[kind_length] = '\n';
    if (length > 0) memcpy(out + kind_length + 1, text, length);
    out[kind_length + 1 + length] = '\0';
    return out;
}

static const char *jabu_ws_close_answer(int code, const char *reason, size_t length) {
    char head[16];
    snprintf(head, sizeof(head), "%d\n", code);
    size_t head_length = strlen(head);
    char *body = jabu_alloc(head_length + length + 1);
    memcpy(body, head, head_length);
    if (length > 0) memcpy(body + head_length, reason, length);
    body[head_length + length] = '\0';
    return jabu_ws_answer("close", body, head_length + length);
}

/* ws://host:port/path -> parts. Returns false if the address is not a WebSocket address. */
static bool jabu_ws_parse_url(const char *url, bool *secure, char *host, size_t host_size, int *port,
                              char *path, size_t path_size) {
    const char *rest;
    if (strncmp(url, "wss://", 6) == 0) {
        *secure = true;
        rest = url + 6;
        *port = 443;
    } else if (strncmp(url, "ws://", 5) == 0) {
        *secure = false;
        rest = url + 5;
        *port = 80;
    } else {
        return false;
    }
    size_t host_length = strcspn(rest, ":/?");
    if (host_length == 0 || host_length >= host_size) return false;
    memcpy(host, rest, host_length);
    host[host_length] = '\0';
    rest += host_length;
    if (*rest == ':') {
        *port = atoi(rest + 1);
        if (*port <= 0 || *port > 65535) return false;
        rest += 1 + strspn(rest + 1, "0123456789");
    }
    if (*rest == '\0') rest = "/";
    if (*rest == '?') {
        snprintf(path, path_size, "/%s", rest);
    } else {
        snprintf(path, path_size, "%s", rest);
    }
    return true;
}

#ifdef _WIN32
/* ---------------------------------------------------------------- Windows: WinHTTP */

typedef void (*JabuWinHttpCallback)(void *handle, uintptr_t context, unsigned long status, void *info,
                                    unsigned long length);
static void *(*jabu_winhttp_open)(const wchar_t *, unsigned long, const wchar_t *, const wchar_t *, unsigned long);
static JabuWinHttpCallback (*jabu_winhttp_set_callback)(void *, JabuWinHttpCallback, unsigned long, uintptr_t);
static void *(*jabu_winhttp_connect)(void *, const wchar_t *, unsigned short, unsigned long);
static void *(*jabu_winhttp_open_request)(void *, const wchar_t *, const wchar_t *, const wchar_t *,
                                          const wchar_t *, const wchar_t **, unsigned long);
static int (*jabu_winhttp_set_option)(void *, unsigned long, void *, unsigned long);
static int (*jabu_winhttp_send_request)(void *, const wchar_t *, unsigned long, void *, unsigned long,
                                        unsigned long, uintptr_t);
static int (*jabu_winhttp_receive_response)(void *, void *);
static int (*jabu_winhttp_query_headers)(void *, unsigned long, const wchar_t *, void *, unsigned long *,
                                         unsigned long *);
static void *(*jabu_winhttp_complete_upgrade)(void *, uintptr_t);
static unsigned long (*jabu_winhttp_ws_send)(void *, int, void *, unsigned long);
static unsigned long (*jabu_winhttp_ws_receive)(void *, void *, unsigned long, unsigned long *, int *);
static unsigned long (*jabu_winhttp_ws_close)(void *, unsigned short, void *, unsigned long);
static unsigned long (*jabu_winhttp_ws_query_close)(void *, unsigned short *, void *, unsigned long, unsigned long *);
static int (*jabu_winhttp_close_handle)(void *);

void *LoadLibraryA(const char *name);
typedef void (*JabuWinProc)(void);
JabuWinProc GetProcAddress(void *library, const char *name);
void *CreateEventA(void *attributes, int manual_reset, int initial_state, const char *name);
int SetEvent(void *event);
int ResetEvent(void *event);
unsigned long WaitForSingleObject(void *handle, unsigned long milliseconds);
int CloseHandle(void *handle);
unsigned long GetLastError(void);
int MultiByteToWideChar(unsigned int code_page, unsigned long flags, const char *text, int length,
                        wchar_t *out, int out_length);

#define JABU_WH_CALLBACK_SENDREQUEST_COMPLETE 0x00400000ul
#define JABU_WH_CALLBACK_HEADERS_AVAILABLE 0x00020000ul
#define JABU_WH_CALLBACK_READ_COMPLETE 0x00080000ul
#define JABU_WH_CALLBACK_WRITE_COMPLETE 0x00100000ul
#define JABU_WH_CALLBACK_REQUEST_ERROR 0x00200000ul
#define JABU_WH_CALLBACK_CLOSE_COMPLETE 0x02000000ul
#define JABU_WH_RECEIVE_OPERATION 1

typedef struct {
    unsigned long bytes;
    int type;   /* 0 binary, 1 binary fragment, 2 text, 3 text fragment, 4 close */
} JabuWinWsStatus;

typedef struct {
    uintptr_t result;
    unsigned long error;
    int operation;
} JabuWinWsAsync;

typedef struct {
    bool used;
    bool closed;
    void *session;
    void *connection;
    void *request;
    void *socket;
    void *read_event;     /* set when a receive finishes */
    void *other_event;    /* set when anything else finishes */
    volatile unsigned long read_status;
    volatile unsigned long other_status;
    volatile unsigned long read_error;
    volatile unsigned long other_error;
    JabuWinWsStatus read_info;
    bool reading;         /* a receive is waiting for data */
    char *buffer;
    size_t length;
    size_t capacity;
} JabuWs;

static JabuWs jabu_ws_list[JABU_WS_MAX];
static bool jabu_winhttp_loaded = false;

static bool jabu_load_winhttp(void) {
    if (jabu_winhttp_loaded) return true;
    void *library = LoadLibraryA("winhttp.dll");
    if (library == NULL) return false;
#define JABU_WH(name, symbol) name = (__typeof__(name))GetProcAddress(library, symbol); if (name == NULL) return false
    JABU_WH(jabu_winhttp_open, "WinHttpOpen");
    JABU_WH(jabu_winhttp_set_callback, "WinHttpSetStatusCallback");
    JABU_WH(jabu_winhttp_connect, "WinHttpConnect");
    JABU_WH(jabu_winhttp_open_request, "WinHttpOpenRequest");
    JABU_WH(jabu_winhttp_set_option, "WinHttpSetOption");
    JABU_WH(jabu_winhttp_send_request, "WinHttpSendRequest");
    JABU_WH(jabu_winhttp_receive_response, "WinHttpReceiveResponse");
    JABU_WH(jabu_winhttp_query_headers, "WinHttpQueryHeaders");
    JABU_WH(jabu_winhttp_complete_upgrade, "WinHttpWebSocketCompleteUpgrade");
    JABU_WH(jabu_winhttp_ws_send, "WinHttpWebSocketSend");
    JABU_WH(jabu_winhttp_ws_receive, "WinHttpWebSocketReceive");
    JABU_WH(jabu_winhttp_ws_close, "WinHttpWebSocketClose");
    JABU_WH(jabu_winhttp_ws_query_close, "WinHttpWebSocketQueryCloseStatus");
    JABU_WH(jabu_winhttp_close_handle, "WinHttpCloseHandle");
#undef JABU_WH
    jabu_winhttp_loaded = true;
    return true;
}

/* Runs on a WinHTTP thread: it only copies numbers and wakes the program up. */
static void jabu_winhttp_callback(void *handle, uintptr_t context, unsigned long status, void *info,
                                  unsigned long length) {
    (void)handle;
    (void)length;
    if (context == 0 || context > JABU_WS_MAX) return;
    JabuWs *ws = &jabu_ws_list[context - 1];
    if (status == JABU_WH_CALLBACK_READ_COMPLETE && info != NULL) {
        ws->read_info = *(JabuWinWsStatus *)info;
        ws->read_status = status;
        SetEvent(ws->read_event);
    } else if (status == JABU_WH_CALLBACK_REQUEST_ERROR && info != NULL) {
        JabuWinWsAsync *failure = (JabuWinWsAsync *)info;
        if (ws->socket != NULL && failure->operation == JABU_WH_RECEIVE_OPERATION) {
            ws->read_error = failure->error;
            ws->read_status = status;
            SetEvent(ws->read_event);
        } else {
            ws->other_error = failure->error;
            ws->other_status = status;
            SetEvent(ws->other_event);
        }
    } else if (status == JABU_WH_CALLBACK_SENDREQUEST_COMPLETE || status == JABU_WH_CALLBACK_HEADERS_AVAILABLE ||
               status == JABU_WH_CALLBACK_WRITE_COMPLETE || status == JABU_WH_CALLBACK_CLOSE_COMPLETE) {
        ws->other_status = status;
        SetEvent(ws->other_event);
    }
}

/* Waits for the step that was just started. */
static bool jabu_ws_wait_other(JabuWs *ws, unsigned long expected, const char *step) {
    if (WaitForSingleObject(ws->other_event, 30000) != 0) {
        jabu_std_fail(jabu_concat_n(3, "the server took too long to answer (", step, ")"));
        return false;
    }
    if (ws->other_status != expected) {
        char code[32];
        snprintf(code, sizeof(code), "%lu", ws->other_error);
        jabu_std_fail(jabu_concat_n(4, "could not ", step, ", Windows error ", code));
        return false;
    }
    return true;
}

static wchar_t *jabu_wide(const char *text) {
    int length = MultiByteToWideChar(65001, 0, text, -1, NULL, 0);
    wchar_t *out = (wchar_t *)jabu_alloc(sizeof(wchar_t) * (size_t)(length > 0 ? length : 1));
    if (length <= 0) {
        out[0] = 0;
        return out;
    }
    MultiByteToWideChar(65001, 0, text, -1, out, length);
    return out;
}

static void jabu_ws_free(JabuWs *ws) {
    if (ws->socket != NULL) jabu_winhttp_close_handle(ws->socket);
    if (ws->request != NULL) jabu_winhttp_close_handle(ws->request);
    if (ws->connection != NULL) jabu_winhttp_close_handle(ws->connection);
    if (ws->session != NULL) jabu_winhttp_close_handle(ws->session);
    /* The events stay: a late callback may still set them. */
    ws->socket = ws->request = ws->connection = ws->session = NULL;
    ws->used = false;
}

static int64_t jabu_std__ws__connect_raw(const char *url, const char *headers) {
    jabu_std_ok();
    bool secure;
    char host[256];
    char path[2048];
    int port;
    if (!jabu_ws_parse_url(url, &secure, host, sizeof(host), &port, path, sizeof(path))) {
        jabu_std_fail(jabu_concat_n(3, "'", url, "' is not a WebSocket address (it starts with ws:// or wss://)"));
        return -1;
    }
    if (!jabu_load_winhttp()) {
        jabu_std_fail("could not load winhttp.dll");
        return -1;
    }
    int slot = -1;
    for (int i = 0; i < JABU_WS_MAX && slot < 0; i++) {
        if (!jabu_ws_list[i].used) slot = i;
    }
    if (slot < 0) {
        jabu_std_fail("too many WebSocket connections open at once");
        return -1;
    }
    JabuWs *ws = &jabu_ws_list[slot];
    void *read_event = ws->read_event != NULL ? ws->read_event : CreateEventA(NULL, 0, 0, NULL);
    void *other_event = ws->other_event != NULL ? ws->other_event : CreateEventA(NULL, 0, 0, NULL);
    memset(ws, 0, sizeof(*ws));
    ws->used = true;
    ws->read_event = read_event;
    ws->other_event = other_event;
    ResetEvent(ws->read_event);
    ResetEvent(ws->other_event);
    uintptr_t context = (uintptr_t)slot + 1;

    /* 4 = automatic proxy (Windows 8.1 and later), 0x10000000 = asynchronous */
    ws->session = jabu_winhttp_open(jabu_wide("jabu"), 4, NULL, NULL, 0x10000000ul);
    if (ws->session == NULL) ws->session = jabu_winhttp_open(jabu_wide("jabu"), 0, NULL, NULL, 0x10000000ul);
    if (ws->session == NULL) {
        jabu_std_fail("could not start WinHTTP");
        jabu_ws_free(ws);
        return -1;
    }
    jabu_winhttp_set_callback(ws->session, jabu_winhttp_callback, 0xFFFFFFFFul, 0);
    ws->connection = jabu_winhttp_connect(ws->session, jabu_wide(host), (unsigned short)port, 0);
    ws->request = ws->connection == NULL ? NULL
        : jabu_winhttp_open_request(ws->connection, jabu_wide("GET"), jabu_wide(path), NULL, NULL, NULL,
                                    secure ? 0x00800000ul : 0);
    if (ws->request == NULL) {
        jabu_std_fail(jabu_concat_n(2, "could not connect to ", host));
        jabu_ws_free(ws);
        return -1;
    }
    jabu_winhttp_set_option(ws->request, 45, &context, sizeof(context));   /* the context of the callback */
    jabu_winhttp_set_option(ws->request, 114, NULL, 0);                    /* upgrade to WebSocket */

    /* "Name: value\n" lines become "Name: value\r\n" */
    size_t header_length = strlen(headers);
    char *crlf = jabu_alloc(header_length * 2 + 1);
    size_t at = 0;
    for (size_t i = 0; i < header_length; i++) {
        if (headers[i] == '\n') crlf[at++] = '\r';
        crlf[at++] = headers[i];
    }
    crlf[at] = '\0';
    if (!jabu_winhttp_send_request(ws->request, at > 0 ? jabu_wide(crlf) : NULL, at > 0 ? 0xFFFFFFFFul : 0,
                                   NULL, 0, 0, context) ||
        !jabu_ws_wait_other(ws, JABU_WH_CALLBACK_SENDREQUEST_COMPLETE, jabu_concat("connect to ", host))) {
        if (!jabu_std_failed) jabu_std_fail(jabu_concat("could not connect to ", host));
        jabu_ws_free(ws);
        return -1;
    }
    if (!jabu_winhttp_receive_response(ws->request, NULL) ||
        !jabu_ws_wait_other(ws, JABU_WH_CALLBACK_HEADERS_AVAILABLE, "read the answer")) {
        if (!jabu_std_failed) jabu_std_fail(jabu_concat(host, " did not answer"));
        jabu_ws_free(ws);
        return -1;
    }
    unsigned long status = 0;
    unsigned long size = sizeof(status);
    /* 19 = status code, 0x20000000 = as a number */
    jabu_winhttp_query_headers(ws->request, 19 | 0x20000000ul, NULL, &status, &size, NULL);
    if (status != 101) {
        char code[16];
        snprintf(code, sizeof(code), "%lu", status);
        jabu_std_fail(jabu_concat_n(4, host, " answered ", code, " instead of opening a WebSocket"));
        jabu_ws_free(ws);
        return -1;
    }
    ws->socket = jabu_winhttp_complete_upgrade(ws->request, context);
    jabu_winhttp_close_handle(ws->request);
    ws->request = NULL;
    if (ws->socket == NULL) {
        jabu_std_fail("could not open the WebSocket");
        jabu_ws_free(ws);
        return -1;
    }
    ws->capacity = 64 * 1024;
    ws->buffer = malloc(ws->capacity);
    return slot;
}

static JabuWs *jabu_ws_get(int64_t id) {
    if (id < 0 || id >= JABU_WS_MAX || !jabu_ws_list[id].used) {
        jabu_std_fail("this WebSocket is closed");
        return NULL;
    }
    return &jabu_ws_list[id];
}

static void jabu_std__ws__send_raw(int64_t id, const char *text) {
    jabu_std_ok();
    JabuWs *ws = jabu_ws_get(id);
    if (ws == NULL) return;
    if (ws->closed) {
        jabu_std_fail("this WebSocket is closed");
        return;
    }
    size_t length = strlen(text);
    ResetEvent(ws->other_event);
    /* 2 = a whole text message */
    unsigned long error = jabu_winhttp_ws_send(ws->socket, 2, (void *)text, (unsigned long)length);
    if (error != 0 || !jabu_ws_wait_other(ws, JABU_WH_CALLBACK_WRITE_COMPLETE, "send the message")) {
        if (!jabu_std_failed) {
            char code[32];
            snprintf(code, sizeof(code), "%lu", error);
            jabu_std_fail(jabu_concat("could not send the message, Windows error ", code));
        }
    }
}

static const char *jabu_std__ws__receive_raw(int64_t id, int64_t timeout) {
    jabu_std_ok();
    JabuWs *ws = jabu_ws_get(id);
    if (ws == NULL) return "";
    if (ws->closed) {
        jabu_std_fail("this WebSocket is closed");
        return "";
    }
    if (timeout < 0) timeout = 0;
    for (;;) {
        if (!ws->reading) {
            if (ws->length + 4096 > ws->capacity) {
                if (ws->capacity >= JABU_WS_MAX_MESSAGE) {
                    jabu_std_fail("the message is bigger than 16 MB");
                    return "";
                }
                ws->capacity *= 2;
                ws->buffer = realloc(ws->buffer, ws->capacity);
            }
            ResetEvent(ws->read_event);
            unsigned long error = jabu_winhttp_ws_receive(ws->socket, ws->buffer + ws->length,
                                                          (unsigned long)(ws->capacity - ws->length), NULL, NULL);
            if (error != 0) {
                char code[32];
                snprintf(code, sizeof(code), "%lu", error);
                jabu_std_fail(jabu_concat("the connection was lost, Windows error ", code));
                ws->closed = true;
                return "";
            }
            ws->reading = true;
        }
        if (WaitForSingleObject(ws->read_event, (unsigned long)timeout) != 0) {
            return jabu_ws_answer("timeout", "", 0);   /* the receive stays waiting for the next call */
        }
        ws->reading = false;
        if (ws->read_status != JABU_WH_CALLBACK_READ_COMPLETE) {
            char code[32];
            snprintf(code, sizeof(code), "%lu", ws->read_error);
            jabu_std_fail(jabu_concat("the connection was lost, Windows error ", code));
            ws->closed = true;
            return "";
        }
        ws->length += ws->read_info.bytes;
        int type = ws->read_info.type;
        if (type == 4) {
            unsigned short code = 1005;
            char reason[128];
            unsigned long reason_length = 0;
            jabu_winhttp_ws_query_close(ws->socket, &code, reason, sizeof(reason), &reason_length);
            ws->closed = true;
            return jabu_ws_close_answer(code, reason, reason_length);
        }
        if (type == 0 || type == 2) {
            const char *answer = jabu_ws_answer("text", ws->buffer, ws->length);
            ws->length = 0;
            return answer;
        }
        /* a fragment: keep reading the rest of the message, without waiting again */
    }
}

static void jabu_std__ws__close_raw(int64_t id) {
    jabu_std_ok();
    if (id < 0 || id >= JABU_WS_MAX || !jabu_ws_list[id].used) return;
    JabuWs *ws = &jabu_ws_list[id];
    if (!ws->closed && ws->socket != NULL) {
        ResetEvent(ws->other_event);
        if (jabu_winhttp_ws_close(ws->socket, 1000, NULL, 0) == 0) {
            WaitForSingleObject(ws->other_event, 2000);
        }
    }
    free(ws->buffer);
    ws->buffer = NULL;
    jabu_ws_free(ws);
}

#else
/* ---------------------------------------------------------------- Linux and Termux */

#include <dlfcn.h>
#include <netdb.h>
#include <poll.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>
#include <signal.h>
#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0   /* macOS: SIGPIPE is ignored in jabu_ws_open instead */
#define JABU_IGNORE_SIGPIPE 1
#endif

static int64_t jabu_ws_now_ms(void) {
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (int64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}

/* The OpenSSL functions this file uses, found by name in libssl. */
static struct {
    bool tried;
    bool ok;
    void *context;
    int (*init)(uint64_t, const void *);
    const void *(*method)(void);
    void *(*context_new)(const void *);
    int (*default_paths)(void *);
    void (*set_verify)(void *, int, void *);
    void *(*ssl_new)(void *);
    int (*set_fd)(void *, int);
    long (*control)(void *, int, long, void *);
    int (*set_host)(void *, const char *);
    int (*connect)(void *);
    int (*read)(void *, void *, int);
    int (*write)(void *, const void *, int);
    int (*pending)(const void *);
    int (*shutdown)(void *);
    void (*free)(void *);
    long (*verify_result)(const void *);
} jabu_tls;

static bool jabu_load_tls(void) {
    if (jabu_tls.tried) return jabu_tls.ok;
    jabu_tls.tried = true;
    /* On macOS, /usr/lib/libssl is LibreSSL and aborts when loaded, so only Homebrew's OpenSSL is tried. */
    const char *names[] = { "libssl.so.3", "libssl.so", "libssl.so.1.1",
                            "/opt/homebrew/opt/openssl@3/lib/libssl.3.dylib",
                            "/usr/local/opt/openssl@3/lib/libssl.3.dylib",
                            "/opt/local/lib/libssl.3.dylib", NULL };
    void *library = NULL;
    for (int i = 0; names[i] != NULL && library == NULL; i++) library = dlopen(names[i], RTLD_NOW);
    if (library == NULL) {
        const char *prefix = getenv("PREFIX");   /* Termux */
        if (prefix != NULL) library = dlopen(jabu_concat(prefix, "/lib/libssl.so.3"), RTLD_NOW);
    }
    if (library == NULL) return false;
#define JABU_TLS(field, symbol) *(void **)(&jabu_tls.field) = dlsym(library, symbol); if (jabu_tls.field == NULL) return false
    JABU_TLS(init, "OPENSSL_init_ssl");
    JABU_TLS(method, "TLS_client_method");
    JABU_TLS(context_new, "SSL_CTX_new");
    JABU_TLS(default_paths, "SSL_CTX_set_default_verify_paths");
    JABU_TLS(set_verify, "SSL_CTX_set_verify");
    JABU_TLS(ssl_new, "SSL_new");
    JABU_TLS(set_fd, "SSL_set_fd");
    JABU_TLS(control, "SSL_ctrl");
    JABU_TLS(set_host, "SSL_set1_host");
    JABU_TLS(connect, "SSL_connect");
    JABU_TLS(read, "SSL_read");
    JABU_TLS(write, "SSL_write");
    JABU_TLS(pending, "SSL_pending");
    JABU_TLS(shutdown, "SSL_shutdown");
    JABU_TLS(free, "SSL_free");
    JABU_TLS(verify_result, "SSL_get_verify_result");
#undef JABU_TLS
    jabu_tls.init(0, NULL);
    jabu_tls.context = jabu_tls.context_new(jabu_tls.method());
    if (jabu_tls.context == NULL) return false;
    jabu_tls.default_paths(jabu_tls.context);
    jabu_tls.set_verify(jabu_tls.context, 1, NULL);   /* check the certificate */
    jabu_tls.ok = true;
    return true;
}

typedef struct {
    bool used;
    bool closed;
    int fd;
    void *ssl;
    unsigned char *buffer;   /* bytes read but not used yet */
    size_t start;
    size_t length;
    size_t capacity;
} JabuWs;

static JabuWs jabu_ws_list[JABU_WS_MAX];

static long jabu_ws_io_read(JabuWs *ws, void *into, size_t size) {
    if (ws->ssl != NULL) return jabu_tls.read(ws->ssl, into, (int)(size > 0x7fffffff ? 0x7fffffff : size));
    return (long)recv(ws->fd, into, size, 0);
}

static bool jabu_ws_io_write(JabuWs *ws, const void *data, size_t size) {
    const unsigned char *at = data;
    while (size > 0) {
        long sent = ws->ssl != NULL ? jabu_tls.write(ws->ssl, at, (int)(size > 0x7fffffff ? 0x7fffffff : size))
                                    : (long)send(ws->fd, at, size, MSG_NOSIGNAL);
        if (sent <= 0) return false;
        at += sent;
        size -= (size_t)sent;
    }
    return true;
}

/* 1 when there is something to read, 0 when the time ran out, -1 on error. */
static int jabu_ws_wait(JabuWs *ws, int64_t timeout) {
    if (ws->length > 0) return 1;
    if (ws->ssl != NULL && jabu_tls.pending(ws->ssl) > 0) return 1;
    struct pollfd watch = { .fd = ws->fd, .events = POLLIN, .revents = 0 };
    int ready = poll(&watch, 1, timeout > 0x7fffffff ? 0x7fffffff : (int)timeout);
    return ready < 0 ? -1 : ready;
}

/* Reads more bytes into the buffer. False when the connection is gone. */
static bool jabu_ws_fill(JabuWs *ws, int64_t timeout) {
    if (ws->start > 0 && ws->length > 0) memmove(ws->buffer, ws->buffer + ws->start, ws->length);
    ws->start = 0;
    if (ws->length + 65536 > ws->capacity) {
        ws->capacity = ws->capacity * 2 + 65536;
        ws->buffer = realloc(ws->buffer, ws->capacity);
    }
    if (ws->ssl == NULL || jabu_tls.pending(ws->ssl) == 0) {
        struct pollfd watch = { .fd = ws->fd, .events = POLLIN, .revents = 0 };
        if (poll(&watch, 1, (int)timeout) <= 0) return false;
    }
    long got = jabu_ws_io_read(ws, ws->buffer + ws->length, ws->capacity - ws->length);
    if (got <= 0) return false;
    ws->length += (size_t)got;
    return true;
}

/* Waits (up to 30 s) until at least `count` bytes are in the buffer. */
static bool jabu_ws_need(JabuWs *ws, size_t count) {
    while (ws->length < count) {
        if (!jabu_ws_fill(ws, 30000)) return false;
    }
    return true;
}

static void jabu_ws_drop(JabuWs *ws, size_t count) {
    ws->start += count;
    ws->length -= count;
    if (ws->length == 0) ws->start = 0;
}

static void jabu_ws_random(unsigned char *out, size_t count) {
    FILE *random = fopen("/dev/urandom", "rb");
    size_t got = random != NULL ? fread(out, 1, count, random) : 0;
    if (random != NULL) fclose(random);
    for (size_t i = got; i < count; i++) out[i] = (unsigned char)(rand() ^ (int)time(NULL));
}

static void jabu_ws_base64(const unsigned char *data, size_t length, char *out) {
    static const char digits[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t at = 0;
    for (size_t i = 0; i < length; i += 3) {
        unsigned value = (unsigned)data[i] << 16;
        if (i + 1 < length) value |= (unsigned)data[i + 1] << 8;
        if (i + 2 < length) value |= data[i + 2];
        out[at++] = digits[(value >> 18) & 63];
        out[at++] = digits[(value >> 12) & 63];
        out[at++] = i + 1 < length ? digits[(value >> 6) & 63] : '=';
        out[at++] = i + 2 < length ? digits[value & 63] : '=';
    }
    out[at] = '\0';
}

/* Sends one frame. The client always masks what it sends. */
static bool jabu_ws_send_frame(JabuWs *ws, int opcode, const unsigned char *data, size_t length) {
    unsigned char head[14];
    size_t head_length = 0;
    head[head_length++] = (unsigned char)(0x80 | opcode);
    if (length < 126) {
        head[head_length++] = (unsigned char)(0x80 | length);
    } else if (length <= 0xffff) {
        head[head_length++] = 0x80 | 126;
        head[head_length++] = (unsigned char)(length >> 8);
        head[head_length++] = (unsigned char)length;
    } else {
        head[head_length++] = 0x80 | 127;
        for (int i = 7; i >= 0; i--) head[head_length++] = (unsigned char)((uint64_t)length >> (8 * i));
    }
    unsigned char mask[4];
    jabu_ws_random(mask, 4);
    memcpy(head + head_length, mask, 4);
    head_length += 4;
    unsigned char *frame = malloc(head_length + length + 1);
    if (frame == NULL) return false;
    memcpy(frame, head, head_length);
    for (size_t i = 0; i < length; i++) frame[head_length + i] = data[i] ^ mask[i & 3];
    bool ok = jabu_ws_io_write(ws, frame, head_length + length);
    free(frame);
    return ok;
}

static void jabu_ws_free(JabuWs *ws) {
    if (ws->ssl != NULL) {
        jabu_tls.shutdown(ws->ssl);
        jabu_tls.free(ws->ssl);
    }
    if (ws->fd >= 0) close(ws->fd);
    free(ws->buffer);
    memset(ws, 0, sizeof(*ws));
    ws->fd = -1;
}

static int jabu_ws_open_tcp(const char *host, int port, const char **problem) {
#ifdef JABU_IGNORE_SIGPIPE
    signal(SIGPIPE, SIG_IGN);
#endif
    char service[16];
    snprintf(service, sizeof(service), "%d", port);
    struct addrinfo hints;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    struct addrinfo *found = NULL;
    int failure = getaddrinfo(host, service, &hints, &found);
    if (failure != 0) {
        *problem = jabu_concat_n(3, "could not find ", host, jabu_concat(": ", gai_strerror(failure)));
        return -1;
    }
    int fd = -1;
    for (struct addrinfo *at = found; at != NULL && fd < 0; at = at->ai_next) {
        fd = socket(at->ai_family, at->ai_socktype, at->ai_protocol);
        if (fd < 0) continue;
        if (connect(fd, at->ai_addr, at->ai_addrlen) != 0) {
            close(fd);
            fd = -1;
        }
    }
    freeaddrinfo(found);
    if (fd < 0) *problem = jabu_concat_n(3, "could not connect to ", host, jabu_std_reason());
    return fd;
}

static int64_t jabu_std__ws__connect_raw(const char *url, const char *headers) {
    jabu_std_ok();
    bool secure;
    char host[256];
    char path[2048];
    int port;
    if (!jabu_ws_parse_url(url, &secure, host, sizeof(host), &port, path, sizeof(path))) {
        jabu_std_fail(jabu_concat_n(3, "'", url, "' is not a WebSocket address (it starts with ws:// or wss://)"));
        return -1;
    }
    if (secure && !jabu_load_tls()) {
#ifdef __APPLE__
        jabu_std_fail("wss:// needs OpenSSL, which was not found. Install it with: brew install openssl@3");
#else
        jabu_std_fail("wss:// needs OpenSSL, which was not found. Install it with: sudo apt install libssl3 "
                      "(on Termux: pkg install openssl)");
#endif
        return -1;
    }
    int slot = -1;
    for (int i = 0; i < JABU_WS_MAX && slot < 0; i++) {
        if (!jabu_ws_list[i].used) slot = i;
    }
    if (slot < 0) {
        jabu_std_fail("too many WebSocket connections open at once");
        return -1;
    }
    JabuWs *ws = &jabu_ws_list[slot];
    memset(ws, 0, sizeof(*ws));
    ws->fd = -1;
    ws->used = true;

    errno = 0;
    const char *problem = "";
    ws->fd = jabu_ws_open_tcp(host, port, &problem);
    if (ws->fd < 0) {
        jabu_std_fail(problem);
        jabu_ws_free(ws);
        return -1;
    }
    if (secure) {
        ws->ssl = jabu_tls.ssl_new(jabu_tls.context);
        jabu_tls.set_fd(ws->ssl, ws->fd);
        jabu_tls.control(ws->ssl, 55, 0, (void *)host);   /* the name the server is asked for (SNI) */
        jabu_tls.set_host(ws->ssl, host);                  /* the name the certificate must have */
        if (jabu_tls.connect(ws->ssl) != 1) {
            long result = jabu_tls.verify_result(ws->ssl);
            jabu_std_fail(result != 0
                ? jabu_concat_n(3, "the certificate of ", host, " is not valid")
                : jabu_concat_n(2, "could not open a secure connection to ", host));
            jabu_ws_free(ws);
            return -1;
        }
    }

    unsigned char key_bytes[16];
    char key[32];
    jabu_ws_random(key_bytes, sizeof(key_bytes));
    jabu_ws_base64(key_bytes, sizeof(key_bytes), key);
    char port_text[16] = "";
    if ((secure && port != 443) || (!secure && port != 80)) snprintf(port_text, sizeof(port_text), ":%d", port);
    size_t header_length = strlen(headers);
    char *crlf = jabu_alloc(header_length * 2 + 1);
    size_t at = 0;
    for (size_t i = 0; i < header_length; i++) {
        if (headers[i] == '\n') crlf[at++] = '\r';
        crlf[at++] = headers[i];
    }
    crlf[at] = '\0';
    const char *request = jabu_concat_n(10, "GET ", path, " HTTP/1.1\r\nHost: ", host, port_text,
        "\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: ", key,
        "\r\nSec-WebSocket-Version: 13\r\n", crlf, "\r\n");
    if (!jabu_ws_io_write(ws, request, strlen(request))) {
        jabu_std_fail(jabu_concat("could not talk to ", host));
        jabu_ws_free(ws);
        return -1;
    }

    /* The answer must be "HTTP/1.1 101". What comes after the empty line is already WebSocket. */
    char *end = NULL;
    while (end == NULL) {
        if (ws->length > 16384 || !jabu_ws_fill(ws, 30000)) {
            jabu_std_fail(jabu_concat(host, " did not answer the WebSocket request"));
            jabu_ws_free(ws);
            return -1;
        }
        for (size_t i = 3; i < ws->length && end == NULL; i++) {
            if (memcmp(ws->buffer + i - 3, "\r\n\r\n", 4) == 0) end = (char *)ws->buffer + i + 1;
        }
    }
    size_t head = (size_t)(end - (char *)ws->buffer);
    if (ws->length < 12 || memcmp(ws->buffer + 9, "101", 3) != 0) {
        size_t line = strcspn((char *)ws->buffer, "\r\n");
        jabu_std_fail(jabu_concat_n(3, host, " refused the WebSocket: ", jabu_str_part((char *)ws->buffer, line)));
        jabu_ws_free(ws);
        return -1;
    }
    jabu_ws_drop(ws, head);
    return slot;
}

static JabuWs *jabu_ws_get(int64_t id) {
    if (id < 0 || id >= JABU_WS_MAX || !jabu_ws_list[id].used || jabu_ws_list[id].closed) {
        jabu_std_fail("this WebSocket is closed");
        return NULL;
    }
    return &jabu_ws_list[id];
}

static void jabu_std__ws__send_raw(int64_t id, const char *text) {
    jabu_std_ok();
    JabuWs *ws = jabu_ws_get(id);
    if (ws == NULL) return;
    if (!jabu_ws_send_frame(ws, 1, (const unsigned char *)text, strlen(text))) {
        ws->closed = true;
        jabu_std_fail("could not send: the connection was lost");
    }
}

static const char *jabu_std__ws__receive_raw(int64_t id, int64_t timeout) {
    jabu_std_ok();
    JabuWs *ws = jabu_ws_get(id);
    if (ws == NULL) return "";
    if (timeout < 0) timeout = 0;
    int64_t deadline = jabu_ws_now_ms() + timeout;
    unsigned char *message = NULL;
    size_t message_length = 0;

    for (;;) {
        if (message == NULL) {
            /* Only the start of a message waits for the timeout. */
            int64_t left = deadline - jabu_ws_now_ms();
            int ready = jabu_ws_wait(ws, left < 0 ? 0 : left);
            if (ready == 0) return jabu_ws_answer("timeout", "", 0);
            if (ready < 0) {
                ws->closed = true;
                jabu_std_fail("the connection was lost");
                return "";
            }
        }
        if (!jabu_ws_need(ws, 2)) break;
        unsigned char *b = ws->buffer + ws->start;
        bool last = (b[0] & 0x80) != 0;
        int opcode = b[0] & 0x0f;
        bool masked = (b[1] & 0x80) != 0;
        uint64_t length = b[1] & 0x7f;
        size_t head = 2;
        if (length == 126) {
            if (!jabu_ws_need(ws, 4)) break;
            b = ws->buffer + ws->start;
            length = ((uint64_t)b[2] << 8) | b[3];
            head = 4;
        } else if (length == 127) {
            if (!jabu_ws_need(ws, 10)) break;
            b = ws->buffer + ws->start;
            length = 0;
            for (int i = 0; i < 8; i++) length = (length << 8) | b[2 + i];
            head = 10;
        }
        if (length > JABU_WS_MAX_MESSAGE || message_length + length > JABU_WS_MAX_MESSAGE) {
            free(message);
            ws->closed = true;
            jabu_std_fail("the message is bigger than 16 MB");
            return "";
        }
        size_t mask_at = head;
        if (masked) head += 4;
        if (!jabu_ws_need(ws, head + (size_t)length)) break;
        b = ws->buffer + ws->start;
        unsigned char *payload = b + head;
        if (masked) {
            for (uint64_t i = 0; i < length; i++) payload[i] ^= b[mask_at + (i & 3)];
        }

        if (opcode == 0x9) {            /* ping: answer pong and keep waiting */
            jabu_ws_send_frame(ws, 0xA, payload, (size_t)length);
            jabu_ws_drop(ws, head + (size_t)length);
            continue;
        }
        if (opcode == 0xA) {            /* pong */
            jabu_ws_drop(ws, head + (size_t)length);
            continue;
        }
        if (opcode == 0x8) {            /* close: answer it and tell the program */
            int code = length >= 2 ? (payload[0] << 8) | payload[1] : 1005;
            const char *answer = jabu_ws_close_answer(code, length > 2 ? (const char *)payload + 2 : "",
                                                      length > 2 ? (size_t)length - 2 : 0);
            unsigned char back[2] = { (unsigned char)(code >> 8), (unsigned char)code };
            jabu_ws_send_frame(ws, 0x8, back, length >= 2 ? 2 : 0);
            jabu_ws_drop(ws, head + (size_t)length);
            free(message);
            ws->closed = true;
            return answer;
        }
        /* text, binary or a continuation of one */
        unsigned char *bigger = realloc(message, message_length + (size_t)length + 1);
        if (bigger == NULL) break;
        message = bigger;
        memcpy(message + message_length, payload, (size_t)length);
        message_length += (size_t)length;
        jabu_ws_drop(ws, head + (size_t)length);
        if (last) {
            const char *answer = jabu_ws_answer("text", (const char *)message, message_length);
            free(message);
            return answer;
        }
    }
    free(message);
    ws->closed = true;
    jabu_std_fail("the connection was lost");
    return "";
}

static void jabu_std__ws__close_raw(int64_t id) {
    jabu_std_ok();
    if (id < 0 || id >= JABU_WS_MAX || !jabu_ws_list[id].used) return;
    JabuWs *ws = &jabu_ws_list[id];
    if (!ws->closed) {
        unsigned char normal[2] = { 0x03, 0xE8 };   /* 1000: closed normally */
        jabu_ws_send_frame(ws, 0x8, normal, 2);
    }
    jabu_ws_free(ws);
}
#endif
