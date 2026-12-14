/**
 * @file Metrics.hpp
 *
 * Simple per-channel DQM metrics computed with Eigen on expanded ADC samples.
 *
 * This is part of the DUNE DAQ Application Framework, copyright 2020.
 * Licensing/copyright details are in the COPYING file that you should have
 * received with this code.
 */

#ifndef PROTODQMPROC_INCLUDE_PROTODQMPROC_METRICS_HPP_
#define PROTODQMPROC_INCLUDE_PROTODQMPROC_METRICS_HPP_

#include "protodqmproc/FrameExpansion.hpp"

#include <Eigen/Core>

namespace dunedaq::protodqmproc {

/// @brief Per-channel statistics over every time sample of a readout window.
struct ChannelStats
{
  Eigen::ArrayXf mean; ///< Mean ADC (pedestal) per channel
  Eigen::ArrayXf rms;  ///< RMS about the mean per channel: sqrt(mean((x - mean)^2))
};

/**
 * @brief Computes mean and RMS (about the mean) of each column of @p adc over all its rows.
 *
 * Both arrays have adc.cols() entries. Eigen expressions only, no hand-written intrinsics.
 */
ChannelStats
compute_channel_stats(const ADCArray& adc);

/// @brief Per-channel ADC range over every time sample of a readout window.
struct ChannelRange
{
  Eigen::Array<int16_t, Eigen::Dynamic, 1> min; ///< Minimum ADC per channel
  Eigen::Array<int16_t, Eigen::Dynamic, 1> max; ///< Maximum ADC per channel
};

/**
 * @brief Computes the minimum and maximum of each column of @p adc over all its rows.
 *
 * Both arrays have adc.cols() entries; with zero rows every entry is -1 (no data). A separate pass from
 * compute_channel_stats() so each metric is timed on its own. Eigen expressions only, no hand-written intrinsics.
 */
ChannelRange
compute_channel_range(const ADCArray& adc);

} // namespace dunedaq::protodqmproc

#endif // PROTODQMPROC_INCLUDE_PROTODQMPROC_METRICS_HPP_
