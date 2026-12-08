/* One dedicated runtime worker. The pinned suspenders scheduler is process-
 * scoped, so concurrent sessions return NULL; terminals remain independent.
 * Channel handoffs and all Telnetty mutations run on the runtime thread. */
#define _GNU_SOURCE
#include "memento.h"
#define SUSPENDERS_IMPLEMENTATION
#define SUSPENDERS_NONBLOCKING_RUN
#include "suspenders.h"
#define TELNETTY_IMPLEMENTATION
#define TELNETTY_OPTIONS_IMPLEMENTATION
#include "net.h"
#include "telnetty_core.h"
#include "telnetty_options.h"
#include <netdb.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

typedef struct {
    uint8_t *bytes;
    size_t len;
} esc_net_chunk;
struct net_session {
    hose_t socket;
    pthread_t thread;
    pthread_mutex_t lock;
    _Atomic bool stop, ready;
    uint8_t *pending;
    size_t pending_len;
    uint32_t pending_size;
    telnetty_context_t *telnet;
    suspenders_chan_t *channel;
    net_on_bytes_fn callback;
    void *user;
    char uri[300];
    bool reader_done, writer_done, sending, poison_sent;
    esc_net_chunk chunk;
};
static pthread_mutex_t esc_runtime_lock = PTHREAD_MUTEX_INITIALIZER;
static bool esc_runtime_active;
static void esc_net_event(telnetty_context_t *ctx, telnetty_event_type_t kind,
                          const telnetty_event_data_union_t *ev, void *user) {
    (void)ctx;
    net_session *s = user;
    if (kind == TELNETTY_EVENT_DATA && ev && s->callback)
        s->callback(ev->data.data, ev->data.length, s->user);
}
static void esc_net_reader(void *arg) {
    net_session *s = arg;
    if (hose_dial(&s->socket, s->uri)) {
        atomic_store(&s->ready, true);
        telnetty_enable_naws(s->telnet);
        uint8_t bytes[8192];
        while (!atomic_load(&s->stop)) {
            ssize_t n = hose_read(&s->socket, bytes, sizeof bytes);
            if (n <= 0)
                break;
            telnetty_process(s->telnet, bytes, (size_t)n);
        }
    }
    if (s->callback)
        s->callback(NULL, 0, s->user);
    s->reader_done = true;
}
static void esc_net_sender(void *arg) {
    net_session *s = arg;
    suspenders_chan_send(s->channel, &s->chunk);
}
static void esc_net_writer(void *arg) {
    net_session *s = arg;
    esc_net_chunk chunk;
    while (suspenders_chan_recv(s->channel, &chunk)) {
        if (!chunk.bytes)
            break;
        size_t off = 0;
        while (off < chunk.len && !atomic_load(&s->stop)) {
            ssize_t n = hose_write(&s->socket, chunk.bytes + off, chunk.len - off);
            if (n <= 0)
                break;
            off += (size_t)n;
        }
        free(chunk.bytes);
        s->sending = false;
    }
    s->writer_done = true;
    s->sending = false;
}
static void *esc_net_worker(void *arg) {
    net_session *s = arg;
    suspenders_init(1, 128);
    hose_init(&s->socket, suspenders_ring(), NULL);
    s->socket.fd = -1;
    s->channel = suspenders_chan_create(sizeof(esc_net_chunk), 0);
    if (!s->channel) {
        s->reader_done = s->writer_done = true;
    } else {
        suspenders_spawn(esc_net_reader, s, SUSPENDERS_QOS_HIGH);
        suspenders_spawn(esc_net_writer, s, SUSPENDERS_QOS_NORMAL);
    }
    while (!s->reader_done || !s->writer_done) {
        if (atomic_load(&s->stop) && s->socket.fd >= 0)
            shutdown(s->socket.fd, SHUT_RDWR);
        pthread_mutex_lock(&s->lock);
        if (s->pending_len && atomic_load(&s->ready)) {
            telnetty_send(s->telnet, s->pending, s->pending_len);
            free(s->pending);
            s->pending = NULL;
            s->pending_len = 0;
        }
        if (s->pending_size && atomic_load(&s->ready)) {
            telnetty_send_window_size(s->telnet, (uint16_t)(s->pending_size >> 16),
                                      (uint16_t)s->pending_size);
            s->pending_size = 0;
        }
        pthread_mutex_unlock(&s->lock);
        if (!s->sending && !s->poison_sent) {
            telnetty_buffer_t *out = telnetty_get_output_buffer(s->telnet);
            if (atomic_load(&s->stop) || s->reader_done) {
                s->chunk = (esc_net_chunk){0};
                s->poison_sent = true;
                s->sending = true;
                suspenders_spawn(esc_net_sender, s, SUSPENDERS_QOS_NORMAL);
            } else if (atomic_load(&s->ready) && out && out->length) {
                s->chunk.bytes = malloc(out->length);
                s->chunk.len = out->length;
                if (s->chunk.bytes) {
                    memcpy(s->chunk.bytes, out->data, out->length);
                    telnetty_flush(s->telnet);
                    s->sending = true;
                    suspenders_spawn(esc_net_sender, s, SUSPENDERS_QOS_NORMAL);
                }
            }
        }
        suspenders_run();
        struct timespec pause = {0, 1000000};
        nanosleep(&pause, NULL);
    }
    suspenders_run();
    hose_close(&s->socket);
    memento_thread_heap_free(memento_thread_heap_get(), s->channel, sizeof *s->channel);
    if (suspenders_main_cr) {
        memento_thread_heap_free(memento_thread_heap_get(), suspenders_main_cr,
                                 sizeof *suspenders_main_cr);
        suspenders_main_cr = NULL;
        suspenders_running = NULL;
    }
    suspenders_shutdown();
    return NULL;
}
net_session *net_open(const char *uri, net_on_bytes_fn cb, void *user) {
    if (!uri || strncmp(uri, "tcp://", 6))
        return NULL;
    const char *colon = strrchr(uri + 6, ':');
    if (!colon || colon == uri + 6)
        return NULL;
    pthread_mutex_lock(&esc_runtime_lock);
    if (esc_runtime_active) {
        pthread_mutex_unlock(&esc_runtime_lock);
        return NULL;
    }
    /* The dependency aborts if io_uring is prohibited. Probe before starting. */
    struct io_uring probe;
    if (io_uring_queue_init(8, &probe, 0) < 0) {
        pthread_mutex_unlock(&esc_runtime_lock);
        return NULL;
    }
    io_uring_queue_exit(&probe);
    char host[256];
    size_t len = (size_t)(colon - (uri + 6));
    if (len >= sizeof host) {
        pthread_mutex_unlock(&esc_runtime_lock);
        return NULL;
    }
    memcpy(host, uri + 6, len);
    host[len] = 0;
    struct addrinfo hints = {0}, *res = NULL;
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(host, colon + 1, &hints, &res)) {
        pthread_mutex_unlock(&esc_runtime_lock);
        return NULL;
    }
    char address[INET_ADDRSTRLEN];
    inet_ntop(AF_INET, &((struct sockaddr_in *)res->ai_addr)->sin_addr, address, sizeof address);
    freeaddrinfo(res);
    net_session *s = calloc(1, sizeof *s);
    if (!s) {
        pthread_mutex_unlock(&esc_runtime_lock);
        return NULL;
    }
    snprintf(s->uri, sizeof s->uri, "tcp://%s:%s", address, colon + 1);
    s->callback = cb;
    s->user = user;
    pthread_mutex_init(&s->lock, NULL);
    s->telnet = telnetty_create(esc_net_event, s);
    if (!s->telnet || pthread_create(&s->thread, NULL, esc_net_worker, s)) {
        if (s->telnet)
            telnetty_destroy(s->telnet);
        pthread_mutex_destroy(&s->lock);
        free(s);
        s = NULL;
    }
    if (s)
        esc_runtime_active = true;
    pthread_mutex_unlock(&esc_runtime_lock);
    return s;
}
void net_send(net_session *s, const uint8_t *data, size_t len) {
    if (!s || !data || !len || atomic_load(&s->stop))
        return;
    pthread_mutex_lock(&s->lock);
    if (len <= 1024 * 1024 - s->pending_len) {
        void *p = realloc(s->pending, s->pending_len + len);
        if (p) {
            s->pending = p;
            memcpy(s->pending + s->pending_len, data, len);
            s->pending_len += len;
        }
    }
    pthread_mutex_unlock(&s->lock);
}
void net_resize(net_session *s, uint16_t cols, uint16_t rows) {
    if (s) {
        pthread_mutex_lock(&s->lock);
        s->pending_size = ((uint32_t)cols << 16) | rows;
        pthread_mutex_unlock(&s->lock);
    }
}
void net_close(net_session *s) {
    if (!s)
        return;
    atomic_store(&s->stop, true);
    pthread_join(s->thread, NULL);
    telnetty_destroy(s->telnet);
    free(s->pending);
    pthread_mutex_destroy(&s->lock);
    free(s);
    pthread_mutex_lock(&esc_runtime_lock);
    esc_runtime_active = false;
    pthread_mutex_unlock(&esc_runtime_lock);
}
const char *net_backend_name(void) { return "suspenders"; }
void net_pump(void) {}
