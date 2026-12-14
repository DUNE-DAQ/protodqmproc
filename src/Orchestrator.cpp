/**
 * @file Orchestrator.cpp
 *
 * Checks records, dispatches fragment processing, and collects timings and results.
 *
 * This is part of the DUNE DAQ Application Framework, copyright 2020.
 * Licensing/copyright details are in the COPYING file that you should have
 * received with this code.
 */

#include "protodqmproc/Orchestrator.hpp"

#include "fmt/format.h"

#include <algorithm>
#include <cassert>
#include <chrono>
#include <utility>

namespace dunedaq::protodqmproc {

Orchestrator::Orchestrator(std::size_t n_workers, std::size_t max_inflight_records)
  : m_max_inflight_records(std::max(std::size_t{ 1 }, max_inflight_records))
  , m_pool(n_workers, [this](TaskResult&& result) { on_result(std::move(result)); })
{
}

void
Orchestrator::submit_record(LoadedRecord record)
{
  const auto count_failures = [this](const CheckReport& report) {
    // Passing reports need no access to the shared counts.
    std::unique_lock lock(m_mutex, std::defer_lock);
    for (const auto& check : report.results) {
      if (!check.passed) {
        if (!lock.owns_lock()) {
          lock.lock();
        }
        ++m_check_failure_counts[check.name];
      }
    }
    return lock.owns_lock();
  };

  RecordSummary summary;
  summary.file_index = record.file_index;
  summary.record_id = record.record_id;
  summary.n_fragments = record.fragments.size();

  const auto& [record_number, sequence_number] = record.record_id;
  std::vector<ProcessingTask> tasks;
  if (count_failures(record.header_checks)) {
    for (const auto& fragment : record.fragments) {
      count_failures(fragment.checks);
    }
    summary.skipped = true;
    summary.skip_reason = record.header_checks.failure_summary();
    fmt::print("Skipping record {}:{}.{}: {}\n", record.file_index, record_number, sequence_number, summary.skip_reason);
  } else {
    tasks.reserve(record.fragments.size());
    for (auto& fragment : record.fragments) {
      if (count_failures(fragment.checks)) {
        ++summary.n_fragments_skipped;
        fmt::print("Skipping fragment {} of record {}:{}.{}: {}\n",
                   fragment.source_id.to_string(),
                   record.file_index,
                   record_number,
                   sequence_number,
                   fragment.checks.failure_summary());
        continue;
      }
      tasks.push_back(ProcessingTask{ .file_index = record.file_index,
                                      .record_id = record.record_id,
                                      .source_id = fragment.source_id,
                                      .fragment_type = fragment.fragment_type,
                                      .fragment = std::move(fragment.fragment),
                                      .size_bytes = fragment.size_bytes,
                                      .load_time = fragment.load_time });
    }
  }

  if (tasks.empty()) {
    summary.completion_time = summary.submit_time = Clock::now();
    std::lock_guard lock(m_mutex);
    m_summaries.push_back(std::move(summary));
    return;
  }

  {
    std::unique_lock lock(m_mutex);
    m_record_done.wait(lock, [this] { return m_inflight_records < m_max_inflight_records; });
    ++m_inflight_records;
    summary.submit_time = Clock::now();
    summary.n_tasks = tasks.size();
    const auto summary_index = m_summaries.size();
    m_summaries.push_back(std::move(summary));
    // Account for every task before submitting any: workers can finish during the loop below.
    m_pending[{ record.file_index, record.record_id }] = { summary_index, tasks.size() };
  }

  for (auto& task : tasks) {
    task.submit_time = Clock::now();
    m_pool.submit(std::move(task));
  }
}

void
Orchestrator::on_result(TaskResult&& result)
{
  std::lock_guard lock(m_mutex);
  const auto pending = m_pending.find({ result.file_index, result.record_id });
  assert(pending != m_pending.end());
  auto& [summary_index, remaining] = pending->second;
  auto& summary = m_summaries[summary_index];
  if (!result.error.empty()) {
    ++summary.n_tasks_failed;
  }
  summary.completion_time = std::max(summary.completion_time, result.completion_time);
  m_results.push_back(std::move(result));

  if (--remaining == 0) {
    summary.processing_latency = std::chrono::duration_cast<Nanoseconds>(summary.completion_time - summary.submit_time);
    m_pending.erase(pending);
    --m_inflight_records;
    m_record_done.notify_all();
  }
}

void
Orchestrator::wait_all()
{
  m_pool.wait_idle();
}

std::vector<RecordSummary>
Orchestrator::record_summaries() const
{
  std::lock_guard lock(m_mutex);
  return m_summaries;
}

} // namespace dunedaq::protodqmproc
