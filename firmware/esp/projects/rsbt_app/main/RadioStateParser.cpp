//
//  Created by Jay Coggin on 5/1/24.
//  SPDX-FileCopyrightText: 2024 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: GPL-3.0-or-later
//

#include "electrosleuth/utility/Timer.h"
#include "electrosleuth/platform/CRLog.h"
#include "RadioStateParser.h"
#include <assert.h>

using namespace std;

#define LOGTAG "RADSP"

struct TDA731x {

    static constexpr uint8_t REGMAP_SIZE = 8;

    enum class Input : uint8_t {
        stereo1,
        stereo2,
        stereo3,
        stereo4,
        notAllowed1,
        notAllowed2,
        notAllowed3,
        notAllowed4
    };
    Input input;
    uint8_t vol_m10dB_steps;
    uint8_t vol_m1p25dB_steps;

    uint8_t spkattn_m10dB_steps_lf;
    uint8_t spkattn_m1p25dB_steps_lf;
    bool spkattn_mute_lf;

    uint8_t spkattn_m10dB_steps_rf;
    uint8_t spkattn_m1p25dB_steps_rf;
    bool spkattn_mute_rf;

    uint8_t spkattn_m10dB_steps_lr;
    uint8_t spkattn_m1p25dB_steps_lr;
    bool spkattn_mute_lr;

    uint8_t spkattn_m10dB_steps_rr;
    uint8_t spkattn_m1p25dB_steps_rr;
    bool spkattn_mute_rr;

    int8_t bass_2dB_steps;
    int8_t treble_2dB_steps;

    TDA731x(uint8_t* regMap)
    {
        // input selection
        input = static_cast<Input>(regMap[5] & 0x7);

        // volume
        vol_m10dB_steps = ((regMap[0] >> 3) & 0x7);
        vol_m1p25dB_steps = (regMap[0] & 0x7);

        // left front speaker attenuation
        spkattn_m10dB_steps_lf = ((regMap[3] >> 3) & 0x3);
        spkattn_m1p25dB_steps_lf = (regMap[3] & 0x7);
        spkattn_mute_lf = regMap[3] & 0x1F;

        // right front speaker attenuation
        spkattn_m10dB_steps_rf = ((regMap[4] >> 3) & 0x3);
        spkattn_m1p25dB_steps_rf = (regMap[4] & 0x7);
        spkattn_mute_rf = regMap[4] & 0x1F;

        // left rear speaker attenuation
        spkattn_m10dB_steps_lr = ((regMap[1] >> 3) & 0x3);
        spkattn_m1p25dB_steps_lr = (regMap[1] & 0x7);
        spkattn_mute_lr = regMap[1] & 0x1F;

        // right rear speaker attenuation
        spkattn_m10dB_steps_rr = ((regMap[2] >> 3) & 0x3);
        spkattn_m1p25dB_steps_rr = (regMap[2] & 0x7);
        spkattn_mute_rr = regMap[2] & 0x1F;

        // bass
        bass_2dB_steps = getBassTreble2dBStepFromNibble(regMap[6] & 0xF);

        // treble
        treble_2dB_steps = getBassTreble2dBStepFromNibble(regMap[7] & 0xF);
    }

    static int8_t getBassTreble2dBStepFromNibble(uint8_t nibble)
    {
        // top bit set means positive value
        if (nibble & 0x8) {
            return (7 - (nibble & 0x7));
        }
        // top bit clear means negative value
        else {
            return (-7 + (nibble & 0x7));
        }
    }
};

// RadioStateParser::State RadioStateParser::parseASPRegMap_TDA731x(uint8_t* data, uint16_t len)
// {
//     // copy the payload into our mStatataData buffer
//     for (uint16_t i = 0; i < len; i++) {
//         mStateData[i] = data[i];
//     }

//     // and now parse that into the latest state
//     RadioStateParser::State state;

//     // determine the source
//     uint8_t srcIdx = mStateData[5] & 0x7;
//     switch (srcIdx) {

//         // "Stereo 4" input (0b011) is AM, which is our shared source
//         case 3: state.source = Source::shared; break;
//         default: state.source = Source::notShared; break;
//     }
//     // calculate the user volume
//     float vol10 = -10.f * ((mStateData[0] >> 3) & 0x7);
//     float vol1p25 = -1.25f * (mStateData[0] & 0x7);
//     state.voldB = vol10 + vol1p25;

//     auto getSpkAtten = [](uint8_t regVal) -> float {
//         float atten10 = -10.f * ((regVal >> 3) & 0x3);
//         float atten1p25 = -1.25f * (regVal & 0x7);
//         return atten10 + atten1p25;
//     };

//     // get individual channel attenuations
//     state.attenLR = getSpkAtten(mStateData[1]);
//     state.attenRR = getSpkAtten(mStateData[2]);
//     state.attenLF = getSpkAtten(mStateData[3]);
//     state.attenRF = getSpkAtten(mStateData[4]);

//     auto getBassTrebLevel = [](uint8_t regVal) -> float {
//         if (regVal & 0x8) {
//             return 14.f - (2.f * (regVal & 0x7));
//         } else {
//             return -14.f + (2.f * (regVal & 0x7));
//         }
//     };

//     // calculate bass and treble levels
//     state.bassdB = getBassTrebLevel(mStateData[6]);
//     state.trebledB = getBassTrebLevel(mStateData[7]);

//     return state;
// }

struct TDA7342 {

    static constexpr uint8_t REGMAP_SIZE = 9;

    enum class Input {
        notUsed1,
        in2,
        in1,
        amMono,
        notUsed2,
        notUsed3,
        notAllowed1,
        notAllowed2
    };
    Input input;
    int8_t vol_10dB_steps;
    int8_t vol_1p25dB_steps;
    int8_t vol_0p31dB_steps;

    TDA7342(uint8_t* regMap)
    {
        input = static_cast<Input>(regMap[0] & 0x7);
        vol_10dB_steps = 2 - ((regMap[2] >> 5) & 0x7);
        vol_1p25dB_steps = -1 * ((regMap[2] >> 2) & 0x7);
        vol_0p31dB_steps = -1 * (regMap[2] & 0x3);
    }
};

// RadioStateParser::State RadioStateParser::parseASPRegMap_TDA7342(uint8_t* data, uint16_t len)
// {
//     // copy the payload into our mStatataData buffer
//     for (uint16_t i = 0; i < len; i++) {
//         mStateData[i] = data[i];
//     }

//     // and now parse that into the latest state
//     RadioStateParser::State state;

//     // determine the source
//     uint8_t srcIdx = mStateData[0] & 0x7;
//     switch (srcIdx) {

//         // "AM Mono" input (0b011) is AM, which is our shared source
//         case 3: state.source = Source::shared; break;

//         // Input 0b100 is indicated as "not used" in the datasheet. C43 uses this as a way to mute output
//         // during a source transition
//         case 4: state.source = Source::unknown; break;
//         default: state.source = Source::notShared; break;
//     }

//     uint8_t volRegVal = mStateData[2];

//     // // HACK: C43 uses 0xFF to indicate a muted state, force no source during this time
//     // if (volRegVal == 0xFF) {
//     //     state.source = Source::none;
//     // }

//     // calculate the user volume
//     float vol10 = 20 - (10 * (volRegVal >> 5));
//     float vol1p25 = -1.25 * ((volRegVal >> 2) & 0x7);
//     float vol0p31 = -0.31 * (volRegVal & 3);

//     // sutract 20 since ASP goes up to +20 dB of gain - we want that to be 0 dBFS
//     state.voldB = vol10 + vol1p25 + vol0p31 - 20;

//     // subtract the loudness value - peaks at 0 dB, C43 applies more at certain volume thresholds below full scale
//     state.voldB -= (1.25 * (mStateData[1] & 0x7));

//     // calculate attenuations
//     float atten10 = -10 * ((mStateData[4] >> 3) & 0x3);
//     float atten1p25 = -1.25 * ((mStateData[4]) & 0x7);
//     state.attenLF = atten10 + atten1p25;

//     atten10 = -10 * ((mStateData[5] >> 3) & 0x3);
//     atten1p25 = -1.25 * ((mStateData[5]) & 0x7);
//     state.attenLR = atten10 + atten1p25;

//     atten10 = -10 * ((mStateData[6] >> 3) & 0x3);
//     atten1p25 = -1.25 * ((mStateData[6]) & 0x7);
//     state.attenRF = atten10 + atten1p25;

//     atten10 = -10 * ((mStateData[7] >> 3) & 0x3);
//     atten1p25 = -1.25 * ((mStateData[7]) & 0x7);
//     state.attenRR = atten10 + atten1p25;

//     state.trebledB = -14 + 2 * (mStateData[3] & 0xF);

//     // TODO parse bass

//     return state;
// }

// RadioStateParser::State RadioStateParser::parseASPRegMap_TC9188N(uint8_t* data, uint16_t len)
// {
//     State state;

//     state.source = data[0] & 0x1 ? RadioStateParser::Source::shared : RadioStateParser::Source::notShared;

//     float volAtten10L = 10 * ((data[1] >> 4) & 0x7);
//     float volAtten1L = data[1] & 0xF;
//     float volL = -volAtten10L - volAtten1L;

//     float volAtten10R = 10 * ((data[2] >> 4) & 0x7);
//     float volAtten1R = data[2] & 0xF;
//     float volR = -volAtten10R - volAtten1R;

//     state.voldB = std::max(volL, volR);

//     return state;
// }

class RSP_Generic : public RadioStateParser
{
public:
    virtual RadioState parseStateVector(uint8_t* svData, uint16_t len)
    {
        crsv_generic_t* sv = (crsv_generic_t*)svData;
        RadioState state;
        state.source = sv->shsrc_selected ? RadioSource::shared : RadioSource::notShared;
        return state;
    }
};

class RSP_BMW_CM5907 : public RadioStateParser
{
public:
    virtual RadioState parseStateVector(uint8_t* svData, uint16_t len)
    {
        crsv_bmw_cm5907_t* sv = (crsv_bmw_cm5907_t*)svData;
        RadioState state;
        state.source = sv->shsrc_selected ? RadioSource::shared : RadioSource::notShared;

        // parse button bitfield by mapping physical button in bitfield to logical button
        state.btn_sharedSrcToggle = sv->btn_bitfield & crsv_bmw_cm5907_t::BTNMASK_NUM_5;
        state.btn_playPause = sv->btn_bitfield & crsv_bmw_cm5907_t::BTNMASK_NUM_4;
        state.btn_prev = sv->btn_bitfield & crsv_bmw_cm5907_t::BTNMASK_TUNE_LEFT;
        state.btn_next = sv->btn_bitfield & crsv_bmw_cm5907_t::BTNMASK_TUNE_RIGHT;
        state.btn_rwd = false;
        state.btn_ff = false;
        state.btn_conn = false;

        return state;
    }
};

class RSP_BMW_CM5908 : public RadioStateParser
{
public:

    RSP_BMW_CM5908(bool am_disabled = false)
        : _am_disabled(am_disabled)
    {
    }

    virtual RadioProperties getProperties()
    {
        RadioProperties props;
        props.prePlayCmdDelayMs = 450;
        props.prePrevCmdDelayMs = 450;
        props.preNextCmdDelayMs = 450;
        props.preSrcAnnounceDelayMs = 800;
        props.shared_source_disabled = _am_disabled;
        return props;
    }

    virtual RadioState parseStateVector(uint8_t* svData, uint16_t len)
    {
        crsv_bmw_cm5908_t* sv = (crsv_bmw_cm5908_t*)svData;
        RadioState state;
        state.source = sv->shsrc_selected ? RadioSource::shared : RadioSource::notShared;

        // parse button bitfield by mapping physical button in bitfield to logical button
        state.btn_sharedSrcToggle = sv->btn_bitfield & crsv_bmw_cm5908_t::BTNMASK_NUM_6;
        state.btn_playPause = sv->btn_bitfield & crsv_bmw_cm5908_t::BTNMASK_NUM_2;
        state.btn_prev = sv->btn_bitfield & crsv_bmw_cm5908_t::BTNMASK_PAD_LEFT;
        state.btn_next = sv->btn_bitfield & crsv_bmw_cm5908_t::BTNMASK_PAD_RIGHT;

        return state;
    }

private:
    bool _am_disabled = false;
};

class RSP_BMW_C33 : public RadioStateParser
{
public:
    virtual RadioState parseStateVector(uint8_t* svData, uint16_t len)
    {
        crsv_bmw_c33_t* sv = (crsv_bmw_c33_t*)svData;
        RadioState state;

        printf("NEW RS Update of len %d: ", len);
        // print the hex svData
        for (int i = 0; i < len; i++) {
            printf("%02X ", svData[i]);
        }
        printf("\n");

        // at startup, the ASP reg map is not synced, and if a security code is required, it won't be until it's entered,
        // report that we don't yet know the source.
        // However, we might be in a state where not all registers are synced, but our source one is. If the top 3 bits of
        // the source register are b010, then the source has been synced and we can report it.
        if (!sv->asp_reg_map_synced && ((sv->asp_reg_map[5] >> 5) != 2)) {
            state.source = RadioSource::unknown;
        } else {
            TDA731x tda731x(sv->asp_reg_map);
            switch (tda731x.input) {
                case TDA731x::Input::stereo4:
                    state.source = RadioSource::shared;
                    break;
                // case TDA731x::Input::notAllowed1:
                //     state.source = mPrevSource;
                //     break;
                default:
                    state.source = RadioSource::notShared;
                    break;
            }
            state.voldB = (tda731x.vol_m10dB_steps * -10.f) + (tda731x.vol_m1p25dB_steps * -1.25f);
            state.attenLF = (tda731x.spkattn_m10dB_steps_lf * -10.f) + (tda731x.spkattn_m1p25dB_steps_lf * -1.25f);
            state.attenRF = (tda731x.spkattn_m10dB_steps_rf * -10.f) + (tda731x.spkattn_m1p25dB_steps_rf * -1.25f);
            state.attenLR = (tda731x.spkattn_m10dB_steps_lr * -10.f) + (tda731x.spkattn_m1p25dB_steps_lr * -1.25f);
            state.attenRR = (tda731x.spkattn_m10dB_steps_rr * -10.f) + (tda731x.spkattn_m1p25dB_steps_rr * -1.25f);
            state.bassdB = tda731x.bass_2dB_steps * 2.f;
            state.trebledB = tda731x.treble_2dB_steps * 2.f;
        }

        // parse button bitfield by mapping physical button in bitfield to logical button
        state.btn_sharedSrcToggle = sv->btn_bitfield & crsv_bmw_c33_t::BTNMASK_DOLBY;
        state.btn_playPause = sv->btn_bitfield & crsv_bmw_c33_t::BTNMASK_SIDE;
        state.btn_conn = sv->btn_bitfield & crsv_bmw_c33_t::BTNMASK_NUM_6;

        // when the "MODE" button for EQ is pressed, the radio enters what we'll call the EQ app,
        // where the MODE button cycles through Bass, Treble, Balance, Fader, then exits.
        // the minus and plus buttons adjust the selected setting. The app exits by either pressing
        // MODE to cycle through until exit, or after a timeout of about 8.5 seconds. We want to ignore
        // the minus and plus buttons during this time.
        if (sv->btn_bitfield & crsv_bmw_c33_t::BTNMASK_EQ_MODE) {

            // increment the setting index whenever it's pressed
            mEQSettingIdx++;

            if (mEQSettingIdx == NUM_EQ_SETTINGS) {
                mEQSettingIdx = -1;
                mEQTimeoutTimer->stop();
            } else {
                if (!mEQTimeoutTimer) {
                    mEQTimeoutTimer = make_unique<es::Timer>(8.5f, false, [this]() {
                        mEQSettingIdx = -1;
                    });
                }
                mEQTimeoutTimer->start();
            }
        }
        bool eqMinusPressed = sv->btn_bitfield & crsv_bmw_c33_t::BTNMASK_EQ_MINUS;
        bool eqPlusPressed = sv->btn_bitfield & crsv_bmw_c33_t::BTNMASK_EQ_PLUS;

        // restart the timeout if eq is active and either button is pressed
        if (mEQSettingIdx >= 0 && (eqMinusPressed || eqPlusPressed)) {
            mEQTimeoutTimer->start();
        }
        if (mEQSettingIdx < 0) {
            state.btn_prev = eqMinusPressed;
            state.btn_next = eqPlusPressed;
        } else {
            state.btn_prev = false;
            state.btn_next = false;
        }

        mPrevSource = state.source;
        return state;
    }

    virtual void print() override
    {

    }

private:
    static constexpr uint8_t NUM_EQ_SETTINGS = 4;

    RadioSource mPrevSource = RadioSource::unknown;
    unique_ptr<es::Timer> mEQTimeoutTimer;
    int8_t mEQSettingIdx = -1;
};

class RSP_BMW_C43 : public RadioStateParser
{
public:
    virtual RadioState parseStateVector(uint8_t* svData, uint16_t len)
    {
        crsv_bmw_c43_t* sv = (crsv_bmw_c43_t*)svData;
        RadioState state;

        printf("NEW RS Update of len %d: ", len);
        // print the hex svData
        for (int i = 0; i < len; i++) {
            printf("%02X ", svData[i]);
        }
        printf("\n");

        // at startup, the ASP reg map is not synced, and if a security code is required, it won't be until it's entered,
        // report that we don't yet know the source
        if (!sv->asp_reg_map_synced) {
            state.source = RadioSource::unknown;
        } else {
            TDA7342 tda7342(sv->asp_reg_map);
            switch (tda7342.input) {
                case TDA7342::Input::amMono:
                    state.source = RadioSource::shared;
                    break;
                case TDA7342::Input::notUsed2:
                    state.source = mPrevSource;
                    break;
                default:
                    state.source = RadioSource::notShared;
                    break;
            }
        }

        // parse button bitfield by mapping physical button in bitfield to logical button
        state.btn_sharedSrcToggle = sv->btn_bitfield & crsv_bmw_c43_t::BTNMASK_RDS;
        state.btn_playPause = sv->btn_bitfield & crsv_bmw_c43_t::BTNMASK_SIDE;
        state.btn_conn = sv->btn_bitfield & crsv_bmw_c43_t::BTNMASK_PTY;

        // when the "MODE" button for EQ is pressed, the radio enters what we'll call the EQ app,
        // where the MODE button cycles through Bass, Treble, Balance, Fader, then exits.
        // the minus and plus buttons adjust the selected setting. The app exits by either pressing
        // MODE to cycle through until exit, or after a timeout of about 8.5 seconds. We want to ignore
        // the minus and plus buttons during this time.
        if (sv->btn_bitfield & crsv_bmw_c43_t::BTNMASK_EQ_MODE) {

            // increment the setting index whenever it's pressed
            mEQSettingIdx++;

            if (mEQSettingIdx == NUM_EQ_SETTINGS) {
                mEQSettingIdx = -1;
                mEQTimeoutTimer->stop();
            } else {
                if (!mEQTimeoutTimer) {
                    mEQTimeoutTimer = make_unique<es::Timer>(8.5f, false, [this]() {
                        mEQSettingIdx = -1;
                    });
                }
                mEQTimeoutTimer->start();
            }
        }
        bool eqMinusPressed = sv->btn_bitfield & crsv_bmw_c43_t::BTNMASK_EQ_MINUS;
        bool eqPlusPressed = sv->btn_bitfield & crsv_bmw_c43_t::BTNMASK_EQ_PLUS;

        // restart the timeout if eq is active and either button is pressed
        if (mEQSettingIdx >= 0 && (eqMinusPressed || eqPlusPressed)) {
            mEQTimeoutTimer->start();
        }
        if (mEQSettingIdx < 0) {
            state.btn_prev = eqMinusPressed;
            state.btn_next = eqPlusPressed;
        } else {
            state.btn_prev = false;
            state.btn_next = false;
        }

        mPrevSource = state.source;
        return state;
    }

private:
    static constexpr uint8_t NUM_EQ_SETTINGS = 4;

    RadioSource mPrevSource = RadioSource::unknown;
    unique_ptr<es::Timer> mEQTimeoutTimer;
    int8_t mEQSettingIdx = -1;
};


class RSP_BMW_CM5903L : public RadioStateParser
{
public:
    virtual RadioProperties getProperties()
    {
        RadioProperties props;
        props.preSrcAnnounceDelayMs = 1250;
        return props;
    }

    virtual RadioState parseStateVector(uint8_t* svData, uint16_t len)
    {
        crsv_bmw_cm5903l_t* sv = (crsv_bmw_cm5903l_t*)svData;
        RadioState state;

        state.source = sv->shsrc_selected ? RadioSource::shared : RadioSource::notShared;

        // parse button bitfield by mapping physical button in bitfield to logical button
        state.btn_sharedSrcToggle = sv->btn_bitfield & crsv_bmw_cm5903l_t::BTNMASK_NUM_5;
        state.btn_playPause = sv->btn_bitfield & crsv_bmw_cm5903l_t::BTNMASK_PROG;

        // TODO add timeout code so that we don't use EQ minus/plus when they're actually being used for EQ
        state.btn_prev = sv->btn_bitfield & crsv_bmw_cm5903l_t::BTNMASK_EQ_MINUS;
        state.btn_next = sv->btn_bitfield & crsv_bmw_cm5903l_t::BTNMASK_EQ_PLUS;

        // when the "MODE" button for EQ is pressed, the radio enters what we'll call the EQ app,
        // where the MODE button cycles through Bass, Treble, Balance, Fader, then repeats.
        // the minus and plus buttons adjust the selected setting. The app exits after a timeout of
        // about 5.5 seconds. We want to ignore the minus and plus buttons during this time.
        if (sv->btn_bitfield & crsv_bmw_cm5903l_t::BTNMASK_EQ_MODE) {

            // increment the setting index whenever it's pressed
            mEQSettingIdx++;

            if (mEQSettingIdx == NUM_EQ_SETTINGS) {
                mEQSettingIdx = 0;
            }
            if (!mEQTimeoutTimer) {
                mEQTimeoutTimer = make_unique<es::Timer>(5.5f, false, [this]() {
                    mEQSettingIdx = -1;
                });
            }
            mEQTimeoutTimer->start();
        }
        bool eqMinusPressed = sv->btn_bitfield & crsv_bmw_cm5903l_t::BTNMASK_EQ_MINUS;
        bool eqPlusPressed = sv->btn_bitfield & crsv_bmw_cm5903l_t::BTNMASK_EQ_PLUS;

        // restart the timeout if eq is active and either button is pressed
        if (mEQSettingIdx >= 0 && (eqMinusPressed || eqPlusPressed)) {
            mEQTimeoutTimer->start();
        }
        if (mEQSettingIdx < 0) {
            state.btn_prev = eqMinusPressed;
            state.btn_next = eqPlusPressed;
        } else {
            state.btn_prev = false;
            state.btn_next = false;
        }

        return state;
    }
private:

    static constexpr uint8_t NUM_EQ_SETTINGS = 4;
    unique_ptr<es::Timer> mEQTimeoutTimer;
    int8_t mEQSettingIdx = -1;
};


class RSP_MB_CM2191 : public RadioStateParser
{
public:
    virtual RadioProperties getProperties()
    {
        RadioProperties props;
        props.preSrcAnnounceDelayMs = 800;
        return props;
    }

    virtual RadioState parseStateVector(uint8_t* svData, uint16_t len)
    {
        crsv_mercedes_cm2191_t* sv = (crsv_mercedes_cm2191_t*)svData;
        RadioState state;

        state.source = sv->shsrc_selected ? RadioSource::shared : RadioSource::notShared;

        // parse button bitfield by mapping physical button in bitfield to logical button
        state.btn_sharedSrcToggle = sv->btn_bitfield & crsv_mercedes_cm2191_t::BTNMASK_NUM_3;
        state.btn_playPause = sv->btn_bitfield & crsv_mercedes_cm2191_t::BTNMASK_NUM_4;

        // TODO add timeout code so that we don't use EQ minus/plus when they're actually being used for EQ
        state.btn_prev = sv->btn_bitfield & crsv_mercedes_cm2191_t::BTNMASK_MINUS;
        state.btn_next = sv->btn_bitfield & crsv_mercedes_cm2191_t::BTNMASK_PLUS;

        // when the star / asterisk button for EQ is pressed, the radio enters what we'll call the EQ app,
        // where the star button cycles through Bass, Treble, Balance, then exits.
        // the minus and plus buttons adjust the selected setting. The app exits after a timeout of
        // about 5.5 seconds. We want to ignore the minus and plus buttons during this time.
        if (sv->btn_bitfield & crsv_mercedes_cm2191_t::BTNMASK_STAR) {

            // increment the setting index whenever it's pressed
            mEQSettingIdx++;

            if (mEQSettingIdx == NUM_EQ_SETTINGS) {
                mEQSettingIdx = -1;
                mEQTimeoutTimer->stop();
            } else {
                if (!mEQTimeoutTimer) {
                    mEQTimeoutTimer = make_unique<es::Timer>(EQ_TIMEOUT_SECS, false, [this]() {
                        mEQSettingIdx = -1;
                    });
                }
                mEQTimeoutTimer->start();
            }
        }
        bool eqMinusPressed = sv->btn_bitfield & crsv_mercedes_cm2191_t::BTNMASK_MINUS;
        bool eqPlusPressed = sv->btn_bitfield & crsv_mercedes_cm2191_t::BTNMASK_PLUS;

        // restart the timeout if eq is active and either button is pressed
        if (mEQSettingIdx >= 0 && (eqMinusPressed || eqPlusPressed)) {
            mEQTimeoutTimer->start();
        }
        if (mEQSettingIdx < 0) {
            state.btn_prev = eqMinusPressed;
            state.btn_next = eqPlusPressed;
        } else {
            state.btn_prev = false;
            state.btn_next = false;
        }
        return state;
    }

private:

    static constexpr uint8_t NUM_EQ_SETTINGS = 3;
    static constexpr float EQ_TIMEOUT_SECS   = 5.5f;
    unique_ptr<es::Timer> mEQTimeoutTimer;
    int8_t mEQSettingIdx = -1;
};

class RSP_MB_CM1910 : public RadioStateParser
{
public:
    virtual RadioProperties getProperties()
    {
        RadioProperties props;
        props.sharedSource = SharedSource::SHARED_SOURCE_WB;
        props.audio_tap_is_mono_left = true;
        return props;
    }

    virtual RadioState parseStateVector(uint8_t* svData, uint16_t len)
    {
        crsv_mercedes_cm1910_t* sv = (crsv_mercedes_cm1910_t*)svData;
        RadioState state;
        state.source = sv->shsrc_selected ? RadioSource::shared : RadioSource::notShared;
        state.btn_sharedSrcToggle = sv->btn_bitfield & crsv_mercedes_cm1910_t::BTNMASK_NUM_8;
        state.btn_playPause = sv->btn_bitfield & crsv_mercedes_cm1910_t::BTNMASK_NUM_0;
        state.btn_prev = sv->btn_bitfield & crsv_mercedes_cm1910_t::BTNMASK_STAR;
        state.btn_next = sv->btn_bitfield & crsv_mercedes_cm1910_t::BTNMASK_POUND;
        return state;
    }
};


std::unique_ptr<RadioStateParser> createRadioStateParser(cr_radio_id_t radioId)
{
    switch (radioId) {
        case CR_RADIO_ID_GENERIC:
            return std::make_unique<RSP_Generic>();
        case CR_RADIO_ID_BMW_CM5907:
            return std::make_unique<RSP_BMW_CM5907>();
        case CR_RADIO_ID_BMW_CM5908:
            return std::make_unique<RSP_BMW_CM5908>(false);
        case CR_RADIO_ID_BMW_CM5908_AMDIS:
            return std::make_unique<RSP_BMW_CM5908>(true);
        case CR_RADIO_ID_BMW_CM5903L:
            return std::make_unique<RSP_BMW_CM5903L>();
        case CR_RADIO_ID_BMW_C33:
            return std::make_unique<RSP_BMW_C33>();
        case CR_RADIO_ID_BMW_C43:
            return std::make_unique<RSP_BMW_C43>();
        // case CR_RADIO_ID_MB_CM1910:
        //     return std::make_unique<RSP_MB_CM1910>();
        case CR_RADIO_ID_MB_CM2191:
            return std::make_unique<RSP_MB_CM2191>();
        case CR_RADIO_ID_PORSCHE_CR210:
            return std::make_unique<RSP_Generic>();
        default:
            return nullptr;
    }
}

void get_supported_radio_ids(std::vector<cr_radio_id_t>& out_radio_ids)
{
    out_radio_ids.clear();
    out_radio_ids.push_back((cr_radio_id_t)CR_RADIO_ID_GENERIC);
    out_radio_ids.push_back((cr_radio_id_t)CR_RADIO_ID_BMW_C33);
    out_radio_ids.push_back((cr_radio_id_t)CR_RADIO_ID_BMW_C43);
    out_radio_ids.push_back((cr_radio_id_t)CR_RADIO_ID_BMW_CM5903L);
    out_radio_ids.push_back((cr_radio_id_t)CR_RADIO_ID_BMW_CM5908);
    out_radio_ids.push_back((cr_radio_id_t)CR_RADIO_ID_BMW_CM5908_AMDIS);
    // out_radio_ids.push_back((cr_radio_id_t)CR_RADIO_ID_MB_CM1910);
    out_radio_ids.push_back((cr_radio_id_t)CR_RADIO_ID_MB_CM2191);
}