/**
 * @file Task.cpp
 *
 * Times frame expansion and per-channel metrics for one fragment.
 *
 * This is part of the DUNE DAQ Application Framework, copyright 2020.
 * Licensing/copyright details are in the COPYING file that you should have
 * received with this code.
 */

#include "protodqmproc/Task.hpp"

#include "protodqmproc/FrameExpansion.hpp"

#include <chrono>
#include <exception>

namespace dunedaq::protodqmproc {

TaskResult
run_task(const ProcessingTask& task, std::size_t worker_id)
{
  TaskResult result;
  result.file_index = task.file_index;
  result.record_id = task.record_id;
  result.source_id = task.source_id;
  result.fragment_type = task.fragment_type;
  result.worker_id = worker_id;
  result.size_bytes = task.size_bytes;
  result.timing.load = task.load_time;

  const auto start = Clock::now();
  result.timing.queue_wait = std::chrono::duration_cast<Nanoseconds>(start - task.submit_time);
  try {
    Stopwatch stage;
    const ADCArray adc = expand_fragment(*task.fragment);
    result.timing.expansion = stage.elapsed();

    constexpr auto samples_per_frame = fddetdataformats::WIBEthFrame::s_time_samples_per_frame;
    static_assert(samples_per_frame == fddetdataformats::TDEEthFrame::s_time_samples_per_frame);
    result.n_samples = static_cast<std::size_t>(adc.rows());
    result.n_channels = static_cast<std::size_t>(adc.cols());
    result.n_frames = result.n_samples / samples_per_frame;

    stage.reset();
    result.stats = compute_channel_stats(adc);
    result.timing.rms = stage.elapsed();

    stage.reset();
    result.range = compute_channel_range(adc);
    result.timing.minmax = stage.elapsed();
  } catch (const std::exception& e) {
    result.error = e.what();
  } catch (...) {
    result.error = "unknown exception";
  }

  result.completion_time = Clock::now();
  result.timing.total = std::chrono::duration_cast<Nanoseconds>(result.completion_time - start);
  return result;
}

} // namespace dunedaq::protodqmproc
