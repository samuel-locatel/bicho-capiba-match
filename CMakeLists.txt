cmake_minimum_required(VERSION 3.20)
project(bicho_capiba_match LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(BC_SANITIZE    "ASan + UBSan"         OFF)
option(BC_TSAN        "ThreadSanitizer"      OFF)
option(BC_WERROR      "Warnings viram erro"  OFF)

if(BC_SANITIZE AND BC_TSAN)
  message(FATAL_ERROR "BC_SANITIZE e BC_TSAN não podem ser usados juntos")
endif()

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Debug CACHE STRING "Tipo de build" FORCE)
endif()

# Sanitizers são globais e vêm ANTES do add_subdirectory(src/ml): a lib de ML também é instrumentada.
if(BC_SANITIZE)
  add_compile_options(-fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer)
  add_link_options(-fsanitize=address,undefined)
endif()
if(BC_TSAN)
  add_compile_options(-fsanitize=thread -fno-omit-frame-pointer)
  add_link_options(-fsanitize=thread)
endif()

find_package(Threads REQUIRED)
enable_testing()

# Warnings só nos alvos do servidor (nunca impõe -Werror no código da ML).
add_library(bc_warnings INTERFACE)
target_compile_options(bc_warnings INTERFACE -Wall -Wextra -Wpedantic -Wshadow -Wnon-virtual-dtor)
if(BC_WERROR)
  target_compile_options(bc_warnings INTERFACE -Werror)
endif()

if(NOT EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/src/ml/CMakeLists.txt)
  message(FATAL_ERROR "src/ml/CMakeLists.txt não encontrado: a libmatch_ml é obrigatória para o servidor")
endif()
add_subdirectory(src/ml)

add_library(bc_server_core STATIC
  src/server/json/Json.cpp
  src/server/net/Socket.cpp
  src/server/net/ThreadPool.cpp
  src/server/net/SignalPipe.cpp
  src/server/http/Response.cpp
  src/server/http/Parser.cpp
  src/server/http/Router.cpp
  src/server/http/Middleware.cpp
  src/server/http/Connection.cpp
  src/server/app/Logger.cpp
  src/server/app/Config.cpp
  src/server/app/Normalize.cpp
  src/server/app/Catalog.cpp
  src/server/app/Validation.cpp
  src/server/app/MlAdapter.cpp
  src/server/app/Handlers.cpp
)
target_include_directories(bc_server_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src/server)
target_link_libraries(bc_server_core PUBLIC match_ml Threads::Threads PRIVATE bc_warnings)

add_executable(match_server src/server/main.cpp)
target_link_libraries(match_server PRIVATE bc_server_core bc_warnings)

add_executable(server_unit_tests
  tests/harness/main.cpp
  tests/unit/test_json.cpp
  tests/unit/test_parser.cpp
  tests/unit/test_router.cpp
  tests/unit/test_cors.cpp
  tests/unit/test_config.cpp
  tests/unit/test_validation.cpp
  tests/unit/test_catalog.cpp
  tests/unit/test_handlers.cpp
  tests/unit/test_demo_catalog.cpp
)
target_include_directories(server_unit_tests PRIVATE tests/harness)
target_link_libraries(server_unit_tests PRIVATE bc_server_core bc_warnings)

add_executable(server_integration_tests
  tests/harness/main.cpp
  tests/integration/test_server.cpp
  tests/integration/test_fuzz.cpp
  tests/integration/test_load.cpp
)
target_include_directories(server_integration_tests PRIVATE tests/harness tests/integration)
target_link_libraries(server_integration_tests PRIVATE bc_server_core bc_warnings)

add_test(NAME server_unit
         COMMAND server_unit_tests --fixtures=${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures
                 --tmp=${CMAKE_CURRENT_BINARY_DIR} --model=${CMAKE_CURRENT_SOURCE_DIR}/models/match_model.txt)
add_test(NAME server_integration
         COMMAND server_integration_tests --server=$<TARGET_FILE:match_server>
                 --fixtures=${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures --tmp=${CMAKE_CURRENT_BINARY_DIR}
                 --model=${CMAKE_CURRENT_SOURCE_DIR}/models/match_model.txt)
set_tests_properties(server_integration PROPERTIES TIMEOUT 600)

# Exportador do snapshot (Node 18+). Só registra se houver node no PATH.
find_program(BC_NODE node)
if(BC_NODE)
  add_test(NAME export_catalog
           COMMAND ${BC_NODE} --test ${CMAKE_CURRENT_SOURCE_DIR}/scripts/export-catalog.test.mjs)
  set_tests_properties(export_catalog PROPERTIES ENVIRONMENT "MATCH_SERVER=$<TARGET_FILE:match_server>")
endif()
