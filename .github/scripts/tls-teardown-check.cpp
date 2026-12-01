// Reproduces the MinGW-w64 problem that VectorPool works around (include/tools/VectorPool.h).
// With GCC 8 and winpthreads, a thread's emulated TLS block is freed before the thread's
// thread_local destructors run, so ~Pool() below reads freed memory when the worker exits.
// Under full page heap that read crashes the process. The Windows workflow expects the crash:
// it shows that page heap is in effect for the thread teardown test of texassolver-console.
#include <thread>
#include <vector>

struct Pool {
    std::vector<std::vector<float>> free_;
    Pool() : free_(4, std::vector<float>(64)) {}
};

static Pool& local() {
    static thread_local Pool pool;
    return pool;
}

int main() {
    std::thread worker([] { local().free_.emplace_back(64); });
    worker.join();
    return 0;
}
