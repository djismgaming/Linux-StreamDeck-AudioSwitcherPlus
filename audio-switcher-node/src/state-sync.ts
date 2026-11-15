import type { KeyAction } from "@elgato/streamdeck";
import streamDeck from "@elgato/streamdeck";
import { drawKey } from "./apply-icon";
import { getVolatileDeviceId } from "./device-match";
import { nextIndex } from "./device-list";
import { audioDeviceService } from "./audio-device-service";
import { useSwitch } from "./edition";
import type { AudioDeviceInfo, AudioDeviceRole, AudioSnapshot, ButtonSettings, DeviceEntry, DirectionSnapshot } from "./types";

function defaultIdForRole(dirSnap: DirectionSnapshot | undefined, role: ButtonSettings["role"]): string {
	return (role === "communication" ? dirSnap?.communicationsDeviceId : dirSnap?.defaultDeviceId) ?? "";
}

/** Whether `deviceId` is already the device for every role the button sets. */
function isActiveForRole(dirSnap: DirectionSnapshot | undefined, role: ButtonSettings["role"], deviceId: string): boolean {
	if (role === "all") return deviceId === (dirSnap?.defaultDeviceId ?? "") && deviceId === (dirSnap?.communicationsDeviceId ?? "");
	return deviceId === defaultIdForRole(dirSnap, role);
}

function rolesFor(settings: ButtonSettings): AudioDeviceRole[] {
	return settings.role === "all" ? ["default", "communication"] : [settings.role];
}

type ResolvedDevice = { deviceId: string; dirSnap: DirectionSnapshot | undefined };

/**
 * The configured devices of one of a key's entries, as Windows has them now, each with its own direction's snapshot:
 * its device - in "both", its output, then its input.
 */
function entryDevices(settings: ButtonSettings, entry: DeviceEntry, snapshot: AudioSnapshot | undefined): ResolvedDevice[] {
	const both = settings.direction === "both";
	const direction = settings.direction === "both" ? "output" : settings.direction;
	const devices: [AudioDeviceInfo | undefined, DirectionSnapshot | undefined][] = [[entry.device, snapshot?.[direction]]];
	if (both) devices.push([entry.input, snapshot?.input]);
	return devices
		.map(([device, dirSnap]) => ({ deviceId: getVolatileDeviceId(device, settings.matchStrategy, dirSnap), dirSnap }))
		.filter(({ deviceId }) => deviceId);
}

/** Whether every one of `devices` is active; one left unset doesn't count against it, but none set at all isn't. */
function allActive(devices: ResolvedDevice[], role: ButtonSettings["role"]): boolean {
	return devices.length > 0 && devices.every(({ deviceId, dirSnap }) => isActiveForRole(dirSnap, role, deviceId));
}

function isConnected({ deviceId, dirSnap }: ResolvedDevice): boolean {
	return dirSnap?.devices[deviceId]?.state === "connected";
}

/** Each of a key's entries' devices, and which entry is active - the first whose devices all are; -1 if none is. */
function resolveEntries(settings: ButtonSettings, snapshot: AudioSnapshot | undefined): { entries: ResolvedDevice[][]; active: number } {
	const entries = (settings.devices ?? []).map((entry) => entryDevices(settings, entry, snapshot));
	return { entries, active: entries.findIndex((devices) => allActive(devices, settings.role)) };
}

/**
 * If a configured device is missing its display metadata (e.g. it was only ever saved as a bare ID),
 * backfill it from the live snapshot and persist - ported from FillButtonDeviceInfo/FillAudioDeviceInfo
 * in AudioSwitcherStreamDeckPlugin.cpp. Needed for fuzzy matching, which compares interfaceName/
 * endpointName, not just id.
 */
export async function backfillDeviceInfo(action: KeyAction<ButtonSettings>, settings: ButtonSettings, snapshot: AudioSnapshot | undefined): Promise<void> {
	let changed = false;
	const direction = settings.direction === "both" ? "output" : settings.direction;
	for (const entry of settings.devices ?? []) {
		for (const field of ["device", "input"] as const) {
			const device = entry[field];
			const found = device?.id && !device.displayName ? snapshot?.[field === "input" ? "input" : direction]?.devices[device.id] : undefined;
			if (found) {
				entry[field] = found;
				changed = true;
			}
		}
	}

	if (changed) {
		await action.setSettings(settings).catch((error) => streamDeck.logger.error("Failed to backfill device info", error));
	}
}

/** Drops the per-action state kept by {@link updateState}; call when the action disappears. */
export function forgetState(actionId: string): void {
	heldUpdates.delete(actionId);
}

// While a key press's switch is under way, every button's state updates are held, and once it has finished
// only the latest one per button is applied - so a change notification landing mid-switch can't show a
// button an in-between state.
let switchesInProgress = 0;
const heldUpdates = new Map<string, () => void>();

function endSwitch(): void {
	switchesInProgress = Math.max(0, switchesInProgress - 1);
	if (switchesInProgress !== 0) return;
	const updates = Array.from(heldUpdates.values());
	heldUpdates.clear();
	for (const update of updates) update();
}

/**
 * Mirrors DrawKey() in AudioSwitcherStreamDeckPlugin.cpp: the key shows its active device, lit - or, with none
 * active, its first, dimmed.
 */
export function updateState(action: KeyAction<ButtonSettings>, settings: ButtonSettings, snapshot: AudioSnapshot | undefined): void {
	if (switchesInProgress > 0) {
		heldUpdates.set(action.id, () => updateState(action, settings, snapshot));
		return;
	}
	const { active } = resolveEntries(settings, snapshot);
	drawKey(action, settings, Math.max(active, 0), active >= 0);
}

/**
 * Handles a key press, holding every button's state updates until the switch has finished (see
 * {@link heldUpdates}), and then redrawing the pressed key - its demo counter may have changed.
 */
export async function performKeyPress(action: KeyAction<ButtonSettings>, settings: ButtonSettings): Promise<void> {
	switchesInProgress++;
	heldUpdates.set(action.id, () => updateState(action, settings, audioDeviceService.getSnapshot()));
	try {
		await switchDevice(action, settings);
	} finally {
		endSwitch();
	}
}

/**
 * Mirrors KeyUpForAction() in AudioSwitcherStreamDeckPlugin.cpp: switches to the key's next device after the active
 * one (see nextIndex()), skipping any with nothing connected - with one device, sets it. In "both", one of its two
 * that's unplugged is skipped with an alert rather than holding back the other, and the demo counts the press as one
 * switch.
 */
async function switchDevice(action: KeyAction<ButtonSettings>, settings: ButtonSettings): Promise<void> {
	const { entries, active } = resolveEntries(settings, audioDeviceService.getSnapshot());
	const target = nextIndex(entries.length, active, (index) => entries[index].some(isConnected));
	if (target < 0 || target === active) {
		// Nothing to switch to - unless the key's one device is already active, which is just what was asked for.
		if (target < 0 || entries.length > 1) await action.showAlert().catch(() => undefined);
		return;
	}

	const devices = entries[target];
	const connected = devices.filter(isConnected);
	const missing = connected.length < devices.length;
	const toSet = connected.filter(({ deviceId, dirSnap }) => !isActiveForRole(dirSnap, settings.role, deviceId)).map(({ deviceId }) => deviceId);
	if (toSet.length === 0) {
		if (missing) await action.showAlert().catch(() => undefined);
		return;
	}

	// The demo's per-key allowance: only a press that's about to change the device counts, and once the key has
	// none left it doesn't switch.
	if (!useSwitch(action, settings)) {
		await action.showAlert().catch(() => undefined);
		return;
	}

	await audioDeviceService.setDefaultDevices(rolesFor(settings), toSet);
	if (missing) await action.showAlert().catch(() => undefined);
}
