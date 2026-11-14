import streamDeck, {
	action,
	DidReceiveSettingsEvent,
	KeyUpEvent,
	SendToPluginEvent,
	SingletonAction,
	WillAppearEvent,
	WillDisappearEvent
} from "@elgato/streamdeck";
import { applyIcons } from "../apply-icon";
import { audioDeviceService } from "../audio-device-service";
import { onDeviceIconsChanged, usesDeviceIcons } from "../device-icons";
import { IS_DEMO, PLUGIN_UUID } from "../edition";
import { handlePropertyInspectorMessage } from "../pi-bridge";
import { backfillDeviceInfo, forgetState, performKeyPress, updateState } from "../state-sync";
import type { ButtonSettings } from "../types";

/**
 * Toggles between two configured audio devices - ported from the
 * "com.morganscruggs.audioswitcherplus.toggle" action in AudioSwitcherStreamDeckPlugin.cpp.
 */
@action({ UUID: `${PLUGIN_UUID}.toggle` })
export class ToggleDeviceAction extends SingletonAction<ButtonSettings> {
	private unsubscribe = new Map<string, () => void>();
	// Latest settings per visible action - the poll listener reads from here so it picks up changes made
	// in the property inspector, rather than the settings captured when the action first appeared.
	private settings = new Map<string, ButtonSettings>();

	constructor() {
		super();
		// Redraws each key showing its devices' icons or colors when one's picked in the property inspector.
		onDeviceIconsChanged(() => {
			for (const action of this.actions) {
				const settings = this.settings.get(action.id);
				if (action.isKey() && settings && usesDeviceIcons(settings)) applyIcons(action, "toggle", settings);
			}
		});
	}

	override async onWillAppear(ev: WillAppearEvent<ButtonSettings>): Promise<void> {
		if (!ev.action.isKey()) return;
		const action = ev.action;
		const settings = ev.payload.settings;
		this.settings.set(action.id, settings);

		audioDeviceService.acquire();
		this.unsubscribe.set(
			action.id,
			audioDeviceService.subscribe((snapshot) => updateState(action, "toggle", this.settings.get(action.id) ?? settings, snapshot, true))
		);

		applyIcons(action, "toggle", settings);
		updateState(action, "toggle", settings, audioDeviceService.getSnapshot());
		await backfillDeviceInfo(action, "toggle", settings, audioDeviceService.getSnapshot());
	}

	override onWillDisappear(ev: WillDisappearEvent<ButtonSettings>): void {
		const unsubscribe = this.unsubscribe.get(ev.action.id);
		if (!unsubscribe) return;
		unsubscribe();
		audioDeviceService.release();
		this.unsubscribe.delete(ev.action.id);
		this.settings.delete(ev.action.id);
		forgetState(ev.action.id);
	}

	override onDidReceiveSettings(ev: DidReceiveSettingsEvent<ButtonSettings>): void {
		if (!ev.action.isKey()) return;
		const settings = ev.payload.settings;
		this.settings.set(ev.action.id, settings);
		applyIcons(ev.action, "toggle", settings);
		updateState(ev.action, "toggle", settings, audioDeviceService.getSnapshot());
	}

	override async onKeyUp(ev: KeyUpEvent<ButtonSettings>): Promise<void> {
		const settings = ev.payload.settings;
		await performKeyPress(ev.action, "toggle", settings, ev.payload.state);
		// The demo counts each key's switches in its settings (see useSwitch); redraw its counter.
		if (IS_DEMO) {
			this.settings.set(ev.action.id, settings);
			applyIcons(ev.action, "toggle", settings);
		}
	}

	override async onSendToPlugin(ev: SendToPluginEvent<any, ButtonSettings>): Promise<void> {
		const payload = ev.payload as { event?: string } | undefined;
		await handlePropertyInspectorMessage(payload?.event).catch((error) => streamDeck.logger.error("Failed to handle PI message", error));
	}
}
