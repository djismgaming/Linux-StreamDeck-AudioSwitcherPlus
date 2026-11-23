import streamDeck from "@elgato/streamdeck";
import fs from "node:fs";
import { customIcon } from "./device-icons";
import { findIconFile } from "./icon-registry";
import { dimPngToDataUri, tintPngToDataUri } from "./png-recolor";

// How bright a custom icon in its own colors is while a key shows it as off (see dimPngToDataUri()) - as the dial dims
// its icon while muted.
const DIMMED_OPACITY = 0.4;

/**
 * An icon as a PNG data URI, for a key or the dial, tinted with `color` (see tintPngToDataUri()) - or with an empty
 * one, in its own colors: a built-in one (from AudioDevicesIcons/, white) or a custom one (see CustomIcon). With `dim`,
 * a custom one is instead dimmed, in its own colors. Undefined if there's no such icon, or it can't be read. Mirrors
 * IconImage() in AudioSwitcherStreamDeckPlugin.cpp.
 */
export function iconImage(iconId: string, color: string | undefined, dim = false): string | undefined {
	try {
		const custom = customIcon(iconId);
		if (custom) {
			const bytes = Buffer.from(custom.png, "base64");
			return dim ? dimPngToDataUri(bytes, DIMMED_OPACITY) : tintPngToDataUri(bytes, color);
		}
		const file = findIconFile(iconId);
		return file ? tintPngToDataUri(fs.readFileSync(file), color) : undefined;
	} catch (error) {
		streamDeck.logger.error(`Failed to read the icon "${iconId}"`, error);
		return undefined;
	}
}
