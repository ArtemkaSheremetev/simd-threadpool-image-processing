#pragma once
#include <future>
#include <thread>
#include <mutex>
#include <queue>
#include <thread>
#include <vector>

class ThreadPool {
private:
    std::vector<std::thread> threads;
    std::queue<std::function<void()>> tasks;
    std::mutex queue_mutex;
    std::condition_variable cond;
    bool stop = false;
    void worker();
    size_t pending_tasks();

public:
    ThreadPool(size_t num_threads);
    ~ThreadPool();

    template<typename Fn, typename T>
    std::future<T> dispatch_task(Fn&& f){
        auto task = std::make_shared<std::packaged_task<T()>>(std::forward<Fn>(f));
        std::future<T> result = task->get_future();
        {
            std::lock_guard<std::mutex> lock(queue_mutex);
            tasks.push([task]() { (*task)(); });
        }
        cond.notify_one();
        return result;
    }

};
