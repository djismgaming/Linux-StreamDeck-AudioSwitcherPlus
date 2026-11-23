import assert from "node:assert/strict";
import { test } from "node:test";
import { PNG } from "pngjs";
import { backgroundPngDataUri, tintPngToDataUri } from "../src/png-recolor.ts";

// A PNG of these [r, g, b, a] pixels, `width` to a row - one row, unless it's given.
function png(pixels: number[][], width = pixels.length): Buffer {
	const image = new PNG({ width, height: pixels.length / width });
	pixels.forEach((pixel, i) => image.data.set(pixel, i * 4));
	return PNG.sync.write(image);
}

// A data URI's pixels, as [r, g, b, a].
function pixels(dataUri: string): number[][] {
	const image = PNG.sync.read(Buffer.from(dataUri.slice("data:image/png;base64,".length), "base64"));
	return Array.from({ length: image.width * image.height }, (_, i) => Array.from(image.data.subarray(i * 4, i * 4 + 4)));
}

test("a white icon, as the built-in ones are, takes the color exactly, its edges keeping their alpha", () => {
	assert.deepEqual(pixels(tintPngToDataUri(png([[255, 255, 255, 255], [255, 255, 255, 90]]), "#3ddc84")), [
		[0x3d, 0xdc, 0x84, 255],
		[0x3d, 0xdc, 0x84, 90]
	]);
});

test("a tint keeps each pixel's light and dark: its brightest part is the color, a darker part darker", () => {
	assert.deepEqual(pixels(tintPngToDataUri(png([[255, 255, 255, 255], [128, 128, 128, 255], [0, 0, 0, 255]]), "#ff6400")), [
		[255, 100, 0, 255],
		[128, 50, 0, 255],
		[0, 0, 0, 255]
	]);
});

test("a tint brightens an icon whose lightest part isn't white, so it's not lost on a black key", () => {
	assert.deepEqual(pixels(tintPngToDataUri(png([[100, 100, 100, 255], [50, 50, 50, 255]]), "#3ddc84")), [
		[0x3d, 0xdc, 0x84, 255],
		[31, 110, 66, 255]
	]);
});

test("a tint keeps each pixel's alpha", () => {
	assert.deepEqual(
		pixels(tintPngToDataUri(png([[255, 255, 255, 255], [255, 255, 255, 60]]), "#3ddc84")).map((pixel) => pixel[3]),
		[255, 60]
	);
});

test("a nearly transparent pixel doesn't count as the tint's brightest part", () => {
	// Its white is only faintly there; the grey is the icon's brightest part, so it takes the color itself.
	assert.deepEqual(pixels(tintPngToDataUri(png([[128, 128, 128, 255], [255, 255, 255, 10]]), "#ff6400"))[0], [255, 100, 0, 255]);
});

test("an icon that's all black takes the color all over, having no light to keep", () => {
	assert.deepEqual(pixels(tintPngToDataUri(png([[0, 0, 0, 255], [0, 0, 0, 100]]), "#3ddc84")), [
		[0x3d, 0xdc, 0x84, 255],
		[0x3d, 0xdc, 0x84, 100]
	]);
});

test("a background fills what's transparent, shows through what's partly so, and leaves the opaque as it is", () => {
	const icon = `data:image/png;base64,${png([[0, 0, 0, 0], [255, 255, 255, 128], [12, 34, 56, 255]]).toString("base64")}`;
	assert.deepEqual(pixels(backgroundPngDataUri(icon, "#204080")), [
		[0x20, 0x40, 0x80, 255],
		[144, 160, 192, 255],
		[12, 34, 56, 255]
	]);
});

test("a hole inside the icon stays black, as on a plain key, rather than taking the background", () => {
	// A solid ring round a clear pixel, and round one that's partly see-through.
	const W = [255, 255, 255, 255];
	for (const [hole, expected] of [[[0, 0, 0, 0], [0, 0, 0, 255]], [[255, 255, 255, 128], [128, 128, 128, 255]]]) {
		const icon = `data:image/png;base64,${png([W, W, W, W, hole, W, W, W, W], 3).toString("base64")}`;
		assert.deepEqual(pixels(backgroundPngDataUri(icon, "#204080")), [W, W, W, W, expected, W, W, W, W]);
	}
});

test("a gap in the icon's outline lets the background through to what's behind it", () => {
	const W = [255, 255, 255, 255], C = [0, 0, 0, 0], B = [0x20, 0x40, 0x80, 255];
	const icon = `data:image/png;base64,${png([W, C, W, W, C, W, W, W, W], 3).toString("base64")}`;
	assert.deepEqual(pixels(backgroundPngDataUri(icon, "#204080")), [W, B, W, W, B, W, W, W, W]);
});

test("no background, one that isn't a color, or an image that isn't a PNG, leaves it as it is", () => {
	const icon = `data:image/png;base64,${png([[0, 0, 0, 0]]).toString("base64")}`;
	for (const color of [undefined, "", "blue"]) assert.equal(backgroundPngDataUri(icon, color), icon);
	assert.equal(backgroundPngDataUri("data:image/svg+xml;base64,PHN2Zy8+", "#204080"), "data:image/svg+xml;base64,PHN2Zy8+");
});

test("a tint with no color, or one that isn't a color, leaves the icon as it is", () => {
	const icon = png([[12, 34, 56, 255]]);
	for (const color of [undefined, "", "green"]) {
		assert.equal(tintPngToDataUri(icon, color), `data:image/png;base64,${icon.toString("base64")}`);
	}
});
