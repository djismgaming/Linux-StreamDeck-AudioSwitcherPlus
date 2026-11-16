import streamDeck, {
	action,
	DialAction,
	DialDownEvent,
	DialRotateEvent,
	DidReceiveSettingsEvent,
	SendToPluginEvent,
	SingletonAction,
	TouchTapEvent,
	WillAppearEvent,
	WillDisappearEvent
} from "@elgato/streamdeck";
import fs from "node:fs";
import { audioDeviceService } from "../audio-device-service";
import { iconFor, onDeviceIconsChanged, usesDeviceIcons } from "../device-icons";
import { fuzzifyInterface, isSameDevice } from "../device-match";
import { IS_DEMO, PLUGIN_UUID, switchesLeft, useSwitch } from "../edition";
import { findIconFile } from "../icon-registry";
import { iconStrip, SLIDE_FRAME_MS, SLIDE_MS, slideAfterTurn, slideOffset, STRIP_ICON_SIZE, type Slide } from "../icon-strip";
import { handlePropertyInspectorMessage, type PropertyInspectorMessage } from "../pi-bridge";
import { recolorPngToDataUri, shrinkPngDataUri } from "../png-recolor";
import type { AudioDeviceInfo, AudioDeviceRole, AudioSnapshot, DialSettings, VolumeState } from "../types";

const DEFAULT_VOLUME_STEP = 5;
// The property inspector's slider goes from 1 to 10%.
const MAX_VOLUME_STEP = 10;
// The icon and bar while muted, or without a device to show.
const DIMMED_OPACITY = 0.4;
// "Muted" is red, like the line the layout draws across the icon; a volume is white.
const MUTED_COLOR = "#ff3b30";
const VALUE_COLOR = "#ffffff";
// How long picking a device lasts without a turn or a tap before the dial goes back to the volume, switching nothing.
const SELECT_TIMEOUT_MS = 10_000;
// The touchscreen while picking a device, and the one for the volume, as in the manifest (all in shared/layouts/). The
// demo's volume screen has its own, with room at the top left for how many switches the dial has left.
const SELECT_LAYOUT = "layouts/select-device.json";
const VOLUME_LAYOUT = IS_DEMO ? "layouts/volume-demo.json" : "layouts/volume.json";

// While a device is being picked on the touchscreen: the one shown, the devices' icons as they're shown, the timer
// that gives up on it, and - after a turn, while the icons slide into place - the slide and the timer drawing it.
type Selection = {
	deviceId: string;
	icons: Map<string, string | undefined>;
	timer: ReturnType<typeof setTimeout>;
	slide?: Slide & { frames: ReturnType<typeof setInterval> };
};

function endSelection(selecting: Selection): void {
	clearTimeout(selecting.timer);
	if (selecting.slide) clearInterval(selecting.slide.frames);
}

type Dial = {
	action: DialAction<DialSettings>;
	settings: DialSettings;
	// The dial's icon as a data URI, made when its settings, its device or that device's icon change rather than on
	// every redraw.
	icon: string | undefined;
	// The device it follows right now; empty if Windows has none.
	deviceId: string;
	selecting?: Selection;
};

function dialDirection(settings: DialSettings): "input" | "output" {
	return settings.direction === "input" ? "input" : "output";
}

function followedDeviceId(settings: DialSettings, snapshot: AudioSnapshot | undefined): string {
	const dirSnap = snapshot?.[dialDirection(settings)];
	return (settings.role === "communication" ? dirSnap?.communicationsDeviceId : dirSnap?.defaultDeviceId) ?? "";
}

/** The roles a device picked on the dial is made the device for - both for "all", the default. */
function switchedRoles(settings: DialSettings): AudioDeviceRole[] {
	return settings.role === "default" || settings.role === "communication" ? [settings.role] : ["default", "communication"];
}

/** The devices the dial can switch to: its direction's connected ones, but those it ignores, by name. */
function selectableDevices(settings: DialSettings, snapshot: AudioSnapshot | undefined): AudioDeviceInfo[] {
	const ignored = Array.isArray(settings.ignoredDevices) ? settings.ignoredDevices : [];
	return Object.values(snapshot?.[dialDirection(settings)].devices ?? {})
		.filter((device) => device.state === "connected" && !ignored.some((other) => isSameDevice(other, device)))
		.sort((a, b) => fuzzifyInterface(a.displayName).localeCompare(fuzzifyInterface(b.displayName)));
}

function volumeStep(settings: DialSettings): number {
	return Math.min(MAX_VOLUME_STEP, Math.max(1, Math.round(Number(settings.volumeStep) || DEFAULT_VOLUME_STEP)));
}

/**
 * The dial's icon: its own, or - for the icon and the color it doesn't override - the ones picked for its device, once
 * they are. Recolored if a color's chosen; a speaker for outputs and a mic for inputs if no icon is picked.
 */
function dialIcon(settings: DialSettings, device: AudioDeviceInfo | undefined): string | undefined {
	const { icon, color } = iconFor(settings, device, { icon: settings.icon, color: settings.iconColor });
	const iconId = icon || (dialDirection(settings) === "input" ? "mic" : "speaker");
	const file = findIconFile(iconId);
	if (!file) return undefined;
	try {
		return recolorPngToDataUri(fs.readFileSync(file), color);
	} catch (error) {
		streamDeck.logger.error(`Failed to read icon file for "${iconId}"`, error);
		return undefined;
	}
}

/** The device's name as the title shows it - without the "2- " Windows puts in front of a renumbered device. */
function deviceName(device: AudioDeviceInfo, settings: DialSettings): string {
	const name = settings.nameFormat === "endpoint" ? device.endpointName : device.interfaceName;
	return fuzzifyInterface(name || device.displayName);
}

/** A device's name among those to pick from: as the title shows it, or its device name if another's looks the same. */
function selectionName(device: AudioDeviceInfo, devices: AudioDeviceInfo[], settings: DialSettings): string {
	const name = deviceName(device, settings);
	const shared = devices.some((other) => other.id !== device.id && deviceName(other, settings) === name);
	return shared ? fuzzifyInterface(device.interfaceName || device.displayName) : name;
}

/**
 * Turns the volume of the device Windows has as the default (or communications) device up and down, and mutes it -
 * the counterpart of the "com.morganscruggs.audioswitcherplus.volume" dial in AudioSwitcherStreamDeckPlugin.cpp. Its
 * touchscreen shows the device's name, its volume and a bar, laid out as Stream Deck's built-in "$B1" layout but with a
 * larger icon (shared/layouts/volume.json - in the demo, volume-demo.json, which also shows how many switches the dial
 * has left), which a red line crosses while the device is muted. Tapping the
 * touchscreen picks another device instead: turning goes through the devices, and tapping again (or pressing the dial)
 * switches to the one shown.
 */
@action({ UUID: `${PLUGIN_UUID}.volume` })
export class DeviceVolumeAction extends SingletonAction<DialSettings> {
	private dials = new Map<string, Dial>();
	// Each followed device's volume, as last read from Windows or set by a dial.
	private volumes = new Map<string, VolumeState>();
	// Bumped by every change a dial makes to a device, so a read that was asked for before it can't undo it.
	private revisions = new Map<string, number>();
	private unsubscribe: (() => void)[] = [];

	constructor() {
		super();
		// Redraws each dial showing its device's icon or color when one's picked in the property inspector.
		onDeviceIconsChanged(() => {
			for (const dial of this.dials.values()) {
				if (!usesDeviceIcons(dial.settings)) continue;
				this.updateIcon(dial);
				this.renderDial(dial);
			}
		});
	}

	override onWillAppear(ev: WillAppearEvent<DialSettings>): void {
		if (!ev.action.isDial()) return;
		if (this.dials.size === 0) {
			this.unsubscribe = [
				audioDeviceService.subscribe((snapshot) => this.follow(snapshot)),
				audioDeviceService.subscribeVolume((deviceId, state) => {
					this.volumes.set(deviceId, state);
					this.render(deviceId);
				})
			];
		}
		const settings = ev.payload.settings;
		this.dials.set(ev.action.id, { action: ev.action, settings, icon: dialIcon(settings, undefined), deviceId: "" });
		// Stream Deck keeps a layout it was given, even through a restart of the plugin mid-pick.
		ev.action.setFeedbackLayout(VOLUME_LAYOUT).catch((error) => streamDeck.logger.error("Failed to set the layout", error));
		audioDeviceService.acquire();
		this.follow(audioDeviceService.getSnapshot());
	}

	override onWillDisappear(ev: WillDisappearEvent<DialSettings>): void {
		const dial = this.dials.get(ev.action.id);
		if (!dial) return;
		if (dial.selecting) endSelection(dial.selecting);
		this.dials.delete(ev.action.id);
		audioDeviceService.release();
		if (this.dials.size !== 0) return;
		for (const unsubscribe of this.unsubscribe) unsubscribe();
		this.unsubscribe = [];
		this.volumes.clear();
	}

	override onDidReceiveSettings(ev: DidReceiveSettingsEvent<DialSettings>): void {
		const dial = this.dials.get(ev.action.id);
		if (!dial) return;
		dial.settings = ev.payload.settings;
		this.updateIcon(dial);
		this.stopSelecting(dial);
		this.follow(audioDeviceService.getSnapshot());
	}

	override async onDialRotate(ev: DialRotateEvent<DialSettings>): Promise<void> {
		const dial = this.dials.get(ev.action.id);
		if (dial?.selecting) {
			this.moveSelection(dial, ev.payload.ticks);
			return;
		}
		const state = dial && this.volumes.get(dial.deviceId);
		if (!dial || !state) {
			await ev.action.showAlert().catch(() => undefined);
			return;
		}
		// In whole steps from the volume Windows shows (a percentage), and - like Windows' own volume keys - unmuting.
		const percent = Math.min(100, Math.max(0, Math.round(state.volume * 100) + ev.payload.ticks * volumeStep(dial.settings)));
		await this.setVolume(dial.deviceId, { volume: percent / 100, muted: false });
	}

	override async onDialDown(ev: DialDownEvent<DialSettings>): Promise<void> {
		const dial = this.dials.get(ev.action.id);
		if (dial?.selecting) await this.switchToSelected(dial);
		else await this.toggleMute(ev.action);
	}

	override async onTouchTap(ev: TouchTapEvent<DialSettings>): Promise<void> {
		const dial = this.dials.get(ev.action.id);
		if (!dial) return;
		if (dial.selecting) await this.switchToSelected(dial);
		else await this.startSelecting(dial);
	}

	override async onSendToPlugin(ev: SendToPluginEvent<any, DialSettings>): Promise<void> {
		await handlePropertyInspectorMessage(ev.payload as PropertyInspectorMessage | undefined).catch((error) => streamDeck.logger.error("Failed to handle PI message", error));
	}

	private async toggleMute(action: DialAction<DialSettings>): Promise<void> {
		const dial = this.dials.get(action.id);
		const state = dial && this.volumes.get(dial.deviceId);
		if (!dial || !state) {
			await action.showAlert().catch(() => undefined);
			return;
		}
		await this.setVolume(dial.deviceId, { volume: state.volume, muted: !state.muted });
	}

	/** Starts picking a device on the touchscreen, from the one the dial follows now. */
	private async startSelecting(dial: Dial): Promise<void> {
		const devices = selectableDevices(dial.settings, audioDeviceService.getSnapshot());
		// The demo's dial only switches devices so many times, as its keys do.
		if (devices.length === 0 || switchesLeft(dial.settings) === 0) {
			await dial.action.showAlert().catch(() => undefined);
			return;
		}
		this.select(dial, devices.find((device) => device.id === dial.deviceId) ?? devices[0]);
	}

	/** Goes through the devices to pick from, round and round, a device per tick. */
	private moveSelection(dial: Dial, ticks: number): void {
		const devices = selectableDevices(dial.settings, audioDeviceService.getSnapshot());
		if (devices.length === 0) {
			this.stopSelecting(dial);
			return;
		}
		const index = Math.max(0, devices.findIndex((device) => device.id === dial.selecting?.deviceId));
		// The icons slide round to it, unless it's the only one.
		this.select(dial, devices[(((index + ticks) % devices.length) + devices.length) % devices.length], devices.length > 1 ? ticks : 0);
	}

	/**
	 * Shows `device` as the one to switch to, after a turn of `ticks` sliding the icons round to it, and giving up after
	 * a while without a turn or a tap.
	 */
	private select(dial: Dial, device: AudioDeviceInfo, ticks = 0): void {
		const previous = dial.selecting;
		if (previous) clearTimeout(previous.timer);
		else this.setLayout(dial, SELECT_LAYOUT);
		const selecting: Selection = {
			deviceId: device.id,
			icons: previous?.icons ?? new Map(),
			timer: setTimeout(() => this.stopSelecting(dial), SELECT_TIMEOUT_MS),
			slide: previous?.slide
		};
		if (ticks) {
			// From wherever a slide still going has got to, with the timer it's drawn by.
			const slide = slideAfterTurn(selecting.slide, ticks, Date.now());
			selecting.slide = { ...slide, frames: selecting.slide?.frames ?? setInterval(() => this.drawSlide(dial), SLIDE_FRAME_MS) };
		}
		dial.selecting = selecting;
		this.renderDial(dial);
	}

	/** Draws the next frame of the icons sliding into place, the last once they're there. */
	private drawSlide(dial: Dial): void {
		const slide = dial.selecting?.slide;
		if (!dial.selecting || !slide) return;
		if (Date.now() - slide.start >= SLIDE_MS) {
			clearInterval(slide.frames);
			dial.selecting.slide = undefined;
		}
		this.renderDial(dial);
	}

	private stopSelecting(dial: Dial): void {
		if (!dial.selecting) return;
		endSelection(dial.selecting);
		dial.selecting = undefined;
		this.setLayout(dial, VOLUME_LAYOUT);
		this.renderDial(dial);
	}

	private setLayout(dial: Dial, layout: string): void {
		dial.action.setFeedbackLayout(layout).catch((error) => streamDeck.logger.error("Failed to set the layout", error));
	}

	/**
	 * Makes the device being picked the device for the dial's role (or both), unless it already is, and goes back to
	 * the volume - which then follows it, as for a key's switch.
	 */
	private async switchToSelected(dial: Dial): Promise<void> {
		const deviceId = dial.selecting?.deviceId;
		this.stopSelecting(dial);
		const dirSnap = audioDeviceService.getSnapshot()?.[dialDirection(dial.settings)];
		if (!deviceId || !dirSnap || dirSnap.devices[deviceId]?.state !== "connected") {
			await dial.action.showAlert().catch(() => undefined);
			return;
		}
		const roles = switchedRoles(dial.settings);
		const current = { default: dirSnap.defaultDeviceId, communication: dirSnap.communicationsDeviceId };
		if (roles.every((role) => current[role] === deviceId)) return;
		if (!useSwitch(dial.action, dial.settings)) {
			await dial.action.showAlert().catch(() => undefined);
			return;
		}
		await audioDeviceService.setDefaultDevices(roles, [deviceId]);
	}

	/** Shows the new volume on every dial following the device straight away, then sets it. */
	private async setVolume(deviceId: string, state: VolumeState): Promise<void> {
		this.revisions.set(deviceId, (this.revisions.get(deviceId) ?? 0) + 1);
		this.volumes.set(deviceId, state);
		this.render(deviceId);
		await audioDeviceService.setVolume(deviceId, state);
	}

	/**
	 * Points each dial at the device Windows now has for its direction and role, and watches those devices' volume -
	 * after every refresh, as a device may have been switched, unplugged or plugged back in, or the bridge restarted.
	 */
	private follow(snapshot: AudioSnapshot | undefined): void {
		for (const dial of this.dials.values()) {
			const deviceId = followedDeviceId(dial.settings, snapshot);
			if (deviceId === dial.deviceId) continue;
			dial.deviceId = deviceId;
			// It can show its device's icon.
			this.updateIcon(dial);
		}
		this.renderAll();
		if (!snapshot || this.dials.size === 0) return;

		const deviceIds = [...new Set(Array.from(this.dials.values(), (dial) => dial.deviceId).filter(Boolean))];
		const asked = new Map(deviceIds.map((id) => [id, this.revisions.get(id) ?? 0]));
		audioDeviceService
			.watchVolumes(deviceIds)
			.then((states) => {
				for (const deviceId of deviceIds) {
					if ((this.revisions.get(deviceId) ?? 0) !== asked.get(deviceId)) continue;
					const state = states[deviceId];
					if (state) this.volumes.set(deviceId, state);
					else this.volumes.delete(deviceId);
				}
				this.renderAll();
			})
			.catch((error) => streamDeck.logger.error("Failed to read the dials' volume", error));
	}

	private updateIcon(dial: Dial): void {
		dial.icon = dialIcon(dial.settings, this.device(dial));
	}

	private device(dial: Dial): AudioDeviceInfo | undefined {
		return audioDeviceService.getSnapshot()?.[dialDirection(dial.settings)].devices[dial.deviceId];
	}

	private renderAll(): void {
		for (const dial of this.dials.values()) this.renderDial(dial);
	}

	private render(deviceId: string): void {
		for (const dial of this.dials.values()) {
			if (dial.deviceId === deviceId) this.renderDial(dial);
		}
	}

	private renderDial(dial: Dial): void {
		if (dial.selecting) {
			this.renderSelection(dial, dial.selecting);
			return;
		}
		const device = this.device(dial);
		const state = device && this.volumes.get(dial.deviceId);
		const percent = state ? Math.round(state.volume * 100) : 0;
		const muted = !!state?.muted;
		const opacity = state && !muted ? 1 : DIMMED_OPACITY;
		dial.action
			.setFeedback({
				title: device ? deviceName(device, dial.settings) : "No device",
				icon: dial.icon ? { value: dial.icon, opacity } : { opacity },
				muted: { enabled: muted },
				value: { value: !state ? "" : muted ? "Muted" : `${percent}%`, color: muted ? MUTED_COLOR : VALUE_COLOR },
				indicator: { value: percent, opacity },
				// The demo's switches left, in red at the top left, as while picking a device.
				...(IS_DEMO && { count: `${switchesLeft(dial.settings)}` })
			})
			.catch((error) => streamDeck.logger.error("Failed to set feedback", error));
	}

	/**
	 * While picking a device, in its own layout (shared/layouts/select-device.json): its name across the top and its
	 * icon in the middle, as large as on the volume screen, between the icons of the devices a turn either way would
	 * show, all drawn as one image so they can slide into place after a turn (see icon-strip.ts) - and, in the demo,
	 * how many switches the dial has left, in red at the top left.
	 */
	private renderSelection(dial: Dial, selecting: Selection): void {
		const devices = selectableDevices(dial.settings, audioDeviceService.getSnapshot());
		const index = devices.findIndex((device) => device.id === selecting.deviceId);
		const device = devices[index];
		const strip = device && iconStrip((at) => this.selectionIcon(dial, selecting, devices[at]), devices.length, index, slideOffset(selecting.slide, Date.now()));
		dial.action
			.setFeedback({
				title: device ? selectionName(device, devices, dial.settings) : "No device",
				icons: strip ? { value: strip, enabled: true } : { enabled: false },
				count: IS_DEMO ? `${switchesLeft(dial.settings)}` : ""
			})
			.catch((error) => streamDeck.logger.error("Failed to set feedback", error));
	}

	/**
	 * A device's icon while picking: the one picked for the device, even if the dial has its own (its own is for
	 * whichever it follows, and would make every device look alike), or its own until one is - made only as large as
	 * it's shown.
	 */
	private selectionIcon(dial: Dial, selecting: Selection, device: AudioDeviceInfo): string | undefined {
		if (!selecting.icons.has(device.id)) {
			const icon = dialIcon({ ...dial.settings, overrideDeviceIcons: false, overrideDeviceColors: false }, device);
			selecting.icons.set(device.id, icon && shrinkPngDataUri(icon, STRIP_ICON_SIZE));
		}
		return selecting.icons.get(device.id);
	}
}
