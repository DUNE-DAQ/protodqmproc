/**
 * @file WorkerPool.cpp
 *
 * Runs queued processing tasks on a fixed set of local worker threads.
 *
 * This is part of the DUNE DAQ Application Framework, copyright 2020.
 * Licensing/copyright details are in the COPYING file that you should have
 * received with this code.
 */

#include "protodqmproc/WorkerPool.hpp"

#include <algorithm>
#include <utility>

namespace dunedaq::protodqmproc {

WorkerPool::WorkerPool(std::size_t n_workers, ResultCallback on_result)
  : m_on_result(std::move(on_result))
{
  const auto n_threads = std::max(std::size_t{ 1 }, n_workers);
  m_threads.reserve(n_threads);
  try {
    for (std::size_t id = 0; id < n_threads; ++id) {
      m_threads.emplace_back(&WorkerPool::worker_loop, this, id);
    }
  } catch (...) {
    stop_and_join();
    throw;
  }
}

WorkerPool::~WorkerPool()
{
  stop_and_join();
}

void
WorkerPool::stop_and_join()
{
  {
    std::lock_guard lock(m_mutex);
    m_stopping = true;
  }
  m_task_available.notify_all();
  for (auto& thread : m_threads) {
    thread.join();
  }
}

void
WorkerPool::submit(ProcessingTask task)
{
  {
    std::lock_guard lock(m_mutex);
    m_queue.push_back(std::move(task));
  }
  m_task_available.notify_one();
}

void
WorkerPool::wait_idle()
{
  std::unique_lock lock(m_mutex);
  m_idle.wait(lock, [this] { return m_queue.empty() && m_running == 0; });
}

Nanoseconds
WorkerPool::busy_time() const
{
  std::lock_guard lock(m_mutex);
  return m_busy_time;
}

void
WorkerPool::worker_loop(std::size_t worker_id)
{
  while (true) {
    std::unique_lock lock(m_mutex);
    m_task_available.wait(lock, [this] { return m_stopping || !m_queue.empty(); });
    if (m_stopping && m_queue.empty()) {
      return;
    }

    ProcessingTask task = std::move(m_queue.front());
    m_queue.pop_front();
    ++m_running;
    lock.unlock();

    const Stopwatch busy;
    TaskResult result = run_task(task, worker_id);
    // Release the raw data before the callback can let the reader submit another record.
    task.fragment.reset();
    m_on_result(std::move(result));
    const auto elapsed = busy.elapsed();

    lock.lock();
    m_busy_time += elapsed;
    --m_running;
    if (m_queue.empty() && m_running == 0) {
      m_idle.notify_all();
    }
  }
}

} // namespace dunedaq::protodqmproc
