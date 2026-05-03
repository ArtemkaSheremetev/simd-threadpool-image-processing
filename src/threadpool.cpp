#include <threadpool.h>
#include <future>

void ThreadPool::worker() {
    while (true) {
        std::function<void()> task;
        {
            std::unique_lock<std::mutex> lock(queue_mutex);
            cond.wait(lock, [this]() { return stop || !tasks.empty(); });
            
            if (stop && tasks.empty())
                return; 
            
            task = std::move(tasks.front());
            tasks.pop();
        }
        task();
    }
}

ThreadPool::ThreadPool(size_t num_threads) {
    for (size_t i = 0; i < num_threads; ++i) {
        threads.emplace_back([this](){ worker(); });
    }
}

ThreadPool::~ThreadPool() {
    {
        std::lock_guard<std::mutex> lock(queue_mutex);
        stop = true;
    }
    cond.notify_all();
    
    for (auto& worker : threads) {
        worker.join();
    }
}
  
size_t ThreadPool::pending_tasks() {
    std::lock_guard<std::mutex> lock(queue_mutex);
    return tasks.size();
}