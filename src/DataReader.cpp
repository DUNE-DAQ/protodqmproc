/**
 * @file DataReader.cpp
 *
 * Opens and indexes HDF5 files, checks headers and loads selected fragments into RAM.
 *
 * This is part of the DUNE DAQ Application Framework, copyright 2020.
 * Licensing/copyright details are in the COPYING file that you should have
 * received with this code.
 */

#include "protodqmproc/DataReader.hpp"

#include "daqdataformats/FragmentHeader.hpp"

#include <array>
#include <memory>
#include <utility>

namespace dunedaq::protodqmproc {

DataReader::DataReader(const std::filesystem::path& path)
  : m_path(path)
{
  Stopwatch stage;
  m_file = std::make_unique<hdf5libs::HDF5RawDataFile>(path.string());
  m_open_time = stage.elapsed();

  stage.reset();
  const auto record_ids = m_file->get_all_record_ids();
  m_index_time = stage.elapsed();
  m_record_ids.assign(record_ids.begin(), record_ids.end());

  m_run_number = m_file->get_attribute_if_exists("run_number", daqdataformats::run_number_t{ 0 });
  m_file_checks = check_file(*m_file, m_record_ids.size());
}

LoadedRecord
DataReader::load_record(const RecordID& rid)
{
  using daqdataformats::FragmentType;

  const Stopwatch total;
  LoadedRecord record;
  record.record_id = rid;
  auto& timing = record.timing;
  timing.record_id = rid;

  Stopwatch stage;
  auto header = m_file->get_trh_ptr(rid);
  timing.header_load_time = stage.elapsed();

  stage.reset();
  const auto n_fragment_datasets = m_file->get_fragment_dataset_paths(rid).size();
  record.header_checks = check_trigger_record_header(*header, m_run_number, n_fragment_datasets);
  const bool header_passed = record.header_checks.all_passed();
  timing.checks_time = stage.elapsed();
  record.header = std::move(header);
  if (!header_passed) {
    timing.total_time = total.elapsed();
    return record;
  }

  const auto sources_for = [this, &rid](FragmentType type) {
    return std::pair{ type, m_file->get_source_ids_for_fragment_type(rid, type) };
  };
  const std::array groups{ sources_for(FragmentType::kWIBEth), sources_for(FragmentType::kTDEEth) };
  record.fragments.reserve(groups[0].second.size() + groups[1].second.size());

  for (const auto& [type, source_ids] : groups) {
    for (const auto& source_id : source_ids) {
      stage.reset();
      auto fragment = m_file->get_frag_ptr(rid, source_id);
      const auto load_time = stage.elapsed();
      const auto size_bytes = fragment->get_size();

      stage.reset();
      auto checks = check_fragment_header(*fragment, *record.header);
      timing.checks_time += stage.elapsed();

      timing.fragments_load_time += load_time;
      timing.bytes_loaded += size_bytes;
      record.fragments.push_back({ source_id, type, std::move(fragment), std::move(checks), load_time, size_bytes });
    }
  }

  timing.n_fragments = record.fragments.size();
  timing.total_time = total.elapsed();
  return record;
}

} // namespace dunedaq::protodqmproc
