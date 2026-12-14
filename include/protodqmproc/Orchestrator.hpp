/**
 * @file Orchestrator.hpp
 *
 * Processing orchestrator: turns loaded records into ProcessingTasks, dispatches them to the
 * WorkerPool, applies back-pressure on the reader and collects results.
 *
 * This is part of the DUNE DAQ Application Framework, copyright 2020.
 * Licensing/copyright details are in the COPYING file that you should have
 * received with this code.
 */

#ifndef PROTODQMPROC_INCLUDE_PROTODQMPROC_ORCHESTRATOR_HPP_
#define PROTODQMPROC_INCLUDE_PROTODQMPROC_ORCHESTRATOR_HPP_

#include "protodqmproc/DataReader.hpp"
#include "protodqmproc/Task.hpp"
#include "protodqmproc/Timing.hpp"
#include "protodqmproc/WorkerPool.hpp"

#include <condition_variable>
#include <cstddef>
#include <map>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace dunedaq::protodqmproc {

/// @brief Processing outcome of one submitted record (a "job").
struct RecordSummary
{
  std::size_t file_index = 0;
  RecordID record_id{ 0, 0 };
  bool skipped = false;            ///< TRH checks failed: no task was created
  std::string skip_reason;         ///< CheckReport::failure_summary() of the TRH checks when skipped
  std::size_t n_fragments = 0;     ///< Fragments in the LoadedRecord
  std::size_t n_fragments_skipped = 0; ///< Fragments whose header checks failed (not dispatched)
  std::size_t n_tasks = 0;         ///< Tasks dispatched
  std::size_t n_tasks_failed = 0;  ///< Tasks whose TaskResult::error is non-empty
  Clock::time_point submit_time{};
  Clock::time_point completion_time{}; ///< Last task of the record completed (== submit_time if no task)
  Nanoseconds processing_latency{ 0 }; ///< completion_time - submit_time
};

class Orchestrator
{
public:
  /// @brief Starts a WorkerPool of @p n_workers; at most @p max_inflight_records records (>= 1) are processed at once.
  Orchestrator(std::size_t n_workers, std::size_t max_inflight_records);

  Orchestrator(const Orchestrator&) = delete;
  Orchestrator& operator=(const Orchestrator&) = delete;

  /**
   * @brief Dispatches one ProcessingTask per fragment of @p record whose header checks passed.
   *
   * Skips the whole record if its TRH checks failed, and each fragment whose checks failed, printing
   * the failure summary to stdout. Blocks while max_inflight_records records still have tasks running,
   * so the reader cannot run ahead and fill RAM.
   */
  void submit_record(LoadedRecord record);

  /// @brief Blocks until every dispatched task has completed.
  void wait_all();

  /// @brief All task results, in completion order. Call after wait_all().
  const std::vector<TaskResult>& results() const { return m_results; }

  /// @brief One summary per submitted record, in submission order. Call after wait_all().
  std::vector<RecordSummary> record_summaries() const;

  /// @brief Header-check failure counts keyed by CheckResult::name, over all submitted TRHs and fragments.
  const std::map<std::string, std::size_t>& check_failure_counts() const { return m_check_failure_counts; }

  std::size_t n_workers() const { return m_pool.size(); }

  Nanoseconds worker_busy_time() const { return m_pool.busy_time(); }

private:
  void on_result(TaskResult&& result);

  std::size_t m_max_inflight_records;
  mutable std::mutex m_mutex;
  std::condition_variable m_record_done;
  std::size_t m_inflight_records = 0;
  std::vector<RecordSummary> m_summaries;
  /// Index into m_summaries and remaining task count, keyed by (file_index, record_id).
  std::map<std::pair<std::size_t, RecordID>, std::pair<std::size_t, std::size_t>> m_pending;
  std::vector<TaskResult> m_results;
  std::map<std::string, std::size_t> m_check_failure_counts;
  WorkerPool m_pool; ///< Declared last: destroyed (joined) first, before the state its callback touches
};

} // namespace dunedaq::protodqmproc

#endif // PROTODQMPROC_INCLUDE_PROTODQMPROC_ORCHESTRATOR_HPP_
