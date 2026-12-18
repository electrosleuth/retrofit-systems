//
//  Biquad.cpp
//
//  Created by Jay Coggin on 4/27/22.
//  SPDX-FileCopyrightText: 2022 Jay Coggin <jay@electrosleuth.com>
//  SPDX-License-Identifier: MPL-2.0
//

#include "dsp/Biquad.h"
#include <math.h>

namespace es
{

Biquad::Biquad(Spec const& spec)
{
    designFilter(spec, mCoeffs);
}

void Biquad::designFilter(Spec spec, float* outCoeffs)
{
    float fcNormal = spec.frequency / (float)spec.sampleRate;

    switch(spec.type) {
        case Type::lowpass:
            dsps_biquad_gen_lpf_f32(outCoeffs, fcNormal, spec.q);
            break;
        case Type::highpass:
            dsps_biquad_gen_hpf_f32(outCoeffs, fcNormal, spec.q);
            break;
        case Type::lowshelf:
            dsps_biquad_gen_lowShelf_f32(outCoeffs, fcNormal, spec.gain, spec.q);
            break;
        case Type::highshelf:
            dsps_biquad_gen_highShelf_f32(outCoeffs, fcNormal, spec.gain, spec.q);
            break;
        case Type::parametric:
        {
            // RBJ peaking EQ: w0 = 2*pi*f/fs.
            float omega = 2.0 * M_PI * fcNormal;
            float cosOmega = cos(omega);
            float alpha = sin(omega) / (2.0 * spec.q);
            float a = powf(10.f, spec.gain / 40.0);
            float a0 = 1.0 + alpha / a;
            float b0 = 1.0 + alpha * a;
            float b1 = -2.0 * cosOmega;
            float b2 = 1.0 - alpha * a;
            float a1 = -2.0 * cosOmega;
            float a2 = 1.0 - alpha / a;

            outCoeffs[0] = b0 / a0;
            outCoeffs[1] = b1 / a0;
            outCoeffs[2] = b2 / a0;
            outCoeffs[3] = a1 / a0;
            outCoeffs[4] = a2 / a0;
            break;
        }
        case Type::butter2LPF:
        {
            float c = 1.f / tanf(M_PI * fcNormal);
            outCoeffs[0] = 1.f / (1.f + kSqrt2 * c + c * c);
            outCoeffs[1] = 2.f * outCoeffs[0];
            outCoeffs[2] = outCoeffs[0];
            outCoeffs[3] = 2.f * (1.f - c * c) * outCoeffs[0];
            outCoeffs[4] = (1.f - kSqrt2 * c + c * c) * outCoeffs[0];
            break;
        }
        case Type::butter2HPF:
        {
            float c = tanf(M_PI * fcNormal);
            outCoeffs[0] = 1.f / (1.f + kSqrt2 * c + c * c);
            outCoeffs[1] = -2.f * outCoeffs[0];
            outCoeffs[2] = outCoeffs[0];
            outCoeffs[3] = 2.f * (c * c - 1.f) * outCoeffs[0];
            outCoeffs[4] = (1.f - kSqrt2 * c + c * c) * outCoeffs[0];
            break;
        }
        case Type::linkwitzRileyLPF:
        {
            float theta = 2.f * M_PI * fcNormal;
            float omega = 2.f * M_PI * spec.frequency;
            float kappa = omega / tanf(theta);
            float delta = kappa * kappa + omega * omega + 2.f * kappa * omega;
            outCoeffs[0] = omega * omega / delta;
            outCoeffs[1] = 2.f * outCoeffs[0];
            outCoeffs[2] = outCoeffs[0];
            outCoeffs[3] = (-2.f * kappa * kappa + 2.f * omega * omega) / delta;
            outCoeffs[4] = (-2.f * kappa * omega + kappa * kappa + omega * omega) / delta;
            break;
        }
        case Type::linkwitzRileyHPF:
        {
            float theta = 2.f * M_PI * fcNormal;
            float omega = 2.f * M_PI * spec.frequency;
            float kappa = omega / tanf(theta);
            float delta = kappa * kappa + omega * omega + 2.f * kappa * omega;
            outCoeffs[0] = kappa * kappa / delta;
            outCoeffs[1] = -2.f * outCoeffs[0];
            outCoeffs[2] = outCoeffs[0];
            outCoeffs[3] = (-2.f * kappa * kappa + 2.f * omega * omega) / delta;
            outCoeffs[4] = (-2.f * kappa * omega + kappa * kappa + omega * omega) / delta;
            break;
        }
        default:
            break;
    };
}

MultiBandEQ::MultiBandEQ(Config const& conf)
    : mConfig(conf)
{

}

}   // electrosleuth