import qs.DCommon.Settings
import qs.Services

// A setting with choices in a drop-down list.
SettingsDropdownRow {
    currentValue: AppSettings.values[settingKey]
    onValueChanged: value => AppSettings.set(settingKey, value)
}
