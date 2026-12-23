#include "worker.h"

#include <glib.h>

#include <atomic>
#include <chrono>
#include <exception>
#include <mutex>
#include <set>
#include <thread>

namespace {

std::atomic<int> running{0};

}  // namespace

struct Worker::Job {
    psiview::Task task;
    std::function<void(const psiview::Task&)> work;
    std::function<void(const std::string&)> done;
    std::string error;
    bool cancelled = false;
    // main thread only: null once the worker has gone on to something else
    Worker* owner = nullptr;
};

void Worker::cancel() {
    if (!job_) return;
    job_->task.cancelled = true;
    job_->owner = nullptr;
    job_.reset();
}

void Worker::run(std::function<void(const psiview::Task&)> work, std::function<void(const std::string&)> done) {
    cancel();
    job_ = std::make_shared<Job>();
    job_->work = std::move(work);
    job_->done = std::move(done);
    job_->owner = this;
    ++running;
    std::thread([job = job_] {
        try {
            job->work(job->task);
        } catch (const psiview::Cancelled&) {
            job->cancelled = true;
        } catch (const std::bad_alloc&) {
            job->error = "There is not enough memory.";
        } catch (const std::exception& e) {
            job->error = e.what();
        }
        // with the priority of events: drawing goes before idle work, and a picture that moves all the time would keep the
        // result waiting for ever
        g_idle_add_full(
            G_PRIORITY_DEFAULT,
            [](gpointer p) -> gboolean {
                const std::unique_ptr<std::shared_ptr<Job>> held(static_cast<std::shared_ptr<Job>*>(p));
                Job& j = **held;
                if (!j.owner || j.cancelled) return G_SOURCE_REMOVE;
                // the callback may start the next computation
                const auto keep = *held;
                j.owner->job_.reset();
                j.done(j.error);
                return G_SOURCE_REMOVE;
            },
            new std::shared_ptr<Job>(job), nullptr);
        --running;
    }).detach();
}

void Worker::finish_all() {
    for (int k = 0; k < 500 && running.load() > 0; ++k) std::this_thread::sleep_for(std::chrono::milliseconds(10));
}
