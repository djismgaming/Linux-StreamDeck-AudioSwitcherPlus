import assert from "node:assert/strict";
import { test } from "node:test";
import { migrateSettings, type LegacyButtonSettings } from "../src/settings-migration.ts";
import type { AudioDeviceInfo, ButtonSettings } from "../src/types.ts";

function device(id: string, direction: AudioDeviceInfo["direction"] = "output"): AudioDeviceInfo {
	return { id, interfaceName: id, endpointName: id, displayName: id, direction, state: "connected" };
}

type Saved = ButtonSettings & LegacyButtonSettings;

test("a Set key becomes one device, with its icon and On color", () => {
	const settings: Saved = { direction: "output", role: "all", matchStrategy: "Fuzzy", primary: device("a"), primaryLabel: "A", icon: "speaker", iconBrightColor: "#ff0000", iconDarkColor: "#111111" };
	assert.equal(migrateSettings(settings, true), true);
	assert.deepEqual(settings, {
		direction: "output",
		role: "all",
		matchStrategy: "Fuzzy",
		iconDarkColor: "#111111",
		overrideDeviceIcons: true,
		overrideDeviceColors: true,
		devices: [{ device: device("a"), label: "A", icon: "speaker", color: "#ff0000" }]
	});
});

test("a Set key in Both keeps its input with its output; out of Both, drops it", () => {
	const both: Saved = { direction: "both", role: "all", matchStrategy: "Fuzzy", primary: device("out"), secondary: device("in", "input") };
	migrateSettings(both, true);
	assert.deepEqual(both.devices, [{ device: device("out"), input: device("in", "input") }]);

	const output: Saved = { direction: "output", role: "all", matchStrategy: "Fuzzy", primary: device("out"), secondary: device("in", "input") };
	migrateSettings(output, true);
	assert.deepEqual(output.devices, [{ device: device("out") }]);
});

test("a Toggle key becomes two devices, each with its input in Both", () => {
	const settings: Saved = {
		direction: "both",
		role: "default",
		matchStrategy: "ID",
		primary: device("a"),
		primaryInput: device("a-mic", "input"),
		secondary: device("b"),
		secondaryInput: device("b-mic", "input"),
		primaryIconColor: "#00ff00"
	};
	migrateSettings(settings, false);
	assert.deepEqual(settings.devices, [
		{ device: device("a"), input: device("a-mic", "input"), color: "#00ff00" },
		{ device: device("b"), input: device("b-mic", "input") }
	]);
	assert.equal(settings.overrideDeviceIcons, false);
	assert.equal(settings.overrideDeviceColors, true);
	assert.equal("primary" in settings, false);
});

test("a Toggle key showing its own icons keeps the speaker its second device fell back to", () => {
	const settings: Saved = { direction: "output", role: "all", matchStrategy: "Fuzzy", primary: device("a"), secondary: device("b"), primaryIcon: "earbuds" };
	migrateSettings(settings, false);
	assert.deepEqual(settings.devices?.map((entry) => entry.icon), ["earbuds", "speaker"]);
});

test("a key without icons or colors of its own shows its devices'", () => {
	const settings: Saved = { direction: "output", role: "all", matchStrategy: "Fuzzy", primary: device("a"), icon: "", iconBrightColor: "" };
	migrateSettings(settings, true);
	assert.equal(settings.overrideDeviceIcons, false);
	assert.equal(settings.overrideDeviceColors, false);
	assert.deepEqual(settings.devices, [{ device: device("a") }]);
});

test("a new key, or one already converted, is left alone - but loses any leftovers", () => {
	const fresh: Saved = { direction: "output", role: "all", matchStrategy: "Fuzzy" };
	assert.equal(migrateSettings(fresh, true), false);
	assert.equal(fresh.devices, undefined);

	const converted: Saved = { direction: "output", role: "all", matchStrategy: "Fuzzy", devices: [{ device: device("a") }], primary: device("old") };
	assert.equal(migrateSettings(converted, false), true);
	assert.deepEqual(converted.devices, [{ device: device("a") }]);
	assert.equal("primary" in converted, false);
});
