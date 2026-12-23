// Computations on another thread for a window; a new one replaces the one before.
#pragma once

#include <functional>
#include <memory>
#include <string>

#include "psiview/parallel.h"

class Worker {
public:
    Worker() = default;
    ~Worker() { cancel(); }
    Worker(const Worker&) = delete;
    Worker& operator=(const Worker&) = delete;

    // Runs `work` on another thread and then `done` on the main thread, with the message of an error or "". Not called if
    // the computation was cancelled or replaced.
    void run(std::function<void(const psiview::Task&)> work, std::function<void(const std::string&)> done);
    void cancel();
    bool busy() const { return job_ != nullptr; }

    // At the end of the program: waits for every computation to stop.
    static void finish_all();

private:
    struct Job;
    std::shared_ptr<Job> job_;
};
