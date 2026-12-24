// Work spread over the processor cores.
#pragma once

#include <atomic>
#include <cstddef>
#include <functional>

namespace psiview {

// Lets another thread stop a computation and follow its progress (0 ... 1). The computations check it often
// and throw Cancelled.
struct Task {
    std::atomic<bool> cancelled{false};
    mutable std::atomic<float> progress{0.0f};   // written by those who do the work
};
struct Cancelled {};

inline void check(const Task* task) {
    if (task && task->cancelled.load(std::memory_order_relaxed)) throw Cancelled{};
}

inline void report(const Task* task, double progress) {
    if (task) task->progress.store(static_cast<float>(progress), std::memory_order_relaxed);
}

int hardware_threads();

// Calls body(begin, end) for pieces of 0 ... count of at most `grain` items, on all cores. An exception of
// a piece is thrown again here once every thread has stopped.
void parallel_for(std::size_t count, std::size_t grain, const std::function<void(std::size_t, std::size_t)>& body);

}  // namespace psiview
