file(READ "${CMAKE_CURRENT_LIST_DIR}/pack.json" PACK_JSON)
string(JSON PACK_NAME GET "${PACK_JSON}" name)

foreach(_dep IN ITEMS rigComponent)
	if(NOT TARGET ${_dep})
		if(DEFINED RIGKIT_ROOT AND NOT RIGKIT_ROOT STREQUAL "")
			set(_dep_dir "${RIGKIT_ROOT}/packs/${_dep}")
		else()
			set(_dep_dir "${CMAKE_SOURCE_DIR}/packs/${_dep}")
		endif()
		if(EXISTS "${_dep_dir}/CMakeLists.txt")
			add_subdirectory("${_dep_dir}" "${CMAKE_BINARY_DIR}/packs/${_dep}")
		else()
			message(FATAL_ERROR "rigAcp requires ${_dep} under packs/${_dep}")
		endif()
	endif()
endforeach()

add_library(${PACK_NAME} STATIC
	src/rigAcp.cpp
	src/rigAcp.h
	src/AcpClient.cpp
	src/AcpClient.h
	src/ProcessStdio.cpp
	src/ProcessStdio.h
	src/CodeBridge.cpp
	src/CodeBridge.h
)
target_link_libraries(${PACK_NAME} PUBLIC rigkit)
if(TARGET rigComponent)
	target_link_libraries(${PACK_NAME} PUBLIC rigComponent)
endif()
target_include_directories(${PACK_NAME} PUBLIC
	$<BUILD_INTERFACE:${CMAKE_CURRENT_LIST_DIR}/src>
)
message(STATUS "Configured pack: ${PACK_NAME}")
