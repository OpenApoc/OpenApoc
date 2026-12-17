PROJECT (OpenApoc_Tests CXX C)

# Linked into every test: keeps win32 debug-CRT assert/RTC dialogs from blocking headless runs
# An empty file (#ifdef'd out) on non-win32
set(TEST_SUPPORT_SOURCES test_windows_report_mode.cpp)

set (TEST_LIST test_rect test_voxel test_tilemap test_rng test_images
		test_unicode test_colour test_backtrace test_strings
		test_gravlift_lineoffire test_squad_assignment test_starting_base)

foreach(TEST ${TEST_LIST})
		add_executable(${TEST} ${TEST}.cpp ${TEST_SUPPORT_SOURCES})
		# Just add all libs?
		target_link_libraries(${TEST} OpenApoc_Library OpenApoc_Framework
				OpenApoc_GameState)
		target_compile_definitions(${TEST} PRIVATE -DUNIT_TEST)
		set(test_args)
		if("${TEST}" STREQUAL "test_starting_base")
				list(APPEND test_args --Game.ModPath=${CMAKE_SOURCE_DIR}/data/mods --Game.Mods=base
						--Game.Save.Directory=${CMAKE_CURRENT_BINARY_DIR}/starting-base-saves
						--OpenApoc.NewFeature.SeedRng=false --Config.Read=false --Config.Save=false)
		endif()
		add_test(NAME ${TEST} COMMAND ${TEST}
				--Framework.CD=${CD_PATH} --Framework.Data=${CMAKE_SOURCE_DIR}/data ${test_args})
endforeach()

# test_serialize requires args so needs to be slightly separate
set(TEST test_serialize)
add_executable(${TEST} ${TEST}.cpp ${TEST_SUPPORT_SOURCES})
# Just add all libs?
target_link_libraries(${TEST} OpenApoc_Library OpenApoc_Framework
		OpenApoc_GameState)
target_compile_definitions(${TEST} PRIVATE -DUNIT_TEST)
add_test(NAME ${TEST}_difficulty0 COMMAND ${TEST}
		${CMAKE_SOURCE_DIR}/data/mods/base/data/submods/org.openapoc.base/difficulty0
		${CMAKE_SOURCE_DIR}/data/mods/base/base_gamestate
		--Framework.CD=${CD_PATH} --Framework.Data=${CMAKE_SOURCE_DIR}/data)

# test_lab_assignment requires args (same as test_serialize)
set(TEST test_lab_assignment)
add_executable(${TEST} ${TEST}.cpp ${TEST_SUPPORT_SOURCES})
target_link_libraries(${TEST} OpenApoc_Library OpenApoc_Framework
		OpenApoc_GameState)
target_compile_definitions(${TEST} PRIVATE -DUNIT_TEST)
add_test(NAME ${TEST} COMMAND ${TEST}
		${CMAKE_SOURCE_DIR}/data/mods/base/data/submods/org.openapoc.base/difficulty0
		${CMAKE_SOURCE_DIR}/data/mods/base/base_gamestate
		--Framework.CD=${CD_PATH} --Framework.Data=${CMAKE_SOURCE_DIR}/data)

# test_gravlift_lof and test_gravlift_ai_battle are manual investigation
# harnesses that boot a real battle in one of the base game's grav-lift tilesets
# to exercise the real voxel/AI code paths, which needs the fully extracted
# tileset/map/gamestate data CI's minimal cd.iso does not provide. They are
# deliberately not add_test()-ed; build and run them by hand (see the header
# comment in each .cpp for arguments).
set(TEST test_gravlift_lof)
add_executable(${TEST} ${TEST}.cpp ${TEST_SUPPORT_SOURCES})
target_link_libraries(${TEST} OpenApoc_Library OpenApoc_Framework OpenApoc_GameState)
target_compile_definitions(${TEST} PRIVATE -DUNIT_TEST)

set(TEST test_gravlift_ai_battle)
add_executable(${TEST} ${TEST}.cpp ${TEST_SUPPORT_SOURCES})
target_link_libraries(${TEST} OpenApoc_Library OpenApoc_Framework OpenApoc_GameState)

# Manual diagnostic harness for issue #647, run by hand against its
# attached savegame; deliberately not add_test'd.

# Standalone harness, run by hand against a savegame; deliberately not add_test'd.
set(TEST test_mission_end_recheck)
add_executable(${TEST} ${TEST}.cpp ${TEST_SUPPORT_SOURCES})
target_link_libraries(${TEST} OpenApoc_Library OpenApoc_Framework
		OpenApoc_GameState)
target_compile_definitions(${TEST} PRIVATE -DUNIT_TEST)

# Standalone harness for crashed vehicle recovery throughput. Not wired to
# add_test: it is a manually-run before/after comparison, not a regression gate.
set(TEST test_crashed_vehicle_recovery)
add_executable(${TEST} ${TEST}.cpp ${TEST_SUPPORT_SOURCES})
target_link_libraries(${TEST} OpenApoc_Library OpenApoc_Framework
		OpenApoc_GameState)
target_compile_definitions(${TEST} PRIVATE -DUNIT_TEST)

# test_city_dimension_gate requires args (same as test_serialize)
set(TEST test_city_dimension_gate)
add_executable(${TEST} ${TEST}.cpp ${TEST_SUPPORT_SOURCES})
target_link_libraries(${TEST} OpenApoc_Library OpenApoc_Framework
		OpenApoc_GameState)
target_compile_definitions(${TEST} PRIVATE -DUNIT_TEST)
add_test(NAME ${TEST} COMMAND ${TEST}
		${CMAKE_SOURCE_DIR}/data/mods/base/data/submods/org.openapoc.base/difficulty0
		${CMAKE_SOURCE_DIR}/data/mods/base/base_gamestate
		--Framework.CD=${CD_PATH} --Framework.Data=${CMAKE_SOURCE_DIR}/data)

# test_org_relations requires args (same as test_serialize)
set(TEST test_org_relations)
add_executable(${TEST} ${TEST}.cpp ${TEST_SUPPORT_SOURCES})
target_link_libraries(${TEST} OpenApoc_Library OpenApoc_Framework
		OpenApoc_GameState)
target_compile_definitions(${TEST} PRIVATE -DUNIT_TEST)
add_test(NAME ${TEST} COMMAND ${TEST}
		${CMAKE_SOURCE_DIR}/data/mods/base/data/submods/org.openapoc.base/difficulty0
		${CMAKE_SOURCE_DIR}/data/mods/base/base_gamestate
		--Framework.CD=${CD_PATH} --Framework.Data=${CMAKE_SOURCE_DIR}/data)

# Manual diagnostic harness for canTurbo(), run by hand against attached
# savegames; deliberately not add_test'd.
set(TEST test_city_turbo_diag)
add_executable(${TEST} ${TEST}.cpp)
target_link_libraries(${TEST} OpenApoc_Library OpenApoc_Framework
		OpenApoc_GameState)
target_compile_definitions(${TEST} PRIVATE -DUNIT_TEST)

# Uses the base game's starting gamestate rather than third-party savegames,
# so needs the same args as test_serialize/test_lab_assignment.
set(TEST test_city_turbo)
add_executable(${TEST} ${TEST}.cpp)
target_link_libraries(${TEST} OpenApoc_Library OpenApoc_Framework
		OpenApoc_GameState)
target_compile_definitions(${TEST} PRIVATE -DUNIT_TEST)
add_test(NAME ${TEST} COMMAND ${TEST}
		${CMAKE_SOURCE_DIR}/data/mods/base/data/submods/org.openapoc.base/difficulty0
		${CMAKE_SOURCE_DIR}/data/mods/base/base_gamestate
		--Framework.CD=${CD_PATH} --Framework.Data=${CMAKE_SOURCE_DIR}/data)
