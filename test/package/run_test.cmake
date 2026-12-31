# The graph_qt_package test: installs the build in BUILD_DIR into a scratch
# prefix, then configures, builds and runs the project beside this file against
# that prefix. Everything it writes is under BUILD_DIR/package_test/CONFIG.

function(run)
  execute_process(COMMAND ${ARGV} COMMAND_ERROR_IS_FATAL ANY)
endfunction()

set(_work "${BUILD_DIR}/package_test/${CONFIG}")
# A header or a target dropped from the install must not survive from an
# earlier run.
file(REMOVE_RECURSE "${_work}")

# Empty in a single-config build that sets no CMAKE_BUILD_TYPE.
set(_config_args "")
if(CONFIG)
  set(_config_args --config "${CONFIG}")
endif()
run("${CMAKE_COMMAND}" --install "${BUILD_DIR}" ${_config_args}
  --prefix "${_work}/prefix")

# Semicolons would split the argument on its way through run().
set(_prefix_path "${_work}/prefix" ${PREFIX_PATH})
string(REPLACE ";" "\\;" _prefix_path "${_prefix_path}")

set(_args
  -G Ninja
  "-DCMAKE_BUILD_TYPE=${CONFIG}"
  "-DCMAKE_CXX_COMPILER=${CXX_COMPILER}"
  "-DCMAKE_PREFIX_PATH=${_prefix_path}")
if(TOOLCHAIN_FILE)
  # The Qt that this build was made with, not one vcpkg would install anew.
  list(APPEND _args
    "-DCMAKE_TOOLCHAIN_FILE=${TOOLCHAIN_FILE}"
    "-DVCPKG_MANIFEST_MODE=OFF"
    "-DVCPKG_INSTALLED_DIR=${VCPKG_INSTALLED_DIR}"
    "-DVCPKG_TARGET_TRIPLET=${VCPKG_TARGET_TRIPLET}")
endif()

execute_process(
  COMMAND "${CMAKE_COMMAND}" -S "${CMAKE_CURRENT_LIST_DIR}" -B "${_work}/build"
    ${_args}
  COMMAND_ERROR_IS_FATAL ANY)
run("${CMAKE_COMMAND}" --build "${_work}/build")

# The Qt in vcpkg.json is static and has its platform plugin linked in only by
# the test executables here, so with it the program is built but not run.
if(NOT TOOLCHAIN_FILE)
  run("${CMAKE_COMMAND}" -E env QT_QPA_PLATFORM=offscreen
    "${_work}/build/graph_qt_package_test")
endif()
