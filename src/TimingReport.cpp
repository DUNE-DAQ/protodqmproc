/**
 * @file TimingReport.cpp
 *
 * Summarizes run timings and writes per-task CSV output.
 *
 * This is part of the DUNE DAQ Application Framework, copyright 2020.
 * Licensing/copyright details are in the COPYING file that you should have
 * received with this code.
 */

#include "protodqmproc/TimingReport.hpp"

#include <fmt/format.h>
#include <fmt/ostream.h>

#include <algorithm>
#include <array>
#include <fstream>
#include <iterator>
#include <map>
#include <numeric>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace dunedaq::protodqmproc {
namespace {

using daqdataformats::FragmentType;
using daqdataformats::fragment_type_to_string;

constexpr std::array record_load_labels{ "TRH load", "Fragments load", "Header checks", "Total load" };
constexpr std::array task_stage_labels{ "Queue wait", "Expansion", "RMS", "Min/max", "Total" };

struct FragmentTimings
{
  std::string name;
  std::vector<Nanoseconds> loads;
  std::array<std::vector<Nanoseconds>, task_stage_labels.size()> stages;
  std::vector<float> channel_means;
  std::vector<float> channel_rms;
  std::vector<float> channel_mins;
  std::vector<float> channel_maxes;
  std::size_t loaded_bytes = 0;
  std::size_t processed_bytes = 0;
  std::size_t frames = 0;
  std::size_t samples = 0;
};

double
ratio(double numerator, double denominator)
{
  return denominator > 0 ? numerator / denominator : 0;
}

double
megabytes(std::size_t bytes)
{
  return static_cast<double>(bytes) / 1e6;
}

double
throughput(std::size_t bytes, double milliseconds)
{
  return ratio(megabytes(bytes), milliseconds / 1e3);
}

float
median(std::vector<float>& values)
{
  if (values.empty()) {
    return 0;
  }
  const auto middle = values.begin() + values.size() / 2;
  std::nth_element(values.begin(), middle, values.end());
  return values.size() % 2 == 0 ? std::midpoint(*std::max_element(values.begin(), middle), *middle) : *middle;
}

void
print_stats_header(std::ostream& out)
{
  fmt::print(out, "  {:<19} {:>9} {:>12} {:>10} {:>10} {:>10} {:>10} {:>10}\n",
             "Stage", "Count", "Total ms", "Mean ms", "Min ms", "P50 ms", "P95 ms", "Max ms");
}

DurationStats
print_stats(std::ostream& out, std::string_view label, std::vector<Nanoseconds>& samples)
{
  const auto stats = summarize(std::move(samples));
  fmt::print(out, "  {:<19} {:>9} {:>12.3f} {:>10.3f} {:>10.3f} {:>10.3f} {:>10.3f} {:>10.3f}\n",
             label, stats.count, stats.total_ms, stats.mean_ms, stats.min_ms, stats.p50_ms, stats.p95_ms, stats.max_ms);
  return stats;
}

void
print_files(const std::vector<FileTiming>& files, std::ostream& out)
{
  std::size_t width = std::string_view("File").size();
  for (const auto& file : files) {
    width = std::max(width, file.path.native().size());
  }

  fmt::print(out, "\nFiles\n");
  fmt::print(out, "  {:<{}} {:>10} {:>10} {:>10} {:>12}  {}\n",
             "File", width, "Open ms", "Index ms", "Records", "Records read", "Status");
  for (const auto& file : files) {
    fmt::print(out, "  {:<{}} {:>10.3f} {:>10.3f} {:>10} {:>12}  {}{}\n",
               file.path.string(), width, to_ms(file.open_time), to_ms(file.index_time), file.n_records,
               file.n_records_read, file.processed ? "processed" : "skipped: ", file.skip_reason);
  }
}

void
print_record_loads(const std::vector<RecordLoadTiming>& record_loads, std::ostream& out)
{
  std::array<std::vector<Nanoseconds>, record_load_labels.size()> samples;
  for (auto& stage : samples) {
    stage.reserve(record_loads.size());
  }
  std::size_t bytes = 0;
  for (const auto& load : record_loads) {
    samples[0].push_back(load.header_load_time);
    samples[1].push_back(load.fragments_load_time);
    samples[2].push_back(load.checks_time);
    samples[3].push_back(load.total_time);
    bytes += load.bytes_loaded;
  }

  fmt::print(out, "\nRecord loading\n");
  print_stats_header(out);
  DurationStats stats;
  for (std::size_t stage = 0; stage < samples.size(); ++stage) {
    stats = print_stats(out, record_load_labels[stage], samples[stage]);
  }
  fmt::print(out, "  Loaded {:.3f} MB at {:.3f} MB/s over total record load time\n",
             megabytes(bytes), throughput(bytes, stats.total_ms));
}

} // namespace

void
print_report(const RunReport& report, std::ostream& out)
{
  print_files(report.files, out);
  print_record_loads(report.record_loads, out);

  std::map<FragmentType, FragmentTimings> fragments;
  fragments.try_emplace(FragmentType::kWIBEth);
  fragments.try_emplace(FragmentType::kTDEEth);
  std::size_t tasks_failed = 0;
  std::size_t bytes_processed = 0;
  for (const auto& task : report.tasks) {
    auto& group = fragments[task.fragment_type];
    group.loads.push_back(task.timing.load);
    group.loaded_bytes += task.size_bytes;
    if (!task.error.empty()) {
      ++tasks_failed;
      continue;
    }
    group.stages[0].push_back(task.timing.queue_wait);
    group.stages[1].push_back(task.timing.expansion);
    group.stages[2].push_back(task.timing.rms);
    group.stages[3].push_back(task.timing.minmax);
    group.stages[4].push_back(task.timing.total);
    group.frames += task.n_frames;
    group.samples += task.n_samples;
    group.processed_bytes += task.size_bytes;
    bytes_processed += task.size_bytes;
    group.channel_means.insert(group.channel_means.end(), task.stats.mean.begin(), task.stats.mean.end());
    group.channel_rms.insert(group.channel_rms.end(), task.stats.rms.begin(), task.stats.rms.end());
    group.channel_mins.insert(group.channel_mins.end(), task.range.min.begin(), task.range.min.end());
    group.channel_maxes.insert(group.channel_maxes.end(), task.range.max.begin(), task.range.max.end());
  }

  fmt::print(out, "\nPer-fragment load (dispatched tasks)\n");
  print_stats_header(out);
  for (auto& [type, group] : fragments) {
    group.name = fragment_type_to_string(type);
    const auto stats = print_stats(out, group.name, group.loads);
    fmt::print(out, "    {:.3f} MB at {:.3f} MB/s\n",
               megabytes(group.loaded_bytes), throughput(group.loaded_bytes, stats.total_ms));
  }

  fmt::print(out, "\nTask stages (successful tasks only)\n");
  for (auto& [type, group] : fragments) {
    fmt::print(out, "  {}\n", group.name);
    print_stats_header(out);
    print_stats(out, task_stage_labels[0], group.stages[0]);
    const auto expansion = print_stats(out, task_stage_labels[1], group.stages[1]);
    print_stats(out, task_stage_labels[2], group.stages[2]);
    print_stats(out, task_stage_labels[3], group.stages[3]);
    print_stats(out, task_stage_labels[4], group.stages[4]);
    const auto count = static_cast<double>(expansion.count);
    fmt::print(out, "    Expansion {:.3f} MB/s; mean {:.2f} frames and {:.2f} samples/channel per task\n",
               throughput(group.processed_bytes, expansion.total_ms),
               ratio(static_cast<double>(group.frames), count), ratio(static_cast<double>(group.samples), count));
  }

  std::vector<Nanoseconds> latencies;
  latencies.reserve(report.records.size());
  std::size_t records_skipped = 0;
  std::size_t fragments_skipped = 0;
  for (const auto& record : report.records) {
    records_skipped += record.skipped;
    fragments_skipped += record.n_fragments_skipped;
    if (!record.skipped && record.n_tasks > 0) {
      latencies.push_back(record.processing_latency);
    }
  }
  fmt::print(out, "\nRecord processing latency\n");
  print_stats_header(out);
  print_stats(out, "Submission to end", latencies);

  fmt::print(out, "\nHeader-check failures\n");
  if (report.check_failures.empty()) {
    fmt::print(out, "  none\n");
  }
  for (const auto& [name, count] : report.check_failures) {
    fmt::print(out, "  {}: {}\n", name, count);
  }
  fmt::print(out, "  Records skipped: {}  Fragments skipped: {}\n", records_skipped, fragments_skipped);

  fmt::print(out, "\nTask errors: {}\n", tasks_failed);
  std::size_t errors_to_print = std::min<std::size_t>(10, tasks_failed);
  for (const auto& task : report.tasks) {
    if (errors_to_print == 0) {
      break;
    }
    if (!task.error.empty()) {
      fmt::print(out, "  File {} record {}:{} source {} ({}), worker {}: {}\n",
                 task.file_index, task.record_id.first, task.record_id.second, task.source_id.to_string(),
                 fragments.at(task.fragment_type).name, task.worker_id, task.error);
      --errors_to_print;
    }
  }

  const auto wall_ms = to_ms(report.wall_time);
  const auto worker_capacity_ms = wall_ms * static_cast<double>(report.n_workers);
  fmt::print(out, "\nOverall\n"
                  "  Workers: {}  Max in-flight records: {}  Wall time: {:.3f} ms\n"
                  "  Records processed: {}  Records skipped: {}  Tasks OK: {}  Tasks failed: {}\n"
                  "  Processed {:.3f} MB at {:.3f} MB/s over wall time; worker utilisation {:.2f}%\n",
             report.n_workers, report.max_inflight_records, wall_ms, report.records.size() - records_skipped,
             records_skipped, report.tasks.size() - tasks_failed, tasks_failed,
             megabytes(bytes_processed), throughput(bytes_processed, wall_ms),
             100 * ratio(to_ms(report.worker_busy_time), worker_capacity_ms));

  fmt::print(out, "\nMetric sanity (successful tasks only)\n");
  for (auto& [type, group] : fragments) {
    if (group.channel_means.empty()) {
      fmt::print(out, "  {}: 0 channels; median pedestal n/a, median RMS n/a", group.name);
    } else {
      fmt::print(out, "  {}: {} channels; median pedestal {:.3f} ADC, median RMS {:.3f} ADC",
                 group.name, group.channel_means.size(), median(group.channel_means), median(group.channel_rms));
    }
    if (group.channel_mins.empty() || group.channel_maxes.empty()) {
      fmt::print(out, ", ADC range n/a, median channel min n/a, median channel max n/a\n");
    } else {
      const auto lowest = *std::min_element(group.channel_mins.begin(), group.channel_mins.end());
      const auto highest = *std::max_element(group.channel_maxes.begin(), group.channel_maxes.end());
      fmt::print(out, ", ADC range [{:.0f}, {:.0f}], median channel min {:.3f} ADC, median channel max {:.3f} ADC\n",
                 lowest, highest, median(group.channel_mins), median(group.channel_maxes));
    }
  }
}

void
write_timing_csv(const std::filesystem::path& path, const std::vector<TaskResult>& tasks)
{
  std::ofstream out(path);
  if (!out) {
    throw std::runtime_error(fmt::format("Could not open timing CSV '{}'", path.string()));
  }
  out << "file_index,record_number,sequence_number,source_id,fragment_type,worker_id,n_frames,"
         "n_samples,n_channels,size_bytes,load_us,queue_wait_us,expansion_us,rms_us,minmax_us,total_us,"
         "median_channel_rms,min_adc,max_adc,error\n";

  std::map<FragmentType, std::string> type_names;
  std::vector<float> channel_rms;
  fmt::memory_buffer row;
  for (const auto& task : tasks) {
    const auto [name, inserted] = type_names.try_emplace(task.fragment_type);
    if (inserted) {
      name->second = fragment_type_to_string(task.fragment_type);
    }
    const auto& timing = task.timing;
    row.clear();
    fmt::format_to(std::back_inserter(row), "{},{},{},{},{},{},{},{},{},{},{},{},{},{},{},{},",
                   task.file_index, task.record_id.first, task.record_id.second, task.source_id.to_string(),
                   name->second, task.worker_id, task.n_frames, task.n_samples, task.n_channels, task.size_bytes,
                   to_us(timing.load), to_us(timing.queue_wait), to_us(timing.expansion), to_us(timing.rms),
                   to_us(timing.minmax), to_us(timing.total));
    if (task.error.empty() && task.stats.rms.size() != 0) {
      channel_rms.assign(task.stats.rms.begin(), task.stats.rms.end());
      fmt::format_to(std::back_inserter(row), "{}", median(channel_rms));
    }
    row.push_back(',');
    if (task.error.empty() && task.range.min.size() != 0 && task.range.max.size() != 0) {
      fmt::format_to(std::back_inserter(row), "{},{},", task.range.min.minCoeff(), task.range.max.maxCoeff());
    } else {
      row.push_back(',');
      row.push_back(',');
    }
    row.push_back('"');
    for (const char ch : task.error) {
      if (ch == '"') {
        row.push_back('"');
      }
      row.push_back(ch);
    }
    row.push_back('"');
    row.push_back('\n');
    out.write(row.data(), static_cast<std::streamsize>(row.size()));
  }
  out.close();
  if (!out) {
    throw std::runtime_error(fmt::format("Could not write timing CSV '{}'", path.string()));
  }
}

} // namespace dunedaq::protodqmproc
