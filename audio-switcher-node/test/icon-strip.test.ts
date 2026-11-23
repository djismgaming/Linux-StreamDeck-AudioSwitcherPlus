import assert from "node:assert/strict";
import { test } from "node:test";
import { PNG } from "pngjs";
import { iconStrip, SLIDE_MS, slideAfterTurn, slideOffset } from "../src/icon-strip.ts";
import { dimPngToDataUri, shrinkPngDataUri } from "../src/png-recolor.ts";

// The strip's images, as [icon, x, y, size, opacity].
function images(strip: string | undefined): [string, number, number, number, number][] {
	assert.ok(strip?.startsWith("data:image/svg+xml;base64,"));
	if (!strip) return [];
	const svg = Buffer.from(strip.slice("data:image/svg+xml;base64,".length), "base64").toString();
	return Array.from(svg.matchAll(/<image x="([^"]+)" y="([^"]+)" width="([^"]+)" height="[^"]+" opacity="([^"]+)" xlink:href="([^"]+)"\/>/g), (m) => [
		m[5],
		Number(m[1]),
		Number(m[2]),
		Number(m[3]),
		Number(m[4])
	]);
}

const icons = ["a", "b", "c", "d"];

test("at rest, the device shown is large in the middle between its neighbours, as the layout had them", () => {
	assert.deepEqual(images(iconStrip((i) => icons[i], 4, 0, 0)), [
		["d", 24, 18, 28, 0.5],
		["a", 68, 0, 64, 1],
		["b", 148, 18, 28, 0.5]
	]);
});

test("the only device has no neighbours", () => {
	assert.deepEqual(images(iconStrip((i) => icons[i], 1, 0, 0)), [["a", 68, 0, 64, 1]]);
});

test("two devices show the other one either side", () => {
	assert.deepEqual(
		images(iconStrip((i) => icons[i], 2, 0, 0)).map(([icon]) => icon),
		["b", "a", "b"]
	);
});

test("just after a turn to the next device, the strip looks as it did before the turn", () => {
	const before = images(iconStrip((i) => icons[i], 4, 0, 0));
	const after = images(iconStrip((i) => icons[i], 4, 1, 1));
	assert.deepEqual(after.filter(([, , , , opacity]) => opacity > 0), before);
});

test("halfway, the new device is between its place either side and the middle", () => {
	const b = images(iconStrip((i) => icons[i], 4, 1, 0.5)).filter(([icon]) => icon === "b");
	assert.deepEqual(b, [["b", 100 + 31 - 23, 9, 46, 0.75]]);
});

test("a device without an icon is left out, and nothing at all draws nothing", () => {
	assert.deepEqual(
		images(iconStrip((i) => (i === 0 ? undefined : icons[i]), 3, 0, 0)).map(([icon]) => icon),
		["c", "b"]
	);
	assert.equal(iconStrip(() => undefined, 3, 0, 0), undefined);
	assert.equal(iconStrip((i) => icons[i], 0, 0, 0), undefined);
});

test("a slide eases from where the turn left the icons to none", () => {
	const slide = slideAfterTurn(undefined, 1, 1000);
	assert.equal(slideOffset(slide, 1000), 1);
	assert.ok(slideOffset(slide, 1000 + SLIDE_MS / 2) < 0.5);
	assert.equal(slideOffset(slide, 1000 + SLIDE_MS), 0);
	assert.equal(slideOffset(undefined, 1000), 0);
});

test("a turn mid-slide carries on from where the icons are, up to two places away", () => {
	const first = slideAfterTurn(undefined, 1, 1000);
	const second = slideAfterTurn(first, 1, 1000);
	assert.equal(second.from, 2);
	assert.equal(slideAfterTurn(second, 3, 1000).from, 2);
	assert.equal(slideAfterTurn(undefined, -5, 1000).from, -2);
	// Back the other way, from part of the way there.
	const back = slideAfterTurn(first, -1, 1000 + SLIDE_MS / 2);
	assert.ok(back.from < 0 && back.from > -1);
});

function pngDataUri(width: number, height: number, pixel: (x: number, y: number) => [number, number, number, number]): string {
	const png = new PNG({ width, height });
	for (let y = 0; y < height; y++) {
		for (let x = 0; x < width; x++) png.data.set(pixel(x, y), (y * width + x) * 4);
	}
	return `data:image/png;base64,${PNG.sync.write(png).toString("base64")}`;
}

function readPng(dataUri: string): PNG {
	return PNG.sync.read(Buffer.from(dataUri.slice("data:image/png;base64,".length), "base64"));
}

test("shrinking averages the pixels each one covers, weighted by alpha", () => {
	// The left half opaque red, the right half transparent green.
	const shrunk = readPng(shrinkPngDataUri(pngDataUri(8, 8, (x) => (x < 4 ? [255, 0, 0, 255] : [0, 255, 0, 0])), 2));
	assert.equal(shrunk.width, 2);
	assert.equal(shrunk.height, 2);
	assert.deepEqual([...shrunk.data.subarray(0, 8)], [255, 0, 0, 255, 0, 0, 0, 0]);
	// Half covered: half as opaque, still red.
	const edge = readPng(shrinkPngDataUri(pngDataUri(4, 4, (x) => (x < 1 ? [255, 0, 0, 255] : [0, 255, 0, 0])), 2));
	assert.deepEqual([...edge.data.subarray(0, 4)], [255, 0, 0, 128]);
});

test("dimming darkens each pixel and keeps its opacity, so nothing behind shows through", () => {
	const source = pngDataUri(2, 1, (x) => (x === 0 ? [255, 136, 0, 255] : [10, 20, 30, 100]));
	const dimmed = readPng(dimPngToDataUri(Buffer.from(source.slice("data:image/png;base64,".length), "base64"), 0.4));
	assert.deepEqual([...dimmed.data], [102, 54, 0, 255, 4, 8, 12, 100]);
});

test("shrinking keeps the image's shape, and leaves one already small enough, or not a PNG, as it is", () => {
	const wide = readPng(shrinkPngDataUri(pngDataUri(288, 144, () => [255, 255, 255, 255]), 64));
	assert.deepEqual([wide.width, wide.height], [64, 32]);
	const small = pngDataUri(48, 48, () => [255, 255, 255, 255]);
	assert.equal(shrinkPngDataUri(small, 64), small);
	assert.equal(shrinkPngDataUri("data:image/svg+xml;base64,AAAA", 64), "data:image/svg+xml;base64,AAAA");
	assert.equal(shrinkPngDataUri("data:image/png;base64,AAAA", 64), "data:image/png;base64,AAAA");
});
