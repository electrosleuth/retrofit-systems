// User-facing text for device settings, keyed by settings key. Settings without an entry fall
// back to the name reported by the device.

export const SETTING_DESCRIPTIONS: Record<string, string> = {
    "med.uisnden": "Play notification sounds when Bluetooth connection or audio source changes",
    "dis.bl.pwm": "Set the brightness of Display+",
    "dis.uimode": "This sets the Display+ interface style. Choose Rich to enable track info scrolling, or Minimal for a simpler interface without scrolling.",
    "hfp.disable": "If a microphone is not installed, select this option so your phone doesn't try to use the host for phone calls. This also disables voice assistant features.",
    "med.scrub2seek": "Select this option to use the left and right directions on the 4-way pad as previous and next track rather than rewind and fast forward.",
    "aud.lnspksw": "Set whether you are using the speaker outputs or line outputs from Amp+.",
    "aud.fader": "Set the front to back audio distribution.",
    "aud.balance": "Set the left to right audio distribution.",
    "aud.sub.lvl": "Set the subwoofer line output level in dB.",
    "aud.sub.phinv": "Invert the phase of the subwoofer output.",
    "aud.xov.freq": "Crossover frequency for subwoofer low-pass and main speaker high-pass.",
    "aud.xolp.en": "Enable a low-pass crossover filter at the subwoofer crossover frequency on the subwoofer output.",
    "aud.xohp.en": "Enable a high-pass crossover filter at the subwoofer crossover frequency on the main speaker outputs.",
    "tun.antmode": "Set whether the powered antenna should be raised whenever the host is powered on, or just when listening to a tuner band (AM/FM/WB)",
};

export const SETTING_DISPLAY_NAMES: Record<string, string> = {
    "aud.sub.lvl": "Subwoofer Level",
    "aud.sub.phinv": "Subwoofer Phase Invert",
    "aud.xov.freq": "Subwoofer Crossover Frequency",
    "aud.xolp.en": "Subwoofer Low Pass Enable",
    "aud.xohp.en": "Main Speaker High Pass Enable",
};
