include(FetchContent)

FetchContent_Declare(
  StreamDeckSDK
  GIT_REPOSITORY https://github.com/fredemmott/StreamDeck-CPPSDK
  GIT_TAG 2652cbddee10bea56f19484ddd074c26e9f179de
  DOWNLOAD_EXTRACT_TIMESTAMP ON
)

# Populate explicitly so the vendored SDK can be patched before add_subdirectory().
# CMake 3.31 deprecates this under CMP0169; keep the OLD behaviour where the policy exists.
if(POLICY CMP0169)
  cmake_policy(SET CMP0169 OLD)
endif()

FetchContent_GetProperties(StreamDeckSDK)
if(NOT streamdecksdk_POPULATED)
  FetchContent_Populate(StreamDeckSDK)
  if(UNIX AND NOT APPLE)
    # The vendored SDK predates GCC 16, whose libstdc++ no longer accepts
    # copy-list-initialization of filesystem::path from a string_view. Patch it
    # in place; idempotent, so it is safe across reconfigures.
    set(ESDUTILS_LINUX_FILE "${streamdecksdk_SOURCE_DIR}/StreamDeckSDK/ESDUtilitiesLinux.cpp")
    file(READ "${ESDUTILS_LINUX_FILE}" ESDUTILS_LINUX_CONTENT)
    string(FIND "${ESDUTILS_LINUX_CONTENT}" "sPath = { std::string_view" ESDUTILS_NEEDS_PATCH)
    if(NOT ESDUTILS_NEEDS_PATCH EQUAL -1)
      string(
        REPLACE
        "sPath = { std::string_view { buf, bufLen } };"
        "sPath = std::string { buf, bufLen };"
        ESDUTILS_LINUX_CONTENT
        "${ESDUTILS_LINUX_CONTENT}"
      )
      file(WRITE "${ESDUTILS_LINUX_FILE}" "${ESDUTILS_LINUX_CONTENT}")
    endif()
    # The SDK's pre-202207 std::format fallback names a libstdc++ internal that
    # GCC 14 no longer provides; use its public equivalent instead.
    set(ESDFORMAT_FILE "${streamdecksdk_SOURCE_DIR}/StreamDeckSDK/ESDFormat.h")
    file(READ "${ESDFORMAT_FILE}" ESDFORMAT_CONTENT)
    string(
      REPLACE
      "std::_Basic_format_string<Args...>"
      "std::basic_format_string<Args...>"
      ESDFORMAT_CONTENT
      "${ESDFORMAT_CONTENT}"
    )
    file(WRITE "${ESDFORMAT_FILE}" "${ESDFORMAT_CONTENT}")
  endif()
  # websocketpp 0.8.2 is fetched by an ExternalProject at *build* time, so its
  # headers do not exist yet for the patches above. Add a patch step to that
  # ExternalProject instead: GCC 13+ rejects 0.8.2's injected-class-name
  # template-ids when the plugin is built as C++20 (CMAKE_CXX_STANDARD 20).
  # ExternalProject_Add_Step must run in the same directory scope that defined
  # the project, so append it to the SDK's own vendor file before it is read.
  # The guard keeps this idempotent across reconfigures.
  file(TO_CMAKE_PATH "${CMAKE_CURRENT_LIST_DIR}/cmake/PatchWebSocketPP.cmake" WSPP_PATCH_SCRIPT)
  set(WSPP_VENDOR_FILE "${streamdecksdk_SOURCE_DIR}/Vendor/websocketpp.cmake")
  file(READ "${WSPP_VENDOR_FILE}" WSPP_VENDOR_CONTENT)
  if(NOT WSPP_VENDOR_CONTENT MATCHES "patch_cxx20_compat")
    file(APPEND "${WSPP_VENDOR_FILE}" "
# Added by audio-switcher-exe/StreamDeckSDK.cmake so websocketpp 0.8.2 builds
# as C++20 with GCC 13+ (its ctor/dtor names carry explicit template-ids).
ExternalProject_Get_Property(websocketpp_source SOURCE_DIR)
ExternalProject_Add_Step(
  websocketpp_source
  patch_cxx20_compat
  COMMAND \"\${CMAKE_COMMAND}\" \"-DWEBSOCKETPP_SOURCE_DIR=\${SOURCE_DIR}\" -P \"${WSPP_PATCH_SCRIPT}\"
  DEPENDEES download
  DEPENDERS patch
  INDEPENDENT 1
  COMMENT \"Patching websocketpp 0.8.2 for C++20\"
)
")
  endif()

  add_subdirectory("${streamdecksdk_SOURCE_DIR}" "${streamdecksdk_BINARY_DIR}" EXCLUDE_FROM_ALL)
endif()

if(APPLE)
  set(
    STREAMDECK_PLUGIN_DIR
    "$ENV{HOME}/Library/Application Support/com.elgato.StreamDeck/Plugins"
  )
elseif(WIN32)
  string(
    REPLACE
    "\\"
    "/"
    STREAMDECK_PLUGIN_DIR
    "$ENV{appdata}/Elgato/StreamDeck/Plugins"
  )
elseif(UNIX)
  # OpenDeck's plugin directory; Stream Deck itself has no Linux build.
  set(
    STREAMDECK_PLUGIN_DIR
    "$ENV{HOME}/.config/opendeck/plugins"
  )
endif()

set(
  STREAMDECK_PLUGIN_DIR
  ${STREAMDECK_PLUGIN_DIR}
  CACHE PATH "Path to this system's streamdeck plugin directory"
)

function(set_default_install_dir_to_streamdeck_plugin_dir)
  if(CMAKE_INSTALL_PREFIX_INITIALIZED_TO_DEFAULT)
    set(
      CMAKE_INSTALL_PREFIX
      "${STREAMDECK_PLUGIN_DIR}/${CMAKE_PROJECT_NAME}"
      CACHE PATH "See cmake documentation"
      FORCE
    )
  endif()
endfunction()

# Installs into the repo's top-level directory (alongside audio-switcher-exe/, audio-switcher-node/,
# shared/) rather than Stream Deck's own Plugins folder - mirrors where the Node project's build output
# lands relative to the repo. Pair with sync_install_to_streamdeck_plugin_dir() to still have Stream
# Deck pick up the build automatically, the same way the Node project's rollup config does.
function(set_default_install_dir_to_repo_root)
  if(CMAKE_INSTALL_PREFIX_INITIALIZED_TO_DEFAULT)
    set(
      CMAKE_INSTALL_PREFIX
      "${CMAKE_SOURCE_DIR}/../${CMAKE_PROJECT_NAME}"
      CACHE PATH "See cmake documentation"
      FORCE
    )
  endif()
endfunction()

# Registers a final install step that mirrors CMAKE_INSTALL_PREFIX's assembled plugin folder into
# Stream Deck's real Plugins directory. Must be called after every other install() rule in the project
# (install() rules run in declaration order), so Stream Deck always sees a complete, consistent copy.
function(sync_install_to_streamdeck_plugin_dir)
  install(CODE "
    file(REMOVE_RECURSE \"${STREAMDECK_PLUGIN_DIR}/${CMAKE_PROJECT_NAME}\")
    file(COPY \"${CMAKE_INSTALL_PREFIX}/\" DESTINATION \"${STREAMDECK_PLUGIN_DIR}/${CMAKE_PROJECT_NAME}\")
    message(STATUS \"Synced plugin to ${STREAMDECK_PLUGIN_DIR}/${CMAKE_PROJECT_NAME}\")
  ")
endfunction()
