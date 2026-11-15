// Converting settings saved by older versions of the plugin. Mirrors SettingsMigration.cpp in the exe and
// settings-migration.js in the property inspector.
import type { AudioDeviceInfo, ButtonSettings, DeviceEntry } from "./types";

/**
 * What the "Set Audio Device" and "Toggle Audio Device" actions saved, before they became the one "Switch Audio
 * Device" - only read to convert it (see migrateSettings()). Set had one device (`primary`) - in "both", an output
 * with an input (`secondary`) - with an icon lit in its On color; Toggle two (`primary`, `secondary`), in "both"
 * each with an input of its own (`primaryInput`, `secondaryInput`), and an icon and a color for each.
 */
export type LegacyButtonSettings = {
	primary?: AudioDeviceInfo;
	primaryLabel?: string;
	secondary?: AudioDeviceInfo;
	secondaryLabel?: string;
	primaryInput?: AudioDeviceInfo;
	primaryInputLabel?: string;
	secondaryInput?: AudioDeviceInfo;
	secondaryInputLabel?: string;
	icon?: string;
	iconBrightColor?: string;
	primaryIcon?: string;
	secondaryIcon?: string;
	primaryIconColor?: string;
	secondaryIconColor?: string;
};

const LEGACY_KEYS = [
	"primary",
	"primaryLabel",
	"secondary",
	"secondaryLabel",
	"primaryInput",
	"primaryInputLabel",
	"secondaryInput",
	"secondaryInputLabel",
	"icon",
	"iconBrightColor",
	"primaryIcon",
	"secondaryIcon",
	"primaryIconColor",
	"secondaryIconColor"
] as const satisfies readonly (keyof LegacyButtonSettings)[];

/**
 * Converts settings saved by a "Set Audio Device" key (`savedBySet`) or a "Toggle Audio Device" one into a list of
 * devices, in place - Set's one device, Toggle's two - and drops what they were saved as; true if it changed anything.
 * Mirrors MigrateButtonSettings() in SettingsMigration.cpp and migrateKeySettings() in the property inspector.
 */
export function migrateSettings(settings: ButtonSettings & LegacyButtonSettings, savedBySet: boolean): boolean {
	const legacy = LEGACY_KEYS.filter((key) => key in settings);
	if (Array.isArray(settings.devices)) {
		for (const key of legacy) delete settings[key];
		return legacy.length > 0;
	}
	if (legacy.length === 0) return false;

	// Set and Toggle keys are from before device icons, so a key that was given an icon or a color of its own keeps it.
	settings.overrideDeviceIcons = !!(savedBySet ? settings.icon : settings.primaryIcon || settings.secondaryIcon);
	settings.overrideDeviceColors = !!(savedBySet ? settings.iconBrightColor : settings.primaryIconColor || settings.secondaryIconColor);

	const both = settings.direction === "both";
	const entry = (entry: DeviceEntry): DeviceEntry =>
		Object.fromEntries(Object.entries(entry).filter(([, value]) => value !== undefined && value !== "")) as DeviceEntry;
	settings.devices = savedBySet
		? [
				entry({
					device: settings.primary,
					label: settings.primaryLabel,
					input: both ? settings.secondary : undefined,
					inputLabel: both ? settings.secondaryLabel : undefined,
					icon: settings.icon,
					color: settings.iconBrightColor
				})
			]
		: [
				entry({
					device: settings.primary,
					label: settings.primaryLabel,
					input: both ? settings.primaryInput : undefined,
					inputLabel: both ? settings.primaryInputLabel : undefined,
					icon: settings.primaryIcon,
					color: settings.primaryIconColor
				}),
				entry({
					device: settings.secondary,
					label: settings.secondaryLabel,
					input: both ? settings.secondaryInput : undefined,
					inputLabel: both ? settings.secondaryInputLabel : undefined,
					// A key showing its own icons, but without one picked here, showed the speaker - not the headphones
					// every other device falls back to (see FALLBACK_ICON in apply-icon.ts).
					icon: settings.secondaryIcon || (settings.overrideDeviceIcons ? "speaker" : undefined),
					color: settings.secondaryIconColor
				})
			];
	for (const key of legacy) delete settings[key];
	return true;
}
