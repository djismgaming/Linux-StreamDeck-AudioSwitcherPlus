import assert from "node:assert/strict";
import { test } from "node:test";
import { nextIndex } from "../src/device-list.ts";

test("a press goes to the next device, going round", () => {
	const all = () => true;
	assert.equal(nextIndex(3, 0, all), 1);
	assert.equal(nextIndex(3, 2, all), 0);
	// None active: the first.
	assert.equal(nextIndex(3, -1, all), 0);
	// One device: itself, whether it's active or not.
	assert.equal(nextIndex(1, 0, all), 0);
	assert.equal(nextIndex(1, -1, all), 0);
});

test("a press skips devices with nothing connected", () => {
	const connected = (indexes: number[]) => (index: number) => indexes.includes(index);
	assert.equal(nextIndex(4, 0, connected([0, 3])), 3);
	assert.equal(nextIndex(4, -1, connected([2])), 2);
	// Only the active one: itself.
	assert.equal(nextIndex(3, 1, connected([1])), 1);
	assert.equal(nextIndex(3, 1, connected([])), -1);
	assert.equal(nextIndex(0, -1, connected([])), -1);
});
