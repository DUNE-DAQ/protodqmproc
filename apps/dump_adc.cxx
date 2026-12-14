/**
 * @file dump_adc.cxx
 *
 * Dumps raw ADC arrays for the prototype test event display.
 *
 * This is part of the DUNE DAQ Application Framework, copyright 2020.
 * Licensing/copyright details are in the COPYING file that you should have
 * received with this code.
 */

#include "protodqmproc/DataReader.hpp"
#include "protodqmproc/FrameExpansion.hpp"
#include "protodqmproc/Timing.hpp"

#include "CLI/CLI.hpp"
#include "detchannelmaps/TPCChannelMap.hpp"

#include <fmt/format.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace dunedaq::protodqmproc;

namespace {

using dunedaq::daqdataformats::FragmentType;
using dunedaq::daqdataformats::run_number_t;
using dunedaq::detchannelmaps::TPCChannelMap;
using dunedaq::fddetdataformats::TDEEthFrame;
using dunedaq::fddetdataformats::WIBEthFrame;

constexpr std::array<char, 3> kPlaneNames{ 'U', 'V', 'X' };
constexpr unsigned kUnmappedChannel = static_cast<unsigned>(-1);
constexpr std::int16_t kMissingADC = -1;
constexpr int kClockHz = 62500000;
constexpr std::size_t kSamplesPerFrame = WIBEthFrame::s_time_samples_per_frame;
static_assert(kSamplesPerFrame == TDEEthFrame::s_time_samples_per_frame);

struct ReadoutFormat
{
  std::string_view name;
  double ticks_per_sample;
  std::uint64_t ticks_per_frame;
};

constexpr ReadoutFormat kWIBEth{ "WIBEth", 32.0, 2048 };
constexpr ReadoutFormat kTDEEth{ "TDEEth", 31.25, 2000 };

struct MappedChannel
{
  unsigned offline;
  unsigned frame_column;
  unsigned output_column = 0;
};

// Each fragment covers a consecutive span in the plane's list of channel mappings.
struct FragmentSpan
{
  const ADCArray* adc;
  std::vector<std::uint64_t> frame_timestamps;
  std::size_t first_mapping;
  std::size_t n_mappings = 0;
};

struct Plane
{
  explicit Plane(ReadoutFormat readout_format)
    : format(readout_format)
  {
  }

  ReadoutFormat format;
  std::vector<MappedChannel> channels;
  std::vector<FragmentSpan> fragments;
};

struct Output
{
  const std::filesystem::path& directory;
  std::string input_file_json;
  run_number_t run;
};

std::string
quote_json(std::string_view value)
{
  std::string quoted;
  quoted.reserve(value.size() + 2);
  quoted.push_back('"');
  for (const unsigned char c : value) {
    if (c == '"' || c == '\\') {
      quoted.push_back('\\');
      quoted.push_back(static_cast<char>(c));
    } else if (c < 0x20) {
      fmt::format_to(std::back_inserter(quoted), "\\u{:04x}", static_cast<unsigned>(c));
    } else {
      quoted.push_back(static_cast<char>(c));
    }
  }
  quoted.push_back('"');
  return quoted;
}

void
finish_write(std::ofstream& stream, const std::filesystem::path& path)
{
  stream.close();
  if (!stream) {
    throw std::runtime_error(fmt::format("Could not write '{}'", path.string()));
  }
}

void
write_npy(const std::filesystem::path& path,
          std::size_t n_samples,
          std::size_t n_channels,
          std::span<const std::int16_t> samples)
{
  static_assert(std::endian::native == std::endian::little, "The NPY payload must be little-endian");
  constexpr std::size_t preamble_size = 10;
  constexpr std::size_t alignment = 64;
  std::string header = fmt::format("{{'descr': '<i2', 'fortran_order': False, 'shape': ({}, {}), }}", n_samples, n_channels);
  header.append(alignment - 1 - (preamble_size + header.size()) % alignment, ' ');
  header.push_back('\n');
  const std::array<unsigned char, preamble_size> preamble{ 0x93,
                                                         'N',
                                                         'U',
                                                         'M',
                                                         'P',
                                                         'Y',
                                                         1,
                                                         0,
                                                         static_cast<unsigned char>(header.size() & 0xff),
                                                         static_cast<unsigned char>(header.size() >> 8) };

  std::ofstream stream(path, std::ios::binary);
  stream.write(reinterpret_cast<const char*>(preamble.data()), static_cast<std::streamsize>(preamble.size()));
  stream.write(header.data(), static_cast<std::streamsize>(header.size()));
  stream.write(reinterpret_cast<const char*>(samples.data()), static_cast<std::streamsize>(samples.size_bytes()));
  finish_write(stream, path);
}

void
write_plane(Plane& plane, unsigned crp, unsigned plane_id, const RecordID& record_id, const Output& output)
{
  const auto [first, last] = std::ranges::minmax_element(plane.channels, {}, &MappedChannel::offline);
  const auto first_channel = first->offline;
  const auto n_channels = static_cast<std::size_t>(last->offline - first_channel) + 1;
  auto first_timestamp = plane.fragments.front().frame_timestamps.front();
  auto last_timestamp = first_timestamp;
  for (const auto& fragment : plane.fragments) {
    const auto [first_frame, last_frame] = std::ranges::minmax_element(fragment.frame_timestamps);
    first_timestamp = std::min(first_timestamp, *first_frame);
    last_timestamp = std::max(last_timestamp, *last_frame);
  }
  const auto row_for_timestamp = [first_timestamp, ticks_per_sample = plane.format.ticks_per_sample](std::uint64_t timestamp) {
    return static_cast<std::size_t>(std::llround(static_cast<double>(timestamp - first_timestamp) / ticks_per_sample));
  };
  const auto n_samples = row_for_timestamp(last_timestamp) + kSamplesPerFrame;

  const auto plane_name = kPlaneNames[plane_id];
  const auto [record, sequence] = record_id;
  const auto stem = fmt::format("run{:06d}_rec{:06d}.{:04d}_crp{}_plane{}", output.run, record, sequence, crp, plane_name);
  std::vector<std::int16_t> samples;
  if (n_samples > samples.max_size() / n_channels) {
    throw std::runtime_error(fmt::format("ADC array for '{}' is too large ({} x {})", stem, n_samples, n_channels));
  }
  samples.resize(n_samples * n_channels, kMissingADC);

  // Use row 0 as scratch space to count distinct offline channels before copying the data.
  std::size_t n_channels_with_data = 0;
  for (auto& channel : plane.channels) {
    channel.output_column = channel.offline - first_channel;
    auto& seen = samples[channel.output_column];
    if (seen == kMissingADC) {
      ++n_channels_with_data;
      seen = 0;
    }
  }
  std::fill_n(samples.begin(), n_channels, kMissingADC);

  for (const auto& fragment : plane.fragments) {
    const auto mappings = std::span(plane.channels).subspan(fragment.first_mapping, fragment.n_mappings);
    const auto cols = fragment.adc->cols();
    const auto* source = fragment.adc->data();
    for (const auto timestamp : fragment.frame_timestamps) {
      auto* destination = samples.data() + row_for_timestamp(timestamp) * n_channels;
      for (std::size_t row = 0; row < kSamplesPerFrame; ++row) {
        for (const auto& channel : mappings) {
          destination[channel.output_column] = source[channel.frame_column];
        }
        destination += n_channels;
        source += cols;
      }
    }
  }

  write_npy(output.directory / (stem + ".npy"), n_samples, n_channels, samples);
  const auto json_path = output.directory / (stem + ".json");
  std::ofstream json(json_path, std::ios::binary);
  json << fmt::format("{{\n"
                      "  \"input_file\": {},\n"
                      "  \"run\": {},\n"
                      "  \"record\": {},\n"
                      "  \"sequence\": {},\n"
                      "  \"crp\": {},\n"
                      "  \"plane\": {},\n"
                      "  \"plane_name\": \"{}\",\n"
                      "  \"fragment_type\": \"{}\",\n"
                      "  \"first_channel\": {},\n"
                      "  \"n_channels\": {},\n"
                      "  \"n_samples\": {},\n"
                      "  \"n_channels_with_data\": {},\n"
                      "  \"ticks_per_sample\": {},\n"
                      "  \"clock_hz\": {},\n"
                      "  \"first_timestamp\": {}\n"
                      "}}\n",
                      output.input_file_json,
                      output.run,
                      record,
                      sequence,
                      crp,
                      plane_id,
                      plane_name,
                      plane.format.name,
                      first_channel,
                      n_channels,
                      n_samples,
                      n_channels_with_data,
                      plane.format.ticks_per_sample,
                      kClockHz,
                      first_timestamp);
  finish_write(json, json_path);

  fmt::print("{}: {} x {}, {} channels with data\n", stem, n_samples, n_channels, n_channels_with_data);
}

std::size_t
dump_record(const LoadedRecord& record, TPCChannelMap& channel_map, const Output& output)
{
  const auto& [number, sequence] = record.record_id;
  if (!record.header_checks.all_passed()) {
    fmt::print(stderr, "Skipping record {}.{}: {}\n", number, sequence, record.header_checks.failure_summary());
    return 0;
  }

  std::vector<ADCArray> expanded;
  expanded.reserve(record.fragments.size()); // Plane spans keep pointers into this vector.
  std::map<std::pair<unsigned, unsigned>, Plane> planes;
  for (const auto& fragment : record.fragments) {
    if (!fragment.checks.all_passed()) {
      fmt::print(stderr,
                 "Skipping fragment {} in record {}.{}: {}\n",
                 fragment.source_id.to_string(),
                 number,
                 sequence,
                 fragment.checks.failure_summary());
      continue;
    }

    const auto& adc = expanded.emplace_back(expand_fragment(*fragment.fragment));
    const bool is_wib = fragment.fragment_type == FragmentType::kWIBEth;
    const auto format = is_wib ? kWIBEth : kTDEEth;
    const auto* data = fragment.fragment->get_data();
    const auto* wib_frames = reinterpret_cast<const WIBEthFrame*>(data);
    const auto* tde_frames = reinterpret_cast<const TDEEthFrame*>(data);
    const auto& header = is_wib ? wib_frames->daq_header : tde_frames->daq_header;
    const auto n_frames = static_cast<std::size_t>(adc.rows()) / kSamplesPerFrame;
    std::vector<std::uint64_t> frame_timestamps;
    frame_timestamps.reserve(n_frames);
    std::size_t discontinuities = 0;
    for (std::size_t f = 0; f < n_frames; ++f) {
      const auto timestamp = is_wib ? wib_frames[f].daq_header.get_timestamp()
                                    : tde_frames[f].daq_header.get_timestamp();
      if (!frame_timestamps.empty() &&
          (timestamp <= frame_timestamps.back() || timestamp - frame_timestamps.back() != format.ticks_per_frame)) {
        ++discontinuities;
      }
      frame_timestamps.push_back(timestamp);
    }
    if (discontinuities != 0) {
      fmt::print(stderr,
                 "Fragment {} in record {}.{}: {} timestamp discontinuities; frames placed by their own timestamps\n",
                 fragment.source_id.to_string(),
                 number,
                 sequence,
                 discontinuities);
    }
    const FragmentSpan* first_span = nullptr;
    for (unsigned column = 0; column < static_cast<unsigned>(adc.cols()); ++column) {
      const auto offline = channel_map.get_offline_channel_from_det_crate_slot_stream_chan(
        header.det_id, header.crate_id, header.slot_id, header.stream_id, column);
      if (offline == kUnmappedChannel) {
        continue;
      }
      const auto plane_id = channel_map.get_plane_from_offline_channel(offline);
      const auto crp = channel_map.get_element_id_from_offline_channel(offline);
      if (plane_id >= kPlaneNames.size() || crp == kUnmappedChannel) {
        continue;
      }

      auto& plane = planes.try_emplace({ crp, plane_id }, format).first->second;
      if (plane.fragments.empty() || plane.fragments.back().adc != &adc) {
        if (plane.format.ticks_per_sample != format.ticks_per_sample) {
          throw std::runtime_error(fmt::format("Mixed fragment types in record {}.{}, CRP {}, plane {}",
                                               number,
                                               sequence,
                                               crp,
                                               kPlaneNames[plane_id]));
        }
        if (first_span == nullptr) {
          first_span = &plane.fragments.emplace_back(FragmentSpan{ &adc, std::move(frame_timestamps), plane.channels.size() });
        } else {
          plane.fragments.push_back({ &adc, first_span->frame_timestamps, plane.channels.size() });
        }
      }
      plane.channels.push_back({ offline, column });
      ++plane.fragments.back().n_mappings;
    }
  }

  for (auto& [key, plane] : planes) {
    write_plane(plane, key.first, key.second, record.record_id, output);
  }
  return planes.size();
}

} // namespace

int
main(int argc, const char* argv[])
{
  CLI::App app{ "Dump ADC samples for the prototype test event display" };
  std::filesystem::path input_file;
  std::filesystem::path output_dir = "adc_dump";
  std::size_t max_records = 1;
  std::string channel_map_name = "PD2VDTPCChannelMap";

  app.add_option("input_file", input_file, "Input HDF5 file")->required()->check(CLI::ExistingFile);
  app.add_option("-o,--output-dir", output_dir, "Output directory")->capture_default_str();
  app.add_option("-n,--max-records", max_records, "Maximum records to read (0 = all)")->capture_default_str();
  app.add_option("--channel-map", channel_map_name, "TPC channel map plugin")->capture_default_str();
  CLI11_PARSE(app, argc, argv);

  const Stopwatch wall;
  try {
    DataReader reader(input_file);
    if (!reader.file_checks().all_passed()) {
      fmt::print(stderr, "Cannot read '{}': {}\n", input_file.string(), reader.file_checks().failure_summary());
      return 1;
    }

    const auto channel_map = dunedaq::detchannelmaps::make_tpc_map(channel_map_name);
    std::filesystem::create_directories(output_dir);
    const Output output{ output_dir, quote_json(input_file.filename().string()), reader.run_number() };
    const auto& ids = reader.record_ids();
    const auto limit = max_records == 0 ? ids.size() : std::min(ids.size(), max_records);
    std::size_t planes_written = 0;
    for (std::size_t index = 0; index < limit; ++index) {
      planes_written += dump_record(reader.load_record(ids[index]), *channel_map, output);
    }
    fmt::print("Wrote {} planes in {:.3f} s\n", planes_written, to_ms(wall.elapsed()) / 1000.0);
  } catch (const std::exception& error) {
    fmt::print(stderr, "protodqm_dump_adc: {}\n", error.what());
    return 1;
  }
  return 0;
}
