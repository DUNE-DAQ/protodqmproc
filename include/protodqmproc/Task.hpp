/**
 * @file Task.hpp
 *
 * A processing task (one data chunk plus the algorithms to run on it) and its result.
 * First pass: one task = one kWIBEth/kTDEEth fragment = one source over the whole readout window;
 * the algorithms are fixed to frame expansion followed by per-channel mean/RMS.
 *
 * This is part of the DUNE DAQ Application Framework, copyright 2020.
 * Licensing/copyright details are in the COPYING file that you should have
 * received with this code.
 */

#ifndef PROTODQMPROC_INCLUDE_PROTODQMPROC_TASK_HPP_
#define PROTODQMPROC_INCLUDE_PROTODQMPROC_TASK_HPP_

#include "protodqmproc/DataReader.hpp"
#include "protodqmproc/Metrics.hpp"
#include "protodqmproc/Timing.hpp"

#include "daqdataformats/Fragment.hpp"
#include "daqdataformats/SourceID.hpp"

#include <cstddef>
#include <memory>
#include <string>

namespace dunedaq::protodqmproc {

/// @brief One unit of work dispatched to a worker thread.
struct ProcessingTask
{
  std::size_t file_index = 0;
  RecordID record_id{ 0, 0 };
  daqdataformats::SourceID source_id;
  daqdataformats::FragmentType fragment_type{ daqdataformats::FragmentType::kUnknown };
  std::shared_ptr<const daqdataformats::Fragment> fragment;
  std::size_t size_bytes = 0;  ///< Fragment size including its header
  Nanoseconds load_time{ 0 };  ///< Copied from LoadedFragment::load_time
  Clock::time_point submit_time{};
};

/// @brief Per-task stage timings.
struct TaskTiming
{
  Nanoseconds load{ 0 };       ///< HDF5 read of the fragment (on the reader thread)
  Nanoseconds queue_wait{ 0 }; ///< submit_time -> a worker starts the task
  Nanoseconds expansion{ 0 };  ///< expand_fragment(): frame -> AVX2 registers -> expanded Eigen array
  Nanoseconds rms{ 0 };        ///< compute_channel_stats(): per-channel mean and RMS
  Nanoseconds minmax{ 0 };     ///< compute_channel_range(): per-channel minimum and maximum ADC
  Nanoseconds total{ 0 };      ///< Wall time on the worker (expansion + rms + minmax + overhead), excludes queue_wait
};

/// @brief Outcome of one ProcessingTask.
struct TaskResult
{
  std::size_t file_index = 0;
  RecordID record_id{ 0, 0 };
  daqdataformats::SourceID source_id;
  daqdataformats::FragmentType fragment_type{ daqdataformats::FragmentType::kUnknown };
  std::size_t worker_id = 0;
  std::size_t n_frames = 0;
  std::size_t n_samples = 0;  ///< Time samples per channel (rows of the expanded array)
  std::size_t n_channels = 0; ///< Columns of the expanded array
  std::size_t size_bytes = 0;
  TaskTiming timing;
  ChannelStats stats;
  ChannelRange range;
  Clock::time_point completion_time{};
  std::string error; ///< Non-empty if processing threw; stats and range are then empty
};

/**
 * @brief Worker-side processing of one task: frame expansion, then per-channel mean/RMS, then per-channel
 * min/max ADC, timing each stage.
 *
 * Never throws: exceptions are caught and reported in TaskResult::error.
 */
TaskResult
run_task(const ProcessingTask& task, std::size_t worker_id);

} // namespace dunedaq::protodqmproc

#endif // PROTODQMPROC_INCLUDE_PROTODQMPROC_TASK_HPP_
