import type { AudioDeviceInfo, DeviceMatchStrategy, DirectionSnapshot } from "./types";

/**
 * Windows likes to replace "Foo" with "2- Foo", either as the whole interface name or embedded as
 * "Endpoint (2- Foo)" - strips that numeric prefix (wherever it appears) so renumbered devices
 * still fuzzy-match. Mirrors stripNumberPrefix() in the property inspector's index.html (which
 * handles both forms for display) and ButtonSettings.cpp's FuzzifyInterface().
 */
export function fuzzifyInterface(name: string): string {
	return name.replace(/(^|\()[0-9]+- /, "$1");
}

/**
 * The key a device's icon is kept under (see DeviceIcon): its direction and names, with the "2- " stripped so a
 * renumbered device keeps its icon. Empty for a device saved without its names. Mirrors DeviceIconKey() in
 * DeviceIcons.cpp and deviceIconKey() in the property inspector.
 */
export function deviceIconKey(device: Pick<AudioDeviceInfo, "direction" | "interfaceName" | "endpointName">): string {
	if (!device.interfaceName && !device.endpointName) return "";
	return `${device.direction}|${fuzzifyInterface(device.interfaceName ?? "")}|${device.endpointName ?? ""}`;
}

/**
 * Whether two devices are the same one: by the key its icon is kept under, so a renumbered device still is - or, for
 * one saved without its names, by ID. Mirrors IsSameDevice() in AudioSwitcherStreamDeckPlugin.cpp and sameDevice() in
 * the property inspector.
 */
export function isSameDevice(a: AudioDeviceInfo, b: AudioDeviceInfo): boolean {
	const key = deviceIconKey(a);
	return key ? key === deviceIconKey(b) : a.id === b.id;
}

/**
 * The icon a device shows until one's picked for it, the same on every key and dial: a mic for an input, and for an
 * output whatever its names suggest - headphones (or a headset), earbuds or, otherwise, a speaker. Its endpoint name
 * (the device type) is asked before its interface name, which names the hardware. Empty for a device saved without
 * its names. Mirrors DefaultDeviceIcon() in DeviceIcons.cpp and defaultDeviceIcon() in the property inspector.
 */
export function defaultDeviceIcon(device: Pick<AudioDeviceInfo, "direction" | "interfaceName" | "endpointName">): string {
	if (!device.interfaceName && !device.endpointName) return "";
	if (device.direction === "input") return "mic";
	for (const name of [device.endpointName ?? "", device.interfaceName ?? ""]) {
		if (/head(phone|set)/i.test(name)) return "headphones";
		if (/bud|earphone/i.test(name)) return "earbuds";
		if (/speaker/i.test(name)) return "speaker";
	}
	return "speaker";
}

/**
 * Resolves a configured device reference to whichever device ID should actually be used right now -
 * ported from ButtonSettings.cpp's GetVolatileID(). With "ID" matching this is just the stored ID.
 * With "Fuzzy" matching, if Windows no longer has the stored device - it's gone, or "not present", as
 * when it's been re-created under a new ID - this looks for a currently-connected device with the same
 * (number-prefix-stripped) interface name and endpoint name, so a device that got renumbered (Windows
 * swapping "Foo" for "2- Foo") is still recognized as the same physical device. If no endpoint name
 * matches but exactly one connected device shares the interface name, that one is used: a renumbered
 * endpoint comes back with its factory name, so a user-renamed endpoint would otherwise never match
 * again. A device that's only unplugged or disabled is still itself - pressing the key skips it, or
 * alerts, rather than switching to another device on the same hardware - as is one saved without its
 * names.
 */
export function getVolatileDeviceId(
	device: AudioDeviceInfo | undefined,
	strategy: DeviceMatchStrategy,
	snapshot: DirectionSnapshot | undefined
): string {
	if (!device || !device.id) return "";

	if (strategy === "ID") return device.id;

	if (!snapshot) return device.id;

	const current = snapshot.devices[device.id];
	if (current && current.state !== "device_not_present") return device.id;
	if (!device.interfaceName && !device.endpointName) return device.id;

	const fuzzyInterface = fuzzifyInterface(device.interfaceName ?? "");
	const connectedOnSameInterface = Object.values(snapshot.devices).filter(
		(other) => other.state === "connected" && fuzzifyInterface(other.interfaceName) === fuzzyInterface
	);
	const sameEndpoint = connectedOnSameInterface.find((other) => other.endpointName === device.endpointName);
	if (sameEndpoint) return sameEndpoint.id;
	if (connectedOnSameInterface.length === 1) return connectedOnSameInterface[0].id;

	return device.id;
}
