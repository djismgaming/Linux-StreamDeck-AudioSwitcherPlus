// Converting settings saved by older versions of the plugin - loaded by index.html. Mirrors settings-migration.ts in
// the Node plugin and SettingsMigration.cpp in the exe.

// What the "Set Audio Device" and "Toggle Audio Device" actions saved, before they became the one "Switch Audio
// Device": Set one device ("primary") - in Both, an output with an input ("secondary") - with an icon lit in its On
// color; Toggle two ("primary", "secondary"), in Both each with an input of its own ("primaryInput",
// "secondaryInput"), and an icon and a color for each.
const LEGACY_KEYS = ['primary', 'primaryLabel', 'secondary', 'secondaryLabel', 'primaryInput', 'primaryInputLabel',
  'secondaryInput', 'secondaryInputLabel', 'icon', 'iconBrightColor', 'primaryIcon', 'secondaryIcon',
  'primaryIconColor', 'secondaryIconColor'];

// A Set key's settings (`savedBySet`) or a Toggle key's become a list of devices, in place - Set's one, Toggle's two
// - and what they were saved as is dropped. Mirrors migrateSettings() in settings-migration.ts and
// MigrateButtonSettings() in SettingsMigration.cpp.
function migrateKeySettings(settings, savedBySet) {
  const legacy = LEGACY_KEYS.filter(key => key in settings);
  if (!Array.isArray(settings.devices) && legacy.length) {
    // Set and Toggle keys are from before device icons, so a key that was given an icon or a color of its own keeps it.
    const picked = keys => keys.some(key => settings[key]);
    settings.overrideDeviceIcons = picked(savedBySet ? ['icon'] : ['primaryIcon', 'secondaryIcon']);
    settings.overrideDeviceColors = picked(savedBySet ? ['iconBrightColor'] : ['primaryIconColor', 'secondaryIconColor']);
    const both = settings.direction === 'both';
    const entry = (device, input, icon, color) => {
      const entry = { device: settings[device], label: settings[`${device}Label`], icon: settings[icon], color: settings[color] };
      if (both) Object.assign(entry, { input: settings[input], inputLabel: settings[`${input}Label`] });
      for (const key of Object.keys(entry)) if (entry[key] === undefined || entry[key] === '') delete entry[key];
      return entry;
    };
    settings.devices = savedBySet
      ? [entry('primary', 'secondary', 'icon', 'iconBrightColor')]
      : [entry('primary', 'primaryInput', 'primaryIcon', 'primaryIconColor'),
        entry('secondary', 'secondaryInput', 'secondaryIcon', 'secondaryIconColor')];
    // A Toggle key showing its own icons, but without one picked for its second device, showed the speaker - not the
    // headphones every other device falls back to.
    if (!savedBySet && settings.overrideDeviceIcons && !settings.devices[1].icon) settings.devices[1].icon = 'speaker';
  }
  for (const key of legacy) delete settings[key];
}
