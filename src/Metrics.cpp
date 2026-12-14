/**
 * @file Metrics.cpp
 *
 * Computes per-channel ADC mean, RMS about the mean, and range.
 *
 * This is part of the DUNE DAQ Application Framework, copyright 2020.
 * Licensing/copyright details are in the COPYING file that you should have
 * received with this code.
 */

#include "protodqmproc/Metrics.hpp"

#include <limits>

namespace dunedaq::protodqmproc {

ChannelStats
compute_channel_stats(const ADCArray& adc)
{
  const Eigen::Index rows = adc.rows();
  const Eigen::Index cols = adc.cols();
  if (rows == 0) {
    const float nan = std::numeric_limits<float>::quiet_NaN();
    return ChannelStats{ Eigen::ArrayXf::Constant(cols, nan), Eigen::ArrayXf::Constant(cols, nan) };
  }

  // Colwise reductions are strided on row-major storage; accumulating whole
  // rows keeps accesses contiguous and vectorizable.
  using ChannelRow = Eigen::Array<double, 1, Eigen::Dynamic>;
  ChannelRow sum = ChannelRow::Zero(cols);
  for (Eigen::Index r = 0; r < rows; ++r) {
    sum += adc.row(r).cast<double>();
  }
  sum /= rows;
  const ChannelRow& mean = sum;

  ChannelRow sq = ChannelRow::Zero(cols);
  for (Eigen::Index r = 0; r < rows; ++r) {
    sq += (adc.row(r).cast<double>() - mean).square();
  }
  return ChannelStats{ mean.cast<float>().transpose(), (sq / rows).sqrt().cast<float>().transpose() };
}

ChannelRange
compute_channel_range(const ADCArray& adc)
{
  const Eigen::Index rows = adc.rows();
  if (rows == 0) {
    using ChannelColumn = Eigen::Array<int16_t, Eigen::Dynamic, 1>;
    return ChannelRange{ ChannelColumn::Constant(adc.cols(), -1), ChannelColumn::Constant(adc.cols(), -1) };
  }

  // Accumulate row-wise through transpose views of the output arrays.
  ChannelRange range{ adc.row(0).transpose(), adc.row(0).transpose() };
  auto min = range.min.transpose();
  auto max = range.max.transpose();
  for (Eigen::Index r = 1; r < rows; ++r) {
    const auto row = adc.row(r);
    min = min.min(row);
    max = max.max(row);
  }
  return range;
}

} // namespace dunedaq::protodqmproc
