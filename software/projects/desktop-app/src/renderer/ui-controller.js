//
//  Created by Jay Coggin on 3/6/23.
//  Copyright © 2023 Jay Coggin. All rights reserved.
//

const _rs1 = window.rs1;

let _stereo_in_meter, _stereo_out_meter;
let _host_select = null;
let _num_eq_bands = 0;

_rs1.on_state_changed(update_view);

_rs1.on_diagnostics_finished(() => {
    select_tab("tab-content-utilities");
});

// Main-process failures that need the user's attention are already shown in a dialog.
function log_failure(action) {
    return error => console.error(`${action} failed:`, error);
}

function setting_changed(key, value) {
    _rs1.set_setting(key, value).catch(log_failure(`Setting ${key}`));
}

function notify_tab_selected(tab_id) {
    _rs1.select_tab(tab_id).catch(log_failure("Tab selection"));
}

function filter_pips(value, type) {
    return value % 4 == 0 ? 1 : -1;
}

function create_eq_band_control(band_idx, freq_obj, gain_obj) {

    const freq_init = freq_obj.value;
    const freq_min = freq_obj.min;
    const freq_max = freq_obj.max;
    const freq_step = freq_obj.step;

    const gain_init = gain_obj.value;
    const gain_min = gain_obj.min;
    const gain_max = gain_obj.max;
    const gain_step = gain_obj.step;

    const control = document.createElement("div");
    control.classList.add("eq-band");
  
    // Label
    const label_elem = document.createElement("div");
    label_elem.classList.add("eq-label");
    switch (band_idx) {
        case 0: label_elem.textContent = "Bass"; break;
        case 1: label_elem.textContent = "Low-Mid"; break;
        case 2: label_elem.textContent = "Mid"; break;
        case 3: label_elem.textContent = "High-Mid"; break;
        case 4: label_elem.textContent = "Treble"; break;
    }
    control.appendChild(label_elem);

    // frequency text box
    const freq_box = document.createElement("input");
    freq_box.type = "number";
    freq_box.step = freq_step;
    freq_box.min = freq_min;
    freq_box.max = freq_max;
    freq_box.value = freq_init;
    freq_box.classList.add("eq-freq-textbox");

    const freq_unit_label = document.createElement("span");
    freq_unit_label.className = "eq-unit-labels";
    freq_unit_label.innerText = "Hz";

    // Wrap the text box and label in a container for alignment
    const frequency_wrapper = document.createElement("div");
    frequency_wrapper.classList.add("eq-frequency-wrapper");
    frequency_wrapper.appendChild(freq_box);
    frequency_wrapper.appendChild(freq_unit_label);

    // Add the frequency wrapper to the EQ container
    control.appendChild(frequency_wrapper);
  
    // Slider container
    const slider_container = document.createElement("div");
    slider_container.classList.add("slider-container");
    control.appendChild(slider_container);

    // noUiSlider instance
    noUiSlider.create(slider_container, {
        start: gain_init,
        orientation: "vertical",
        range: {
            min: gain_min,
            max: gain_max,
        },
        step: gain_step,
        direction: "rtl",
        tooltips: false,
        connect: [false, false],
        // Show a scale with the slider every 3 dB
        pips: {
            mode: 'steps',
            density: 1,
            filter: filter_pips,
        }
    });
  
    // Gain text box
    const gain_box = document.createElement("input");
    gain_box.type = "number";
    gain_box.step = gain_step;
    gain_box.min = gain_min;
    gain_box.max = gain_max;
    gain_box.value = gain_init.toFixed(1);
    gain_box.classList.add("eq-gain-textbox");
    // control.appendChild(gainBox);

    const gain_unit_label = document.createElement("span");
    gain_unit_label.className = "eq-unit-labels";
    gain_unit_label.innerText = "dB";

    // Wrap the text box and label in a container for alignment
    const gain_wrapper = document.createElement("div");
    gain_wrapper.classList.add("eq-frequency-wrapper");
    gain_wrapper.appendChild(gain_box);
    gain_wrapper.appendChild(gain_unit_label);

    // Add the frequency wrapper to the EQ container
    control.appendChild(gain_wrapper);
  
    // "slide" fires only for user movement (not on creation); "set" covers release and values
    // typed into the box. Main coalesces and throttles writes, so sending on every event is safe.
    slider_container.noUiSlider.on("update", (values) => {
        gain_box.value = parseFloat(values[0]).toFixed(1);
    });
    const send_gain = (values) => setting_changed(`aud.eq.${band_idx}.gain`, parseFloat(values[0]));
    slider_container.noUiSlider.on("slide", send_gain);
    slider_container.noUiSlider.on("set", send_gain);
  
    gain_box.addEventListener("change", () => {
        // The slider's "set" handler sends the new value to the device.
        slider_container.noUiSlider.set(parseFloat(gain_box.value).toFixed(1));
    });
    gain_box.addEventListener("keydown", (event) => {
        if (event.key === "Enter") {
            freq_box.blur();
        }
    });

    freq_box.addEventListener("change", () => {
        console.log("Freq box changed: " + parseFloat(freq_box.value));
        setting_changed(`aud.eq.${band_idx}.freq`, parseFloat(freq_box.value));
    });
    freq_box.addEventListener("keydown", (event) => {
        if (event.key === "Enter") {
            freq_box.blur();
        }
    });
  
    return control;
}

function create_audio_vu_meters() {
    const container = document.getElementById('audio-level-meters');
    _stereo_in_meter = new StereoMeter(container, 'assets/vu-meter-bg.png', 'Audio In');
    _stereo_out_meter = new StereoMeter(container, 'assets/vu-meter-bg.png', 'Audio Out');
}

function filter_pips_1(value, type) {
    return value % 1 == 0 ? 1 : -1;
}
function filter_pips_2(value, type) {
    return value % 2 == 0 ? 1 : -1;
}
function filter_pips_10(value, type) {
    return value % 10 == 0 ? 1 : -1;
}
function filter_pips_50(value, type) {
    return value % 50 == 0 ? 1 : -1;
}
function filter_pips_1000(value, type) {
    return value % 1000 == 0 ? 1 : -1;
}

function select_utility_ui_tab(tab_id) {
    // Hide all tab contents
    const contents = document.querySelectorAll(".tab-content");
    contents.forEach(content => content.style.display = "none");
    
    // show utility UI tab page
    document.getElementById(tab_id).style.display = "block";

    // disable the other tab-buttons
    const buttons = document.querySelectorAll(".tab-button");
    buttons.forEach(button => {
        button.disabled = true;
    });
}

function reset_tab_section() {
    // Hide all tab contents
    const contents = document.querySelectorAll(".tab-content");
    contents.forEach(content => content.style.display = "none");

    const buttons = document.querySelectorAll(".tab-button");
    buttons.forEach(button => {
        button.disabled = false;
    });

    // show the tab for the active button
    const active_button = document.querySelector(".tab-button.active");
    const tab_id = active_button.getAttribute("data-tab");
    document.getElementById(tab_id).style.display = "block";
}

function select_tab(tab_id) {
    const buttons = document.querySelectorAll(".tab-button");
    const contents = document.querySelectorAll(".tab-content");

    // Remove active class from all buttons
    buttons.forEach(btn => {
        btn.classList.remove("active");
        btn.disabled = false;
    });

    // iterate over each button and find the one with a "data-tab" attribute that matches the tabId
    buttons.forEach(button => {
        if (button.getAttribute("data-tab") == tab_id) {
            button.classList.add("active");
        }
    });

    // Hide all tab contents
    contents.forEach(content => content.style.display = "none");
    
    // Show the corresponding tab content
    document.getElementById(tab_id).style.display = "block";
}

function get_vu_bar_height_for_level(level_d_b) {

    // the bar is split into 2 sections, each exactly 50% of the height
    // The top half maps linearly from -24 dB to 0 dB. The bottom half maps linearly from -64 dB to -24 dB.
    // Return the height percentage (0 to 1) of the bar for a given dB level given this piecewise function
    const midpoint_d_b = -24;
    if (level_d_b >= midpoint_d_b) {
        // top half
        const top_half_pct = (level_d_b + 24) / 24;
        return Math.min(1, 0.5 + (top_half_pct * 0.5));
    } else {
        // bottom half
        const bottom_half_pct = (level_d_b + 64) / 40;
        return Math.max(0, bottom_half_pct * 0.5);
    }

}

function update_vu(meter, left_d_b, right_d_b) {

    // absolute value of the minimum dB level
    const left_level = get_vu_bar_height_for_level(left_d_b);// Math.max(0, Math.min(1, (left_dB + meter_abs_min_dB) / meter_abs_min_dB));
    const right_level = get_vu_bar_height_for_level(right_d_b);//Math.max(0, Math.min(1, (right_dB + meter_abs_min_dB) / meter_abs_min_dB));

    meter.update_levels(left_level, right_level);

    // console.log("Left VU: " + leftLevel.toFixed(2) + ", Right VU: " + rightLevel.toFixed(2));
    // document.getElementById('leftBar').style.transform = `scaleY(${leftLevel})`;
    // document.getElementById('rightBar').style.transform = `scaleY(${rightLevel})`;
}

// called when the page is loaded
function init_page() {

    // setup button handlers

    // main OTA buttons
    document.getElementById("load-firmware-button").addEventListener('click', () => {
        select_utility_ui_tab("util-main-ota-container");
    });
    document.getElementById("select-main-fw-file-button").addEventListener('click', () => {
        _rs1.install_firmware().catch(log_failure("Firmware update"));
    });
    document.getElementById("main-ota-back-button").addEventListener('click', () => {
        select_tab("tab-content-utilities");
    });

    // Host selection buttons
    document.getElementById("change-host-button").addEventListener('click', () => {
        select_utility_ui_tab("util-host-change-container");
    });
    document.getElementById("commit-host-change-button").addEventListener('click', () => {
        _rs1.set_host(document.getElementById("host-select").selectedIndex).catch(log_failure("Host change"));
    });
    document.getElementById("host-change-back-button").addEventListener('click', () => {
        select_tab("tab-content-utilities");
    });

    // diagnostics buttons
    document.getElementById("collect-diags-button").addEventListener('click', () => {
        _rs1.collect_diagnostics().catch(log_failure("Diagnostics collection"));
        select_utility_ui_tab("util-diags-container");
    });
    document.getElementById("diags-back-button").addEventListener('click', () => {
        select_tab("tab-content-utilities");
        _rs1.cancel_diagnostics().catch(log_failure("Diagnostics cancel"));
    });
    document.getElementById("proceed-collect-diag-btn").addEventListener('click', () => {

        const customer_data = {
            name: document.getElementById("customer-name").value,
            email: document.getElementById("customer-email").value,
            notes: document.getElementById("customer-notes").value,
        }
        _rs1.submit_customer_info(customer_data).catch(log_failure("Diagnostics customer info"));
    });

    // Clear the host dropdown at start.
    _host_select = document.getElementById("host-select");
    _host_select.innerHTML = "";

    // factory reset buttons
    document.getElementById("factory-reset-button").addEventListener('click', () => {
        _rs1.factory_reset().catch(log_failure("Factory reset"));
        select_utility_ui_tab("util-fact-reset-container");
    });
    document.getElementById("fact-reset-back-button").addEventListener('click', () => {
        select_tab("tab-content-utilities");
    });

    const buttons = document.querySelectorAll(".tab-button");
    const contents = document.querySelectorAll(".tab-content");
    buttons.forEach(button => {
        button.addEventListener("click", () => {
            // Remove active class from all buttons
            buttons.forEach(btn => btn.classList.remove("active"));
            
            // Hide all tab contents
            contents.forEach(content => content.style.display = "none");
            
            // Activate the clicked button
            button.classList.add("active");
            
            // Show the corresponding tab content
            const tab_id = button.getAttribute("data-tab");
            notify_tab_selected(tab_id);
            document.getElementById(tab_id).style.display = "block";
        });
    });

    select_tab("tab-content-settings");
    notify_tab_selected("tab-content-settings");
    _rs1.get_state().then(update_view).catch(log_failure("Initial state load"));
}

document.addEventListener('DOMContentLoaded', init_page);

// function that returns a full description sentence for a given setting key
function get_setting_description(key) {
    const desc = {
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
        "aud.xov.freq": "Crossover frequency for subwoofer low-ass and main speaker high-pass.",
        "aud.xolp.en": "Enable a low-pass crossover filter at the subwoofer crossover frequency on the subwoofer output.",
        "aud.xohp.en": "Enable a high-pass crossover filter at the subwoofer crossover frequency on the main speaker outputs.",
        "tun.antmode": "Set whether the powered antenna should be raised whenever the host is powered on, or just when listening to a tuner band (AM/FM/WB)"
    };

    // if the key doesn't exist, return an empty string
    return desc[key] || "";
}

function update_view(state)
{
    if (state.connection_state != "connected") {
        document.getElementById("settings-table").hidden = true;
        document.getElementById("audio-settings-table").hidden = true;
        reset_tab_section();
    }

    if (state.connection_state == "adapter-off") {
        document.getElementById("status-label").innerHTML = "Bluetooth is off or unavailable";
    } else if (state.connection_state == "scanning") {
        document.getElementById("status-label").innerHTML = "Searching for device...";
    } else if (state.connection_state == "connecting") {
        document.getElementById("status-label").innerHTML = "Connecting...";
    } else if (state.connection_state == "initializing") {
        document.getElementById("status-label").innerHTML = "Initializing...";
    } else if (state.connection_state == "connected") {
        document.getElementById("status-label").innerHTML = "Connected";
    }

    document.getElementById("host-field").innerHTML = "-";
    document.getElementById("product-field").innerHTML = "-";
    document.getElementById("serial-field").innerHTML = "-";
    document.getElementById("version-field").innerHTML = "-";
    document.getElementById("rcu-fw-version-field").innerHTML = "-";

    document.getElementById("load-firmware-button").disabled = true;
    document.getElementById("change-host-button").disabled = true;
    document.getElementById("factory-reset-button").disabled = true;
    document.getElementById("collect-diags-button").disabled = true;

    if (state.device_info) {
        document.getElementById("product-field").innerHTML = state.device_info["model"];
        document.getElementById("version-field").innerHTML = state.device_info["fwversion"];
        document.getElementById("serial-field").innerHTML = state.device_info["serial"];
        if (state.device_info["rcuFwVer"]) {
            document.getElementById("rcu-fw-version-field").innerHTML = state.device_info["rcuFwVer"];
            document.getElementById("change-host-row").hidden = false;
            
        } else {
            document.getElementById("rcu-fw-version-field").innerHTML = "N/A";
            document.getElementById("change-host-row").hidden = true;
        }
        // Fill in the host field if it exists in the deviceInfo object.
        if (state.device_info["hostName"]) {
            document.getElementById("host-field").innerHTML = state.device_info["hostName"];
        }
        document.getElementById("load-firmware-button").disabled = false;
        document.getElementById("change-host-button").disabled = false;
        document.getElementById("factory-reset-button").disabled = false;
        if (state.device_info["crashTot"] > 0) {
            document.getElementById("collect-diags-button").disabled = false;
        }
    } else {
        document.getElementById("product-field").innerHTML = "-";
        document.getElementById("host-field").innerHTML = "-";
        document.getElementById("version-field").innerHTML = "-";
        document.getElementById("rcu-fw-version-field").innerHTML = "-";
        document.getElementById("serial-field").innerHTML = "-";
        document.getElementById("load-firmware-button").disabled = true;
        document.getElementById("change-host-button").disabled = true;
        document.getElementById("factory-reset-button").disabled = true;
        document.getElementById("collect-diags-button").disabled = true;
    }

    // main ESP32 OTA
    if (state.ota_state != "idle") {
        if (state.ota_state == "preparing") {
            document.getElementById("main-ota-progress-bar").value = 0;
            document.getElementById("main-ota-status-label").innerHTML = "Preparing Bluetooth firmware install...";
        } else if (state.ota_state == "updating") {
            document.getElementById("main-ota-progress-bar").value = state.ota_pct_complete;
            document.getElementById("main-ota-status-label").innerHTML = "Updating Bluetooth firmware: " + state.ota_pct_complete.toFixed(1) + " %";
        } else if (state.ota_state == "rebooting") {
            document.getElementById("main-ota-status-label").innerHTML = "Rebooting...";
        } else if (state.ota_state == "complete") {
            document.getElementById("main-ota-status-label").innerHTML = "Complete!";
        }
    }

    // RCU OTA
    if (state.rcu_ota_state != "idle" && state.rcu_ota_state != "done") {
        if (state.rcu_ota_state == "download") {
            document.getElementById("main-ota-progress-bar").value = state.ota_pct_complete;
            document.getElementById("main-ota-status-label").innerHTML = "Sending RCU firmware: " + state.ota_pct_complete.toFixed(1) + " %";
        } else if (state.rcu_ota_state == "installStart" || state.rcu_ota_state == "bootloader") {
            document.getElementById("main-ota-progress-bar").value = 0;
            document.getElementById("main-ota-status-label").innerHTML = "Starting RCU firmware install...";
        } else if (state.rcu_ota_state == "installWriting") {
            document.getElementById("main-ota-progress-bar").value = state.ota_pct_complete;
            document.getElementById("main-ota-status-label").innerHTML = "Writing RCU firmware: " + state.ota_pct_complete.toFixed(1) + " %";
        } else if (state.rcu_ota_state == "finalizing") {
            document.getElementById("main-ota-progress-bar").value = 100;
            document.getElementById("main-ota-status-label").innerHTML = "Verifying RCU firmware...";
        }
    }

    const some_ota_active = state.ota_state != "idle" || state.rcu_ota_state != "idle" || state.rcu_ota_state == "done";
    document.getElementById("main-ota-progress-bar").hidden = !some_ota_active;
    document.getElementById("main-ota-back-button").disabled = some_ota_active;
    document.getElementById("select-main-fw-file-button").disabled = some_ota_active;
    document.getElementById("main-ota-status-label").hidden = !some_ota_active;

    const host_dropdown = document.getElementById("host-select");

    if (state.supported_hosts) {
        if (host_dropdown.innerHTML == "") {
            state.supported_hosts.forEach(host => {
                const option = document.createElement("option");
                option.text = host[1];
                host_dropdown.add(option);
            });

            const current_host_id = state.device_info ? state.device_info["hostId"] : 0;

            for (let i = 0; i < state.supported_hosts.length; i++) {
                if (state.supported_hosts[i][0] == current_host_id) {
                    host_dropdown.selectedIndex = i;
                    break;
                }
            }
        }
    } else {
        host_dropdown.innerHTML = "";
    }

    document.getElementById("host-change-back-button").disabled = state.rcu_ota_state != "idle";
    if (state.host_change_state == "idle") {
        document.getElementById("host-change-status-label").hidden = true;
        document.getElementById("commit-host-change-button").disabled = false;
        document.getElementById("host-change-back-button").disabled = false;
    } else if (state.host_change_state == "changing") {
        document.getElementById("host-change-status-label").innerHTML = "Updating host...";
        document.getElementById("host-change-status-label").hidden = false;
        document.getElementById("commit-host-change-button").disabled = true;
        document.getElementById("host-change-back-button").disabled = true;
    } else if (state.host_change_state == "done") {
        document.getElementById("host-change-status-label").innerHTML = "Host updated! Rebooting shortly...";
        document.getElementById("host-change-status-label").hidden = false;
        document.getElementById("commit-host-change-button").disabled = true;
        document.getElementById("host-change-back-button").disabled = false;
    }

    if (state.diag_state != "idle") {
        document.getElementById("diags-progress-bar").value = state.diag_pct_complete;

        if (state.diag_state == "summary") {
            document.getElementById("diags-status-label").innerHTML = "Getting crash info...";
        } else if (state.diag_state == "collecting") {
            document.getElementById("diags-status-label").innerHTML = state.diag_state_desc;
        } else if (state.diag_state == "customerInfo") {
            document.getElementById("diags-status-label").innerHTML = "Diagnostics collected";
            document.getElementById("diag-save-status-label").innerHTML = "";
            set_customer_info_input_hidden(false);
        } else if (state.diag_state == "compressing") {
            set_customer_info_input_hidden(true);
            document.getElementById("diag-save-status-label").innerHTML = "Compressing...";
            document.getElementById("diag-save-status-label").hidden = false;
        } else if (state.diag_state == "saving") {
            document.getElementById("diag-save-status-label").innerHTML = "Saving...";
        } else if (state.diag_state == "complete") {
            document.getElementById("diag-save-status-label").innerHTML = "Diagnostics saved!";
        }
    } else {
        set_customer_info_input_hidden(true);
        document.getElementById("diags-progress-bar").value = 0;
        document.getElementById("diags-status-label").innerHTML = "";
        document.getElementById("diag-save-status-label").innerHTML = "";
        document.getElementById("diag-save-status-label").hidden = true;
    }

    if (state.factory_reset_state != "idle") {
        if (state.factory_reset_state == "resetting") {
            document.getElementById("fact-reset-status-label").innerHTML = "Resetting...";
            document.getElementById("fact-reset-progress-bar").value = 25;
        } else if (state.factory_reset_state == "rebooting") {
            document.getElementById("fact-reset-status-label").innerHTML = "Device has been reset and will reboot momentarily...";
            document.getElementById("fact-reset-progress-bar").value = 85;
        }
    }

    const ota_diag_or_fr_active = state.device_info &&
        (state.diag_state != "idle" ||
        (state.ota_state != "idle" && state.ota_state != "complete") ||
        state.factory_reset_state != "idle");

    document.getElementById("load-firmware-button").disabled = !state.device_info || ota_diag_or_fr_active;
    document.getElementById("change-host-button").disabled = !state.device_info || ota_diag_or_fr_active;
    document.getElementById("collect-diags-button").disabled = !state.device_info || ota_diag_or_fr_active;
    document.getElementById("factory-reset-button").disabled = !state.device_info || ota_diag_or_fr_active;

    if (state.settings) {

        document.getElementById("settings-table").hidden = false;
        document.getElementById("utils-launcher-container").hidden = false;

        _num_eq_bands = 0;

        // each eq band has a settings key "aud.eq.X.gain" where X is the band number starting at 0
        // iterate over each expected key and see if it exists in the settings object
        while (true) {
            if (state.settings[`aud.eq.${_num_eq_bands}.gain`]) {
                _num_eq_bands++;
            } else {
                break;
            }
        }

        // disable the enabled eq checkbox if the setting doesn't exist
        const has_eq_enabled_setting = state.settings["aud.eq.en"];
        const has_eq_band0_setting = state.settings["aud.eq.0.gain"];
        document.getElementById("eq-enable").hidden = !has_eq_enabled_setting;
        document.getElementById("eq-enable-label").hidden = !has_eq_enabled_setting;

        if (has_eq_enabled_setting || has_eq_band0_setting) {
            document.getElementById("eq-container").hidden = false;
            document.getElementById("audio-settings-table").hidden = false;
        } else {
            document.getElementById("eq-container").hidden = true;
            document.getElementById("audio-settings-table").hidden = true;
        }

        // Add an eq control for each band
        const eq_container = document.getElementById("eq-band-container");

        // get the number of child elements in the eq container
        const num_children = eq_container.children.length;

        // if the numbChildren is not the same as our EQ bands, clear and recreate
        if (num_children != _num_eq_bands) {
            eq_container.innerHTML = '';
            if (has_eq_enabled_setting) {
                const eq_enabled_checkbox = document.getElementById("eq-enable");
                eq_enabled_checkbox.checked = state.settings["aud.eq.en"].value;
                eq_enabled_checkbox.onchange = (event) => {
                    setting_changed("aud.eq.en", event.target.checked);
                };
            }
            for (let i = 0; i < _num_eq_bands; i++) {
                const eq_control = create_eq_band_control(i, state.settings[`aud.eq.${i}.freq`], state.settings[`aud.eq.${i}.gain`]);
                eq_container.appendChild(eq_control);
            }
        }
  
        document.getElementById("settings-table").hidden = false;

        if (document.getElementById('settings-table-body').innerHTML == "") {
            add_settings_to_table(state, document.getElementById('settings-table-body'), is_general_setting);
        }
        if (document.getElementById('audio-settings-table-body').innerHTML == "") {
            add_settings_to_table(state, document.getElementById('audio-settings-table-body'), is_non_eq_audio_setting);
        }

    } else {
        // Clear any existing rows from the table body
        document.getElementById('settings-table-body').innerHTML = '';
        document.getElementById('audio-settings-table-body').innerHTML = '';
        document.getElementById("eq-band-container").innerHTML = '';
        document.getElementById("settings-table").hidden = true;
        document.getElementById("audio-settings-table").hidden = true;
        document.getElementById("eq-container").hidden = true;
        document.getElementById("utils-launcher-container").hidden = true;
    }

    // ===================== STATUS =========================

    const has_audio_meter_status = state.status_attr_values && state.status_attr_values["a.lil"] && state.status_attr_values["a.lir"] &&
        state.status_attr_values["a.lol"] && state.status_attr_values["a.lor"];

    if (has_audio_meter_status) {
        if (_stereo_in_meter == null && _stereo_out_meter == null) {
            create_audio_vu_meters();
        }
        update_vu(_stereo_in_meter, state.status_attr_values["a.lil"]["val"] / 100, state.status_attr_values["a.lir"]["val"] / 100);
        update_vu(_stereo_out_meter, state.status_attr_values["a.lol"]["val"] / 100, state.status_attr_values["a.lor"]["val"] / 100);
        document.getElementById("no-monitor-values-label").hidden = true;
    } else {
        // if we have status values but don't have audio levels, the device doesn't support audio level monitoring
        if (state.status_attr_values) {
            document.getElementById("no-monitor-values-label").hidden = false;
        }
        // clear any previous meters
        document.getElementById('audio-level-meters').innerHTML = '';
        _stereo_in_meter = null;
        _stereo_out_meter = null;
    }

    if (!state.display_attributes) {
        document.getElementById("status-table").hidden = true;
        document.getElementById("status-table-body").innerHTML = '';
    } else if (state.status_attr_keys && state.status_attr_values) {
        const status_table_body = document.getElementById('status-table-body');
        status_table_body.innerHTML = '';

        Object.keys(state.status_attr_keys).forEach(key => {
            const row = document.createElement('tr');
            const name_col = document.createElement('td');
            const val_col = document.createElement('td');

            name_col.innerText = state.status_attr_keys[key]["name"];
            name_col.classList.add('settings-label');

            // the value could be a number or a string, handle both
            const val_obj = state.status_attr_values[key];
            const val = val_obj["val"];
            const val_type = val_obj["tp"];

            // handle case where val is a string
            if (val_type == 's') {
                val_col.innerText = val;
            } else if (val_type == 'i') {
                val_col.innerText = val.toString();
            } else if (val_type == 'f') {
                // format float value with 2 decimal places
                val_col.innerText = val.toFixed(2);
            }
            val_col.classList.add('settings_tbl_values');

            row.appendChild(name_col);
            row.appendChild(val_col);

            status_table_body.appendChild(row);
        });
        document.getElementById("status-table").hidden = false;
    } else {
        document.getElementById("status-table").hidden = true;
        document.getElementById("status-table-body").innerHTML = '';
    }
}

function get_fixed_up_setting_name(key) {
    switch (key) {
        case "aud.sub.lvl": return "Subwoofer Level";
        case "aud.sub.phinv": return "Subwoofer Phase Invert";
        case "aud.xov.freq": return "Subwoofer Crossover Frequency";
        case "aud.xolp.en": return "Subwoofer Low Pass Enable";
        case "aud.xohp.en": return "Main Speaker High Pass Enable";
    }
    return null;
}

function is_general_setting(key)
{
    const domain = key.split('.')[0];
    return domain != 'aud';
}

function is_non_eq_audio_setting(key)
{
    const domain = key.split('.')[0];
    const subdomain = key.split('.')[1];
    return domain == 'aud' && subdomain != 'eq';
}

function add_settings_to_table(state, table_body, predicate)
{
    Object.keys(state.settings).forEach(key => {

        if (!predicate(key)) {
            return;
        }

        const row = document.createElement('tr');
        row.classList.add('setting-row');
        const name_col = document.createElement('td');

        // if we have a full description for the setting, add it to the description column
        const description = get_setting_description(key);
        const better_name = get_fixed_up_setting_name(key);

        // 1. Add the setting name text
        const name_text = document.createTextNode(better_name ? better_name : state.settings[key].name);
        name_col.classList.add('settings-label');
        name_col.appendChild(name_text);

        // 2. Create the tooltip container
        const tooltip_container = document.createElement('span');
        tooltip_container.className = 'tooltip-container';

        // 3. Load the tooltip icon png
        const tooltip_icon = document.createElement('img');
        tooltip_icon.className = 'tooltip-icon';
        tooltip_icon.src = 'assets/tooltip-question-icon.png';
        tooltip_icon.alt = 'info';

        // 4. Create the tooltip text
        const tooltip_text = document.createElement('span');
        tooltip_text.className = 'tooltip-text';
        tooltip_text.textContent = description ? description : "No description available";

        // 5. Nest and append
        tooltip_container.appendChild(tooltip_icon);
        tooltip_container.appendChild(tooltip_text);
        name_col.appendChild(tooltip_container);

        name_col.appendChild(document.createElement('br'));

        const val_type = state.settings[key].type;
        if (val_type == "bool") {
            const checkbox = document.createElement('input');
            checkbox.type = 'checkbox';
            checkbox.className = 'setting-checkbox';
            checkbox.checked = state.settings[key].value;
            checkbox.dataset.id = key; // set the settings key as a data attribute
            checkbox.addEventListener('change', (event) => {
                const is_checked = event.target.checked;
                const row_id = event.target.dataset.id;
                // Call the callback function with the row ID and the checkbox state
                setting_changed(row_id, is_checked);
            });
            name_col.appendChild(checkbox);
        } else if (val_type == "int" && state.settings[key].enums) {

            // Create the options for the select element
            const select = document.createElement('select');
            select.className = 'setting-dropdown';
            let enum_idx = 0;
            state.settings[key].enums.forEach((option) => {
                const option_element = document.createElement('option');
                option_element.value = enum_idx;
                option_element.innerText = option;

                // Set the selected attribute if it matches the data's selectedOption
                if (state.settings[key].value == enum_idx) {
                    option_element.selected = true;
                }

                select.appendChild(option_element);
                enum_idx++;
            });

            // Attach an event listener to the select element
            select.addEventListener('change', (event) => {
                const selected_option = event.target.value;
                // Call the callback function with the row ID and the selected option
                setting_changed(key, Number(selected_option));
            });
            name_col.appendChild(select);
        } else if (val_type == "int" || val_type == "float") {

            // console.log("Creating slider for setting: " + key);

            const min_val = state.settings[key].min;
            const max_val = state.settings[key].max;
            const step_val = state.settings[key].step;
            const init_val = state.settings[key].value;
            const unit_name = state.settings[key].unit ? state.settings[key].unit : "";

            const control = create_slider_setting_control_horiz(val_type == "float", min_val, max_val, step_val, init_val, key, unit_name);

            name_col.appendChild(control);
        } else {
            console.log("Unknown setting type: " + val_type);
        }

        row.appendChild(name_col);
        table_body.appendChild(row);
    });
}


function create_slider_setting_control_horiz(is_float, min_val, max_val, step_val, init_val, setting_key, unit_name) {
    const control = document.createElement("div");
    control.classList.add("slider-setting-horiz");
  
    // Slider container
    const slider_container = document.createElement("div");
    slider_container.classList.add("slider-container-horiz");
    control.appendChild(slider_container);

    let func;
    const max_min_diff = max_val - min_val;
    if (max_min_diff <= 16) {
        func = filter_pips_1;
    } else if (max_min_diff <= 24) {
        func = filter_pips_2;
    }  else if (max_min_diff < 100) {
        func = filter_pips_10;
    } else if (max_min_diff < 500) {
        func = filter_pips_50;
    } else {
        func = filter_pips_1000;
    }

    // noUiSlider instance
    noUiSlider.create(slider_container, {
        start: init_val,
        orientation: "horizontal",
        range: {
            min: min_val,
            max: max_val,
        },
        step: step_val,
        tooltips: false,
        pips: {
            mode: 'steps',
            density: 1,
            filter: func,
        }
    });

    control.appendChild(document.createElement('br'));

    // Create the value label element
    const value_label = document.createElement("div");
    value_label.className = "setting-slider-textbox";

    // get number of decimal places to print based on the step value
    const num_decimals = step_val.toString().split(".")[1] ? step_val.toString().split(".")[1].length : 0;
    value_label.innerText = `${init_val.toFixed(num_decimals)} ` + unit_name;
    control.appendChild(value_label);
  
    // "slide" fires only for user movement (not on creation); "set" covers release. Main
    // coalesces and throttles writes, so sending on every event is safe.
    slider_container.noUiSlider.on("update", (values) => {
        value_label.innerText = `${parseFloat(values[0]).toFixed(num_decimals)} ` + unit_name;
    });
    const send_value = (values) => {
        const value = parseFloat(values[0]);
        setting_changed(setting_key, is_float ? value : Math.round(value));
    };
    slider_container.noUiSlider.on("slide", send_value);
    slider_container.noUiSlider.on("set", send_value);
  
    return control;
}

function set_customer_info_input_hidden(hidden)
{
    document.getElementById("customer-info-instructions-label").hidden = hidden;
    document.getElementById("customer-name").hidden = hidden;
    document.getElementById("customer-name-label").hidden = hidden;
    document.getElementById("customer-email").hidden = hidden;
    document.getElementById("customer-email-label").hidden = hidden;
    document.getElementById("customer-notes").hidden = hidden;
    document.getElementById("customer-notes-label").hidden = hidden;
    document.getElementById("proceed-collect-diag-btn").hidden = hidden;
}