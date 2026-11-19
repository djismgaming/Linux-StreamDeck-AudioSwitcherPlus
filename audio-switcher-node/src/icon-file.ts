import fs from "node:fs/promises";
import path from "node:path";

// The image files the property inspector can turn into a custom icon, and the largest it's sent.
const ICON_FILE_TYPES = new Set([".png", ".jpg", ".jpeg", ".gif", ".bmp", ".webp", ".svg", ".ico"]);
export const ICON_FILE_MAX_BYTES = 10 * 1024 * 1024;

export type IconFile = { data?: string; error?: "missing" | "notImage" | "tooLarge" | "unreadable" };

/**
 * An image picked in the property inspector to add as a custom icon, read for it: `data`, the file as base64, or why
 * it couldn't be. Stream Deck's file dialog hands the panel the file's path rather than a file it can read, so the
 * panel sends the path here (see addCustomIcon in its index.html). Mirrors ReadIconFile() in
 * AudioSwitcherStreamDeckPlugin.cpp.
 */
export async function readIconFile(filePath: unknown): Promise<IconFile> {
	if (typeof filePath !== "string" || !path.win32.isAbsolute(filePath)) return { error: "missing" };
	if (!ICON_FILE_TYPES.has(path.extname(filePath).toLowerCase())) return { error: "notImage" };
	try {
		const stat = await fs.stat(filePath);
		if (!stat.isFile()) return { error: "missing" };
		if (stat.size > ICON_FILE_MAX_BYTES) return { error: "tooLarge" };
		return { data: (await fs.readFile(filePath)).toString("base64") };
	} catch (error) {
		return { error: (error as NodeJS.ErrnoException).code === "ENOENT" ? "missing" : "unreadable" };
	}
}
