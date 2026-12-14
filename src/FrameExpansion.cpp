/**
 * @file FrameExpansion.cpp
 *
 * Expands packed Ethernet ADC samples into a row-major Eigen array.
 *
 * This is part of the DUNE DAQ Application Framework, copyright 2020.
 * Licensing/copyright details are in the COPYING file that you should have
 * received with this code.
 */

#include "protodqmproc/FrameExpansion.hpp"

#include "fmt/format.h"

#include <immintrin.h>
#include <stdexcept>
#include <type_traits>

namespace dunedaq::protodqmproc {
namespace {

// Ported from TPGenerator::expand_frame in tpglibs/src/TPGenerator.cpp.
static inline __m256i
expand_subframe(__m256i regi)
{
  // Refer to the diagram and documentation on frame expansion for details.

  // Prepare even (2,4,6,8), odd (1,3,5,7) rows in 64-bit sense.
  __m256i odd = _mm256_permutevar8x32_epi32(regi, _mm256_setr_epi32(1, 0, 1, 2, 3, 4, 5, 6));

  // Shift into place.
  __m256i even = _mm256_sllv_epi64(regi, _mm256_setr_epi64x(6, 14, 22, 30));
  odd = _mm256_srlv_epi64(odd, _mm256_setr_epi64x(30, 22, 14, 6));

  // Everything is center aligned in 32-bit. Mask and right-align the right side.
  __m256i both = _mm256_blend_epi32(even, odd, 0b01010101);
  __m256i right = _mm256_and_si256(_mm256_set1_epi32(0xFFFFu), both);
  __m256i left = _mm256_and_si256(_mm256_set1_epi32(0x3FFF0000u), both);

  right = _mm256_srli_epi32(right, 2);
  return _mm256_or_si256(left, right);
}

template<typename FrameT>
ADCArray
expand_payload(const daqdataformats::Fragment& fragment)
{
  const auto size = fragment.get_data_size();
  if (size == 0 || size % sizeof(FrameT) != 0) {
    throw std::invalid_argument(fmt::format("{} payload size {} bytes is not a positive multiple of {} bytes",
                                            daqdataformats::fragment_type_to_string(fragment.get_fragment_type()),
                                            size,
                                            sizeof(FrameT)));
  }
  return expand_frames(static_cast<const FrameT*>(fragment.get_data()), size / sizeof(FrameT));
}

} // namespace

template<typename FrameT>
ADCArray
expand_frames(const FrameT* frames, std::size_t n_frames)
{
  //static_assert(FrameT::s_num_channels == 64);
  //static_assert(FrameT::s_time_samples_per_frame == 64);
  //static_assert(FrameT::s_bits_per_adc == 14);
  //static_assert(std::is_same_v<typename FrameT::word_t, std::uint64_t>);
  //static_assert(FrameT::s_num_adc_words_per_ts == 14);
  //
  //
  //
  // WIBEth1Frame1: | | | | |  (frags for whole readout window)

  constexpr int channels_per_subframe = 16;
  constexpr int bytes_per_subframe = channels_per_subframe * FrameT::s_bits_per_adc / 8;
  ADCArray out(n_frames * FrameT::s_time_samples_per_frame, FrameT::s_num_channels);
  for (std::size_t f = 0; f < n_frames; ++f) {
    for (int t = 0; t < FrameT::s_time_samples_per_frame; ++t) {
      const char* cursor = reinterpret_cast<const char*>(&frames[f].adc_words[t][0]);
      auto* row = out.data() + (f * FrameT::s_time_samples_per_frame + t) * FrameT::s_num_channels;
      for (int p = 0; p < FrameT::s_num_channels / channels_per_subframe; ++p) {
        if (p == 3) {
          // For the last subframe, back up four bytes so the 32-byte load ends at the row boundary.
          cursor -= 4;
        }
        __m256i regi = _mm256_lddqu_si256(reinterpret_cast<const __m256i*>(cursor));
        if (p == 3) {
          // Move the extra four bytes to the end, where expansion ignores them.
          regi = _mm256_permutevar8x32_epi32(regi, _mm256_setr_epi32(1, 2, 3, 4, 5, 6, 7, 0));
        }
        _mm256_storeu_si256(reinterpret_cast<__m256i*>(row + p * channels_per_subframe), expand_subframe(regi));
        cursor += bytes_per_subframe;
      }
    }
  }
  return out;
}

template ADCArray
expand_frames<fddetdataformats::WIBEthFrame>(const fddetdataformats::WIBEthFrame*, std::size_t);
template ADCArray
expand_frames<fddetdataformats::TDEEthFrame>(const fddetdataformats::TDEEthFrame*, std::size_t);

ADCArray
expand_fragment(const daqdataformats::Fragment& fragment)
{
  using daqdataformats::FragmentType;
  const auto type = fragment.get_fragment_type();
  switch (type) {
    case FragmentType::kWIBEth:
      return expand_payload<fddetdataformats::WIBEthFrame>(fragment);
    case FragmentType::kTDEEth:
      return expand_payload<fddetdataformats::TDEEthFrame>(fragment);
    default:
      throw std::invalid_argument(fmt::format("Unsupported fragment type {} ({})",
                                              daqdataformats::fragment_type_to_string(type),
                                              fragment.get_fragment_type_code()));
  }
}

} // namespace dunedaq::protodqmproc
