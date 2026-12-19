# Distributed under the OSI-approved BSD 3-Clause License.  See accompanying
# file LICENSE.rst or https://cmake.org/licensing for details.

cmake_minimum_required(VERSION ${CMAKE_VERSION}) # this file comes with cmake

# If CMAKE_DISABLE_SOURCE_CHANGES is set to true and the source directory is an
# existing directory in our source tree, calling file(MAKE_DIRECTORY) on it
# would cause a fatal error, even though it would be a no-op.
if(NOT EXISTS "/workspace/repos/worktrees/BYD-Battery-Emulator-For-Gen24/tmp_pr25/build-test/gtest/src/gtest")
  file(MAKE_DIRECTORY "/workspace/repos/worktrees/BYD-Battery-Emulator-For-Gen24/tmp_pr25/build-test/gtest/src/gtest")
endif()
file(MAKE_DIRECTORY
  "/workspace/repos/worktrees/BYD-Battery-Emulator-For-Gen24/tmp_pr25/build-test/gtest/src/gtest-build"
  "/workspace/repos/worktrees/BYD-Battery-Emulator-For-Gen24/tmp_pr25/build-test/gtest"
  "/workspace/repos/worktrees/BYD-Battery-Emulator-For-Gen24/tmp_pr25/build-test/gtest/tmp"
  "/workspace/repos/worktrees/BYD-Battery-Emulator-For-Gen24/tmp_pr25/build-test/gtest/src/gtest-stamp"
  "/workspace/repos/worktrees/BYD-Battery-Emulator-For-Gen24/tmp_pr25/build-test/gtest/src"
  "/workspace/repos/worktrees/BYD-Battery-Emulator-For-Gen24/tmp_pr25/build-test/gtest/src/gtest-stamp"
)

set(configSubDirs )
foreach(subDir IN LISTS configSubDirs)
    file(MAKE_DIRECTORY "/workspace/repos/worktrees/BYD-Battery-Emulator-For-Gen24/tmp_pr25/build-test/gtest/src/gtest-stamp/${subDir}")
endforeach()
if(cfgdir)
  file(MAKE_DIRECTORY "/workspace/repos/worktrees/BYD-Battery-Emulator-For-Gen24/tmp_pr25/build-test/gtest/src/gtest-stamp${cfgdir}") # cfgdir has leading slash
endif()
