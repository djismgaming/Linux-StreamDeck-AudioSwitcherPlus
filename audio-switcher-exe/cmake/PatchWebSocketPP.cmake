# websocketpp 0.8.2 declares its constructors and destructor with an explicit
# template-id injected-class-name, e.g.
#
#   basic<concurrency,names>(std::ostream * out)
#   ~basic<concurrency,names>() {}
#
# Older compilers accepted that, but GCC 13+ rejects it when the project is
# built as C++20 (CMAKE_CXX_STANDARD 20):
#
#   error: template-id not allowed for destructor
#   error: expected ')' before 'h'
#
# Use the plain injected-class-name instead, which is what newer websocketpp
# releases do. This is idempotent: running it on an already-patched tree is a
# no-op, so it is safe across reconfigures and repeated builds.

if(NOT DEFINED WEBSOCKETPP_SOURCE_DIR)
  message(FATAL_ERROR "PatchWebSocketPP.cmake requires WEBSOCKETPP_SOURCE_DIR")
endif()

function(patch_websocketpp_file relative_path)
  set(file_path "${WEBSOCKETPP_SOURCE_DIR}/${relative_path}")
  if(NOT EXISTS "${file_path}")
    message(FATAL_ERROR "websocketpp patch: missing ${file_path}")
  endif()

  file(READ "${file_path}" content)

  # A constructor's name must be the injected-class-name without template
  # arguments. Replacing the `(`-suffixed form also fixes the destructors,
  # which are spelled `~basic<concurrency,names>()` / `~endpoint<...>()`.
  string(REPLACE "basic<concurrency,names>(" "basic(" content "${content}")
  string(REPLACE "endpoint<connection,config>(" "endpoint(" content "${content}")

  file(WRITE "${file_path}" "${content}")
endfunction()

patch_websocketpp_file("websocketpp/logger/basic.hpp")
patch_websocketpp_file("websocketpp/endpoint.hpp")
