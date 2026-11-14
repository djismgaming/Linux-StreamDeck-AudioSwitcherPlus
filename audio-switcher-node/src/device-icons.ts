import streamDeck from "@elgato/streamdeck";
import { defaultDeviceIcon, deviceIconKey } from "./device-match";
import type { AudioDeviceInfo, DeviceIcon } from "./types";

type GlobalSettings = {
	deviceIcons?: Record<string, DeviceIcon>;
};

// The icons and colors picked for devices, as last read from the global settings - the property inspector writes
// them there.
let deviceIcons: Record<string, DeviceIcon> = {};
const listeners = new Set<() => void>();

// Settings saved before there were device icons don't say whether to override them, so a key or dial that was given
// an icon or a color of its own keeps it.
const OWN_ICONS = ["icon", "primaryIcon", "secondaryIcon"] as const;
const OWN_COLORS = ["iconColor", "iconBrightColor", "primaryIconColor", "secondaryIconColor"] as const;

type IconSettings = { overrideDeviceIcons?: boolean; overrideDeviceColors?: boolean } & Partial<
	Record<(typeof OWN_ICONS)[number] | (typeof OWN_COLORS)[number], string>
>;

/**
 * Whether a key or dial shows its own icons rather than its devices'. Mirrors from_json() in ButtonSettings.cpp and
 * DialSettings.cpp, and overridesDeviceIcons() in the property inspector.
 */
export function overridesDeviceIcons(settings: IconSettings): boolean {
	if (typeof settings.overrideDeviceIcons === "boolean") return settings.overrideDeviceIcons;
	return OWN_ICONS.some((key) => settings[key]);
}

/** Likewise for its colors (a Set key's Off color is always its own). */
export function overridesDeviceColors(settings: IconSettings): boolean {
	if (typeof settings.overrideDeviceColors === "boolean") return settings.overrideDeviceColors;
	return OWN_COLORS.some((key) => settings[key]);
}

/** Whether a key or dial shows anything picked for its devices - and so is redrawn when that changes. */
export function usesDeviceIcons(settings: IconSettings): boolean {
	return !overridesDeviceIcons(settings) || !overridesDeviceColors(settings);
}

/**
 * The icon and color a key or dial shows for a device: its own, or - for each it doesn't override - the one picked for
 * the device. Until an icon is, the device's default (see defaultDeviceIcon()), shared by every key and dial; until a
 * color is, still its own. Mirrors ChooseIcon() in DeviceIcons.cpp and iconChoice() in the property inspector.
 */
export function iconFor(settings: IconSettings, device: AudioDeviceInfo | undefined, own: DeviceIcon): DeviceIcon {
	const key = device ? deviceIconKey(device) : "";
	const picked = key ? deviceIcons[key] : undefined;
	return {
		icon: overridesDeviceIcons(settings) ? own.icon : picked?.icon || (device && defaultDeviceIcon(device)) || own.icon,
		// An empty color is picked too: the icon's own, rather than each key's.
		color: overridesDeviceColors(settings) || typeof picked?.color !== "string" ? own.color : picked.color
	};
}

/** Calls `listener` whenever an icon or color is picked for a device. */
export function onDeviceIconsChanged(listener: () => void): void {
	listeners.add(listener);
}

function receivedGlobalSettings(settings: GlobalSettings): void {
	const icons = settings.deviceIcons && typeof settings.deviceIcons === "object" ? settings.deviceIcons : {};
	// The property inspector keeps its own options here too, such as "Show help text" - nothing to redraw for those.
	if (JSON.stringify(icons) === JSON.stringify(deviceIcons)) return;
	deviceIcons = icons;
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
