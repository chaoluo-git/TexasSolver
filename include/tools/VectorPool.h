#ifndef TEXASSOLVER_VECTORPOOL_H
#define TEXASSOLVER_VECTORPOOL_H

#include <cstddef>
#include <utility>
#include <vector>
#if defined(__MINGW32__)
#include <pthread.h>
#endif

// Per-thread free list of float vectors. The solver recursion creates several short-lived
// vectors per tree node; reusing their storage avoids most malloc/free calls and the zero-fill
// of vectors whose elements are overwritten anyway. A vector released on another thread than
// the one that acquired it simply joins that thread's free list.
class VectorPool {
public:
    static VectorPool& local() {
#if defined(__MINGW32__)
        // MinGW-w64 with GCC 8 and winpthreads (the toolchain of the Qt 5.15 packages) frees a
        // thread's emulated TLS block before it runs the thread's thread_local destructors, so a
        // thread_local VectorPool would be destroyed from freed memory whenever a solving or an
        // OpenMP thread exits. Keep only a trivially destructible pointer in TLS and delete the
        // pool from a pthread key destructor, which receives the pointer itself.
        static thread_local VectorPool* pool = nullptr;
        if (pool == nullptr) {
            pool = new VectorPool;
            pthread_setspecific(threadExitKey(), pool);
        }
        return *pool;
#else
        static thread_local VectorPool pool;
        return pool;
#endif
    }

    // Vector of size n whose elements are unspecified: the caller must overwrite all of them.
    std::vector<float> acquire(std::size_t n) {
        if (free_.empty()) return std::vector<float>(n);
        std::vector<float> one_vector = std::move(free_.back());
        free_.pop_back();
        one_vector.resize(n);
        return one_vector;
    }

    // Vector of n zeros.
    std::vector<float> acquireZeroed(std::size_t n) {
        if (free_.empty()) return std::vector<float>(n);
        std::vector<float> one_vector = std::move(free_.back());
        free_.pop_back();
        one_vector.assign(n, 0.0f);
        return one_vector;
    }

    void release(std::vector<float>&& one_vector) {
        if (free_.size() < kMaxFree && one_vector.capacity() != 0) free_.push_back(std::move(one_vector));
    }

private:
    static const std::size_t kMaxFree = 256;
    VectorPool() { free_.reserve(kMaxFree); }
#if defined(__MINGW32__)
    static pthread_key_t threadExitKey() {
        static const pthread_key_t key = [] {
            pthread_key_t new_key;
            pthread_key_create(&new_key, [](void* pool) { delete static_cast<VectorPool*>(pool); });
            return new_key;
        }();
        return key;
    }
#endif
    std::vector<std::vector<float>> free_;
};

#endif //TEXASSOLVER_VECTORPOOL_H
