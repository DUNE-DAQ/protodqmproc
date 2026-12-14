/**
 * @file FrameExpansion.hpp
 *
 * Expansion of 14-bit packed TPC Ethernet frames (WIBEthFrame, TDEEthFrame) into 16-bit ADC samples.
 *
 * The AVX2 expansion is ported from tpglibs::TPGenerator (operator() frame walk + expand_frame), where
 * it is a private member and cannot be called directly. The result is returned as a plain Eigen array.
 *
 * This is part of the DUNE DAQ Application Framework, copyright 2020.
 * Licensing/copyright details are in the COPYING file that you should have
 * received with this code.
 */

#ifndef PROTODQMPROC_INCLUDE_PROTODQMPROC_FRAMEEXPANSION_HPP_
#define PROTODQMPROC_INCLUDE_PROTODQMPROC_FRAMEEXPANSION_HPP_

#include "daqdataformats/Fragment.hpp"
#include "fddetdataformats/TDEEthFrame.hpp"
#include "fddetdataformats/WIBEthFrame.hpp"

#include <Eigen/Core>

#include <cstddef>
#include <cstdint>

namespace dunedaq::protodqmproc {

/**
 * @brief Expanded ADC samples of one readout window.
 *
 * Rows are time samples in readout order (frame 0 samples 0..63, frame 1 samples 0..63, ...),
 * columns are the frame-local channels (0..63). Row-major, so the channels of one time sample are
 * contiguous and each expanded 16-channel AVX2 register is stored with a single unaligned store.
 */
using ADCArray = Eigen::Array<int16_t, Eigen::Dynamic, Eigen::Dynamic, Eigen::RowMajor>;

/**
 * @brief Expands @p n_frames consecutive frames into an ADCArray of
 * (n_frames * FrameT::s_time_samples_per_frame) rows by FrameT::s_num_channels columns.
 *
 * Explicitly instantiated for fddetdataformats::WIBEthFrame and fddetdataformats::TDEEthFrame.
 */
template<typename FrameT>
ADCArray
expand_frames(const FrameT* frames, std::size_t n_frames);

extern template ADCArray
expand_frames<fddetdataformats::WIBEthFrame>(const fddetdataformats::WIBEthFrame*, std::size_t);
extern template ADCArray
expand_frames<fddetdataformats::TDEEthFrame>(const fddetdataformats::TDEEthFrame*, std::size_t);

/**
 * @brief Expands the payload of a kWIBEth or kTDEEth fragment.
 *
 * @throws std::invalid_argument for any other fragment type, or if the payload size is not a positive
 * multiple of the frame size.
 */
ADCArray
expand_fragment(const daqdataformats::Fragment& fragment);

} // namespace dunedaq::protodqmproc

#endif // PROTODQMPROC_INCLUDE_PROTODQMPROC_FRAMEEXPANSION_HPP_
