import { PNG } from "pngjs";

/** Parses "#RRGGBB" or "RRGGBB"; returns undefined for anything else (including empty/missing input). */
function parseHexColor(hex: string | undefined): { r: number; g: number; b: number } | undefined {
	if (!hex) return undefined;
	const match = /^#?([0-9a-fA-F]{6})$/.exec(hex);
	if (!match) return undefined;
	const value = parseInt(match[1], 16);
	return { r: (value >> 16) & 0xff, g: (value >> 8) & 0xff, b: value & 0xff };
}

/**
 * Tints an icon with `colorHex`, keeping its light and dark: each pixel takes the color as bright as the pixel is, the
 * icon's brightest part in the color itself - so a built-in icon, a white silhouette, takes the color exactly, and a
 * custom icon in several colors, or a photo, keeps its detail in the one color. Alpha is left untouched, so edges stay
 * smooth. An icon that's all black has no light to keep, so it takes the color all over (or it would stay black, and
 * be lost on a black key). An empty or invalid colorHex leaves the icon as it is, in its own colors. Matches
 * TintPngAsBase64/ParseHexColor in AudioSwitcherStreamDeckPlugin.cpp, using pngjs (pure JS, no native compile step)
 * instead of stb_image.
 */
export function tintPngToDataUri(pngBytes: Buffer, colorHex: string | undefined): string {
	const color = parseHexColor(colorHex);
	if (!color) return `data:image/png;base64,${pngBytes.toString("base64")}`;

	const png = PNG.sync.read(pngBytes);
	const brightness = (i: number) => 0.299 * png.data[i] + 0.587 * png.data[i + 1] + 0.114 * png.data[i + 2];
	// Its brightest part that's more than faintly there - a nearly transparent pixel's color can be anything.
	let brightest = 0;
	for (let i = 0; i < png.data.length; i += 4) {
		if (png.data[i + 3] >= 128) brightest = Math.max(brightest, brightness(i));
	}
	for (let i = 0; i < png.data.length; i += 4) {
		const level = brightest > 0 ? Math.min(1, brightness(i) / brightest) : 1;
		png.data[i] = Math.round(color.r * level);
		png.data[i + 1] = Math.round(color.g * level);
		png.data[i + 2] = Math.round(color.b * level);
	}
	return `data:image/png;base64,${PNG.sync.write(png).toString("base64")}`;
}

/**
 * A PNG as a data URI with every pixel `opacity` times as bright - for a custom icon shown as off: dimmed as it would
 * look that opaque on a key's black, but staying as solid as it was, so a key's background doesn't show through it.
 * Matches DimPngAsBase64 in AudioSwitcherStreamDeckPlugin.cpp.
 */
export function dimPngToDataUri(pngBytes: Buffer, opacity: number): string {
	const png = PNG.sync.read(pngBytes);
	for (let i = 0; i < png.data.length; i += 4) {
		png.data[i] = Math.round(png.data[i] * opacity);
		png.data[i + 1] = Math.round(png.data[i + 1] * opacity);
		png.data[i + 2] = Math.round(png.data[i + 2] * opacity);
	}
	return `data:image/png;base64,${PNG.sync.write(png).toString("base64")}`;
}

const PNG_DATA_URI_PREFIX = "data:image/png;base64,";

/**
 * A PNG data URI shrunk to fit `size` pixels square (keeping its shape), each pixel the average of those it covers;
 * one no larger, or one that can't be read, is left as it is. For icons drawn small inside an SVG, which Stream Deck
 * scales less smoothly than it does an image on its own. Matches ShrinkPngDataUri in AudioSwitcherStreamDeckPlugin.cpp.
 */
export function shrinkPngDataUri(dataUri: string, size: number): string {
	if (!dataUri.startsWith(PNG_DATA_URI_PREFIX)) return dataUri;
	let source: PNG;
	try {
		source = PNG.sync.read(Buffer.from(dataUri.slice(PNG_DATA_URI_PREFIX.length), "base64"));
	} catch {
		return dataUri;
	}
	const scale = size / Math.max(source.width, source.height);
	if (scale >= 1) return dataUri;
	const width = Math.max(1, Math.round(source.width * scale));
	const height = Math.max(1, Math.round(source.height * scale));
	const out = new PNG({ width, height });
	for (let y = 0; y < height; y++) {
		const top = Math.floor((y * source.height) / height);
		const bottom = Math.max(top + 1, Math.floor(((y + 1) * source.height) / height));
		for (let x = 0; x < width; x++) {
			const left = Math.floor((x * source.width) / width);
			const right = Math.max(left + 1, Math.floor(((x + 1) * source.width) / width));
			// Weighted by alpha, so a transparent pixel's color doesn't bleed into the edge.
			let r = 0, g = 0, b = 0, a = 0;
			for (let sy = top; sy < bottom; sy++) {
				for (let sx = left; sx < right; sx++) {
					const i = (sy * source.width + sx) * 4;
					const alpha = source.data[i + 3];
					r += source.data[i] * alpha;
					g += source.data[i + 1] * alpha;
					b += source.data[i + 2] * alpha;
					a += alpha;
				}
			}
			const o = (y * width + x) * 4;
			if (a > 0) {
				out.data[o] = Math.round(r / a);
				out.data[o + 1] = Math.round(g / a);
				out.data[o + 2] = Math.round(b / a);
			}
			out.data[o + 3] = Math.round(a / ((bottom - top) * (right - left)));
		}
	}
	return PNG_DATA_URI_PREFIX + PNG.sync.write(out).toString("base64");
}

/**
 * A PNG data URI on `colorHex`, which fills the key around the icon - for a key's background. Only what's outside the
 * icon's outline takes the color: whatever isn't solid that can be reached from the image's edge through more of the
 * same. A hole inside the icon, such as a cut-out detail, stays black, as on a plain key, so the icon looks just as it
 * does without a background - only its outline's soft edge blends into the color. An empty or invalid color, or an
 * image that can't be read, leaves it as it is. Matches BackgroundPngDataUri in AudioSwitcherStreamDeckPlugin.cpp.
 */
export function backgroundPngDataUri(dataUri: string, colorHex: string | undefined): string {
	const color = parseHexColor(colorHex);
	if (!color || !dataUri.startsWith(PNG_DATA_URI_PREFIX)) return dataUri;
	let png: PNG;
	try {
		png = PNG.sync.read(Buffer.from(dataUri.slice(PNG_DATA_URI_PREFIX.length), "base64"));
	} catch {
		return dataUri;
	}
	const { width, height, data } = png;
	const outside = new Uint8Array(width * height);
	const pending: number[] = [];
	const visit = (x: number, y: number) => {
		const p = y * width + x;
		if (outside[p] || data[p * 4 + 3] === 255) return;
		outside[p] = 1;
		pending.push(p);
	};
	for (let x = 0; x < width; x++) {
		visit(x, 0);
		visit(x, height - 1);
	}
	for (let y = 0; y < height; y++) {
		visit(0, y);
		visit(width - 1, y);
	}
	while (pending.length > 0) {
		const p = pending.pop()!;
		const x = p % width, y = (p - x) / width;
		if (x > 0) visit(x - 1, y);
		if (x < width - 1) visit(x + 1, y);
		if (y > 0) visit(x, y - 1);
		if (y < height - 1) visit(x, y + 1);
	}
	for (let p = 0; p < width * height; p++) {
		const i = p * 4, alpha = data[i + 3];
		// Inside the icon, what's behind it is the key's black.
		const [r, g, b] = outside[p] ? [color.r, color.g, color.b] : [0, 0, 0];
		data[i] = Math.round((data[i] * alpha + r * (255 - alpha)) / 255);
		data[i + 1] = Math.round((data[i + 1] * alpha + g * (255 - alpha)) / 255);
		data[i + 2] = Math.round((data[i + 2] * alpha + b * (255 - alpha)) / 255);
		data[i + 3] = 255;
	}
	return PNG_DATA_URI_PREFIX + PNG.sync.write(png).toString("base64");
}
