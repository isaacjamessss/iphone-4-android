#!/system/bin/sh
# KitKat RAM boot: /data is fresh every boot, so re-apply our defaults once the framework is up.
settings put global device_provisioned 1          # Home button needs these (normally set by SdkSetup)
settings put secure user_setup_complete 1
settings put global window_animation_scale 0.5    # software rendering: halve animation work
settings put global transition_animation_scale 0.5
settings put global animator_duration_scale 0.5
