import streamDeck from "@elgato/streamdeck";
import { audioDeviceService } from "./audio-device-service";
import { getVolatileDeviceId } from "./device-match";
import { readIconFile } from "./icon-file";
import { listIconSets } from "./icon-registry";
import { openSoundControlPanel, openSoundSettings, soundKeyImage } from "./sound-windows";
import type { AudioDeviceDirection, AudioDeviceInfo, DeviceMatchStrategy } from "./types";

export type PropertyInspectorMessage = {
	event?: string;
	// "resolveDevices": how the key matches its devices, and each saved device (or, from older versions, its bare
	// ID) by its slot - its place in the key's list and field, such as "0.device" or "1.input" - with the direction
	// it's picked from.
	matchStrategy?: DeviceMatchStrategy;
	slots?: Record<string, { device?: AudioDeviceInfo | string; direction?: AudioDeviceDirection }>;
	// "readIconFile": the image file to read, to add as a custom icon.
	path?: string;
};

/**
 * Handles the property inspector's "getDeviceList"/"resolveDevices"/"getIconList"/"getSoundIcons"/"readIconFile" requests, and its
 * buttons that open Windows' sound settings - ported from SendToPlugin()
 * in AudioSwitcherStreamDeckPlugin.cpp. Only one property inspector is ever visible at a time, so
 * `streamDeck.ui.sendToPropertyInspector` (unscoped) reaches the right one regardless of which action
 * type sent the request.
 */
export async function handlePropertyInspectorMessage(message: PropertyInspectorMessage | undefined): Promise<void> {
	const event = message?.event;
	// Which device each of a key's saved devices is now, as pressing the key would find it - for the property
	// inspector to show in its lists, not to save.
	if (event === "resolveDevices") {
		const snapshot = audioDeviceService.getSnapshot() ?? (await audioDeviceService.refresh().catch(() => undefined));
		const strategy = message?.matchStrategy === "ID" ? "ID" : "Fuzzy";
		const resolved: Record<string, string> = {};
		for (const [slot, { device, direction }] of Object.entries(message?.slots ?? {})) {
			const saved = typeof device === "string" ? ({ id: device } as AudioDeviceInfo) : device;
			resolved[slot] = getVolatileDeviceId(saved, strategy, snapshot?.[direction === "input" ? "input" : "output"]);
		}
		await streamDeck.ui.sendToPropertyInspector({ event, resolved });
		return;
	}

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

	// An image picked to add as a custom icon, which the panel can't read itself (see readIconFile).
	if (event === "readIconFile") {
		await streamDeck.ui.sendToPropertyInspector({ event, path: message?.path, ...(await readIconFile(message?.path)) });
		return;
	}

	if (event === "openSoundControlPanel") openSoundControlPanel();
	if (event === "openSoundSettings") openSoundSettings();
}
