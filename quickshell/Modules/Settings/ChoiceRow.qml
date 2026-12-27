import qs.DCommon.Settings
import qs.Services

// A setting with a few choices, side by side. `settingKey` is its name in settings.json.
SettingsButtonGroupRow {
    value: AppSettings.values[settingKey]
    onValueSelected: value => AppSettings.set(settingKey, value)
}
