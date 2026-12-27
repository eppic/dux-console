import qs.DCommon.Settings
import qs.Services

// A number in a small range.
SettingsSliderRow {
    value: AppSettings.values[settingKey]
    // The file may hold what the slider cannot show, like 12.5 or a value past its end.
    valueLabel: value === currentValue ? "" : `${value}${unit}`
    onSliderValueChanged: newValue => AppSettings.set(settingKey, newValue)
}
