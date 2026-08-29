cmake_minimum_required(VERSION 3.15)
project(iitm_dynamic_rescheduling C CXX)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_executable(iitm_validator
    src/main.cpp
    src/metadata_validator.cpp
    src/model.cpp
    src/algorithms.cpp
    src/sha256.c
)

target_include_directories(iitm_validator PRIVATE include)

add_executable(iitm_experiment
    src/experiment_main.cpp
    src/calibration.cpp
    src/evaluation.cpp
    src/experiment_io.cpp
    src/experiment_runner.cpp
    src/instance_generator.cpp
    src/numpy_pcg64.cpp
    src/metadata_validator.cpp
    src/model.cpp
    src/algorithms.cpp
    src/sha256.c
)

target_include_directories(iitm_experiment PRIVATE include)

add_executable(iitm_activation_probe
    tools/activation_probe.cpp
    src/experiment_io.cpp
    src/experiment_runner.cpp
    src/instance_generator.cpp
    src/numpy_pcg64.cpp
    src/model.cpp
    src/algorithms.cpp
    src/sha256.c
)

target_include_directories(iitm_activation_probe PRIVATE include)

add_executable(iitm_partial_activation_probe
    tools/partial_activation_probe.cpp
    src/experiment_io.cpp
    src/experiment_runner.cpp
    src/instance_generator.cpp
    src/numpy_pcg64.cpp
    src/model.cpp
    src/algorithms.cpp
    src/sha256.c
)

target_include_directories(iitm_partial_activation_probe PRIVATE include)

add_executable(iitm_model_validator_smoke
    tests/model_validator_smoke.cpp
    src/model.cpp
)

target_include_directories(iitm_model_validator_smoke PRIVATE include)

add_executable(iitm_algorithm_contract_smoke
    tests/algorithm_contract_smoke.cpp
    src/algorithms.cpp
    src/model.cpp
)

target_include_directories(iitm_algorithm_contract_smoke PRIVATE include)

add_executable(iitm_experiment_io_smoke
    tests/experiment_io_smoke.cpp
    src/experiment_io.cpp
    src/algorithms.cpp
    src/model.cpp
    src/sha256.c
)

target_include_directories(iitm_experiment_io_smoke PRIVATE include)

add_executable(iitm_instance_generator_smoke
    tests/instance_generator_smoke.cpp
    src/instance_generator.cpp
    src/numpy_pcg64.cpp
    src/experiment_io.cpp
    src/experiment_runner.cpp
    src/algorithms.cpp
    src/model.cpp
    src/sha256.c
)

target_include_directories(iitm_instance_generator_smoke PRIVATE include)

add_executable(iitm_experiment_runner_smoke
    tests/experiment_runner_smoke.cpp
    src/experiment_runner.cpp
    src/algorithms.cpp
    src/model.cpp
)

target_include_directories(iitm_experiment_runner_smoke PRIVATE include)

add_executable(iitm_calibration_statistics_smoke
    tests/calibration_statistics_smoke.cpp
    src/calibration.cpp
    src/instance_generator.cpp
    src/numpy_pcg64.cpp
    src/experiment_io.cpp
    src/experiment_runner.cpp
    src/algorithms.cpp
    src/model.cpp
    src/sha256.c
)

target_include_directories(iitm_calibration_statistics_smoke PRIVATE include)

enable_testing()
add_test(NAME model_validator_smoke COMMAND iitm_model_validator_smoke)
add_test(NAME algorithm_contract_smoke COMMAND iitm_algorithm_contract_smoke)
add_test(NAME experiment_runner_smoke COMMAND iitm_experiment_runner_smoke)
add_test(NAME calibration_statistics_smoke COMMAND iitm_calibration_statistics_smoke)
add_test(
    NAME experiment_io_smoke
    COMMAND iitm_experiment_io_smoke
        ${CMAKE_SOURCE_DIR}/data/raw/SHA256SUMS/scenario_catalog.csv
        ${CMAKE_BINARY_DIR}/experiment_io_smoke_output)
add_test(
    NAME instance_generator_smoke
    COMMAND iitm_instance_generator_smoke
        ${CMAKE_SOURCE_DIR}/data/raw/SHA256SUMS/experiment_metadata.yaml
        ${CMAKE_SOURCE_DIR}/data/raw/SHA256SUMS/scenario_catalog.csv
        ${CMAKE_BINARY_DIR}/instance_generator_smoke_output)
add_test(
    NAME partial_activation_probe_smoke
    COMMAND iitm_partial_activation_probe
        ${CMAKE_SOURCE_DIR}/data/raw/SHA256SUMS
        ${CMAKE_BINARY_DIR}/partial_activation_probe_smoke.csv
        1)
