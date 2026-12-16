//
//  Created by Jay Coggin on 3/6/23.
//  Copyright © 2023 Cantaloupe Radio LLC. All rights reserved.
//

const electron = require('electron');
const ipc = electron.ipcRenderer;

let _stereo_in_meter, _stereo_out_meter;

ipc.on('update-ui', function (evt, msg) {
    updateView(msg.state);
});

function settingChanged(key, value) {
    // send the new setting to the main app so it can send it to the device
    ipc.send("setting-change", key, value);
}

function notifyTabSelected(tabId) {
    // send the new setting to the main app so it can send it to the device
    ipc.send("tab-selected", tabId);
}

function filterPips(value, type) {
    return value % 4 == 0 ? 1 : -1;
}

function createEQBandControl(bandIdx, freq_obj, gain_obj) {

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
    const labelElem = document.createElement("div");
    labelElem.classList.add("eq-label");
    switch (bandIdx) {
        case 0: labelElem.textContent = "Bass"; break;
        case 1: labelElem.textContent = "Low-Mid"; break;
        case 2: labelElem.textContent = "Mid"; break;
        case 3: labelElem.textContent = "High-Mid"; break;
        case 4: labelElem.textContent = "Treble"; break;
    }
    control.appendChild(labelElem);

    // frequency text box
    const freqBox = document.createElement("input");
    freqBox.type = "number";
    freqBox.step = freq_step;
    freqBox.min = freq_min;
    freqBox.max = freq_max;
    freqBox.value = freq_init;
    freqBox.classList.add("eq-freq-textbox");

    const freqUnitLabel = document.createElement("span");
    freqUnitLabel.className = "eq-unit-labels";
    freqUnitLabel.innerText = "Hz";

    // Wrap the text box and label in a container for alignment
    const frequencyWrapper = document.createElement("div");
    frequencyWrapper.classList.add("eq-frequency-wrapper");
    frequencyWrapper.appendChild(freqBox);
    frequencyWrapper.appendChild(freqUnitLabel);

    // Add the frequency wrapper to the EQ container
    control.appendChild(frequencyWrapper);
  
    // Slider container
    const sliderContainer = document.createElement("div");
    sliderContainer.classList.add("slider-container");
    control.appendChild(sliderContainer);

    // noUiSlider instance
    noUiSlider.create(sliderContainer, {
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
            filter: filterPips,
        }
    });
  
    // Gain text box
    const gainBox = document.createElement("input");
    gainBox.type = "number";
    gainBox.step = gain_step;
    gainBox.min = gain_min;
    gainBox.max = gain_max;
    gainBox.value = gain_init.toFixed(1);
    gainBox.classList.add("eq-gain-textbox");
    // control.appendChild(gainBox);

    const gainUnitLabel = document.createElement("span");
    gainUnitLabel.className = "eq-unit-labels";
    gainUnitLabel.innerText = "dB";

    // Wrap the text box and label in a container for alignment
    const gainWrapper = document.createElement("div");
    gainWrapper.classList.add("eq-frequency-wrapper");
    gainWrapper.appendChild(gainBox);
    gainWrapper.appendChild(gainUnitLabel);

    // Add the frequency wrapper to the EQ container
    control.appendChild(gainWrapper);
  
    // Sync gainBox with slider
    sliderContainer.noUiSlider.on("update", (values) => {
        gainBox.value = parseFloat(values[0]).toFixed(1);
        console.log("Slider value changed: " + parseFloat(values[0]));
        settingChanged(`aud.eq.${bandIdx}.gain`, parseFloat(values[0]));
    });
  
    gainBox.addEventListener("change", () => {
        console.log("Gain box changed: " + parseFloat(gainBox.value));
        sliderContainer.noUiSlider.set(parseFloat(gainBox.value).toFixed(1));
        // don't call settingChanged() from here - updating the slider above will cause its update handler to do that
    });
    gainBox.addEventListener("keydown", (event) => {
        if (event.key === "Enter") {
            freqBox.blur();
        }
    });

    freqBox.addEventListener("change", () => {
        console.log("Freq box changed: " + parseFloat(freqBox.value));
        settingChanged(`aud.eq.${bandIdx}.freq`, parseFloat(freqBox.value));
    });
    freqBox.addEventListener("keydown", (event) => {
        if (event.key === "Enter") {
            freqBox.blur();
        }
    });
  
    return control;
}

function createAudioVUMeters() {
    const container = document.getElementById('audioLevelMeters');
    _stereo_in_meter = new StereoMeter(container, 'assets/vu-meter-bg.png', 'Audio In');
    _stereo_out_meter = new StereoMeter(container, 'assets/vu-meter-bg.png', 'Audio Out');
}

function filter_pips_ints_only(value, type) {
    return value % 1 == 0 ? 1 : -1;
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
function filter_pips_60(value, type) {
    return value % 60 == 0 ? 1 : -1;
}
function filter_pips_1000(value, type) {
    return value % 1000 == 0 ? 1 : -1;
}

function selectUtilityUITab(tabId) {
    // Hide all tab contents
    const contents = document.querySelectorAll(".tab-content");
    contents.forEach(content => content.style.display = "none");
    
    // show utility UI tab page
    document.getElementById(tabId).style.display = "block";

    // disable the other tab-buttons
    const buttons = document.querySelectorAll(".tab-button");
    buttons.forEach(button => {
        button.disabled = true;
    });
}

function resetTabSection() {
    // Hide all tab contents
    const contents = document.querySelectorAll(".tab-content");
    contents.forEach(content => content.style.display = "none");

    const buttons = document.querySelectorAll(".tab-button");
    buttons.forEach(button => {
        button.disabled = false;
    });

    // show the tab for the active button
    const activeButton = document.querySelector(".tab-button.active");
    const tabId = activeButton.getAttribute("data-tab");
    document.getElementById(tabId).style.display = "block";
}

function selectTab(tabId) {
    const buttons = document.querySelectorAll(".tab-button");
    const contents = document.querySelectorAll(".tab-content");

    // Remove active class from all buttons
    buttons.forEach(btn => {
        btn.classList.remove("active");
        btn.disabled = false;
    });

    // iterate over each button and find the one with a "data-tab" attribute that matches the tabId
    buttons.forEach(button => {
        if (button.getAttribute("data-tab") == tabId) {
            button.classList.add("active");
        }
    });

    // Hide all tab contents
    contents.forEach(content => content.style.display = "none");
    
    // Show the corresponding tab content
    document.getElementById(tabId).style.display = "block";
}

function get_vu_bar_height_for_level(level_dB) {

    // the bar is split into 2 sections, each exactly 50% of the height
    // The top half maps linearly from -24 dB to 0 dB. The bottom half maps linearly from -64 dB to -24 dB.
    // Return the height percentage (0 to 1) of the bar for a given dB level given this piecewise function
    const midpoint_dB = -24;
    if (level_dB >= midpoint_dB) {
        // top half
        const top_half_pct = (level_dB + 24) / 24;
        return Math.min(1, 0.5 + (top_half_pct * 0.5));
    } else {
        // bottom half
        const bottom_half_pct = (level_dB + 64) / 40;
        return Math.max(0, bottom_half_pct * 0.5);
    }

}

function updateVU(meter, left_dB, right_dB) {

    // absolute value of the minimum dB level
    const leftLevel = get_vu_bar_height_for_level(left_dB);// Math.max(0, Math.min(1, (left_dB + meter_abs_min_dB) / meter_abs_min_dB));
    const rightLevel = get_vu_bar_height_for_level(right_dB);//Math.max(0, Math.min(1, (right_dB + meter_abs_min_dB) / meter_abs_min_dB));

    meter.updateLevels(leftLevel, rightLevel);

    // console.log("Left VU: " + leftLevel.toFixed(2) + ", Right VU: " + rightLevel.toFixed(2));
    // document.getElementById('leftBar').style.transform = `scaleY(${leftLevel})`;
    // document.getElementById('rightBar').style.transform = `scaleY(${rightLevel})`;
}

// called when the page is loaded
function initPage() {

    // setup button handlers

    // main OTA buttons
    document.getElementById("loadFirmwareButton").addEventListener('click', () => {
        selectUtilityUITab("utilMainOTAContainer");
    });
    document.getElementById("selectMainFwFileButton").addEventListener('click', () => {
        ipc.send("update-firmware");
    });
    document.getElementById("mainOtaBackButton").addEventListener('click', () => {
        selectTab("tabContentUtilities");
    });

    // coprocessor OTA buttons
    document.getElementById("changeRadioModelButton").addEventListener('click', () => {
        selectUtilityUITab("utilRadModChgContainer");
    });
    document.getElementById("commitRadioModelChangeButton").addEventListener('click', () => {
        ipc.send("update-radio-model" , document.getElementById("radioModelSelect").selectedIndex);
    });
    document.getElementById("radModChgBackButton").addEventListener('click', () => {
        selectTab("tabContentUtilities");
    });

    // diagnostics buttons
    document.getElementById("collectDiagsButton").addEventListener('click', () => {
        ipc.send("collect-diagnostics");
        selectUtilityUITab("utilDiagsContainer");
    });
    document.getElementById("diagsBackButton").addEventListener('click', () => {
        selectTab("tabContentUtilities");
        ipc.send("customer-info-cancelled");
    });
    document.getElementById("proceedCollectDiagBtn").addEventListener('click', () => {

        const customerData = {
            name: document.getElementById("customerName").value,
            email: document.getElementById("customerEmail").value,
            notes: document.getElementById("customerNotes").value,
        }
        ipc.send("customer-info-finished", customerData);
    });

    // clear the copro update dropdown at start
    radioSelect = document.getElementById("radioModelSelect");
    radioSelect.innerHTML = "";

    // factory reset buttons
    document.getElementById("factoryResetButton").addEventListener('click', () => {
        ipc.send("factory-reset");
        selectUtilityUITab("utilFactResetContainer");
    });
    document.getElementById("factResetBackButton").addEventListener('click', () => {
        selectTab("tabContentUtilities");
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
            const tabId = button.getAttribute("data-tab");
            notifyTabSelected(tabId);
            document.getElementById(tabId).style.display = "block";
        });
    });

    selectTab("tabContentSettings")
}

// function that returns a full description sentence for a given setting key
function getSettingDescription(key) {
    const desc = {
        "med.uisnden": "Play notification sounds when Bluetooth connection or audio source changes",
        "dis.bl.pwm": "Set the brightness of Display+",
        "dis.uimode": "This sets the Display+ interface style. Choose Rich to enable track info scrolling, or Minimal for a simpler interface without scrolling.",
        "hfp.disable": "If you don't install a microphone in the vehicle, select this option so your phone doesn't try to use the radio for phone calls. This also disables voice assistant features.",
        "med.scrub2seek": "Select this option to use the left and right directions on the 4-way pad as previous and next track rather than rewind and fast forward.",
        "aud.lnspksw": "Set whether you are using the speaker outputs or line outputs from Amp+.",
        "aud.fader": "Set the front to back audio distribution.",
        "aud.balance": "Set the left to right audio distribution.",
        "aud.sub.lvl": "Set the subwoofer line output level in dB.",
        "aud.sub.phinv": "Invert the phase of the subwoofer output.",
        "aud.xov.freq": "Crossover frequency for subwoofer low-ass and main speaker high-pass.",
        "aud.xolp.en": "Enable a low-pass crossover filter at the subwoofer crossover frequency on the subwoofer output.",
        "aud.xohp.en": "Enable a high-pass crossover filter at the subwoofer crossover frequency on the main speaker outputs.",
        "tun.antmode": "Set whether the power radio antenna should be raised whenever the radio is powered on, or just when listening to a tuner band (AM/FM/WB)"
    };

    // if the key doesn't exist, return an empty string
    return desc[key] || "";
}

function updateView(state)
{
    if (!state.bleSupported) {
        document.getElementById("statusLabel").innerHTML = "Browser does not support WebBluetooth or computer doesn't support Bluetooth LE. Use Chrome and a computer that supports Bluetooth 4.0 or higher.";
        return;
    }

    if (state.connectionState != "connected") {
        document.getElementById("settingsTable").hidden = true;
        document.getElementById("audioSettingsTable").hidden = true;
        resetTabSection();
    }

    if (state.connectionState == "disconnected") {
        document.getElementById("statusLabel").innerHTML = "Disconnected";
    } else if (state.connectionState == "scanning") {
        document.getElementById("statusLabel").innerHTML = "Searching for device...";
    } else if (state.connectionState == "connecting") {
        document.getElementById("statusLabel").innerHTML = "Connecting...";
    } else if (state.connectionState == "initializing") {
        document.getElementById("statusLabel").innerHTML = "Initializing...";
    } else if (state.connectionState == "connected") {
        document.getElementById("statusLabel").innerHTML = "Connected";
    } else if (state.connectionState == "disconnected") {
        document.getElementById("statusLabel").innerHTML = "Disconnected";
    }

    document.getElementById("radioField").innerHTML = "-";
    document.getElementById("productField").innerHTML = "-";
    document.getElementById("serialField").innerHTML = "-";
    document.getElementById("versionField").innerHTML = "-";
    document.getElementById("coproFWVersionField").innerHTML = "-";

    document.getElementById("loadFirmwareButton").disabled = true;
    document.getElementById("changeRadioModelButton").disabled = true;
    document.getElementById("factoryResetButton").disabled = true;
    document.getElementById("collectDiagsButton").disabled = true;

    if (state.deviceInfo) {
        document.getElementById("productField").innerHTML = state.deviceInfo["model"];
        document.getElementById("versionField").innerHTML = state.deviceInfo["fwversion"];
        document.getElementById("serialField").innerHTML = state.deviceInfo["serial"];
        if (state.deviceInfo["cpFwVer"]) {
            document.getElementById("coproFWVersionField").innerHTML = state.deviceInfo["cpFwVer"];
            document.getElementById("changeRadioModelRow").hidden = false;
            
        } else {
            document.getElementById("coproFWVersionField").innerHTML = "N/A";
            document.getElementById("changeRadioModelRow").hidden = true;
        }
        // fill in radio field if it exists in the deviceInfo object
        if (state.deviceInfo["radioName"]) {
            document.getElementById("radioField").innerHTML = state.deviceInfo["radioName"];
        }
        document.getElementById("loadFirmwareButton").disabled = false;
        document.getElementById("changeRadioModelButton").disabled = false;
        document.getElementById("factoryResetButton").disabled = false;
        if (state.deviceInfo["crashTot"] > 0) {
            document.getElementById("collectDiagsButton").disabled = false;
        }
    } else {
        document.getElementById("productField").innerHTML = "-";
        document.getElementById("radioField").innerHTML = "-";
        document.getElementById("versionField").innerHTML = "-";
        document.getElementById("coproFWVersionField").innerHTML = "-";
        document.getElementById("serialField").innerHTML = "-";
        document.getElementById("loadFirmwareButton").disabled = true;
        document.getElementById("changeRadioModelButton").disabled = true;
        document.getElementById("factoryResetButton").disabled = true;
        document.getElementById("collectDiagsButton").disabled = true;
    }

    if (state.error) {
        document.getElementById("statusLabel").innerHTML = `ERROR: ${state.error}`;
    }

    // main ESP32 OTA
    if (state.otaState != "idle") {
        if (state.otaState == "preparing") {
            document.getElementById("mainOtaProgressBar").value = 0;
            document.getElementById("mainOtaStatusLabel").innerHTML = "Preparing main firmware install...";
        } else if (state.otaState == "updating") {
            document.getElementById("mainOtaProgressBar").value = state.otaPctComplete;
            document.getElementById("mainOtaStatusLabel").innerHTML = "Updating main Bluetooth firmware: " + state.otaPctComplete.toFixed(1) + " %";
        } else if (state.otaState == "rebooting") {
            document.getElementById("mainOtaStatusLabel").innerHTML = "Rebooting...";
        } else if (state.otaState == "complete") {
            document.getElementById("mainOtaStatusLabel").innerHTML = "Complete!";
        }
    }

    // coprocessor OTA
    if (state.coproOtaState != "idle" && state.coproOtaState != "done") {
        if (state.coproOtaState == "download") {
            document.getElementById("mainOtaProgressBar").value = state.otaPctComplete;
            document.getElementById("mainOtaStatusLabel").innerHTML = "Sending radio driver firmware: " + state.otaPctComplete.toFixed(1) + " %";
        } else if (state.coproOtaState == "installStart" || state.coproOtaState == "bootloader") {
            document.getElementById("mainOtaProgressBar").value = 0;
            document.getElementById("mainOtaStatusLabel").innerHTML = "Starting radio driver install...";
        } else if (state.coproOtaState == "installWriting") {
            document.getElementById("mainOtaProgressBar").value = state.otaPctComplete;
            document.getElementById("mainOtaStatusLabel").innerHTML = "Writing radio driver firmware: " + state.otaPctComplete.toFixed(1) + " %";
        } else if (state.coproOtaState == "finalizing") {
            document.getElementById("mainOtaProgressBar").value = 100;
            document.getElementById("mainOtaStatusLabel").innerHTML = "Verifying radio driver firmware...";
        }
    }

    const some_ota_active = state.otaState != "idle" || state.coproOtaState != "idle" || state.coproOtaState == "done";
    document.getElementById("mainOtaProgressBar").hidden = !some_ota_active;
    document.getElementById("mainOtaBackButton").disabled = some_ota_active;
    document.getElementById("selectMainFwFileButton").disabled = some_ota_active;
    document.getElementById("mainOtaStatusLabel").hidden = !some_ota_active;

    const radio_model_dropdown = document.getElementById("radioModelSelect");

    // add all the supported radios to the radio select dropdown
    if (state.supported_radio_ids) {
        if (radio_model_dropdown.innerHTML == "") {
            state.supported_radio_ids.forEach(radio => {
                const option = document.createElement("option");
                option.text = radio[1];
                radio_model_dropdown.add(option);
            });

            const curr_radio_id = state.deviceInfo ? state.deviceInfo["radioId"] : 0;

            // find the index of the current radio in the dropdown and set it as the selected index
            for (let i = 0; i < state.supported_radio_ids.length; i++) {
                if (state.supported_radio_ids[i][0] == curr_radio_id) {
                    radio_model_dropdown.selectedIndex = i;
                    break;
                }
            }
        }
    } else {
        radio_model_dropdown.innerHTML = "";
    }

    document.getElementById("radModChgBackButton").disabled = state.coproOtaState != "idle";
    if (state.radModChgState == "idle") {
        document.getElementById("radModChgStatusLabel").hidden = true;
        document.getElementById("commitRadioModelChangeButton").disabled = false;
        document.getElementById("radModChgBackButton").disabled = false;
    } else if (state.radModChgState == "changing") {
        document.getElementById("radModChgStatusLabel").innerHTML = "Updating radio model...";
        document.getElementById("radModChgStatusLabel").hidden = false;
        document.getElementById("commitRadioModelChangeButton").disabled = true;
        document.getElementById("radModChgBackButton").disabled = true;
    } else if (state.radModChgState == "done") {
        document.getElementById("radModChgStatusLabel").innerHTML = "Radio model updated! Power cycle the radio to finish.";
        document.getElementById("radModChgStatusLabel").hidden = false;
        document.getElementById("commitRadioModelChangeButton").disabled = true;
        document.getElementById("radModChgBackButton").disabled = false;
    }

    if (state.diagState != "idle" && state.diagState != "offline") {

        if (state.diagState == "summary") {
            document.getElementById("diagsProgressBar").value = state.diagPctComplete;
            document.getElementById("diagsStatusLabel").innerHTML = "Getting crash info...";
        } else if (state.diagState == "collecting") {
            document.getElementById("diagsProgressBar").value = state.diagPctComplete;
            document.getElementById("diagsStatusLabel").innerHTML = state.diagStateDesc;
        } else if (state.diagState == "customerInfo") {
            document.getElementById("diagsStatusLabel").innerHTML = "Diagnostics collected";
            document.getElementById("uploadStatusLabel").innerHTML = "";
            setCustomerInfoInputHidden(false);
        } else if (state.diagState == "compressing") {
            setCustomerInfoInputHidden(true);
            document.getElementById("uploadStatusLabel").innerHTML = "Compressing...";
            document.getElementById("uploadStatusLabel").hidden = false;
        } else if (state.diagState == "uploading") {
            document.getElementById("uploadStatusLabel").innerHTML = "Uploading...";
        } else if (state.diagState == "complete") {
            document.getElementById("uploadStatusLabel").innerHTML = "Upload complete!";
        }
    } else {
        setCustomerInfoInputHidden(true);

        if (state.diagState == "offline") {
            document.getElementById("uploadStatusLabel").innerHTML = "It seems you don't currently have internet access. The crash report will be uploaded automatically when internet is restored as long as this app is running.";
            document.getElementById("uploadStatusLabel").hidden = false;
        } 
    }

    if (state.factoryResetState != "idle") {
        if (state.factoryResetState == "resetting") {
            document.getElementById("factResetStatusLabel").innerHTML = "Resetting...";
            document.getElementById("factResetProgressBar").value = 25;
        } else if (state.factoryResetState == "rebooting") {
            document.getElementById("factResetStatusLabel").innerHTML = "Device has been reset and will reboot momentarily...";
            document.getElementById("factResetProgressBar").value = 85;
        }
    }

    const otaDiagOrFRActive = state.deviceInfo &&
        ((state.diagState != "idle" && state.diagState != "offline") ||
        (state.otaState != "idle" && state.otaState != "complete") ||
        state.factoryResetState != "idle");

    document.getElementById("loadFirmwareButton").disabled = !state.deviceInfo || otaDiagOrFRActive;
    document.getElementById("changeRadioModelButton").disabled = !state.deviceInfo || otaDiagOrFRActive;
    document.getElementById("collectDiagsButton").disabled = !state.deviceInfo || otaDiagOrFRActive;
    document.getElementById("factoryResetButton").disabled = !state.deviceInfo || otaDiagOrFRActive;

    if (state.diagPendingUploads > 0) {
        document.getElementById("pendingUploadsLabel").innerHTML = `Pending crash report uploads: ${state.diagPendingUploads}`;
        document.getElementById("pendingUploadsLabel").hidden = false;
    } else {
        document.getElementById("pendingUploadsLabel").hidden = true;
    }

    if (state.settings) {

        document.getElementById("settingsTable").hidden = false;
        document.getElementById("utilsLauncherContainer").hidden = false;

        numEqBands = 0;

        // each eq band has a settings key "aud.eq.X.gain" where X is the band number starting at 0
        // iterate over each expected key and see if it exists in the settings object
        while (true) {
            if (state.settings[`aud.eq.${numEqBands}.gain`]) {
                numEqBands++;
            } else {
                break;
            }
        }

        // disable the enabled eq checkbox if the setting doesn't exist
        const hasEqEnabledSetting = state.settings["aud.eq.en"];
        const hasEqBand0Setting = state.settings["aud.eq.0.gain"];
        document.getElementById("eqEnable").hidden = !hasEqEnabledSetting;
        document.getElementById("eqEnableLabel").hidden = !hasEqEnabledSetting;

        if (hasEqEnabledSetting || hasEqBand0Setting) {
            document.getElementById("eqContainer").hidden = false;
            document.getElementById("audioSettingsTable").hidden = false;
        } else {
            document.getElementById("eqContainer").hidden = true;
            document.getElementById("audioSettingsTable").hidden = true;
        }

        // Add an eq control for each band
        const eqContainer = document.getElementById("eq-band-container");

        // get the number of child elements in the eq container
        const numChildren = eqContainer.children.length;

        // if the numbChildren is not the same as our EQ bands, clear and recreate
        if (numChildren != numEqBands) {
            eqContainer.innerHTML = '';
            if (hasEqEnabledSetting) {
                const eqEnabledCheckbox = document.getElementById("eqEnable");
                eqEnabledCheckbox.checked = state.settings["aud.eq.en"].value;
                eqEnabledCheckbox.addEventListener('change', (event) => {
                    const isChecked = event.target.checked;
                    settingChanged("aud.eq.en", isChecked);
                });
            }
            for (let i = 0; i < numEqBands; i++) {
                const eqControl = createEQBandControl(i, state.settings[`aud.eq.${i}.freq`], state.settings[`aud.eq.${i}.gain`]);
                eqContainer.appendChild(eqControl);
            }
        }
  
        document.getElementById("settingsTable").hidden = false;

        if (document.getElementById('settingsTableBody').innerHTML == "") {
            add_settings_to_table(state, document.getElementById('settingsTableBody'), is_general_setting);
        }
        if (document.getElementById('audioSettingsTableBody').innerHTML == "") {
            add_settings_to_table(state, document.getElementById('audioSettingsTableBody'), is_non_eq_audio_setting);
        }

    } else {
        // Clear any existing rows from the table body
        settingsTableBody.innerHTML = '';
        audioSettingsTableBody.innerHTML = '';
        document.getElementById("eq-band-container").innerHTML = '';
        document.getElementById("settingsTable").hidden = true;
        document.getElementById("audioSettingsTable").hidden = true;
        document.getElementById("eqContainer").hidden = true;
        document.getElementById("utilsLauncherContainer").hidden = true;
    }

    // ===================== STATUS =========================

    const has_audio_meter_status = state.statusAttrValues && state.statusAttrValues["a.lil"] && state.statusAttrValues["a.lir"] &&
        state.statusAttrValues["a.lol"] && state.statusAttrValues["a.lor"];

    if (has_audio_meter_status) {
        if (_stereo_in_meter == null && _stereo_out_meter == null) {
            createAudioVUMeters();
        }
        updateVU(_stereo_in_meter, state.statusAttrValues["a.lil"]["val"] / 100, state.statusAttrValues["a.lir"]["val"] / 100);
        updateVU(_stereo_out_meter, state.statusAttrValues["a.lol"]["val"] / 100, state.statusAttrValues["a.lor"]["val"] / 100);
        document.getElementById("noMonitorValuesLabel").hidden = true;
    } else {
        // if we have status values but don't have audio levels, the device doesn't support audio level monitoring
        if (state.statusAttrValues) {
            document.getElementById("noMonitorValuesLabel").hidden = false;
        }
        // clear any previous meters
        document.getElementById('audioLevelMeters').innerHTML = '';
        _stereo_in_meter = null;
        _stereo_out_meter = null;
    }

    if (!state.displayAttributes) {
        document.getElementById("statusTable").hidden = true;
        document.getElementById("statusTableBody").innerHTML = '';
    } else if (state.statusAttrKeys && state.statusAttrValues) {
        const statusTableBody = document.getElementById('statusTableBody');
        statusTableBody.innerHTML = '';

        Object.keys(state.statusAttrKeys).forEach(key => {
            const row = document.createElement('tr');
            const nameCol = document.createElement('td');
            const valCol = document.createElement('td');

            nameCol.innerText = state.statusAttrKeys[key]["name"];
            nameCol.classList.add('settings-label');

            // the value could be a number or a string, handle both
            const valObj = state.statusAttrValues[key];
            const val = valObj["val"];
            const valType = valObj["tp"];

            // handle case where val is a string
            if (valType == 's') {
                valCol.innerText = val;
            } else if (valType == 'i') {
                valCol.innerText = val.toString();
            } else if (valType == 'f') {
                // format float value with 2 decimal places
                valCol.innerText = val.toFixed(2);
            }
            valCol.classList.add('settings_tbl_values');

            row.appendChild(nameCol);
            row.appendChild(valCol);

            statusTableBody.appendChild(row);
        });
        document.getElementById("statusTable").hidden = false;
    } else {
        document.getElementById("statusTable").hidden = true;
        statusTableBody.innerHTML = '';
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
        const nameCol = document.createElement('td');

        // if we have a full description for the setting, add it to the description column
        const description = getSettingDescription(key);
        const better_name = get_fixed_up_setting_name(key);

        // 1. Add the setting name text
        const name_text = document.createTextNode(better_name ? better_name : state.settings[key].name);
        nameCol.classList.add('settings-label');
        nameCol.appendChild(name_text);

        // 2. Create the tooltip container
        const tooltipContainer = document.createElement('span');
        tooltipContainer.className = 'tooltip-container';

        // 3. Load the tooltip icon png
        const tooltipIcon = document.createElement('img');
        tooltipIcon.className = 'tooltip-icon';
        tooltipIcon.src = 'assets/tooltip-question-icon.png';
        tooltipIcon.alt = 'info';

        // 4. Create the tooltip text
        const tooltipText = document.createElement('span');
        tooltipText.className = 'tooltip-text';
        tooltipText.textContent = description ? description : "No description available";

        // 5. Nest and append
        tooltipContainer.appendChild(tooltipIcon);
        tooltipContainer.appendChild(tooltipText);
        nameCol.appendChild(tooltipContainer);

        nameCol.appendChild(document.createElement('br'));

        const valType = state.settings[key].type;
        if (valType == "bool") {
            const checkbox = document.createElement('input');
            checkbox.type = 'checkbox';
            checkbox.className = 'setting-checkbox';
            checkbox.checked = state.settings[key].value;
            checkbox.dataset.id = key; // set the settings key as a data attribute
            checkbox.addEventListener('change', (event) => {
                const isChecked = event.target.checked;
                const rowId = event.target.dataset.id;
                // Call the callback function with the row ID and the checkbox state
                settingChanged(rowId, isChecked);
            });
            nameCol.appendChild(checkbox);
        } else if (valType == "int" && state.settings[key].enums) {

            // Create the options for the select element
            const select = document.createElement('select');
            select.className = 'setting-dropdown';
            let enumIdx = 0;
            state.settings[key].enums.forEach((option) => {
                const optionElement = document.createElement('option');
                optionElement.value = enumIdx;
                optionElement.innerText = option;

                // Set the selected attribute if it matches the data's selectedOption
                if (state.settings[key].value == enumIdx) {
                    optionElement.selected = true;
                }

                select.appendChild(optionElement);
                enumIdx++;
            });

            // Attach an event listener to the select element
            select.addEventListener('change', (event) => {
                const selectedOption = event.target.value;
                // Call the callback function with the row ID and the selected option
                settingChanged(key, Number(selectedOption));
            });
            nameCol.appendChild(select);
        } else if (valType == "int" || valType == "float") {

            // console.log("Creating slider for setting: " + key);

            const min_val = state.settings[key].min;
            const max_val = state.settings[key].max;
            const step_val = state.settings[key].step;
            const init_val = state.settings[key].value;
            const unit_name = state.settings[key].unit ? state.settings[key].unit : "";

            const control = createSliderSettingControl_horiz(valType == "float", min_val, max_val, step_val, init_val, key, unit_name);

            nameCol.appendChild(control);
        } else {
            console.log("Unknown setting type: " + valType);
        }

        row.appendChild(nameCol);
        table_body.appendChild(row);
    });
}


function createSliderSettingControl_horiz(is_float, min_val, max_val, step_val, init_val, setting_key, unit_name) {
    const control = document.createElement("div");
    control.classList.add("slider-setting-horiz");
  
    // Slider container
    const sliderContainer = document.createElement("div");
    sliderContainer.classList.add("slider-container-horiz");
    control.appendChild(sliderContainer);

    let func = null;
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
    noUiSlider.create(sliderContainer, {
        start: init_val,
        orientation: "horizontal",
        range: {
            min: min_val,
            max: max_val,
        },
        start: init_val,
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
    const valueLabel = document.createElement("div");
    valueLabel.className = "setting-slider-textbox";

    // get number of decimal places to print based on the step value
    const numDecimals = step_val.toString().split(".")[1] ? step_val.toString().split(".")[1].length : 0;
    valueLabel.innerText = `${init_val.toFixed(numDecimals)} ` + unit_name;
    control.appendChild(valueLabel);
  
    // Add handler for slider value changed
    sliderContainer.noUiSlider.on("update", (values) => {
        valueLabel.innerText = `${parseFloat(values[0]).toFixed(numDecimals)} ` + unit_name;
        console.log("Setting slider value changed: " + parseInt(values[0]));
        settingChanged(setting_key, parseInt(values[0]));
    });
  
    return control;
}

function setCustomerInfoInputHidden(hidden)
{
    document.getElementById("customerInfoInstructionsLabel").hidden = hidden;
    document.getElementById("customerName").hidden = hidden;
    document.getElementById("customerNameLabel").hidden = hidden;
    document.getElementById("customerEmail").hidden = hidden;
    document.getElementById("customerEmailLabel").hidden = hidden;
    document.getElementById("customerNotes").hidden = hidden;
    document.getElementById("customerNotesLabel").hidden = hidden;
    document.getElementById("proceedCollectDiagBtn").hidden = hidden;
    // document.getElementById("cancelCollectDiagBtn").hidden = hidden;
    // document.getElementById("uploadStatusLabel").hidden = hidden;
    // document.getElementById("uploadStatusLabel").innerHTML = "";
}