import type { KeyAction } from "@elgato/streamdeck";
import streamDeck from "@elgato/streamdeck";
import { customIcon, iconFor } from "./device-icons";
import { IS_DEMO, switchesLeft } from "./edition";
import { iconImage } from "./icon-image";
import { backgroundPngDataUri } from "./png-recolor";
import type { ButtonSettings } from "./types";

// What a device shows with no icon of its own (see iconFor()), and a key's Off color until one's picked.
const FALLBACK_ICON = "headphones";
const DEFAULT_OFF_COLOR = "#606060";

/**
 * The demo's switches-left counter: the key's icon with a red badge in its bottom-right corner, drawn as an
 * SVG (which Stream Deck takes as a key image) around the icon's PNG.
 */
function withDemoCounter(pngDataUri: string, settings: ButtonSettings): string {
	const svg =
		`<svg xmlns="http://www.w3.org/2000/svg" xmlns:xlink="http://www.w3.org/1999/xlink" width="144" height="144" viewBox="0 0 144 144">` +
		`<image width="144" height="144" xlink:href="${pngDataUri}"/>` +
		`<circle cx="117" cy="117" r="23" fill="#ff3b30" stroke="#000" stroke-width="3"/>` +
		`<text x="117" y="128" text-anchor="middle" font-family="Segoe UI, Arial, sans-serif" font-size="31" font-weight="bold" fill="#fff">${switchesLeft(settings)}</text>` +
		`</svg>`;
	return `data:image/svg+xml;base64,${Buffer.from(svg).toString("base64")}`;
}

// What each visible key was last drawn with, so redrawing it as often as the devices are polled only sends an image
// when it changes.
const drawn = new Map<string, string>();

/** Forgets what a key was drawn with, so it's drawn afresh when it next appears. */
export function forgetDrawn(actionId: string): void {
	drawn.delete(actionId);
}

/**
 * Draws a key as one of its devices - its `index`th - lit in its color while it's `active`, or dimmed in the key's
 * Off color (grey until one's picked). The device's icon and the color the key doesn't override are the ones picked
 * for that device (see device-icons.ts), or the key's own until one is; an empty color keeps the icon's own colors.
 * A custom icon left in its own colors (no On color) doesn't take the Off color - it could be a photo or a logo in
 * several colors, which the Off color would tint grey: off, it's shown as it is when lit, dimmed, so it keeps its
 * colors. Around the icon is the device's background while it's active (picked like its color), or while none is the
 * key's Off background - if it has one. Sent for every state, since the key doesn't use them. Mirrors DrawKey() in
 * AudioSwitcherStreamDeckPlugin.cpp.
 */
export function drawKey(action: KeyAction<ButtonSettings>, settings: ButtonSettings, index: number, active: boolean): void {
	const entry = settings.devices?.[index];
	const choice = iconFor(settings, entry?.device, { icon: entry?.icon, color: entry?.color, background: entry?.background });
	const iconId = choice.icon || FALLBACK_ICON;
	const ownColors = !!customIcon(iconId) && !choice.color;
	const dim = !active && ownColors;
	const color = active || ownColors ? choice.color : settings.iconDarkColor || DEFAULT_OFF_COLOR;
	const background = active ? choice.background : settings.offBackground;
	const key = JSON.stringify([iconId, color, dim, background, IS_DEMO && switchesLeft(settings)]);
	if (drawn.get(action.id) === key) return;

	const icon = iconImage(iconId, color, dim);
	if (!icon) return;
	const png = backgroundPngDataUri(icon, background);
	drawn.set(action.id, key);
	action.setImage(IS_DEMO ? withDemoCounter(png, settings) : png).catch((error) => streamDeck.logger.error("Failed to set image", error));
}
