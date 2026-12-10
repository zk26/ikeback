cmake_minimum_required(VERSION 3.18.0)
message("Using CMake ${CMAKE_VERSION}")

project(ikeback)

option(WITH_CORE_ONLY "Build core library only" OFF)
option(WITH_ADDONS "Build add-ons" OFF)
option(WITH_TRANSLATIONS "Build translation files" ON)
option(WITH_TESTS "Build tests and integrate runtime test extensions" OFF)
option(WITH_LTO "Build with link-time optimization" ON)
option(WITH_PCH "Reduce compile time by using precompiled headers" ON)
option(WITH_UNITY_BUILD "Reduce compile time by using cmake unity builds" ON)
option(WITH_STACK_PROTECTION "Build with -fstack-protector-strong" ON)
option(WITH_ADDRESS_SANITIZER "Build with address sanitizer" OFF)
option(WITH_THREAD_SANITIZER "Build with thread sanitizer" OFF)
option(WITH_UB_SANITIZER "Build with undefined behavior sanitizer" OFF)
option(WITH_FUZZERS "Build LLVM fuzzer tests (implies WITH_TESTS=ON)" OFF)
option(WITH_BUNDLED_LIBVNC "Build with bundled LibVNCServer/Client" OFF)
# ikeback: the mobile bridge is the ONLY HTTP surface we ship. Leave the
# upstream WebAPI plugin off by default so a deployment that forgets
# -DWITH_WEBAPI=OFF does not silently open a second, unauthenticated server.
option(WITH_WEBAPI "Build WebAPI plugin" OFF)

set(CMAKE_MODULE_PATH ${CMAKE_SOURCE_DIR}/cmake/modules ${CMAKE_MODULE_PATH})
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
	set(IKEBACK_DEBUG TRUE)
elseif(NOT CMAKE_BUILD_TYPE OR CMAKE_BUILD_TYPE STREQUAL "None")
	set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

set(CMAKE_EXPORT_COMPILE_COMMANDS 1)

include(AddFileDependencies)
include(CheckCSourceCompiles)
include(CheckIncludeFiles)
include(CheckFunctionExists)
include(CheckPIESupported)
include(CheckSymbolExists)
include(CheckTypeSize)
include(GNUInstallDirs)
include(ConfigureFiles)
include(PchHelpers)
include(ProcessorCount)
include(SetDefaultTargetProperties)

set(VERSION_STRING "$ENV{CI_COMMIT_TAG}")
if (VERSION_STRING STREQUAL "")
	set(VERSION_STRING "$ENV{GITHUB_REF_NAME}")
endif()
if (NOT VERSION_STRING MATCHES "^v.*")
	set(VERSION_STRING "")
endif()

if(VERSION_STRING STREQUAL "")
	# ikeback release baseline (the upstream Veyon tree this fork is based on
	# is 4.11.4). A v* tag or GITHUB_REF_NAME overrides this in CI.
	# 5.3.10 is the current official ikeback release baseline.
	set(VERSION_MAJOR 5)
	set(VERSION_MINOR 3)
	set(VERSION_PATCH 10)
	set(VERSION_BUILD 0)
	set(VERSION_STRING "${VERSION_MAJOR}.${VERSION_MINOR}.${VERSION_PATCH}")
else()
	string(REGEX REPLACE "^v([0-9]+)\\..*" "\\1" VERSION_MAJOR "${VERSION_STRING}")
	string(REGEX REPLACE "^v[0-9]+\\.([0-9]+).*" "\\1" VERSION_MINOR "${VERSION_STRING}")
	string(REGEX REPLACE "^v[0-9]+\\.[0-9]+\\.([0-9]+).*" "\\1" VERSION_PATCH "${VERSION_STRING}")
	set(VERSION_BUILD 0)
	# remove leading character from tag name
	string(REPLACE "v" "" VERSION_STRING "${VERSION_STRING}")
endif()

find_package(Git)

if(GIT_FOUND)
	# determine build number to use in NSIS installer and resource files
	# ("v5.2.1-42-gabc1234" -> 42). Pure CMake parsing: the old
	# "git describe | cut" pipeline silently produced nothing on Windows,
	# where cut does not exist.
	execute_process(COMMAND "${GIT_EXECUTABLE}" describe --tags
		WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
		OUTPUT_STRIP_TRAILING_WHITESPACE
		OUTPUT_VARIABLE GIT_DESCRIBE)
	string(REGEX REPLACE "^[^-]*-([0-9]+)-.*$" "\\1" VERSION_BUILD "${GIT_DESCRIBE}")
	if(NOT VERSION_BUILD GREATER 0)
		set(VERSION_BUILD 0)
	endif()

	# Get list of all committers from git history, ordered by number of commits.
	# The CONTRIBUTORS file is used by AboutDialog. This information can be provided
	# with -DCONTRIBUTORS=/path/to/CONTRIBUTORS instead.
	set(CONTRIBUTORS "${CMAKE_BINARY_DIR}/CONTRIBUTORS")
	if(NOT EXISTS "${CONTRIBUTORS}")
		execute_process(COMMAND "${GIT_EXECUTABLE}" shortlog -s d160d147165271516589c304cb1b8f5e48f8527d..HEAD
			OUTPUT_VARIABLE SHORTLOG
			WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
			TIMEOUT 10)
		# Drop the commit-count prefix (" 123\tName <mail>" -> "Name <mail>")
		# and case-insensitively sort - again without relying on cut/sort.
		string(REPLACE "\n" ";" SHORTLOG_LINES "${SHORTLOG}")
		set(CONTRIBUTOR_NAMES "")
		foreach(SHORTLOG_LINE IN LISTS SHORTLOG_LINES)
			string(REGEX REPLACE "^[ \t]*[0-9]+[ \t]+" "" CONTRIBUTOR_NAME "${SHORTLOG_LINE}")
			if(NOT CONTRIBUTOR_NAME STREQUAL "")
				list(APPEND CONTRIBUTOR_NAMES "${CONTRIBUTOR_NAME}")
			endif()
		endforeach()
		list(SORT CONTRIBUTOR_NAMES CASE INSENSITIVE)
		string(REPLACE ";" "\n" CONTRIBUTORS_TEXT "${CONTRIBUTOR_NAMES}")
		file(WRITE "${CONTRIBUTORS}" "${CONTRIBUTORS_TEXT}\n")
	endif()
endif()

# set up basic platform variables
if(WIN32)
	set(IKEBACK_BUILD_WINDOWS 1)
	# MSYS2/MinGW reports "AMD64" instead of "x86_64", which silently produced
	# a 32-bit build config on a 64-bit host (and then failed to compile the
	# 64-bit code paths). Accept every spelling of x86-64.
	if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|amd64)$" OR CMAKE_SIZEOF_VOID_P EQUAL 8)
		set(IKEBACK_BUILD_WIN64 1)
		set(IKEBACK_WINDOWS_ARCH "win64")
	else()
		set(IKEBACK_BUILD_WIN32 1)
		set(IKEBACK_WINDOWS_ARCH "win32")
	endif()
	add_definitions(-DUNICODE -D_UNICODE)
	set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -Wno-attributes")
	set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Wno-attributes")
endif()
if(APPLE)
	set(IKEBACK_BUILD_APPLE 1)
endif()
if(UNIX AND NOT ANDROID)
	set(IKEBACK_BUILD_LINUX 1)
endif()
if(ANDROID)
	set(IKEBACK_BUILD_ANDROID 1)
endif()

# set up library and plugin path variables
if(IKEBACK_BUILD_ANDROID)
	set(CMAKE_INSTALL_PREFIX "/")
	set(IKEBACK_LIB_DIR "libs/${ANDROID_ABI}")
	set(IKEBACK_INSTALL_PLUGIN_DIR "${IKEBACK_LIB_DIR}/ikeback")
	set(IKEBACK_INSTALL_DATA_DIR "${CMAKE_INSTALL_DATADIR}/ikeback")
	set(IKEBACK_PLUGIN_DIR "")
	set(IKEBACK_TRANSLATIONS_DIR "/translations")
else()
	if(CMAKE_INSTALL_LIBDIR)
		set(IKEBACK_LIB_DIR "${CMAKE_INSTALL_LIBDIR}/ikeback" CACHE INTERNAL "Ikeback library directory")
	else()
		set(IKEBACK_LIB_DIR lib/ikeback CACHE INTERNAL "Ikeback library directory")
	endif()

	set(IKEBACK_INSTALL_PLUGIN_DIR "${IKEBACK_LIB_DIR}")
	set(IKEBACK_INSTALL_DATA_DIR "${CMAKE_INSTALL_DATADIR}/ikeback")

	if(WIN32)
		set(IKEBACK_PLUGIN_DIR "plugins")
		set(IKEBACK_TRANSLATIONS_DIR "translations")
	else()
		set(IKEBACK_PLUGIN_DIR "../${IKEBACK_LIB_DIR}")
		set(IKEBACK_TRANSLATIONS_DIR "../share/desktop/translations")
	endif()
endif()


# find required Qt modules
option(WITH_QT6 "Build for Qt 6" ON)
if(WITH_QT6)
	set(QT_MAJOR_VERSION 6)
	find_package(Qt6 6.2 COMPONENTS
		Core
		Core5Compat
		Concurrent
		Gui
		Widgets
		Network
		REQUIRED)
	if(WITH_TRANSLATIONS)
		find_package(Qt6 COMPONENTS LinguistTools REQUIRED)
	endif()
else()
	set(QT_MAJOR_VERSION 5)
	find_package(Qt5 5.15 COMPONENTS
		Core
		Concurrent
		Gui
		Widgets
		Network
		REQUIRED)
	if(WITH_TRANSLATIONS)
		find_package(Qt5LinguistTools REQUIRED)
	endif()
endif()

if(WITH_BUNDLED_LIBVNC)
	set(libvncserver_SOURCE_DIR ${CMAKE_SOURCE_DIR}/3rdparty/libvncserver)
	set(libvncserver_BINARY_DIR ${CMAKE_BINARY_DIR}/3rdparty/libvncserver)

	message("Checking for LibVNCServer/LibVNCClient dependencies")
	find_package(ZLIB REQUIRED)
	find_package(PNG REQUIRED)
	find_package(JPEG REQUIRED)
	find_package(LZO REQUIRED)
	set(CMAKE_THREAD_PREFER_PTHREAD TRUE)
	find_package(Threads REQUIRED)

	message("Configuring bundled LibVNCServer/LibVNCClient at ${libvncserver_SOURCE_DIR}")
	set(WITH_EXAMPLES OFF)
	set(WITH_FFMPEG OFF)
	set(WITH_GCRYPT OFF)
	set(WITH_GNUTLS OFF)
	set(WITH_GTK OFF)
	set(WITH_LIBSSHTUNNEL OFF)
	set(WITH_QT OFF)
	set(WITH_SASL OFF)
	set(WITH_SDL OFF)
	set(WITH_SYSTEMD OFF)
	# Disable only LibVNC's tests, not the enclosing project's tests.
	set(IKEBACK_WITH_TESTS ${WITH_TESTS})
	set(WITH_TESTS OFF)
	set(WITH_TIGHTVNC_FILETRANSFER OFF)
	set(WITH_XCB OFF)
	set(LIBVNCSERVER_INSTALL OFF)

	add_subdirectory(${libvncserver_SOURCE_DIR})

	set(WITH_TESTS ${IKEBACK_WITH_TESTS})
	unset(IKEBACK_WITH_TESTS)

	set_default_target_properties(vncclient)
	set_default_target_properties(vncserver)

	target_compile_options(vncclient PRIVATE "-Wno-unused-function;-Wno-unused-variable;-Wno-deprecated-declarations")
	target_compile_options(vncserver PRIVATE "-Wno-deprecated-declarations;-Wno-unused-function;-Wno-unused-variable;-Wno-unused-but-set-variable;-Wno-discarded-qualifiers;-Wno-unused-result;-Wno-restrict;-Wno-switch;-Wno-maybe-uninitialized")

	target_include_directories(vncclient PUBLIC
		${libvncserver_SOURCE_DIR}/src/common
		${libvncserver_SOURCE_DIR}/include
		${libvncserver_BINARY_DIR}/include)
	target_include_directories(vncserver PUBLIC
		${libvncserver_SOURCE_DIR}/src/common
		${libvncserver_SOURCE_DIR}/include
		${libvncserver_BINARY_DIR}/include)

	set_property(TARGET vncclient PROPERTY PUBLIC_HEADER)
	set_property(TARGET vncserver PROPERTY PUBLIC_HEADER)

	install(TARGETS vncclient vncserver LIBRARY DESTINATION "${IKEBACK_LIB_DIR}")
else()
	find_package(LibVNCServer 0.9.14)
	find_package(LibVNCClient 0.9.14)
	if (NOT LibVNCServer_FOUND OR NOT LibVNCClient_FOUND)
		message(FATAL_ERROR "LibVNCServer or LibVNCClient not found – provide development packages or configure with -DWITH_BUNDLED_LIBVNC=ON")
	endif()
endif()

# find required libraries
find_package(Qca-qt${QT_MAJOR_VERSION} REQUIRED)
find_package(OpenSSL REQUIRED)

# find Linux-specific packages
if(IKEBACK_BUILD_LINUX)
	include(XdgInstall)

	if(NOT SYSTEMD_SERVICE_INSTALL_DIR)
		set(SYSTEMD_SERVICE_INSTALL_DIR /lib/systemd/system)
	endif()
endif()

if(WITH_UNITY_BUILD)
	set(CMAKE_UNITY_BUILD ON)
endif()

if(IKEBACK_BUILD_WINDOWS)
	set(WITH_LTO OFF)
endif()

if(WITH_LTO)
	ProcessorCount(CPU_COUNT)
	set(GCC_LTO_FLAGS "-flto=${CPU_COUNT} -fno-fat-lto-objects")
endif()

if(WITH_FUZZERS)
	set(WITH_TESTS ON)
endif()

check_pie_supported(LANGUAGES CXX)
if(CMAKE_CXX_LINK_PIE_SUPPORTED)
	set(CMAKE_COMPILE_OPTIONS_PIE "-fPIE")
	set(CMAKE_LINK_OPTIONS_PIE "-pie;-fPIE;-fPIC")
else()
	set(CMAKE_COMPILE_OPTIONS_PIE "-fPIC")
	set(CMAKE_LINK_OPTIONS_PIE "-fPIC")
endif()

set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} ${CFLAGS}")
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -fno-exceptions ${CXXFLAGS}")

if(IKEBACK_DEBUG)
	add_definitions(-DIKEBACK_DEBUG)
endif()

if(NOT IKEBACK_DEBUG AND NOT CMAKE_C_FLAGS MATCHES "FORTIFY_SOURCE" AND NOT CMAKE_CXX_FLAGS MATCHES "FORTIFY_SOURCE")
	add_definitions(-D_FORTIFY_SOURCE=2)
endif()

if(WITH_TESTS)
	enable_testing(TRUE)
	if(WITH_QT6)
		find_package(Qt6 COMPONENTS Test REQUIRED)
	else()
		find_package(Qt5Test REQUIRED)
	endif()
else()
	set(CMAKE_C_VISIBILITY_PRESET hidden)
	set(CMAKE_CXX_VISIBILITY_PRESET hidden)
	set(CMAKE_VISIBILITY_INLINES_HIDDEN 1)
endif()

file(GLOB_RECURSE IN_FILES RELATIVE ${CMAKE_SOURCE_DIR} "ikebackconfig.h.in" "*.desktop.in" "*.policy.in" "*.service.in" "*.nsi.in")
configure_files(${IN_FILES})

set(CMAKE_AUTOMOC TRUE)
set(CMAKE_AUTOUIC TRUE)
set(CMAKE_AUTORCC TRUE)

set(3rdparty_DIR ${CMAKE_SOURCE_DIR}/3rdparty)
set(ultravnc_DIR ${3rdparty_DIR}/ultravnc)
set(libvncserver_DIR ${3rdparty_DIR}/libvncserver)
set(x11vnc_DIR ${3rdparty_DIR}/x11vnc)
set(libfakekey_DIR ${3rdparty_DIR}/libfakekey)
set(qthttpserver_DIR ${3rdparty_DIR}/qthttpserver)

set(CMAKE_SKIP_BUILD_RPATH  FALSE)
set(CMAKE_BUILD_WITH_INSTALL_RPATH FALSE)
set(CMAKE_INSTALL_RPATH "${CMAKE_INSTALL_PREFIX}/${IKEBACK_LIB_DIR}")
set(CMAKE_INSTALL_RPATH_USE_LINK_PATH TRUE)


include(cmake/CPackDefinitions.cmake)


# make sub-directories
add_subdirectory(core)
if(NOT WITH_CORE_ONLY)
	add_subdirectory(server)
	add_subdirectory(service)
	add_subdirectory(master)
	add_subdirectory(configurator)
	add_subdirectory(cli)
	add_subdirectory(worker)
	add_subdirectory(plugins)
	add_subdirectory(tests)
	add_subdirectory(translations)
endif()
if(WITH_ADDONS)
	add_subdirectory(addons)
endif()

#
# add Windows installer related targets
#
if(WIN32)
	include(WindowsInstaller)
endif()

#
# package generation
#
include(CPack)



#
# display configuration information
#

message("\n"
	"Ikeback build summary\n"
	"--------------------\n"
	"* Version                     : ${VERSION_MAJOR}.${VERSION_MINOR}.${VERSION_PATCH}.${VERSION_BUILD} (${VERSION_STRING})\n"
	"* Install prefix              : ${CMAKE_INSTALL_PREFIX}\n"
	"* Library directory           : ${CMAKE_INSTALL_PREFIX}/${IKEBACK_LIB_DIR}\n"
	"* Plugin directory            : ${CMAKE_INSTALL_PREFIX}/${IKEBACK_INSTALL_PLUGIN_DIR}\n"
	"* Build type                  : ${CMAKE_BUILD_TYPE}\n"
	"* Build platform              : ${CMAKE_SYSTEM_PROCESSOR}\n"
	"* Compile flags               : ${CMAKE_C_FLAGS} (CXX: ${CMAKE_CXX_FLAGS})\n"
	"* Link-time optimization      : ${WITH_LTO}\n"
	"* Stack protection            : ${WITH_STACK_PROTECTION}\n"
	"* Use precompiled headers     : ${WITH_PCH}\n"
	"* Use unity build             : ${WITH_UNITY_BUILD}\n"
	)

if(IKEBACK_BUILD_ANDROID)
	include(AndroidDeployQt)
	set(CMAKE_ANDROID_DIR "${CMAKE_SOURCE_DIR}/android")
	set(_CMAKE_ANDROID_DIR "${CMAKE_ANDROID_DIR}")
	set(ANDROID_INSTALL_DIR "${CMAKE_BINARY_DIR}/install")
	set(ANDROID_EXTRA_PLUGINS ${ANDROID_INSTALL_DIR}/${IKEBACK_LIB_DIR}/desktop/ ${QT_DIR}/lib/qca-qt5/crypto)
	file(GLOB ANDROID_EXTRA_LIBS ${ANDROID_INSTALL_DIR}/${IKEBACK_LIB_DIR}/*.so)
	list(APPEND ANDROID_EXTRA_LIBS "${ANDROID_SYSROOT_GENERIC}/libc++_shared.so")
	list(APPEND ANDROID_EXTRA_LIBS "${QT_DIR}/lib/libldap.so"
		"${QT_DIR}/lib/liblber.so"
		"${QT_DIR}/lib/libsasl2.so")
	androiddeployqt("ikeback-master" "${ANDROID_ADDITIONAL_FIND_ROOT_PATH};${CMAKE_BINARY_DIR}/core")
	set_target_properties(create-apk-ikeback-master PROPERTIES ANDROID_APK_DIR "${CMAKE_ANDROID_DIR}")

	add_custom_target(prepare-apk
		COMMAND rm -rf ${ANDROID_INSTALL_DIR}
		COMMAND cd ${CMAKE_BINARY_DIR}/core && make DESTDIR=${ANDROID_INSTALL_DIR} install
		COMMAND cd ${CMAKE_BINARY_DIR}/plugins && make DESTDIR=${ANDROID_INSTALL_DIR} install
		)

	add_dependencies(create-apk-ikeback-master prepare-apk)
endif()
