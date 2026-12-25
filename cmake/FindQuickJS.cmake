# Locates quickjs-ng. The caller passes the minimum version through
# find_package(QuickJS <version>).
#
# Defines QuickJS_FOUND, QuickJS_VERSION, QuickJS_INCLUDE_DIR,
# QuickJS_INCLUDE_DIRS, QuickJS_LIBRARIES and the imported target
# QuickJS::QuickJS. QuickJS_LIBRARY is set when the library is found directly
# rather than through an imported target.

include(FindPackageHandleStandardArgs)

set(_quickjs_target "")
set(_quickjs_pc_version "")

# quickjs-ng installs a CMake package named qjs, and some distributions also
# provide pkg-config files named quickjs-ng or qjs.
find_package(qjs CONFIG QUIET)
if(TARGET qjs)
  set(_quickjs_target qjs)
elseif(TARGET qjs::qjs)
  set(_quickjs_target qjs::qjs)
else()
  find_package(PkgConfig QUIET)
  if(PKG_CONFIG_FOUND)
    pkg_check_modules(QuickJS_PC QUIET IMPORTED_TARGET quickjs-ng)
    if(NOT QuickJS_PC_FOUND)
      pkg_check_modules(QuickJS_PC QUIET IMPORTED_TARGET qjs)
    endif()
    if(QuickJS_PC_FOUND)
      set(_quickjs_target PkgConfig::QuickJS_PC)
      set(_quickjs_pc_version "${QuickJS_PC_VERSION}")
    endif()
  endif()
endif()

set(_quickjs_include_hints "")
if(_quickjs_target)
  get_target_property(_quickjs_includes ${_quickjs_target}
    INTERFACE_INCLUDE_DIRECTORIES)
  if(_quickjs_includes)
    foreach(_include IN LISTS _quickjs_includes)
      if(NOT _include MATCHES "\\$<")
        list(APPEND _quickjs_include_hints "${_include}")
      endif()
    endforeach()
  endif()
endif()
if(QuickJS_PC_INCLUDE_DIRS)
  list(APPEND _quickjs_include_hints ${QuickJS_PC_INCLUDE_DIRS})
endif()
if(_quickjs_include_hints)
  list(REMOVE_DUPLICATES _quickjs_include_hints)
endif()

find_path(QuickJS_INCLUDE_DIR
  NAMES quickjs.h
  HINTS ${_quickjs_include_hints}
  PATH_SUFFIXES quickjs quickjs-ng qjs)

# Read quickjs.h because quickjs-ng's CMake package does not install a version
# file.
set(QuickJS_VERSION "")
if(QuickJS_INCLUDE_DIR AND EXISTS "${QuickJS_INCLUDE_DIR}/quickjs.h")
  file(STRINGS "${QuickJS_INCLUDE_DIR}/quickjs.h" _version_lines
    REGEX "^#define QJS_VERSION_(MAJOR|MINOR|PATCH) [0-9]+")
  string(REGEX MATCH "QJS_VERSION_MAJOR ([0-9]+)" _major_match
    "${_version_lines}")
  set(_major "${CMAKE_MATCH_1}")
  string(REGEX MATCH "QJS_VERSION_MINOR ([0-9]+)" _minor_match
    "${_version_lines}")
  set(_minor "${CMAKE_MATCH_1}")
  string(REGEX MATCH "QJS_VERSION_PATCH ([0-9]+)" _patch_match
    "${_version_lines}")
  set(_patch "${CMAKE_MATCH_1}")
  if(_major MATCHES "^[0-9]+$" AND _minor MATCHES "^[0-9]+$"
      AND _patch MATCHES "^[0-9]+$")
    set(QuickJS_VERSION "${_major}.${_minor}.${_patch}")
  endif()
endif()
if(NOT QuickJS_VERSION AND _quickjs_pc_version)
  set(QuickJS_VERSION "${_quickjs_pc_version}")
endif()

if(NOT _quickjs_target)
  find_library(QuickJS_LIBRARY NAMES qjs)
endif()

set(_quickjs_required_vars QuickJS_INCLUDE_DIR)
if(NOT _quickjs_target)
  list(APPEND _quickjs_required_vars QuickJS_LIBRARY)
endif()

find_package_handle_standard_args(QuickJS
  REQUIRED_VARS ${_quickjs_required_vars}
  VERSION_VAR QuickJS_VERSION)

if(QuickJS_FOUND)
  set(QuickJS_INCLUDE_DIRS "${QuickJS_INCLUDE_DIR}")
  set(QuickJS_LIBRARIES QuickJS::QuickJS)
  if(NOT TARGET QuickJS::QuickJS)
    add_library(QuickJS::QuickJS INTERFACE IMPORTED)
    target_include_directories(QuickJS::QuickJS
      INTERFACE "${QuickJS_INCLUDE_DIR}")
    if(_quickjs_target)
      target_link_libraries(QuickJS::QuickJS INTERFACE ${_quickjs_target})
    else()
      target_link_libraries(QuickJS::QuickJS INTERFACE "${QuickJS_LIBRARY}")
    endif()
  endif()
endif()
