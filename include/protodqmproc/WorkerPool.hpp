/**
 * @file WorkerPool.hpp
 *
 * Local processing units: a fixed set of worker threads consuming ProcessingTasks from a FIFO queue.
 *
 * This is part of the DUNE DAQ Application Framework, copyright 2020.
 * Licensing/copyright details are in the COPYING file that you should have
 * received with this code.
 */

#ifndef PROTODQMPROC_INCLUDE_PROTODQMPROC_WORKERPOOL_HPP_
#define PROTODQMPROC_INCLUDE_PROTODQMPROC_WORKERPOOL_HPP_

#include "protodqmproc/Task.hpp"
#include "protodqmproc/Timing.hpp"

#include <condition_variable>
#include <cstddef>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

namespace dunedaq::protodqmproc {

class WorkerPool
{
public:
  /// @brief Called on the worker thread after each task; must be thread-safe.
  using ResultCallback = std::function<void(TaskResult&&)>;

  /// @brief Starts @p n_workers threads (at least 1).
  WorkerPool(std::size_t n_workers, ResultCallback on_result);

  /// @brief Finishes every queued task, then joins the threads.
  ~WorkerPool();

  WorkerPool(const WorkerPool&) = delete;
  WorkerPool& operator=(const WorkerPool&) = delete;

  /// @brief Enqueues @p task (FIFO). ProcessingTask::submit_time must already be set by the caller.
  void submit(ProcessingTask task);

  /// @brief Blocks until the queue is empty and no worker is running a task.
  void wait_idle();

  std::size_t size() const { return m_threads.size(); }

  /// @brief Sum over workers of the wall time spent inside run_task() and the result callback.
  Nanoseconds busy_time() const;

private:
  void worker_loop(std::size_t worker_id);
  void stop_and_join();

  ResultCallback m_on_result;
  mutable std::mutex m_mutex;
  std::condition_variable m_task_available;
  std::condition_variable m_idle;
  std::deque<ProcessingTask> m_queue;
  std::size_t m_running = 0;
  bool m_stopping = false;
  Nanoseconds m_busy_time{ 0 };
  std::vector<std::thread> m_threads;
};

} // namespace dunedaq::protodqmproc

#endif // PROTODQMPROC_INCLUDE_PROTODQMPROC_WORKERPOOL_HPP_
