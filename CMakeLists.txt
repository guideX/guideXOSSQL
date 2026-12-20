cmake_minimum_required(VERSION 3.16)

project(guideXOSSqlDatabase LANGUAGES CXX)

find_package(Threads REQUIRED)

set(CMAKE_CXX_STANDARD 11)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(gxos_database STATIC
    database/database_wal_codec.cpp
    database/database_record_codec.cpp
    database/database_writable_catalog.cpp
    database/database_writable.cpp
    database/database_format.cpp
    database/database_checksum.cpp
    database/database_io.cpp
    database/database_native_io.cpp
    database/database_header.cpp
    database/database_page.cpp
    database/database_file.cpp
    database/database_engine.cpp
    database/database_buffer.cpp
    database/database_catalog.cpp
    database/database_index.cpp
    database/database_heap.cpp
    database/database_wal.cpp
    database/portable/gx_allocator.cpp
    database/portable/gx_allocator_hosted.cpp
    database/portable/gx_array.cpp
    database/portable/gx_page_visit_set.cpp
    database/portable/gx_index_boolean_key.cpp
    database/portable/gx_index_integer_key.cpp
    database/portable/gx_index_text_key.cpp
    database/portable/gx_index_physical_key.cpp
    database/portable/gx_index_leaf_entry.cpp
    database/portable/gx_index_leaf_traversal.cpp
    database/portable/gx_index_internal_node.cpp
    database/portable/gx_index_tree_descent.cpp
    database/portable/gx_index_lookup.cpp
    database/portable/gx_owned_page.cpp
    database/portable/gx_heap_page_builder.cpp
    database/portable/gx_recovered_pages.cpp
    database/portable/gx_page_cache.cpp
    database/portable/gx_page_codec.cpp
    database/portable/gx_wal_record.cpp
    database/portable/gx_wal_scan.cpp
    database/portable/gx_wal_page_image.cpp
    database/portable/gx_transaction_pages.cpp
    database/portable/gx_transaction_page_index.cpp
    database/portable/gx_transaction_page_overlay.cpp
    database/database_transaction.cpp
    database/database_relational.cpp
    database/database_sql_token.cpp
    database/database_sql_tokenizer.cpp
    database/database_sql_parser.cpp
    database/database_sql_expr.cpp
    database/database_sql.cpp
)
target_include_directories(gxos_database PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/database")
target_link_libraries(gxos_database PUBLIC Threads::Threads)

# Used by the strict profile's cross-process compatibility qualification.
add_executable(sql_writable_interop_hosted tests/sql_writable_interop_hosted.cpp)
target_link_libraries(sql_writable_interop_hosted PRIVATE gxos_database)

if(MSVC)
    target_compile_options(gxos_database PRIVATE /W4)
else()
    target_compile_options(gxos_database PRIVATE -Wall -Wextra)
endif()

enable_testing()

add_executable(database_storage_tests tests/database_storage_test.cpp)
target_link_libraries(database_storage_tests PRIVATE gxos_database)
if(MSVC)
    target_compile_options(database_storage_tests PRIVATE /W4)
else()
    target_compile_options(database_storage_tests PRIVATE -Wall -Wextra)
endif()

add_test(NAME database_storage_tests COMMAND database_storage_tests)

add_executable(database_relational_test tests/database_relational_test.cpp)
target_link_libraries(database_relational_test PRIVATE gxos_database)
if(MSVC)
    target_compile_options(database_relational_test PRIVATE /W4)
else()
    target_compile_options(database_relational_test PRIVATE -Wall -Wextra)
endif()

add_test(NAME database_relational_test COMMAND database_relational_test)

add_executable(database_transaction_test tests/database_transaction_test.cpp)
target_link_libraries(database_transaction_test PRIVATE gxos_database)
if(MSVC)
    target_compile_options(database_transaction_test PRIVATE /W4)
else()
    target_compile_options(database_transaction_test PRIVATE -Wall -Wextra)
endif()

add_test(NAME database_transaction_test COMMAND database_transaction_test)

add_executable(database_sql_test tests/database_sql_test.cpp)
target_link_libraries(database_sql_test PRIVATE gxos_database)
if(MSVC)
    target_compile_options(database_sql_test PRIVATE /W4)
else()
    target_compile_options(database_sql_test PRIVATE -Wall -Wextra)
endif()

add_test(NAME database_sql_test COMMAND database_sql_test)

add_executable(database_index_test tests/database_index_test.cpp)
target_link_libraries(database_index_test PRIVATE gxos_database)
if(MSVC)
    target_compile_options(database_index_test PRIVATE /W4)
else()
    target_compile_options(database_index_test PRIVATE -Wall -Wextra)
endif()

add_test(NAME database_index_test COMMAND database_index_test)

add_executable(database_ndb1r4p11r3r_test
    tests/database_ndb1r4p11r3r_test.cpp
)
target_link_libraries(database_ndb1r4p11r3r_test PRIVATE gxos_database)
target_include_directories(database_ndb1r4p11r3r_test PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/database/portable"
)
if(MSVC)
    target_compile_options(database_ndb1r4p11r3r_test PRIVATE /W4)
else()
    target_compile_options(database_ndb1r4p11r3r_test PRIVATE -Wall -Wextra)
endif()
add_test(NAME database_ndb1r4p11r3r_test COMMAND database_ndb1r4p11r3r_test)

add_executable(database_ndb1r4p11r3s_test
    tests/database_ndb1r4p11r3s_test.cpp
)
target_link_libraries(database_ndb1r4p11r3s_test PRIVATE gxos_database)
target_include_directories(database_ndb1r4p11r3s_test PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/database/portable"
)
if(MSVC)
    target_compile_options(database_ndb1r4p11r3s_test PRIVATE /W4)
else()
    target_compile_options(database_ndb1r4p11r3s_test PRIVATE -Wall -Wextra)
endif()
add_test(NAME database_ndb1r4p11r3s_test COMMAND database_ndb1r4p11r3s_test)

add_executable(database_ndb1r4p11r3t_test
    tests/database_ndb1r4p11r3t_test.cpp
    tests/database_ndb1r4p11r3t_portable_a.cpp
    tests/database_ndb1r4p11r3t_portable_b.cpp
)
target_link_libraries(database_ndb1r4p11r3t_test PRIVATE gxos_database)
target_include_directories(database_ndb1r4p11r3t_test PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/database/portable"
)
if(MSVC)
    target_compile_options(database_ndb1r4p11r3t_test PRIVATE /W4)
else()
    target_compile_options(database_ndb1r4p11r3t_test PRIVATE -Wall -Wextra)
endif()
add_test(NAME database_ndb1r4p11r3t_test COMMAND database_ndb1r4p11r3t_test)

add_executable(database_ndb1r4p11r3u_test
    tests/database_ndb1r4p11r3u_test.cpp
)
target_link_libraries(database_ndb1r4p11r3u_test PRIVATE gxos_database)
target_include_directories(database_ndb1r4p11r3u_test PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/database/portable"
)
if(MSVC)
    target_compile_options(database_ndb1r4p11r3u_test PRIVATE /W4)
else()
    target_compile_options(database_ndb1r4p11r3u_test PRIVATE -Wall -Wextra)
endif()
add_test(NAME database_ndb1r4p11r3u_test COMMAND database_ndb1r4p11r3u_test)

add_executable(database_ndb1r4p11r3v_test
    tests/database_ndb1r4p11r3v_test.cpp
)
target_link_libraries(database_ndb1r4p11r3v_test PRIVATE gxos_database)
target_include_directories(database_ndb1r4p11r3v_test PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/database/portable"
)
if(MSVC)
    target_compile_options(database_ndb1r4p11r3v_test PRIVATE /W4)
else()
    target_compile_options(database_ndb1r4p11r3v_test PRIVATE -Wall -Wextra)
endif()
add_test(NAME database_ndb1r4p11r3v_test COMMAND database_ndb1r4p11r3v_test)

add_executable(database_ndb1r4p11r3w_test
    tests/database_ndb1r4p11r3w_test.cpp
)
target_link_libraries(database_ndb1r4p11r3w_test PRIVATE gxos_database)
target_include_directories(database_ndb1r4p11r3w_test PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/database/portable"
)
if(MSVC)
    target_compile_options(database_ndb1r4p11r3w_test PRIVATE /W4)
else()
    target_compile_options(database_ndb1r4p11r3w_test PRIVATE -Wall -Wextra)
endif()
add_test(NAME database_ndb1r4p11r3w_test COMMAND database_ndb1r4p11r3w_test)

add_executable(database_ndb1r4p11r3x_test
    tests/database_ndb1r4p11r3x_test.cpp
)
target_link_libraries(database_ndb1r4p11r3x_test PRIVATE gxos_database)
target_include_directories(database_ndb1r4p11r3x_test PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/database/portable"
)
target_compile_definitions(database_ndb1r4p11r3x_test PRIVATE
    GX_R3X_FIXTURE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/NDB1R4P11R3X_hosted_leaf_512.hex"
)
if(MSVC)
    target_compile_options(database_ndb1r4p11r3x_test PRIVATE /W4)
else()
    target_compile_options(database_ndb1r4p11r3x_test PRIVATE -Wall -Wextra)
endif()
add_test(NAME database_ndb1r4p11r3x_test COMMAND database_ndb1r4p11r3x_test)

add_executable(database_ndb1r4p11r3y_test
    tests/database_ndb1r4p11r3y_test.cpp
)
target_link_libraries(database_ndb1r4p11r3y_test PRIVATE gxos_database)
target_include_directories(database_ndb1r4p11r3y_test PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/database/portable"
)
target_compile_definitions(database_ndb1r4p11r3y_test PRIVATE
    GX_R3Y_FIXTURE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/NDB1R4P11R3X_hosted_leaf_512.hex"
)
if(MSVC)
    target_compile_options(database_ndb1r4p11r3y_test PRIVATE /W4)
else()
    target_compile_options(database_ndb1r4p11r3y_test PRIVATE -Wall -Wextra)
endif()
add_test(NAME database_ndb1r4p11r3y_test COMMAND database_ndb1r4p11r3y_test)

add_executable(database_ndb1r4p11r3z_test
    tests/database_ndb1r4p11r3z_test.cpp
)
target_link_libraries(database_ndb1r4p11r3z_test PRIVATE gxos_database)
target_include_directories(database_ndb1r4p11r3z_test PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/database/portable"
)
if(MSVC)
    target_compile_options(database_ndb1r4p11r3z_test PRIVATE /W4)
else()
    target_compile_options(database_ndb1r4p11r3z_test PRIVATE -Wall -Wextra)
endif()
add_test(NAME database_ndb1r4p11r3z_test COMMAND database_ndb1r4p11r3z_test)

add_executable(database_ndb1r4p11r3aa_test
    tests/database_ndb1r4p11r3aa_test.cpp
)
target_link_libraries(database_ndb1r4p11r3aa_test PRIVATE gxos_database)
target_include_directories(database_ndb1r4p11r3aa_test PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/database/portable"
)
if(MSVC)
    target_compile_options(database_ndb1r4p11r3aa_test PRIVATE /W4)
else()
    target_compile_options(database_ndb1r4p11r3aa_test PRIVATE -Wall -Wextra)
endif()
add_test(NAME database_ndb1r4p11r3aa_test COMMAND database_ndb1r4p11r3aa_test)

add_executable(database_ndb1r4p11r3ab_test
    tests/database_ndb1r4p11r3ab_test.cpp
)
target_link_libraries(database_ndb1r4p11r3ab_test PRIVATE gxos_database)
target_include_directories(database_ndb1r4p11r3ab_test PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/database/portable"
)
target_compile_definitions(database_ndb1r4p11r3ab_test PRIVATE
    GX_R3AB_FIXTURE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/NDB1R4P11R3AA_production_internal_tree.hex"
)
if(MSVC)
    target_compile_options(database_ndb1r4p11r3ab_test PRIVATE /W4)
else()
    target_compile_options(database_ndb1r4p11r3ab_test PRIVATE -Wall -Wextra)
endif()
add_test(NAME database_ndb1r4p11r3ab_test COMMAND database_ndb1r4p11r3ab_test)

add_executable(database_ndb1r4p11r3ac_test
    tests/database_ndb1r4p11r3ac_test.cpp
)
target_link_libraries(database_ndb1r4p11r3ac_test PRIVATE gxos_database)
target_include_directories(database_ndb1r4p11r3ac_test PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/database/portable"
)
target_compile_definitions(database_ndb1r4p11r3ac_test PRIVATE
    GX_R3AC_FIXTURE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/NDB1R4P11R3AA_production_internal_tree.hex"
)
if(MSVC)
    target_compile_options(database_ndb1r4p11r3ac_test PRIVATE /W4)
else()
    target_compile_options(database_ndb1r4p11r3ac_test PRIVATE -Wall -Wextra)
endif()
add_test(NAME database_ndb1r4p11r3ac_test COMMAND database_ndb1r4p11r3ac_test)

add_executable(database_ndb1r4p11r3ad_test
    tests/database_ndb1r4p11r3ad_test.cpp
)
target_link_libraries(database_ndb1r4p11r3ad_test PRIVATE gxos_database)
target_include_directories(database_ndb1r4p11r3ad_test PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/database/portable"
)
target_compile_definitions(database_ndb1r4p11r3ad_test PRIVATE
    GX_R3AD_FIXTURE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/NDB1R4P11R3AC_production_range_tree.hex"
)
if(MSVC)
    target_compile_options(database_ndb1r4p11r3ad_test PRIVATE /W4)
else()
    target_compile_options(database_ndb1r4p11r3ad_test PRIVATE -Wall -Wextra)
endif()
add_test(NAME database_ndb1r4p11r3ad_test COMMAND database_ndb1r4p11r3ad_test)

add_executable(database_ndb1r4p11r3ae_test
    tests/database_ndb1r4p11r3ae_test.cpp
)
target_link_libraries(database_ndb1r4p11r3ae_test PRIVATE
    gxos_database Threads::Threads)
if(MSVC)
    target_compile_options(database_ndb1r4p11r3ae_test PRIVATE /W4)
else()
    target_compile_options(database_ndb1r4p11r3ae_test PRIVATE -Wall -Wextra)
endif()
add_test(NAME database_ndb1r4p11r3ae_test COMMAND database_ndb1r4p11r3ae_test)

# The native page-provider seam is compiled only when a checked guideXOS
# Server source tree is supplied. It includes the real Server C declarations
# and, for its hosted contract test, the real native file-bridge implementation.
set(GX_GUIDEXOS_SERVER_SOURCE_DIR "" CACHE PATH
    "guideXOS Server source root used to qualify the native SQL page-provider boundary")
if(GX_GUIDEXOS_SERVER_SOURCE_DIR AND
   EXISTS "${GX_GUIDEXOS_SERVER_SOURCE_DIR}/kernel/core/include/kernel/native_database_file.h" AND
   EXISTS "${GX_GUIDEXOS_SERVER_SOURCE_DIR}/kernel/core/native_database_file.cpp")
    add_library(gxos_native_sql_index_page_provider STATIC
        database/native/gx_native_sql_index_page_provider.cpp
        database/native/gx_native_sql_read_service.cpp
    )
    target_include_directories(gxos_native_sql_index_page_provider PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/database/native"
        "${CMAKE_CURRENT_SOURCE_DIR}/database"
        "${CMAKE_CURRENT_SOURCE_DIR}/database/portable"
    )
    target_link_libraries(gxos_native_sql_index_page_provider PUBLIC gxos_database)
    if(MSVC)
        target_compile_options(gxos_native_sql_index_page_provider PRIVATE /W4)
    else()
        target_compile_options(gxos_native_sql_index_page_provider PRIVATE -Wall -Wextra)
        target_compile_options(gxos_native_sql_index_page_provider PRIVATE
            -iquote "${GX_GUIDEXOS_SERVER_SOURCE_DIR}/kernel/core/include")
    endif()
    if(MSVC)
        target_compile_options(gxos_native_sql_index_page_provider PRIVATE
            "/external:I${GX_GUIDEXOS_SERVER_SOURCE_DIR}/kernel/core/include")
    endif()

    add_executable(database_ndb1r4p11r3af_test
        tests/database_ndb1r4p11r3af_test.cpp
        "${GX_GUIDEXOS_SERVER_SOURCE_DIR}/kernel/core/native_database_file.cpp"
    )
    target_include_directories(database_ndb1r4p11r3af_test PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/database/native"
    )
    target_link_libraries(database_ndb1r4p11r3af_test PRIVATE
        gxos_native_sql_index_page_provider gxos_database)
    if(MSVC)
        target_compile_options(database_ndb1r4p11r3af_test PRIVATE /W4)
    else()
        target_compile_options(database_ndb1r4p11r3af_test PRIVATE -Wall -Wextra)
        target_compile_options(database_ndb1r4p11r3af_test PRIVATE
            -iquote "${GX_GUIDEXOS_SERVER_SOURCE_DIR}/kernel/core/include")
    endif()
    if(MSVC)
        target_compile_options(database_ndb1r4p11r3af_test PRIVATE
            "/external:I${GX_GUIDEXOS_SERVER_SOURCE_DIR}/kernel/core/include")
    endif()
    add_test(NAME database_ndb1r4p11r3af_test COMMAND database_ndb1r4p11r3af_test)

    # R3AG repeats the source-backed immutable-image boundary with stronger
    # root-owner and SHA-256 preservation checks. The same fixture and bridge
    # helpers are compiled from R3AF's test source to avoid a second harness.
    if(WIN32)
        add_executable(database_ndb1r4p11r3ag_test
            tests/database_ndb1r4p11r3af_test.cpp
            tests/gx_sha256_windows.cpp
            "${GX_GUIDEXOS_SERVER_SOURCE_DIR}/kernel/core/native_database_file.cpp"
        )
        target_compile_definitions(database_ndb1r4p11r3ag_test PRIVATE
            GX_R3AG_QUALIFICATION=1
        )
        target_include_directories(database_ndb1r4p11r3ag_test PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}/database/native"
        )
        target_link_libraries(database_ndb1r4p11r3ag_test PRIVATE
            gxos_native_sql_index_page_provider gxos_database bcrypt)
        if(MSVC)
            target_compile_options(database_ndb1r4p11r3ag_test PRIVATE /W4)
            target_compile_options(database_ndb1r4p11r3ag_test PRIVATE
                "/external:I${GX_GUIDEXOS_SERVER_SOURCE_DIR}/kernel/core/include")
        else()
            target_compile_options(database_ndb1r4p11r3ag_test PRIVATE -Wall -Wextra)
            target_compile_options(database_ndb1r4p11r3ag_test PRIVATE
                -iquote "${GX_GUIDEXOS_SERVER_SOURCE_DIR}/kernel/core/include")
        endif()
        add_test(NAME database_ndb1r4p11r3ag_test COMMAND database_ndb1r4p11r3ag_test)
        add_test(NAME database_ndb1r4p11rah_fixture_test
            COMMAND database_ndb1r4p11r3ag_test --verify-fixture
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/NDB1R4P11R3AH")
        add_test(NAME database_ndb1r4p11r3ag_native_link
            COMMAND powershell -NoProfile -ExecutionPolicy Bypass
                -File "${CMAKE_CURRENT_SOURCE_DIR}/tools/qualify_ndb1r4p11r3ag_native_link.ps1"
                -ServerSourceDir "${GX_GUIDEXOS_SERVER_SOURCE_DIR}"
                -OutputRoot "${CMAKE_CURRENT_BINARY_DIR}/r3ag-native-link-runs")
    endif()
elseif(GX_GUIDEXOS_SERVER_SOURCE_DIR)
    message(FATAL_ERROR
        "GX_GUIDEXOS_SERVER_SOURCE_DIR does not contain the checked native database bridge declarations and implementation")
endif()

add_executable(database_sql7_test tests/database_sql7_test.cpp)
target_link_libraries(database_sql7_test PRIVATE gxos_database)
if(MSVC)
    target_compile_options(database_sql7_test PRIVATE /W4)
else()
    target_compile_options(database_sql7_test PRIVATE -Wall -Wextra)
endif()

add_test(NAME database_sql7_test COMMAND database_sql7_test)

add_executable(database_sql8_test tests/database_sql8_test.cpp)
target_link_libraries(database_sql8_test PRIVATE gxos_database)
if(MSVC)
    target_compile_options(database_sql8_test PRIVATE /W4)
else()
    target_compile_options(database_sql8_test PRIVATE -Wall -Wextra)
endif()

add_test(NAME database_sql8_test COMMAND database_sql8_test)

add_executable(database_sql9_test tests/database_sql9_test.cpp)
target_link_libraries(database_sql9_test PRIVATE gxos_database)
if(MSVC)
    target_compile_options(database_sql9_test PRIVATE /W4)
else()
    target_compile_options(database_sql9_test PRIVATE -Wall -Wextra)
endif()

add_test(NAME database_sql9_test COMMAND database_sql9_test)

add_executable(database_sql9r_test tests/database_sql9r_test.cpp)
target_link_libraries(database_sql9r_test PRIVATE gxos_database)
if(MSVC)
    target_compile_options(database_sql9r_test PRIVATE /W4)
else()
    target_compile_options(database_sql9r_test PRIVATE -Wall -Wextra)
endif()

add_test(NAME database_sql9r_test COMMAND database_sql9r_test)

add_executable(database_native_io_test tests/database_native_io_test.cpp)
target_link_libraries(database_native_io_test PRIVATE gxos_database)
if(MSVC)
    target_compile_options(database_native_io_test PRIVATE /W4)
else()
    target_compile_options(database_native_io_test PRIVATE -Wall -Wextra)
endif()
add_test(NAME database_native_io_test COMMAND database_native_io_test)

# Keep the portable-runtime primitives independently buildable from the SQL
# engine; the reference model and fault-injection allocator live in the test.
add_executable(database_portable_runtime_test
    database/portable/gx_allocator.cpp
    database/portable/gx_allocator_hosted.cpp
    database/portable/gx_array.cpp
    database/portable/gx_page_visit_set.cpp
    database/portable/gx_index_text_key.cpp
    database/portable/gx_owner.cpp
    database/portable/gx_string.cpp
    tests/gx_test_allocator.cpp
    tests/database_portable_runtime_test.cpp
)
target_include_directories(database_portable_runtime_test PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/database/portable"
    "${CMAKE_CURRENT_SOURCE_DIR}/tests"
)
if(MSVC)
    target_compile_options(database_portable_runtime_test PRIVATE /W4)
else()
    target_compile_options(database_portable_runtime_test PRIVATE -Wall -Wextra)
endif()
add_test(NAME database_portable_runtime_test COMMAND database_portable_runtime_test)

add_executable(database_wal_portable_test
    tests/gx_test_allocator.cpp
    tests/database_wal_portable_test.cpp
)
target_link_libraries(database_wal_portable_test PRIVATE gxos_database)
target_include_directories(database_wal_portable_test PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/database/portable"
    "${CMAKE_CURRENT_SOURCE_DIR}/tests"
)
if(MSVC)
    target_compile_options(database_wal_portable_test PRIVATE /W4)
else()
    target_compile_options(database_wal_portable_test PRIVATE -Wall -Wextra)
endif()
add_test(NAME database_wal_portable_test COMMAND database_wal_portable_test)

add_executable(database_wal_page_portable_test
    tests/gx_test_allocator.cpp
    tests/database_wal_page_portable_test.cpp
)
target_link_libraries(database_wal_page_portable_test PRIVATE gxos_database)
target_include_directories(database_wal_page_portable_test PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/database/portable"
    "${CMAKE_CURRENT_SOURCE_DIR}/tests"
)
if(MSVC)
    target_compile_options(database_wal_page_portable_test PRIVATE /W4)
else()
    target_compile_options(database_wal_page_portable_test PRIVATE -Wall -Wextra)
endif()
add_test(NAME database_wal_page_portable_test COMMAND database_wal_page_portable_test)

add_executable(database_wal_recovery_portable_test
    tests/gx_test_allocator.cpp
    tests/database_wal_recovery_portable_test.cpp
)
target_link_libraries(database_wal_recovery_portable_test PRIVATE gxos_database)
target_include_directories(database_wal_recovery_portable_test PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/database/portable"
    "${CMAKE_CURRENT_SOURCE_DIR}/tests"
)
if(MSVC)
    target_compile_options(database_wal_recovery_portable_test PRIVATE /W4)
else()
    target_compile_options(database_wal_recovery_portable_test PRIVATE -Wall -Wextra)
endif()
add_test(NAME database_wal_recovery_portable_test COMMAND database_wal_recovery_portable_test)

add_executable(database_ndb1r4p5_test
    tests/gx_test_allocator.cpp
    tests/database_ndb1r4p5_test.cpp
)
target_link_libraries(database_ndb1r4p5_test PRIVATE gxos_database)
target_include_directories(database_ndb1r4p5_test PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/database/portable"
    "${CMAKE_CURRENT_SOURCE_DIR}/tests"
)
if(MSVC)
    target_compile_options(database_ndb1r4p5_test PRIVATE /W4)
else()
    target_compile_options(database_ndb1r4p5_test PRIVATE -Wall -Wextra)
endif()
add_test(NAME database_ndb1r4p5_test COMMAND database_ndb1r4p5_test)

add_executable(database_ndb1r4p6_test
    tests/gx_test_allocator.cpp
    tests/database_ndb1r4p6_test.cpp
)
target_link_libraries(database_ndb1r4p6_test PRIVATE gxos_database)
target_include_directories(database_ndb1r4p6_test PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/database/portable"
    "${CMAKE_CURRENT_SOURCE_DIR}/tests"
)
if(MSVC)
    target_compile_options(database_ndb1r4p6_test PRIVATE /W4)
else()
    target_compile_options(database_ndb1r4p6_test PRIVATE -Wall -Wextra)
endif()
add_test(NAME database_ndb1r4p6_test COMMAND database_ndb1r4p6_test)

add_executable(database_ndb1r4p7_test
    tests/database_ndb1r4p7_test.cpp
)
target_link_libraries(database_ndb1r4p7_test PRIVATE gxos_database)
target_include_directories(database_ndb1r4p7_test PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/database/portable"
)
if(MSVC)
    target_compile_options(database_ndb1r4p7_test PRIVATE /W4)
else()
    target_compile_options(database_ndb1r4p7_test PRIVATE -Wall -Wextra)
endif()
add_test(NAME database_ndb1r4p7_test COMMAND database_ndb1r4p7_test)

add_executable(database_ndb1r4p8_test
    tests/database_ndb1r4p8_test.cpp
)
target_link_libraries(database_ndb1r4p8_test PRIVATE gxos_database)
target_include_directories(database_ndb1r4p8_test PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/database/portable"
)
if(MSVC)
    target_compile_options(database_ndb1r4p8_test PRIVATE /W4)
else()
    target_compile_options(database_ndb1r4p8_test PRIVATE -Wall -Wextra)
endif()
add_test(NAME database_ndb1r4p8_test COMMAND database_ndb1r4p8_test)

add_executable(database_heap_page_construction_test
    tests/database_heap_page_construction_test.cpp
)
target_link_libraries(database_heap_page_construction_test PRIVATE gxos_database)
target_include_directories(database_heap_page_construction_test PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/database/portable"
)
if(MSVC)
    target_compile_options(database_heap_page_construction_test PRIVATE /W4)
else()
    target_compile_options(database_heap_page_construction_test PRIVATE -Wall -Wextra)
endif()
add_test(NAME database_heap_page_construction_test
    COMMAND database_heap_page_construction_test)

add_executable(database_owned_page_test
    tests/gx_test_allocator.cpp
    tests/database_owned_page_test.cpp
)
target_link_libraries(database_owned_page_test PRIVATE gxos_database)
target_include_directories(database_owned_page_test PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/database/portable"
    "${CMAKE_CURRENT_SOURCE_DIR}/tests"
)
if(MSVC)
    target_compile_options(database_owned_page_test PRIVATE /W4)
else()
    target_compile_options(database_owned_page_test PRIVATE -Wall -Wextra)
endif()
add_test(NAME database_owned_page_test COMMAND database_owned_page_test)

add_executable(database_cache_publication_test
    tests/gx_test_allocator.cpp
    tests/database_cache_publication_test.cpp
)
target_link_libraries(database_cache_publication_test PRIVATE gxos_database)
target_include_directories(database_cache_publication_test PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/database/portable"
    "${CMAKE_CURRENT_SOURCE_DIR}/tests"
)
if(MSVC)
    target_compile_options(database_cache_publication_test PRIVATE /W4)
else()
    target_compile_options(database_cache_publication_test PRIVATE -Wall -Wextra)
endif()
add_test(NAME database_cache_publication_test COMMAND database_cache_publication_test)

option(GX_ENABLE_PORTABLE_SANITIZERS "Enable ASan and UBSan for portable runtime and leaf traversal tests" OFF)
if(GX_ENABLE_PORTABLE_SANITIZERS AND NOT MSVC)
    target_compile_options(database_portable_runtime_test PRIVATE
        -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(database_portable_runtime_test PRIVATE
        -fsanitize=address,undefined)
    target_compile_options(database_ndb1r4p11r3x_test PRIVATE
        -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(database_ndb1r4p11r3x_test PRIVATE
        -fsanitize=address,undefined)
    target_compile_options(database_ndb1r4p11r3y_test PRIVATE
        -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(database_ndb1r4p11r3y_test PRIVATE
        -fsanitize=address,undefined)
    target_compile_options(database_ndb1r4p11r3z_test PRIVATE
        -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(database_ndb1r4p11r3z_test PRIVATE
        -fsanitize=address,undefined)
endif()

add_executable(gxdb_cli tools/gxdb_cli.cpp)
target_link_libraries(gxdb_cli PRIVATE gxos_database)
if(MSVC)
    target_compile_options(gxdb_cli PRIVATE /W4)
else()
    target_compile_options(gxdb_cli PRIVATE -Wall -Wextra)
endif()

# Header codec parity test. The strict provider-only build is exercised by
# tools/probe_sql_freestanding1_header.ps1.
add_executable(database_freestanding_header_test tests/database_freestanding_header_test.cpp)
target_link_libraries(database_freestanding_header_test PRIVATE gxos_database)
add_test(NAME database_freestanding_header_test COMMAND database_freestanding_header_test)
