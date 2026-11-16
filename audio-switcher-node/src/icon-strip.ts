/**
 * The row of icons while a device is being picked on the dial's touchscreen, drawn as one image for the "icons" item of
 * shared/layouts/select-device.json: the device shown, large, in the middle, between the smaller, faded icons of the
 * devices a turn either way would show. After a turn the icons slide into place rather than jump there. Mirrors
 * IconStrip() and SlideOffset() in the exe's AudioSwitcherStreamDeckPlugin.cpp.
 */

// The "icons" item's size, and where the icons sit in it: the middle one's size, the others' size and how far apart
// they are, and how faded the others are.
const STRIP_WIDTH = 200;
const STRIP_HEIGHT = 64;
const LARGE_ICON = 64;
const SMALL_ICON = 28;
const SPACING = 62;
const SIDE_OPACITY = 0.5;
// The icons a place either side are shown; one two places away is just out of sight.
const SHOWN_REACH = 2;

/** How long the icons take to slide into place after a turn, and how often they're drawn meanwhile. */
export const SLIDE_MS = 200;
export const SLIDE_FRAME_MS = 30;
// How many places away the icons can start from, however fast the dial's turned.
const MAX_SLIDE = 2;
// The furthest a device can be from the one shown and still be in sight, partway through a slide.
const STRIP_REACH = SHOWN_REACH + MAX_SLIDE - 1;

/** The size the icons are made at for the strip: its largest, so they're only ever drawn the same size or smaller. */
export const STRIP_ICON_SIZE = LARGE_ICON;

/** A slide of the icons into place: how many places from it they started (positive: to the right), and when. */
export type Slide = { from: number; start: number };

/** How many places from where they end up the icons are `now`: easing out of `from` to none by the end. */
export function slideOffset(slide: Slide | undefined, now: number): number {
	if (!slide) return 0;
	const done = Math.min(1, Math.max(0, (now - slide.start) / SLIDE_MS));
	return slide.from * (1 - done) ** 2;
}

/**
 * The slide after a turn of `ticks` (positive: clockwise, to the next device), starting from where the icons are `now`:
 * the device shown before the turn starts out in the middle, and the new one slides in from its side.
 */
export function slideAfterTurn(slide: Slide | undefined, ticks: number, now: number): Slide {
	return { from: Math.max(-MAX_SLIDE, Math.min(MAX_SLIDE, slideOffset(slide, now) + ticks)), start: now };
}

const round = (value: number): number => Math.round(value * 100) / 100;

/**
 * The strip as an SVG data URI, with `offset` places still to slide: of `count` devices, the `index`th shown in the
 * middle, the others round it in order, wrapping round (none either side if it's the only one). `iconAt` gives each
 * one's icon as a data URI. Undefined if there's nothing to draw.
 */
export function iconStrip(iconAt: (index: number) => string | undefined, count: number, index: number, offset: number): string | undefined {
	if (count <= 0) return undefined;
	const reach = count > 1 ? STRIP_REACH : 0;
	const images: string[] = [];
	for (let place = -reach; place <= reach; place++) {
		const at = place + offset;
		const distance = Math.abs(at);
		if (distance >= SHOWN_REACH) continue;
		const icon = iconAt((((index + place) % count) + count) % count);
		if (!icon) continue;
		// Shrinking and fading from the middle to a place either side, then fading on out of sight.
		const size = distance < 1 ? LARGE_ICON + (SMALL_ICON - LARGE_ICON) * distance : SMALL_ICON;
		const opacity = distance < 1 ? 1 + (SIDE_OPACITY - 1) * distance : SIDE_OPACITY * (SHOWN_REACH - distance);
		const x = STRIP_WIDTH / 2 + SPACING * at - size / 2;
		const y = (STRIP_HEIGHT - size) / 2;
		images.push(
			`<image x="${round(x)}" y="${round(y)}" width="${round(size)}" height="${round(size)}" opacity="${round(opacity)}" xlink:href="${icon}"/>`
		);
	}
	if (images.length === 0) return undefined;
	const svg =
		`<svg xmlns="http://www.w3.org/2000/svg" xmlns:xlink="http://www.w3.org/1999/xlink" width="${STRIP_WIDTH}" height="${STRIP_HEIGHT}" viewBox="0 0 ${STRIP_WIDTH} ${STRIP_HEIGHT}">` +
		images.join("") +
		`</svg>`;
	return `data:image/svg+xml;base64,${Buffer.from(svg).toString("base64")}`;
}
