#include "psiview/parallel.h"

#include <algorithm>
#include <exception>
#include <mutex>
#include <system_error>
#include <thread>
#include <vector>

namespace psiview {

int hardware_threads() {
    static const int n = std::max(1, std::min(64, static_cast<int>(std::thread::hardware_concurrency())));
    return n;
}

void parallel_for(std::size_t count, std::size_t grain, const std::function<void(std::size_t, std::size_t)>& body) {
    if (count == 0) return;
    grain = std::max<std::size_t>(grain, 1);
    const std::size_t pieces = (count + grain - 1) / grain;
    const std::size_t threads = std::min<std::size_t>(pieces, static_cast<std::size_t>(hardware_threads()));
    if (threads <= 1) {
        for (std::size_t b = 0; b < count; b += grain) body(b, std::min(count, b + grain));
        return;
    }
    std::atomic<std::size_t> next{0};
    std::atomic<bool> failed{false};
    std::exception_ptr error;
    std::mutex lock;
    const auto work = [&] {
        for (std::size_t p; !failed.load(std::memory_order_relaxed) && (p = next.fetch_add(1)) < pieces;) {
            try {
                body(p * grain, std::min(count, (p + 1) * grain));
            } catch (...) {
                const std::lock_guard<std::mutex> guard(lock);
                if (!error) error = std::current_exception();
                failed = true;
            }
        }
    };
    std::vector<std::thread> pool;
    pool.reserve(threads - 1);
    for (std::size_t t = 1; t < threads; ++t) {
        try {
            pool.emplace_back(work);
        } catch (const std::system_error&) {
            break;  // no more threads to be had: the ones there are do the work
        }
    }
    work();
    for (std::thread& t : pool) t.join();
    if (error) std::rethrow_exception(error);
}

}  // namespace psiview
