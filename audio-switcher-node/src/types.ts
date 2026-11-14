export type AudioDeviceDirection = "input" | "output";

export type AudioDeviceRole = "default" | "communication";

export type AudioDeviceState = "connected" | "device_not_present" | "device_disabled" | "device_present_no_connection";

export type AudioDeviceInfo = {
	id: string;
	interfaceName: string;
	endpointName: string;
	displayName: string;
	direction: AudioDeviceDirection;
	state: AudioDeviceState;
};

/** One direction's worth of live audio state, as returned by the PowerShell bridge. */
export type DirectionSnapshot = {
	devices: Record<string, AudioDeviceInfo>;
	defaultDeviceId: string;
	communicationsDeviceId: string;
};

export type AudioSnapshot = {
	input: DirectionSnapshot;
	output: DirectionSnapshot;
};

export type DeviceMatchStrategy = "ID" | "Fuzzy";

export type ButtonRole = "default" | "communication" | "all";

/**
 * "both" switches an output and an input device together. Set's sets an output (`primary`) and an input
 * (`secondary`); Toggle's flips between two pairs, each of its outputs (`primary`, `secondary`) with an input
 * (`primaryInput`, `secondaryInput`).
 */
export type ButtonDirection = AudioDeviceDirection | "both";

/** Mirrors ButtonSettings.h/.cpp - the persisted settings shape shared by both actions. */
export type ButtonSettings = {
	direction: ButtonDirection;
	role: ButtonRole;
	primary?: AudioDeviceInfo;
	primaryLabel?: string;
	secondary?: AudioDeviceInfo;
	secondaryLabel?: string;
	// "Toggle" action set to "both" only: the input that switches along with each output.
	primaryInput?: AudioDeviceInfo;
	primaryInputLabel?: string;
	secondaryInput?: AudioDeviceInfo;
	secondaryInputLabel?: string;
	matchStrategy: DeviceMatchStrategy;
	hideUnavailable?: boolean;
	hideDeviceType?: boolean;
	// Whether the key shows its own icons and colors (below) rather than its devices' - see overridesDeviceIcons() and
	// overridesDeviceColors(). A Set key's Off color (iconDarkColor) is its own either way.
	overrideDeviceIcons?: boolean;
	overrideDeviceColors?: boolean;
	// "Set" action only.
	icon?: string;
	iconBrightColor?: string;
	iconDarkColor?: string;
	// "Toggle" action only.
	primaryIcon?: string;
	secondaryIcon?: string;
	primaryIconColor?: string;
	secondaryIconColor?: string;
	// Demo only: how many times this key has switched devices - see useSwitch() in edition.ts.
	demoSwitchesUsed?: number;
};

/** What the volume dial's title shows: its device's name (interface name) or its device type (endpoint name). */
export type DialNameFormat = "interface" | "endpoint";

/** Mirrors DialSettings.h/.cpp - the "Audio Device Volume" dial's persisted settings. */
export type DialSettings = {
	// The dial follows whichever device Windows has as this direction's default for this role ("all": the default
	// device), and a device picked on its touchscreen is made the device for this role ("all": for both).
	direction: AudioDeviceDirection;
	role: ButtonRole;
	nameFormat?: DialNameFormat;
	// Percent per tick of the dial.
	volumeStep?: number;
	// Whether the dial shows its own icon and color (below) rather than its device's - see overridesDeviceIcons() and
	// overridesDeviceColors().
	overrideDeviceIcons?: boolean;
	overrideDeviceColors?: boolean;
	icon?: string;
	iconColor?: string;
	// Demo only: how many times this dial has switched devices - see useSwitch() in edition.ts.
	demoSwitchesUsed?: number;
};

/**
 * An icon and color picked for a device, shown by every key and dial showing that device unless it overrides them.
 * Kept in the plugin's global settings, under "deviceIcons" by deviceIconKey(). Mirrors DeviceIcons.h.
 */
export type DeviceIcon = {
	icon?: string;
	// "#RRGGBB", or empty to keep the icon file's own color. Unset if none's picked.
	color?: string;
};

/** A device's master volume (0-1) and whether it's muted, as Windows reports them. */
export type VolumeState = {
	volume: number;
	muted: boolean;
};
