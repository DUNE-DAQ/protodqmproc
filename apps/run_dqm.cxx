/**
 * @file run_dqm.cxx
 *
 * Runs the prototype DQM pipeline on HDF5 trigger-record files.
 *
 * This is part of the DUNE DAQ Application Framework, copyright 2020.
 * Licensing/copyright details are in the COPYING file that you should have
 * received with this code.
 */

#include "protodqmproc/DataReader.hpp"
#include "protodqmproc/Orchestrator.hpp"
#include "protodqmproc/Timing.hpp"
#include "protodqmproc/TimingReport.hpp"

#include "CLI/CLI.hpp"

#include <fmt/format.h>

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <iostream>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace dunedaq::protodqmproc;

namespace {

/// @brief Loads and submits the selected records of one input file on the reader thread.
void
process_file(FileTiming& file,
             std::size_t file_index,
             std::size_t max_records,
             Orchestrator& orch,
             std::vector<RecordLoadTiming>& record_loads)
{
  const std::string path = file.path.string();
  std::optional<DataReader> reader;
  try {
    reader.emplace(file.path);
  } catch (const std::exception& error) {
    file.skip_reason = error.what();
    fmt::print(stderr, "Skipping '{}': {}\n", path, file.skip_reason);
    return;
  }

  const auto& ids = reader->record_ids();
  file.open_time = reader->open_time();
  file.index_time = reader->index_time();
  file.n_records = ids.size();
  fmt::print("'{}': open {:.3f} ms, index {:.3f} ms, {} records\n",
             path,
             to_ms(file.open_time),
             to_ms(file.index_time),
             file.n_records);

  if (!reader->file_checks().all_passed()) {
    file.skip_reason = reader->file_checks().failure_summary();
    fmt::print(stderr, "Skipping '{}': {}\n", path, file.skip_reason);
    return;
  }
  file.processed = true;

  const auto limit = max_records == 0 ? ids.size() : std::min(ids.size(), max_records);
  for (std::size_t index = 0; index < limit; ++index) {
    const auto& id = ids[index];
    LoadedRecord record;
    ++file.n_records_read;
    try {
      record = reader->load_record(id);
    } catch (const std::exception& error) {
      fmt::print(stderr, "'{}': could not load record {}:{}: {}\n", path, id.first, id.second, error.what());
      continue;
    }

    record.file_index = file_index;
    record.timing.file_index = file_index;
    record_loads.push_back(record.timing);
    fmt::print("  Record {}:{}.{}: {} fragments, {:.3f} MB, load {:.3f} ms\n",
               file_index,
               id.first,
               id.second,
               record.timing.n_fragments,
               static_cast<double>(record.timing.bytes_loaded) / 1e6,
               to_ms(record.timing.total_time));
    orch.submit_record(std::move(record));
  }
}

} // namespace

/// @brief Parses CLI options, runs the prototype, and reports timings.
int
main(int argc, const char* argv[])
{
  CLI::App app{ "Run prototype DQM on HDF5 TriggerRecord files" };
  std::vector<std::filesystem::path> input_files;
  const auto hardware_threads = std::thread::hardware_concurrency();
  std::size_t workers = hardware_threads > 1 ? hardware_threads - 1 : 1;
  std::size_t max_records = 0;
  std::size_t max_inflight = 2;
  std::filesystem::path timing_csv;

  app.add_option("input_files", input_files, "Input HDF5 files")->required()->check(CLI::ExistingFile);
  app.add_option("-j,--workers", workers, "Number of worker threads")
    ->check(CLI::PositiveNumber)
    ->capture_default_str();
  app.add_option("-n,--max-records", max_records, "Maximum records per file (0 = all)")->capture_default_str();
  app.add_option("--max-inflight-records", max_inflight, "Maximum records in flight")
    ->check(CLI::PositiveNumber)
    ->capture_default_str();
  app.add_option("--timing-csv", timing_csv, "Write per-task timings to this CSV file");
  CLI11_PARSE(app, argc, argv);

  const Stopwatch wall;
  Orchestrator orch(workers, max_inflight);
  RunReport report;
  report.files.reserve(input_files.size());
  bool any_file_processed = false;
  for (std::size_t i = 0; i < input_files.size(); ++i) {
    auto& file = report.files.emplace_back();
    file.path = std::move(input_files[i]);
    process_file(file, i, max_records, orch, report.record_loads);
    any_file_processed |= file.processed;
  }

  orch.wait_all();
  report.wall_time = wall.elapsed();
  report.records = orch.record_summaries();
  report.tasks = orch.results();
  report.check_failures = orch.check_failure_counts();
  report.n_workers = orch.n_workers();
  report.max_inflight_records = max_inflight;
  report.worker_busy_time = orch.worker_busy_time();
  print_report(report, std::cout);

  if (!timing_csv.empty()) {
    try {
      write_timing_csv(timing_csv, report.tasks);
    } catch (const std::exception& error) {
      fmt::print(stderr, "{}\n", error.what());
      return 1;
    }
    fmt::print("Wrote timing CSV to '{}'\n", timing_csv.string());
  }
  return any_file_processed ? 0 : 1;
}
