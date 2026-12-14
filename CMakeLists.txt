cmake_minimum_required(VERSION 3.12)
project(protodqmproc VERSION 0.0.0)

find_package(daq-cmake REQUIRED)
find_package(CLI11 REQUIRED)
find_package(fmt REQUIRED)
find_package(Threads REQUIRED)

daq_setup_environment()
find_package(hdf5libs REQUIRED)
find_package(daqdataformats REQUIRED)
find_package(trgdataformats REQUIRED)
find_package(fddetdataformats REQUIRED)
find_package(detchannelmaps REQUIRED)

find_package(Boost COMPONENTS unit_test_framework REQUIRED)

##############################################################################

# Eigen is not part of the DUNE DAQ externals: fetch the header-only 3.4.0 release once at configure time.
# SOURCE_SUBDIR points at a directory without a CMakeLists.txt, so only the headers are downloaded and
# Eigen's own CMake project (tests, docs, install rules) is never added.
# The minimum version above stays at 3.12: raising it to >= 3.18 turns on CMP0107, which makes the repeated
# find_package(hdf5libs) of this multi-package work area fail on the duplicate hdf5libs::hdf5libs ALIAS.
include(FetchContent)
FetchContent_Declare(eigen
  URL https://gitlab.com/libeigen/eigen/-/archive/3.4.0/eigen-3.4.0.tar.gz
  URL_HASH SHA256=8586084f71f9bde545ee7fa6d00288b264a2b7ac3607b974e54d13e7162c1c72
  DOWNLOAD_EXTRACT_TIMESTAMP TRUE
  SOURCE_SUBDIR do-not-add-subdirectory
)
FetchContent_MakeAvailable(eigen)

##############################################################################


# See https://dune-daq-sw.readthedocs.io/en/latest/packages/daq-cmake/#daq_add_library

daq_add_library(*.cpp LINK_LIBRARIES CLI11::CLI11 fmt::fmt Threads::Threads hdf5libs::hdf5libs daqdataformats::daqdataformats fddetdataformats::fddetdataformats)
target_include_directories(${PROJECT_NAME} SYSTEM PUBLIC $<BUILD_INTERFACE:${eigen_SOURCE_DIR}>)
# Frame expansion is AVX2 (ported from tpglibs). PUBLIC so every translation unit using Eigen is built for
# the same ISA: mixing AVX and non-AVX Eigen instantiations breaks the ODR (e.g. aligned allocation).
target_compile_options(${PROJECT_NAME} PUBLIC -mavx2)

##############################################################################


# See https://dune-daq-sw.readthedocs.io/en/latest/packages/daq-cmake/#daq_add_application

daq_add_application(protodqm_run_dqm run_dqm.cxx LINK_LIBRARIES ${PROJECT_NAME})
# Test display: dumps expanded ADCs per record/CRP/plane for scripts/protodqm_plot_adc.py.
# Only this executable needs the channel map; the library stays independent of it.
daq_add_application(protodqm_dump_adc dump_adc.cxx LINK_LIBRARIES ${PROJECT_NAME} detchannelmaps::detchannelmaps)

##############################################################################


# See https://dune-daq-sw.readthedocs.io/en/latest/packages/daq-cmake/#daq_add_unit_test

daq_add_unit_test(FrameExpansion_test LINK_LIBRARIES ${PROJECT_NAME})

##############################################################################

daq_install()

