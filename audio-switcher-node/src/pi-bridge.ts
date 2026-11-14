import streamDeck from "@elgato/streamdeck";
import { audioDeviceService } from "./audio-device-service";
import { listIconSets } from "./icon-registry";
import { openSoundControlPanel, openSoundSettings, soundKeyImage } from "./sound-windows";

/**
 * Handles the property inspector's "getDeviceList"/"getIconList"/"getSoundIcons" requests, and its buttons that
 * open Windows' sound settings - ported from SendToPlugin()
 * in AudioSwitcherStreamDeckPlugin.cpp. Only one property inspector is ever visible at a time, so
 * `streamDeck.ui.sendToPropertyInspector` (unscoped) reaches the right one regardless of which action
 * type sent the request.
 */
export async function handlePropertyInspectorMessage(event: string | undefined): Promise<void> {
	if (event === "getDeviceList") {
		let snapshot = audioDeviceService.getSnapshot();
		if (!snapshot) {
			snapshot = await audioDeviceService.refresh().catch((error) => {
				streamDeck.logger.error("Failed to refresh audio devices for property inspector", error);
				return undefined;
			});
		}
		await streamDeck.ui.sendToPropertyInspector({
			event,
			outputDevices: snapshot?.output.devices ?? {},
			inputDevices: snapshot?.input.devices ?? {},
			// Which device each direction and role has now - the one a dial follows, whose icon its panel shows first.
			defaultDeviceIds: {
				output: { default: snapshot?.output.defaultDeviceId ?? "", communication: snapshot?.output.communicationsDeviceId ?? "" },
				input: { default: snapshot?.input.defaultDeviceId ?? "", communication: snapshot?.input.communicationsDeviceId ?? "" }
			}
		});
		return;
	}

	if (event === "getIconList") {
		await streamDeck.ui.sendToPropertyInspector({ event, icons: listIconSets() });
		return;
	}

	// The Sound Control Panel and Sound Settings keys' images, for the buttons that open them.
	if (event === "getSoundIcons") {
		const [soundControlPanel, soundSettings] = await Promise.all([soundKeyImage(false), soundKeyImage(true)]);
		await streamDeck.ui.sendToPropertyInspector({ event, soundControlPanel, soundSettings });
		return;
	}

	if (event === "openSoundControlPanel") openSoundControlPanel();
	if (event === "openSoundSettings") openSoundSettings();
}
