#ifndef TEXASSOLVER_VECTORPOOL_H
#define TEXASSOLVER_VECTORPOOL_H

#include <cstddef>
#include <utility>
#include <vector>

// Per-thread free list of float vectors. The solver recursion creates several short-lived
// vectors per tree node; reusing their storage avoids most malloc/free calls and the zero-fill
// of vectors whose elements are overwritten anyway. A vector released on another thread than
// the one that acquired it simply joins that thread's free list.
class VectorPool {
public:
    static VectorPool& local() {
        static thread_local VectorPool pool;
        return pool;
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
    std::vector<std::vector<float>> free_;
};

#endif //TEXASSOLVER_VECTORPOOL_H
