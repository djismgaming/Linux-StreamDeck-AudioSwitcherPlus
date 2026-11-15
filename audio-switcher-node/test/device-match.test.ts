import assert from "node:assert/strict";
import { test } from "node:test";
import { defaultDeviceIcon, deviceIconKey, getVolatileDeviceId, isSameDevice } from "../src/device-match.ts";
import type { AudioDeviceInfo, DirectionSnapshot } from "../src/types.ts";

function device(id: string, interfaceName: string, endpointName: string, state: AudioDeviceInfo["state"]): AudioDeviceInfo {
	return { id, interfaceName, endpointName, displayName: `${endpointName} (${interfaceName})`, direction: "output", state };
}

function snapshot(...devices: AudioDeviceInfo[]): DirectionSnapshot {
	return { devices: Object.fromEntries(devices.map((entry) => [entry.id, entry])), defaultDeviceId: "", communicationsDeviceId: "" };
}

const renamedDac = device("old", "2- SMSL USB DAC", "EDIFIER S1000MK2", "device_not_present");

test("ID strategy returns the stored id untouched", () => {
	assert.equal(getVolatileDeviceId(renamedDac, "ID", snapshot(device("new", "5- SMSL USB DAC", "Alto-falantes", "connected"))), "old");
});

test("fuzzy prefers the connected device with the same endpoint name", () => {
	const snap = snapshot(
		device("mg900", "AMD High Definition Audio Device", "1 - MG900", "connected"),
		device("digital", "AMD High Definition Audio Device", "Saída Digital", "connected")
	);
	const stored = device("old-digital", "2- AMD High Definition Audio Device", "Saída Digital", "device_not_present");
	assert.equal(getVolatileDeviceId(stored, "Fuzzy", snap), "digital");
});

test("fuzzy falls back to the only connected device on the same interface when the endpoint was renamed", () => {
	const snap = snapshot(
		device("new", "5- SMSL USB DAC", "Alto-falantes", "connected"),
		device("headset", "CORSAIR HS80 RGB Wireless Gaming Headset", "Corsair HS80", "connected")
	);
	assert.equal(getVolatileDeviceId(renamedDac, "Fuzzy", snap), "new");
});

test("fuzzy keeps the stored id when several connected devices share the interface and none match the endpoint", () => {
	const snap = snapshot(
		device("mg900", "AMD High Definition Audio Device", "1 - MG900", "connected"),
		device("digital", "AMD High Definition Audio Device", "Saída Digital", "connected")
	);
	const stored = device("old-arzopa", "AMD High Definition Audio Device", "3 - ARZOPA", "device_not_present");
	assert.equal(getVolatileDeviceId(stored, "Fuzzy", snap), "old-arzopa");
});

test("a renumbered device keeps the key its icon is kept under", () => {
	const key = deviceIconKey(device("old", "SMSL USB DAC", "EDIFIER S1000MK2", "connected"));
	assert.equal(key, "output|SMSL USB DAC|EDIFIER S1000MK2");
	assert.equal(deviceIconKey(renamedDac), key);
	assert.notEqual(deviceIconKey({ ...renamedDac, direction: "input" }), key);
	assert.notEqual(deviceIconKey({ ...renamedDac, endpointName: "Speakers" }), key);
});

test("a device saved without its names has no icon key", () => {
	assert.equal(deviceIconKey({ direction: "output", interfaceName: "", endpointName: "" }), "");
});

test("a device's default icon is a mic for an input, and for an output what its names suggest", () => {
	const named = (direction: AudioDeviceInfo["direction"], interfaceName: string, endpointName: string) => ({ direction, interfaceName, endpointName });
	assert.equal(defaultDeviceIcon(named("input", "3- Arctis GameBuds", "Headset Microphone")), "mic");
	assert.equal(defaultDeviceIcon(named("output", "3- Arctis GameBuds", "EarBuds")), "earbuds");
	assert.equal(defaultDeviceIcon(named("output", "Arctis GameBuds", "Headphones")), "headphones");
	assert.equal(defaultDeviceIcon(named("output", "Corsair HS80", "Headset Earphone")), "headphones");
	assert.equal(defaultDeviceIcon(named("output", "Realtek(R) Audio", "Speakers")), "speaker");
	assert.equal(defaultDeviceIcon(named("output", "Arctis GameBuds", "Game")), "earbuds");
	assert.equal(defaultDeviceIcon(named("output", "NVIDIA High Definition Audio", "LG TV")), "speaker");
	assert.equal(defaultDeviceIcon(named("output", "", "")), "");
});

test("a device is the same one once Windows renumbers it, but not another endpoint on its interface", () => {
	const dac = device("old", "SMSL USB DAC", "EDIFIER S1000MK2", "device_not_present");
	assert.equal(isSameDevice(dac, device("new", "2- SMSL USB DAC", "EDIFIER S1000MK2", "connected")), true);
	assert.equal(isSameDevice(dac, device("other", "SMSL USB DAC", "Line Out", "connected")), false);
	// Saved without its names: by ID alone.
	const bare = device("id-1", "", "", "connected");
	assert.equal(isSameDevice(bare, device("id-1", "Realtek Audio", "Speakers", "connected")), true);
	assert.equal(isSameDevice(bare, device("id-2", "", "", "connected")), false);
});

// Headphones on a sound card whose speakers are its only connected output.
const realtekSpeakers = device("speakers", "Realtek(R) Audio", "Speakers", "connected");
const realtekHeadphones = (state: AudioDeviceInfo["state"]) => device("headphones", "Realtek(R) Audio", "Headphones", state);

test("fuzzy keeps a device that's only unplugged or disabled, rather than another on the same hardware", () => {
	for (const state of ["device_present_no_connection", "device_disabled"] as const) {
		assert.equal(getVolatileDeviceId(realtekHeadphones(state), "Fuzzy", snapshot(realtekSpeakers, realtekHeadphones(state))), "headphones");
	}
});

test("fuzzy looks again for a device Windows no longer has, or has as not present", () => {
	assert.equal(getVolatileDeviceId(realtekHeadphones("connected"), "Fuzzy", snapshot(realtekSpeakers)), "speakers");
	assert.equal(getVolatileDeviceId(realtekHeadphones("connected"), "Fuzzy", snapshot(realtekSpeakers, realtekHeadphones("device_not_present"))), "speakers");
});

test("fuzzy keeps a device saved without its names", () => {
	const bare = { ...realtekHeadphones("connected"), interfaceName: "", endpointName: "" };
	assert.equal(getVolatileDeviceId(bare, "Fuzzy", snapshot(device("other", "", "", "connected"))), "headphones");
});
