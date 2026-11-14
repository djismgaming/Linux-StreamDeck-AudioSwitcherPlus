import streamDeck from "@elgato/streamdeck";

import { DeviceVolumeAction } from "./actions/device-volume";
import { SoundControlPanelAction, SoundSettingsAction } from "./actions/open-sound-settings";
import { SetDeviceAction } from "./actions/set-device";
import { ToggleDeviceAction } from "./actions/toggle-device";
import { watchDeviceIcons } from "./device-icons";

watchDeviceIcons();
streamDeck.actions.registerAction(new SetDeviceAction());
streamDeck.actions.registerAction(new ToggleDeviceAction());
streamDeck.actions.registerAction(new SoundControlPanelAction());
streamDeck.actions.registerAction(new SoundSettingsAction());
streamDeck.actions.registerAction(new DeviceVolumeAction());

streamDeck.connect();
