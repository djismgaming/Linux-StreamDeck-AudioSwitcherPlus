import streamDeck, {
	action,
	DidReceiveSettingsEvent,
	KeyUpEvent,
	SendToPluginEvent,
	SingletonAction,
	WillAppearEvent,
	WillDisappearEvent
} from "@elgato/streamdeck";
import { forgetDrawn } from "../apply-icon";
import { audioDeviceService } from "../audio-device-service";
import { onDeviceIconsChanged } from "../device-icons";
import { migrateSettings } from "../settings-migration";
import { PLUGIN_UUID } from "../edition";
import { handlePropertyInspectorMessage, type PropertyInspectorMessage } from "../pi-bridge";
import { backfillDeviceInfo, forgetState, performKeyPress, updateState } from "../state-sync";
import type { ButtonSettings } from "../types";

/**
 * "Switch Audio Device": switches to one of a list of audio devices, the next after the active one on each press -
 * so with one it sets it, and with two it toggles between them. Ported from the device keys in
 * AudioSwitcherStreamDeckPlugin.cpp. It was once two actions, "Set Audio Device" and "Toggle Audio Device", whose keys
 * still run it under their own UUIDs (see SetDeviceAction) - their settings are converted as they're read (see
 * migrateSettings()).
 */
class DeviceKeyAction extends SingletonAction<ButtonSettings> {
	private unsubscribe = new Map<string, () => void>();
	// Latest settings per visible action - the poll listener reads from here so it picks up changes made
	// in the property inspector, rather than the settings captured when the action first appeared.
	private settings = new Map<string, ButtonSettings>();

	constructor(private readonly savedBySet: boolean) {
		super();
		// Redraws the keys when an icon or color is picked for a device in the property inspector, or a custom icon is
		// added, changed or removed - which a key showing icons of its own can use too. drawKey() only sends an image
		// that's changed.
		onDeviceIconsChanged(() => {
			for (const action of this.actions) {
				const settings = this.settings.get(action.id);
				if (action.isKey() && settings) updateState(action, settings, audioDeviceService.getSnapshot());
			}
		});
	}

	private read(settings: ButtonSettings): ButtonSettings {
		migrateSettings(settings, this.savedBySet);
		return settings;
	}

	override async onWillAppear(ev: WillAppearEvent<ButtonSettings>): Promise<void> {
		if (!ev.action.isKey()) return;
		const action = ev.action;
		const settings = this.read(ev.payload.settings);
		this.settings.set(action.id, settings);

		audioDeviceService.acquire();
		this.unsubscribe.set(
			action.id,
			audioDeviceService.subscribe((snapshot) => updateState(action, this.settings.get(action.id) ?? settings, snapshot))
		);

		updateState(action, settings, audioDeviceService.getSnapshot());
		await backfillDeviceInfo(action, settings, audioDeviceService.getSnapshot());
	}

	override onWillDisappear(ev: WillDisappearEvent<ButtonSettings>): void {
		const unsubscribe = this.unsubscribe.get(ev.action.id);
		if (!unsubscribe) return;
		unsubscribe();
		audioDeviceService.release();
		this.unsubscribe.delete(ev.action.id);
		this.settings.delete(ev.action.id);
		forgetState(ev.action.id);
		forgetDrawn(ev.action.id);
	}

	override onDidReceiveSettings(ev: DidReceiveSettingsEvent<ButtonSettings>): void {
		if (!ev.action.isKey()) return;
		const settings = this.read(ev.payload.settings);
		this.settings.set(ev.action.id, settings);
		updateState(ev.action, settings, audioDeviceService.getSnapshot());
	}

	override async onKeyUp(ev: KeyUpEvent<ButtonSettings>): Promise<void> {
		const settings = this.read(ev.payload.settings);
		// The demo counts each key's switches in its settings (see useSwitch), which the poll listener reads from here.
		this.settings.set(ev.action.id, settings);
		await performKeyPress(ev.action, settings);
	}

	override async onSendToPlugin(ev: SendToPluginEvent<any, ButtonSettings>): Promise<void> {
		await handlePropertyInspectorMessage(ev.payload as PropertyInspectorMessage | undefined).catch((error) => streamDeck.logger.error("Failed to handle PI message", error));
	}
}

/** The action as it's listed - under the UUID that was "Toggle Audio Device"'s, so its keys carry on. */
@action({ UUID: `${PLUGIN_UUID}.toggle` })
export class SwitchDeviceAction extends DeviceKeyAction {
	constructor() {
		super(false);
	}
}

/** "Set Audio Device"'s keys, which run on as "Switch Audio Device" - it's no longer listed (see the manifest). */
@action({ UUID: `${PLUGIN_UUID}.set` })
export class SetDeviceAction extends DeviceKeyAction {
	constructor() {
		super(true);
	}
}
