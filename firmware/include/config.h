#ifndef T90B_CONFIG_H
#define T90B_CONFIG_H

/*
 * OpenT90B User Firmware Configuration
 *
 * Customize temperature presets and safety limits here before compiling.
 * All preset values are in degrees Celsius (°C) and must be <= T90B_PRESET_MAX_C.
 */

/* Hard upper temperature ceiling (°C) enforced by heater safety gates. */
#ifndef T90B_PRESET_MAX_C
#define T90B_PRESET_MAX_C 400U
#endif

/* Selectable temperature presets cycled with Button B in standby (heater-presets build). */
#ifndef T90B_HEAT_PRESETS_LIST
#define T90B_HEAT_PRESETS_LIST {50U, 100U, 200U, 300U, 350U, T90B_PRESET_MAX_C}
#endif

/* Initial preset selected on boot (must be present in T90B_HEAT_PRESETS_LIST). */
#ifndef T90B_PRESET_DEFAULT_C
#define T90B_PRESET_DEFAULT_C 100U
#endif

#endif /* T90B_CONFIG_H */
