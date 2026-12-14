/**
 * @file HeaderChecks.cpp
 *
 * Simple integrity checks on file, TriggerRecordHeader and Fragment headers.
 *
 * This is part of the DUNE DAQ Application Framework, copyright 2020.
 * Licensing/copyright details are in the COPYING file that you should have
 * received with this code.
 */

#include "protodqmproc/HeaderChecks.hpp"

#include "daqdataformats/FragmentHeader.hpp"
#include "daqdataformats/TriggerRecordHeaderData.hpp"
#include "fddetdataformats/TDEEthFrame.hpp"
#include "fddetdataformats/WIBEthFrame.hpp"

#include "fmt/format.h"

#include <algorithm>
#include <cstddef>
#include <string>
#include <utility>

namespace dunedaq::protodqmproc {
namespace {

template<typename... Args>
void
add_check(CheckReport& report, const char* name, bool passed, fmt::format_string<Args...> format, Args&&... args)
{
  if (passed) {
    report.add(name, true);
  } else {
    report.add(name, false, fmt::format(format, std::forward<Args>(args)...));
  }
}

} // namespace

CheckReport
check_file(hdf5libs::HDF5RawDataFile& file, std::size_t n_records)
{
  CheckReport report;
  report.results.reserve(4);

  const bool is_trigger_record = file.is_trigger_record_type();
  report.add("file_record_type",
             is_trigger_record,
             is_trigger_record ? std::string{} : fmt::format("expected TriggerRecord, found '{}'", file.get_record_type()));

  const auto attributes = file.get_attribute_names();
  add_check(report,
            "file_run_number_attribute",
            std::find(attributes.begin(), attributes.end(), "run_number") != attributes.end(),
            "expected attribute '{}', found no such attribute",
            "run_number");
  add_check(report,
            "file_application_name_attribute",
            std::find(attributes.begin(), attributes.end(), "application_name") != attributes.end(),
            "expected attribute '{}', found no such attribute",
            "application_name");
  add_check(report, "file_has_records", n_records > 0, "expected at least one record, found {}", n_records);
  return report;
}

CheckReport
check_trigger_record_header(const daqdataformats::TriggerRecordHeader& trh,
                            daqdataformats::run_number_t file_run_number,
                            std::size_t n_fragment_datasets)
{
  using daqdataformats::TriggerRecordHeaderData;

  CheckReport report;
  report.results.reserve(5);

  const auto header = trh.get_header();
  add_check(report,
            "trh_marker",
            header.trigger_record_header_marker == TriggerRecordHeaderData::s_trigger_record_header_magic,
            "expected {:#010x}, found {:#010x}",
            TriggerRecordHeaderData::s_trigger_record_header_magic,
            header.trigger_record_header_marker);
  add_check(report,
            "trh_version",
            header.version == TriggerRecordHeaderData::s_trigger_record_header_version,
            "expected {}, found {}",
            TriggerRecordHeaderData::s_trigger_record_header_version,
            header.version);
  const auto run_number = trh.get_run_number();
  add_check(report, "trh_run_number", run_number == file_run_number, "expected {}, found {}", file_run_number, run_number);
  const auto component_count = trh.get_num_requested_components();
  add_check(report,
            "trh_component_count",
            component_count == n_fragment_datasets,
            "expected {}, found {}",
            n_fragment_datasets,
            component_count);
  const auto status_bits = trh.get_status_bits();
  add_check(report, "trh_status_bits", status_bits.none(), "expected no status bits, found {:#010x}", status_bits.to_ulong());
  return report;
}

CheckReport
check_fragment_header(const daqdataformats::Fragment& fragment, const daqdataformats::TriggerRecordHeader& trh)
{
  using daqdataformats::FragmentHeader;
  using daqdataformats::FragmentType;

  const auto fragment_type = fragment.get_fragment_type();
  const bool is_wibeth = fragment_type == FragmentType::kWIBEth;
  const bool has_frames = is_wibeth || fragment_type == FragmentType::kTDEEth;

  CheckReport report;
  report.results.reserve(has_frames ? 7 : 6);

  const auto header = fragment.get_header();
  add_check(report,
            "fragment_marker",
            header.fragment_header_marker == FragmentHeader::s_fragment_header_marker,
            "expected {:#010x}, found {:#010x}",
            FragmentHeader::s_fragment_header_marker,
            header.fragment_header_marker);
  add_check(report,
            "fragment_version",
            header.version == FragmentHeader::s_fragment_header_version,
            "expected {}, found {}",
            FragmentHeader::s_fragment_header_version,
            header.version);
  const auto trigger_number = fragment.get_trigger_number();
  const auto expected_trigger_number = trh.get_trigger_number();
  add_check(report,
            "fragment_trigger_number",
            trigger_number == expected_trigger_number,
            "expected {}, found {}",
            expected_trigger_number,
            trigger_number);
  const auto run_number = fragment.get_run_number();
  const auto expected_run_number = trh.get_run_number();
  add_check(report,
            "fragment_run_number",
            run_number == expected_run_number,
            "expected {}, found {}",
            expected_run_number,
            run_number);
  const auto window_begin = fragment.get_window_begin();
  const auto window_end = fragment.get_window_end();
  add_check(report,
            "fragment_window",
            window_begin < window_end,
            "expected window_begin < window_end, found window_begin={} and window_end={}",
            window_begin,
            window_end);
  const auto status_bits = fragment.get_status_bits();
  add_check(report,
            "fragment_status_bits",
            status_bits.none(),
            "expected no status bits, found {:#010x}",
            status_bits.to_ulong());
  if (has_frames) {
    const auto frame_size = is_wibeth ? sizeof(fddetdataformats::WIBEthFrame) : sizeof(fddetdataformats::TDEEthFrame);
    const auto payload_size = fragment.get_data_size();
    add_check(report,
              "fragment_payload_size",
              payload_size > 0 && payload_size % frame_size == 0,
              "expected a positive multiple of {} bytes, found {} bytes",
              frame_size,
              payload_size);
  }
  return report;
}

} // namespace dunedaq::protodqmproc
