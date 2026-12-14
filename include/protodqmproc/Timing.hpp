/**
 * @file Timing.hpp
 *
 * Wall-clock timing helpers used to measure every stage of the prototype DQM processing chain.
 *
 * This is part of the DUNE DAQ Application Framework, copyright 2020.
 * Licensing/copyright details are in the COPYING file that you should have
 * received with this code.
 */

#ifndef PROTODQMPROC_INCLUDE_PROTODQMPROC_TIMING_HPP_
#define PROTODQMPROC_INCLUDE_PROTODQMPROC_TIMING_HPP_

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <vector>

namespace dunedaq::protodqmproc {

using Clock = std::chrono::steady_clock;
using Nanoseconds = std::chrono::nanoseconds;

/// @brief Measures wall-clock time since construction or the last reset().
class Stopwatch
{
public:
  Stopwatch()
    : m_start(Clock::now())
  {
  }

  void reset() { m_start = Clock::now(); }

  Nanoseconds elapsed() const { return std::chrono::duration_cast<Nanoseconds>(Clock::now() - m_start); }

private:
  Clock::time_point m_start;
};

/// @brief Converts a duration to floating-point milliseconds.
inline double
to_ms(Nanoseconds duration)
{
  return std::chrono::duration<double, std::milli>(duration).count();
}

/// @brief Converts a duration to floating-point microseconds.
inline double
to_us(Nanoseconds duration)
{
  return std::chrono::duration<double, std::micro>(duration).count();
}

/// @brief Summary statistics over a set of durations, in milliseconds.
struct DurationStats
{
  std::size_t count = 0;
  double total_ms = 0;
  double mean_ms = 0;
  double min_ms = 0;
  double p50_ms = 0;
  double p95_ms = 0;
  double max_ms = 0;
};

/**
 * @brief Computes summary statistics over @p samples.
 *
 * Percentiles use the nearest-rank method. An empty input yields a zeroed DurationStats.
 */
inline DurationStats
summarize(std::vector<Nanoseconds> samples)
{
  DurationStats stats;
  if (samples.empty()) {
    return stats;
  }

  std::sort(samples.begin(), samples.end());
  stats.count = samples.size();

  Nanoseconds total{ 0 };
  for (const Nanoseconds sample : samples) {
    total += sample;
  }

  stats.total_ms = to_ms(total);
  stats.mean_ms = stats.total_ms / static_cast<double>(stats.count);
  stats.min_ms = to_ms(samples.front());
  stats.max_ms = to_ms(samples.back());

  auto nearest_rank = [&samples, &stats](double quantile) {
    auto rank = static_cast<std::size_t>(std::ceil(quantile * static_cast<double>(stats.count)));
    rank = std::clamp<std::size_t>(rank, 1, stats.count);
    return to_ms(samples[rank - 1]);
  };
  stats.p50_ms = nearest_rank(0.50);
  stats.p95_ms = nearest_rank(0.95);

  return stats;
}

} // namespace dunedaq::protodqmproc

#endif // PROTODQMPROC_INCLUDE_PROTODQMPROC_TIMING_HPP_
