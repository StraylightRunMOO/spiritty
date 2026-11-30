#include "net.h"
#include <atomic>
#include <chrono>
#include <cstdio>
#include <mutex>
#include <thread>
#include <vector>
struct Capture {
    std::mutex lock;
    std::vector<uint8_t> bytes;
    std::atomic<bool> eof{false};
};
static void capture(const uint8_t *bytes, size_t len, void *user) {
    auto *c = static_cast<Capture *>(user);
    if (!bytes) {
        c->eof = true;
        return;
    }
    std::lock_guard<std::mutex> guard(c->lock);
    c->bytes.insert(c->bytes.end(), bytes, bytes + len);
}
int main(int argc, char **argv) {
    if (argc != 3)
        return 2;
    Capture c;
    net_session *s = net_open(argv[1], capture, &c);
    if (!s) {
        std::fprintf(stderr, "backend unavailable: %s\n", net_backend_name());
        return 77;
    }
    net_resize(s, 80, 24);
    const uint8_t input[] = {0x41, 0xff, 0x42};
    net_send(s, input, sizeof input);
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (!c.eof && std::chrono::steady_clock::now() < deadline) {
        net_pump();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    net_close(s);
    if (!c.eof)
        return 3;
    FILE *f = std::fopen(argv[2], "wb");
    if (!f)
        return 4;
    std::fwrite(c.bytes.data(), 1, c.bytes.size(), f);
    std::fclose(f);
    return 0;
}
