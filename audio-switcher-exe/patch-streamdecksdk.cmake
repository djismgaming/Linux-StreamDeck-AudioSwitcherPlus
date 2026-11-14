# Run by StreamDeckSDK.cmake as the fetched SDK's PATCH_COMMAND, as `cmake -DSDK_DIR=<its source> -P <this file>`.
#
# The SDK only passes the Stream Deck +'s dial events from its beta on to the plugin - dialRotate, and dialPress,
# which Stream Deck 6.1 replaced with dialDown and dialUp - and has no newer version that passes the rest. This
# adds DialDownForAction and TouchTapForAction to its plugin base class, and passes the dialDown and touchTap events
# on to them, for the volume dial. Running it again changes nothing, and it fails rather than building without them
# if the SDK's code it hooks into ever moves.

function(patch_file file anchor replacement)
  file(READ "${file}" content)
  if(content MATCHES "DialDownForAction")
    return()
  endif()
  string(FIND "${content}" "${anchor}" position)
  if(position EQUAL -1)
    message(FATAL_ERROR "Can't patch ${file}: \"${anchor}\" not found - has the Stream Deck SDK changed?")
  endif()
  string(REPLACE "${anchor}" "${replacement}" content "${content}")
  file(WRITE "${file}" "${content}")
  message(STATUS "Patched ${file} for the dialDown and touchTap events")
endfunction()

set(handler_parameters [[
    const std::string& inAction,
    const std::string& inContext,
    const nlohmann::json& inPayload,
    const std::string& inDeviceID) {
  }
]])

patch_file(
  "${SDK_DIR}/StreamDeckSDK/ESDBasePlugin.h"
  "  virtual void WillAppearForAction("
  "  virtual void DialDownForAction(\n${handler_parameters}\n  virtual void TouchTapForAction(\n${handler_parameters}\n  virtual void WillAppearForAction("
)

patch_file(
  "${SDK_DIR}/StreamDeckSDK/ESDConnectionManager.cpp"
  "mPlugin->DialRotateForAction(action, context, payload, deviceID);"
  [[mPlugin->DialRotateForAction(action, context, payload, deviceID);
      } else if (event == "dialDown") {
        mPlugin->DialDownForAction(action, context, payload, deviceID);
      } else if (event == kESDSDKEventTouchTap) {
        mPlugin->TouchTapForAction(action, context, payload, deviceID);]]
)
