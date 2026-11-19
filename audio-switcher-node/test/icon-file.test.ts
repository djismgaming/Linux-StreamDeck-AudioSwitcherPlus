import assert from "node:assert/strict";
import fs from "node:fs";
import os from "node:os";
import path from "node:path";
import { test } from "node:test";
import { ICON_FILE_MAX_BYTES, readIconFile } from "../src/icon-file.ts";

const dir = fs.mkdtempSync(path.join(os.tmpdir(), "icon-file-"));
const PNG = Buffer.from("89504e470d0a1a0a0000000d49484452", "hex");
fs.writeFileSync(path.join(dir, "Icon.PNG"), PNG);
fs.writeFileSync(path.join(dir, "notes.txt"), "not an image");
fs.mkdirSync(path.join(dir, "folder.png"));
test.after(() => fs.rmSync(dir, { recursive: true, force: true }));

test("an image file is read as base64, whatever its extension's case", async () => {
	assert.deepEqual(await readIconFile(path.join(dir, "Icon.PNG")), { data: PNG.toString("base64") });
});

test("a path with forward slashes, as Stream Deck's file dialog gives it, is read too", async () => {
	assert.deepEqual(await readIconFile(path.join(dir, "Icon.PNG").replace(/\\/g, "/")), { data: PNG.toString("base64") });
});

test("anything but an image file is refused, without being read", async () => {
	assert.deepEqual(await readIconFile(path.join(dir, "notes.txt")), { error: "notImage" });
	assert.deepEqual(await readIconFile(path.join(dir, "missing.png")), { error: "missing" });
	assert.deepEqual(await readIconFile(path.join(dir, "folder.png")), { error: "missing" });
	assert.deepEqual(await readIconFile("Icon.PNG"), { error: "missing" });
	assert.deepEqual(await readIconFile(undefined), { error: "missing" });
});

test("an image file over the size limit is refused", async () => {
	const big = path.join(dir, "big.jpg");
	fs.writeFileSync(big, "");
	fs.truncateSync(big, ICON_FILE_MAX_BYTES + 1);
	assert.deepEqual(await readIconFile(big), { error: "tooLarge" });
});
