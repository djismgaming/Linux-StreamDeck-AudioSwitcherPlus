# 3.28 for FetchContent_Declare(EXCLUDE_FROM_ALL); policies up to 3.31 (the CMake bundled with Visual
# Studio 2022) use their new behavior.
cmake_minimum_required(VERSION 3.28...3.31)

# The fetched dependencies declare older minimum versions of their own, so this policy (newer than
# those) would otherwise be unset for them and warn on every configure. NEW: files extracted from their
# vendored downloads get the extraction time as their timestamp.
set(CMAKE_POLICY_DEFAULT_CMP0135 NEW)

set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# The plugin version lives once in shared/VERSION (major.minor.patch), which the Node plugin's build also
# reads. Stream Deck's manifest needs a fourth component, which is always 0, so every build of a version -
# local or CI - is numbered the same.
set(PLUGIN_VERSION_FILE "${CMAKE_CURRENT_SOURCE_DIR}/../shared/VERSION")
file(STRINGS "${PLUGIN_VERSION_FILE}" PLUGIN_VERSION LIMIT_COUNT 1)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${PLUGIN_VERSION_FILE}")

project(
  io.ismael.audioswitcherplus.sdPlugin
  LANGUAGES CXX
  VERSION ${PLUGIN_VERSION}.0
)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED true)
set(CMAKE_CXX_EXTENSIONS false)

if(WIN32)
  add_compile_definitions(
    "UNICODE=1"
    "_UNICODE=1"
    "WIN32_LEAN_AND_MEAN=1"
    "WINVER=0xa00" # Windows 10
    "_WIN32_WINNT=0xa00"
  )
endif()

if(MSVC)
  add_compile_options(
    "/diagnostics:caret" # more detailed error messages
    "/EHsc" # standard-compliant exception handling
    "/Zc:__cplusplus" # standard-compliant __cplusplus macro
    "/await:strict" # standard--compliant coroutines
  )

  # Statically link the MSVC runtime
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

  # ... but dynamically link the UCRT - the ABI-stable part
  add_link_options(
    "/DEFAULTLIB:ucrt$<$<CONFIG:Debug>:d>.lib"
    "/NODEFAULTLIB:libucrt$<$<CONFIG:Debug>:d>.lib"
  )
endif()

if(UNIX AND NOT APPLE)
  # OpenDeck's Flatpak build launches plugins inside its own sandbox, so they
  # link against the *runtime's* libstdc++ - typically older than the host's.
  # A plugin built on a current distro can end up requiring a GLIBCXX symbol
  # the runtime doesn't have (e.g. std::format's __do_vformat_to, which is
  # GLIBCXX_3.4.35 as of GCC 15), and then it never starts at all:
  #
  #   sdaudioswitchplus: /usr/lib/x86_64-linux-gnu/libstdc++.so.6:
  #   version `GLIBCXX_3.4.35' not found (required by ...)
  #
  # The only symptom in OpenDeck's UI is an empty property inspector for every
  # button of this plugin - the plugin never connects, so the PI never receives
  # the device list it waits for before showing anything. Statically linking
  # the C++ runtime drops that dependency completely (~1.4MB -> ~2.8MB
  # stripped), which also makes host builds runnable on older distros.
  option(
    AUDIOSWITCHER_PORTABLE_CXX_RUNTIME
    "Statically link libstdc++/libgcc so host builds also run inside OpenDeck's Flatpak sandbox"
    ON
  )
  if(AUDIOSWITCHER_PORTABLE_CXX_RUNTIME)
    execute_process(
      COMMAND "${CMAKE_CXX_COMPILER}" -print-file-name=libstdc++.a
      OUTPUT_VARIABLE AUDIOSWITCHER_LIBSTDCXX_STATIC
      OUTPUT_STRIP_TRAILING_WHITESPACE
      ERROR_QUIET
    )
    if(EXISTS "${AUDIOSWITCHER_LIBSTDCXX_STATIC}")
      # Stripping keeps the static runtime's ~15MB of symbols/eh frames out of
      # the shipped plugin, which is otherwise ~17MB instead of ~2.7MB.
      add_link_options(
        -static-libstdc++
        -static-libgcc
        "$<$<CONFIG:Release,RelWithDebInfo,MinSizeRel>:-s>"
      )
    else()
      message(
        WARNING
        "libstdc++.a not found, so the C++ runtime will be linked dynamically.\n"
        "On Fedora install it with: sudo dnf install libstdc++-static\n"
        "(Debian/Ubuntu: sudo apt install libstdc++-14-dev). Without it, a plugin\n"
        "built on a newer distro may fail to load inside OpenDeck's Flatpak and\n"
        "show an empty property inspector. See TROUBLESHOOTING.md."
      )
    endif()
  endif()
endif()

include("AudioDeviceLib.cmake")
include("StreamDeckSDK.cmake")
include("sign_target.cmake")

set_default_install_dir_to_repo_root()

add_subdirectory(Sources)
add_subdirectory(sdPlugin)

install(FILES ../LICENSE DESTINATION ${CMAKE_INSTALL_PREFIX})

# Must be last - it copies whatever CMAKE_INSTALL_PREFIX ends up containing, so every other install()
# rule above needs to have already run.
sync_install_to_streamdeck_plugin_dir()
