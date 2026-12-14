/**
 * @file TimingReport.hpp
 *
 * Aggregates and prints the timings of a prototype DQM run; optional per-task CSV dump.
 *
 * This is part of the DUNE DAQ Application Framework, copyright 2020.
 * Licensing/copyright details are in the COPYING file that you should have
 * received with this code.
 */

#ifndef PROTODQMPROC_INCLUDE_PROTODQMPROC_TIMINGREPORT_HPP_
#define PROTODQMPROC_INCLUDE_PROTODQMPROC_TIMINGREPORT_HPP_

#include "protodqmproc/DataReader.hpp"
#include "protodqmproc/Orchestrator.hpp"
#include "protodqmproc/Task.hpp"
#include "protodqmproc/Timing.hpp"

#include <cstddef>
#include <filesystem>
#include <map>
#include <ostream>
#include <string>
#include <vector>

namespace dunedaq::protodqmproc {

/// @brief Per input file timings and status.
struct FileTiming
{
  std::filesystem::path path;
  Nanoseconds open_time{ 0 };  ///< DataReader::open_time()
  Nanoseconds index_time{ 0 }; ///< DataReader::index_time()
  std::size_t n_records = 0;   ///< Records in the file
  std::size_t n_records_read = 0; ///< Records passed to DataReader::load_record()
  bool processed = false;      ///< false if the file failed to open or failed its file-level checks
  std::string skip_reason;     ///< Exception message or CheckReport::failure_summary() when not processed
};

/// @brief Everything needed to print the end-of-run report.
struct RunReport
{
  std::vector<FileTiming> files;
  std::vector<RecordLoadTiming> record_loads; ///< One per load_record() call
  std::vector<RecordSummary> records;         ///< Orchestrator::record_summaries()
  std::vector<TaskResult> tasks;              ///< Orchestrator::results()
  std::map<std::string, std::size_t> check_failures; ///< Orchestrator::check_failure_counts()
  std::size_t n_workers = 0;
  std::size_t max_inflight_records = 0;
  Nanoseconds wall_time{ 0 };        ///< Whole run, first file open to last task done
  Nanoseconds worker_busy_time{ 0 }; ///< Orchestrator::worker_busy_time()
};

/**
 * @brief Prints the human-readable timing summary to @p out.
 *
 * Sections: files (open/index), record loading (TRH, fragments, checks, MB/s), per-fragment load by
 * fragment type, per-task stages (queue wait, expansion, RMS, min/max, total) by fragment type, record
 * processing latency, header-check failures, overall throughput and worker utilisation, plus a one-line
 * per-fragment-type sanity summary of the per-channel mean, RMS and ADC range.
 */
void
print_report(const RunReport& report, std::ostream& out);

/**
 * @brief Writes one CSV row per task to @p path.
 *
 * Columns: file_index,record_number,sequence_number,source_id,fragment_type,worker_id,n_frames,
 * n_samples,n_channels,size_bytes,load_us,queue_wait_us,expansion_us,rms_us,minmax_us,total_us,
 * median_channel_rms,min_adc,max_adc,error
 *
 * min_adc / max_adc are the lowest per-channel minimum and highest per-channel maximum of the fragment;
 * median_channel_rms, min_adc and max_adc are empty when error is non-empty.
 *
 * @throws std::runtime_error if the file cannot be opened.
 */
void
write_timing_csv(const std::filesystem::path& path, const std::vector<TaskResult>& tasks);

} // namespace dunedaq::protodqmproc

#endif // PROTODQMPROC_INCLUDE_PROTODQMPROC_TIMINGREPORT_HPP_
