import streamDeck from "@elgato/streamdeck";
import { defaultDeviceIcon, deviceIconKey } from "./device-match";
import type { AudioDeviceInfo, CustomIcon, DeviceIcon } from "./types";

type GlobalSettings = {
	deviceIcons?: Record<string, DeviceIcon>;
	customIcons?: Record<string, CustomIcon>;
};

// The icons and colors picked for devices, and the icons people have added themselves, as last read from the global
// settings - the property inspector writes them there.
let deviceIcons: Record<string, DeviceIcon> = {};
let customIcons: Record<string, CustomIcon> = {};
const listeners = new Set<() => void>();

/** A custom icon by its ID ("custom-..."), unless there's none - such as one that's been removed. */
export function customIcon(id: string | undefined): CustomIcon | undefined {
	const icon = id?.startsWith("custom-") ? customIcons[id] : undefined;
	return icon && typeof icon === "object" && typeof icon.png === "string" ? icon : undefined;
}

/** Whether there's an icon by this ID: any built-in one, or a custom one that hasn't been removed. */
export function iconExists(id: string | undefined): id is string {
	return !!id && (!id.startsWith("custom-") || !!customIcon(id));
}

type IconSettings = { overrideDeviceIcons?: boolean; overrideDeviceColors?: boolean };

/**
 * Whether a key or dial shows its own icons rather than its devices' - only once it's ticked to. (A key from before
 * device icons is ticked for whichever it had picked of its own as it's converted - see migrateSettings().) Mirrors
 * ReadButtonSettings() in ButtonSettings.cpp, from_json() in DialSettings.cpp, and overrides() in the property
 * inspector.
 */
export function overridesDeviceIcons(settings: IconSettings): boolean {
	return settings.overrideDeviceIcons === true;
}

/** Likewise for its colors and backgrounds (a key's Off color and Off background are always its own). */
export function overridesDeviceColors(settings: IconSettings): boolean {
	return settings.overrideDeviceColors === true;
}

/**
 * The icon and color a key or dial shows for a device, and the background a key shows around it while it's active:
 * its own, or - for each it doesn't override - the one picked for
 * the device. Until an icon is, the device's default (see defaultDeviceIcon()), shared by every key and dial; until a
 * color is, still its own. A custom icon that's been removed counts as none. Mirrors ChooseIcon() in DeviceIcons.cpp
 * and iconChoice() in the property inspector.
 */
export function iconFor(settings: IconSettings, device: AudioDeviceInfo | undefined, own: DeviceIcon): DeviceIcon {
	const key = device ? deviceIconKey(device) : "";
	const picked = key ? deviceIcons[key] : undefined;
	const pickedIcon = iconExists(picked?.icon) ? picked?.icon : undefined;
	const ownIcon = iconExists(own.icon) ? own.icon : undefined;
	return {
		icon: overridesDeviceIcons(settings) ? ownIcon : pickedIcon || (device && defaultDeviceIcon(device)) || ownIcon,
		// An empty color is picked too: the icon's own, rather than each key's.
		color: overridesDeviceColors(settings) || typeof picked?.color !== "string" ? own.color : picked.color,
		// Likewise a background, which goes with the color.
		background: overridesDeviceColors(settings) || typeof picked?.background !== "string" ? own.background : picked.background
	};
}

/** Calls `listener` whenever an icon or color is picked for a device, or a custom icon is added, changed or removed. */
export function onDeviceIconsChanged(listener: () => void): void {
	listeners.add(listener);
}

function receivedGlobalSettings(settings: GlobalSettings): void {
	const icons = settings.deviceIcons && typeof settings.deviceIcons === "object" ? settings.deviceIcons : {};
	const custom = settings.customIcons && typeof settings.customIcons === "object" ? settings.customIcons : {};
	// The property inspector keeps its own options here too, such as "Show help text" - nothing to redraw for those.
	if (JSON.stringify(icons) === JSON.stringify(deviceIcons) && JSON.stringify(custom) === JSON.stringify(customIcons)) return;
	deviceIcons = icons;
	customIcons = custom;
	for (const listener of listeners) listener();
}

/** Reads the device icons from the global settings, and follows the property inspector's changes to them. */
export function watchDeviceIcons(): void {
	streamDeck.settings.onDidReceiveGlobalSettings<GlobalSettings>((ev) => receivedGlobalSettings(ev.settings));
	streamDeck.settings
		.getGlobalSettings<GlobalSettings>()
		.then(receivedGlobalSettings)
		.catch((error) => streamDeck.logger.error("Failed to read the global settings", error));
}
