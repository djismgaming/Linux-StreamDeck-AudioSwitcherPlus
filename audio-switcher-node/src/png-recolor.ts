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
 * Replaces the RGB of every pixel with `colorHex`, leaving alpha untouched - the source icons are
 * monochrome silhouettes, so this recolors the shape while preserving its edge antialiasing. Ported
 * from RecolorPngAsBase64/ParseHexColor in AudioSwitcherStreamDeckPlugin.cpp, using pngjs (pure JS, no
 * native compile step) instead of stb_image. An empty/invalid colorHex returns the icon's own
 * original, unmodified color - matching ParseHexColor's nullopt case.
 */
export function recolorPngToDataUri(pngBytes: Buffer, colorHex: string | undefined): string {
	const color = parseHexColor(colorHex);
	if (!color) return `data:image/png;base64,${pngBytes.toString("base64")}`;

	const png = PNG.sync.read(pngBytes);
	const pixelCount = png.width * png.height;
	for (let i = 0; i < pixelCount; i++) {
		png.data[i * 4 + 0] = color.r;
		png.data[i * 4 + 1] = color.g;
		png.data[i * 4 + 2] = color.b;
	}

	const out = PNG.sync.write(png);
	return `data:image/png;base64,${out.toString("base64")}`;
}

/**
 * A PNG as a data URI with every pixel `opacity` times as opaque - for a custom icon shown as off, which on a key's
 * black background looks dimmed. Matches DimPngAsBase64 in AudioSwitcherStreamDeckPlugin.cpp.
 */
export function dimPngToDataUri(pngBytes: Buffer, opacity: number): string {
	const png = PNG.sync.read(pngBytes);
	for (let i = 3; i < png.data.length; i += 4) png.data[i] = Math.round(png.data[i] * opacity);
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
