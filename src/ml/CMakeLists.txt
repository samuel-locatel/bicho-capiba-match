# Funciona standalone (cmake -S src/ml -B build-ml) e via add_subdirectory(src/ml).
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  cmake_minimum_required(VERSION 3.14)
  project(match_ml LANGUAGES CXX)
  set(CMAKE_CXX_STANDARD 17)
  set(CMAKE_CXX_STANDARD_REQUIRED ON)
  set(CMAKE_CXX_EXTENSIONS OFF)
  enable_testing()
endif()

set(MATCH_ML_SRC_DIR "${CMAKE_CURRENT_SOURCE_DIR}/..")
set(MATCH_ML_TEST_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../tests/ml")

set(MATCH_ML_WARNINGS)
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
  set(MATCH_ML_WARNINGS -Wall -Wextra -Wpedantic)
endif()

add_library(match_ml STATIC
  features.cpp
  gower.cpp
  knn.cpp
  logreg.cpp
  rng.cpp
  synth.cpp
  metrics.cpp
  model_io.cpp
  matcher.cpp
)
target_include_directories(match_ml PUBLIC "${MATCH_ML_SRC_DIR}")
target_compile_features(match_ml PUBLIC cxx_std_17)
target_compile_options(match_ml PRIVATE ${MATCH_ML_WARNINGS})

add_executable(match_train tools/train_main.cpp)
target_link_libraries(match_train PRIVATE match_ml)
target_compile_options(match_train PRIVATE ${MATCH_ML_WARNINGS})

find_package(Threads REQUIRED)
add_executable(match_ml_tests
  "${MATCH_ML_TEST_DIR}/test_main.cpp"
  "${MATCH_ML_TEST_DIR}/test_gower.cpp"
  "${MATCH_ML_TEST_DIR}/test_features.cpp"
  "${MATCH_ML_TEST_DIR}/test_knn.cpp"
  "${MATCH_ML_TEST_DIR}/test_logreg.cpp"
  "${MATCH_ML_TEST_DIR}/test_metrics.cpp"
  "${MATCH_ML_TEST_DIR}/test_model_io.cpp"
  "${MATCH_ML_TEST_DIR}/test_synth.cpp"
  "${MATCH_ML_TEST_DIR}/test_matcher.cpp"
  "${MATCH_ML_TEST_DIR}/test_regression_ranking.cpp"
)
# test_regression_ranking usa o modelo real do repo (sobrescrevível por MATCH_MODEL_PATH no ambiente).
get_filename_component(MATCH_ML_MODEL_DEFAULT "${CMAKE_CURRENT_SOURCE_DIR}/../../models/match_model.txt" ABSOLUTE)
target_compile_definitions(match_ml_tests PRIVATE MATCH_MODEL_DEFAULT_PATH="${MATCH_ML_MODEL_DEFAULT}")
target_include_directories(match_ml_tests PRIVATE "${MATCH_ML_TEST_DIR}")
target_link_libraries(match_ml_tests PRIVATE match_ml Threads::Threads)
target_compile_options(match_ml_tests PRIVATE ${MATCH_ML_WARNINGS})

# add_test só tem efeito se enable_testing() foi chamado (aqui no modo standalone, ou na raiz).
add_test(NAME match_ml_tests COMMAND match_ml_tests WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")
