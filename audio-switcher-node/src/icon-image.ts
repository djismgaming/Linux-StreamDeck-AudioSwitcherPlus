import streamDeck from "@elgato/streamdeck";
import fs from "node:fs";
import { customIcon } from "./device-icons";
import { findIconFile } from "./icon-registry";
import { dimPngToDataUri, recolorPngToDataUri } from "./png-recolor";

// How opaque a custom icon is while a key shows it as off - as the dial dims its icon while muted.
const DIMMED_OPACITY = 0.4;

/**
 * An icon as a PNG data URI, for a key or the dial: a built-in one (from AudioDevicesIcons/) recolored with `color` -
 * empty keeps its own white - or a custom one (see CustomIcon) as it is, in its own colors, and with `dim`, dimmed.
 * Undefined if there's no such icon, or it can't be read. Mirrors IconImage() in AudioSwitcherStreamDeckPlugin.cpp.
 */
export function iconImage(iconId: string, color: string | undefined, dim = false): string | undefined {
	try {
		const custom = customIcon(iconId);
		if (custom) {
			return dim ? dimPngToDataUri(Buffer.from(custom.png, "base64"), DIMMED_OPACITY) : `data:image/png;base64,${custom.png}`;
		}
		const file = findIconFile(iconId);
		return file ? recolorPngToDataUri(fs.readFileSync(file), color) : undefined;
	} catch (error) {
		streamDeck.logger.error(`Failed to read the icon "${iconId}"`, error);
		return undefined;
	}
}
