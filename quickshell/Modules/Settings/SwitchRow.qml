import qs.DCommon.Settings
import qs.Services

// A setting that is on or off.
SettingsToggleRow {
    checked: AppSettings.values[settingKey]
    onToggled: checked => AppSettings.set(settingKey, checked)
}
