/**
 * @file HeaderChecks.hpp
 *
 * Simple integrity checks on file, TriggerRecordHeader and Fragment headers.
 * Each check produces one named boolean, matching the "bool per metric" DQM output type.
 *
 * This is part of the DUNE DAQ Application Framework, copyright 2020.
 * Licensing/copyright details are in the COPYING file that you should have
 * received with this code.
 */

#ifndef PROTODQMPROC_INCLUDE_PROTODQMPROC_HEADERCHECKS_HPP_
#define PROTODQMPROC_INCLUDE_PROTODQMPROC_HEADERCHECKS_HPP_

#include "daqdataformats/Fragment.hpp"
#include "daqdataformats/TriggerRecordHeader.hpp"
#include "daqdataformats/Types.hpp"
#include "hdf5libs/HDF5RawDataFile.hpp"

#include <algorithm>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace dunedaq::protodqmproc {

/// @brief Outcome of one named check.
struct CheckResult
{
  std::string name;   ///< Stable identifier, e.g. "fragment_header_version"
  bool passed = false;
  std::string detail; ///< Empty when passed; human-readable reason (expected vs found) when failed
};

/// @brief Ordered collection of check outcomes for one object (file, record header or fragment).
struct CheckReport
{
  std::vector<CheckResult> results;

  void add(std::string name, bool passed, std::string detail = {})
  {
    results.push_back(CheckResult{ std::move(name), passed, passed ? std::string{} : std::move(detail) });
  }

  bool all_passed() const
  {
    return std::all_of(results.begin(), results.end(), [](const CheckResult& r) { return r.passed; });
  }

  /// @brief "name: detail; name: detail" for every failed check; empty if all passed.
  std::string failure_summary() const
  {
    std::string summary;
    for (const CheckResult& r : results) {
      if (r.passed) {
        continue;
      }
      if (!summary.empty()) {
        summary += "; ";
      }
      summary += r.name + ": " + r.detail;
    }
    return summary;
  }
};

/**
 * @brief File-level checks.
 *
 * - "file_record_type": record type is TriggerRecord (TimeSlice files fail this check).
 * - "file_run_number_attribute": the "run_number" attribute is present.
 * - "file_application_name_attribute": the "application_name" attribute is present.
 * - "file_has_records": @p n_records > 0.
 */
CheckReport
check_file(hdf5libs::HDF5RawDataFile& file, std::size_t n_records);

/**
 * @brief TriggerRecordHeader checks.
 *
 * - "trh_marker": marker == TriggerRecordHeaderData::s_trigger_record_header_magic.
 * - "trh_version": version == TriggerRecordHeaderData::s_trigger_record_header_version.
 * - "trh_run_number": run number == @p file_run_number.
 * - "trh_component_count": number of requested components == @p n_fragment_datasets.
 * - "trh_status_bits": no status bits set.
 */
CheckReport
check_trigger_record_header(const daqdataformats::TriggerRecordHeader& trh,
                            daqdataformats::run_number_t file_run_number,
                            std::size_t n_fragment_datasets);

/**
 * @brief Fragment header checks.
 *
 * - "fragment_marker": marker == FragmentHeader::s_fragment_header_marker.
 * - "fragment_version": version == FragmentHeader::s_fragment_header_version.
 * - "fragment_trigger_number": trigger number == TRH trigger number.
 * - "fragment_run_number": run number == TRH run number.
 * - "fragment_window": window_begin < window_end.
 * - "fragment_status_bits": no status bits set.
 * - "fragment_payload_size": for kWIBEth / kTDEEth, the payload is a positive multiple of the frame size.
 */
CheckReport
check_fragment_header(const daqdataformats::Fragment& fragment, const daqdataformats::TriggerRecordHeader& trh);

} // namespace dunedaq::protodqmproc

#endif // PROTODQMPROC_INCLUDE_PROTODQMPROC_HEADERCHECKS_HPP_
