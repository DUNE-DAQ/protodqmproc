/**
 * @file DataReader.hpp
 *
 * Opens an HDF5 raw data file, runs header checks and loads TDEEth/WIBEth fragments into RAM,
 * timing each step.
 *
 * This is part of the DUNE DAQ Application Framework, copyright 2020.
 * Licensing/copyright details are in the COPYING file that you should have
 * received with this code.
 */

#ifndef PROTODQMPROC_INCLUDE_PROTODQMPROC_DATAREADER_HPP_
#define PROTODQMPROC_INCLUDE_PROTODQMPROC_DATAREADER_HPP_

#include "protodqmproc/HeaderChecks.hpp"
#include "protodqmproc/Timing.hpp"

#include "daqdataformats/Fragment.hpp"
#include "daqdataformats/SourceID.hpp"
#include "daqdataformats/TriggerRecordHeader.hpp"
#include "daqdataformats/Types.hpp"
#include "hdf5libs/HDF5RawDataFile.hpp"

#include <cstddef>
#include <filesystem>
#include <memory>
#include <vector>

namespace dunedaq::protodqmproc {

using RecordID = hdf5libs::HDF5RawDataFile::record_id_t;

/// @brief One kWIBEth or kTDEEth fragment loaded into RAM, with its header-check results.
struct LoadedFragment
{
  daqdataformats::SourceID source_id;
  daqdataformats::FragmentType fragment_type{ daqdataformats::FragmentType::kUnknown };
  std::shared_ptr<const daqdataformats::Fragment> fragment;
  CheckReport checks;
  Nanoseconds load_time{ 0 }; ///< Time spent in HDF5RawDataFile::get_frag_ptr
  std::size_t size_bytes = 0; ///< Fragment size including its header
};

/// @brief Timing of one DataReader::load_record() call; kept separately so it outlives the data.
struct RecordLoadTiming
{
  std::size_t file_index = 0;
  RecordID record_id{ 0, 0 };
  Nanoseconds header_load_time{ 0 };    ///< get_trh_ptr
  Nanoseconds fragments_load_time{ 0 }; ///< Sum of LoadedFragment::load_time
  Nanoseconds checks_time{ 0 };         ///< TRH + fragment header checks
  Nanoseconds total_time{ 0 };          ///< Wall time of load_record()
  std::size_t bytes_loaded = 0;         ///< Sum of LoadedFragment::size_bytes
  std::size_t n_fragments = 0;          ///< Number of fragments loaded
};

/// @brief One trigger record: its header and its kWIBEth/kTDEEth fragments.
struct LoadedRecord
{
  std::size_t file_index = 0; ///< Index of the input file; set by the caller of load_record()
  RecordID record_id{ 0, 0 };
  std::shared_ptr<const daqdataformats::TriggerRecordHeader> header;
  CheckReport header_checks;
  /// Only kWIBEth and kTDEEth fragments. Left empty when header_checks failed (fragments are not read).
  std::vector<LoadedFragment> fragments;
  RecordLoadTiming timing;
};

/**
 * @brief Reads one HDF5 raw data file.
 *
 * Not thread-safe: HDF5 is used without its thread-safety build, so every call must come from the
 * same thread. Loaded fragments are owned by shared_ptr and outlive the reader.
 */
class DataReader
{
public:
  /// @brief Opens @p path (timed), indexes its records (timed) and runs the file-level checks.
  explicit DataReader(const std::filesystem::path& path);

  DataReader(const DataReader&) = delete;
  DataReader& operator=(const DataReader&) = delete;

  const std::filesystem::path& path() const { return m_path; }

  /// @brief Time spent constructing hdf5libs::HDF5RawDataFile.
  Nanoseconds open_time() const { return m_open_time; }

  /// @brief Time spent in HDF5RawDataFile::get_all_record_ids().
  Nanoseconds index_time() const { return m_index_time; }

  const CheckReport& file_checks() const { return m_file_checks; }

  /// @brief Value of the "run_number" file attribute; 0 if absent.
  daqdataformats::run_number_t run_number() const { return m_run_number; }

  const std::vector<RecordID>& record_ids() const { return m_record_ids; }

  /**
   * @brief Reads the TriggerRecordHeader and, if its checks pass, every kWIBEth/kTDEEth fragment of
   * record @p rid into RAM, running the header checks and timing each step.
   *
   * LoadedRecord::file_index is left at 0; the caller sets it.
   */
  LoadedRecord load_record(const RecordID& rid);

private:
  std::filesystem::path m_path;
  std::unique_ptr<hdf5libs::HDF5RawDataFile> m_file;
  Nanoseconds m_open_time{ 0 };
  Nanoseconds m_index_time{ 0 };
  CheckReport m_file_checks;
  daqdataformats::run_number_t m_run_number = 0;
  std::vector<RecordID> m_record_ids;
};

} // namespace dunedaq::protodqmproc

#endif // PROTODQMPROC_INCLUDE_PROTODQMPROC_DATAREADER_HPP_
