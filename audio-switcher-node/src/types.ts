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

/** "both" switches an output and an input device together: each of a key's devices is an output with an input. */
export type ButtonDirection = AudioDeviceDirection | "both";

/** One of the devices a "Switch Audio Device" key switches to. Mirrors DeviceEntry in ButtonSettings.h. */
export type DeviceEntry = {
	// The device - in "both", the output.
	device?: AudioDeviceInfo;
	// How the property inspector listed it, to keep listing it while Windows doesn't.
	label?: string;
	// "both" only: the input that switches along with it.
	input?: AudioDeviceInfo;
	inputLabel?: string;
	// The key's own icon, color and background (while it's active) for it - see overridesDeviceIcons() and
	// overridesDeviceColors().
	icon?: string;
	color?: string;
	background?: string;
};

/** Mirrors ButtonSettings.h/.cpp - a "Switch Audio Device" key's persisted settings. */
export type ButtonSettings = {
	direction: ButtonDirection;
	role: ButtonRole;
	// Each press switches to the next of these, going round - so one is set, and two are toggled between.
	devices?: DeviceEntry[];
	matchStrategy: DeviceMatchStrategy;
	hideUnavailable?: boolean;
	hideDeviceType?: boolean;
	// Whether the key shows its own icons and colors - backgrounds too - (in `devices`) rather than its devices' - see
	// overridesDeviceIcons() and overridesDeviceColors(). Its Off color and Off background are its own either way.
	overrideDeviceIcons?: boolean;
	overrideDeviceColors?: boolean;
	// The color its icon is dimmed to while none of its devices is active.
	iconDarkColor?: string;
	// Its background while none of its devices is active (each device has its own for while it's active): "#RRGGBB",
	// or empty for none (black).
	offBackground?: string;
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
	// Devices left out when picking one on the dial's touchscreen (matched as isSameDevice() does).
	ignoredDevices?: AudioDeviceInfo[];
	// Property inspector only: whether its "Ignore" and "Icon for" lists leave out disabled and unplugged devices
	// (unset: they do), as hideUnavailable does a key's device lists.
	hideUnavailable?: boolean;
	// Demo only: how many times this dial has switched devices - see useSwitch() in edition.ts.
	demoSwitchesUsed?: number;
};

/**
 * An icon and color picked for a device, shown by every key and dial showing that device unless it overrides them.
 * Kept in the plugin's global settings, under "deviceIcons" by deviceIconKey(). Mirrors DeviceIcons.h.
 */
export type DeviceIcon = {
	// A built-in icon's ID, or a custom icon's ("custom-...", see CustomIcon).
	icon?: string;
	// "#RRGGBB", or empty to keep the icon file's own color. Unset if none's picked.
	color?: string;
	// A key's background while it's showing the device active: "#RRGGBB", or empty for none. Unset if none's picked.
	// It goes with the color, under "Override this button colors".
	background?: string;
};

/**
 * An icon someone added themselves, kept in the global settings under "customIcons" by its ID ("custom-..."): its
 * name and a PNG (base64, without the "data:" prefix). Mirrors CustomIcon in DeviceIcons.h and customIcons() in the
 * property inspector.
 */
export type CustomIcon = {
	name?: string;
	png: string;
};

/** A device's master volume (0-1) and whether it's muted, as Windows reports them. */
export type VolumeState = {
	volume: number;
	muted: boolean;
};
